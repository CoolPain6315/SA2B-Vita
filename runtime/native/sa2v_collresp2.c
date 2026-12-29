/* sa2v_collresp2.c: exact natives of the item-response handlers that coll_resp=1 (sa2v_collresp.c) does not cover
 * (collresp2 helper, 2026-10-30, branch collresp2 from rc22 12c2ea0; generator tools/collresp2/gen.sh).
 *
 * Why (VERIFIED host, tools/collresp2/miss_probe.c + split_probe.c on the standing census starts of stages 5 / 25 / 26 / 8;
 * Vita census CPUSECT col486190: Pumpkin Hill 8.44 ms, Death Chamber 3.93, Egg Quarters 2.93, Security Hall 2.10 per frame):
 * the hunters' item responses 0x485620 go through the jump tables 0x4857E4 / 0x485808 to handlers that coll_resp=1 never
 * reaches: type pair (7,2) -> 0x480C50 (Pumpkin Hill 91 per tick), (7,3) -> 0x47FFC0 (97; Security Hall 33),
 * (7,1) -> 0x47F920 (B flag 1) / 0x483450 (Death Chamber 61), (7,6) -> 0x484460. 100 % of the standing calls are misses
 * (no call of 0x47EC50, the first call of every hit path); per call ~1-4 us host, each through 0x47F1C0 (the B item's matrix
 * path), 0x47F430 / 0x47EEC0 / 0x47EE10 / 0x780720 / 0x47FEA0 / 0x47FD60 and the matrix-stack natives.
 *
 * What: the WHOLE handler, every path (hit paths included), translated by x86c (tools/x87sem/x86c, unchanged) from the
 * game executable with X86C_DOUT=1 (the handler leaves its result in ST0) and X86C_FNSTSW_STATE=1, the same x87 semantics as
 * sa2v_collresp.c / sa2v_collnat.c: R() = the translated code's PC24 rounding, float stores rounded to float (quiet NaN),
 * FCOM + FNSTSW with the translated code's status-word image. The small helpers the handlers call (0x47EEC0, 0x47F430,
 * 0x47F1C0, 0x780720, 0x47EE10, 0x47FEA0, 0x47FD60, 0x47F020, 0x44B210) are x86c natives too, called only from these handler
 * natives (nh_*: never in place of the game's own sub_*, so every other caller keeps the translated helper). Everything
 * else (matrix natives 0x427470 ..., memcpy 0x7A62F0, _CIsqrt (direct path), the hit-path callees) is a guest CALL through
 * the state, as in sa2v_collnat.c. No margin, no skipped work: the same instructions, every guest store, in order.
 * Not reproduced (dead after the return, as in the other x86c natives): FOP/FIP, the tag word, the integer flags, x87
 * register slots above TOP.
 *
 * Key: run.cfg coll_resp2= (host env SA2V_COLL_RESP2), default 0 = the translated handlers (linked renamed tsx_*):
 * one load and a branch per call. 1 = the natives. 2 = verify (hardware and host): every handler call runs the native,
 * then (state block, guest stack window and matrix-stack window restored) the translated handler; the game continues
 * with the translated result; COLLRESP2 line: calls, verified, mismatches (field mask, first field + byte), skipped
 * (a call that reached a hit-path callee is not re-run, so that non-idempotent writes are not made twice: the native's
 * result stands there; hit paths are proven by the host difftest only). Live A/B (ab_live): coll_resp2 0/1. */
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
#include "sa2v_lean.h"   /* LEAN_R / LEAN_DISPATCH (fastr24, docs/LEAN_ROUND.md) */
#define R(x) LEAN_R(p24, x)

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
        CR2_NOTE(va); \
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

int sa2v_coll_resp2;   /* run.cfg coll_resp2= (main.c) / host env SA2V_COLL_RESP2: 1 = native handlers, 2 = verify */
static uint32_t cr2_n[8], cr2_ver, cr2_mism, cr2_skip, cr2_mfield, cr2_first = 0xFFFFFFFFu, cr2_first_off;
/* set by the CALL macro when a handler native calls anything outside the miss paths' pure helpers (verify: no re-run) */
static int cr2_hitcall;
static inline int cr2_pure(uint32_t va) {
    switch (va) {
    case 0x427470u: case 0x4274e0u: case 0x4275b0u: case 0x427680u: case 0x4273b0u: case 0x426cc0u: case 0x7a62f0u:
    case 0x7acde0u: case 0x8290a0u: case 0x44b210u: case 0x47eec0u: case 0x47f430u: case 0x47f1c0u: case 0x780720u:
    case 0x47ee10u: case 0x47fea0u: case 0x47fd60u: case 0x47f020u: return 1;
    default: return 0;
    }
}
#define CR2_NOTE(va) do { if (!cr2_pure(va)) cr2_hitcall = 1; } while (0)

/* verify (coll_resp2=2): see the head comment. Windows: the state block, guest bytes [ESP - 800h, ESP + 40h) (the frames of
 * 0x485620, the handler and its callees, and the caller's arguments), the matrix stack [P - 60h, P + C0h) around its top
 * P = [0x1A557FC] (the slots the handlers' pushes write, and the top itself) and P itself. Compared: EAX..EDI / ESP, CW, the
 * status word, the 20 x87 flag bytes, ST0 (the handler's result), both windows and P. */
enum { CR2_SB = 4096, CR2_GLO = 0x800, CR2_GW = 0x840, CR2_MLO = 0x60, CR2_MW = 0x120 };
static void *cr2_verify(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *tsx) {
    static u8 sv[CR2_SB], sn[CR2_SB], gw0[CR2_GW], gwn[CR2_GW], mw0[CR2_MW], mwn[CR2_MW];
    static volatile int busy;
    if (busy) return tsx(s, pc, g);   /* (not re-entered: the handlers do not call each other) */
    busy = 1;
    const uint32_t e = rd32(s + N_ESP), lo = e - CR2_GLO, p0 = rd32(g + 0x1A557FCu), mlo = p0 - CR2_MLO;
    memcpy(sv, s, CR2_SB); memcpy(gw0, g + lo, CR2_GW); memcpy(mw0, g + mlo, CR2_MW);
    cr2_hitcall = 0;
    nat(s, pc, g);
    if (cr2_hitcall) { cr2_skip++; busy = 0; return g; }   /* a hit path: the native's result stands (not re-run) */
    const uint32_t pn = rd32(g + 0x1A557FCu);
    memcpy(sn, s, CR2_SB); memcpy(gwn, g + lo, CR2_GW); memcpy(mwn, g + mlo, CR2_MW);
    memcpy(s, sv, CR2_SB); memcpy(g + lo, gw0, CR2_GW); memcpy(g + mlo, mw0, CR2_MW); wr32(g + 0x1A557FCu, p0);
    tsx(s, pc, g);
    uint16_t swt; memcpy(&swt, s + N_SW, 2); const unsigned tt = ((unsigned)swt >> 11) & 7u;
    const struct { unsigned off, len; } F[] = {
        {N_EAX, 4}, {N_ECX, 4}, {N_EDX, 4}, {N_EBX, 4}, {N_EBP, 4}, {N_ESI, 4}, {N_EDI, 4}, {N_ESP, 4},
        {N_CW, 2}, {N_SW, 2}, {N_SWF, 20}, {N_ST0 + N_STS * tt, 8}};
    unsigned bad = 0;
    for (unsigned i = 0; i < sizeof F / sizeof F[0]; i++)
        if (memcmp(s + F[i].off, sn + F[i].off, F[i].len)) {
            bad |= 1u << i;
            if (cr2_first == 0xFFFFFFFFu) { unsigned k = 0; while (s[F[i].off + k] == sn[F[i].off + k]) k++; cr2_first = i; cr2_first_off = k; }
        }
    if (memcmp(g + lo, gwn, CR2_GW)) {
        bad |= 1u << 12;
        if (cr2_first == 0xFFFFFFFFu) { unsigned k = 0; while (g[lo + k] == gwn[k]) k++; cr2_first = 12; cr2_first_off = k; }
    }
    if (memcmp(g + mlo, mwn, CR2_MW) || rd32(g + 0x1A557FCu) != pn) {
        bad |= 1u << 13;
        if (cr2_first == 0xFFFFFFFFu) { unsigned k = 0; while (k < CR2_MW && g[mlo + k] == mwn[k]) k++; cr2_first = 13; cr2_first_off = k; }
    }
    cr2_ver++; cr2_mfield |= bad; cr2_mism += bad != 0;
#if !defined(__arm__)
    static int shown;
    if (bad && shown++ < 5) { printf("CR2VERIFY FAIL fields 0x%x eax %08x/%08x sw %04x/%04x\n", bad, rd32(s + N_EAX), rd32(sn + N_EAX), swt, (unsigned)rd16z(sn + N_SW)); fflush(stdout); }
#endif
    busy = 0;
    return g;
}
static const uint32_t cr2_va[8] = {0x480C50u, 0x47FFC0u, 0x47F920u, 0x483450u, 0x484460u, 0x484A90u, 0x483E90u, 0x483890u};
void sa2v_collresp2_dump(void (*out)(const char *)) {
    if (!sa2v_coll_resp2 && !cr2_ver) return;
    char b[360]; int n = snprintf(b, sizeof b, "COLLRESP2 mode %d calls", sa2v_coll_resp2);
    for (int i = 0; i < 8; i++) n += snprintf(b + n, sizeof b - n, " %x:%u", (unsigned)cr2_va[i], (unsigned)cr2_n[i]);
    snprintf(b + n, sizeof b - n, " verify %u mism %u fields 0x%x first %d+%u skipped(hit) %u", (unsigned)cr2_ver, (unsigned)cr2_mism,
             (unsigned)cr2_mfield, cr2_first == 0xFFFFFFFFu ? -1 : (int)cr2_first, (unsigned)cr2_first_off, (unsigned)cr2_skip);
    out(b);
}
#if !defined(__arm__)
static void cr2_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void collresp2_env(void) { const char *e = getenv("SA2V_COLL_RESP2"); if (e) sa2v_coll_resp2 = atoi(e); }
__attribute__((destructor)) static void collresp2_stats(void) { sa2v_collresp2_dump(cr2_out); }
#endif
/* counters: per handler calls (both targets: one add per call, cheap next to the handler); the host harness ends with
 * _exit (no destructors): a COLLRESP2 line every 16384 handler calls there */
#if defined(__arm__)
#define CR2_COUNT(i) (cr2_n[i]++)
#else
#define CR2_COUNT(i) do { cr2_n[i]++; static uint32_t t_; if (++t_ % 16384u == 0) sa2v_collresp2_dump(cr2_out); } while (0)
#endif

/* ==== generated by tools/collresp2/gen.sh (do not edit below; regenerate) ==== */

/* guest callees reached by CALL (translated, or natives elsewhere) */
gfn sub_426cc0, sub_4273b0, sub_427470, sub_4274e0, sub_4275b0, sub_427680, sub_429000, sub_46dcc0, sub_47eb30, sub_47ebb0, sub_47ec50, sub_47ed60, sub_47f320, sub_47fdb0, sub_47ff50, sub_4866c0, sub_77fba0, sub_77fe10, sub_7a62f0, sub_7acde0;
static void *nh_44b210(void *, uint32_t, void *);
static void *nh_47fd60(void *, uint32_t, void *);
static void *nh_47fea0(void *, uint32_t, void *);
static void *nh_47ee10(void *, uint32_t, void *);
static void *nh_780720(void *, uint32_t, void *);
static void *nh_780420(void *, uint32_t, void *);
static void *nh_77f3a0(void *, uint32_t, void *);
static void *nh_77fc30(void *, uint32_t, void *);
static void *nh_47f020(void *, uint32_t, void *);
static void *nh_47f1c0(void *, uint32_t, void *);
static void *nh_47f430(void *, uint32_t, void *);
static void *nh_47eec0(void *, uint32_t, void *);

/* guest 0x44B210 (x86c) */
static inline __attribute__((always_inline)) void body_44b210(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_44b210: COVX(0x44b210);
        /* 44b210 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 44b211 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 44b217 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 44b21a cmp eax, dword ptr [0x2670588] */
        const uint32_t t1 = eax;
        const uint32_t t2 = rd32(g + (uint32_t)(0x2670588u));
        /* 44b220 ja 0x44b235 */
        if (t1 > t2) {
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_44b235;
        }
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_44b222;
        L_44b235: COVX(0x44b235);
        /* 44b235 test esi, esi */
        const uint32_t t3 = (esi & esi);
        /* 44b237 je 0x44b250 */
        if (t3 == 0) {
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_44b250;
        }
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_44b239;
        L_44b222: COVX(0x44b222);
        /* 44b222 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 44b223 mov ecx, 0xc */
        ecx = 0xcu;
        /* 44b228 mov edi, eax */
        edi = eax;
        /* 44b22a rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 44b22c mov esi, eax */
        esi = eax;
        /* 44b22e mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        /* 44b234 pop edi */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        edi = t5;
        goto L_44b235;
        L_44b250: COVX(0x44b250);
        /* 44b250 mov eax, 0x1 */
        eax = 0x1u;
        /* 44b255 pop esi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        esi = t6;
        /* 44b256 ret  */
        esp += 4;
        goto out;
        L_44b239: COVX(0x44b239);
        /* 44b239 push 0x30 */
        const uint32_t t7 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 44b23b push 0x0 */
        const uint32_t t8 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 44b23d push esi */
        const uint32_t t9 = esi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 44b23e call 0x7acde0 */
        CALL(sub_7acde0, 0x7acde0u, 0x44b243u, 0, 0);
        /* 44b243 fld1  */
        /* 44b245 fst dword ptr [esi] */
        stf(gp(g, esi), (float)1.0);
        /* 44b247 add esp, 0xc */
        const uint32_t t10 = (uint32_t)(esp + 0xcu);
        esp = t10;
        /* 44b24a fst dword ptr [esi + 0x14] */
        stf((gp(g, esi) + 0x14), (float)1.0);
        /* 44b24d fstp dword ptr [esi + 0x28] */
        stf((gp(g, esi) + 0x28), (float)1.0);
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_44b250;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_44b210_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_44b210(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_44b210(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x44B210U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_44b210(s, g, SELF, 2), body_44b210(s, g, SELF, 1)); } else body_44b210_pc53(s, g, SELF);
    return memory;
}
/* guest 0x47FD60 (x86c) */
static inline __attribute__((always_inline)) void body_47fd60(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47fd60: COVX(0x47fd60);
        /* 47fd60 fld dword ptr [esp + 0x4] */
        const double t0 = (double)ldf((gp(g, esp) + 0x4));
        /* 47fd64 fld st(0) */
        /* 47fd66 fchs  */
        const double t1 = -t0;
        /* 47fd68 fld dword ptr [ecx] */
        const double t2 = (double)ldf(gp(g, ecx));
        /* 47fd6a fcompp  */
        const unsigned t3 = cmpcc(t2, t1);
        /* 47fd6c fnstsw ax */
        ax_sw = X86C_FNSTSW(t3, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fd6e test ah, 0x41 */
        /* 47fd71 jne 0x47fda4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t0; x[0] = n0_; }
        goto L_47fda4;
        }
        { const double n0_ = t0; x[0] = n0_; }
        goto L_47fd73;
        L_47fda4: COVX(0x47fda4);
        /* 47fda4 fstp st(0) */
        goto L_47fda6;
        L_47fd73: COVX(0x47fd73);
        /* 47fd73 fld dword ptr [ecx] */
        const double t4 = (double)ldf(gp(g, ecx));
        /* 47fd75 fcompp  */
        const unsigned t5 = cmpcc(t4, x[0]);
        /* 47fd77 fnstsw ax */
        ax_sw = X86C_FNSTSW(t5, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fd79 test ah, 0x5 */
        /* 47fd7c jp 0x47fda6 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_47fda6;
        }
        goto L_47fd7e;
        L_47fda6: COVX(0x47fda6);
        /* 47fda6 xor eax, eax */
        eax = 0u;
        /* 47fda8 ret  */
        esp += 4;
        goto out;
        L_47fd7e: COVX(0x47fd7e);
        /* 47fd7e fld dword ptr [esp + 0x8] */
        const double t6 = (double)ldf((gp(g, esp) + 0x8));
        /* 47fd82 fld st(0) */
        /* 47fd84 fchs  */
        const double t7 = -t6;
        /* 47fd86 fld dword ptr [ecx + 0x8] */
        const double t8 = (double)ldf((gp(g, ecx) + 0x8));
        /* 47fd89 fcompp  */
        const unsigned t9 = cmpcc(t8, t7);
        /* 47fd8b fnstsw ax */
        ax_sw = X86C_FNSTSW(t9, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fd8d test ah, 0x41 */
        /* 47fd90 jne 0x47fda4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t6; x[0] = n0_; }
        goto L_47fda4;
        }
        { const double n0_ = t6; x[0] = n0_; }
        goto L_47fd92;
        L_47fd92: COVX(0x47fd92);
        /* 47fd92 fld dword ptr [ecx + 0x8] */
        const double t10 = (double)ldf((gp(g, ecx) + 0x8));
        /* 47fd95 fcompp  */
        const unsigned t11 = cmpcc(t10, x[0]);
        /* 47fd97 fnstsw ax */
        ax_sw = X86C_FNSTSW(t11, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fd99 test ah, 0x5 */
        /* 47fd9c jp 0x47fda6 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_47fda6;
        }
        goto L_47fd9e;
        L_47fd9e: COVX(0x47fd9e);
        /* 47fd9e mov eax, 0x1 */
        eax = 0x1u;
        /* 47fda3 ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47fd60_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47fd60(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_47fd60(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x47FD60U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_47fd60(s, g, SELF, 2), body_47fd60(s, g, SELF, 1)); } else body_47fd60_pc53(s, g, SELF);
    return memory;
}
/* guest 0x47FEA0 (x86c) */
static inline __attribute__((always_inline)) void body_47fea0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47fea0: COVX(0x47fea0);
        /* 47fea0 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 47fea1 test ecx, ecx */
        const uint32_t t1 = (ecx & ecx);
        /* 47fea3 je 0x47feba */
        if (t1 == 0) {
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_47feba;
        }
        fl_z = t1 == 0; fl_s = ((int32_t)t1 < 0);
        goto L_47fea5;
        L_47feba: COVX(0x47feba);
        /* 47feba mov eax, dword ptr [ecx + 0x34] */
        eax = rd32((gp(g, ecx) + 0x34));
        /* 47febd mov ecx, dword ptr [eax + 0x14] */
        ecx = rd32((gp(g, eax) + 0x14));
        /* 47fec0 add eax, 0x14 */
        const uint32_t t2 = (uint32_t)(eax + 0x14u);
        eax = t2;
        /* 47fec3 mov dword ptr [edx], ecx */
        wr32(gp(g, edx), ecx);
        /* 47fec5 mov ecx, dword ptr [eax + 0x4] */
        ecx = rd32((gp(g, eax) + 0x4));
        /* 47fec8 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 47fecb mov dword ptr [edx + 0x4], ecx */
        wr32((gp(g, edx) + 0x4), ecx);
        /* 47fece mov dword ptr [edx + 0x8], eax */
        wr32((gp(g, edx) + 0x8), eax);
        /* 47fed1 pop esi */
        const uint32_t t3 = rd32(gp(g, esp));
        esp += 4;
        esi = t3;
        /* 47fed2 ret  */
        esp += 4;
        goto out;
        L_47fea5: COVX(0x47fea5);
        /* 47fea5 mov eax, dword ptr [ecx + 0x34] */
        eax = rd32((gp(g, ecx) + 0x34));
        /* 47fea8 test eax, eax */
        const uint32_t t4 = (eax & eax);
        /* 47feaa je 0x47feba */
        if (t4 == 0) {
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_47feba;
        }
        fl_z = t4 == 0; fl_s = ((int32_t)t4 < 0);
        goto L_47feac;
        L_47feac: COVX(0x47feac);
        /* 47feac mov esi, dword ptr [eax + 0x2c] */
        esi = rd32((gp(g, eax) + 0x2c));
        /* 47feaf test esi, esi */
        const uint32_t t5 = (esi & esi);
        /* 47feb1 je 0x47feba */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_47feba;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_47feb3;
        L_47feb3: COVX(0x47feb3);
        /* 47feb3 movzx esi, word ptr [esi] */
        esi = rd16z(gp(g, esi));
        /* 47feb6 test esi, esi */
        const uint32_t t6 = (esi & esi);
        /* 47feb8 je 0x47fed3 */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_47fed3;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_47feba;
        L_47fed3: COVX(0x47fed3);
        /* 47fed3 mov esi, ecx */
        esi = ecx;
        /* 47fed5 test eax, eax */
        const uint32_t t7 = (eax & eax);
        /* 47fed7 je 0x47ff04 */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_47ff04;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_47fed9;
        L_47ff04: COVX(0x47ff04);
        /* 47ff04 or eax, -0x1 */
        const uint32_t t8 = (uint32_t)(eax | 0xffffffffu);
        eax = t8;
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_47ff07;
        L_47fed9: COVX(0x47fed9);
        /* 47fed9 mov ecx, dword ptr [ecx + 0x8] */
        ecx = rd32((gp(g, ecx) + 0x8));
        /* 47fedc test ecx, ecx */
        const uint32_t t9 = (ecx & ecx);
        /* 47fede je 0x47fef8 */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_47fef8;
        }
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_47fee0;
        L_47ff07: COVX(0x47ff07);
        /* 47ff07 mov cl, byte ptr [eax + 0x1945910] */
        ecx = (ecx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(eax + 0x1945910u)]) & 0xFFu) << 0);
        /* 47ff0d dec cl */
        const uint32_t t10 = (uint32_t)(((ecx >> 0) & 0xFFu) - 1u);
        ecx = (ecx & ~(0xFFu << 0)) | (((t10) & 0xFFu) << 0);
        /* 47ff0f cmp dword ptr [4*eax + 0x1dea6c0], 0x0 */
        const uint32_t t11 = rd32(g + (uint32_t)(4*eax + 0x1dea6c0u));
        const uint32_t t12 = 0x0u;
        /* 47ff17 je 0x47ff41 */
        if (t11 == t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_47ff41;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_47ff19;
        L_47fef8: COVX(0x47fef8);
        /* 47fef8 cmp byte ptr [eax + 0x2], 0x5 */
        const uint32_t t13 = (uint32_t)g[(uint32_t)(eax + 0x2u)];
        const uint32_t t14 = 0x5u;
        /* 47fefc jne 0x47fee2 */
        if ((uint8_t)t13 != (uint8_t)t14) {
        fl_z = (uint8_t)t13 == (uint8_t)t14; fl_s = ((int8_t)(uint8_t)(t13 - t14) < 0);
        goto L_47fee2;
        }
        fl_z = (uint8_t)t13 == (uint8_t)t14; fl_s = ((int8_t)(uint8_t)(t13 - t14) < 0);
        goto L_47fefe;
        L_47fee0: COVX(0x47fee0);
        /* 47fee0 mov esi, ecx */
        esi = ecx;
        goto L_47fee2;
        L_47ff41: COVX(0x47ff41);
        /* 47ff41 pop esi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        esi = t15;
        /* 47ff42 ret  */
        esp += 4;
        goto out;
        L_47ff19: COVX(0x47ff19);
        /* 47ff19 test edx, edx */
        const uint32_t t16 = (edx & edx);
        /* 47ff1b je 0x47ff41 */
        if (t16 == 0) {
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_47ff41;
        }
        fl_z = t16 == 0; fl_s = ((int32_t)t16 < 0);
        goto L_47ff1d;
        L_47fee2: COVX(0x47fee2);
        /* 47fee2 mov ecx, dword ptr [esi + 0x34] */
        ecx = rd32((gp(g, esi) + 0x34));
        /* 47fee5 mov al, byte ptr [ecx + 0x2] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(ecx + 0x2u)]) & 0xFFu) << 0);
        /* 47fee8 test al, al */
        const uint32_t t17 = (((eax >> 0) & 0xFFu) & ((eax >> 0) & 0xFFu));
        /* 47feea je 0x47ff04 */
        if (t17 == 0) {
        fl_z = t17 == 0; fl_s = ((int8_t)t17 < 0);
        goto L_47ff04;
        }
        fl_z = t17 == 0; fl_s = ((int8_t)t17 < 0);
        goto L_47feec;
        L_47fefe: COVX(0x47fefe);
        /* 47fefe movsx eax, byte ptr [eax + 0x1] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(eax + 0x1u)];
        /* 47ff02 jmp 0x47ff07 */
        goto L_47ff07;
        L_47ff1d: COVX(0x47ff1d);
        /* 47ff1d movzx ecx, cl */
        ecx = ((ecx >> 0) & 0xFFu);
        /* 47ff20 shl eax, 0x8 */
        const uint32_t t18 = (uint32_t)(eax << 8);
        eax = t18;
        /* 47ff23 add eax, ecx */
        const uint32_t t19 = (uint32_t)(eax + ecx);
        eax = t19;
        /* 47ff25 mov ecx, dword ptr [0x1a5a234] */
        ecx = rd32(g + (uint32_t)(0x1a5a234u));
        /* 47ff2b lea eax, [eax + 2*eax] */
        eax = (uint32_t)(eax + 2*eax);
        /* 47ff2e lea eax, [ecx + 4*eax] */
        eax = (uint32_t)(ecx + 4*eax);
        /* 47ff31 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 47ff33 mov dword ptr [edx], ecx */
        wr32(gp(g, edx), ecx);
        /* 47ff35 mov ecx, dword ptr [eax + 0x4] */
        ecx = rd32((gp(g, eax) + 0x4));
        /* 47ff38 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 47ff3b mov dword ptr [edx + 0x4], ecx */
        wr32((gp(g, edx) + 0x4), ecx);
        /* 47ff3e mov dword ptr [edx + 0x8], eax */
        wr32((gp(g, edx) + 0x8), eax);
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_47ff41;
        L_47feec: COVX(0x47feec);
        /* 47feec cmp al, 0x4 */
        const uint32_t t20 = ((eax >> 0) & 0xFFu);
        const uint32_t t21 = 0x4u;
        /* 47feee ja 0x47ff04 */
        if ((uint8_t)t20 > (uint8_t)t21) {
        fl_z = (uint8_t)t20 == (uint8_t)t21; fl_s = ((int8_t)(uint8_t)(t20 - t21) < 0);
        goto L_47ff04;
        }
        fl_z = (uint8_t)t20 == (uint8_t)t21; fl_s = ((int8_t)(uint8_t)(t20 - t21) < 0);
        goto L_47fef0;
        L_47fef0: COVX(0x47fef0);
        /* 47fef0 mov eax, dword ptr [esi + 0x40] */
        eax = rd32((gp(g, esi) + 0x40));
        /* 47fef3 movsx eax, byte ptr [eax] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(eax)];
        /* 47fef6 jmp 0x47ff07 */
        goto L_47ff07;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47fea0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47fea0(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_47fea0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x47FEA0U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_47fea0(s, g, SELF, 2), body_47fea0(s, g, SELF, 1)); } else body_47fea0_pc53(s, g, SELF);
    return memory;
}
/* guest 0x47EE10 (x86c) */
static inline __attribute__((always_inline)) void body_47ee10(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47ee10: COVX(0x47ee10);
        /* 47ee10 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 47ee11 mov esi, dword ptr [0x1945e08] */
        esi = rd32(g + (uint32_t)(0x1945e08u));
        /* 47ee17 cmp esi, 0x5 */
        const uint32_t t1 = esi;
        const uint32_t t2 = 0x5u;
        /* 47ee1a ja 0x47eea3 */
        if (t1 > t2) {
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_47eea3;
        }
        fl_z = (uint32_t)t1 == (uint32_t)t2; fl_s = ((int32_t)(uint32_t)(t1 - t2) < 0);
        goto L_47ee20;
        L_47eea3: COVX(0x47eea3);
        /* 47eea3 pop esi */
        const uint32_t t3 = rd32(gp(g, esp));
        esp += 4;
        esi = t3;
        /* 47eea4 ret  */
        esp += 4;
        goto out;
        L_47ee20: COVX(0x47ee20);
        /* 47ee20 jmp dword ptr [4*esi + 0x47eea8] */
        switch (esi) {
        case 0u:
        goto L_47ee27;
        case 1u:
        goto L_47ee3c;
        case 2u:
        goto L_47ee51;
        case 3u:
        goto L_47ee66;
        case 4u:
        goto L_47ee7b;
        case 5u:
        goto L_47ee90;
        default: __builtin_unreachable();
        }
        L_47ee27: COVX(0x47ee27);
        /* 47ee27 fld dword ptr [ecx] */
        const double t4 = (double)ldf(gp(g, ecx));
        /* 47ee29 pop esi */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        esi = t5;
        /* 47ee2a fsub dword ptr [edx + 0x18] */
        const double t6 = R(t4 - (double)ldf((gp(g, edx) + 0x18)));
        /* 47ee2d fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t6);
        /* 47ee2f fld dword ptr [ecx + 0x4] */
        const double t7 = (double)ldf((gp(g, ecx) + 0x4));
        /* 47ee32 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t7);
        /* 47ee35 fld dword ptr [ecx + 0x8] */
        const double t8 = (double)ldf((gp(g, ecx) + 0x8));
        /* 47ee38 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t8);
        /* 47ee3b ret  */
        esp += 4;
        goto out;
        L_47ee3c: COVX(0x47ee3c);
        /* 47ee3c fld dword ptr [edx + 0x18] */
        const double t9 = (double)ldf((gp(g, edx) + 0x18));
        /* 47ee3f pop esi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        esi = t10;
        /* 47ee40 fadd dword ptr [ecx] */
        const double t11 = R(t9 + (double)ldf(gp(g, ecx)));
        /* 47ee42 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t11);
        /* 47ee44 fld dword ptr [ecx + 0x4] */
        const double t12 = (double)ldf((gp(g, ecx) + 0x4));
        /* 47ee47 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t12);
        /* 47ee4a fld dword ptr [ecx + 0x8] */
        const double t13 = (double)ldf((gp(g, ecx) + 0x8));
        /* 47ee4d fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t13);
        /* 47ee50 ret  */
        esp += 4;
        goto out;
        L_47ee51: COVX(0x47ee51);
        /* 47ee51 fld dword ptr [ecx] */
        const double t14 = (double)ldf(gp(g, ecx));
        /* 47ee53 pop esi */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        esi = t15;
        /* 47ee54 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t14);
        /* 47ee56 fld dword ptr [ecx + 0x4] */
        const double t16 = (double)ldf((gp(g, ecx) + 0x4));
        /* 47ee59 fsub dword ptr [edx + 0x18] */
        const double t17 = R(t16 - (double)ldf((gp(g, edx) + 0x18)));
        /* 47ee5c fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t17);
        /* 47ee5f fld dword ptr [ecx + 0x8] */
        const double t18 = (double)ldf((gp(g, ecx) + 0x8));
        /* 47ee62 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t18);
        /* 47ee65 ret  */
        esp += 4;
        goto out;
        L_47ee66: COVX(0x47ee66);
        /* 47ee66 fld dword ptr [ecx] */
        const double t19 = (double)ldf(gp(g, ecx));
        /* 47ee68 pop esi */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        esi = t20;
        /* 47ee69 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t19);
        /* 47ee6b fld dword ptr [edx + 0x18] */
        const double t21 = (double)ldf((gp(g, edx) + 0x18));
        /* 47ee6e fadd dword ptr [ecx + 0x4] */
        const double t22 = R(t21 + (double)ldf((gp(g, ecx) + 0x4)));
        /* 47ee71 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t22);
        /* 47ee74 fld dword ptr [ecx + 0x8] */
        const double t23 = (double)ldf((gp(g, ecx) + 0x8));
        /* 47ee77 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t23);
        /* 47ee7a ret  */
        esp += 4;
        goto out;
        L_47ee7b: COVX(0x47ee7b);
        /* 47ee7b fld dword ptr [ecx] */
        const double t24 = (double)ldf(gp(g, ecx));
        /* 47ee7d pop esi */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        esi = t25;
        /* 47ee7e fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t24);
        /* 47ee80 fld dword ptr [ecx + 0x4] */
        const double t26 = (double)ldf((gp(g, ecx) + 0x4));
        /* 47ee83 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t26);
        /* 47ee86 fld dword ptr [ecx + 0x8] */
        const double t27 = (double)ldf((gp(g, ecx) + 0x8));
        /* 47ee89 fsub dword ptr [edx + 0x18] */
        const double t28 = R(t27 - (double)ldf((gp(g, edx) + 0x18)));
        /* 47ee8c fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t28);
        /* 47ee8f ret  */
        esp += 4;
        goto out;
        L_47ee90: COVX(0x47ee90);
        /* 47ee90 fld dword ptr [ecx] */
        const double t29 = (double)ldf(gp(g, ecx));
        /* 47ee92 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t29);
        /* 47ee94 fld dword ptr [ecx + 0x4] */
        const double t30 = (double)ldf((gp(g, ecx) + 0x4));
        /* 47ee97 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t30);
        /* 47ee9a fld dword ptr [ecx + 0x8] */
        const double t31 = (double)ldf((gp(g, ecx) + 0x8));
        /* 47ee9d fadd dword ptr [edx + 0x18] */
        const double t32 = R(t31 + (double)ldf((gp(g, edx) + 0x18)));
        /* 47eea0 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t32);
        goto L_47eea3;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47ee10_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47ee10(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_47ee10(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x47EE10U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_47ee10(s, g, SELF, 2), body_47ee10(s, g, SELF, 1)); } else body_47ee10_pc53(s, g, SELF);
    return memory;
}
/* guest 0x780720 (x86c) */
static inline __attribute__((always_inline)) void body_780720(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_780720: COVX(0x780720);
        /* 780720 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 780721 fld dword ptr [eax + 0x10] */
        const double t1 = (double)ldf((gp(g, eax) + 0x10));
        /* 780724 fld dword ptr [eax + 0xc] */
        const double t2 = (double)ldf((gp(g, eax) + 0xc));
        /* 780727 fld dword ptr [eax + 0x14] */
        const double t3 = (double)ldf((gp(g, eax) + 0x14));
        /* 78072a fld dword ptr [ecx] */
        const double t4 = (double)ldf(gp(g, ecx));
        /* 78072c fsub dword ptr [eax] */
        const double t5 = R(t4 - (double)ldf(gp(g, eax)));
        /* 78072e fmul dword ptr [eax + 0xc] */
        const double t6 = R(t5 * (double)ldf((gp(g, eax) + 0xc)));
        /* 780731 fld dword ptr [ecx + 0x4] */
        const double t7 = (double)ldf((gp(g, ecx) + 0x4));
        /* 780734 fsub dword ptr [eax + 0x4] */
        const double t8 = R(t7 - (double)ldf((gp(g, eax) + 0x4)));
        /* 780737 fmul dword ptr [eax + 0x10] */
        const double t9 = R(t8 * (double)ldf((gp(g, eax) + 0x10)));
        /* 78073a faddp st(1), st */
        const double t10 = R(t6 + t9);
        /* 78073c fld dword ptr [ecx + 0x8] */
        const double t11 = (double)ldf((gp(g, ecx) + 0x8));
        /* 78073f fsub dword ptr [eax + 0x8] */
        const double t12 = R(t11 - (double)ldf((gp(g, eax) + 0x8)));
        /* 780742 fmul dword ptr [eax + 0x14] */
        const double t13 = R(t12 * (double)ldf((gp(g, eax) + 0x14)));
        /* 780745 faddp st(1), st */
        const double t14 = R(t10 + t13);
        /* 780747 fld st(2) */
        /* 780749 fmulp st(3), st */
        const double t15 = R(t2 * t2);
        /* 78074b fld st(3) */
        /* 78074d fmulp st(4), st */
        const double t16 = R(t1 * t1);
        /* 78074f fxch st(2) */
        /* 780751 faddp st(3), st */
        const double t17 = R(t16 + t15);
        /* 780753 fmul st(0), st */
        const double t18 = R(t3 * t3);
        /* 780755 faddp st(2), st */
        const double t19 = R(t17 + t18);
        /* 780757 fdivrp st(1), st */
        const double t20 = R(t14 / t19);
        /* 780759 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t20);
        /* 78075c test edx, edx */
        const uint32_t t21 = (edx & edx);
        /* 78075e je 0x78079d */
        if (t21 == 0) {
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_78079d;
        }
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_780760;
        L_78079d: COVX(0x78079d);
        /* 78079d fld dword ptr [eax + 0x10] */
        const double t22 = (double)ldf((gp(g, eax) + 0x10));
        /* 7807a0 fld dword ptr [esp] */
        const double t23 = (double)ldf(gp(g, esp));
        /* 7807a3 fld st(0) */
        /* 7807a5 fmulp st(2), st */
        const double t24 = R(t22 * t23);
        /* 7807a7 fld dword ptr [eax + 0x4] */
        const double t25 = (double)ldf((gp(g, eax) + 0x4));
        /* 7807aa faddp st(2), st */
        const double t26 = R(t24 + t25);
        /* 7807ac fxch st(1) */
        /* 7807ae fsubr dword ptr [ecx + 0x4] */
        const double t27 = R((double)ldf((gp(g, ecx) + 0x4)) - t26);
        /* 7807b1 fld dword ptr [ecx] */
        const double t28 = (double)ldf(gp(g, ecx));
        /* 7807b3 fld dword ptr [eax + 0xc] */
        const double t29 = (double)ldf((gp(g, eax) + 0xc));
        /* 7807b6 fmul st, st(3) */
        const double t30 = R(t29 * t23);
        /* 7807b8 fadd dword ptr [eax] */
        const double t31 = R(t30 + (double)ldf(gp(g, eax)));
        /* 7807ba fsubp st(1), st */
        const double t32 = R(t28 - t31);
        /* 7807bc fld dword ptr [ecx + 0x8] */
        const double t33 = (double)ldf((gp(g, ecx) + 0x8));
        /* 7807bf fld dword ptr [eax + 0x14] */
        const double t34 = (double)ldf((gp(g, eax) + 0x14));
        /* 7807c2 fmulp st(4), st */
        const double t35 = R(t23 * t34);
        /* 7807c4 fld dword ptr [eax + 0x8] */
        const double t36 = (double)ldf((gp(g, eax) + 0x8));
        /* 7807c7 faddp st(4), st */
        const double t37 = R(t35 + t36);
        /* 7807c9 fsubrp st(3), st */
        const double t38 = R(t33 - t37);
        { const double n0_ = t32; const double n1_ = t27; const double n2_ = t38; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_7807cb;
        L_780760: COVX(0x780760);
        /* 780760 fld dword ptr [eax + 0xc] */
        const double t39 = (double)ldf((gp(g, eax) + 0xc));
        /* 780763 fld dword ptr [esp] */
        const double t40 = (double)ldf(gp(g, esp));
        /* 780766 fld st(0) */
        /* 780768 fmulp st(2), st */
        const double t41 = R(t39 * t40);
        /* 78076a fld dword ptr [eax] */
        const double t42 = (double)ldf(gp(g, eax));
        /* 78076c faddp st(2), st */
        const double t43 = R(t41 + t42);
        /* 78076e fxch st(1) */
        /* 780770 fstp dword ptr [edx] */
        stf(gp(g, edx), (float)t43);
        /* 780772 fld dword ptr [eax + 0x10] */
        const double t44 = (double)ldf((gp(g, eax) + 0x10));
        /* 780775 fmul st, st(1) */
        const double t45 = R(t44 * t40);
        /* 780777 fadd dword ptr [eax + 0x4] */
        const double t46 = R(t45 + (double)ldf((gp(g, eax) + 0x4)));
        /* 78077a fstp dword ptr [edx + 0x4] */
        stf((gp(g, edx) + 0x4), (float)t46);
        /* 78077d fmul dword ptr [eax + 0x14] */
        const double t47 = R(t40 * (double)ldf((gp(g, eax) + 0x14)));
        /* 780780 fadd dword ptr [eax + 0x8] */
        const double t48 = R(t47 + (double)ldf((gp(g, eax) + 0x8)));
        /* 780783 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t48);
        /* 780786 fld dword ptr [esp] */
        const double t49 = (double)ldf(gp(g, esp));
        /* 780789 fst dword ptr [edx + 0x8] */
        stf((gp(g, edx) + 0x8), (float)t49);
        /* 78078c fld dword ptr [ecx + 0x4] */
        const double t50 = (double)ldf((gp(g, ecx) + 0x4));
        /* 78078f fsub dword ptr [edx + 0x4] */
        const double t51 = R(t50 - (double)ldf((gp(g, edx) + 0x4)));
        /* 780792 fld dword ptr [ecx] */
        const double t52 = (double)ldf(gp(g, ecx));
        /* 780794 fsub dword ptr [edx] */
        const double t53 = R(t52 - (double)ldf(gp(g, edx)));
        /* 780796 fld dword ptr [ecx + 0x8] */
        const double t54 = (double)ldf((gp(g, ecx) + 0x8));
        /* 780799 fsubrp st(3), st */
        const double t55 = R(t54 - t49);
        /* 78079b jmp 0x7807cb */
        { const double n0_ = t53; const double n1_ = t51; const double n2_ = t55; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_7807cb;
        L_7807cb: COVX(0x7807cb);
        /* 7807cb fmul st(0), st */
        const double t56 = R(x[0] * x[0]);
        /* 7807cd fld st(1) */
        /* 7807cf fmulp st(2), st */
        const double t57 = R(x[1] * x[1]);
        /* 7807d1 faddp st(1), st */
        const double t58 = R(t57 + t56);
        /* 7807d3 fld st(1) */
        /* 7807d5 fmulp st(2), st */
        const double t59 = R(x[2] * x[2]);
        /* 7807d7 faddp st(1), st */
        const double t60 = R(t59 + t58);
        /* 7807d9 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t60);
        /* 7807dc fld dword ptr [esp] */
        const double t61 = (double)ldf(gp(g, esp));
        /* 7807df fcom qword ptr [0x904de0] */
        const unsigned t62 = cmpcc(t61, ldd(g + (uint32_t)(0x904de0u)));
        /* 7807e5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t62, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 7807e7 test ah, 0x5 */
        /* 7807ea jp 0x7807f6 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t61; x[0] = n0_; }
        goto L_7807f6;
        }
        { const double n0_ = t61; x[0] = n0_; }
        goto L_7807ec;
        L_7807f6: COVX(0x7807f6);
        /* 7807f6 call 0x8290a0 */
        CALL(sub_8290a0, 0x8290a0u, 0x7807fbu, 1, 1);
        /* 7807fb fstp dword ptr [esp] */
        stf(gp(g, esp), (float)x[0]);
        /* 7807fe fld dword ptr [esp] */
        const double t63 = (double)ldf(gp(g, esp));
        /* 780801 pop ecx */
        const uint32_t t64 = rd32(gp(g, esp));
        esp += 4;
        ecx = t64;
        /* 780802 ret  */
        { const double n0_ = t63; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_7807ec: COVX(0x7807ec);
        /* 7807ec fstp st(0) */
        /* 7807ee fld dword ptr [0x8af004] */
        const double t65 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 7807f4 pop ecx */
        const uint32_t t66 = rd32(gp(g, esp));
        esp += 4;
        ecx = t66;
        /* 7807f5 ret  */
        { const double n0_ = t65; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_780720_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_780720(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_780720(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x780720U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_780720(s, g, SELF, 2), body_780720(s, g, SELF, 1)); } else body_780720_pc53(s, g, SELF);
    return memory;
}
/* guest 0x780420 (x86c) */
static inline __attribute__((always_inline)) void body_780420(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_780420: COVX(0x780420);
        /* 780420 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 780421 fld dword ptr [eax + 0x4] */
        const double t1 = (double)ldf((gp(g, eax) + 0x4));
        /* 780424 fld dword ptr [eax] */
        const double t2 = (double)ldf(gp(g, eax));
        /* 780426 fld dword ptr [eax + 0x8] */
        const double t3 = (double)ldf((gp(g, eax) + 0x8));
        /* 780429 fld st(1) */
        /* 78042b fmulp st(2), st */
        const double t4 = R(t2 * t2);
        /* 78042d fxch st(1) */
        /* 78042f fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t4);
        /* 780432 fld dword ptr [esp] */
        const double t5 = (double)ldf(gp(g, esp));
        /* 780435 fld st(2) */
        /* 780437 fmulp st(3), st */
        const double t6 = R(t1 * t1);
        /* 780439 fxch st(2) */
        /* 78043b fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t6);
        /* 78043e fld dword ptr [esp] */
        const double t7 = (double)ldf(gp(g, esp));
        /* 780441 faddp st(2), st */
        const double t8 = R(t5 + t7);
        /* 780443 fmul st(0), st */
        const double t9 = R(t3 * t3);
        /* 780445 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t9);
        /* 780448 fadd dword ptr [esp] */
        const double t10 = R(t8 + (double)ldf(gp(g, esp)));
        /* 78044b fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t10);
        /* 78044e fld dword ptr [esp] */
        const double t11 = (double)ldf(gp(g, esp));
        /* 780451 pop ecx */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        ecx = t12;
        /* 780452 ret  */
        { const double n0_ = t11; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_780420_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_780420(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_780420(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x780420U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_780420(s, g, SELF, 2), body_780420(s, g, SELF, 1)); } else body_780420_pc53(s, g, SELF);
    return memory;
}
/* guest 0x77F3A0 (x86c) */
static inline __attribute__((always_inline)) void body_77f3a0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_77f3a0: COVX(0x77f3a0);
        /* 77f3a0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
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
        const double t7 = R(t5 * t5);
        /* 77f3b5 fld st(2) */
        /* 77f3b7 fmulp st(3), st */
        const double t8 = R(t2 * t2);
        /* 77f3b9 fxch st(1) */
        /* 77f3bb faddp st(2), st */
        const double t9 = R(t8 + t7);
        /* 77f3bd fmul st(0), st */
        const double t10 = R(t6 * t6);
        /* 77f3bf faddp st(1), st */
        const double t11 = R(t9 + t10);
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
        CALL(sub_8290a0, 0x8290a0u, 0x77f3d7u, 1, 1);
        /* 77f3d7 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)x[0]);
        /* 77f3db fld dword ptr [esp + 0x4] */
        const double t13 = (double)ldf((gp(g, esp) + 0x4));
        /* 77f3df fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t13);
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
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_77f3f4: COVX(0x77f3f4);
        /* 77f3f4 fld st(0) */
        /* 77f3f6 fld1  */
        /* 77f3f8 fdivrp st(1), st */
        const double t17 = R(1.0 / x[0]);
        /* 77f3fa fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t17);
        /* 77f3fe fld dword ptr [esi] */
        const double t18 = (double)ldf(gp(g, esi));
        /* 77f400 fld dword ptr [esp + 0x4] */
        const double t19 = (double)ldf((gp(g, esp) + 0x4));
        /* 77f404 fld st(0) */
        /* 77f406 fmulp st(2), st */
        const double t20 = R(t18 * t19);
        /* 77f408 fxch st(1) */
        /* 77f40a fstp dword ptr [esi] */
        stf(gp(g, esi), (float)t20);
        /* 77f40c fld st(0) */
        /* 77f40e fmul dword ptr [esi + 0x4] */
        const double t21 = R(t19 * (double)ldf((gp(g, esi) + 0x4)));
        /* 77f411 fstp dword ptr [esi + 0x4] */
        stf((gp(g, esi) + 0x4), (float)t21);
        /* 77f414 fmul dword ptr [esi + 0x8] */
        const double t22 = R(t19 * (double)ldf((gp(g, esi) + 0x8)));
        /* 77f417 fstp dword ptr [esi + 0x8] */
        stf((gp(g, esi) + 0x8), (float)t22);
        goto L_77f41a;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_77f3a0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_77f3a0(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_77f3a0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x77F3A0U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_77f3a0(s, g, SELF, 2), body_77f3a0(s, g, SELF, 1)); } else body_77f3a0_pc53(s, g, SELF);
    return memory;
}
/* guest 0x77FC30 (x86c) */
static inline __attribute__((always_inline)) void body_77fc30(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_77fc30: COVX(0x77fc30);
        /* 77fc30 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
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
        const double t5 = R(t4 * t4);
        /* 77fc3d fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t5);
        /* 77fc41 fld dword ptr [eax + 0x4] */
        const double t6 = (double)ldf((gp(g, eax) + 0x4));
        /* 77fc44 fmul st(0), st */
        const double t7 = R(t6 * t6);
        /* 77fc46 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t7);
        /* 77fc4a fld dword ptr [eax + 0x8] */
        const double t8 = (double)ldf((gp(g, eax) + 0x8));
        /* 77fc4d fmul st(0), st */
        const double t9 = R(t8 * t8);
        /* 77fc4f fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t9);
        /* 77fc53 fld dword ptr [esp + 0x4] */
        const double t10 = (double)ldf((gp(g, esp) + 0x4));
        /* 77fc57 fadd dword ptr [esp + 0x8] */
        const double t11 = R(t10 + (double)ldf((gp(g, esp) + 0x8)));
        /* 77fc5b fadd dword ptr [esp + 0xc] */
        const double t12 = R(t11 + (double)ldf((gp(g, esp) + 0xc)));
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
        CALL(sub_8290a0, 0x8290a0u, 0x77fc84u, 1, 1);
        /* 77fc84 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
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
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_77fc6a: COVX(0x77fc6a);
        /* 77fc6a fstp st(0) */
        /* 77fc6c call 0x8290a0 */
        { const double n0_ = x[1]; x[0] = n0_; }
        CALL(sub_8290a0, 0x8290a0u, 0x77fc71u, 1, 1);
        /* 77fc71 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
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
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_77fc30_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_77fc30(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_77fc30(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x77FC30U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_77fc30(s, g, SELF, 2), body_77fc30(s, g, SELF, 1)); } else body_77fc30_pc53(s, g, SELF);
    return memory;
}
/* guest 0x47F020 (x86c) */
static inline __attribute__((always_inline)) void body_47f020(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47f020: COVX(0x47f020);
        /* 47f020 sub esp, 0x18 */
        const uint32_t t0 = (uint32_t)(esp - 0x18u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 47f023 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 47f024 mov ebp, dword ptr [esp + 0x20] */
        ebp = rd32((gp(g, esp) + 0x20));
        /* 47f028 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 47f029 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 47f02a mov edi, eax */
        edi = eax;
        /* 47f02c mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 47f02f mov esi, ecx */
        esi = ecx;
        /* 47f031 test al, 0x20 */
        const uint32_t t5 = (((eax >> 0) & 0xFFu) & 0x20u);
        /* 47f033 je 0x47f053 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int8_t)t5 < 0);
        goto L_47f053;
        }
        fl_z = t5 == 0; fl_s = ((int8_t)t5 < 0);
        goto L_47f035;
        L_47f053: COVX(0x47f053);
        /* 47f053 test eax, 0x8000 */
        const uint32_t t6 = (eax & 0x8000u);
        /* 47f058 jne 0x47f150 */
        if (t6 != 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_47f150;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_47f05e;
        L_47f035: COVX(0x47f035);
        /* 47f035 fld dword ptr [edi + 0x8] */
        const double t7 = (double)ldf((gp(g, edi) + 0x8));
        /* 47f038 lea eax, [edi + 0x8] */
        eax = (uint32_t)(edi + 0x8u);
        /* 47f03b fstp dword ptr [ebp] */
        stf(gp(g, ebp), (float)t7);
        /* 47f03e add eax, 0x4 */
        const uint32_t t8 = (uint32_t)(eax + 0x4u);
        eax = t8;
        /* 47f041 fld dword ptr [eax] */
        const double t9 = (double)ldf(gp(g, eax));
        /* 47f043 pop edi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        edi = t10;
        /* 47f044 fstp dword ptr [ebp + 0x4] */
        stf((gp(g, ebp) + 0x4), (float)t9);
        /* 47f047 pop esi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        esi = t11;
        /* 47f048 fld dword ptr [eax + 0x4] */
        const double t12 = (double)ldf((gp(g, eax) + 0x4));
        /* 47f04b fstp dword ptr [ebp + 0x8] */
        stf((gp(g, ebp) + 0x8), (float)t12);
        /* 47f04e pop ebp */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebp = t13;
        /* 47f04f add esp, 0x18 */
        const uint32_t t14 = (uint32_t)(esp + 0x18u);
        esp = t14;
        /* 47f052 ret  */
        esp += 4;
        goto out;
        L_47f150: COVX(0x47f150);
        /* 47f150 fld dword ptr [esi + 0x14] */
        const double t15 = (double)ldf((gp(g, esi) + 0x14));
        /* 47f153 lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 47f156 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t15);
        /* 47f15a add eax, 0x4 */
        const uint32_t t16 = (uint32_t)(eax + 0x4u);
        eax = t16;
        /* 47f15d fld dword ptr [eax] */
        const double t17 = (double)ldf(gp(g, eax));
        /* 47f15f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t17);
        /* 47f163 fld dword ptr [eax + 0x4] */
        const double t18 = (double)ldf((gp(g, eax) + 0x4));
        /* 47f166 lea eax, [edi + 0x8] */
        eax = (uint32_t)(edi + 0x8u);
        /* 47f169 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t18);
        /* 47f16d add eax, 0x4 */
        const uint32_t t19 = (uint32_t)(eax + 0x4u);
        eax = t19;
        /* 47f170 fld dword ptr [eax - 0x4] */
        const double t20 = (double)ldf((gp(g, eax) - 0x4));
        /* 47f173 pop edi */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        edi = t21;
        /* 47f174 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t20);
        /* 47f178 pop esi */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        esi = t22;
        /* 47f179 fld dword ptr [eax] */
        const double t23 = (double)ldf(gp(g, eax));
        /* 47f17b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t23);
        /* 47f17f fld dword ptr [eax + 0x4] */
        const double t24 = (double)ldf((gp(g, eax) + 0x4));
        /* 47f182 lea eax, [ebp + 0x8] */
        eax = (uint32_t)(ebp + 0x8u);
        /* 47f185 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t24);
        /* 47f189 sub eax, 0x4 */
        const uint32_t t25 = (uint32_t)(eax - 0x4u);
        const uint32_t t26 = eax;
        eax = t25;
        /* 47f18c fld dword ptr [esp + 0x4] */
        const double t27 = (double)ldf((gp(g, esp) + 0x4));
        /* 47f190 pop ebp */
        const uint32_t t28 = rd32(gp(g, esp));
        esp += 4;
        ebp = t28;
        /* 47f191 fadd dword ptr [esp + 0x4] */
        const double t29 = R(t27 + (double)ldf((gp(g, esp) + 0x4)));
        /* 47f195 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t29);
        /* 47f198 fld dword ptr [esp + 0x8] */
        const double t30 = (double)ldf((gp(g, esp) + 0x8));
        /* 47f19c fadd dword ptr [esp + 0xc] */
        const double t31 = R(t30 + (double)ldf((gp(g, esp) + 0xc)));
        /* 47f1a0 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t31);
        /* 47f1a2 fld dword ptr [esp + 0x10] */
        const double t32 = (double)ldf((gp(g, esp) + 0x10));
        /* 47f1a6 fadd dword ptr [esp + 0x14] */
        const double t33 = R(t32 + (double)ldf((gp(g, esp) + 0x14)));
        /* 47f1aa fstp dword ptr [eax - 0x4] */
        stf((gp(g, eax) - 0x4), (float)t33);
        /* 47f1ad add esp, 0x18 */
        const uint32_t t34 = (uint32_t)(esp + 0x18u);
        esp = t34;
        /* 47f1b0 ret  */
        esp += 4;
        goto out;
        L_47f05e: COVX(0x47f05e);
        /* 47f05e push ebx */
        const uint32_t t35 = ebx;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 47f05f mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47f065 test ebx, ebx */
        const uint32_t t36 = (ebx & ebx);
        /* 47f067 je 0x47f080 */
        if (t36 == 0) {
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_47f080;
        }
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_47f069;
        L_47f080: COVX(0x47f080);
        /* 47f080 fld dword ptr [esi + 0x1c] */
        const double t37 = (double)ldf((gp(g, esi) + 0x1c));
        /* 47f083 sub esp, 0xc */
        const uint32_t t38 = (uint32_t)(esp - 0xcu);
        const uint32_t t39 = esp;
        esp = t38;
        /* 47f086 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t37);
        /* 47f08a mov eax, ebx */
        eax = ebx;
        /* 47f08c fld dword ptr [esi + 0x18] */
        const double t40 = (double)ldf((gp(g, esi) + 0x18));
        /* 47f08f fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t40);
        /* 47f093 fld dword ptr [esi + 0x14] */
        const double t41 = (double)ldf((gp(g, esi) + 0x14));
        /* 47f096 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t41);
        /* 47f099 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x47f09eu, 0, 0);
        /* 47f09e add esp, 0xc */
        const uint32_t t42 = (uint32_t)(esp + 0xcu);
        esp = t42;
        /* 47f0a1 test dword ptr [edi + 0x4], 0x200 */
        const uint32_t t43 = (rd32((gp(g, edi) + 0x4)) & 0x200u);
        /* 47f0a8 je 0x47f0d9 */
        if (t43 == 0) {
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_47f0d9;
        }
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_47f0aa;
        L_47f069: COVX(0x47f069);
        /* 47f069 push 0x30 */
        const uint32_t t44 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t44);
        /* 47f06b push 0x0 */
        const uint32_t t45 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 47f06d push ebx */
        const uint32_t t46 = ebx;
        esp -= 4; wr32(gp(g, esp), t46);
        /* 47f06e call 0x7acde0 */
        CALL(sub_7acde0, 0x7acde0u, 0x47f073u, 0, 0);
        /* 47f073 fld1  */
        /* 47f075 fst dword ptr [ebx] */
        stf(gp(g, ebx), (float)1.0);
        /* 47f077 add esp, 0xc */
        const uint32_t t47 = (uint32_t)(esp + 0xcu);
        esp = t47;
        /* 47f07a fst dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)1.0);
        /* 47f07d fstp dword ptr [ebx + 0x28] */
        stf((gp(g, ebx) + 0x28), (float)1.0);
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_47f080;
        L_47f0d9: COVX(0x47f0d9);
        /* 47f0d9 mov eax, dword ptr [esi + 0x10] */
        eax = rd32((gp(g, esi) + 0x10));
        /* 47f0dc test eax, eax */
        const uint32_t t48 = (eax & eax);
        /* 47f0de je 0x47f0e9 */
        if (t48 == 0) {
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_47f0e9;
        }
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_47f0e0;
        L_47f0aa: COVX(0x47f0aa);
        /* 47f0aa mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 47f0ad test eax, eax */
        const uint32_t t49 = (eax & eax);
        /* 47f0af je 0x47f0ba */
        if (t49 == 0) {
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_47f0ba;
        }
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_47f0b1;
        L_47f0e9: COVX(0x47f0e9);
        /* 47f0e9 mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 47f0ec test eax, eax */
        const uint32_t t50 = (eax & eax);
        /* 47f0ee je 0x47f0f9 */
        if (t50 == 0) {
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_47f0f9;
        }
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_47f0f0;
        L_47f0e0: COVX(0x47f0e0);
        /* 47f0e0 push eax */
        const uint32_t t51 = eax;
        esp -= 4; wr32(gp(g, esp), t51);
        /* 47f0e1 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47f0e6u, 0, 0);
        /* 47f0e6 add esp, 0x4 */
        const uint32_t t52 = (uint32_t)(esp + 0x4u);
        esp = t52;
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_47f0e9;
        L_47f0ba: COVX(0x47f0ba);
        /* 47f0ba mov eax, dword ptr [esi + 0x10] */
        eax = rd32((gp(g, esi) + 0x10));
        /* 47f0bd test eax, eax */
        const uint32_t t53 = (eax & eax);
        /* 47f0bf je 0x47f0ca */
        if (t53 == 0) {
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_47f0ca;
        }
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_47f0c1;
        L_47f0b1: COVX(0x47f0b1);
        /* 47f0b1 push eax */
        const uint32_t t54 = eax;
        esp -= 4; wr32(gp(g, esp), t54);
        /* 47f0b2 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47f0b7u, 0, 0);
        /* 47f0b7 add esp, 0x4 */
        const uint32_t t55 = (uint32_t)(esp + 0x4u);
        esp = t55;
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_47f0ba;
        L_47f0f9: COVX(0x47f0f9);
        /* 47f0f9 mov esi, dword ptr [esi + 0xc] */
        esi = rd32((gp(g, esi) + 0xc));
        /* 47f0fc test esi, esi */
        const uint32_t t56 = (esi & esi);
        /* 47f0fe je 0x47f109 */
        if (t56 == 0) {
        fl_z = t56 == 0; fl_s = ((int32_t)t56 < 0);
        goto L_47f109;
        }
        fl_z = t56 == 0; fl_s = ((int32_t)t56 < 0);
        goto L_47f100;
        L_47f0f0: COVX(0x47f0f0);
        /* 47f0f0 push eax */
        const uint32_t t57 = eax;
        esp -= 4; wr32(gp(g, esp), t57);
        /* 47f0f1 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47f0f6u, 0, 0);
        /* 47f0f6 add esp, 0x4 */
        const uint32_t t58 = (uint32_t)(esp + 0x4u);
        esp = t58;
        fl_z = t58 == 0; fl_s = ((int32_t)t58 < 0);
        goto L_47f0f9;
        L_47f0ca: COVX(0x47f0ca);
        /* 47f0ca mov esi, dword ptr [esi + 0x8] */
        esi = rd32((gp(g, esi) + 0x8));
        /* 47f0cd test esi, esi */
        const uint32_t t59 = (esi & esi);
        /* 47f0cf je 0x47f109 */
        if (t59 == 0) {
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_47f109;
        }
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_47f0d1;
        L_47f0c1: COVX(0x47f0c1);
        /* 47f0c1 push eax */
        const uint32_t t60 = eax;
        esp -= 4; wr32(gp(g, esp), t60);
        /* 47f0c2 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47f0c7u, 0, 0);
        /* 47f0c7 add esp, 0x4 */
        const uint32_t t61 = (uint32_t)(esp + 0x4u);
        esp = t61;
        fl_z = t61 == 0; fl_s = ((int32_t)t61 < 0);
        goto L_47f0ca;
        L_47f109: COVX(0x47f109);
        /* 47f109 push 0x0 */
        const uint32_t t62 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t62);
        /* 47f10b lea ecx, [edi + 0x8] */
        ecx = (uint32_t)(edi + 0x8u);
        /* 47f10e mov edx, ebp */
        edx = ebp;
        /* 47f110 mov eax, ebx */
        eax = ebx;
        /* 47f112 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x47f117u, 0, 0);
        /* 47f117 lea eax, [ebx - 0x30] */
        eax = (uint32_t)(ebx + 0xffffffd0u);
        /* 47f11a add esp, 0x4 */
        const uint32_t t63 = (uint32_t)(esp + 0x4u);
        esp = t63;
        /* 47f11d cmp eax, dword ptr [0x267053c] */
        const uint32_t t64 = eax;
        const uint32_t t65 = rd32(g + (uint32_t)(0x267053cu));
        /* 47f123 jb 0x47f12d */
        if (t64 < t65) {
        fl_z = (uint32_t)t64 == (uint32_t)t65; fl_s = ((int32_t)(uint32_t)(t64 - t65) < 0);
        goto L_47f12d;
        }
        fl_z = (uint32_t)t64 == (uint32_t)t65; fl_s = ((int32_t)(uint32_t)(t64 - t65) < 0);
        goto L_47f125;
        L_47f100: COVX(0x47f100);
        /* 47f100 push esi */
        const uint32_t t66 = esi;
        esp -= 4; wr32(gp(g, esp), t66);
        /* 47f101 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47f106u, 0, 0);
        goto L_47f106;
        L_47f0d1: COVX(0x47f0d1);
        /* 47f0d1 push esi */
        const uint32_t t67 = esi;
        esp -= 4; wr32(gp(g, esp), t67);
        /* 47f0d2 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47f0d7u, 0, 0);
        /* 47f0d7 jmp 0x47f106 */
        goto L_47f106;
        L_47f12d: COVX(0x47f12d);
        /* 47f12d lea eax, [ebx + 0x30] */
        eax = (uint32_t)(ebx + 0x30u);
        /* 47f130 cmp eax, dword ptr [0x2670588] */
        const uint32_t t68 = eax;
        const uint32_t t69 = rd32(g + (uint32_t)(0x2670588u));
        /* 47f136 ja 0x47f148 */
        if (t68 > t69) {
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_47f148;
        }
        fl_z = (uint32_t)t68 == (uint32_t)t69; fl_s = ((int32_t)(uint32_t)(t68 - t69) < 0);
        goto L_47f138;
        L_47f125: COVX(0x47f125);
        /* 47f125 mov ebx, eax */
        ebx = eax;
        /* 47f127 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_47f12d;
        L_47f106: COVX(0x47f106);
        /* 47f106 add esp, 0x4 */
        const uint32_t t70 = (uint32_t)(esp + 0x4u);
        esp = t70;
        fl_z = t70 == 0; fl_s = ((int32_t)t70 < 0);
        goto L_47f109;
        L_47f148: COVX(0x47f148);
        /* 47f148 pop ebx */
        const uint32_t t71 = rd32(gp(g, esp));
        esp += 4;
        ebx = t71;
        /* 47f149 pop edi */
        const uint32_t t72 = rd32(gp(g, esp));
        esp += 4;
        edi = t72;
        /* 47f14a pop esi */
        const uint32_t t73 = rd32(gp(g, esp));
        esp += 4;
        esi = t73;
        /* 47f14b pop ebp */
        const uint32_t t74 = rd32(gp(g, esp));
        esp += 4;
        ebp = t74;
        /* 47f14c add esp, 0x18 */
        const uint32_t t75 = (uint32_t)(esp + 0x18u);
        esp = t75;
        /* 47f14f ret  */
        esp += 4;
        goto out;
        L_47f138: COVX(0x47f138);
        /* 47f138 mov ecx, 0xc */
        ecx = 0xcu;
        /* 47f13d mov esi, ebx */
        esi = ebx;
        /* 47f13f mov edi, eax */
        edi = eax;
        /* 47f141 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 47f143 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_47f148;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47f020_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47f020(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_47f020(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x47F020U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_47f020(s, g, SELF, 2), body_47f020(s, g, SELF, 1)); } else body_47f020_pc53(s, g, SELF);
    return memory;
}
/* guest 0x47F1C0 (x86c) */
static inline __attribute__((always_inline)) void body_47f1c0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47f1c0: COVX(0x47f1c0);
        /* 47f1c0 sub esp, 0x18 */
        const uint32_t t0 = (uint32_t)(esp - 0x18u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 47f1c3 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 47f1c4 mov ebp, dword ptr [esp + 0x20] */
        ebp = rd32((gp(g, esp) + 0x20));
        /* 47f1c8 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 47f1c9 mov esi, eax */
        esi = eax;
        /* 47f1cb mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 47f1ce test al, 0x20 */
        const uint32_t t4 = (((eax >> 0) & 0xFFu) & 0x20u);
        /* 47f1d0 je 0x47f1ea */
        if (t4 == 0) {
        fl_z = t4 == 0; fl_s = ((int8_t)t4 < 0);
        goto L_47f1ea;
        }
        fl_z = t4 == 0; fl_s = ((int8_t)t4 < 0);
        goto L_47f1d2;
        L_47f1ea: COVX(0x47f1ea);
        /* 47f1ea test eax, 0x8000 */
        const uint32_t t5 = (eax & 0x8000u);
        /* 47f1ef jne 0x47f2b2 */
        if (t5 != 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_47f2b2;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_47f1f5;
        L_47f1d2: COVX(0x47f1d2);
        /* 47f1d2 fld dword ptr [edi + 0x8] */
        const double t6 = (double)ldf((gp(g, edi) + 0x8));
        /* 47f1d5 pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        /* 47f1d6 fstp dword ptr [ebp] */
        stf(gp(g, ebp), (float)t6);
        /* 47f1d9 fld dword ptr [edi + 0xc] */
        const double t8 = (double)ldf((gp(g, edi) + 0xc));
        /* 47f1dc fstp dword ptr [ebp + 0x4] */
        stf((gp(g, ebp) + 0x4), (float)t8);
        /* 47f1df fld dword ptr [edi + 0x10] */
        const double t9 = (double)ldf((gp(g, edi) + 0x10));
        /* 47f1e2 fstp dword ptr [ebp + 0x8] */
        stf((gp(g, ebp) + 0x8), (float)t9);
        /* 47f1e5 pop ebp */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        ebp = t10;
        /* 47f1e6 add esp, 0x18 */
        const uint32_t t11 = (uint32_t)(esp + 0x18u);
        esp = t11;
        /* 47f1e9 ret  */
        esp += 4;
        goto out;
        L_47f2b2: COVX(0x47f2b2);
        /* 47f2b2 fld dword ptr [esi + 0x14] */
        const double t12 = (double)ldf((gp(g, esi) + 0x14));
        /* 47f2b5 lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 47f2b8 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t12);
        /* 47f2bc add eax, 0x4 */
        const uint32_t t13 = (uint32_t)(eax + 0x4u);
        eax = t13;
        /* 47f2bf fld dword ptr [eax] */
        const double t14 = (double)ldf(gp(g, eax));
        /* 47f2c1 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t14);
        /* 47f2c5 fld dword ptr [eax + 0x4] */
        const double t15 = (double)ldf((gp(g, eax) + 0x4));
        /* 47f2c8 lea eax, [edi + 0x8] */
        eax = (uint32_t)(edi + 0x8u);
        /* 47f2cb fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t15);
        /* 47f2cf add eax, 0x4 */
        const uint32_t t16 = (uint32_t)(eax + 0x4u);
        eax = t16;
        /* 47f2d2 fld dword ptr [eax - 0x4] */
        const double t17 = (double)ldf((gp(g, eax) - 0x4));
        /* 47f2d5 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t17);
        /* 47f2d9 fld dword ptr [eax] */
        const double t18 = (double)ldf(gp(g, eax));
        /* 47f2db fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t18);
        /* 47f2df fld dword ptr [eax + 0x4] */
        const double t19 = (double)ldf((gp(g, eax) + 0x4));
        /* 47f2e2 lea eax, [ebp + 0x8] */
        eax = (uint32_t)(ebp + 0x8u);
        /* 47f2e5 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t19);
        /* 47f2e9 sub eax, 0x4 */
        const uint32_t t20 = (uint32_t)(eax - 0x4u);
        const uint32_t t21 = eax;
        eax = t20;
        /* 47f2ec fld dword ptr [esp + 0x8] */
        const double t22 = (double)ldf((gp(g, esp) + 0x8));
        /* 47f2f0 fadd dword ptr [esp + 0xc] */
        const double t23 = R(t22 + (double)ldf((gp(g, esp) + 0xc)));
        /* 47f2f4 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t23);
        /* 47f2f7 fld dword ptr [esp + 0x10] */
        const double t24 = (double)ldf((gp(g, esp) + 0x10));
        /* 47f2fb fadd dword ptr [esp + 0x14] */
        const double t25 = R(t24 + (double)ldf((gp(g, esp) + 0x14)));
        /* 47f2ff fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t25);
        /* 47f301 fld dword ptr [esp + 0x18] */
        const double t26 = (double)ldf((gp(g, esp) + 0x18));
        /* 47f305 fadd dword ptr [esp + 0x1c] */
        const double t27 = R(t26 + (double)ldf((gp(g, esp) + 0x1c)));
        /* 47f309 fstp dword ptr [eax - 0x4] */
        stf((gp(g, eax) - 0x4), (float)t27);
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_47f30c;
        L_47f1f5: COVX(0x47f1f5);
        /* 47f1f5 push ebx */
        const uint32_t t28 = ebx;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 47f1f6 call 0x44b210 */
        CALL(nh_44b210, 0x44b210u, 0x47f1fbu, 0, 0);
        /* 47f1fb fld dword ptr [esi + 0x1c] */
        const double t29 = (double)ldf((gp(g, esi) + 0x1c));
        /* 47f1fe mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47f204 sub esp, 0xc */
        const uint32_t t30 = (uint32_t)(esp - 0xcu);
        const uint32_t t31 = esp;
        esp = t30;
        /* 47f207 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t29);
        /* 47f20b mov eax, ebx */
        eax = ebx;
        /* 47f20d fld dword ptr [esi + 0x18] */
        const double t32 = (double)ldf((gp(g, esi) + 0x18));
        /* 47f210 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t32);
        /* 47f214 fld dword ptr [esi + 0x14] */
        const double t33 = (double)ldf((gp(g, esi) + 0x14));
        /* 47f217 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t33);
        /* 47f21a call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x47f21fu, 0, 0);
        /* 47f21f add esp, 0xc */
        const uint32_t t34 = (uint32_t)(esp + 0xcu);
        esp = t34;
        /* 47f222 test dword ptr [edi + 0x4], 0x200 */
        const uint32_t t35 = (rd32((gp(g, edi) + 0x4)) & 0x200u);
        /* 47f229 je 0x47f25a */
        if (t35 == 0) {
        fl_z = t35 == 0; fl_s = ((int32_t)t35 < 0);
        goto L_47f25a;
        }
        fl_z = t35 == 0; fl_s = ((int32_t)t35 < 0);
        goto L_47f22b;
        L_47f30c: COVX(0x47f30c);
        /* 47f30c pop esi */
        const uint32_t t36 = rd32(gp(g, esp));
        esp += 4;
        esi = t36;
        /* 47f30d pop ebp */
        const uint32_t t37 = rd32(gp(g, esp));
        esp += 4;
        ebp = t37;
        /* 47f30e add esp, 0x18 */
        const uint32_t t38 = (uint32_t)(esp + 0x18u);
        esp = t38;
        /* 47f311 ret  */
        esp += 4;
        goto out;
        L_47f25a: COVX(0x47f25a);
        /* 47f25a mov eax, dword ptr [esi + 0x10] */
        eax = rd32((gp(g, esi) + 0x10));
        /* 47f25d test eax, eax */
        const uint32_t t39 = (eax & eax);
        /* 47f25f je 0x47f26a */
        if (t39 == 0) {
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_47f26a;
        }
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_47f261;
        L_47f22b: COVX(0x47f22b);
        /* 47f22b mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 47f22e test eax, eax */
        const uint32_t t40 = (eax & eax);
        /* 47f230 je 0x47f23b */
        if (t40 == 0) {
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_47f23b;
        }
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_47f232;
        L_47f26a: COVX(0x47f26a);
        /* 47f26a mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 47f26d test eax, eax */
        const uint32_t t41 = (eax & eax);
        /* 47f26f je 0x47f27a */
        if (t41 == 0) {
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_47f27a;
        }
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_47f271;
        L_47f261: COVX(0x47f261);
        /* 47f261 push eax */
        const uint32_t t42 = eax;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 47f262 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47f267u, 0, 0);
        /* 47f267 add esp, 0x4 */
        const uint32_t t43 = (uint32_t)(esp + 0x4u);
        esp = t43;
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_47f26a;
        L_47f23b: COVX(0x47f23b);
        /* 47f23b mov eax, dword ptr [esi + 0x10] */
        eax = rd32((gp(g, esi) + 0x10));
        /* 47f23e test eax, eax */
        const uint32_t t44 = (eax & eax);
        /* 47f240 je 0x47f24b */
        if (t44 == 0) {
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_47f24b;
        }
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_47f242;
        L_47f232: COVX(0x47f232);
        /* 47f232 push eax */
        const uint32_t t45 = eax;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 47f233 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47f238u, 0, 0);
        /* 47f238 add esp, 0x4 */
        const uint32_t t46 = (uint32_t)(esp + 0x4u);
        esp = t46;
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_47f23b;
        L_47f27a: COVX(0x47f27a);
        /* 47f27a mov esi, dword ptr [esi + 0xc] */
        esi = rd32((gp(g, esi) + 0xc));
        /* 47f27d test esi, esi */
        const uint32_t t47 = (esi & esi);
        /* 47f27f je 0x47f28a */
        if (t47 == 0) {
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_47f28a;
        }
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_47f281;
        L_47f271: COVX(0x47f271);
        /* 47f271 push eax */
        const uint32_t t48 = eax;
        esp -= 4; wr32(gp(g, esp), t48);
        /* 47f272 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47f277u, 0, 0);
        /* 47f277 add esp, 0x4 */
        const uint32_t t49 = (uint32_t)(esp + 0x4u);
        esp = t49;
        fl_z = t49 == 0; fl_s = ((int32_t)t49 < 0);
        goto L_47f27a;
        L_47f24b: COVX(0x47f24b);
        /* 47f24b mov esi, dword ptr [esi + 0x8] */
        esi = rd32((gp(g, esi) + 0x8));
        /* 47f24e test esi, esi */
        const uint32_t t50 = (esi & esi);
        /* 47f250 je 0x47f28a */
        if (t50 == 0) {
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_47f28a;
        }
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_47f252;
        L_47f242: COVX(0x47f242);
        /* 47f242 push eax */
        const uint32_t t51 = eax;
        esp -= 4; wr32(gp(g, esp), t51);
        /* 47f243 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47f248u, 0, 0);
        /* 47f248 add esp, 0x4 */
        const uint32_t t52 = (uint32_t)(esp + 0x4u);
        esp = t52;
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_47f24b;
        L_47f28a: COVX(0x47f28a);
        /* 47f28a push 0x0 */
        const uint32_t t53 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t53);
        /* 47f28c lea ecx, [edi + 0x8] */
        ecx = (uint32_t)(edi + 0x8u);
        /* 47f28f mov edx, ebp */
        edx = ebp;
        /* 47f291 mov eax, ebx */
        eax = ebx;
        /* 47f293 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x47f298u, 0, 0);
        /* 47f298 lea eax, [ebx - 0x30] */
        eax = (uint32_t)(ebx + 0xffffffd0u);
        /* 47f29b add esp, 0x4 */
        const uint32_t t54 = (uint32_t)(esp + 0x4u);
        esp = t54;
        /* 47f29e pop ebx */
        const uint32_t t55 = rd32(gp(g, esp));
        esp += 4;
        ebx = t55;
        /* 47f29f cmp eax, dword ptr [0x267053c] */
        const uint32_t t56 = eax;
        const uint32_t t57 = rd32(g + (uint32_t)(0x267053cu));
        /* 47f2a5 jb 0x47f30c */
        if (t56 < t57) {
        fl_z = (uint32_t)t56 == (uint32_t)t57; fl_s = ((int32_t)(uint32_t)(t56 - t57) < 0);
        goto L_47f30c;
        }
        fl_z = (uint32_t)t56 == (uint32_t)t57; fl_s = ((int32_t)(uint32_t)(t56 - t57) < 0);
        goto L_47f2a7;
        L_47f281: COVX(0x47f281);
        /* 47f281 push esi */
        const uint32_t t58 = esi;
        esp -= 4; wr32(gp(g, esp), t58);
        /* 47f282 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47f287u, 0, 0);
        goto L_47f287;
        L_47f252: COVX(0x47f252);
        /* 47f252 push esi */
        const uint32_t t59 = esi;
        esp -= 4; wr32(gp(g, esp), t59);
        /* 47f253 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47f258u, 0, 0);
        /* 47f258 jmp 0x47f287 */
        goto L_47f287;
        L_47f2a7: COVX(0x47f2a7);
        /* 47f2a7 pop esi */
        const uint32_t t60 = rd32(gp(g, esp));
        esp += 4;
        esi = t60;
        /* 47f2a8 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 47f2ad pop ebp */
        const uint32_t t61 = rd32(gp(g, esp));
        esp += 4;
        ebp = t61;
        /* 47f2ae add esp, 0x18 */
        const uint32_t t62 = (uint32_t)(esp + 0x18u);
        esp = t62;
        /* 47f2b1 ret  */
        esp += 4;
        goto out;
        L_47f287: COVX(0x47f287);
        /* 47f287 add esp, 0x4 */
        const uint32_t t63 = (uint32_t)(esp + 0x4u);
        esp = t63;
        fl_z = t63 == 0; fl_s = ((int32_t)t63 < 0);
        goto L_47f28a;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47f1c0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47f1c0(s, g, SELF, 0); }
static inline void cr2_sincos24(const u8 *g, uint32_t ang, float *so, float *co) {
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
    *so = (sb - sa) * w + sa;
    *co = (cb - ca) * w + ca;
}
extern int sa2v_r24x __attribute__((weak));
static __attribute__((noinline)) void *nh_47f1c0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x47F1C0U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) {
        if (__builtin_expect(sa2v_coll_resp2 == 1 && &sa2v_r24x && sa2v_r24x == 3, 1)) {
            const uint32_t esi = rd32(s + N_EAX), edi = rd32(s + N_EDI), esp0 = rd32(s + N_ESP);
            const uint32_t out = rd32(g + esp0 + 4u);
            const uint32_t fl = rd32(g + edi + 4u);
            float vx = ldf(g + edi + 8u), vy = ldf(g + edi + 12u), vz = ldf(g + edi + 16u);
            if (fl & 0x20u) {
                stf(g + out, vx); stf(g + out + 4u, vy); stf(g + out + 8u, vz);
                wr32(s + N_ESP, esp0 + 4u); return memory;
            }
            const float px = ldf(g + esi + 0x14u), py = ldf(g + esi + 0x18u), pz = ldf(g + esi + 0x1Cu);
            if (!(fl & 0x8000u) && (vx != 0.0f || vy != 0.0f || vz != 0.0f)) {
                const uint32_t rx = rd32(g + esi + 0x08u), ry = rd32(g + esi + 0x0Cu), rz = rd32(g + esi + 0x10u);
                if (rx | ry | rz) {
                    float sn, cs, t;
                    if (fl & 0x200u) {
                        /* M = T * Ry * Rz * Rx -> v' = Ry * (Rz * (Rx * v)) */
                        if (rx) { cr2_sincos24(g, rx, &sn, &cs); t = cs * vy - sn * vz; vz = sn * vy + cs * vz; vy = t; }
                        if (rz) { cr2_sincos24(g, rz, &sn, &cs); t = cs * vx - sn * vy; vy = sn * vx + cs * vy; vx = t; }
                        if (ry) { cr2_sincos24(g, ry, &sn, &cs); t = cs * vx + sn * vz; vz = -sn * vx + cs * vz; vx = t; }
                    } else {
                        /* M = T * Rz * Rx * Ry -> v' = Rz * (Rx * (Ry * v)) */
                        if (ry) { cr2_sincos24(g, ry, &sn, &cs); t = cs * vx + sn * vz; vz = -sn * vx + cs * vz; vx = t; }
                        if (rx) { cr2_sincos24(g, rx, &sn, &cs); t = cs * vy - sn * vz; vz = sn * vy + cs * vz; vy = t; }
                        if (rz) { cr2_sincos24(g, rz, &sn, &cs); t = cs * vx - sn * vy; vy = sn * vx + cs * vy; vx = t; }
                    }
                }
            }
            stf(g + out, px + vx); stf(g + out + 4u, py + vy); stf(g + out + 8u, pz + vz);
            wr32(s + N_ESP, esp0 + 4u); return memory;
        }
        LEAN_DISPATCH(LEAN_G_COLL2, body_47f1c0(s, g, SELF, 2), body_47f1c0(s, g, SELF, 1));
    } else body_47f1c0_pc53(s, g, SELF);
    return memory;
}
/* guest 0x47F430 (x86c) */
static inline __attribute__((always_inline)) void body_47f430(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47f430: COVX(0x47f430);
        /* 47f430 sub esp, 0xc */
        const uint32_t t0 = (uint32_t)(esp - 0xcu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 47f433 fld dword ptr [0x8af004] */
        const double t2 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 47f439 push ebx */
        const uint32_t t3 = ebx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 47f43a mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47f440 fst dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t2);
        /* 47f444 fld1  */
        /* 47f446 push ebp */
        const uint32_t t4 = ebp;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 47f447 mov ebp, dword ptr [esp + 0x18] */
        ebp = rd32((gp(g, esp) + 0x18));
        /* 47f44b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)1.0);
        /* 47f44f push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 47f450 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 47f451 lea edi, [ebx + 0x30] */
        edi = (uint32_t)(ebx + 0x30u);
        /* 47f454 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t2);
        /* 47f458 mov esi, eax */
        esi = eax;
        /* 47f45a cmp edi, dword ptr [0x2670588] */
        const uint32_t t7 = edi;
        const uint32_t t8 = rd32(g + (uint32_t)(0x2670588u));
        /* 47f460 ja 0x47f47a */
        if (t7 > t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_47f47a;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_47f462;
        L_47f47a: COVX(0x47f47a);
        /* 47f47a fld dword ptr [esi + 0x1c] */
        const double t9 = (double)ldf((gp(g, esi) + 0x1c));
        /* 47f47d sub esp, 0xc */
        const uint32_t t10 = (uint32_t)(esp - 0xcu);
        const uint32_t t11 = esp;
        esp = t10;
        /* 47f480 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t9);
        /* 47f484 mov eax, ebx */
        eax = ebx;
        /* 47f486 fld dword ptr [esi + 0x18] */
        const double t12 = (double)ldf((gp(g, esi) + 0x18));
        /* 47f489 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t12);
        /* 47f48d fld dword ptr [esi + 0x14] */
        const double t13 = (double)ldf((gp(g, esi) + 0x14));
        /* 47f490 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t13);
        /* 47f493 call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x47f498u, 0, 0);
        /* 47f498 mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 47f49b add esp, 0xc */
        const uint32_t t14 = (uint32_t)(esp + 0xcu);
        esp = t14;
        /* 47f49e test eax, 0x200 */
        const uint32_t t15 = (eax & 0x200u);
        /* 47f4a3 je 0x47f50f */
        if (t15 == 0) {
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_47f50f;
        }
        fl_z = t15 == 0; fl_s = ((int32_t)t15 < 0);
        goto L_47f4a5;
        L_47f462: COVX(0x47f462);
        /* 47f462 push 0x30 */
        const uint32_t t16 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 47f464 push 0x25f02a0 */
        const uint32_t t17 = 0x25f02a0u;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 47f469 push edi */
        const uint32_t t18 = edi;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 47f46a call 0x7a62f0 */
        CALL(sub_7a62f0, 0x7a62f0u, 0x47f46fu, 0, 0);
        /* 47f46f mov ebx, edi */
        ebx = edi;
        /* 47f471 add esp, 0xc */
        const uint32_t t19 = (uint32_t)(esp + 0xcu);
        esp = t19;
        /* 47f474 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_47f47a;
        L_47f50f: COVX(0x47f50f);
        /* 47f50f test al, 0x20 */
        const uint32_t t20 = (((eax >> 0) & 0xFFu) & 0x20u);
        /* 47f511 jne 0x47f54a */
        if (t20 != 0) {
        fl_z = t20 == 0; fl_s = ((int8_t)t20 < 0);
        goto L_47f54a;
        }
        fl_z = t20 == 0; fl_s = ((int8_t)t20 < 0);
        goto L_47f513;
        L_47f4a5: COVX(0x47f4a5);
        /* 47f4a5 test al, 0x20 */
        const uint32_t t21 = (((eax >> 0) & 0xFFu) & 0x20u);
        /* 47f4a7 jne 0x47f4e0 */
        if (t21 != 0) {
        fl_z = t21 == 0; fl_s = ((int8_t)t21 < 0);
        goto L_47f4e0;
        }
        fl_z = t21 == 0; fl_s = ((int8_t)t21 < 0);
        goto L_47f4a9;
        L_47f54a: COVX(0x47f54a);
        /* 47f54a mov eax, dword ptr [ebp + 0x2c] */
        eax = rd32((gp(g, ebp) + 0x2c));
        /* 47f54d test eax, eax */
        const uint32_t t22 = (eax & eax);
        /* 47f54f je 0x47f55a */
        if (t22 == 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_47f55a;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_47f551;
        L_47f513: COVX(0x47f513);
        /* 47f513 test eax, 0x8000 */
        const uint32_t t23 = (eax & 0x8000u);
        /* 47f518 jne 0x47f54a */
        if (t23 != 0) {
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_47f54a;
        }
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_47f51a;
        L_47f4e0: COVX(0x47f4e0);
        /* 47f4e0 mov eax, dword ptr [ebp + 0x28] */
        eax = rd32((gp(g, ebp) + 0x28));
        /* 47f4e3 test eax, eax */
        const uint32_t t24 = (eax & eax);
        /* 47f4e5 je 0x47f4f0 */
        if (t24 == 0) {
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_47f4f0;
        }
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_47f4e7;
        L_47f4a9: COVX(0x47f4a9);
        /* 47f4a9 test eax, 0x8000 */
        const uint32_t t25 = (eax & 0x8000u);
        /* 47f4ae jne 0x47f4e0 */
        if (t25 != 0) {
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_47f4e0;
        }
        fl_z = t25 == 0; fl_s = ((int32_t)t25 < 0);
        goto L_47f4b0;
        L_47f55a: COVX(0x47f55a);
        /* 47f55a mov eax, dword ptr [ebp + 0x24] */
        eax = rd32((gp(g, ebp) + 0x24));
        /* 47f55d test eax, eax */
        const uint32_t t26 = (eax & eax);
        /* 47f55f je 0x47f56a */
        if (t26 == 0) {
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_47f56a;
        }
        fl_z = t26 == 0; fl_s = ((int32_t)t26 < 0);
        goto L_47f561;
        L_47f551: COVX(0x47f551);
        /* 47f551 push eax */
        const uint32_t t27 = eax;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 47f552 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47f557u, 0, 0);
        /* 47f557 add esp, 0x4 */
        const uint32_t t28 = (uint32_t)(esp + 0x4u);
        esp = t28;
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_47f55a;
        L_47f51a: COVX(0x47f51a);
        /* 47f51a mov eax, dword ptr [esi + 0x10] */
        eax = rd32((gp(g, esi) + 0x10));
        /* 47f51d test eax, eax */
        const uint32_t t29 = (eax & eax);
        /* 47f51f je 0x47f52a */
        if (t29 == 0) {
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_47f52a;
        }
        fl_z = t29 == 0; fl_s = ((int32_t)t29 < 0);
        goto L_47f521;
        L_47f4f0: COVX(0x47f4f0);
        /* 47f4f0 mov eax, dword ptr [ebp + 0x2c] */
        eax = rd32((gp(g, ebp) + 0x2c));
        /* 47f4f3 test eax, eax */
        const uint32_t t30 = (eax & eax);
        /* 47f4f5 je 0x47f500 */
        if (t30 == 0) {
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_47f500;
        }
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_47f4f7;
        L_47f4e7: COVX(0x47f4e7);
        /* 47f4e7 push eax */
        const uint32_t t31 = eax;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 47f4e8 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47f4edu, 0, 0);
        /* 47f4ed add esp, 0x4 */
        const uint32_t t32 = (uint32_t)(esp + 0x4u);
        esp = t32;
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_47f4f0;
        L_47f4b0: COVX(0x47f4b0);
        /* 47f4b0 mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 47f4b3 test eax, eax */
        const uint32_t t33 = (eax & eax);
        /* 47f4b5 je 0x47f4c0 */
        if (t33 == 0) {
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_47f4c0;
        }
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_47f4b7;
        L_47f56a: COVX(0x47f56a);
        /* 47f56a mov eax, dword ptr [ebp + 0x28] */
        eax = rd32((gp(g, ebp) + 0x28));
        /* 47f56d test eax, eax */
        const uint32_t t34 = (eax & eax);
        /* 47f56f je 0x47f57a */
        if (t34 == 0) {
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_47f57a;
        }
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_47f571;
        L_47f561: COVX(0x47f561);
        /* 47f561 push eax */
        const uint32_t t35 = eax;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 47f562 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47f567u, 0, 0);
        /* 47f567 add esp, 0x4 */
        const uint32_t t36 = (uint32_t)(esp + 0x4u);
        esp = t36;
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_47f56a;
        L_47f52a: COVX(0x47f52a);
        /* 47f52a mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 47f52d test eax, eax */
        const uint32_t t37 = (eax & eax);
        /* 47f52f je 0x47f53a */
        if (t37 == 0) {
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_47f53a;
        }
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_47f531;
        L_47f521: COVX(0x47f521);
        /* 47f521 push eax */
        const uint32_t t38 = eax;
        esp -= 4; wr32(gp(g, esp), t38);
        /* 47f522 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47f527u, 0, 0);
        /* 47f527 add esp, 0x4 */
        const uint32_t t39 = (uint32_t)(esp + 0x4u);
        esp = t39;
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_47f52a;
        L_47f500: COVX(0x47f500);
        /* 47f500 mov eax, dword ptr [ebp + 0x24] */
        eax = rd32((gp(g, ebp) + 0x24));
        /* 47f503 test eax, eax */
        const uint32_t t40 = (eax & eax);
        /* 47f505 je 0x47f57a */
        if (t40 == 0) {
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_47f57a;
        }
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_47f507;
        L_47f4f7: COVX(0x47f4f7);
        /* 47f4f7 push eax */
        const uint32_t t41 = eax;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 47f4f8 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47f4fdu, 0, 0);
        /* 47f4fd add esp, 0x4 */
        const uint32_t t42 = (uint32_t)(esp + 0x4u);
        esp = t42;
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_47f500;
        L_47f4c0: COVX(0x47f4c0);
        /* 47f4c0 mov eax, dword ptr [esi + 0x10] */
        eax = rd32((gp(g, esi) + 0x10));
        /* 47f4c3 test eax, eax */
        const uint32_t t43 = (eax & eax);
        /* 47f4c5 je 0x47f4d0 */
        if (t43 == 0) {
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_47f4d0;
        }
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_47f4c7;
        L_47f4b7: COVX(0x47f4b7);
        /* 47f4b7 push eax */
        const uint32_t t44 = eax;
        esp -= 4; wr32(gp(g, esp), t44);
        /* 47f4b8 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47f4bdu, 0, 0);
        /* 47f4bd add esp, 0x4 */
        const uint32_t t45 = (uint32_t)(esp + 0x4u);
        esp = t45;
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_47f4c0;
        L_47f57a: COVX(0x47f57a);
        /* 47f57a mov edx, dword ptr [esp + 0x24] */
        edx = rd32((gp(g, esp) + 0x24));
        /* 47f57e lea eax, [esp + 0x10] */
        eax = (uint32_t)(esp + 0x10u);
        /* 47f582 mov ecx, ebx */
        ecx = ebx;
        /* 47f584 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x47f589u, 0, 0);
        /* 47f589 pop edi */
        const uint32_t t46 = rd32(gp(g, esp));
        esp += 4;
        edi = t46;
        /* 47f58a pop esi */
        const uint32_t t47 = rd32(gp(g, esp));
        esp += 4;
        esi = t47;
        /* 47f58b lea eax, [ebx - 0x30] */
        eax = (uint32_t)(ebx + 0xffffffd0u);
        /* 47f58e pop ebp */
        const uint32_t t48 = rd32(gp(g, esp));
        esp += 4;
        ebp = t48;
        /* 47f58f pop ebx */
        const uint32_t t49 = rd32(gp(g, esp));
        esp += 4;
        ebx = t49;
        /* 47f590 cmp eax, dword ptr [0x267053c] */
        const uint32_t t50 = eax;
        const uint32_t t51 = rd32(g + (uint32_t)(0x267053cu));
        /* 47f596 jb 0x47f59d */
        if (t50 < t51) {
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_47f59d;
        }
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_47f598;
        L_47f571: COVX(0x47f571);
        /* 47f571 push eax */
        const uint32_t t52 = eax;
        esp -= 4; wr32(gp(g, esp), t52);
        /* 47f572 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47f577u, 0, 0);
        goto L_47f577;
        L_47f53a: COVX(0x47f53a);
        /* 47f53a mov esi, dword ptr [esi + 0xc] */
        esi = rd32((gp(g, esi) + 0xc));
        /* 47f53d test esi, esi */
        const uint32_t t53 = (esi & esi);
        /* 47f53f je 0x47f54a */
        if (t53 == 0) {
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_47f54a;
        }
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_47f541;
        L_47f531: COVX(0x47f531);
        /* 47f531 push eax */
        const uint32_t t54 = eax;
        esp -= 4; wr32(gp(g, esp), t54);
        /* 47f532 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47f537u, 0, 0);
        /* 47f537 add esp, 0x4 */
        const uint32_t t55 = (uint32_t)(esp + 0x4u);
        esp = t55;
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_47f53a;
        L_47f507: COVX(0x47f507);
        /* 47f507 push eax */
        const uint32_t t56 = eax;
        esp -= 4; wr32(gp(g, esp), t56);
        /* 47f508 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47f50du, 0, 0);
        /* 47f50d jmp 0x47f577 */
        goto L_47f577;
        L_47f4d0: COVX(0x47f4d0);
        /* 47f4d0 mov esi, dword ptr [esi + 0x8] */
        esi = rd32((gp(g, esi) + 0x8));
        /* 47f4d3 test esi, esi */
        const uint32_t t57 = (esi & esi);
        /* 47f4d5 je 0x47f4e0 */
        if (t57 == 0) {
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_47f4e0;
        }
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_47f4d7;
        L_47f4c7: COVX(0x47f4c7);
        /* 47f4c7 push eax */
        const uint32_t t58 = eax;
        esp -= 4; wr32(gp(g, esp), t58);
        /* 47f4c8 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47f4cdu, 0, 0);
        /* 47f4cd add esp, 0x4 */
        const uint32_t t59 = (uint32_t)(esp + 0x4u);
        esp = t59;
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_47f4d0;
        L_47f59d: COVX(0x47f59d);
        /* 47f59d add esp, 0xc */
        const uint32_t t60 = (uint32_t)(esp + 0xcu);
        esp = t60;
        /* 47f5a0 ret  */
        esp += 4;
        goto out;
        L_47f598: COVX(0x47f598);
        /* 47f598 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_47f59d;
        L_47f577: COVX(0x47f577);
        /* 47f577 add esp, 0x4 */
        const uint32_t t61 = (uint32_t)(esp + 0x4u);
        esp = t61;
        fl_z = t61 == 0; fl_s = ((int32_t)t61 < 0);
        goto L_47f57a;
        L_47f541: COVX(0x47f541);
        /* 47f541 push esi */
        const uint32_t t62 = esi;
        esp -= 4; wr32(gp(g, esp), t62);
        /* 47f542 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47f547u, 0, 0);
        /* 47f547 add esp, 0x4 */
        const uint32_t t63 = (uint32_t)(esp + 0x4u);
        esp = t63;
        fl_z = t63 == 0; fl_s = ((int32_t)t63 < 0);
        goto L_47f54a;
        L_47f4d7: COVX(0x47f4d7);
        /* 47f4d7 push esi */
        const uint32_t t64 = esi;
        esp -= 4; wr32(gp(g, esp), t64);
        /* 47f4d8 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47f4ddu, 0, 0);
        /* 47f4dd add esp, 0x4 */
        const uint32_t t65 = (uint32_t)(esp + 0x4u);
        esp = t65;
        fl_z = t65 == 0; fl_s = ((int32_t)t65 < 0);
        goto L_47f4e0;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47f430_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47f430(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_47f430(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x47F430U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_47f430(s, g, SELF, 2), body_47f430(s, g, SELF, 1)); } else body_47f430_pc53(s, g, SELF);
    return memory;
}
/* guest 0x47EEC0 (x86c) */
static inline __attribute__((always_inline)) void body_47eec0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47eec0: COVX(0x47eec0);
        /* 47eec0 sub esp, 0x18 */
        const uint32_t t0 = (uint32_t)(esp - 0x18u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 47eec3 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 47eec4 mov ebp, dword ptr [esp + 0x20] */
        ebp = rd32((gp(g, esp) + 0x20));
        /* 47eec8 push esi */
        const uint32_t t3 = esi;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 47eec9 mov esi, eax */
        esi = eax;
        /* 47eecb mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 47eece test al, 0x20 */
        const uint32_t t4 = (((eax >> 0) & 0xFFu) & 0x20u);
        /* 47eed0 je 0x47eeef */
        if (t4 == 0) {
        fl_z = t4 == 0; fl_s = ((int8_t)t4 < 0);
        goto L_47eeef;
        }
        fl_z = t4 == 0; fl_s = ((int8_t)t4 < 0);
        goto L_47eed2;
        L_47eeef: COVX(0x47eeef);
        /* 47eeef test eax, 0x8000 */
        const uint32_t t5 = (eax & 0x8000u);
        /* 47eef4 jne 0x47efb7 */
        if (t5 != 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_47efb7;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_47eefa;
        L_47eed2: COVX(0x47eed2);
        /* 47eed2 fld dword ptr [edi + 0x8] */
        const double t6 = (double)ldf((gp(g, edi) + 0x8));
        /* 47eed5 lea eax, [edi + 0x8] */
        eax = (uint32_t)(edi + 0x8u);
        /* 47eed8 fstp dword ptr [ebp] */
        stf(gp(g, ebp), (float)t6);
        /* 47eedb add eax, 0x4 */
        const uint32_t t7 = (uint32_t)(eax + 0x4u);
        eax = t7;
        /* 47eede fld dword ptr [eax] */
        const double t8 = (double)ldf(gp(g, eax));
        /* 47eee0 pop esi */
        const uint32_t t9 = rd32(gp(g, esp));
        esp += 4;
        esi = t9;
        /* 47eee1 fstp dword ptr [ebp + 0x4] */
        stf((gp(g, ebp) + 0x4), (float)t8);
        /* 47eee4 fld dword ptr [eax + 0x4] */
        const double t10 = (double)ldf((gp(g, eax) + 0x4));
        /* 47eee7 fstp dword ptr [ebp + 0x8] */
        stf((gp(g, ebp) + 0x8), (float)t10);
        /* 47eeea pop ebp */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        ebp = t11;
        /* 47eeeb add esp, 0x18 */
        const uint32_t t12 = (uint32_t)(esp + 0x18u);
        esp = t12;
        /* 47eeee ret  */
        esp += 4;
        goto out;
        L_47efb7: COVX(0x47efb7);
        /* 47efb7 fld dword ptr [esi + 0x14] */
        const double t13 = (double)ldf((gp(g, esi) + 0x14));
        /* 47efba lea eax, [esi + 0x14] */
        eax = (uint32_t)(esi + 0x14u);
        /* 47efbd fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t13);
        /* 47efc1 add eax, 0x4 */
        const uint32_t t14 = (uint32_t)(eax + 0x4u);
        eax = t14;
        /* 47efc4 fld dword ptr [eax] */
        const double t15 = (double)ldf(gp(g, eax));
        /* 47efc6 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t15);
        /* 47efca fld dword ptr [eax + 0x4] */
        const double t16 = (double)ldf((gp(g, eax) + 0x4));
        /* 47efcd lea eax, [edi + 0x8] */
        eax = (uint32_t)(edi + 0x8u);
        /* 47efd0 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t16);
        /* 47efd4 add eax, 0x4 */
        const uint32_t t17 = (uint32_t)(eax + 0x4u);
        eax = t17;
        /* 47efd7 fld dword ptr [eax - 0x4] */
        const double t18 = (double)ldf((gp(g, eax) - 0x4));
        /* 47efda fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t18);
        /* 47efde fld dword ptr [eax] */
        const double t19 = (double)ldf(gp(g, eax));
        /* 47efe0 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t19);
        /* 47efe4 fld dword ptr [eax + 0x4] */
        const double t20 = (double)ldf((gp(g, eax) + 0x4));
        /* 47efe7 lea eax, [ebp + 0x8] */
        eax = (uint32_t)(ebp + 0x8u);
        /* 47efea fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t20);
        /* 47efee sub eax, 0x4 */
        const uint32_t t21 = (uint32_t)(eax - 0x4u);
        const uint32_t t22 = eax;
        eax = t21;
        /* 47eff1 fld dword ptr [esp + 0x8] */
        const double t23 = (double)ldf((gp(g, esp) + 0x8));
        /* 47eff5 fadd dword ptr [esp + 0xc] */
        const double t24 = R(t23 + (double)ldf((gp(g, esp) + 0xc)));
        /* 47eff9 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t24);
        /* 47effc fld dword ptr [esp + 0x10] */
        const double t25 = (double)ldf((gp(g, esp) + 0x10));
        /* 47f000 fadd dword ptr [esp + 0x14] */
        const double t26 = R(t25 + (double)ldf((gp(g, esp) + 0x14)));
        /* 47f004 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t26);
        /* 47f006 fld dword ptr [esp + 0x18] */
        const double t27 = (double)ldf((gp(g, esp) + 0x18));
        /* 47f00a fadd dword ptr [esp + 0x1c] */
        const double t28 = R(t27 + (double)ldf((gp(g, esp) + 0x1c)));
        /* 47f00e fstp dword ptr [eax - 0x4] */
        stf((gp(g, eax) - 0x4), (float)t28);
        fl_z = t21 == 0; fl_s = ((int32_t)t21 < 0);
        goto L_47f011;
        L_47eefa: COVX(0x47eefa);
        /* 47eefa push ebx */
        const uint32_t t29 = ebx;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 47eefb call 0x44b210 */
        CALL(nh_44b210, 0x44b210u, 0x47ef00u, 0, 0);
        /* 47ef00 fld dword ptr [esi + 0x1c] */
        const double t30 = (double)ldf((gp(g, esi) + 0x1c));
        /* 47ef03 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47ef09 sub esp, 0xc */
        const uint32_t t31 = (uint32_t)(esp - 0xcu);
        const uint32_t t32 = esp;
        esp = t31;
        /* 47ef0c fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t30);
        /* 47ef10 mov eax, ebx */
        eax = ebx;
        /* 47ef12 fld dword ptr [esi + 0x18] */
        const double t33 = (double)ldf((gp(g, esi) + 0x18));
        /* 47ef15 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t33);
        /* 47ef19 fld dword ptr [esi + 0x14] */
        const double t34 = (double)ldf((gp(g, esi) + 0x14));
        /* 47ef1c fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t34);
        /* 47ef1f call 0x427470 */
        CALL(sub_427470, 0x427470u, 0x47ef24u, 0, 0);
        /* 47ef24 add esp, 0xc */
        const uint32_t t35 = (uint32_t)(esp + 0xcu);
        esp = t35;
        /* 47ef27 test dword ptr [edi + 0x4], 0x200 */
        const uint32_t t36 = (rd32((gp(g, edi) + 0x4)) & 0x200u);
        /* 47ef2e je 0x47ef5f */
        if (t36 == 0) {
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_47ef5f;
        }
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_47ef30;
        L_47f011: COVX(0x47f011);
        /* 47f011 pop esi */
        const uint32_t t37 = rd32(gp(g, esp));
        esp += 4;
        esi = t37;
        /* 47f012 pop ebp */
        const uint32_t t38 = rd32(gp(g, esp));
        esp += 4;
        ebp = t38;
        /* 47f013 add esp, 0x18 */
        const uint32_t t39 = (uint32_t)(esp + 0x18u);
        esp = t39;
        /* 47f016 ret  */
        esp += 4;
        goto out;
        L_47ef5f: COVX(0x47ef5f);
        /* 47ef5f mov eax, dword ptr [esi + 0x10] */
        eax = rd32((gp(g, esi) + 0x10));
        /* 47ef62 test eax, eax */
        const uint32_t t40 = (eax & eax);
        /* 47ef64 je 0x47ef6f */
        if (t40 == 0) {
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_47ef6f;
        }
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_47ef66;
        L_47ef30: COVX(0x47ef30);
        /* 47ef30 mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 47ef33 test eax, eax */
        const uint32_t t41 = (eax & eax);
        /* 47ef35 je 0x47ef40 */
        if (t41 == 0) {
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_47ef40;
        }
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_47ef37;
        L_47ef6f: COVX(0x47ef6f);
        /* 47ef6f mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 47ef72 test eax, eax */
        const uint32_t t42 = (eax & eax);
        /* 47ef74 je 0x47ef7f */
        if (t42 == 0) {
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_47ef7f;
        }
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_47ef76;
        L_47ef66: COVX(0x47ef66);
        /* 47ef66 push eax */
        const uint32_t t43 = eax;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 47ef67 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47ef6cu, 0, 0);
        /* 47ef6c add esp, 0x4 */
        const uint32_t t44 = (uint32_t)(esp + 0x4u);
        esp = t44;
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_47ef6f;
        L_47ef40: COVX(0x47ef40);
        /* 47ef40 mov eax, dword ptr [esi + 0x10] */
        eax = rd32((gp(g, esi) + 0x10));
        /* 47ef43 test eax, eax */
        const uint32_t t45 = (eax & eax);
        /* 47ef45 je 0x47ef50 */
        if (t45 == 0) {
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_47ef50;
        }
        fl_z = t45 == 0; fl_s = ((int32_t)t45 < 0);
        goto L_47ef47;
        L_47ef37: COVX(0x47ef37);
        /* 47ef37 push eax */
        const uint32_t t46 = eax;
        esp -= 4; wr32(gp(g, esp), t46);
        /* 47ef38 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47ef3du, 0, 0);
        /* 47ef3d add esp, 0x4 */
        const uint32_t t47 = (uint32_t)(esp + 0x4u);
        esp = t47;
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_47ef40;
        L_47ef7f: COVX(0x47ef7f);
        /* 47ef7f mov esi, dword ptr [esi + 0xc] */
        esi = rd32((gp(g, esi) + 0xc));
        /* 47ef82 test esi, esi */
        const uint32_t t48 = (esi & esi);
        /* 47ef84 je 0x47ef8f */
        if (t48 == 0) {
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_47ef8f;
        }
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_47ef86;
        L_47ef76: COVX(0x47ef76);
        /* 47ef76 push eax */
        const uint32_t t49 = eax;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 47ef77 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47ef7cu, 0, 0);
        /* 47ef7c add esp, 0x4 */
        const uint32_t t50 = (uint32_t)(esp + 0x4u);
        esp = t50;
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_47ef7f;
        L_47ef50: COVX(0x47ef50);
        /* 47ef50 mov esi, dword ptr [esi + 0x8] */
        esi = rd32((gp(g, esi) + 0x8));
        /* 47ef53 test esi, esi */
        const uint32_t t51 = (esi & esi);
        /* 47ef55 je 0x47ef8f */
        if (t51 == 0) {
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_47ef8f;
        }
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_47ef57;
        L_47ef47: COVX(0x47ef47);
        /* 47ef47 push eax */
        const uint32_t t52 = eax;
        esp -= 4; wr32(gp(g, esp), t52);
        /* 47ef48 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47ef4du, 0, 0);
        /* 47ef4d add esp, 0x4 */
        const uint32_t t53 = (uint32_t)(esp + 0x4u);
        esp = t53;
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_47ef50;
        L_47ef8f: COVX(0x47ef8f);
        /* 47ef8f push 0x0 */
        const uint32_t t54 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t54);
        /* 47ef91 lea ecx, [edi + 0x8] */
        ecx = (uint32_t)(edi + 0x8u);
        /* 47ef94 mov edx, ebp */
        edx = ebp;
        /* 47ef96 mov eax, ebx */
        eax = ebx;
        /* 47ef98 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x47ef9du, 0, 0);
        /* 47ef9d lea eax, [ebx - 0x30] */
        eax = (uint32_t)(ebx + 0xffffffd0u);
        /* 47efa0 add esp, 0x4 */
        const uint32_t t55 = (uint32_t)(esp + 0x4u);
        esp = t55;
        /* 47efa3 pop ebx */
        const uint32_t t56 = rd32(gp(g, esp));
        esp += 4;
        ebx = t56;
        /* 47efa4 cmp eax, dword ptr [0x267053c] */
        const uint32_t t57 = eax;
        const uint32_t t58 = rd32(g + (uint32_t)(0x267053cu));
        /* 47efaa jb 0x47f011 */
        if (t57 < t58) {
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_47f011;
        }
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_47efac;
        L_47ef86: COVX(0x47ef86);
        /* 47ef86 push esi */
        const uint32_t t59 = esi;
        esp -= 4; wr32(gp(g, esp), t59);
        /* 47ef87 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47ef8cu, 0, 0);
        goto L_47ef8c;
        L_47ef57: COVX(0x47ef57);
        /* 47ef57 push esi */
        const uint32_t t60 = esi;
        esp -= 4; wr32(gp(g, esp), t60);
        /* 47ef58 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47ef5du, 0, 0);
        /* 47ef5d jmp 0x47ef8c */
        goto L_47ef8c;
        L_47efac: COVX(0x47efac);
        /* 47efac pop esi */
        const uint32_t t61 = rd32(gp(g, esp));
        esp += 4;
        esi = t61;
        /* 47efad mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 47efb2 pop ebp */
        const uint32_t t62 = rd32(gp(g, esp));
        esp += 4;
        ebp = t62;
        /* 47efb3 add esp, 0x18 */
        const uint32_t t63 = (uint32_t)(esp + 0x18u);
        esp = t63;
        /* 47efb6 ret  */
        esp += 4;
        goto out;
        L_47ef8c: COVX(0x47ef8c);
        /* 47ef8c add esp, 0x4 */
        const uint32_t t64 = (uint32_t)(esp + 0x4u);
        esp = t64;
        fl_z = t64 == 0; fl_s = ((int32_t)t64 < 0);
        goto L_47ef8f;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47eec0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47eec0(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_47eec0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x47EEC0U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_47eec0(s, g, SELF, 2), body_47eec0(s, g, SELF, 1)); } else body_47eec0_pc53(s, g, SELF);
    return memory;
}
/* guest 0x480C50 (x86c) */
static inline __attribute__((always_inline)) void body_480c50(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_480c50: COVX(0x480c50);
        /* 480c50 sub esp, 0x94 */
        const uint32_t t0 = (uint32_t)(esp - 0x94u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 480c56 mov eax, dword ptr [esp + 0x98] */
        eax = rd32((gp(g, esp) + 0x98));
        /* 480c5d mov eax, dword ptr [eax + 0x34] */
        eax = rd32((gp(g, eax) + 0x34));
        /* 480c60 mov edx, dword ptr [eax + 0x2c] */
        edx = rd32((gp(g, eax) + 0x2c));
        /* 480c63 mov ecx, dword ptr [esp + 0xa0] */
        ecx = rd32((gp(g, esp) + 0xa0));
        /* 480c6a push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 480c6b mov ebx, dword ptr [esp + 0xa0] */
        ebx = rd32((gp(g, esp) + 0xa0));
        /* 480c72 fld dword ptr [ebx + 0x14] */
        const double t3 = (double)ldf((gp(g, ebx) + 0x14));
        /* 480c75 push ebp */
        const uint32_t t4 = ebp;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 480c76 mov ebp, dword ptr [esp + 0xac] */
        ebp = rd32((gp(g, esp) + 0xac));
        /* 480c7d fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t3);
        /* 480c81 fld dword ptr [ebp + 0x14] */
        const double t5 = (double)ldf((gp(g, ebp) + 0x14));
        /* 480c84 push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 480c85 mov esi, dword ptr [ecx + 0x34] */
        esi = rd32((gp(g, ecx) + 0x34));
        /* 480c88 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t5);
        /* 480c8c fld dword ptr [ebx + 0x18] */
        const double t7 = (double)ldf((gp(g, ebx) + 0x18));
        /* 480c8f mov ecx, dword ptr [esi + 0x2c] */
        ecx = rd32((gp(g, esi) + 0x2c));
        /* 480c92 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t7);
        /* 480c96 mov dword ptr [esp + 0x34], edx */
        wr32((gp(g, esp) + 0x34), edx);
        /* 480c9a fld dword ptr [ebp + 0x18] */
        const double t8 = (double)ldf((gp(g, ebp) + 0x18));
        /* 480c9d push edi */
        const uint32_t t9 = edi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 480c9e fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t8);
        /* 480ca2 lea edx, [esp + 0x5c] */
        edx = (uint32_t)(esp + 0x5cu);
        /* 480ca6 fld dword ptr [ebx + 0x1c] */
        const double t10 = (double)ldf((gp(g, ebx) + 0x1c));
        /* 480ca9 push edx */
        const uint32_t t11 = edx;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 480caa mov edi, ebx */
        edi = ebx;
        /* 480cac fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t10);
        /* 480cb0 mov dword ptr [esp + 0x4c], eax */
        wr32((gp(g, esp) + 0x4c), eax);
        /* 480cb4 mov dword ptr [esp + 0x28], esi */
        wr32((gp(g, esp) + 0x28), esi);
        /* 480cb8 mov dword ptr [esp + 0x38], ecx */
        wr32((gp(g, esp) + 0x38), ecx);
        /* 480cbc call 0x47eec0 */
        CALL(nh_47eec0, 0x47eec0u, 0x480cc1u, 0, 0);
        /* 480cc1 add esp, 0x4 */
        const uint32_t t12 = (uint32_t)(esp + 0x4u);
        esp = t12;
        /* 480cc4 lea eax, [esp + 0x3c] */
        eax = (uint32_t)(esp + 0x3cu);
        /* 480cc8 push eax */
        const uint32_t t13 = eax;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 480cc9 push ebp */
        const uint32_t t14 = ebp;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 480cca mov eax, esi */
        eax = esi;
        /* 480ccc call 0x47f430 */
        CALL(nh_47f430, 0x47f430u, 0x480cd1u, 0, 0);
        /* 480cd1 lea ecx, [esp + 0x54] */
        ecx = (uint32_t)(esp + 0x54u);
        /* 480cd5 push ecx */
        const uint32_t t15 = ecx;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 480cd6 mov edi, ebp */
        edi = ebp;
        /* 480cd8 mov eax, esi */
        eax = esi;
        /* 480cda call 0x47f1c0 */
        CALL(nh_47f1c0, 0x47f1c0u, 0x480cdfu, 0, 0);
        /* 480cdf fld dword ptr [esp + 0x3c] */
        const double t16 = (double)ldf((gp(g, esp) + 0x3c));
        /* 480ce3 fadd dword ptr [esp + 0x34] */
        const double t17 = R(t16 + (double)ldf((gp(g, esp) + 0x34)));
        /* 480ce7 add esp, 0xc */
        const uint32_t t18 = (uint32_t)(esp + 0xcu);
        esp = t18;
        /* 480cea fst qword ptr [esp + 0x68] */
        std_((gp(g, esp) + 0x68), t17);
        /* 480cee fld dword ptr [esp + 0x3c] */
        const double t19 = (double)ldf((gp(g, esp) + 0x3c));
        /* 480cf2 fld st(0) */
        /* 480cf4 fmul st, st(2) */
        const double t20 = R(t19 * t17);
        /* 480cf6 fld dword ptr [esp + 0x4c] */
        const double t21 = (double)ldf((gp(g, esp) + 0x4c));
        /* 480cfa fld st(0) */
        /* 480cfc fadd st, st(2) */
        const double t22 = R(t21 + t20);
        /* 480cfe fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t22);
        /* 480d02 fld dword ptr [esp + 0x40] */
        const double t23 = (double)ldf((gp(g, esp) + 0x40));
        /* 480d06 fmul st, st(4) */
        const double t24 = R(t23 * t17);
        /* 480d08 fld dword ptr [esp + 0x50] */
        const double t25 = (double)ldf((gp(g, esp) + 0x50));
        /* 480d0c fld st(0) */
        /* 480d0e fadd st, st(2) */
        const double t26 = R(t25 + t24);
        /* 480d10 fstp dword ptr [esp + 0x74] */
        stf((gp(g, esp) + 0x74), (float)t26);
        /* 480d14 fld dword ptr [esp + 0x44] */
        const double t27 = (double)ldf((gp(g, esp) + 0x44));
        /* 480d18 fmulp st(6), st */
        const double t28 = R(t17 * t27);
        /* 480d1a fld dword ptr [esp + 0x54] */
        const double t29 = (double)ldf((gp(g, esp) + 0x54));
        /* 480d1e fld st(0) */
        /* 480d20 fadd st, st(7) */
        const double t30 = R(t29 + t28);
        /* 480d22 fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t30);
        /* 480d26 fxch st(3) */
        /* 480d28 fsubrp st(4), st */
        const double t31 = R(t21 - t20);
        /* 480d2a fxch st(3) */
        /* 480d2c fstp dword ptr [esp + 0x7c] */
        stf((gp(g, esp) + 0x7c), (float)t31);
        /* 480d30 fsubp st(2), st */
        const double t32 = R(t25 - t24);
        /* 480d32 fxch st(1) */
        /* 480d34 fstp dword ptr [esp + 0x80] */
        stf((gp(g, esp) + 0x80), (float)t32);
        /* 480d3b fsubrp st(2), st */
        const double t33 = R(t29 - t28);
        /* 480d3d fxch st(1) */
        /* 480d3f fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)t33);
        /* 480d46 fld dword ptr [esp + 0x7c] */
        const double t34 = (double)ldf((gp(g, esp) + 0x7c));
        /* 480d4a fstp dword ptr [esp + 0x88] */
        stf((gp(g, esp) + 0x88), (float)t34);
        /* 480d51 fld dword ptr [esp + 0x80] */
        const double t35 = (double)ldf((gp(g, esp) + 0x80));
        /* 480d58 fstp dword ptr [esp + 0x8c] */
        stf((gp(g, esp) + 0x8c), (float)t35);
        /* 480d5f fld dword ptr [esp + 0x84] */
        const double t36 = (double)ldf((gp(g, esp) + 0x84));
        /* 480d66 fstp dword ptr [esp + 0x90] */
        stf((gp(g, esp) + 0x90), (float)t36);
        /* 480d6d fstp dword ptr [esp + 0x94] */
        stf((gp(g, esp) + 0x94), (float)t19);
        /* 480d74 fld dword ptr [esp + 0x40] */
        const double t37 = (double)ldf((gp(g, esp) + 0x40));
        /* 480d78 lea edx, [esp + 0x3c] */
        edx = (uint32_t)(esp + 0x3cu);
        /* 480d7c fstp dword ptr [esp + 0x98] */
        stf((gp(g, esp) + 0x98), (float)t37);
        /* 480d83 lea eax, [esp + 0x88] */
        eax = (uint32_t)(esp + 0x88u);
        /* 480d8a fld dword ptr [esp + 0x44] */
        const double t38 = (double)ldf((gp(g, esp) + 0x44));
        /* 480d8e lea ecx, [esp + 0x5c] */
        ecx = (uint32_t)(esp + 0x5cu);
        /* 480d92 fstp dword ptr [esp + 0x9c] */
        stf((gp(g, esp) + 0x9c), (float)t38);
        /* 480d99 call 0x780720 */
        CALL(nh_780720, 0x780720u, 0x480d9eu, 0, 1);
        /* 480d9e fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)x[0]);
        /* 480da2 fld dword ptr [esp + 0x70] */
        const double t39 = (double)ldf((gp(g, esp) + 0x70));
        /* 480da6 fld dword ptr [esp + 0x3c] */
        const double t40 = (double)ldf((gp(g, esp) + 0x3c));
        /* 480daa fld st(0) */
        /* 480dac fsubp st(2), st */
        const double t41 = R(t39 - t40);
        /* 480dae fxch st(1) */
        /* 480db0 fstp dword ptr [esp + 0x88] */
        stf((gp(g, esp) + 0x88), (float)t41);
        /* 480db7 fld dword ptr [esp + 0x74] */
        const double t42 = (double)ldf((gp(g, esp) + 0x74));
        /* 480dbb fld dword ptr [esp + 0x40] */
        const double t43 = (double)ldf((gp(g, esp) + 0x40));
        /* 480dbf fld st(0) */
        /* 480dc1 fsubp st(2), st */
        const double t44 = R(t42 - t43);
        /* 480dc3 fxch st(1) */
        /* 480dc5 fstp dword ptr [esp + 0x8c] */
        stf((gp(g, esp) + 0x8c), (float)t44);
        /* 480dcc fld dword ptr [esp + 0x78] */
        const double t45 = (double)ldf((gp(g, esp) + 0x78));
        /* 480dd0 fld dword ptr [esp + 0x44] */
        const double t46 = (double)ldf((gp(g, esp) + 0x44));
        /* 480dd4 fld st(0) */
        /* 480dd6 fsubp st(2), st */
        const double t47 = R(t45 - t46);
        /* 480dd8 fxch st(1) */
        /* 480dda fstp dword ptr [esp + 0x90] */
        stf((gp(g, esp) + 0x90), (float)t47);
        /* 480de1 fld dword ptr [esp + 0x7c] */
        const double t48 = (double)ldf((gp(g, esp) + 0x7c));
        /* 480de5 fsub st, st(3) */
        const double t49 = R(t48 - t40);
        /* 480de7 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t49);
        /* 480deb fld dword ptr [esp + 0x80] */
        const double t50 = (double)ldf((gp(g, esp) + 0x80));
        /* 480df2 fsub st, st(2) */
        const double t51 = R(t50 - t43);
        /* 480df4 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t51);
        /* 480df8 fld dword ptr [esp + 0x84] */
        const double t52 = (double)ldf((gp(g, esp) + 0x84));
        /* 480dff fsub st, st(1) */
        const double t53 = R(t52 - t46);
        /* 480e01 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t53);
        /* 480e05 fld dword ptr [esp + 0x58] */
        const double t54 = (double)ldf((gp(g, esp) + 0x58));
        /* 480e09 fadd dword ptr [esp + 0x20] */
        const double t55 = R(t54 + (double)ldf((gp(g, esp) + 0x20)));
        /* 480e0d fld dword ptr [esp + 0x28] */
        const double t56 = (double)ldf((gp(g, esp) + 0x28));
        /* 480e11 fcom st(1) */
        const unsigned t57 = cmpcc(t56, t55);
        /* 480e13 fnstsw ax */
        ax_sw = X86C_FNSTSW(t57, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480e15 test ah, 0x5 */
        /* 480e18 jp 0x48125b */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t56; const double n1_ = t55; const double n2_ = t46; const double n3_ = t43; const double n4_ = t40; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48125b;
        }
        { const double n0_ = t56; const double n1_ = t55; const double n2_ = t46; const double n3_ = t43; const double n4_ = t40; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_480e1e;
        L_48125b: COVX(0x48125b);
        /* 48125b fstp st(4) */
        /* 48125d fstp st(2) */
        /* 48125f fstp st(0) */
        /* 481261 fstp st(0) */
        /* 481263 pop edi */
        const uint32_t t58 = rd32(gp(g, esp));
        esp += 4;
        edi = t58;
        /* 481264 pop esi */
        const uint32_t t59 = rd32(gp(g, esp));
        esp += 4;
        esi = t59;
        /* 481265 pop ebp */
        const uint32_t t60 = rd32(gp(g, esp));
        esp += 4;
        ebp = t60;
        /* 481266 pop ebx */
        const uint32_t t61 = rd32(gp(g, esp));
        esp += 4;
        ebx = t61;
        /* 481267 add esp, 0x94 */
        const uint32_t t62 = (uint32_t)(esp + 0x94u);
        esp = t62;
        /* 48126d ret  */
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_480e1e: COVX(0x480e1e);
        /* 480e1e fld dword ptr [esp + 0x18] */
        const double t63 = (double)ldf((gp(g, esp) + 0x18));
        /* 480e22 fmul dword ptr [esp + 0x8c] */
        const double t64 = R(t63 * (double)ldf((gp(g, esp) + 0x8c)));
        /* 480e29 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t64);
        /* 480e2d fld dword ptr [esp + 0x20] */
        const double t65 = (double)ldf((gp(g, esp) + 0x20));
        /* 480e31 fld dword ptr [esp + 0x14] */
        const double t66 = (double)ldf((gp(g, esp) + 0x14));
        /* 480e35 fmul dword ptr [esp + 0x88] */
        const double t67 = R(t66 * (double)ldf((gp(g, esp) + 0x88)));
        /* 480e3c fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t67);
        /* 480e40 fadd dword ptr [esp + 0x20] */
        const double t68 = R(t65 + (double)ldf((gp(g, esp) + 0x20)));
        /* 480e44 fld dword ptr [esp + 0x1c] */
        const double t69 = (double)ldf((gp(g, esp) + 0x1c));
        /* 480e48 fmul dword ptr [esp + 0x90] */
        const double t70 = R(t69 * (double)ldf((gp(g, esp) + 0x90)));
        /* 480e4f fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t70);
        /* 480e53 fadd dword ptr [esp + 0x20] */
        const double t71 = R(t68 + (double)ldf((gp(g, esp) + 0x20)));
        /* 480e57 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t71);
        /* 480e5b fld dword ptr [esp + 0x20] */
        const double t72 = (double)ldf((gp(g, esp) + 0x20));
        /* 480e5f fcomp dword ptr [0x8af004] */
        const unsigned t73 = cmpcc(t72, (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 480e65 fnstsw ax */
        ax_sw = X86C_FNSTSW(t73, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480e67 test ah, 0x5 */
        /* 480e6a jp 0x48125b */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_48125b;
        }
        goto L_480e70;
        L_480e70: COVX(0x480e70);
        /* 480e70 fstp st(0) */
        /* 480e72 mov edi, dword ptr [esp + 0xb0] */
        edi = rd32((gp(g, esp) + 0xb0));
        /* 480e79 fld dword ptr [esp + 0x50] */
        const double t74 = (double)ldf((gp(g, esp) + 0x50));
        /* 480e7d mov edx, dword ptr [esp + 0xa8] */
        edx = rd32((gp(g, esp) + 0xa8));
        /* 480e84 fsub st, st(3) */
        const double t75 = R(t74 - x[3]);
        /* 480e86 push ebp */
        const uint32_t t76 = ebp;
        esp -= 4; wr32(gp(g, esp), t76);
        /* 480e87 fld dword ptr [esp + 0x50] */
        const double t77 = (double)ldf((gp(g, esp) + 0x50));
        /* 480e8b push edi */
        const uint32_t t78 = edi;
        esp -= 4; wr32(gp(g, esp), t78);
        /* 480e8c fsub st, st(5) */
        const double t79 = R(t77 - x[4]);
        /* 480e8e push ebx */
        const uint32_t t80 = ebx;
        esp -= 4; wr32(gp(g, esp), t80);
        /* 480e8f fld dword ptr [esp + 0x60] */
        const double t81 = (double)ldf((gp(g, esp) + 0x60));
        /* 480e93 push edx */
        const uint32_t t82 = edx;
        esp -= 4; wr32(gp(g, esp), t82);
        /* 480e94 fsub st, st(4) */
        const double t83 = R(t81 - x[2]);
        /* 480e96 fld st(1) */
        /* 480e98 fmulp st(2), st */
        const double t84 = R(t79 * t79);
        /* 480e9a fld st(2) */
        /* 480e9c fmulp st(3), st */
        const double t85 = R(t75 * t75);
        /* 480e9e fxch st(1) */
        /* 480ea0 faddp st(2), st */
        const double t86 = R(t85 + t84);
        /* 480ea2 fmul st(0), st */
        const double t87 = R(t83 * t83);
        /* 480ea4 faddp st(1), st */
        const double t88 = R(t86 + t87);
        /* 480ea6 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t88);
        /* 480eaa call 0x47ec50 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        CALL(sub_47ec50, 0x47ec50u, 0x480eafu, 4, 4);
        /* 480eaf mov eax, dword ptr [esp + 0xb8] */
        eax = rd32((gp(g, esp) + 0xb8));
        /* 480eb6 push eax */
        const uint32_t t89 = eax;
        esp -= 4; wr32(gp(g, esp), t89);
        /* 480eb7 mov ecx, edi */
        ecx = edi;
        /* 480eb9 mov eax, ebp */
        eax = ebp;
        /* 480ebb mov edi, ebx */
        edi = ebx;
        /* 480ebd call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x480ec2u, 4, 4);
        /* 480ec2 fld qword ptr [esp + 0x7c] */
        const double t90 = ldd((gp(g, esp) + 0x7c));
        /* 480ec6 fsub qword ptr [0x904dd8] */
        const double t91 = R(t90 - ldd(g + (uint32_t)(0x904dd8u)));
        /* 480ecc mov edi, dword ptr [esp + 0x48] */
        edi = rd32((gp(g, esp) + 0x48));
        /* 480ed0 fld dword ptr [esp + 0x44] */
        const double t92 = (double)ldf((gp(g, esp) + 0x44));
        /* 480ed4 or word ptr [edi + 0x4], 0x4 */
        const uint32_t t93 = (uint32_t)(rd16z((gp(g, edi) + 0x4)) | 0x4u);
        wr16((gp(g, edi) + 0x4), t93);
        /* 480ed9 add esp, 0x14 */
        const uint32_t t94 = (uint32_t)(esp + 0x14u);
        esp = t94;
        /* 480edc fld st(1) */
        /* 480ede fmulp st(2), st */
        const double t95 = R(t91 * t91);
        /* 480ee0 fcompp  */
        const unsigned t96 = cmpcc(t92, t95);
        /* 480ee2 fnstsw ax */
        ax_sw = X86C_FNSTSW(t96, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480ee4 test ah, 0x5 */
        /* 480ee7 jp 0x48103d */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_48103d;
        }
        goto L_480eed;
        L_48103d: COVX(0x48103d);
        /* 48103d fstp st(2) */
        /* 48103f fstp st(0) */
        /* 481041 fstp st(0) */
        /* 481043 fld dword ptr [esp + 0x28] */
        const double t97 = (double)ldf((gp(g, esp) + 0x28));
        /* 481047 fld dword ptr [esp + 0x2c] */
        const double t98 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48104b fadd dword ptr [esp + 0x58] */
        const double t99 = R(t98 + (double)ldf((gp(g, esp) + 0x58)));
        /* 48104f fcomp st(1) */
        const unsigned t100 = cmpcc(t99, t97);
        /* 481051 fnstsw ax */
        ax_sw = X86C_FNSTSW(t100, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 481053 test ah, 0x41 */
        /* 481056 jne 0x48124e */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t97; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_48124e;
        }
        { const double n0_ = t97; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_48105c;
        L_480eed: COVX(0x480eed);
        /* 480eed fld dword ptr [esp + 0x5c] */
        const double t101 = (double)ldf((gp(g, esp) + 0x5c));
        /* 480ef1 fsubrp st(4), st */
        const double t102 = R(t101 - x[3]);
        /* 480ef3 fxch st(3) */
        /* 480ef5 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t102);
        /* 480ef9 fld dword ptr [esp + 0x60] */
        const double t103 = (double)ldf((gp(g, esp) + 0x60));
        /* 480efd fsubrp st(2), st */
        const double t104 = R(t103 - x[2]);
        /* 480eff fxch st(1) */
        /* 480f01 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t104);
        /* 480f05 fsubr dword ptr [esp + 0x64] */
        const double t105 = R((double)ldf((gp(g, esp) + 0x64)) - x[1]);
        /* 480f09 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t105);
        /* 480f0d fld dword ptr [0x8af004] */
        const double t106 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 480f13 fld dword ptr [esp + 0x1c] */
        const double t107 = (double)ldf((gp(g, esp) + 0x1c));
        /* 480f17 fcom st(1) */
        const unsigned t108 = cmpcc(t107, t106);
        /* 480f19 fnstsw ax */
        ax_sw = X86C_FNSTSW(t108, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480f1b fld qword ptr [0x905030] */
        const double t109 = ldd(g + (uint32_t)(0x905030u));
        /* 480f21 test ah, 0x1 */
        /* 480f24 jne 0x480f57 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = t109; const double n1_ = t107; const double n2_ = t106; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_480f57;
        }
        { const double n0_ = t109; const double n1_ = t107; const double n2_ = t106; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_480f26;
        L_48124e: COVX(0x48124e);
        /* 48124e fstp st(1) */
        /* 481250 pop edi */
        const uint32_t t110 = rd32(gp(g, esp));
        esp += 4;
        edi = t110;
        /* 481251 pop esi */
        const uint32_t t111 = rd32(gp(g, esp));
        esp += 4;
        esi = t111;
        /* 481252 pop ebp */
        const uint32_t t112 = rd32(gp(g, esp));
        esp += 4;
        ebp = t112;
        /* 481253 pop ebx */
        const uint32_t t113 = rd32(gp(g, esp));
        esp += 4;
        ebx = t113;
        /* 481254 add esp, 0x94 */
        const uint32_t t114 = (uint32_t)(esp + 0x94u);
        esp = t114;
        /* 48125a ret  */
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_48105c: COVX(0x48105c);
        /* 48105c mov ecx, dword ptr [esp + 0x3c] */
        ecx = rd32((gp(g, esp) + 0x3c));
        /* 481060 fstp st(0) */
        /* 481062 fld dword ptr [0x8af004] */
        const double t115 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 481068 mov edx, dword ptr [esp + 0x40] */
        edx = rd32((gp(g, esp) + 0x40));
        /* 48106c mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 481070 fst dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t115);
        /* 481074 fld1  */
        /* 481076 mov dword ptr [esp + 0x14], ecx */
        wr32((gp(g, esp) + 0x14), ecx);
        /* 48107a fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)1.0);
        /* 48107e mov dword ptr [esp + 0x18], edx */
        wr32((gp(g, esp) + 0x18), edx);
        /* 481082 mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 481086 lea eax, [esp + 0x14] */
        eax = (uint32_t)(esp + 0x14u);
        /* 48108a fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t115);
        /* 48108e fsub dword ptr [esp + 0x4c] */
        const double t116 = R(x[1] - (double)ldf((gp(g, esp) + 0x4c)));
        /* 481092 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t116);
        /* 481096 fld dword ptr [esp + 0x18] */
        const double t117 = (double)ldf((gp(g, esp) + 0x18));
        /* 48109a fsub dword ptr [esp + 0x50] */
        const double t118 = R(t117 - (double)ldf((gp(g, esp) + 0x50)));
        /* 48109e fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t118);
        /* 4810a2 fld dword ptr [esp + 0x1c] */
        const double t119 = (double)ldf((gp(g, esp) + 0x1c));
        /* 4810a6 fsub dword ptr [esp + 0x54] */
        const double t120 = R(t119 - (double)ldf((gp(g, esp) + 0x54)));
        /* 4810aa fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t120);
        /* 4810ae call 0x77fc30 */
        CALL(nh_77fc30, 0x77fc30u, 0x4810b3u, 0, 1);
        /* 4810b3 fld dword ptr [0x8af004] */
        const double t121 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4810b9 fucom st(1) */
        const unsigned t122 = cmpcc(t121, x[0]);
        /* 4810bb fnstsw ax */
        ax_sw = X86C_FNSTSW(t122, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4810bd fstp st(1) */
        /* 4810bf test ah, 0x44 */
        /* 4810c2 jp 0x4810d8 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t121; x[0] = n0_; }
        goto L_4810d8;
        }
        { const double n0_ = t121; x[0] = n0_; }
        goto L_4810c4;
        L_480f57: COVX(0x480f57);
        /* 480f57 fstp st(1) */
        /* 480f59 fstp st(1) */
        { const double n1_ = x[3]; x[1] = n1_; }
        goto L_480f5b;
        L_480f26: COVX(0x480f26);
        /* 480f26 fcom st(1) */
        const unsigned t123 = cmpcc(x[0], x[1]);
        /* 480f28 fnstsw ax */
        ax_sw = X86C_FNSTSW(t123, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480f2a test ah, 0x1 */
        /* 480f2d jne 0x480f57 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_480f57;
        }
        goto L_480f2f;
        L_4810d8: COVX(0x4810d8);
        /* 4810d8 fstp st(0) */
        /* 4810da lea esi, [esp + 0x14] */
        esi = (uint32_t)(esp + 0x14u);
        /* 4810de call 0x77f3a0 */
        CALL(nh_77f3a0, 0x77f3a0u, 0x4810e3u, 0, 1);
        /* 4810e3 fstp st(0) */
        /* 4810e5 mov esi, dword ptr [esp + 0x24] */
        esi = rd32((gp(g, esp) + 0x24));
        goto L_4810e9;
        L_4810c4: COVX(0x4810c4);
        /* 4810c4 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 4810c8 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 4810cc fld dword ptr [0xb5d144] */
        const double t124 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 4810d2 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t124);
        /* 4810d6 jmp 0x4810e9 */
        goto L_4810e9;
        L_480f5b: COVX(0x480f5b);
        /* 480f5b fld dword ptr [esp + 0x28] */
        const double t125 = (double)ldf((gp(g, esp) + 0x28));
        /* 480f5f lea eax, [esp + 0x14] */
        eax = (uint32_t)(esp + 0x14u);
        /* 480f63 fsubp st(2), st */
        const double t126 = R(x[1] - t125);
        /* 480f65 fsubp st(1), st */
        const double t127 = R(t126 - x[0]);
        /* 480f67 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t127);
        /* 480f6b call 0x77fc30 */
        CALL(nh_77fc30, 0x77fc30u, 0x480f70u, 0, 1);
        /* 480f70 fld dword ptr [0x8af004] */
        const double t128 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 480f76 fucom st(1) */
        const unsigned t129 = cmpcc(t128, x[0]);
        /* 480f78 fnstsw ax */
        ax_sw = X86C_FNSTSW(t129, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480f7a fstp st(1) */
        /* 480f7c test ah, 0x44 */
        /* 480f7f jp 0x480f95 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t128; x[0] = n0_; }
        goto L_480f95;
        }
        { const double n0_ = t128; x[0] = n0_; }
        goto L_480f81;
        L_480f2f: COVX(0x480f2f);
        /* 480f2f fxch st(2) */
        /* 480f31 fcomp dword ptr [esp + 0x90] */
        const unsigned t130 = cmpcc(x[2], (double)ldf((gp(g, esp) + 0x90)));
        /* 480f38 fnstsw ax */
        ax_sw = X86C_FNSTSW(t130, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480f3a test ah, 0x41 */
        /* 480f3d jp 0x480f4b */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_480f4b;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_480f3f;
        L_4810e9: COVX(0x4810e9);
        /* 4810e9 lea eax, [esp + 0x14] */
        eax = (uint32_t)(esp + 0x14u);
        /* 4810ed lea ecx, [esp + 0x5c] */
        ecx = (uint32_t)(esp + 0x5cu);
        /* 4810f1 call 0x77fba0 */
        CALL(sub_77fba0, 0x77fba0u, 0x4810f6u, 0, 1);
        /* 4810f6 fcomp qword ptr [0x9068b8] */
        const unsigned t131 = cmpcc(x[0], ldd(g + (uint32_t)(0x9068b8u)));
        /* 4810fc fnstsw ax */
        ax_sw = X86C_FNSTSW(t131, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4810fe test ah, 0x41 */
        /* 481101 jne 0x481139 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_481139;
        }
        goto L_481103;
        L_480f95: COVX(0x480f95);
        /* 480f95 fstp st(0) */
        /* 480f97 lea esi, [esp + 0x14] */
        esi = (uint32_t)(esp + 0x14u);
        /* 480f9b call 0x77f3a0 */
        CALL(nh_77f3a0, 0x77f3a0u, 0x480fa0u, 0, 1);
        /* 480fa0 fstp st(0) */
        /* 480fa2 mov esi, dword ptr [esp + 0x24] */
        esi = rd32((gp(g, esp) + 0x24));
        goto L_480fa6;
        L_480f81: COVX(0x480f81);
        /* 480f81 fst dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 480f85 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 480f89 fld dword ptr [0xb5d144] */
        const double t132 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 480f8f fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t132);
        /* 480f93 jmp 0x480fa6 */
        goto L_480fa6;
        L_480f4b: COVX(0x480f4b);
        /* 480f4b fsub qword ptr [0x904dc0] */
        const double t133 = R(x[0] - ldd(g + (uint32_t)(0x904dc0u)));
        /* 480f51 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t133);
        /* 480f55 jmp 0x480f5b */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_480f5b;
        L_480f3f: COVX(0x480f3f);
        /* 480f3f fadd qword ptr [0x904dc0] */
        const double t134 = R(x[0] + ldd(g + (uint32_t)(0x904dc0u)));
        /* 480f45 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t134);
        /* 480f49 jmp 0x480f5b */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_480f5b;
        L_481139: COVX(0x481139);
        /* 481139 fld dword ptr [0x8af004] */
        const double t135 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48113f fld dword ptr [esp + 0x30] */
        const double t136 = (double)ldf((gp(g, esp) + 0x30));
        /* 481143 fcom st(1) */
        const unsigned t137 = cmpcc(t136, t135);
        /* 481145 fnstsw ax */
        ax_sw = X86C_FNSTSW(t137, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 481147 test ah, 0x41 */
        /* 48114a jne 0x481150 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t136; const double n1_ = t135; x[0] = n0_; x[1] = n1_; }
        goto L_481150;
        }
        { const double n0_ = t136; const double n1_ = t135; x[0] = n0_; x[1] = n1_; }
        goto L_48114c;
        L_481103: COVX(0x481103);
        /* 481103 mov ecx, dword ptr [esp + 0x38] */
        ecx = rd32((gp(g, esp) + 0x38));
        /* 481107 cmp word ptr [ecx], 0x0 */
        const uint32_t t138 = rd16z(gp(g, ecx));
        const uint32_t t139 = 0x0u;
        /* 48110b jne 0x481126 */
        if ((uint16_t)t138 != (uint16_t)t139) {
        fl_z = (uint16_t)t138 == (uint16_t)t139; fl_s = ((int16_t)(uint16_t)(t138 - t139) < 0);
        goto L_481126;
        }
        fl_z = (uint16_t)t138 == (uint16_t)t139; fl_s = ((int16_t)(uint16_t)(t138 - t139) < 0);
        goto L_48110d;
        L_480fa6: COVX(0x480fa6);
        /* 480fa6 fld dword ptr [esp + 0x20] */
        const double t140 = (double)ldf((gp(g, esp) + 0x20));
        /* 480faa mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 480fae mov eax, dword ptr [esp + 0x38] */
        eax = rd32((gp(g, esp) + 0x38));
        /* 480fb2 fld st(0) */
        /* 480fb4 fmul dword ptr [esp + 0x14] */
        const double t141 = R(t140 * (double)ldf((gp(g, esp) + 0x14)));
        /* 480fb8 mov edi, ebp */
        edi = ebp;
        /* 480fba mov edx, ebx */
        edx = ebx;
        /* 480fbc fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t141);
        /* 480fc0 fld st(0) */
        /* 480fc2 fmul dword ptr [esp + 0x18] */
        const double t142 = R(t140 * (double)ldf((gp(g, esp) + 0x18)));
        /* 480fc6 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t142);
        /* 480fca fmul dword ptr [esp + 0x1c] */
        const double t143 = R(t140 * (double)ldf((gp(g, esp) + 0x1c)));
        /* 480fce fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t143);
        /* 480fd2 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x480fd7u, 0, 0);
        /* 480fd7 fld dword ptr [esp + 0x1c] */
        const double t144 = (double)ldf((gp(g, esp) + 0x1c));
        /* 480fdb fld dword ptr [esp + 0x18] */
        const double t145 = (double)ldf((gp(g, esp) + 0x18));
        /* 480fdf fld dword ptr [esp + 0x14] */
        const double t146 = (double)ldf((gp(g, esp) + 0x14));
        /* 480fe3 test eax, eax */
        const uint32_t t147 = (eax & eax);
        /* 480fe5 je 0x481003 */
        if (t147 == 0) {
        { const double n0_ = t146; const double n1_ = t145; const double n2_ = t144; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t147 == 0; fl_s = ((int32_t)t147 < 0);
        goto L_481003;
        }
        { const double n0_ = t146; const double n1_ = t145; const double n2_ = t144; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t147 == 0; fl_s = ((int32_t)t147 < 0);
        goto L_480fe7;
        L_481150: COVX(0x481150);
        /* 481150 fstp st(0) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_481152;
        L_48114c: COVX(0x48114c);
        /* 48114c fstp st(1) */
        /* 48114e jmp 0x481152 */
        goto L_481152;
        L_481126: COVX(0x481126);
        /* 481126 or word ptr [esi + 0x4], 0x10 */
        const uint32_t t148 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x10u);
        wr16((gp(g, esi) + 0x4), t148);
        /* 48112b mov eax, dword ptr [esp + 0x38] */
        eax = rd32((gp(g, esp) + 0x38));
        /* 48112f or word ptr [eax + 0x4], 0x8 */
        const uint32_t t149 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x8u);
        wr16((gp(g, eax) + 0x4), t149);
        /* 481134 or word ptr [edi + 0x4], 0x2 */
        const uint32_t t150 = (uint32_t)(rd16z((gp(g, edi) + 0x4)) | 0x2u);
        wr16((gp(g, edi) + 0x4), t150);
        fl_z = t150 == 0; fl_s = ((int32_t)t150 < 0);
        goto L_481139;
        L_48110d: COVX(0x48110d);
        /* 48110d mov eax, dword ptr [esp + 0xa8] */
        eax = rd32((gp(g, esp) + 0xa8));
        /* 481114 call 0x4866c0 */
        CALL(sub_4866c0, 0x4866c0u, 0x481119u, 0, 0);
        /* 481119 test eax, eax */
        const uint32_t t151 = (eax & eax);
        /* 48111b je 0x481126 */
        if (t151 == 0) {
        fl_z = t151 == 0; fl_s = ((int32_t)t151 < 0);
        goto L_481126;
        }
        fl_z = t151 == 0; fl_s = ((int32_t)t151 < 0);
        goto L_48111d;
        L_481003: COVX(0x481003);
        /* 481003 mov ecx, dword ptr [esp + 0x38] */
        ecx = rd32((gp(g, esp) + 0x38));
        /* 481007 mov eax, dword ptr [esp + 0x34] */
        eax = rd32((gp(g, esp) + 0x34));
        /* 48100b mov edi, ebx */
        edi = ebx;
        /* 48100d mov edx, ebp */
        edx = ebp;
        /* 48100f call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x481014u, 3, 3);
        /* 481014 test eax, eax */
        const uint32_t t152 = (eax & eax);
        /* 481016 je 0x48126e */
        if (t152 == 0) {
        fl_z = t152 == 0; fl_s = ((int32_t)t152 < 0);
        goto L_48126e;
        }
        fl_z = t152 == 0; fl_s = ((int32_t)t152 < 0);
        goto L_48101c;
        L_480fe7: COVX(0x480fe7);
        /* 480fe7 mov eax, dword ptr [esp + 0x48] */
        eax = rd32((gp(g, esp) + 0x48));
        /* 480feb fld dword ptr [eax + 0x14] */
        const double t153 = (double)ldf((gp(g, eax) + 0x14));
        /* 480fee fadd st, st(1) */
        const double t154 = R(t153 + x[0]);
        /* 480ff0 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t154);
        /* 480ff3 fld dword ptr [eax + 0x18] */
        const double t155 = (double)ldf((gp(g, eax) + 0x18));
        /* 480ff6 fadd st, st(2) */
        const double t156 = R(t155 + x[1]);
        /* 480ff8 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t156);
        /* 480ffb fld dword ptr [eax + 0x1c] */
        const double t157 = (double)ldf((gp(g, eax) + 0x1c));
        /* 480ffe fadd st, st(3) */
        const double t158 = R(t157 + x[2]);
        /* 481000 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t158);
        goto L_481003;
        L_481152: COVX(0x481152);
        /* 481152 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)x[0]);
        /* 481156 fld dword ptr [esp + 0x24] */
        const double t159 = (double)ldf((gp(g, esp) + 0x24));
        /* 48115a call 0x8290a0 */
        { const double n0_ = t159; x[0] = n0_; }
        CALL(sub_8290a0, 0x8290a0u, 0x48115fu, 1, 1);
        /* 48115f fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)x[0]);
        /* 481163 fld dword ptr [esp + 0x2c] */
        const double t160 = (double)ldf((gp(g, esp) + 0x2c));
        /* 481167 fsubr qword ptr [esp + 0x68] */
        const double t161 = R(ldd((gp(g, esp) + 0x68)) - t160);
        /* 48116b fmul dword ptr [esp + 0x14] */
        const double t162 = R(t161 * (double)ldf((gp(g, esp) + 0x14)));
        /* 48116f fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t162);
        /* 481173 fld dword ptr [0x8af004] */
        const double t163 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 481179 fld dword ptr [esp + 0x30] */
        const double t164 = (double)ldf((gp(g, esp) + 0x30));
        /* 48117d fcom st(1) */
        const unsigned t165 = cmpcc(t164, t163);
        /* 48117f fnstsw ax */
        ax_sw = X86C_FNSTSW(t165, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 481181 test ah, 0x41 */
        /* 481184 jne 0x48118a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t164; const double n1_ = t163; x[0] = n0_; x[1] = n1_; }
        goto L_48118a;
        }
        { const double n0_ = t164; const double n1_ = t163; x[0] = n0_; x[1] = n1_; }
        goto L_481186;
        L_48111d: COVX(0x48111d);
        /* 48111d mov eax, dword ptr [esp + 0x48] */
        eax = rd32((gp(g, esp) + 0x48));
        /* 481121 or word ptr [eax + 0x4], 0x20 */
        const uint32_t t166 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x20u);
        wr16((gp(g, eax) + 0x4), t166);
        fl_z = t166 == 0; fl_s = ((int32_t)t166 < 0);
        goto L_481126;
        L_48126e: COVX(0x48126e);
        /* 48126e fstp st(2) */
        /* 481270 fstp st(0) */
        /* 481272 fstp st(0) */
        goto L_481274;
        L_48101c: COVX(0x48101c);
        /* 48101c fsubr dword ptr [esi + 0x14] */
        const double t167 = R((double)ldf((gp(g, esi) + 0x14)) - x[0]);
        /* 48101f fstp dword ptr [esi + 0x14] */
        stf((gp(g, esi) + 0x14), (float)t167);
        /* 481022 fsubr dword ptr [esi + 0x18] */
        const double t168 = R((double)ldf((gp(g, esi) + 0x18)) - x[1]);
        /* 481025 fstp dword ptr [esi + 0x18] */
        stf((gp(g, esi) + 0x18), (float)t168);
        /* 481028 fsubr dword ptr [esi + 0x1c] */
        const double t169 = R((double)ldf((gp(g, esi) + 0x1c)) - x[2]);
        /* 48102b fstp dword ptr [esi + 0x1c] */
        stf((gp(g, esi) + 0x1c), (float)t169);
        /* 48102e fld dword ptr [esp + 0x28] */
        const double t170 = (double)ldf((gp(g, esp) + 0x28));
        /* 481032 pop edi */
        const uint32_t t171 = rd32(gp(g, esp));
        esp += 4;
        edi = t171;
        /* 481033 pop esi */
        const uint32_t t172 = rd32(gp(g, esp));
        esp += 4;
        esi = t172;
        /* 481034 pop ebp */
        const uint32_t t173 = rd32(gp(g, esp));
        esp += 4;
        ebp = t173;
        /* 481035 pop ebx */
        const uint32_t t174 = rd32(gp(g, esp));
        esp += 4;
        ebx = t174;
        /* 481036 add esp, 0x94 */
        const uint32_t t175 = (uint32_t)(esp + 0x94u);
        esp = t175;
        /* 48103c ret  */
        { const double n0_ = t170; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_48118a: COVX(0x48118a);
        /* 48118a fstp st(0) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_48118c;
        L_481186: COVX(0x481186);
        /* 481186 fstp st(1) */
        /* 481188 jmp 0x48118c */
        goto L_48118c;
        L_481274: COVX(0x481274);
        /* 481274 fld dword ptr [esp + 0x28] */
        const double t176 = (double)ldf((gp(g, esp) + 0x28));
        /* 481278 pop edi */
        const uint32_t t177 = rd32(gp(g, esp));
        esp += 4;
        edi = t177;
        /* 481279 pop esi */
        const uint32_t t178 = rd32(gp(g, esp));
        esp += 4;
        esi = t178;
        /* 48127a pop ebp */
        const uint32_t t179 = rd32(gp(g, esp));
        esp += 4;
        ebp = t179;
        /* 48127b pop ebx */
        const uint32_t t180 = rd32(gp(g, esp));
        esp += 4;
        ebx = t180;
        /* 48127c add esp, 0x94 */
        const uint32_t t181 = (uint32_t)(esp + 0x94u);
        esp = t181;
        /* 481282 ret  */
        { const double n0_ = t176; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_48118c: COVX(0x48118c);
        /* 48118c fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)x[0]);
        /* 481190 fld dword ptr [esp + 0x24] */
        const double t182 = (double)ldf((gp(g, esp) + 0x24));
        /* 481194 call 0x8290a0 */
        { const double n0_ = t182; x[0] = n0_; }
        CALL(sub_8290a0, 0x8290a0u, 0x481199u, 1, 1);
        /* 481199 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)x[0]);
        /* 48119d fld dword ptr [esp + 0x2c] */
        const double t183 = (double)ldf((gp(g, esp) + 0x2c));
        /* 4811a1 fsubr qword ptr [esp + 0x68] */
        const double t184 = R(ldd((gp(g, esp) + 0x68)) - t183);
        /* 4811a5 fmul dword ptr [esp + 0x18] */
        const double t185 = R(t184 * (double)ldf((gp(g, esp) + 0x18)));
        /* 4811a9 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t185);
        /* 4811ad fld dword ptr [0x8af004] */
        const double t186 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4811b3 fld dword ptr [esp + 0x30] */
        const double t187 = (double)ldf((gp(g, esp) + 0x30));
        /* 4811b7 fcom st(1) */
        const unsigned t188 = cmpcc(t187, t186);
        /* 4811b9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t188, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4811bb test ah, 0x41 */
        /* 4811be jne 0x4811c4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t187; const double n1_ = t186; x[0] = n0_; x[1] = n1_; }
        goto L_4811c4;
        }
        { const double n0_ = t187; const double n1_ = t186; x[0] = n0_; x[1] = n1_; }
        goto L_4811c0;
        L_4811c4: COVX(0x4811c4);
        /* 4811c4 fstp st(0) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4811c6;
        L_4811c0: COVX(0x4811c0);
        /* 4811c0 fstp st(1) */
        /* 4811c2 jmp 0x4811c6 */
        goto L_4811c6;
        L_4811c6: COVX(0x4811c6);
        /* 4811c6 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)x[0]);
        /* 4811ca fld dword ptr [esp + 0x24] */
        const double t189 = (double)ldf((gp(g, esp) + 0x24));
        /* 4811ce call 0x8290a0 */
        { const double n0_ = t189; x[0] = n0_; }
        CALL(sub_8290a0, 0x8290a0u, 0x4811d3u, 1, 1);
        /* 4811d3 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)x[0]);
        /* 4811d7 fld dword ptr [esp + 0x2c] */
        const double t190 = (double)ldf((gp(g, esp) + 0x2c));
        /* 4811db mov eax, dword ptr [esp + 0xb0] */
        eax = rd32((gp(g, esp) + 0xb0));
        /* 4811e2 fsubr qword ptr [esp + 0x68] */
        const double t191 = R(ldd((gp(g, esp) + 0x68)) - t190);
        /* 4811e6 push ebx */
        const uint32_t t192 = ebx;
        esp -= 4; wr32(gp(g, esp), t192);
        /* 4811e7 mov ebx, dword ptr [esp + 0xac] */
        ebx = rd32((gp(g, esp) + 0xac));
        /* 4811ee mov edi, ebp */
        edi = ebp;
        /* 4811f0 fmul dword ptr [esp + 0x20] */
        const double t193 = R(t191 * (double)ldf((gp(g, esp) + 0x20)));
        /* 4811f4 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t193);
        /* 4811f8 call 0x47ed60 */
        CALL(sub_47ed60, 0x47ed60u, 0x4811fdu, 0, 0);
        /* 4811fd mov ecx, dword ptr [esp + 0x38] */
        ecx = rd32((gp(g, esp) + 0x38));
        /* 481201 mov edx, dword ptr [esp + 0xb0] */
        edx = rd32((gp(g, esp) + 0xb0));
        /* 481208 mov eax, dword ptr [esp + 0x3c] */
        eax = rd32((gp(g, esp) + 0x3c));
        /* 48120c add esp, 0x4 */
        const uint32_t t194 = (uint32_t)(esp + 0x4u);
        esp = t194;
        /* 48120f call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x481214u, 0, 0);
        /* 481214 test eax, eax */
        const uint32_t t195 = (eax & eax);
        /* 481216 je 0x481274 */
        if (t195 == 0) {
        fl_z = t195 == 0; fl_s = ((int32_t)t195 < 0);
        goto L_481274;
        }
        fl_z = t195 == 0; fl_s = ((int32_t)t195 < 0);
        goto L_481218;
        L_481218: COVX(0x481218);
        /* 481218 mov eax, dword ptr [esp + 0x48] */
        eax = rd32((gp(g, esp) + 0x48));
        /* 48121c fld dword ptr [eax + 0x14] */
        const double t196 = (double)ldf((gp(g, eax) + 0x14));
        /* 48121f fadd dword ptr [esp + 0x14] */
        const double t197 = R(t196 + (double)ldf((gp(g, esp) + 0x14)));
        /* 481223 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t197);
        /* 481226 fld dword ptr [eax + 0x18] */
        const double t198 = (double)ldf((gp(g, eax) + 0x18));
        /* 481229 fadd dword ptr [esp + 0x18] */
        const double t199 = R(t198 + (double)ldf((gp(g, esp) + 0x18)));
        /* 48122d fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t199);
        /* 481230 fld dword ptr [eax + 0x1c] */
        const double t200 = (double)ldf((gp(g, eax) + 0x1c));
        /* 481233 fadd dword ptr [esp + 0x1c] */
        const double t201 = R(t200 + (double)ldf((gp(g, esp) + 0x1c)));
        /* 481237 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t201);
        /* 48123a and word ptr [eax + 0x4], -0x9 */
        const uint32_t t202 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) & 0xfffffff7u);
        wr16((gp(g, eax) + 0x4), t202);
        /* 48123f fld dword ptr [esp + 0x28] */
        const double t203 = (double)ldf((gp(g, esp) + 0x28));
        /* 481243 pop edi */
        const uint32_t t204 = rd32(gp(g, esp));
        esp += 4;
        edi = t204;
        /* 481244 pop esi */
        const uint32_t t205 = rd32(gp(g, esp));
        esp += 4;
        esi = t205;
        /* 481245 pop ebp */
        const uint32_t t206 = rd32(gp(g, esp));
        esp += 4;
        ebp = t206;
        /* 481246 pop ebx */
        const uint32_t t207 = rd32(gp(g, esp));
        esp += 4;
        ebx = t207;
        /* 481247 add esp, 0x94 */
        const uint32_t t208 = (uint32_t)(esp + 0x94u);
        esp = t208;
        /* 48124d ret  */
        { const double n0_ = t203; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_480c50_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_480c50(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_480c50(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x480C50U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_480c50(s, g, SELF, 2), body_480c50(s, g, SELF, 1)); } else body_480c50_pc53(s, g, SELF);
    return memory;
}
/* guest 0x47FFC0 (x86c) */
static inline __attribute__((always_inline)) void body_47ffc0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47ffc0: COVX(0x47ffc0);
        /* 47ffc0 sub esp, 0xa0 */
        const uint32_t t0 = (uint32_t)(esp - 0xa0u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 47ffc6 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 47ffc7 push ebp */
        const uint32_t t3 = ebp;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 47ffc8 mov ebp, dword ptr [esp + 0xb0] */
        ebp = rd32((gp(g, esp) + 0xb0));
        /* 47ffcf fld dword ptr [ebp + 0x14] */
        const double t4 = (double)ldf((gp(g, ebp) + 0x14));
        /* 47ffd2 mov ebx, dword ptr [esp + 0xac] */
        ebx = rd32((gp(g, esp) + 0xac));
        /* 47ffd9 fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t4);
        /* 47ffdd push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 47ffde mov esi, eax */
        esi = eax;
        /* 47ffe0 fld dword ptr [esi + 0x14] */
        const double t6 = (double)ldf((gp(g, esi) + 0x14));
        /* 47ffe3 mov eax, dword ptr [ebx + 0x34] */
        eax = rd32((gp(g, ebx) + 0x34));
        /* 47ffe6 fstp dword ptr [esp + 0x94] */
        stf((gp(g, esp) + 0x94), (float)t6);
        /* 47ffed mov ecx, dword ptr [eax + 0x2c] */
        ecx = rd32((gp(g, eax) + 0x2c));
        /* 47fff0 fld dword ptr [ebp + 0x18] */
        const double t7 = (double)ldf((gp(g, ebp) + 0x18));
        /* 47fff3 mov edx, dword ptr [esp + 0xb8] */
        edx = rd32((gp(g, esp) + 0xb8));
        /* 47fffa fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t7);
        /* 47fffe mov dword ptr [esp + 0x20], ecx */
        wr32((gp(g, esp) + 0x20), ecx);
        /* 480002 fld dword ptr [esi + 0x18] */
        const double t8 = (double)ldf((gp(g, esi) + 0x18));
        /* 480005 mov ecx, dword ptr [edx + 0x34] */
        ecx = rd32((gp(g, edx) + 0x34));
        /* 480008 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t8);
        /* 48000c mov dword ptr [esp + 0x60], ecx */
        wr32((gp(g, esp) + 0x60), ecx);
        /* 480010 fld dword ptr [ebp + 0x1c] */
        const double t9 = (double)ldf((gp(g, ebp) + 0x1c));
        /* 480013 mov ecx, dword ptr [ecx + 0x2c] */
        ecx = rd32((gp(g, ecx) + 0x2c));
        /* 480016 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t9);
        /* 48001a mov dword ptr [esp + 0x50], ecx */
        wr32((gp(g, esp) + 0x50), ecx);
        /* 48001e fld dword ptr [esi + 0x1c] */
        const double t10 = (double)ldf((gp(g, esi) + 0x1c));
        /* 480021 lea ecx, [eax + 0x14] */
        ecx = (uint32_t)(eax + 0x14u);
        /* 480024 fstp dword ptr [esp + 0x80] */
        stf((gp(g, esp) + 0x80), (float)t10);
        /* 48002b mov dword ptr [esp + 0x64], eax */
        wr32((gp(g, esp) + 0x64), eax);
        /* 48002f fld dword ptr [esp + 0x94] */
        const double t11 = (double)ldf((gp(g, esp) + 0x94));
        /* 480036 push edi */
        const uint32_t t12 = edi;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 480037 fld dword ptr [esp + 0x6c] */
        const double t13 = (double)ldf((gp(g, esp) + 0x6c));
        /* 48003b lea eax, [esp + 0x58] */
        eax = (uint32_t)(esp + 0x58u);
        /* 48003f fld st(0) */
        /* 480041 mov edx, ebp */
        edx = ebp;
        /* 480043 faddp st(2), st */
        const double t14 = R(t11 + t13);
        /* 480045 fxch st(1) */
        /* 480047 fst qword ptr [esp + 0xa8] */
        std_((gp(g, esp) + 0xa8), t14);
        /* 48004e fstp dword ptr [esp + 0x90] */
        stf((gp(g, esp) + 0x90), (float)t14);
        /* 480055 fld dword ptr [esp + 0x90] */
        const double t15 = (double)ldf((gp(g, esp) + 0x90));
        /* 48005c fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t15);
        /* 480060 fadd dword ptr [esp + 0x84] */
        const double t16 = R(t13 + (double)ldf((gp(g, esp) + 0x84)));
        /* 480067 fst qword ptr [esp + 0xa0] */
        std_((gp(g, esp) + 0xa0), t16);
        /* 48006e fstp dword ptr [esp + 0x6c] */
        stf((gp(g, esp) + 0x6c), (float)t16);
        /* 480072 fld dword ptr [esp + 0x6c] */
        const double t17 = (double)ldf((gp(g, esp) + 0x6c));
        /* 480076 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t17);
        /* 48007a call 0x47ee10 */
        CALL(nh_47ee10, 0x47ee10u, 0x48007fu, 0, 0);
        /* 48007f mov eax, dword ptr [esp + 0x64] */
        eax = rd32((gp(g, esp) + 0x64));
        /* 480083 lea edx, [esp + 0x70] */
        edx = (uint32_t)(esp + 0x70u);
        /* 480087 push edx */
        const uint32_t t18 = edx;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 480088 mov edi, esi */
        edi = esi;
        /* 48008a call 0x47f1c0 */
        CALL(nh_47f1c0, 0x47f1c0u, 0x48008fu, 0, 0);
        /* 48008f fld dword ptr [esp + 0x64] */
        const double t19 = (double)ldf((gp(g, esp) + 0x64));
        /* 480093 fld dword ptr [esp + 0x7c] */
        const double t20 = (double)ldf((gp(g, esp) + 0x7c));
        /* 480097 add esp, 0x4 */
        const uint32_t t21 = (uint32_t)(esp + 0x4u);
        esp = t21;
        /* 48009a fld st(0) */
        /* 48009c fsubp st(2), st */
        const double t22 = R(t19 - t20);
        /* 48009e fld st(1) */
        /* 4800a0 fld dword ptr [esp + 0x58] */
        const double t23 = (double)ldf((gp(g, esp) + 0x58));
        /* 4800a4 fsub dword ptr [esp + 0x70] */
        const double t24 = R(t23 - (double)ldf((gp(g, esp) + 0x70)));
        /* 4800a8 fld st(0) */
        /* 4800aa fmul st(0), st */
        const double t25 = R(t24 * t24);
        /* 4800ac fld st(2) */
        /* 4800ae fmulp st(3), st */
        const double t26 = R(t22 * t22);
        /* 4800b0 faddp st(2), st */
        const double t27 = R(t26 + t25);
        /* 4800b2 fxch st(1) */
        /* 4800b4 fstp dword ptr [esp + 0x9c] */
        stf((gp(g, esp) + 0x9c), (float)t27);
        /* 4800bb fld dword ptr [esp + 0x5c] */
        const double t28 = (double)ldf((gp(g, esp) + 0x5c));
        /* 4800bf fld st(0) */
        /* 4800c1 fld dword ptr [esp + 0x7c] */
        const double t29 = (double)ldf((gp(g, esp) + 0x7c));
        /* 4800c5 fld st(0) */
        /* 4800c7 faddp st(2), st */
        const double t30 = R(t28 + t29);
        /* 4800c9 fxch st(1) */
        /* 4800cb fstp dword ptr [esp + 0x88] */
        stf((gp(g, esp) + 0x88), (float)t30);
        /* 4800d2 fld st(1) */
        /* 4800d4 fsub st, st(1) */
        const double t31 = R(t28 - t29);
        /* 4800d6 fstp dword ptr [esp + 0x94] */
        stf((gp(g, esp) + 0x94), (float)t31);
        /* 4800dd fld dword ptr [esp + 0x74] */
        const double t32 = (double)ldf((gp(g, esp) + 0x74));
        /* 4800e1 fld st(0) */
        /* 4800e3 fadd dword ptr [esp + 0x10] */
        const double t33 = R(t32 + (double)ldf((gp(g, esp) + 0x10)));
        /* 4800e7 fstp dword ptr [esp + 0x8c] */
        stf((gp(g, esp) + 0x8c), (float)t33);
        /* 4800ee fld st(0) */
        /* 4800f0 fsub dword ptr [esp + 0x10] */
        const double t34 = R(t32 - (double)ldf((gp(g, esp) + 0x10)));
        /* 4800f4 lea edx, [esp + 0x58] */
        edx = (uint32_t)(esp + 0x58u);
        /* 4800f8 mov ecx, ebx */
        ecx = ebx;
        /* 4800fa fstp dword ptr [esp + 0x80] */
        stf((gp(g, esp) + 0x80), (float)t34);
        /* 480101 fxch st(3) */
        /* 480103 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t24);
        /* 480107 fld st(2) */
        /* 480109 fsubp st(2), st */
        const double t35 = R(t28 - t32);
        /* 48010b fxch st(1) */
        /* 48010d fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t35);
        /* 480111 fxch st(3) */
        /* 480113 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t22);
        /* 480117 call 0x47fea0 */
        { const double n0_ = t32; const double n1_ = t20; const double n2_ = t29; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        CALL(nh_47fea0, 0x47fea0u, 0x48011cu, 3, 3);
        /* 48011c fld dword ptr [esp + 0x58] */
        const double t36 = (double)ldf((gp(g, esp) + 0x58));
        /* 480120 mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 480126 fsub dword ptr [esp + 0x70] */
        const double t37 = R(t36 - (double)ldf((gp(g, esp) + 0x70)));
        /* 48012a add edi, 0x30 */
        const uint32_t t38 = (uint32_t)(edi + 0x30u);
        edi = t38;
        /* 48012d fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t37);
        /* 480131 fld dword ptr [esp + 0x5c] */
        const double t39 = (double)ldf((gp(g, esp) + 0x5c));
        /* 480135 faddp st(3), st */
        const double t40 = R(x[2] + t39);
        /* 480137 fsubp st(2), st */
        const double t41 = R(t40 - x[0]);
        /* 480139 fxch st(1) */
        /* 48013b fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t41);
        /* 48013f fsubr dword ptr [esp + 0x60] */
        const double t42 = R((double)ldf((gp(g, esp) + 0x60)) - x[1]);
        /* 480143 fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t42);
        /* 480147 cmp edi, dword ptr [0x2670588] */
        const uint32_t t43 = edi;
        const uint32_t t44 = rd32(g + (uint32_t)(0x2670588u));
        /* 48014d ja 0x480165 */
        if (t43 > t44) {
        fl_z = (uint32_t)t43 == (uint32_t)t44; fl_s = ((int32_t)(uint32_t)(t43 - t44) < 0);
        goto L_480165;
        }
        fl_z = (uint32_t)t43 == (uint32_t)t44; fl_s = ((int32_t)(uint32_t)(t43 - t44) < 0);
        goto L_48014f;
        L_480165: COVX(0x480165);
        /* 480165 mov eax, dword ptr [esi + 0x28] */
        eax = rd32((gp(g, esi) + 0x28));
        /* 480168 mov ecx, dword ptr [esp + 0x64] */
        ecx = rd32((gp(g, esp) + 0x64));
        /* 48016c add eax, dword ptr [ecx + 0xc] */
        const uint32_t t45 = (uint32_t)(eax + rd32((gp(g, ecx) + 0xc)));
        eax = t45;
        /* 48016f neg eax */
        const uint32_t t46 = (uint32_t)(0u - eax);
        eax = t46;
        /* 480171 je 0x480189 */
        if (t46 == 0) {
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_480189;
        }
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_480173;
        L_48014f: COVX(0x48014f);
        /* 48014f push 0x30 */
        const uint32_t t47 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t47);
        /* 480151 push 0x25f02a0 */
        const uint32_t t48 = 0x25f02a0u;
        esp -= 4; wr32(gp(g, esp), t48);
        /* 480156 push edi */
        const uint32_t t49 = edi;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 480157 call 0x7a62f0 */
        CALL(sub_7a62f0, 0x7a62f0u, 0x48015cu, 0, 0);
        /* 48015c add esp, 0xc */
        const uint32_t t50 = (uint32_t)(esp + 0xcu);
        esp = t50;
        /* 48015f mov dword ptr [0x1a557fc], edi */
        wr32(g + (uint32_t)(0x1a557fcu), edi);
        fl_z = t50 == 0; fl_s = ((int32_t)t50 < 0);
        goto L_480165;
        L_480189: COVX(0x480189);
        /* 480189 mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 48018f lea edx, [esp + 0x28] */
        edx = (uint32_t)(esp + 0x28u);
        /* 480193 lea eax, [esp + 0x38] */
        eax = (uint32_t)(esp + 0x38u);
        /* 480197 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x48019cu, 0, 0);
        /* 48019c lea edx, [esp + 0x38] */
        edx = (uint32_t)(esp + 0x38u);
        /* 4801a0 lea eax, [esp + 0x58] */
        eax = (uint32_t)(esp + 0x58u);
        /* 4801a4 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x4801a9u, 0, 0);
        /* 4801a9 lea eax, [ecx - 0x30] */
        eax = (uint32_t)(ecx + 0xffffffd0u);
        /* 4801ac cmp eax, dword ptr [0x267053c] */
        const uint32_t t51 = eax;
        const uint32_t t52 = rd32(g + (uint32_t)(0x267053cu));
        /* 4801b2 jb 0x4801b9 */
        if (t51 < t52) {
        fl_z = (uint32_t)t51 == (uint32_t)t52; fl_s = ((int32_t)(uint32_t)(t51 - t52) < 0);
        goto L_4801b9;
        }
        fl_z = (uint32_t)t51 == (uint32_t)t52; fl_s = ((int32_t)(uint32_t)(t51 - t52) < 0);
        goto L_4801b4;
        L_480173: COVX(0x480173);
        /* 480173 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 480179 push eax */
        const uint32_t t53 = eax;
        esp -= 4; wr32(gp(g, esp), t53);
        /* 48017a call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x48017fu, 0, 0);
        /* 48017f mov ebx, dword ptr [esp + 0xb8] */
        ebx = rd32((gp(g, esp) + 0xb8));
        /* 480186 add esp, 0x4 */
        const uint32_t t54 = (uint32_t)(esp + 0x4u);
        esp = t54;
        fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
        goto L_480189;
        L_4801b9: COVX(0x4801b9);
        /* 4801b9 fld dword ptr [esp + 0x94] */
        const double t55 = (double)ldf((gp(g, esp) + 0x94));
        /* 4801c0 fld dword ptr [esp + 0x8c] */
        const double t56 = (double)ldf((gp(g, esp) + 0x8c));
        /* 4801c7 fcom st(1) */
        const unsigned t57 = cmpcc(t56, t55);
        /* 4801c9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t57, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4801cb fld dword ptr [esp + 0x88] */
        const double t58 = (double)ldf((gp(g, esp) + 0x88));
        /* 4801d2 fld dword ptr [esp + 0x2c] */
        const double t59 = (double)ldf((gp(g, esp) + 0x2c));
        /* 4801d6 fld dword ptr [esp + 0x3c] */
        const double t60 = (double)ldf((gp(g, esp) + 0x3c));
        /* 4801da test ah, 0x41 */
        /* 4801dd jne 0x480354 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t60; const double n1_ = t59; const double n2_ = t58; const double n3_ = t56; const double n4_ = t55; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_480354;
        }
        { const double n0_ = t60; const double n1_ = t59; const double n2_ = t58; const double n3_ = t56; const double n4_ = t55; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4801e3;
        L_4801b4: COVX(0x4801b4);
        /* 4801b4 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_4801b9;
        L_480354: COVX(0x480354);
        /* 480354 fld dword ptr [esp + 0x80] */
        const double t61 = (double)ldf((gp(g, esp) + 0x80));
        /* 48035b fcom st(3) */
        const unsigned t62 = cmpcc(t61, x[2]);
        /* 48035d fnstsw ax */
        ax_sw = X86C_FNSTSW(t62, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48035f test ah, 0x5 */
        /* 480362 jp 0x480485 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t61; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_480485;
        }
        { const double n0_ = t61; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_480368;
        L_4801e3: COVX(0x4801e3);
        /* 4801e3 fld st(4) */
        /* 4801e5 fmul qword ptr [0x905268] */
        const double t63 = R(x[4] * ldd(g + (uint32_t)(0x905268u)));
        /* 4801eb fld st(3) */
        /* 4801ed fmul qword ptr [0x904eb0] */
        const double t64 = R(x[2] * ldd(g + (uint32_t)(0x904eb0u)));
        /* 4801f3 faddp st(1), st */
        const double t65 = R(t63 + t64);
        /* 4801f5 fcomp st(4) */
        const unsigned t66 = cmpcc(t65, x[3]);
        /* 4801f7 fnstsw ax */
        ax_sw = X86C_FNSTSW(t66, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4801f9 test ah, 0x41 */
        /* 4801fc je 0x48022e */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_48022e;
        }
        goto L_4801fe;
        L_480485: COVX(0x480485);
        /* 480485 fcomp st(3) */
        const unsigned t67 = cmpcc(x[0], x[3]);
        /* 480487 fnstsw ax */
        ax_sw = X86C_FNSTSW(t67, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480489 fstp st(2) */
        /* 48048b test ah, 0x5 */
        /* 48048e jp 0x480c06 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[2] = n2_; x[3] = n3_; }
        goto L_480c06;
        }
        { const double n0_ = x[2]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[2] = n2_; x[3] = n3_; }
        goto L_480494;
        L_480368: COVX(0x480368);
        /* 480368 fld qword ptr [0x904f78] */
        const double t68 = ldd(g + (uint32_t)(0x904f78u));
        /* 48036e fadd st, st(1) */
        const double t69 = R(t68 + x[0]);
        /* 480370 fcomp st(4) */
        const unsigned t70 = cmpcc(t69, x[3]);
        /* 480372 fnstsw ax */
        ax_sw = X86C_FNSTSW(t70, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480374 test ah, 0x41 */
        /* 480377 jne 0x480485 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_480485;
        }
        goto L_48037d;
        L_48022e: COVX(0x48022e);
        /* 48022e fstp st(2) */
        /* 480230 sub esp, 0x8 */
        const uint32_t t71 = (uint32_t)(esp - 0x8u);
        const uint32_t t72 = esp;
        esp = t71;
        /* 480233 fstp st(1) */
        /* 480235 lea ecx, [esp + 0x30] */
        ecx = (uint32_t)(esp + 0x30u);
        /* 480239 fstp st(2) */
        /* 48023b fstp st(0) */
        /* 48023d fstp st(0) */
        /* 48023f fld dword ptr [esp + 0x8c] */
        const double t73 = (double)ldf((gp(g, esp) + 0x8c));
        /* 480246 fld dword ptr [esp + 0x28] */
        const double t74 = (double)ldf((gp(g, esp) + 0x28));
        /* 48024a fld st(0) */
        /* 48024c faddp st(2), st */
        const double t75 = R(t73 + t74);
        /* 48024e fxch st(1) */
        /* 480250 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t75);
        /* 480254 fld dword ptr [esp + 0x28] */
        const double t76 = (double)ldf((gp(g, esp) + 0x28));
        /* 480258 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t76);
        /* 48025c fadd dword ptr [esp + 0xa0] */
        const double t77 = R(t74 + (double)ldf((gp(g, esp) + 0xa0)));
        /* 480263 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t77);
        /* 480267 fld dword ptr [esp + 0x28] */
        const double t78 = (double)ldf((gp(g, esp) + 0x28));
        /* 48026b fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t78);
        /* 48026e call 0x47fd60 */
        CALL(nh_47fd60, 0x47fd60u, 0x480273u, 0, 0);
        /* 480273 add esp, 0x8 */
        const uint32_t t79 = (uint32_t)(esp + 0x8u);
        esp = t79;
        /* 480276 test eax, eax */
        const uint32_t t80 = (eax & eax);
        /* 480278 je 0x480c24 */
        if (t80 == 0) {
        fl_z = t80 == 0; fl_s = ((int32_t)t80 < 0);
        goto L_480c24;
        }
        fl_z = t80 == 0; fl_s = ((int32_t)t80 < 0);
        goto L_48027e;
        L_4801fe: COVX(0x4801fe);
        /* 4801fe fld dword ptr [esp + 0x10] */
        const double t81 = (double)ldf((gp(g, esp) + 0x10));
        /* 480202 fadd dword ptr [esp + 0x7c] */
        const double t82 = R(t81 + (double)ldf((gp(g, esp) + 0x7c)));
        /* 480206 fsub qword ptr [0x905030] */
        const double t83 = R(t82 - ldd(g + (uint32_t)(0x905030u)));
        /* 48020c fcomp st(1) */
        const unsigned t84 = cmpcc(t83, x[0]);
        /* 48020e fnstsw ax */
        ax_sw = X86C_FNSTSW(t84, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480210 test ah, 0x5 */
        /* 480213 jp 0x480354 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_480354;
        }
        goto L_480219;
        L_480c06: COVX(0x480c06);
        /* 480c06 fstp st(1) */
        /* 480c08 pop edi */
        const uint32_t t85 = rd32(gp(g, esp));
        esp += 4;
        edi = t85;
        /* 480c09 fstp st(2) */
        /* 480c0b pop esi */
        const uint32_t t86 = rd32(gp(g, esp));
        esp += 4;
        esi = t86;
        /* 480c0c fstp st(0) */
        /* 480c0e pop ebp */
        const uint32_t t87 = rd32(gp(g, esp));
        esp += 4;
        ebp = t87;
        /* 480c0f fstp st(0) */
        /* 480c11 pop ebx */
        const uint32_t t88 = rd32(gp(g, esp));
        esp += 4;
        ebx = t88;
        /* 480c12 fld dword ptr [esp + 0x8c] */
        const double t89 = (double)ldf((gp(g, esp) + 0x8c));
        /* 480c19 add esp, 0xa0 */
        const uint32_t t90 = (uint32_t)(esp + 0xa0u);
        esp = t90;
        /* 480c1f ret  */
        { const double n0_ = t89; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_480494: COVX(0x480494);
        /* 480494 fxch st(2) */
        /* 480496 fcomp st(3) */
        const unsigned t91 = cmpcc(x[2], x[3]);
        /* 480498 fnstsw ax */
        ax_sw = X86C_FNSTSW(t91, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48049a fstp st(2) */
        /* 48049c test ah, 0x41 */
        /* 48049f jne 0x480c20 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_480c20;
        }
        goto L_4804a5;
        L_48037d: COVX(0x48037d);
        /* 48037d fstp st(3) */
        /* 48037f sub esp, 0x8 */
        const uint32_t t92 = (uint32_t)(esp - 0x8u);
        const uint32_t t93 = esp;
        esp = t92;
        /* 480382 fstp st(0) */
        /* 480384 lea ecx, [esp + 0x30] */
        ecx = (uint32_t)(esp + 0x30u);
        /* 480388 fstp st(1) */
        /* 48038a fstp st(2) */
        /* 48038c fstp st(0) */
        /* 48038e fstp st(0) */
        /* 480390 fld dword ptr [esp + 0x3c] */
        const double t94 = (double)ldf((gp(g, esp) + 0x3c));
        /* 480394 fld qword ptr [0x905050] */
        const double t95 = ldd(g + (uint32_t)(0x905050u));
        /* 48039a fmul st(1), st */
        const double t96 = R(t94 * t95);
        /* 48039c fxch st(1) */
        /* 48039e fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t96);
        /* 4803a2 fld dword ptr [esp + 0x28] */
        const double t97 = (double)ldf((gp(g, esp) + 0x28));
        /* 4803a6 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t97);
        /* 4803aa fmul dword ptr [esp + 0x58] */
        const double t98 = R(t95 * (double)ldf((gp(g, esp) + 0x58)));
        /* 4803ae fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t98);
        /* 4803b2 fld dword ptr [esp + 0x28] */
        const double t99 = (double)ldf((gp(g, esp) + 0x28));
        /* 4803b6 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t99);
        /* 4803b9 call 0x47fd60 */
        CALL(nh_47fd60, 0x47fd60u, 0x4803beu, 0, 0);
        /* 4803be add esp, 0x8 */
        const uint32_t t100 = (uint32_t)(esp + 0x8u);
        esp = t100;
        /* 4803c1 test eax, eax */
        const uint32_t t101 = (eax & eax);
        /* 4803c3 je 0x480c24 */
        if (t101 == 0) {
        fl_z = t101 == 0; fl_s = ((int32_t)t101 < 0);
        goto L_480c24;
        }
        fl_z = t101 == 0; fl_s = ((int32_t)t101 < 0);
        goto L_4803c9;
        L_480c24: COVX(0x480c24);
        /* 480c24 fld dword ptr [esp + 0x9c] */
        const double t102 = (double)ldf((gp(g, esp) + 0x9c));
        /* 480c2b pop edi */
        const uint32_t t103 = rd32(gp(g, esp));
        esp += 4;
        edi = t103;
        /* 480c2c pop esi */
        const uint32_t t104 = rd32(gp(g, esp));
        esp += 4;
        esi = t104;
        /* 480c2d pop ebp */
        const uint32_t t105 = rd32(gp(g, esp));
        esp += 4;
        ebp = t105;
        /* 480c2e pop ebx */
        const uint32_t t106 = rd32(gp(g, esp));
        esp += 4;
        ebx = t106;
        /* 480c2f add esp, 0xa0 */
        const uint32_t t107 = (uint32_t)(esp + 0xa0u);
        esp = t107;
        /* 480c35 ret  */
        { const double n0_ = t102; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_48027e: COVX(0x48027e);
        /* 48027e mov edi, dword ptr [esp + 0xbc] */
        edi = rd32((gp(g, esp) + 0xbc));
        /* 480285 push esi */
        const uint32_t t108 = esi;
        esp -= 4; wr32(gp(g, esp), t108);
        /* 480286 push edi */
        const uint32_t t109 = edi;
        esp -= 4; wr32(gp(g, esp), t109);
        /* 480287 push ebp */
        const uint32_t t110 = ebp;
        esp -= 4; wr32(gp(g, esp), t110);
        /* 480288 push ebx */
        const uint32_t t111 = ebx;
        esp -= 4; wr32(gp(g, esp), t111);
        /* 480289 call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x48028eu, 0, 0);
        /* 48028e mov ecx, edi */
        ecx = edi;
        /* 480290 push ebx */
        const uint32_t t112 = ebx;
        esp -= 4; wr32(gp(g, esp), t112);
        /* 480291 mov eax, esi */
        eax = esi;
        /* 480293 mov edi, ebp */
        edi = ebp;
        /* 480295 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x48029au, 0, 0);
        /* 48029a mov eax, dword ptr [esp + 0x38] */
        eax = rd32((gp(g, esp) + 0x38));
        /* 48029e mov ecx, dword ptr [esp + 0x68] */
        ecx = rd32((gp(g, esp) + 0x68));
        /* 4802a2 or word ptr [eax + 0x4], 0x8 */
        const uint32_t t113 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x8u);
        wr16((gp(g, eax) + 0x4), t113);
        /* 4802a7 or word ptr [ecx + 0x4], 0x2 */
        const uint32_t t114 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x2u);
        wr16((gp(g, ecx) + 0x4), t114);
        /* 4802ac add esp, 0x14 */
        const uint32_t t115 = (uint32_t)(esp + 0x14u);
        esp = t115;
        /* 4802af mov edi, esi */
        edi = esi;
        /* 4802b1 mov edx, ebp */
        edx = ebp;
        /* 4802b3 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x4802b8u, 0, 0);
        /* 4802b8 test eax, eax */
        const uint32_t t116 = (eax & eax);
        /* 4802ba je 0x480330 */
        if (t116 == 0) {
        fl_z = t116 == 0; fl_s = ((int32_t)t116 < 0);
        goto L_480330;
        }
        fl_z = t116 == 0; fl_s = ((int32_t)t116 < 0);
        goto L_4802bc;
        L_480219: COVX(0x480219);
        /* 480219 fld st(1) */
        /* 48021b fsub st, st(1) */
        const double t117 = R(x[1] - x[0]);
        /* 48021d fcomp qword ptr [0x904e00] */
        const unsigned t118 = cmpcc(t117, ldd(g + (uint32_t)(0x904e00u)));
        /* 480223 fnstsw ax */
        ax_sw = X86C_FNSTSW(t118, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480225 test ah, 0x5 */
        /* 480228 jp 0x480354 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_480354;
        }
        goto L_48022e;
        L_480c20: COVX(0x480c20);
        /* 480c20 fstp st(1) */
        /* 480c22 fstp st(0) */
        goto L_480c24;
        L_4804a5: COVX(0x4804a5);
        /* 4804a5 fld dword ptr [0x8af004] */
        const double t119 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4804ab mov eax, dword ptr [esp + 0x28] */
        eax = rd32((gp(g, esp) + 0x28));
        /* 4804af fst dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t119);
        /* 4804b3 mov ecx, dword ptr [esp + 0x2c] */
        ecx = rd32((gp(g, esp) + 0x2c));
        /* 4804b7 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t119);
        /* 4804bb sub esp, 0x8 */
        const uint32_t t120 = (uint32_t)(esp - 0x8u);
        const uint32_t t121 = esp;
        esp = t120;
        /* 4804be fld dword ptr [0xc5d234] */
        const double t122 = (double)ldf(g + (uint32_t)(0xc5d234u));
        /* 4804c4 mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 4804c8 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t122);
        /* 4804cc mov eax, dword ptr [esp + 0x38] */
        eax = rd32((gp(g, esp) + 0x38));
        /* 4804d0 fld dword ptr [esp + 0x30] */
        const double t123 = (double)ldf((gp(g, esp) + 0x30));
        /* 4804d4 mov dword ptr [esp + 0x20], ecx */
        wr32((gp(g, esp) + 0x20), ecx);
        /* 4804d8 fsub dword ptr [esp + 0x40] */
        const double t124 = R(t123 - (double)ldf((gp(g, esp) + 0x40)));
        /* 4804dc lea ecx, [esp + 0x40] */
        ecx = (uint32_t)(esp + 0x40u);
        /* 4804e0 xor edx, edx */
        edx = 0u;
        /* 4804e2 mov dword ptr [esp + 0x24], eax */
        wr32((gp(g, esp) + 0x24), eax);
        /* 4804e6 fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t124);
        /* 4804ea fsubrp st(1), st */
        const double t125 = R(x[0] - x[1]);
        /* 4804ec fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t125);
        /* 4804f0 fld dword ptr [esp + 0x38] */
        const double t126 = (double)ldf((gp(g, esp) + 0x38));
        /* 4804f4 fsub dword ptr [esp + 0x48] */
        const double t127 = R(t126 - (double)ldf((gp(g, esp) + 0x48)));
        /* 4804f8 fstp dword ptr [esp + 0x68] */
        stf((gp(g, esp) + 0x68), (float)t127);
        /* 4804fc fld dword ptr [esp + 0x3c] */
        const double t128 = (double)ldf((gp(g, esp) + 0x3c));
        /* 480500 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t128);
        /* 480504 fld dword ptr [esp + 0x58] */
        const double t129 = (double)ldf((gp(g, esp) + 0x58));
        /* 480508 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t129);
        /* 48050b call 0x47fd60 */
        CALL(nh_47fd60, 0x47fd60u, 0x480510u, 0, 0);
        /* 480510 add esp, 0x8 */
        const uint32_t t130 = (uint32_t)(esp + 0x8u);
        esp = t130;
        /* 480513 test eax, eax */
        const uint32_t t131 = (eax & eax);
        /* 480515 je 0x4806d2 */
        if (t131 == 0) {
        fl_z = t131 == 0; fl_s = ((int32_t)t131 < 0);
        goto L_4806d2;
        }
        fl_z = t131 == 0; fl_s = ((int32_t)t131 < 0);
        goto L_48051b;
        L_4803c9: COVX(0x4803c9);
        /* 4803c9 mov edi, dword ptr [esp + 0xbc] */
        edi = rd32((gp(g, esp) + 0xbc));
        /* 4803d0 push esi */
        const uint32_t t132 = esi;
        esp -= 4; wr32(gp(g, esp), t132);
        /* 4803d1 push edi */
        const uint32_t t133 = edi;
        esp -= 4; wr32(gp(g, esp), t133);
        /* 4803d2 push ebp */
        const uint32_t t134 = ebp;
        esp -= 4; wr32(gp(g, esp), t134);
        /* 4803d3 push ebx */
        const uint32_t t135 = ebx;
        esp -= 4; wr32(gp(g, esp), t135);
        /* 4803d4 call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x4803d9u, 0, 0);
        /* 4803d9 mov ecx, edi */
        ecx = edi;
        /* 4803db push ebx */
        const uint32_t t136 = ebx;
        esp -= 4; wr32(gp(g, esp), t136);
        /* 4803dc mov eax, esi */
        eax = esi;
        /* 4803de mov edi, ebp */
        edi = ebp;
        /* 4803e0 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x4803e5u, 0, 0);
        /* 4803e5 mov eax, dword ptr [esp + 0x38] */
        eax = rd32((gp(g, esp) + 0x38));
        /* 4803e9 mov ecx, dword ptr [esp + 0x68] */
        ecx = rd32((gp(g, esp) + 0x68));
        /* 4803ed or word ptr [eax + 0x4], 0x2 */
        const uint32_t t137 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x2u);
        wr16((gp(g, eax) + 0x4), t137);
        /* 4803f2 or word ptr [ecx + 0x4], 0x8 */
        const uint32_t t138 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x8u);
        wr16((gp(g, ecx) + 0x4), t138);
        /* 4803f7 add esp, 0x14 */
        const uint32_t t139 = (uint32_t)(esp + 0x14u);
        esp = t139;
        /* 4803fa mov edi, esi */
        edi = esi;
        /* 4803fc mov edx, ebp */
        edx = ebp;
        /* 4803fe call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x480403u, 0, 0);
        /* 480403 test eax, eax */
        const uint32_t t140 = (eax & eax);
        /* 480405 je 0x48045f */
        if (t140 == 0) {
        fl_z = t140 == 0; fl_s = ((int32_t)t140 < 0);
        goto L_48045f;
        }
        fl_z = t140 == 0; fl_s = ((int32_t)t140 < 0);
        goto L_480407;
        L_480330: COVX(0x480330);
        /* 480330 mov eax, dword ptr [esp + 0xbc] */
        eax = rd32((gp(g, esp) + 0xbc));
        /* 480337 push ebp */
        const uint32_t t141 = ebp;
        esp -= 4; wr32(gp(g, esp), t141);
        /* 480338 mov edi, esi */
        edi = esi;
        /* 48033a call 0x47ed60 */
        CALL(sub_47ed60, 0x47ed60u, 0x48033fu, 0, 0);
        /* 48033f fld dword ptr [esp + 0xa0] */
        const double t142 = (double)ldf((gp(g, esp) + 0xa0));
        /* 480346 add esp, 0x4 */
        const uint32_t t143 = (uint32_t)(esp + 0x4u);
        esp = t143;
        /* 480349 pop edi */
        const uint32_t t144 = rd32(gp(g, esp));
        esp += 4;
        edi = t144;
        /* 48034a pop esi */
        const uint32_t t145 = rd32(gp(g, esp));
        esp += 4;
        esi = t145;
        /* 48034b pop ebp */
        const uint32_t t146 = rd32(gp(g, esp));
        esp += 4;
        ebp = t146;
        /* 48034c pop ebx */
        const uint32_t t147 = rd32(gp(g, esp));
        esp += 4;
        ebx = t147;
        /* 48034d add esp, 0xa0 */
        const uint32_t t148 = (uint32_t)(esp + 0xa0u);
        esp = t148;
        /* 480353 ret  */
        { const double n0_ = t142; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_4802bc: COVX(0x4802bc);
        /* 4802bc mov edx, dword ptr [esp + 0x24] */
        edx = rd32((gp(g, esp) + 0x24));
        /* 4802c0 cmp word ptr [edx], 0x0 */
        const uint32_t t149 = rd16z(gp(g, edx));
        const uint32_t t150 = 0x0u;
        /* 4802c4 jne 0x4802dc */
        if ((uint16_t)t149 != (uint16_t)t150) {
        fl_z = (uint16_t)t149 == (uint16_t)t150; fl_s = ((int16_t)(uint16_t)(t149 - t150) < 0);
        goto L_4802dc;
        }
        fl_z = (uint16_t)t149 == (uint16_t)t150; fl_s = ((int16_t)(uint16_t)(t149 - t150) < 0);
        goto L_4802c6;
        L_4806d2: COVX(0x4806d2);
        /* 4806d2 fld dword ptr [0x8af004] */
        const double t151 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4806d8 fld dword ptr [esp + 0x58] */
        const double t152 = (double)ldf((gp(g, esp) + 0x58));
        /* 4806dc fcom st(1) */
        const unsigned t153 = cmpcc(t152, t151);
        /* 4806de fnstsw ax */
        ax_sw = X86C_FNSTSW(t153, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4806e0 fld dword ptr [esp + 0x60] */
        const double t154 = (double)ldf((gp(g, esp) + 0x60));
        /* 4806e4 test ah, 0x1 */
        /* 4806e7 jne 0x4807f1 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = t154; const double n1_ = t152; const double n2_ = t151; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_4807f1;
        }
        { const double n0_ = t154; const double n1_ = t152; const double n2_ = t151; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_4806ed;
        L_48051b: COVX(0x48051b);
        /* 48051b fld dword ptr [esp + 0x34] */
        const double t155 = (double)ldf((gp(g, esp) + 0x34));
        /* 48051f sub esp, 0x8 */
        const uint32_t t156 = (uint32_t)(esp - 0x8u);
        const uint32_t t157 = esp;
        esp = t156;
        /* 480522 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t155);
        /* 480526 lea ecx, [esp + 0x30] */
        ecx = (uint32_t)(esp + 0x30u);
        /* 48052a fld dword ptr [esp + 0x58] */
        const double t158 = (double)ldf((gp(g, esp) + 0x58));
        /* 48052e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t158);
        /* 480531 call 0x47fd60 */
        CALL(nh_47fd60, 0x47fd60u, 0x480536u, 0, 0);
        /* 480536 add esp, 0x8 */
        const uint32_t t159 = (uint32_t)(esp + 0x8u);
        esp = t159;
        /* 480539 test eax, eax */
        const uint32_t t160 = (eax & eax);
        /* 48053b je 0x480c24 */
        if (t160 == 0) {
        fl_z = t160 == 0; fl_s = ((int32_t)t160 < 0);
        goto L_480c24;
        }
        fl_z = t160 == 0; fl_s = ((int32_t)t160 < 0);
        goto L_480541;
        L_48045f: COVX(0x48045f);
        /* 48045f mov eax, ebx */
        eax = ebx;
        /* 480461 mov ebx, dword ptr [esp + 0xbc] */
        ebx = rd32((gp(g, esp) + 0xbc));
        /* 480468 push esi */
        const uint32_t t161 = esi;
        esp -= 4; wr32(gp(g, esp), t161);
        /* 480469 mov edi, ebp */
        edi = ebp;
        /* 48046b call 0x47ed60 */
        CALL(sub_47ed60, 0x47ed60u, 0x480470u, 0, 0);
        /* 480470 fld dword ptr [esp + 0xa0] */
        const double t162 = (double)ldf((gp(g, esp) + 0xa0));
        /* 480477 add esp, 0x4 */
        const uint32_t t163 = (uint32_t)(esp + 0x4u);
        esp = t163;
        /* 48047a pop edi */
        const uint32_t t164 = rd32(gp(g, esp));
        esp += 4;
        edi = t164;
        /* 48047b pop esi */
        const uint32_t t165 = rd32(gp(g, esp));
        esp += 4;
        esi = t165;
        /* 48047c pop ebp */
        const uint32_t t166 = rd32(gp(g, esp));
        esp += 4;
        ebp = t166;
        /* 48047d pop ebx */
        const uint32_t t167 = rd32(gp(g, esp));
        esp += 4;
        ebx = t167;
        /* 48047e add esp, 0xa0 */
        const uint32_t t168 = (uint32_t)(esp + 0xa0u);
        esp = t168;
        /* 480484 ret  */
        { const double n0_ = t162; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_480407: COVX(0x480407);
        /* 480407 mov ecx, dword ptr [esp + 0x24] */
        ecx = rd32((gp(g, esp) + 0x24));
        /* 48040b cmp word ptr [ecx], 0x0 */
        const uint32_t t169 = rd16z(gp(g, ecx));
        const uint32_t t170 = 0x0u;
        /* 48040f jne 0x480425 */
        if ((uint16_t)t169 != (uint16_t)t170) {
        fl_z = (uint16_t)t169 == (uint16_t)t170; fl_s = ((int16_t)(uint16_t)(t169 - t170) < 0);
        goto L_480425;
        }
        fl_z = (uint16_t)t169 == (uint16_t)t170; fl_s = ((int16_t)(uint16_t)(t169 - t170) < 0);
        goto L_480411;
        L_4802dc: COVX(0x4802dc);
        /* 4802dc mov edi, dword ptr [esp + 0x68] */
        edi = rd32((gp(g, esp) + 0x68));
        goto L_4802e0;
        L_4802c6: COVX(0x4802c6);
        /* 4802c6 mov eax, ebx */
        eax = ebx;
        /* 4802c8 call 0x4866c0 */
        CALL(sub_4866c0, 0x4866c0u, 0x4802cdu, 0, 0);
        /* 4802cd test eax, eax */
        const uint32_t t171 = (eax & eax);
        /* 4802cf je 0x4802dc */
        if (t171 == 0) {
        fl_z = t171 == 0; fl_s = ((int32_t)t171 < 0);
        goto L_4802dc;
        }
        fl_z = t171 == 0; fl_s = ((int32_t)t171 < 0);
        goto L_4802d1;
        L_4807f1: COVX(0x4807f1);
        /* 4807f1 fld dword ptr [esp + 0x90] */
        const double t172 = (double)ldf((gp(g, esp) + 0x90));
        /* 4807f8 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t172);
        /* 4807fc fld dword ptr [esp + 0x38] */
        const double t173 = (double)ldf((gp(g, esp) + 0x38));
        /* 480800 fld dword ptr [esp + 0x10] */
        const double t174 = (double)ldf((gp(g, esp) + 0x10));
        /* 480804 fcom st(1) */
        const unsigned t175 = cmpcc(t174, t173);
        /* 480806 fnstsw ax */
        ax_sw = X86C_FNSTSW(t175, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480808 test ah, 0x41 */
        /* 48080b jp 0x4809c1 */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = t174; const double n1_ = t173; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4809c1;
        }
        { const double n0_ = t174; const double n1_ = t173; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_480811;
        L_4806ed: COVX(0x4806ed);
        /* 4806ed fld qword ptr [esp + 0xa8] */
        const double t176 = ldd((gp(g, esp) + 0xa8));
        /* 4806f4 fchs  */
        const double t177 = -t176;
        /* 4806f6 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t177);
        /* 4806fa fld dword ptr [esp + 0x38] */
        const double t178 = (double)ldf((gp(g, esp) + 0x38));
        /* 4806fe fld dword ptr [esp + 0x10] */
        const double t179 = (double)ldf((gp(g, esp) + 0x10));
        /* 480702 fcom st(1) */
        const unsigned t180 = cmpcc(t179, t178);
        /* 480704 fnstsw ax */
        ax_sw = X86C_FNSTSW(t180, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480706 test ah, 0x1 */
        /* 480709 jne 0x4809c1 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = t179; const double n1_ = t178; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4809c1;
        }
        { const double n0_ = t179; const double n1_ = t178; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48070f;
        L_480541: COVX(0x480541);
        /* 480541 mov edi, dword ptr [esp + 0xbc] */
        edi = rd32((gp(g, esp) + 0xbc));
        /* 480548 push esi */
        const uint32_t t181 = esi;
        esp -= 4; wr32(gp(g, esp), t181);
        /* 480549 push edi */
        const uint32_t t182 = edi;
        esp -= 4; wr32(gp(g, esp), t182);
        /* 48054a push ebp */
        const uint32_t t183 = ebp;
        esp -= 4; wr32(gp(g, esp), t183);
        /* 48054b push ebx */
        const uint32_t t184 = ebx;
        esp -= 4; wr32(gp(g, esp), t184);
        /* 48054c call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x480551u, 0, 0);
        /* 480551 mov ecx, edi */
        ecx = edi;
        /* 480553 push ebx */
        const uint32_t t185 = ebx;
        esp -= 4; wr32(gp(g, esp), t185);
        /* 480554 mov eax, esi */
        eax = esi;
        /* 480556 mov edi, ebp */
        edi = ebp;
        /* 480558 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x48055du, 0, 0);
        /* 48055d fld dword ptr [esp + 0x48] */
        const double t186 = (double)ldf((gp(g, esp) + 0x48));
        /* 480561 mov eax, dword ptr [esp + 0x38] */
        eax = rd32((gp(g, esp) + 0x38));
        /* 480565 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t186);
        /* 480569 fld dword ptr [esp + 0x64] */
        const double t187 = (double)ldf((gp(g, esp) + 0x64));
        /* 48056d mov ecx, 0x4 */
        ecx = 0x4u;
        /* 480572 or word ptr [eax + 0x4], cx */
        const uint32_t t188 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t188);
        /* 480576 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t187);
        /* 48057a mov eax, dword ptr [esp + 0x68] */
        eax = rd32((gp(g, esp) + 0x68));
        /* 48057e or word ptr [eax + 0x4], cx */
        const uint32_t t189 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t189);
        /* 480582 add esp, 0xc */
        const uint32_t t190 = (uint32_t)(esp + 0xcu);
        esp = t190;
        /* 480585 lea ecx, [esp + 0x40] */
        ecx = (uint32_t)(esp + 0x40u);
        /* 480589 call 0x47fdb0 */
        CALL(sub_47fdb0, 0x47fdb0u, 0x48058eu, 0, 0);
        /* 48058e add esp, 0x8 */
        const uint32_t t191 = (uint32_t)(esp + 0x8u);
        esp = t191;
        /* 480591 cmp eax, 0x3 */
        const uint32_t t192 = eax;
        const uint32_t t193 = 0x3u;
        /* 480594 ja 0x480b4d */
        if (t192 > t193) {
        fl_z = (uint32_t)t192 == (uint32_t)t193; fl_s = ((int32_t)(uint32_t)(t192 - t193) < 0);
        goto L_480b4d;
        }
        fl_z = (uint32_t)t192 == (uint32_t)t193; fl_s = ((int32_t)(uint32_t)(t192 - t193) < 0);
        goto L_48059a;
        L_480425: COVX(0x480425);
        /* 480425 mov eax, dword ptr [esp + 0x64] */
        eax = rd32((gp(g, esp) + 0x64));
        /* 480429 or word ptr [eax + 0x4], 0x20 */
        const uint32_t t194 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x20u);
        wr16((gp(g, eax) + 0x4), t194);
        /* 48042e mov eax, ebx */
        eax = ebx;
        /* 480430 call 0x46dcc0 */
        CALL(sub_46dcc0, 0x46dcc0u, 0x480435u, 0, 0);
        /* 480435 test eax, eax */
        const uint32_t t195 = (eax & eax);
        /* 480437 jl 0x48045f */
        if (((int32_t)t195 < 0)) {
        fl_z = t195 == 0; fl_s = ((int32_t)t195 < 0);
        goto L_48045f;
        }
        fl_z = t195 == 0; fl_s = ((int32_t)t195 < 0);
        goto L_480439;
        L_480411: COVX(0x480411);
        /* 480411 mov eax, ebx */
        eax = ebx;
        /* 480413 call 0x4866c0 */
        CALL(sub_4866c0, 0x4866c0u, 0x480418u, 0, 0);
        /* 480418 test eax, eax */
        const uint32_t t196 = (eax & eax);
        /* 48041a je 0x480425 */
        if (t196 == 0) {
        fl_z = t196 == 0; fl_s = ((int32_t)t196 < 0);
        goto L_480425;
        }
        fl_z = t196 == 0; fl_s = ((int32_t)t196 < 0);
        goto L_48041c;
        L_4802e0: COVX(0x4802e0);
        /* 4802e0 mov eax, dword ptr [esp + 0x64] */
        eax = rd32((gp(g, esp) + 0x64));
        /* 4802e4 or word ptr [eax + 0x4], 0x10 */
        const uint32_t t197 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x10u);
        wr16((gp(g, eax) + 0x4), t197);
        /* 4802e9 fld dword ptr [edi + 0x14] */
        const double t198 = (double)ldf((gp(g, edi) + 0x14));
        /* 4802ec fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t198);
        /* 4802f0 lea eax, [esp + 0x70] */
        eax = (uint32_t)(esp + 0x70u);
        /* 4802f4 fld dword ptr [edi + 0x18] */
        const double t199 = (double)ldf((gp(g, edi) + 0x18));
        /* 4802f7 push eax */
        const uint32_t t200 = eax;
        esp -= 4; wr32(gp(g, esp), t200);
        /* 4802f8 fadd dword ptr [esp + 0x90] */
        const double t201 = R(t199 + (double)ldf((gp(g, esp) + 0x90)));
        /* 4802ff mov ecx, ebx */
        ecx = ebx;
        /* 480301 fsub qword ptr [0x9054b0] */
        const double t202 = R(t201 - ldd(g + (uint32_t)(0x9054b0u)));
        /* 480307 fsub dword ptr [esp + 0x98] */
        const double t203 = R(t202 - (double)ldf((gp(g, esp) + 0x98)));
        /* 48030e fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t203);
        /* 480312 fld dword ptr [edi + 0x1c] */
        const double t204 = (double)ldf((gp(g, edi) + 0x1c));
        /* 480315 fstp dword ptr [esp + 0x7c] */
        stf((gp(g, esp) + 0x7c), (float)t204);
        /* 480319 fld dword ptr [esp + 0x78] */
        const double t205 = (double)ldf((gp(g, esp) + 0x78));
        /* 48031d fstp dword ptr [edi + 0x18] */
        stf((gp(g, edi) + 0x18), (float)t205);
        /* 480320 call 0x47ff50 */
        CALL(sub_47ff50, 0x47ff50u, 0x480325u, 0, 0);
        /* 480325 add esp, 0x4 */
        const uint32_t t206 = (uint32_t)(esp + 0x4u);
        esp = t206;
        /* 480328 xor eax, eax */
        eax = 0u;
        /* 48032a mov dword ptr [edi + 0x8], eax */
        wr32((gp(g, edi) + 0x8), eax);
        /* 48032d mov dword ptr [edi + 0x10], eax */
        wr32((gp(g, edi) + 0x10), eax);
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_480330;
        L_4802d1: COVX(0x4802d1);
        /* 4802d1 mov edi, dword ptr [esp + 0x68] */
        edi = rd32((gp(g, esp) + 0x68));
        /* 4802d5 or word ptr [edi + 0x4], 0x20 */
        const uint32_t t207 = (uint32_t)(rd16z((gp(g, edi) + 0x4)) | 0x20u);
        wr16((gp(g, edi) + 0x4), t207);
        /* 4802da jmp 0x4802e0 */
        fl_z = t207 == 0; fl_s = ((int32_t)t207 < 0);
        goto L_4802e0;
        L_4809c1: COVX(0x4809c1);
        /* 4809c1 fstp st(0) */
        /* 4809c3 jmp 0x4808f0 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_4808f0;
        L_480811: COVX(0x480811);
        /* 480811 fld dword ptr [esp + 0x28] */
        const double t208 = (double)ldf((gp(g, esp) + 0x28));
        /* 480815 fcomp st(1) */
        const unsigned t209 = cmpcc(t208, x[0]);
        /* 480817 fnstsw ax */
        ax_sw = X86C_FNSTSW(t209, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480819 test ah, 0x41 */
        /* 48081c jp 0x4809c1 */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        goto L_4809c1;
        }
        goto L_480822;
        L_48070f: COVX(0x48070f);
        /* 48070f fld dword ptr [esp + 0x28] */
        const double t210 = (double)ldf((gp(g, esp) + 0x28));
        /* 480713 fcomp st(1) */
        const unsigned t211 = cmpcc(t210, x[0]);
        /* 480715 fnstsw ax */
        ax_sw = X86C_FNSTSW(t211, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480717 test ah, 0x1 */
        /* 48071a jne 0x4809c1 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_4809c1;
        }
        goto L_480720;
        L_480b4d: COVX(0x480b4d);
        /* 480b4d mov ecx, dword ptr [esp + 0x54] */
        ecx = rd32((gp(g, esp) + 0x54));
        /* 480b51 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 480b55 mov edi, esi */
        edi = esi;
        /* 480b57 mov edx, ebp */
        edx = ebp;
        /* 480b59 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x480b5eu, 0, 0);
        /* 480b5e test eax, eax */
        const uint32_t t212 = (eax & eax);
        /* 480b60 je 0x480c24 */
        if (t212 == 0) {
        fl_z = t212 == 0; fl_s = ((int32_t)t212 < 0);
        goto L_480c24;
        }
        fl_z = t212 == 0; fl_s = ((int32_t)t212 < 0);
        goto L_480b66;
        L_48059a: COVX(0x48059a);
        /* 48059a jmp dword ptr [4*eax + 0x480c38] */
        switch (eax) {
        case 0u:
        goto L_4805a1;
        case 1u:
        goto L_4805f3;
        case 2u:
        goto L_480632;
        case 3u:
        goto L_480684;
        default: __builtin_unreachable();
        }
        L_480439: COVX(0x480439);
        /* 480439 fld dword ptr [esp + 0x80] */
        const double t213 = (double)ldf((gp(g, esp) + 0x80));
        /* 480440 mov edx, dword ptr [4*eax + 0x1de9600] */
        edx = rd32(g + (uint32_t)(4*eax + 0x1de9600u));
        /* 480447 fadd qword ptr [0x9054b0] */
        const double t214 = R(t213 + ldd(g + (uint32_t)(0x9054b0u)));
        /* 48044d fsub dword ptr [esp + 0x88] */
        const double t215 = R(t214 - (double)ldf((gp(g, esp) + 0x88)));
        /* 480454 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t215);
        /* 480458 fld dword ptr [esp + 0x20] */
        const double t216 = (double)ldf((gp(g, esp) + 0x20));
        /* 48045c fstp dword ptr [edx + 0x50] */
        stf((gp(g, edx) + 0x50), (float)t216);
        goto L_48045f;
        L_48041c: COVX(0x48041c);
        /* 48041c mov eax, dword ptr [esp + 0x68] */
        eax = rd32((gp(g, esp) + 0x68));
        /* 480420 or word ptr [eax + 0x4], 0x10 */
        const uint32_t t217 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x10u);
        wr16((gp(g, eax) + 0x4), t217);
        fl_z = t217 == 0; fl_s = ((int32_t)t217 < 0);
        goto L_480425;
        L_4808f0: COVX(0x4808f0);
        /* 4808f0 fxch st(1) */
        /* 4808f2 fcom st(3) */
        const unsigned t218 = cmpcc(x[1], x[3]);
        /* 4808f4 fnstsw ax */
        ax_sw = X86C_FNSTSW(t218, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4808f6 test ah, 0x1 */
        /* 4808f9 jne 0x480a3c */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_480a3c;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_4808ff;
        L_480822: COVX(0x480822);
        /* 480822 fstp st(4) */
        /* 480824 fsubr st, st(3) */
        const double t219 = R(x[0] - x[1]);
        /* 480826 fld st(1) */
        /* 480828 fdiv st, st(3) */
        const double t220 = R(x[2] / x[3]);
        /* 48082a fmul st, st(1) */
        const double t221 = R(t220 * t219);
        /* 48082c fadd dword ptr [esp + 0x40] */
        const double t222 = R(t221 + (double)ldf((gp(g, esp) + 0x40)));
        /* 480830 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t222);
        /* 480834 fld dword ptr [esp + 0x34] */
        const double t223 = (double)ldf((gp(g, esp) + 0x34));
        /* 480838 fld st(0) */
        /* 48083a fchs  */
        const double t224 = -t223;
        /* 48083c fld dword ptr [esp + 0x10] */
        const double t225 = (double)ldf((gp(g, esp) + 0x10));
        /* 480840 fcom st(1) */
        const unsigned t226 = cmpcc(t225, t224);
        /* 480842 fnstsw ax */
        ax_sw = X86C_FNSTSW(t226, 7u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480844 fstp st(1) */
        /* 480846 test ah, 0x1 */
        /* 480849 jne 0x480995 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = t225; const double n1_ = t223; const double n2_ = t219; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_480995;
        }
        { const double n0_ = t225; const double n1_ = t223; const double n2_ = t219; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48084f;
        L_480720: COVX(0x480720);
        /* 480720 fstp st(4) */
        /* 480722 fld st(3) */
        /* 480724 fsub st, st(1) */
        const double t227 = R(x[0] - x[1]);
        /* 480726 fld st(2) */
        /* 480728 fdiv st, st(4) */
        const double t228 = R(x[2] / x[3]);
        /* 48072a fmul st, st(1) */
        const double t229 = R(t228 * t227);
        /* 48072c fadd dword ptr [esp + 0x40] */
        const double t230 = R(t229 + (double)ldf((gp(g, esp) + 0x40)));
        /* 480730 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t230);
        /* 480734 fld dword ptr [esp + 0x34] */
        const double t231 = (double)ldf((gp(g, esp) + 0x34));
        /* 480738 fchs  */
        const double t232 = -t231;
        /* 48073a fld dword ptr [esp + 0x10] */
        const double t233 = (double)ldf((gp(g, esp) + 0x10));
        /* 48073e fcom st(1) */
        const unsigned t234 = cmpcc(t233, t232);
        /* 480740 fnstsw ax */
        ax_sw = X86C_FNSTSW(t234, 7u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480742 fstp st(1) */
        /* 480744 test ah, 0x1 */
        /* 480747 jne 0x4809c8 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = t233; const double n1_ = t227; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_4809c8;
        }
        { const double n0_ = t233; const double n1_ = t227; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48074d;
        L_480b66: COVX(0x480b66);
        /* 480b66 mov ecx, 0x25f02a0 */
        ecx = 0x25f02a0u;
        /* 480b6b call 0x77fe10 */
        CALL(sub_77fe10, 0x77fe10u, 0x480b70u, 0, 0);
        /* 480b70 mov esi, dword ptr [esi + 0x28] */
        esi = rd32((gp(g, esi) + 0x28));
        /* 480b73 mov ecx, dword ptr [esp + 0x64] */
        ecx = rd32((gp(g, esp) + 0x64));
        /* 480b77 add esi, dword ptr [ecx + 0xc] */
        const uint32_t t235 = (uint32_t)(esi + rd32((gp(g, ecx) + 0xc)));
        esi = t235;
        /* 480b7a mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 480b80 je 0x480b94 */
        if (t235 == 0) {
        fl_z = t235 == 0; fl_s = ((int32_t)t235 < 0);
        goto L_480b94;
        }
        fl_z = t235 == 0; fl_s = ((int32_t)t235 < 0);
        goto L_480b82;
        L_4805a1: COVX(0x4805a1);
        /* 4805a1 test dword ptr [esi + 0x4], 0x10000 */
        const uint32_t t236 = (rd32((gp(g, esi) + 0x4)) & 0x10000u);
        /* 4805a8 fld dword ptr [esp + 0x50] */
        const double t237 = (double)ldf((gp(g, esp) + 0x50));
        /* 4805ac fsubr qword ptr [0x9060b0] */
        const double t238 = R(ldd(g + (uint32_t)(0x9060b0u)) - t237);
        /* 4805b2 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t238);
        /* 4805b6 je 0x4805c6 */
        if (t236 == 0) {
        fl_z = t236 == 0; fl_s = ((int32_t)t236 < 0);
        goto L_4805c6;
        }
        fl_z = t236 == 0; fl_s = ((int32_t)t236 < 0);
        goto L_4805b8;
        L_4805f3: COVX(0x4805f3);
        /* 4805f3 test dword ptr [esi + 0x4], 0x10000 */
        const uint32_t t239 = (rd32((gp(g, esi) + 0x4)) & 0x10000u);
        /* 4805fa fld dword ptr [esp + 0x50] */
        const double t240 = (double)ldf((gp(g, esp) + 0x50));
        /* 4805fe fsub qword ptr [0x9060b0] */
        const double t241 = R(t240 - ldd(g + (uint32_t)(0x9060b0u)));
        /* 480604 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t241);
        /* 480608 je 0x48061e */
        if (t239 == 0) {
        fl_z = t239 == 0; fl_s = ((int32_t)t239 < 0);
        goto L_48061e;
        }
        fl_z = t239 == 0; fl_s = ((int32_t)t239 < 0);
        goto L_48060a;
        L_480632: COVX(0x480632);
        /* 480632 test dword ptr [esi + 0x4], 0x10000 */
        const uint32_t t242 = (rd32((gp(g, esi) + 0x4)) & 0x10000u);
        /* 480639 fld dword ptr [esp + 0x34] */
        const double t243 = (double)ldf((gp(g, esp) + 0x34));
        /* 48063d fsubr qword ptr [0x9060b0] */
        const double t244 = R(ldd(g + (uint32_t)(0x9060b0u)) - t243);
        /* 480643 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t244);
        /* 480647 je 0x480657 */
        if (t242 == 0) {
        fl_z = t242 == 0; fl_s = ((int32_t)t242 < 0);
        goto L_480657;
        }
        fl_z = t242 == 0; fl_s = ((int32_t)t242 < 0);
        goto L_480649;
        L_480684: COVX(0x480684);
        /* 480684 test dword ptr [esi + 0x4], 0x10000 */
        const uint32_t t245 = (rd32((gp(g, esi) + 0x4)) & 0x10000u);
        /* 48068b fld dword ptr [esp + 0x34] */
        const double t246 = (double)ldf((gp(g, esp) + 0x34));
        /* 48068f fsub qword ptr [0x9060b0] */
        const double t247 = R(t246 - ldd(g + (uint32_t)(0x9060b0u)));
        /* 480695 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t247);
        /* 480699 je 0x4806a9 */
        if (t245 == 0) {
        fl_z = t245 == 0; fl_s = ((int32_t)t245 < 0);
        goto L_4806a9;
        }
        fl_z = t245 == 0; fl_s = ((int32_t)t245 < 0);
        goto L_48069b;
        L_480a3c: COVX(0x480a3c);
        /* 480a3c fld dword ptr [esp + 0x6c] */
        const double t248 = (double)ldf((gp(g, esp) + 0x6c));
        /* 480a40 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t248);
        /* 480a44 fld dword ptr [esp + 0x40] */
        const double t249 = (double)ldf((gp(g, esp) + 0x40));
        /* 480a48 fld dword ptr [esp + 0x10] */
        const double t250 = (double)ldf((gp(g, esp) + 0x10));
        /* 480a4c fcom st(1) */
        const unsigned t251 = cmpcc(t250, t249);
        /* 480a4e fnstsw ax */
        ax_sw = X86C_FNSTSW(t251, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480a50 test ah, 0x41 */
        /* 480a53 jp 0x480b27 */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = t250; const double n1_ = t249; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_480b27;
        }
        { const double n0_ = t250; const double n1_ = t249; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_480a59;
        L_4808ff: COVX(0x4808ff);
        /* 4808ff fld qword ptr [esp + 0xa0] */
        const double t252 = ldd((gp(g, esp) + 0xa0));
        /* 480906 fchs  */
        const double t253 = -t252;
        /* 480908 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t253);
        /* 48090c fld dword ptr [esp + 0x40] */
        const double t254 = (double)ldf((gp(g, esp) + 0x40));
        /* 480910 fld dword ptr [esp + 0x10] */
        const double t255 = (double)ldf((gp(g, esp) + 0x10));
        /* 480914 fcom st(1) */
        const unsigned t256 = cmpcc(t255, t254);
        /* 480916 fnstsw ax */
        ax_sw = X86C_FNSTSW(t256, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480918 test ah, 0x1 */
        /* 48091b jne 0x480b27 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = t255; const double n1_ = t254; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_480b27;
        }
        { const double n0_ = t255; const double n1_ = t254; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_480921;
        L_480995: COVX(0x480995);
        /* 480995 fstp st(2) */
        /* 480997 fstp st(1) */
        /* 480999 fstp st(3) */
        /* 48099b fstp st(2) */
        /* 48099d fld dword ptr [esp + 0x38] */
        const double t257 = (double)ldf((gp(g, esp) + 0x38));
        /* 4809a1 fld dword ptr [0x8af004] */
        const double t258 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4809a7 jmp 0x4808ec */
        { const double n0_ = t258; const double n1_ = t257; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_4808ec;
        L_48084f: COVX(0x48084f);
        /* 48084f fcom st(1) */
        const unsigned t259 = cmpcc(x[0], x[1]);
        /* 480851 fnstsw ax */
        ax_sw = X86C_FNSTSW(t259, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480853 fstp st(1) */
        /* 480855 test ah, 0x41 */
        /* 480858 jp 0x4809ac */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4809ac;
        }
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48085e;
        L_4809c8: COVX(0x4809c8);
        /* 4809c8 fstp st(1) */
        /* 4809ca fstp st(0) */
        /* 4809cc fstp st(3) */
        /* 4809ce fld dword ptr [0x8af004] */
        const double t260 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4809d4 fxch st(3) */
        /* 4809d6 jmp 0x4808f0 */
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = t260; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_4808f0;
        L_48074d: COVX(0x48074d);
        /* 48074d fld dword ptr [esp + 0x34] */
        const double t261 = (double)ldf((gp(g, esp) + 0x34));
        /* 480751 fcomp st(1) */
        const unsigned t262 = cmpcc(t261, x[0]);
        /* 480753 fnstsw ax */
        ax_sw = X86C_FNSTSW(t262, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480755 test ah, 0x1 */
        /* 480758 jne 0x4809c8 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_4809c8;
        }
        goto L_48075e;
        L_480b94: COVX(0x480b94);
        /* 480b94 lea edx, [esp + 0x28] */
        edx = (uint32_t)(esp + 0x28u);
        /* 480b98 lea eax, [esp + 0x14] */
        eax = (uint32_t)(esp + 0x14u);
        /* 480b9c mov ecx, edi */
        ecx = edi;
        /* 480b9e call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x480ba3u, 0, 0);
        /* 480ba3 mov edx, dword ptr [esp + 0x24] */
        edx = rd32((gp(g, esp) + 0x24));
        /* 480ba7 add edx, 0x90 */
        const uint32_t t263 = (uint32_t)(edx + 0x90u);
        edx = t263;
        /* 480bad lea eax, [esp + 0x44] */
        eax = (uint32_t)(esp + 0x44u);
        /* 480bb1 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x480bb6u, 0, 0);
        /* 480bb6 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x480bbbu, 0, 0);
        /* 480bbb fld dword ptr [esp + 0x28] */
        const double t264 = (double)ldf((gp(g, esp) + 0x28));
        /* 480bbf fadd dword ptr [esp + 0x70] */
        const double t265 = R(t264 + (double)ldf((gp(g, esp) + 0x70)));
        /* 480bc3 mov eax, dword ptr [esp + 0x68] */
        eax = rd32((gp(g, esp) + 0x68));
        /* 480bc7 lea ecx, [eax + 0x14] */
        ecx = (uint32_t)(eax + 0x14u);
        /* 480bca push ecx */
        const uint32_t t266 = ecx;
        esp -= 4; wr32(gp(g, esp), t266);
        /* 480bcb fstp dword ptr [ecx] */
        stf(gp(g, ecx), (float)t265);
        /* 480bcd mov ecx, ebx */
        ecx = ebx;
        /* 480bcf fld dword ptr [esp + 0x30] */
        const double t267 = (double)ldf((gp(g, esp) + 0x30));
        /* 480bd3 fadd dword ptr [esp + 0x78] */
        const double t268 = R(t267 + (double)ldf((gp(g, esp) + 0x78)));
        /* 480bd7 fsub dword ptr [esp + 0x80] */
        const double t269 = R(t268 - (double)ldf((gp(g, esp) + 0x80)));
        /* 480bde fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t269);
        /* 480be1 fld dword ptr [esp + 0x34] */
        const double t270 = (double)ldf((gp(g, esp) + 0x34));
        /* 480be5 fadd dword ptr [esp + 0x7c] */
        const double t271 = R(t270 + (double)ldf((gp(g, esp) + 0x7c)));
        /* 480be9 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t271);
        /* 480bec call 0x47ff50 */
        CALL(sub_47ff50, 0x47ff50u, 0x480bf1u, 0, 0);
        /* 480bf1 fld dword ptr [esp + 0xa0] */
        const double t272 = (double)ldf((gp(g, esp) + 0xa0));
        /* 480bf8 add esp, 0x4 */
        const uint32_t t273 = (uint32_t)(esp + 0x4u);
        esp = t273;
        /* 480bfb pop edi */
        const uint32_t t274 = rd32(gp(g, esp));
        esp += 4;
        edi = t274;
        /* 480bfc pop esi */
        const uint32_t t275 = rd32(gp(g, esp));
        esp += 4;
        esi = t275;
        /* 480bfd pop ebp */
        const uint32_t t276 = rd32(gp(g, esp));
        esp += 4;
        ebp = t276;
        /* 480bfe pop ebx */
        const uint32_t t277 = rd32(gp(g, esp));
        esp += 4;
        ebx = t277;
        /* 480bff add esp, 0xa0 */
        const uint32_t t278 = (uint32_t)(esp + 0xa0u);
        esp = t278;
        /* 480c05 ret  */
        { const double n0_ = t272; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_480b82: COVX(0x480b82);
        /* 480b82 push esi */
        const uint32_t t279 = esi;
        esp -= 4; wr32(gp(g, esp), t279);
        /* 480b83 mov ebx, edi */
        ebx = edi;
        /* 480b85 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x480b8au, 0, 0);
        /* 480b8a mov ebx, dword ptr [esp + 0xb8] */
        ebx = rd32((gp(g, esp) + 0xb8));
        /* 480b91 add esp, 0x4 */
        const uint32_t t280 = (uint32_t)(esp + 0x4u);
        esp = t280;
        fl_z = t280 == 0; fl_s = ((int32_t)t280 < 0);
        goto L_480b94;
        L_4805c6: COVX(0x4805c6);
        /* 4805c6 fld dword ptr [esp + 0x2c] */
        const double t281 = (double)ldf((gp(g, esp) + 0x2c));
        /* 4805ca fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t281);
        /* 4805ce fld dword ptr [esp + 0x30] */
        const double t282 = (double)ldf((gp(g, esp) + 0x30));
        { const double n0_ = t282; x[0] = n0_; }
        goto L_4805d2;
        L_4805b8: COVX(0x4805b8);
        /* 4805b8 fld dword ptr [esp + 0x3c] */
        const double t283 = (double)ldf((gp(g, esp) + 0x3c));
        /* 4805bc fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t283);
        /* 4805c0 fld dword ptr [esp + 0x40] */
        const double t284 = (double)ldf((gp(g, esp) + 0x40));
        /* 4805c4 jmp 0x4805d2 */
        { const double n0_ = t284; x[0] = n0_; }
        goto L_4805d2;
        L_48061e: COVX(0x48061e);
        /* 48061e fld dword ptr [esp + 0x2c] */
        const double t285 = (double)ldf((gp(g, esp) + 0x2c));
        /* 480622 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t285);
        /* 480626 fld dword ptr [esp + 0x30] */
        const double t286 = (double)ldf((gp(g, esp) + 0x30));
        /* 48062a fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t286);
        /* 48062e fld1  */
        /* 480630 jmp 0x4805dc */
        { const double n0_ = 1.0; x[0] = n0_; }
        goto L_4805dc;
        L_48060a: COVX(0x48060a);
        /* 48060a fld dword ptr [esp + 0x3c] */
        const double t287 = (double)ldf((gp(g, esp) + 0x3c));
        /* 48060e fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t287);
        /* 480612 fld dword ptr [esp + 0x40] */
        const double t288 = (double)ldf((gp(g, esp) + 0x40));
        /* 480616 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t288);
        /* 48061a fld1  */
        /* 48061c jmp 0x4805dc */
        { const double n0_ = 1.0; x[0] = n0_; }
        goto L_4805dc;
        L_480657: COVX(0x480657);
        /* 480657 fld dword ptr [esp + 0x2c] */
        const double t289 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48065b fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t289);
        /* 48065f fld dword ptr [esp + 0x28] */
        const double t290 = (double)ldf((gp(g, esp) + 0x28));
        { const double n0_ = t290; x[0] = n0_; }
        goto L_480663;
        L_480649: COVX(0x480649);
        /* 480649 fld dword ptr [esp + 0x3c] */
        const double t291 = (double)ldf((gp(g, esp) + 0x3c));
        /* 48064d fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t291);
        /* 480651 fld dword ptr [esp + 0x38] */
        const double t292 = (double)ldf((gp(g, esp) + 0x38));
        /* 480655 jmp 0x480663 */
        { const double n0_ = t292; x[0] = n0_; }
        goto L_480663;
        L_4806a9: COVX(0x4806a9);
        /* 4806a9 fld dword ptr [esp + 0x2c] */
        const double t293 = (double)ldf((gp(g, esp) + 0x2c));
        /* 4806ad fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t293);
        /* 4806b1 fld dword ptr [esp + 0x28] */
        const double t294 = (double)ldf((gp(g, esp) + 0x28));
        { const double n0_ = t294; x[0] = n0_; }
        goto L_4806b5;
        L_48069b: COVX(0x48069b);
        /* 48069b fld dword ptr [esp + 0x3c] */
        const double t295 = (double)ldf((gp(g, esp) + 0x3c));
        /* 48069f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t295);
        /* 4806a3 fld dword ptr [esp + 0x38] */
        const double t296 = (double)ldf((gp(g, esp) + 0x38));
        /* 4806a7 jmp 0x4806b5 */
        { const double n0_ = t296; x[0] = n0_; }
        goto L_4806b5;
        L_480b27: COVX(0x480b27);
        /* 480b27 fstp st(4) */
        /* 480b29 fstp st(0) */
        /* 480b2b fstp st(0) */
        /* 480b2d fstp st(1) */
        /* 480b2f jmp 0x480b41 */
        { const double n0_ = x[3]; const double n1_ = x[5]; x[0] = n0_; x[1] = n1_; }
        goto L_480b41;
        L_480a59: COVX(0x480a59);
        /* 480a59 fld dword ptr [esp + 0x30] */
        const double t297 = (double)ldf((gp(g, esp) + 0x30));
        /* 480a5d fcomp st(1) */
        const unsigned t298 = cmpcc(t297, x[0]);
        /* 480a5f fnstsw ax */
        ax_sw = X86C_FNSTSW(t298, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480a61 test ah, 0x41 */
        /* 480a64 jp 0x480b27 */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        goto L_480b27;
        }
        goto L_480a6a;
        L_480921: COVX(0x480921);
        /* 480921 fld dword ptr [esp + 0x30] */
        const double t299 = (double)ldf((gp(g, esp) + 0x30));
        /* 480925 fcomp st(1) */
        const unsigned t300 = cmpcc(t299, x[0]);
        /* 480927 fnstsw ax */
        ax_sw = X86C_FNSTSW(t300, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480929 test ah, 0x1 */
        /* 48092c jne 0x480b27 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_480b27;
        }
        goto L_480932;
        L_4808ec: COVX(0x4808ec);
        /* 4808ec fxch st(3) */
        /* 4808ee fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[3] = n3_; }
        goto L_4808f0;
        L_4809ac: COVX(0x4809ac);
        /* 4809ac fstp st(1) */
        /* 4809ae fstp st(0) */
        /* 4809b0 fstp st(2) */
        /* 4809b2 fld dword ptr [esp + 0x38] */
        const double t301 = (double)ldf((gp(g, esp) + 0x38));
        /* 4809b6 fld dword ptr [0x8af004] */
        const double t302 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4809bc jmp 0x4808ec */
        { const double n0_ = t302; const double n1_ = t301; const double n2_ = x[3]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_4808ec;
        L_48085e: COVX(0x48085e);
        /* 48085e test dword ptr [esi + 0x4], 0x10000 */
        const uint32_t t303 = (rd32((gp(g, esi) + 0x4)) & 0x10000u);
        /* 480865 fxch st(4) */
        /* 480867 fsub qword ptr [0x9060b0] */
        const double t304 = R(x[4] - ldd(g + (uint32_t)(0x9060b0u)));
        /* 48086d fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t304);
        /* 480871 je 0x480887 */
        if (t303 == 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t303 == 0; fl_s = ((int32_t)t303 < 0);
        goto L_480887;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t303 == 0; fl_s = ((int32_t)t303 < 0);
        goto L_480873;
        L_48075e: COVX(0x48075e);
        /* 48075e test dword ptr [esi + 0x4], 0x10000 */
        const uint32_t t305 = (rd32((gp(g, esi) + 0x4)) & 0x10000u);
        /* 480765 fxch st(5) */
        /* 480767 fadd qword ptr [0x9060b0] */
        const double t306 = R(x[5] + ldd(g + (uint32_t)(0x9060b0u)));
        /* 48076d fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t306);
        /* 480771 je 0x480787 */
        if (t305 == 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t305 == 0; fl_s = ((int32_t)t305 < 0);
        goto L_480787;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = t305 == 0; fl_s = ((int32_t)t305 < 0);
        goto L_480773;
        L_4805d2: COVX(0x4805d2);
        /* 4805d2 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 4805d6 fld dword ptr [0xb087cc] */
        const double t307 = (double)ldf(g + (uint32_t)(0xb087ccu));
        { const double n0_ = t307; x[0] = n0_; }
        goto L_4805dc;
        L_4805dc: COVX(0x4805dc);
        /* 4805dc fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)x[0]);
        /* 4805e0 fld dword ptr [0x8af004] */
        const double t308 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4805e6 fst dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t308);
        /* 4805ea fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t308);
        /* 4805ee jmp 0x480b4d */
        goto L_480b4d;
        L_480663: COVX(0x480663);
        /* 480663 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 480667 fld dword ptr [0x8af004] */
        const double t309 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48066d fst dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t309);
        /* 480671 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t309);
        /* 480675 fld dword ptr [0xb087cc] */
        const double t310 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 48067b fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t310);
        /* 48067f jmp 0x480b4d */
        goto L_480b4d;
        L_4806b5: COVX(0x4806b5);
        /* 4806b5 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 4806b9 fld dword ptr [0x8af004] */
        const double t311 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4806bf fst dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t311);
        /* 4806c3 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t311);
        /* 4806c7 fld1  */
        /* 4806c9 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)1.0);
        /* 4806cd jmp 0x480b4d */
        goto L_480b4d;
        L_480b41: COVX(0x480b41);
        /* 480b41 fstp st(0) */
        /* 480b43 fstp st(0) */
        /* 480b45 test edx, edx */
        const uint32_t t312 = (edx & edx);
        /* 480b47 je 0x480c24 */
        if (t312 == 0) {
        fl_z = t312 == 0; fl_s = ((int32_t)t312 < 0);
        goto L_480c24;
        }
        fl_z = t312 == 0; fl_s = ((int32_t)t312 < 0);
        goto L_480b4d;
        L_480a6a: COVX(0x480a6a);
        /* 480a6a fld st(0) */
        /* 480a6c fsubrp st(2), st */
        const double t313 = R(x[0] - x[1]);
        /* 480a6e fld st(2) */
        /* 480a70 fdivp st(5), st */
        const double t314 = R(x[4] / x[2]);
        /* 480a72 fxch st(4) */
        /* 480a74 fmul st, st(1) */
        const double t315 = R(t314 * t313);
        /* 480a76 faddp st(3), st */
        const double t316 = R(x[3] + t315);
        /* 480a78 fxch st(2) */
        /* 480a7a fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t316);
        /* 480a7e fld dword ptr [esp + 0x50] */
        const double t317 = (double)ldf((gp(g, esp) + 0x50));
        /* 480a82 fld st(0) */
        /* 480a84 fchs  */
        const double t318 = -t317;
        /* 480a86 fld dword ptr [esp + 0x10] */
        const double t319 = (double)ldf((gp(g, esp) + 0x10));
        /* 480a8a fcom st(1) */
        const unsigned t320 = cmpcc(t319, t318);
        /* 480a8c fnstsw ax */
        ax_sw = X86C_FNSTSW(t320, 7u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480a8e fstp st(1) */
        /* 480a90 test ah, 0x1 */
        /* 480a93 jne 0x480b31 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = t319; const double n1_ = t317; const double n3_ = t313; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[3] = n3_; x[4] = n4_; }
        goto L_480b31;
        }
        { const double n0_ = t319; const double n1_ = t317; const double n3_ = t313; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[3] = n3_; x[4] = n4_; }
        goto L_480a99;
        L_480932: COVX(0x480932);
        /* 480932 fld st(0) */
        /* 480934 fsubrp st(2), st */
        const double t321 = R(x[0] - x[1]);
        /* 480936 fld st(2) */
        /* 480938 fdivp st(5), st */
        const double t322 = R(x[4] / x[2]);
        /* 48093a fxch st(4) */
        /* 48093c fmul st, st(1) */
        const double t323 = R(t322 * t321);
        /* 48093e faddp st(3), st */
        const double t324 = R(x[3] + t323);
        /* 480940 fxch st(2) */
        /* 480942 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t324);
        /* 480946 fld dword ptr [esp + 0x50] */
        const double t325 = (double)ldf((gp(g, esp) + 0x50));
        /* 48094a fld st(0) */
        /* 48094c fchs  */
        const double t326 = -t325;
        /* 48094e fld dword ptr [esp + 0x10] */
        const double t327 = (double)ldf((gp(g, esp) + 0x10));
        /* 480952 fcom st(1) */
        const unsigned t328 = cmpcc(t327, t326);
        /* 480954 fnstsw ax */
        ax_sw = X86C_FNSTSW(t328, 7u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480956 fstp st(1) */
        /* 480958 test ah, 0x1 */
        /* 48095b jne 0x480b31 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = t327; const double n1_ = t325; const double n3_ = t321; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[3] = n3_; x[4] = n4_; }
        goto L_480b31;
        }
        { const double n0_ = t327; const double n1_ = t325; const double n3_ = t321; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[3] = n3_; x[4] = n4_; }
        goto L_480961;
        L_480887: COVX(0x480887);
        /* 480887 fstp st(0) */
        /* 480889 fstp st(2) */
        /* 48088b fld dword ptr [esp + 0x2c] */
        const double t329 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48088f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t329);
        /* 480893 fld dword ptr [esp + 0x30] */
        const double t330 = (double)ldf((gp(g, esp) + 0x30));
        { const double n0_ = t330; const double n1_ = x[2]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_480897;
        L_480873: COVX(0x480873);
        /* 480873 fld dword ptr [esp + 0x5c] */
        const double t331 = (double)ldf((gp(g, esp) + 0x5c));
        /* 480877 fdiv st, st(3) */
        const double t332 = R(t331 / x[2]);
        /* 480879 fmulp st(1), st */
        const double t333 = R(x[0] * t332);
        /* 48087b fadd dword ptr [esp + 0x3c] */
        const double t334 = R(t333 + (double)ldf((gp(g, esp) + 0x3c)));
        /* 48087f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t334);
        /* 480883 fxch st(2) */
        /* 480885 jmp 0x480897 */
        { const double n0_ = x[3]; const double n1_ = x[2]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_480897;
        L_480787: COVX(0x480787);
        /* 480787 fstp st(0) */
        /* 480789 fstp st(3) */
        /* 48078b fld dword ptr [esp + 0x2c] */
        const double t335 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48078f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t335);
        /* 480793 fld dword ptr [esp + 0x30] */
        const double t336 = (double)ldf((gp(g, esp) + 0x30));
        { const double n0_ = t336; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_480797;
        L_480773: COVX(0x480773);
        /* 480773 fld dword ptr [esp + 0x5c] */
        const double t337 = (double)ldf((gp(g, esp) + 0x5c));
        /* 480777 fdiv st, st(4) */
        const double t338 = R(t337 / x[3]);
        /* 480779 fmulp st(1), st */
        const double t339 = R(x[0] * t338);
        /* 48077b fadd dword ptr [esp + 0x3c] */
        const double t340 = R(t339 + (double)ldf((gp(g, esp) + 0x3c)));
        /* 48077f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t340);
        /* 480783 fxch st(3) */
        /* 480785 jmp 0x480797 */
        { const double n0_ = x[4]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_480797;
        L_480b31: COVX(0x480b31);
        /* 480b31 fstp st(0) */
        /* 480b33 fstp st(2) */
        /* 480b35 fstp st(0) */
        /* 480b37 fstp st(1) */
        /* 480b39 jmp 0x480b41 */
        { const double n0_ = x[1]; const double n1_ = x[5]; x[0] = n0_; x[1] = n1_; }
        goto L_480b41;
        L_480a99: COVX(0x480a99);
        /* 480a99 fcom st(1) */
        const unsigned t341 = cmpcc(x[0], x[1]);
        /* 480a9b fnstsw ax */
        ax_sw = X86C_FNSTSW(t341, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480a9d fstp st(1) */
        /* 480a9f test ah, 0x41 */
        /* 480aa2 jp 0x480b3b */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_480b3b;
        }
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_480aa8;
        L_480961: COVX(0x480961);
        /* 480961 fcom st(1) */
        const unsigned t342 = cmpcc(x[0], x[1]);
        /* 480963 fnstsw ax */
        ax_sw = X86C_FNSTSW(t342, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 480965 fstp st(1) */
        /* 480967 test ah, 0x41 */
        /* 48096a jp 0x480b3b */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_480b3b;
        }
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_480970;
        L_480897: COVX(0x480897);
        /* 480897 mov edi, dword ptr [esp + 0xbc] */
        edi = rd32((gp(g, esp) + 0xbc));
        /* 48089e fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 4808a2 push esi */
        const uint32_t t343 = esi;
        esp -= 4; wr32(gp(g, esp), t343);
        /* 4808a3 push edi */
        const uint32_t t344 = edi;
        esp -= 4; wr32(gp(g, esp), t344);
        /* 4808a4 push ebp */
        const uint32_t t345 = ebp;
        esp -= 4; wr32(gp(g, esp), t345);
        /* 4808a5 push ebx */
        const uint32_t t346 = ebx;
        esp -= 4; wr32(gp(g, esp), t346);
        /* 4808a6 call 0x47ec50 */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        CALL(sub_47ec50, 0x47ec50u, 0x4808abu, 2, 2);
        /* 4808ab mov ecx, edi */
        ecx = edi;
        /* 4808ad push ebx */
        const uint32_t t347 = ebx;
        esp -= 4; wr32(gp(g, esp), t347);
        /* 4808ae mov eax, esi */
        eax = esi;
        /* 4808b0 mov edi, ebp */
        edi = ebp;
        /* 4808b2 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x4808b7u, 2, 2);
        /* 4808b7 fld1  */
        /* 4808b9 mov eax, dword ptr [esp + 0x38] */
        eax = rd32((gp(g, esp) + 0x38));
        /* 4808bd fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)1.0);
        /* 4808c1 mov ecx, 0x4 */
        ecx = 0x4u;
        /* 4808c6 or word ptr [eax + 0x4], cx */
        const uint32_t t348 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t348);
        /* 4808ca mov eax, dword ptr [esp + 0x68] */
        eax = rd32((gp(g, esp) + 0x68));
        /* 4808ce add esp, 0x14 */
        const uint32_t t349 = (uint32_t)(esp + 0x14u);
        esp = t349;
        /* 4808d1 or word ptr [eax + 0x4], cx */
        const uint32_t t350 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t350);
        /* 4808d5 fld dword ptr [0x8af004] */
        const double t351 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4808db fst dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t351);
        /* 4808df lea edx, [ecx - 0x3] */
        edx = (uint32_t)(ecx + 0xfffffffdu);
        /* 4808e2 fst dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t351);
        /* 4808e6 fld dword ptr [esp + 0x38] */
        const double t352 = (double)ldf((gp(g, esp) + 0x38));
        /* 4808ea fxch st(1) */
        { const double n0_ = t351; const double n1_ = t352; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t350 == 0; fl_s = ((int32_t)t350 < 0);
        goto L_4808ec;
        L_480797: COVX(0x480797);
        /* 480797 mov edi, dword ptr [esp + 0xbc] */
        edi = rd32((gp(g, esp) + 0xbc));
        /* 48079e fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 4807a2 push esi */
        const uint32_t t353 = esi;
        esp -= 4; wr32(gp(g, esp), t353);
        /* 4807a3 push edi */
        const uint32_t t354 = edi;
        esp -= 4; wr32(gp(g, esp), t354);
        /* 4807a4 push ebp */
        const uint32_t t355 = ebp;
        esp -= 4; wr32(gp(g, esp), t355);
        /* 4807a5 push ebx */
        const uint32_t t356 = ebx;
        esp -= 4; wr32(gp(g, esp), t356);
        /* 4807a6 call 0x47ec50 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        CALL(sub_47ec50, 0x47ec50u, 0x4807abu, 3, 3);
        /* 4807ab mov ecx, edi */
        ecx = edi;
        /* 4807ad push ebx */
        const uint32_t t357 = ebx;
        esp -= 4; wr32(gp(g, esp), t357);
        /* 4807ae mov eax, esi */
        eax = esi;
        /* 4807b0 mov edi, ebp */
        edi = ebp;
        /* 4807b2 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x4807b7u, 3, 3);
        /* 4807b7 fld dword ptr [0xb087cc] */
        const double t358 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 4807bd mov eax, dword ptr [esp + 0x38] */
        eax = rd32((gp(g, esp) + 0x38));
        /* 4807c1 fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t358);
        /* 4807c5 mov ecx, 0x4 */
        ecx = 0x4u;
        /* 4807ca or word ptr [eax + 0x4], cx */
        const uint32_t t359 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t359);
        /* 4807ce mov eax, dword ptr [esp + 0x68] */
        eax = rd32((gp(g, esp) + 0x68));
        /* 4807d2 add esp, 0x14 */
        const uint32_t t360 = (uint32_t)(esp + 0x14u);
        esp = t360;
        /* 4807d5 or word ptr [eax + 0x4], cx */
        const uint32_t t361 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t361);
        /* 4807d9 fld dword ptr [0x8af004] */
        const double t362 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4807df fst dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t362);
        /* 4807e3 lea edx, [ecx - 0x3] */
        edx = (uint32_t)(ecx + 0xfffffffdu);
        /* 4807e6 fst dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t362);
        /* 4807ea fxch st(3) */
        /* 4807ec jmp 0x4808f0 */
        { const double n0_ = x[2]; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = t362; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t361 == 0; fl_s = ((int32_t)t361 < 0);
        goto L_4808f0;
        L_480b3b: COVX(0x480b3b);
        /* 480b3b fstp st(0) */
        /* 480b3d fstp st(1) */
        /* 480b3f fstp st(0) */
        { const double n0_ = x[3]; const double n1_ = x[4]; x[0] = n0_; x[1] = n1_; }
        goto L_480b41;
        L_480aa8: COVX(0x480aa8);
        /* 480aa8 test dword ptr [esi + 0x4], 0x10000 */
        const uint32_t t363 = (rd32((gp(g, esi) + 0x4)) & 0x10000u);
        /* 480aaf fxch st(3) */
        /* 480ab1 fsub qword ptr [0x9060b0] */
        const double t364 = R(x[3] - ldd(g + (uint32_t)(0x9060b0u)));
        /* 480ab7 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t364);
        /* 480abb je 0x480acd */
        if (t363 == 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t363 == 0; fl_s = ((int32_t)t363 < 0);
        goto L_480acd;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t363 == 0; fl_s = ((int32_t)t363 < 0);
        goto L_480abd;
        L_480970: COVX(0x480970);
        /* 480970 test dword ptr [esi + 0x4], 0x10000 */
        const uint32_t t365 = (rd32((gp(g, esi) + 0x4)) & 0x10000u);
        /* 480977 fxch st(3) */
        /* 480979 fadd qword ptr [0x9060b0] */
        const double t366 = R(x[3] + ldd(g + (uint32_t)(0x9060b0u)));
        /* 48097f fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t366);
        /* 480983 je 0x4809db */
        if (t365 == 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t365 == 0; fl_s = ((int32_t)t365 < 0);
        goto L_4809db;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = t365 == 0; fl_s = ((int32_t)t365 < 0);
        goto L_480985;
        L_480acd: COVX(0x480acd);
        /* 480acd fstp st(2) */
        /* 480acf fstp st(0) */
        /* 480ad1 fstp st(0) */
        /* 480ad3 fld dword ptr [esp + 0x2c] */
        const double t367 = (double)ldf((gp(g, esp) + 0x2c));
        /* 480ad7 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t367);
        /* 480adb fld dword ptr [esp + 0x28] */
        const double t368 = (double)ldf((gp(g, esp) + 0x28));
        { const double n0_ = t368; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_480adf;
        L_480abd: COVX(0x480abd);
        /* 480abd fdivr dword ptr [esp + 0x5c] */
        const double t369 = R((double)ldf((gp(g, esp) + 0x5c)) / x[0]);
        /* 480ac1 fmulp st(1), st */
        const double t370 = R(x[1] * t369);
        /* 480ac3 fadd dword ptr [esp + 0x3c] */
        const double t371 = R(t370 + (double)ldf((gp(g, esp) + 0x3c)));
        /* 480ac7 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t371);
        /* 480acb jmp 0x480adf */
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_480adf;
        L_4809db: COVX(0x4809db);
        /* 4809db fstp st(2) */
        /* 4809dd fstp st(0) */
        /* 4809df fstp st(0) */
        /* 4809e1 fld dword ptr [esp + 0x2c] */
        const double t372 = (double)ldf((gp(g, esp) + 0x2c));
        /* 4809e5 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t372);
        /* 4809e9 fld dword ptr [esp + 0x28] */
        const double t373 = (double)ldf((gp(g, esp) + 0x28));
        { const double n0_ = t373; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_4809ed;
        L_480985: COVX(0x480985);
        /* 480985 fdivr dword ptr [esp + 0x5c] */
        const double t374 = R((double)ldf((gp(g, esp) + 0x5c)) / x[0]);
        /* 480989 fmulp st(1), st */
        const double t375 = R(x[1] * t374);
        /* 48098b fadd dword ptr [esp + 0x3c] */
        const double t376 = R(t375 + (double)ldf((gp(g, esp) + 0x3c)));
        /* 48098f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t376);
        /* 480993 jmp 0x4809ed */
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_4809ed;
        L_480adf: COVX(0x480adf);
        /* 480adf mov edi, dword ptr [esp + 0xbc] */
        edi = rd32((gp(g, esp) + 0xbc));
        /* 480ae6 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 480aea push esi */
        const uint32_t t377 = esi;
        esp -= 4; wr32(gp(g, esp), t377);
        /* 480aeb push edi */
        const uint32_t t378 = edi;
        esp -= 4; wr32(gp(g, esp), t378);
        /* 480aec push ebp */
        const uint32_t t379 = ebp;
        esp -= 4; wr32(gp(g, esp), t379);
        /* 480aed push ebx */
        const uint32_t t380 = ebx;
        esp -= 4; wr32(gp(g, esp), t380);
        /* 480aee call 0x47ec50 */
        { const double n0_ = x[1]; x[0] = n0_; }
        CALL(sub_47ec50, 0x47ec50u, 0x480af3u, 1, 1);
        /* 480af3 mov ecx, edi */
        ecx = edi;
        /* 480af5 push ebx */
        const uint32_t t381 = ebx;
        esp -= 4; wr32(gp(g, esp), t381);
        /* 480af6 mov eax, esi */
        eax = esi;
        /* 480af8 mov edi, ebp */
        edi = ebp;
        /* 480afa call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x480affu, 1, 1);
        /* 480aff fst dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)x[0]);
        /* 480b03 mov eax, dword ptr [esp + 0x38] */
        eax = rd32((gp(g, esp) + 0x38));
        /* 480b07 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)x[0]);
        /* 480b0b fld1  */
        /* 480b0d mov ecx, 0x4 */
        ecx = 0x4u;
        /* 480b12 or word ptr [eax + 0x4], cx */
        const uint32_t t382 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t382);
        /* 480b16 fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)1.0);
        /* 480b1a mov eax, dword ptr [esp + 0x68] */
        eax = rd32((gp(g, esp) + 0x68));
        /* 480b1e add esp, 0x14 */
        const uint32_t t383 = (uint32_t)(esp + 0x14u);
        esp = t383;
        /* 480b21 or word ptr [eax + 0x4], cx */
        const uint32_t t384 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t384);
        /* 480b25 jmp 0x480b4d */
        fl_z = t384 == 0; fl_s = ((int32_t)t384 < 0);
        goto L_480b4d;
        L_4809ed: COVX(0x4809ed);
        /* 4809ed mov edi, dword ptr [esp + 0xbc] */
        edi = rd32((gp(g, esp) + 0xbc));
        /* 4809f4 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 4809f8 push esi */
        const uint32_t t385 = esi;
        esp -= 4; wr32(gp(g, esp), t385);
        /* 4809f9 push edi */
        const uint32_t t386 = edi;
        esp -= 4; wr32(gp(g, esp), t386);
        /* 4809fa push ebp */
        const uint32_t t387 = ebp;
        esp -= 4; wr32(gp(g, esp), t387);
        /* 4809fb push ebx */
        const uint32_t t388 = ebx;
        esp -= 4; wr32(gp(g, esp), t388);
        /* 4809fc call 0x47ec50 */
        { const double n0_ = x[1]; x[0] = n0_; }
        CALL(sub_47ec50, 0x47ec50u, 0x480a01u, 1, 1);
        /* 480a01 mov ecx, edi */
        ecx = edi;
        /* 480a03 push ebx */
        const uint32_t t389 = ebx;
        esp -= 4; wr32(gp(g, esp), t389);
        /* 480a04 mov eax, esi */
        eax = esi;
        /* 480a06 mov edi, ebp */
        edi = ebp;
        /* 480a08 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x480a0du, 1, 1);
        /* 480a0d fst dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)x[0]);
        /* 480a11 mov eax, dword ptr [esp + 0x38] */
        eax = rd32((gp(g, esp) + 0x38));
        /* 480a15 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)x[0]);
        /* 480a19 fld dword ptr [0xb087cc] */
        const double t390 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 480a1f mov ecx, 0x4 */
        ecx = 0x4u;
        /* 480a24 or word ptr [eax + 0x4], cx */
        const uint32_t t391 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t391);
        /* 480a28 fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t390);
        /* 480a2c mov eax, dword ptr [esp + 0x68] */
        eax = rd32((gp(g, esp) + 0x68));
        /* 480a30 add esp, 0x14 */
        const uint32_t t392 = (uint32_t)(esp + 0x14u);
        esp = t392;
        /* 480a33 or word ptr [eax + 0x4], cx */
        const uint32_t t393 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t393);
        /* 480a37 jmp 0x480b4d */
        fl_z = t393 == 0; fl_s = ((int32_t)t393 < 0);
        goto L_480b4d;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47ffc0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47ffc0(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_47ffc0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x47FFC0U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_47ffc0(s, g, SELF, 2), body_47ffc0(s, g, SELF, 1)); } else body_47ffc0_pc53(s, g, SELF);
    return memory;
}
/* guest 0x47F920 (x86c) */
static inline __attribute__((always_inline)) void body_47f920(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_47f920: COVX(0x47f920);
        /* 47f920 sub esp, 0x48 */
        const uint32_t t0 = (uint32_t)(esp - 0x48u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 47f923 mov ecx, dword ptr [esp + 0x54] */
        ecx = rd32((gp(g, esp) + 0x54));
        /* 47f927 mov ecx, dword ptr [ecx + 0x34] */
        ecx = rd32((gp(g, ecx) + 0x34));
        /* 47f92a mov edx, dword ptr [ecx + 0x2c] */
        edx = rd32((gp(g, ecx) + 0x2c));
        /* 47f92d push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 47f92e push ebp */
        const uint32_t t3 = ebp;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 47f92f mov ebp, dword ptr [esp + 0x58] */
        ebp = rd32((gp(g, esp) + 0x58));
        /* 47f933 fld dword ptr [ebp + 0x14] */
        const double t4 = (double)ldf((gp(g, ebp) + 0x14));
        /* 47f936 mov ebx, eax */
        ebx = eax;
        /* 47f938 mov eax, dword ptr [esp + 0x54] */
        eax = rd32((gp(g, esp) + 0x54));
        /* 47f93c fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t4);
        /* 47f940 fld dword ptr [ebx + 0x14] */
        const double t5 = (double)ldf((gp(g, ebx) + 0x14));
        /* 47f943 mov eax, dword ptr [eax + 0x34] */
        eax = rd32((gp(g, eax) + 0x34));
        /* 47f946 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t5);
        /* 47f94a push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 47f94b fld dword ptr [ebp + 0x18] */
        const double t7 = (double)ldf((gp(g, ebp) + 0x18));
        /* 47f94e mov esi, dword ptr [eax + 0x2c] */
        esi = rd32((gp(g, eax) + 0x2c));
        /* 47f951 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t7);
        /* 47f955 mov dword ptr [esp + 0x18], ecx */
        wr32((gp(g, esp) + 0x18), ecx);
        /* 47f959 fld dword ptr [ebx + 0x18] */
        const double t8 = (double)ldf((gp(g, ebx) + 0x18));
        /* 47f95c lea ecx, [eax + 0x14] */
        ecx = (uint32_t)(eax + 0x14u);
        /* 47f95f fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t8);
        /* 47f963 mov dword ptr [esp + 0x5c], eax */
        wr32((gp(g, esp) + 0x5c), eax);
        /* 47f967 fld dword ptr [ebp + 0x1c] */
        const double t9 = (double)ldf((gp(g, ebp) + 0x1c));
        /* 47f96a mov dword ptr [esp + 0x10], edx */
        wr32((gp(g, esp) + 0x10), edx);
        /* 47f96e push edi */
        const uint32_t t10 = edi;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 47f96f fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t9);
        /* 47f973 lea eax, [esp + 0x40] */
        eax = (uint32_t)(esp + 0x40u);
        /* 47f977 mov edx, ebp */
        edx = ebp;
        /* 47f979 mov dword ptr [esp + 0x3c], esi */
        wr32((gp(g, esp) + 0x3c), esi);
        /* 47f97d call 0x47ee10 */
        CALL(nh_47ee10, 0x47ee10u, 0x47f982u, 0, 0);
        /* 47f982 lea eax, [esp + 0x4c] */
        eax = (uint32_t)(esp + 0x4cu);
        /* 47f986 push eax */
        const uint32_t t11 = eax;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 47f987 mov eax, dword ptr [esp + 0x20] */
        eax = rd32((gp(g, esp) + 0x20));
        /* 47f98b mov edi, ebx */
        edi = ebx;
        /* 47f98d call 0x47f1c0 */
        CALL(nh_47f1c0, 0x47f1c0u, 0x47f992u, 0, 0);
        /* 47f992 fld dword ptr [esp + 0x4c] */
        const double t12 = (double)ldf((gp(g, esp) + 0x4c));
        /* 47f996 fsub dword ptr [esp + 0x58] */
        const double t13 = R(t12 - (double)ldf((gp(g, esp) + 0x58)));
        /* 47f99a add esp, 0x4 */
        const uint32_t t14 = (uint32_t)(esp + 0x4u);
        esp = t14;
        /* 47f99d fld st(0) */
        /* 47f99f fld dword ptr [esp + 0x40] */
        const double t15 = (double)ldf((gp(g, esp) + 0x40));
        /* 47f9a3 fsub dword ptr [esp + 0x4c] */
        const double t16 = R(t15 - (double)ldf((gp(g, esp) + 0x4c)));
        /* 47f9a7 fld st(0) */
        /* 47f9a9 fmul st(0), st */
        const double t17 = R(t16 * t16);
        /* 47f9ab fld st(2) */
        /* 47f9ad fmulp st(3), st */
        const double t18 = R(t13 * t13);
        /* 47f9af faddp st(2), st */
        const double t19 = R(t18 + t17);
        /* 47f9b1 fxch st(1) */
        /* 47f9b3 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t19);
        /* 47f9b7 fld dword ptr [esp + 0x44] */
        const double t20 = (double)ldf((gp(g, esp) + 0x44));
        /* 47f9bb fld st(0) */
        /* 47f9bd fld dword ptr [esp + 0x18] */
        const double t21 = (double)ldf((gp(g, esp) + 0x18));
        /* 47f9c1 fld st(0) */
        /* 47f9c3 faddp st(2), st */
        const double t22 = R(t20 + t21);
        /* 47f9c5 fxch st(1) */
        /* 47f9c7 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t22);
        /* 47f9cb fsubp st(1), st */
        const double t23 = R(t20 - t21);
        /* 47f9cd fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t23);
        /* 47f9d1 fld dword ptr [esp + 0x50] */
        const double t24 = (double)ldf((gp(g, esp) + 0x50));
        /* 47f9d5 fld st(0) */
        /* 47f9d7 fld dword ptr [esp + 0x28] */
        const double t25 = (double)ldf((gp(g, esp) + 0x28));
        /* 47f9db fld st(0) */
        /* 47f9dd faddp st(2), st */
        const double t26 = R(t24 + t25);
        /* 47f9df fxch st(1) */
        /* 47f9e1 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t26);
        /* 47f9e5 fsubp st(1), st */
        const double t27 = R(t24 - t25);
        /* 47f9e7 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t27);
        /* 47f9eb fld dword ptr [esp + 0x2c] */
        const double t28 = (double)ldf((gp(g, esp) + 0x2c));
        /* 47f9ef fld dword ptr [esp + 0x28] */
        const double t29 = (double)ldf((gp(g, esp) + 0x28));
        /* 47f9f3 fcom st(1) */
        const unsigned t30 = cmpcc(t29, t28);
        /* 47f9f5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t30, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47f9f7 fld dword ptr [esp + 0x18] */
        const double t31 = (double)ldf((gp(g, esp) + 0x18));
        /* 47f9fb test ah, 0x41 */
        /* 47f9fe jne 0x47faf0 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t31; const double n1_ = t29; const double n2_ = t28; const double n3_ = t16; const double n4_ = t13; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_47faf0;
        }
        { const double n0_ = t31; const double n1_ = t29; const double n2_ = t28; const double n3_ = t16; const double n4_ = t13; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_47fa04;
        L_47faf0: COVX(0x47faf0);
        /* 47faf0 fld dword ptr [esp + 0x24] */
        const double t32 = (double)ldf((gp(g, esp) + 0x24));
        /* 47faf4 fadd dword ptr [esp + 0x34] */
        const double t33 = R(t32 + (double)ldf((gp(g, esp) + 0x34)));
        /* 47faf8 fld dword ptr [esp + 0x20] */
        const double t34 = (double)ldf((gp(g, esp) + 0x20));
        /* 47fafc fld st(1) */
        /* 47fafe fmulp st(2), st */
        const double t35 = R(t33 * t33);
        /* 47fb00 fcompp  */
        const unsigned t36 = cmpcc(t34, t35);
        /* 47fb02 fnstsw ax */
        ax_sw = X86C_FNSTSW(t36, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fb04 test ah, 0x5 */
        /* 47fb07 jp 0x47fd2a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_47fd2a;
        }
        goto L_47fb0d;
        L_47fa04: COVX(0x47fa04);
        /* 47fa04 fld st(2) */
        /* 47fa06 fmul qword ptr [0x905268] */
        const double t37 = R(x[2] * ldd(g + (uint32_t)(0x905268u)));
        /* 47fa0c fxch st(1) */
        /* 47fa0e fmul qword ptr [0x904eb0] */
        const double t38 = R(x[0] * ldd(g + (uint32_t)(0x904eb0u)));
        /* 47fa14 faddp st(1), st */
        const double t39 = R(t37 + t38);
        /* 47fa16 fcomp st(1) */
        const unsigned t40 = cmpcc(t39, x[1]);
        /* 47fa18 fnstsw ax */
        ax_sw = X86C_FNSTSW(t40, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fa1a test ah, 0x41 */
        /* 47fa1d jne 0x47faec */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_47faec;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_47fa23;
        L_47fd2a: COVX(0x47fd2a);
        /* 47fd2a fstp st(2) */
        /* 47fd2c fstp st(0) */
        /* 47fd2e fstp st(2) */
        { const double n0_ = x[3]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_47fd30;
        L_47fb0d: COVX(0x47fb0d);
        /* 47fb0d fld dword ptr [esp + 0x38] */
        const double t41 = (double)ldf((gp(g, esp) + 0x38));
        /* 47fb11 fcom st(1) */
        const unsigned t42 = cmpcc(t41, x[0]);
        /* 47fb13 fnstsw ax */
        ax_sw = X86C_FNSTSW(t42, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fb15 test ah, 0x5 */
        /* 47fb18 jp 0x47fbc5 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t41; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_47fbc5;
        }
        { const double n0_ = t41; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_47fb1e;
        L_47faec: COVX(0x47faec);
        /* 47faec fld dword ptr [esp + 0x18] */
        const double t43 = (double)ldf((gp(g, esp) + 0x18));
        { const double n0_ = t43; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_47faf0;
        L_47fa23: COVX(0x47fa23);
        /* 47fa23 fld dword ptr [esp + 0x30] */
        const double t44 = (double)ldf((gp(g, esp) + 0x30));
        /* 47fa27 fadd dword ptr [esp + 0x24] */
        const double t45 = R(t44 + (double)ldf((gp(g, esp) + 0x24)));
        /* 47fa2b fld dword ptr [esp + 0x20] */
        const double t46 = (double)ldf((gp(g, esp) + 0x20));
        /* 47fa2f fld st(1) */
        /* 47fa31 fmulp st(2), st */
        const double t47 = R(t45 * t45);
        /* 47fa33 fcompp  */
        const unsigned t48 = cmpcc(t46, t47);
        /* 47fa35 fnstsw ax */
        ax_sw = X86C_FNSTSW(t48, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fa37 test ah, 0x5 */
        /* 47fa3a jp 0x47faec */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_47faec;
        }
        goto L_47fa40;
        L_47fd30: COVX(0x47fd30);
        /* 47fd30 fstp st(0) */
        /* 47fd32 fstp st(0) */
        /* 47fd34 fld dword ptr [esp + 0x20] */
        const double t49 = (double)ldf((gp(g, esp) + 0x20));
        /* 47fd38 pop edi */
        const uint32_t t50 = rd32(gp(g, esp));
        esp += 4;
        edi = t50;
        /* 47fd39 pop esi */
        const uint32_t t51 = rd32(gp(g, esp));
        esp += 4;
        esi = t51;
        /* 47fd3a pop ebp */
        const uint32_t t52 = rd32(gp(g, esp));
        esp += 4;
        ebp = t52;
        /* 47fd3b pop ebx */
        const uint32_t t53 = rd32(gp(g, esp));
        esp += 4;
        ebx = t53;
        /* 47fd3c add esp, 0x48 */
        const uint32_t t54 = (uint32_t)(esp + 0x48u);
        esp = t54;
        /* 47fd3f ret  */
        { const double n0_ = t49; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_47fbc5: COVX(0x47fbc5);
        /* 47fbc5 fxch st(3) */
        /* 47fbc7 fcom st(2) */
        const unsigned t55 = cmpcc(x[3], x[2]);
        /* 47fbc9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t55, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fbcb test ah, 0x5 */
        /* 47fbce jp 0x47fd40 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_47fd40;
        }
        { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_47fbd4;
        L_47fb1e: COVX(0x47fb1e);
        /* 47fb1e fld qword ptr [0x904f78] */
        const double t56 = ldd(g + (uint32_t)(0x904f78u));
        /* 47fb24 fadd st, st(1) */
        const double t57 = R(t56 + x[0]);
        /* 47fb26 fcomp st(2) */
        const unsigned t58 = cmpcc(t57, x[1]);
        /* 47fb28 fnstsw ax */
        ax_sw = X86C_FNSTSW(t58, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fb2a test ah, 0x41 */
        /* 47fb2d jne 0x47fbc5 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_47fbc5;
        }
        goto L_47fb33;
        L_47fa40: COVX(0x47fa40);
        /* 47fa40 mov edi, dword ptr [esp + 0x64] */
        edi = rd32((gp(g, esp) + 0x64));
        /* 47fa44 fstp st(3) */
        /* 47fa46 mov ecx, dword ptr [esp + 0x5c] */
        ecx = rd32((gp(g, esp) + 0x5c));
        /* 47fa4a fstp st(1) */
        /* 47fa4c push ebx */
        const uint32_t t59 = ebx;
        esp -= 4; wr32(gp(g, esp), t59);
        /* 47fa4d push edi */
        const uint32_t t60 = edi;
        esp -= 4; wr32(gp(g, esp), t60);
        /* 47fa4e push ebp */
        const uint32_t t61 = ebp;
        esp -= 4; wr32(gp(g, esp), t61);
        /* 47fa4f push ecx */
        const uint32_t t62 = ecx;
        esp -= 4; wr32(gp(g, esp), t62);
        /* 47fa50 call 0x47ec50 */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        CALL(sub_47ec50, 0x47ec50u, 0x47fa55u, 2, 2);
        /* 47fa55 mov edx, dword ptr [esp + 0x6c] */
        edx = rd32((gp(g, esp) + 0x6c));
        /* 47fa59 mov ecx, edi */
        ecx = edi;
        /* 47fa5b push edx */
        const uint32_t t63 = edx;
        esp -= 4; wr32(gp(g, esp), t63);
        /* 47fa5c mov eax, ebx */
        eax = ebx;
        /* 47fa5e mov edi, ebp */
        edi = ebp;
        /* 47fa60 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x47fa65u, 2, 2);
        /* 47fa65 mov ecx, dword ptr [esp + 0x28] */
        ecx = rd32((gp(g, esp) + 0x28));
        /* 47fa69 or word ptr [esi + 0x4], 0x8 */
        const uint32_t t64 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x8u);
        wr16((gp(g, esi) + 0x4), t64);
        /* 47fa6e or word ptr [ecx + 0x4], 0x2 */
        const uint32_t t65 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x2u);
        wr16((gp(g, ecx) + 0x4), t65);
        /* 47fa73 add esp, 0x14 */
        const uint32_t t66 = (uint32_t)(esp + 0x14u);
        esp = t66;
        /* 47fa76 mov edi, ebx */
        edi = ebx;
        /* 47fa78 mov edx, ebp */
        edx = ebp;
        /* 47fa7a mov eax, esi */
        eax = esi;
        /* 47fa7c call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x47fa81u, 2, 2);
        /* 47fa81 test eax, eax */
        const uint32_t t67 = (eax & eax);
        /* 47fa83 je 0x47fac9 */
        if (t67 == 0) {
        fl_z = t67 == 0; fl_s = ((int32_t)t67 < 0);
        goto L_47fac9;
        }
        fl_z = t67 == 0; fl_s = ((int32_t)t67 < 0);
        goto L_47fa85;
        L_47fd40: COVX(0x47fd40);
        /* 47fd40 fstp st(0) */
        /* 47fd42 fstp st(1) */
        /* 47fd44 fstp st(3) */
        /* 47fd46 fstp st(1) */
        { const double n0_ = x[3]; x[0] = n0_; }
        goto L_47fd48;
        L_47fbd4: COVX(0x47fbd4);
        /* 47fbd4 fxch st(3) */
        /* 47fbd6 fcomp st(1) */
        const unsigned t68 = cmpcc(x[3], x[1]);
        /* 47fbd8 fnstsw ax */
        ax_sw = X86C_FNSTSW(t68, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fbda test ah, 0x5 */
        /* 47fbdd jp 0x47fd2a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_47fd2a;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_47fbe3;
        L_47fb33: COVX(0x47fb33);
        /* 47fb33 mov edi, dword ptr [esp + 0x64] */
        edi = rd32((gp(g, esp) + 0x64));
        /* 47fb37 fstp st(3) */
        /* 47fb39 mov eax, dword ptr [esp + 0x5c] */
        eax = rd32((gp(g, esp) + 0x5c));
        /* 47fb3d fstp st(1) */
        /* 47fb3f push ebx */
        const uint32_t t69 = ebx;
        esp -= 4; wr32(gp(g, esp), t69);
        /* 47fb40 fstp st(3) */
        /* 47fb42 push edi */
        const uint32_t t70 = edi;
        esp -= 4; wr32(gp(g, esp), t70);
        /* 47fb43 fstp st(1) */
        /* 47fb45 push ebp */
        const uint32_t t71 = ebp;
        esp -= 4; wr32(gp(g, esp), t71);
        /* 47fb46 push eax */
        const uint32_t t72 = eax;
        esp -= 4; wr32(gp(g, esp), t72);
        /* 47fb47 call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x47fb4cu, 2, 2);
        /* 47fb4c mov ecx, dword ptr [esp + 0x6c] */
        ecx = rd32((gp(g, esp) + 0x6c));
        /* 47fb50 push ecx */
        const uint32_t t73 = ecx;
        esp -= 4; wr32(gp(g, esp), t73);
        /* 47fb51 mov ecx, edi */
        ecx = edi;
        /* 47fb53 mov eax, ebx */
        eax = ebx;
        /* 47fb55 mov edi, ebp */
        edi = ebp;
        /* 47fb57 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x47fb5cu, 2, 2);
        /* 47fb5c mov ecx, dword ptr [esp + 0x28] */
        ecx = rd32((gp(g, esp) + 0x28));
        /* 47fb60 or word ptr [esi + 0x4], 0x2 */
        const uint32_t t74 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x2u);
        wr16((gp(g, esi) + 0x4), t74);
        /* 47fb65 or word ptr [ecx + 0x4], 0x8 */
        const uint32_t t75 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x8u);
        wr16((gp(g, ecx) + 0x4), t75);
        /* 47fb6a add esp, 0x14 */
        const uint32_t t76 = (uint32_t)(esp + 0x14u);
        esp = t76;
        /* 47fb6d mov edi, ebx */
        edi = ebx;
        /* 47fb6f mov edx, ebp */
        edx = ebp;
        /* 47fb71 mov eax, esi */
        eax = esi;
        /* 47fb73 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x47fb78u, 2, 2);
        /* 47fb78 test eax, eax */
        const uint32_t t77 = (eax & eax);
        /* 47fb7a je 0x47fd48 */
        if (t77 == 0) {
        fl_z = t77 == 0; fl_s = ((int32_t)t77 < 0);
        goto L_47fd48;
        }
        fl_z = t77 == 0; fl_s = ((int32_t)t77 < 0);
        goto L_47fb80;
        L_47fac9: COVX(0x47fac9);
        /* 47fac9 fstp st(0) */
        /* 47facb fstp st(0) */
        goto L_47facd;
        L_47fa85: COVX(0x47fa85);
        /* 47fa85 xor edi, edi */
        edi = 0u;
        /* 47fa87 cmp word ptr [esi], di */
        const uint32_t t78 = rd16z(gp(g, esi));
        const uint32_t t79 = (edi & 0xFFFFu);
        /* 47fa8a jne 0x47faa4 */
        if ((uint16_t)t78 != (uint16_t)t79) {
        fl_z = (uint16_t)t78 == (uint16_t)t79; fl_s = ((int16_t)(uint16_t)(t78 - t79) < 0);
        goto L_47faa4;
        }
        fl_z = (uint16_t)t78 == (uint16_t)t79; fl_s = ((int16_t)(uint16_t)(t78 - t79) < 0);
        goto L_47fa8c;
        L_47fd48: COVX(0x47fd48);
        /* 47fd48 pop edi */
        const uint32_t t80 = rd32(gp(g, esp));
        esp += 4;
        edi = t80;
        /* 47fd49 fstp st(1) */
        /* 47fd4b pop esi */
        const uint32_t t81 = rd32(gp(g, esp));
        esp += 4;
        esi = t81;
        /* 47fd4c fstp st(0) */
        /* 47fd4e fld dword ptr [esp + 0x18] */
        const double t82 = (double)ldf((gp(g, esp) + 0x18));
        /* 47fd52 pop ebp */
        const uint32_t t83 = rd32(gp(g, esp));
        esp += 4;
        ebp = t83;
        /* 47fd53 pop ebx */
        const uint32_t t84 = rd32(gp(g, esp));
        esp += 4;
        ebx = t84;
        /* 47fd54 add esp, 0x48 */
        const uint32_t t85 = (uint32_t)(esp + 0x48u);
        esp = t85;
        /* 47fd57 ret  */
        { const double n0_ = t82; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_47fbe3: COVX(0x47fbe3);
        /* 47fbe3 fxch st(2) */
        /* 47fbe5 fmul qword ptr [0x905268] */
        const double t86 = R(x[2] * ldd(g + (uint32_t)(0x905268u)));
        /* 47fbeb fxch st(2) */
        /* 47fbed fmul qword ptr [0x904eb0] */
        const double t87 = R(x[0] * ldd(g + (uint32_t)(0x904eb0u)));
        /* 47fbf3 faddp st(2), st */
        const double t88 = R(t86 + t87);
        /* 47fbf5 fcompp  */
        const unsigned t89 = cmpcc(x[1], t88);
        /* 47fbf7 fnstsw ax */
        ax_sw = X86C_FNSTSW(t89, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fbf9 test ah, 0x41 */
        /* 47fbfc jne 0x47fd48 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[3]; const double n1_ = x[4]; x[0] = n0_; x[1] = n1_; }
        goto L_47fd48;
        }
        { const double n0_ = x[3]; const double n1_ = x[4]; x[0] = n0_; x[1] = n1_; }
        goto L_47fc02;
        L_47fb80: COVX(0x47fb80);
        /* 47fb80 cmp word ptr [esi], 0x0 */
        const uint32_t t90 = rd16z(gp(g, esi));
        const uint32_t t91 = 0x0u;
        /* 47fb84 jne 0x47fb9e */
        if ((uint16_t)t90 != (uint16_t)t91) {
        fl_z = (uint16_t)t90 == (uint16_t)t91; fl_s = ((int16_t)(uint16_t)(t90 - t91) < 0);
        goto L_47fb9e;
        }
        fl_z = (uint16_t)t90 == (uint16_t)t91; fl_s = ((int16_t)(uint16_t)(t90 - t91) < 0);
        goto L_47fb86;
        L_47facd: COVX(0x47facd);
        /* 47facd mov eax, dword ptr [esp + 0x64] */
        eax = rd32((gp(g, esp) + 0x64));
        /* 47fad1 mov edi, ebx */
        edi = ebx;
        /* 47fad3 mov ebx, dword ptr [esp + 0x5c] */
        ebx = rd32((gp(g, esp) + 0x5c));
        /* 47fad7 push ebp */
        const uint32_t t92 = ebp;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 47fad8 call 0x47ed60 */
        CALL(sub_47ed60, 0x47ed60u, 0x47faddu, 0, 0);
        /* 47fadd fld dword ptr [esp + 0x24] */
        const double t93 = (double)ldf((gp(g, esp) + 0x24));
        /* 47fae1 add esp, 0x4 */
        const uint32_t t94 = (uint32_t)(esp + 0x4u);
        esp = t94;
        /* 47fae4 pop edi */
        const uint32_t t95 = rd32(gp(g, esp));
        esp += 4;
        edi = t95;
        /* 47fae5 pop esi */
        const uint32_t t96 = rd32(gp(g, esp));
        esp += 4;
        esi = t96;
        /* 47fae6 pop ebp */
        const uint32_t t97 = rd32(gp(g, esp));
        esp += 4;
        ebp = t97;
        /* 47fae7 pop ebx */
        const uint32_t t98 = rd32(gp(g, esp));
        esp += 4;
        ebx = t98;
        /* 47fae8 add esp, 0x48 */
        const uint32_t t99 = (uint32_t)(esp + 0x48u);
        esp = t99;
        /* 47faeb ret  */
        { const double n0_ = t93; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_47faa4: COVX(0x47faa4);
        /* 47faa4 mov eax, dword ptr [esp + 0x60] */
        eax = rd32((gp(g, esp) + 0x60));
        goto L_47faa8;
        L_47fa8c: COVX(0x47fa8c);
        /* 47fa8c mov eax, dword ptr [esp + 0x5c] */
        eax = rd32((gp(g, esp) + 0x5c));
        /* 47fa90 call 0x4866c0 */
        CALL(sub_4866c0, 0x4866c0u, 0x47fa95u, 2, 2);
        /* 47fa95 test eax, eax */
        const uint32_t t100 = (eax & eax);
        /* 47fa97 mov eax, dword ptr [esp + 0x60] */
        eax = rd32((gp(g, esp) + 0x60));
        /* 47fa9b je 0x47faa8 */
        if (t100 == 0) {
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_47faa8;
        }
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_47fa9d;
        L_47fc02: COVX(0x47fc02);
        /* 47fc02 mov edi, dword ptr [esp + 0x64] */
        edi = rd32((gp(g, esp) + 0x64));
        /* 47fc06 mov edx, dword ptr [esp + 0x5c] */
        edx = rd32((gp(g, esp) + 0x5c));
        /* 47fc0a push ebx */
        const uint32_t t101 = ebx;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 47fc0b push edi */
        const uint32_t t102 = edi;
        esp -= 4; wr32(gp(g, esp), t102);
        /* 47fc0c push ebp */
        const uint32_t t103 = ebp;
        esp -= 4; wr32(gp(g, esp), t103);
        /* 47fc0d push edx */
        const uint32_t t104 = edx;
        esp -= 4; wr32(gp(g, esp), t104);
        /* 47fc0e call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x47fc13u, 2, 2);
        /* 47fc13 mov eax, dword ptr [esp + 0x6c] */
        eax = rd32((gp(g, esp) + 0x6c));
        /* 47fc17 push eax */
        const uint32_t t105 = eax;
        esp -= 4; wr32(gp(g, esp), t105);
        /* 47fc18 mov ecx, edi */
        ecx = edi;
        /* 47fc1a mov eax, ebx */
        eax = ebx;
        /* 47fc1c mov edi, ebp */
        edi = ebp;
        /* 47fc1e call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x47fc23u, 2, 2);
        /* 47fc23 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)x[0]);
        /* 47fc27 mov eax, dword ptr [esp + 0x28] */
        eax = rd32((gp(g, esp) + 0x28));
        /* 47fc2b mov ecx, 0x4 */
        ecx = 0x4u;
        /* 47fc30 or word ptr [esi + 0x4], cx */
        const uint32_t t106 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, esi) + 0x4), t106);
        /* 47fc34 or word ptr [eax + 0x4], cx */
        const uint32_t t107 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | (ecx & 0xFFFFu));
        wr16((gp(g, eax) + 0x4), t107);
        /* 47fc38 fld dword ptr [0x8af004] */
        const double t108 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 47fc3e fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t108);
        /* 47fc42 add esp, 0x14 */
        const uint32_t t109 = (uint32_t)(esp + 0x14u);
        esp = t109;
        /* 47fc45 lea eax, [esp + 0x40] */
        eax = (uint32_t)(esp + 0x40u);
        /* 47fc49 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)x[1]);
        /* 47fc4d call 0x77fc30 */
        CALL(nh_77fc30, 0x77fc30u, 0x47fc52u, 0, 1);
        /* 47fc52 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)x[0]);
        /* 47fc56 fld dword ptr [esp + 0x5c] */
        const double t110 = (double)ldf((gp(g, esp) + 0x5c));
        /* 47fc5a fld st(0) */
        /* 47fc5c fsub dword ptr [ebp + 0x14] */
        const double t111 = R(t110 - (double)ldf((gp(g, ebp) + 0x14)));
        /* 47fc5f fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t111);
        /* 47fc63 fld dword ptr [esp + 0x5c] */
        const double t112 = (double)ldf((gp(g, esp) + 0x5c));
        /* 47fc67 fsub dword ptr [ebx + 0x14] */
        const double t113 = R(t112 - (double)ldf((gp(g, ebx) + 0x14)));
        /* 47fc6a fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t113);
        /* 47fc6e fld dword ptr [0x8af004] */
        const double t114 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 47fc74 fcom dword ptr [esp + 0x5c] */
        const unsigned t115 = cmpcc(t114, (double)ldf((gp(g, esp) + 0x5c)));
        /* 47fc78 fnstsw ax */
        ax_sw = X86C_FNSTSW(t115, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fc7a test ah, 0x41 */
        /* 47fc7d jne 0x47fd30 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t114; const double n1_ = t110; x[0] = n0_; x[1] = n1_; }
        goto L_47fd30;
        }
        { const double n0_ = t114; const double n1_ = t110; x[0] = n0_; x[1] = n1_; }
        goto L_47fc83;
        L_47fb9e: COVX(0x47fb9e);
        /* 47fb9e mov eax, dword ptr [esp + 0x60] */
        eax = rd32((gp(g, esp) + 0x60));
        goto L_47fba2;
        L_47fb86: COVX(0x47fb86);
        /* 47fb86 mov eax, dword ptr [esp + 0x5c] */
        eax = rd32((gp(g, esp) + 0x5c));
        /* 47fb8a call 0x4866c0 */
        CALL(sub_4866c0, 0x4866c0u, 0x47fb8fu, 2, 2);
        /* 47fb8f test eax, eax */
        const uint32_t t116 = (eax & eax);
        /* 47fb91 je 0x47fb9e */
        if (t116 == 0) {
        fl_z = t116 == 0; fl_s = ((int32_t)t116 < 0);
        goto L_47fb9e;
        }
        fl_z = t116 == 0; fl_s = ((int32_t)t116 < 0);
        goto L_47fb93;
        L_47faa8: COVX(0x47faa8);
        /* 47faa8 mov ecx, dword ptr [esp + 0x1c] */
        ecx = rd32((gp(g, esp) + 0x1c));
        /* 47faac fxch st(1) */
        /* 47faae fsub qword ptr [0x9054b0] */
        const double t117 = R(x[1] - ldd(g + (uint32_t)(0x9054b0u)));
        /* 47fab4 or word ptr [ecx + 0x4], 0x10 */
        const uint32_t t118 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x10u);
        wr16((gp(g, ecx) + 0x4), t118);
        /* 47fab9 mov dword ptr [eax + 0x8], edi */
        wr32((gp(g, eax) + 0x8), edi);
        /* 47fabc mov dword ptr [eax + 0x10], edi */
        wr32((gp(g, eax) + 0x10), edi);
        /* 47fabf fsubrp st(1), st */
        const double t119 = R(t117 - x[0]);
        /* 47fac1 fadd dword ptr [eax + 0x18] */
        const double t120 = R(t119 + (double)ldf((gp(g, eax) + 0x18)));
        /* 47fac4 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t120);
        /* 47fac7 jmp 0x47facd */
        fl_z = t118 == 0; fl_s = ((int32_t)t118 < 0);
        goto L_47facd;
        L_47fa9d: COVX(0x47fa9d);
        /* 47fa9d or word ptr [eax + 0x4], 0x20 */
        const uint32_t t121 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x20u);
        wr16((gp(g, eax) + 0x4), t121);
        /* 47faa2 jmp 0x47faa8 */
        fl_z = t121 == 0; fl_s = ((int32_t)t121 < 0);
        goto L_47faa8;
        L_47fc83: COVX(0x47fc83);
        /* 47fc83 fld st(0) */
        /* 47fc85 fucomp st(2) */
        const unsigned t122 = cmpcc(x[0], x[1]);
        /* 47fc87 fnstsw ax */
        ax_sw = X86C_FNSTSW(t122, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47fc89 fstp st(1) */
        /* 47fc8b test ah, 0x44 */
        /* 47fc8e jp 0x47fca0 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        goto L_47fca0;
        }
        goto L_47fc90;
        L_47fba2: COVX(0x47fba2);
        /* 47fba2 fadd qword ptr [0x9054b0] */
        const double t123 = R(x[0] + ldd(g + (uint32_t)(0x9054b0u)));
        /* 47fba8 mov ecx, dword ptr [esp + 0x1c] */
        ecx = rd32((gp(g, esp) + 0x1c));
        /* 47fbac or word ptr [ecx + 0x4], 0x20 */
        const uint32_t t124 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x20u);
        wr16((gp(g, ecx) + 0x4), t124);
        /* 47fbb1 fsubrp st(1), st */
        const double t125 = R(t123 - x[1]);
        /* 47fbb3 fadd dword ptr [eax + 0x18] */
        const double t126 = R(t125 + (double)ldf((gp(g, eax) + 0x18)));
        /* 47fbb6 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t126);
        /* 47fbb9 fld dword ptr [esp + 0x20] */
        const double t127 = (double)ldf((gp(g, esp) + 0x20));
        /* 47fbbd pop edi */
        const uint32_t t128 = rd32(gp(g, esp));
        esp += 4;
        edi = t128;
        /* 47fbbe pop esi */
        const uint32_t t129 = rd32(gp(g, esp));
        esp += 4;
        esi = t129;
        /* 47fbbf pop ebp */
        const uint32_t t130 = rd32(gp(g, esp));
        esp += 4;
        ebp = t130;
        /* 47fbc0 pop ebx */
        const uint32_t t131 = rd32(gp(g, esp));
        esp += 4;
        ebx = t131;
        /* 47fbc1 add esp, 0x48 */
        const uint32_t t132 = (uint32_t)(esp + 0x48u);
        esp = t132;
        /* 47fbc4 ret  */
        { const double n0_ = t127; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_47fb93: COVX(0x47fb93);
        /* 47fb93 mov eax, dword ptr [esp + 0x60] */
        eax = rd32((gp(g, esp) + 0x60));
        /* 47fb97 or word ptr [eax + 0x4], 0x10 */
        const uint32_t t133 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x10u);
        wr16((gp(g, eax) + 0x4), t133);
        /* 47fb9c jmp 0x47fba2 */
        fl_z = t133 == 0; fl_s = ((int32_t)t133 < 0);
        goto L_47fba2;
        L_47fca0: COVX(0x47fca0);
        /* 47fca0 fstp st(0) */
        /* 47fca2 lea esi, [esp + 0x40] */
        esi = (uint32_t)(esp + 0x40u);
        /* 47fca6 call 0x77f3a0 */
        CALL(nh_77f3a0, 0x77f3a0u, 0x47fcabu, 0, 1);
        /* 47fcab fstp st(0) */
        /* 47fcad mov esi, dword ptr [esp + 0x3c] */
        esi = rd32((gp(g, esp) + 0x3c));
        goto L_47fcb1;
        L_47fc90: COVX(0x47fc90);
        /* 47fc90 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)x[0]);
        /* 47fc94 fld dword ptr [0xb5d144] */
        const double t134 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 47fc9a fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t134);
        /* 47fc9e jmp 0x47fcb1 */
        goto L_47fcb1;
        L_47fcb1: COVX(0x47fcb1);
        /* 47fcb1 fld dword ptr [esp + 0x5c] */
        const double t135 = (double)ldf((gp(g, esp) + 0x5c));
        /* 47fcb5 mov ecx, dword ptr [esp + 0x14] */
        ecx = rd32((gp(g, esp) + 0x14));
        /* 47fcb9 fchs  */
        const double t136 = -t135;
        /* 47fcbb mov edi, ebx */
        edi = ebx;
        /* 47fcbd fsub qword ptr [0x905030] */
        const double t137 = R(t136 - ldd(g + (uint32_t)(0x905030u)));
        /* 47fcc3 mov edx, ebp */
        edx = ebp;
        /* 47fcc5 mov eax, esi */
        eax = esi;
        /* 47fcc7 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t137);
        /* 47fccb fld dword ptr [esp + 0x40] */
        const double t138 = (double)ldf((gp(g, esp) + 0x40));
        /* 47fccf fst dword ptr [esi + 0x90] */
        stf((gp(g, esi) + 0x90), (float)t138);
        /* 47fcd5 fld dword ptr [esp + 0x48] */
        const double t139 = (double)ldf((gp(g, esp) + 0x48));
        /* 47fcd9 fst dword ptr [esi + 0x98] */
        stf((gp(g, esi) + 0x98), (float)t139);
        /* 47fcdf call 0x47eb30 */
        { const double n0_ = t139; const double n1_ = t138; x[0] = n0_; x[1] = n1_; }
        CALL(sub_47eb30, 0x47eb30u, 0x47fce4u, 2, 2);
        /* 47fce4 test eax, eax */
        const uint32_t t140 = (eax & eax);
        /* 47fce6 je 0x47fd48 */
        if (t140 == 0) {
        fl_z = t140 == 0; fl_s = ((int32_t)t140 < 0);
        goto L_47fd48;
        }
        fl_z = t140 == 0; fl_s = ((int32_t)t140 < 0);
        goto L_47fce8;
        L_47fce8: COVX(0x47fce8);
        /* 47fce8 fld dword ptr [esp + 0x5c] */
        const double t141 = (double)ldf((gp(g, esp) + 0x5c));
        /* 47fcec mov eax, dword ptr [esp + 0x60] */
        eax = rd32((gp(g, esp) + 0x60));
        /* 47fcf0 fld st(0) */
        /* 47fcf2 fmulp st(3), st */
        const double t142 = R(x[1] * t141);
        /* 47fcf4 fld qword ptr [0x904e98] */
        const double t143 = ldd(g + (uint32_t)(0x904e98u));
        /* 47fcfa fmul st(3), st */
        const double t144 = R(t142 * t143);
        /* 47fcfc fxch st(3) */
        /* 47fcfe fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t144);
        /* 47fd02 fld dword ptr [esp + 0x5c] */
        const double t145 = (double)ldf((gp(g, esp) + 0x5c));
        /* 47fd06 fadd dword ptr [eax + 0x14] */
        const double t146 = R(t145 + (double)ldf((gp(g, eax) + 0x14)));
        /* 47fd09 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t146);
        /* 47fd0c fmulp st(1), st */
        const double t147 = R(x[0] * t141);
        /* 47fd0e fmulp st(1), st */
        const double t148 = R(t143 * t147);
        /* 47fd10 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t148);
        /* 47fd14 fld dword ptr [esp + 0x5c] */
        const double t149 = (double)ldf((gp(g, esp) + 0x5c));
        /* 47fd18 fadd dword ptr [eax + 0x1c] */
        const double t150 = R(t149 + (double)ldf((gp(g, eax) + 0x1c)));
        /* 47fd1b fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t150);
        /* 47fd1e fld dword ptr [esp + 0x20] */
        const double t151 = (double)ldf((gp(g, esp) + 0x20));
        /* 47fd22 pop edi */
        const uint32_t t152 = rd32(gp(g, esp));
        esp += 4;
        edi = t152;
        /* 47fd23 pop esi */
        const uint32_t t153 = rd32(gp(g, esp));
        esp += 4;
        esi = t153;
        /* 47fd24 pop ebp */
        const uint32_t t154 = rd32(gp(g, esp));
        esp += 4;
        ebp = t154;
        /* 47fd25 pop ebx */
        const uint32_t t155 = rd32(gp(g, esp));
        esp += 4;
        ebx = t155;
        /* 47fd26 add esp, 0x48 */
        const uint32_t t156 = (uint32_t)(esp + 0x48u);
        esp = t156;
        /* 47fd29 ret  */
        { const double n0_ = t151; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47f920_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47f920(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_47f920(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x47F920U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_47f920(s, g, SELF, 2), body_47f920(s, g, SELF, 1)); } else body_47f920_pc53(s, g, SELF);
    return memory;
}
/* guest 0x483450 (x86c) */
static inline __attribute__((always_inline)) void body_483450(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_483450: COVX(0x483450);
        /* 483450 sub esp, 0x48 */
        const uint32_t t0 = (uint32_t)(esp - 0x48u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 483453 mov edx, dword ptr [esp + 0x50] */
        edx = rd32((gp(g, esp) + 0x50));
        /* 483457 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 483458 mov ebx, eax */
        ebx = eax;
        /* 48345a fld dword ptr [ebx + 0x14] */
        const double t3 = (double)ldf((gp(g, ebx) + 0x14));
        /* 48345d mov eax, dword ptr [esp + 0x50] */
        eax = rd32((gp(g, esp) + 0x50));
        /* 483461 mov ecx, dword ptr [eax + 0x34] */
        ecx = rd32((gp(g, eax) + 0x34));
        /* 483464 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t3);
        /* 483468 mov eax, dword ptr [edx + 0x34] */
        eax = rd32((gp(g, edx) + 0x34));
        /* 48346b fld dword ptr [ebx + 0x14] */
        const double t4 = (double)ldf((gp(g, ebx) + 0x14));
        /* 48346e push ebp */
        const uint32_t t5 = ebp;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 48346f fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t4);
        /* 483473 mov ebp, dword ptr [esp + 0x5c] */
        ebp = rd32((gp(g, esp) + 0x5c));
        /* 483477 fld dword ptr [ebp + 0x14] */
        const double t6 = (double)ldf((gp(g, ebp) + 0x14));
        /* 48347a push esi */
        const uint32_t t7 = esi;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 48347b mov esi, dword ptr [ecx + 0x2c] */
        esi = rd32((gp(g, ecx) + 0x2c));
        /* 48347e fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t6);
        /* 483482 fld dword ptr [ebp + 0x18] */
        const double t8 = (double)ldf((gp(g, ebp) + 0x18));
        /* 483485 mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 483489 mov eax, dword ptr [eax + 0x2c] */
        eax = rd32((gp(g, eax) + 0x2c));
        /* 48348c fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t8);
        /* 483490 lea edx, [esp + 0x3c] */
        edx = (uint32_t)(esp + 0x3cu);
        /* 483494 push edi */
        const uint32_t t9 = edi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 483495 mov dword ptr [esp + 0x64], eax */
        wr32((gp(g, esp) + 0x64), eax);
        /* 483499 push edx */
        const uint32_t t10 = edx;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 48349a mov eax, ebx */
        eax = ebx;
        /* 48349c mov dword ptr [esp + 0x14], ecx */
        wr32((gp(g, esp) + 0x14), ecx);
        /* 4834a0 mov dword ptr [esp + 0x40], esi */
        wr32((gp(g, esp) + 0x40), esi);
        /* 4834a4 call 0x47f020 */
        CALL(nh_47f020, 0x47f020u, 0x4834a9u, 0, 0);
        /* 4834a9 lea eax, [esp + 0x50] */
        eax = (uint32_t)(esp + 0x50u);
        /* 4834ad add esp, 0x4 */
        const uint32_t t11 = (uint32_t)(esp + 0x4u);
        esp = t11;
        /* 4834b0 push eax */
        const uint32_t t12 = eax;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 4834b1 mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 4834b5 mov edi, ebp */
        edi = ebp;
        /* 4834b7 call 0x47f1c0 */
        CALL(nh_47f1c0, 0x47f1c0u, 0x4834bcu, 0, 0);
        /* 4834bc fld dword ptr [esp + 0x4c] */
        const double t13 = (double)ldf((gp(g, esp) + 0x4c));
        /* 4834c0 fsub dword ptr [esp + 0x58] */
        const double t14 = R(t13 - (double)ldf((gp(g, esp) + 0x58)));
        /* 4834c4 add esp, 0x4 */
        const uint32_t t15 = (uint32_t)(esp + 0x4u);
        esp = t15;
        /* 4834c7 fld st(0) */
        /* 4834c9 fld dword ptr [esp + 0x40] */
        const double t16 = (double)ldf((gp(g, esp) + 0x40));
        /* 4834cd fsub dword ptr [esp + 0x4c] */
        const double t17 = R(t16 - (double)ldf((gp(g, esp) + 0x4c)));
        /* 4834d1 fld st(0) */
        /* 4834d3 fmul st(0), st */
        const double t18 = R(t17 * t17);
        /* 4834d5 fld st(2) */
        /* 4834d7 fmulp st(3), st */
        const double t19 = R(t14 * t14);
        /* 4834d9 faddp st(2), st */
        const double t20 = R(t19 + t18);
        /* 4834db fxch st(1) */
        /* 4834dd fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t20);
        /* 4834e1 fld dword ptr [esp + 0x44] */
        const double t21 = (double)ldf((gp(g, esp) + 0x44));
        /* 4834e5 fld st(0) */
        /* 4834e7 fld dword ptr [esp + 0x14] */
        const double t22 = (double)ldf((gp(g, esp) + 0x14));
        /* 4834eb fld st(0) */
        /* 4834ed faddp st(2), st */
        const double t23 = R(t21 + t22);
        /* 4834ef fxch st(1) */
        /* 4834f1 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t23);
        /* 4834f5 fsubp st(1), st */
        const double t24 = R(t21 - t22);
        /* 4834f7 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t24);
        /* 4834fb fld dword ptr [esp + 0x50] */
        const double t25 = (double)ldf((gp(g, esp) + 0x50));
        /* 4834ff fld st(0) */
        /* 483501 fld dword ptr [esp + 0x20] */
        const double t26 = (double)ldf((gp(g, esp) + 0x20));
        /* 483505 fld st(0) */
        /* 483507 faddp st(2), st */
        const double t27 = R(t25 + t26);
        /* 483509 fxch st(1) */
        /* 48350b fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t27);
        /* 48350f fsubp st(1), st */
        const double t28 = R(t25 - t26);
        /* 483511 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t28);
        /* 483515 fld dword ptr [esp + 0x24] */
        const double t29 = (double)ldf((gp(g, esp) + 0x24));
        /* 483519 fadd dword ptr [esp + 0x28] */
        const double t30 = R(t29 + (double)ldf((gp(g, esp) + 0x28)));
        /* 48351d fst qword ptr [esp + 0x28] */
        std_((gp(g, esp) + 0x28), t30);
        /* 483521 fld dword ptr [esp + 0x1c] */
        const double t31 = (double)ldf((gp(g, esp) + 0x1c));
        /* 483525 fld st(1) */
        /* 483527 fmulp st(2), st */
        const double t32 = R(t30 * t30);
        /* 483529 fcompp  */
        const unsigned t33 = cmpcc(t31, t32);
        /* 48352b fnstsw ax */
        ax_sw = X86C_FNSTSW(t33, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48352d test ah, 0x5 */
        /* 483530 jp 0x483878 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t17; const double n1_ = t14; x[0] = n0_; x[1] = n1_; }
        goto L_483878;
        }
        { const double n0_ = t17; const double n1_ = t14; x[0] = n0_; x[1] = n1_; }
        goto L_483536;
        L_483878: COVX(0x483878);
        /* 483878 fstp st(1) */
        goto L_48387a;
        L_483536: COVX(0x483536);
        /* 483536 fld dword ptr [esp + 0x34] */
        const double t34 = (double)ldf((gp(g, esp) + 0x34));
        /* 48353a fld dword ptr [esp + 0x20] */
        const double t35 = (double)ldf((gp(g, esp) + 0x20));
        /* 48353e fcom st(1) */
        const unsigned t36 = cmpcc(t35, t34);
        /* 483540 fnstsw ax */
        ax_sw = X86C_FNSTSW(t36, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483542 fld dword ptr [esp + 0x38] */
        const double t37 = (double)ldf((gp(g, esp) + 0x38));
        /* 483546 fld qword ptr [0x905230] */
        const double t38 = ldd(g + (uint32_t)(0x905230u));
        /* 48354c test ah, 0x41 */
        /* 48354f jne 0x48362a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t38; const double n1_ = t37; const double n2_ = t35; const double n3_ = t34; const double n4_ = x[0]; const double n5_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48362a;
        }
        { const double n0_ = t38; const double n1_ = t37; const double n2_ = t35; const double n3_ = t34; const double n4_ = x[0]; const double n5_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_483555;
        L_48387a: COVX(0x48387a);
        /* 48387a pop edi */
        const uint32_t t39 = rd32(gp(g, esp));
        esp += 4;
        edi = t39;
        /* 48387b fstp st(0) */
        /* 48387d fld1  */
        /* 48387f pop esi */
        const uint32_t t40 = rd32(gp(g, esp));
        esp += 4;
        esi = t40;
        /* 483880 pop ebp */
        const uint32_t t41 = rd32(gp(g, esp));
        esp += 4;
        ebp = t41;
        /* 483881 pop ebx */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        ebx = t42;
        /* 483882 add esp, 0x48 */
        const uint32_t t43 = (uint32_t)(esp + 0x48u);
        esp = t43;
        /* 483885 ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_48362a: COVX(0x48362a);
        /* 48362a fld dword ptr [esp + 0x14] */
        const double t44 = (double)ldf((gp(g, esp) + 0x14));
        /* 48362e fcomp st(2) */
        const unsigned t45 = cmpcc(t44, x[1]);
        /* 483630 fnstsw ax */
        ax_sw = X86C_FNSTSW(t45, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483632 test ah, 0x41 */
        /* 483635 jne 0x4836e0 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_4836e0;
        }
        goto L_48363b;
        L_483555: COVX(0x483555);
        /* 483555 fld st(1) */
        /* 483557 fmul qword ptr [0x904e60] */
        const double t46 = R(x[1] * ldd(g + (uint32_t)(0x904e60u)));
        /* 48355d fld st(3) */
        /* 48355f fmul st, st(2) */
        const double t47 = R(x[2] * x[0]);
        /* 483561 faddp st(1), st */
        const double t48 = R(t46 + t47);
        /* 483563 fcomp st(4) */
        const unsigned t49 = cmpcc(t48, x[3]);
        /* 483565 fnstsw ax */
        ax_sw = X86C_FNSTSW(t49, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483567 test ah, 0x5 */
        /* 48356a jp 0x48362a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_48362a;
        }
        goto L_483570;
        L_4836e0: COVX(0x4836e0);
        /* 4836e0 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4836e2;
        L_48363b: COVX(0x48363b);
        /* 48363b fld st(3) */
        /* 48363d fmul qword ptr [0x904e60] */
        const double t50 = R(x[3] * ldd(g + (uint32_t)(0x904e60u)));
        /* 483643 fld dword ptr [esp + 0x14] */
        const double t51 = (double)ldf((gp(g, esp) + 0x14));
        /* 483647 fmulp st(2), st */
        const double t52 = R(x[0] * t51);
        /* 483649 faddp st(1), st */
        const double t53 = R(t52 + t50);
        /* 48364b fcomp st(1) */
        const unsigned t54 = cmpcc(t53, x[1]);
        /* 48364d fnstsw ax */
        ax_sw = X86C_FNSTSW(t54, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48364f test ah, 0x5 */
        /* 483652 jp 0x4836e2 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4836e2;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_483658;
        L_483570: COVX(0x483570);
        /* 483570 mov edi, dword ptr [esp + 0x60] */
        edi = rd32((gp(g, esp) + 0x60));
        /* 483574 fstp st(1) */
        /* 483576 mov ecx, dword ptr [esp + 0x5c] */
        ecx = rd32((gp(g, esp) + 0x5c));
        /* 48357a fstp st(4) */
        /* 48357c push ebp */
        const uint32_t t55 = ebp;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 48357d fstp st(2) */
        /* 48357f push edi */
        const uint32_t t56 = edi;
        esp -= 4; wr32(gp(g, esp), t56);
        /* 483580 fstp st(2) */
        /* 483582 push ebx */
        const uint32_t t57 = ebx;
        esp -= 4; wr32(gp(g, esp), t57);
        /* 483583 push ecx */
        const uint32_t t58 = ecx;
        esp -= 4; wr32(gp(g, esp), t58);
        /* 483584 call 0x47ec50 */
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        CALL(sub_47ec50, 0x47ec50u, 0x483589u, 2, 2);
        /* 483589 mov eax, dword ptr [esp + 0x74] */
        eax = rd32((gp(g, esp) + 0x74));
        /* 48358d or word ptr [esi + 0x4], 0x8 */
        const uint32_t t59 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x8u);
        wr16((gp(g, esi) + 0x4), t59);
        /* 483592 mov edx, dword ptr [esp + 0x6c] */
        edx = rd32((gp(g, esp) + 0x6c));
        /* 483596 or word ptr [eax + 0x4], 0x2 */
        const uint32_t t60 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x2u);
        wr16((gp(g, eax) + 0x4), t60);
        /* 48359b mov ecx, edi */
        ecx = edi;
        /* 48359d push edx */
        const uint32_t t61 = edx;
        esp -= 4; wr32(gp(g, esp), t61);
        /* 48359e mov eax, ebp */
        eax = ebp;
        /* 4835a0 mov edi, ebx */
        edi = ebx;
        /* 4835a2 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x4835a7u, 2, 2);
        /* 4835a7 mov ecx, dword ptr [esp + 0x78] */
        ecx = rd32((gp(g, esp) + 0x78));
        /* 4835ab add esp, 0x14 */
        const uint32_t t62 = (uint32_t)(esp + 0x14u);
        esp = t62;
        /* 4835ae mov edi, ebp */
        edi = ebp;
        /* 4835b0 mov edx, ebx */
        edx = ebx;
        /* 4835b2 mov eax, esi */
        eax = esi;
        /* 4835b4 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x4835b9u, 2, 2);
        /* 4835b9 test eax, eax */
        const uint32_t t63 = (eax & eax);
        /* 4835bb je 0x48360b */
        if (t63 == 0) {
        fl_z = t63 == 0; fl_s = ((int32_t)t63 < 0);
        goto L_48360b;
        }
        fl_z = t63 == 0; fl_s = ((int32_t)t63 < 0);
        goto L_4835bd;
        L_4836e2: COVX(0x4836e2);
        /* 4836e2 fxch st(2) */
        /* 4836e4 fcompp  */
        const unsigned t64 = cmpcc(x[2], x[1]);
        /* 4836e6 fnstsw ax */
        ax_sw = X86C_FNSTSW(t64, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4836e8 test ah, 0x5 */
        /* 4836eb jp 0x483876 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n1_ = x[3]; const double n2_ = x[4]; x[1] = n1_; x[2] = n2_; }
        goto L_483876;
        }
        { const double n1_ = x[3]; const double n2_ = x[4]; x[1] = n1_; x[2] = n2_; }
        goto L_4836f1;
        L_483658: COVX(0x483658);
        /* 483658 mov edi, dword ptr [esp + 0x60] */
        edi = rd32((gp(g, esp) + 0x60));
        /* 48365c fstp st(2) */
        /* 48365e mov eax, dword ptr [esp + 0x5c] */
        eax = rd32((gp(g, esp) + 0x5c));
        /* 483662 fstp st(3) */
        /* 483664 push ebp */
        const uint32_t t65 = ebp;
        esp -= 4; wr32(gp(g, esp), t65);
        /* 483665 fstp st(1) */
        /* 483667 push edi */
        const uint32_t t66 = edi;
        esp -= 4; wr32(gp(g, esp), t66);
        /* 483668 fstp st(1) */
        /* 48366a push ebx */
        const uint32_t t67 = ebx;
        esp -= 4; wr32(gp(g, esp), t67);
        /* 48366b push eax */
        const uint32_t t68 = eax;
        esp -= 4; wr32(gp(g, esp), t68);
        /* 48366c call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x483671u, 1, 1);
        /* 483671 mov ecx, dword ptr [esp + 0x6c] */
        ecx = rd32((gp(g, esp) + 0x6c));
        /* 483675 mov eax, dword ptr [esp + 0x74] */
        eax = rd32((gp(g, esp) + 0x74));
        /* 483679 or word ptr [esi + 0x4], 0x2 */
        const uint32_t t69 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x2u);
        wr16((gp(g, esi) + 0x4), t69);
        /* 48367e or word ptr [eax + 0x4], 0x8 */
        const uint32_t t70 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x8u);
        wr16((gp(g, eax) + 0x4), t70);
        /* 483683 push ecx */
        const uint32_t t71 = ecx;
        esp -= 4; wr32(gp(g, esp), t71);
        /* 483684 mov ecx, edi */
        ecx = edi;
        /* 483686 mov eax, ebp */
        eax = ebp;
        /* 483688 mov edi, ebx */
        edi = ebx;
        /* 48368a call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x48368fu, 1, 1);
        /* 48368f mov eax, dword ptr [esp + 0x78] */
        eax = rd32((gp(g, esp) + 0x78));
        /* 483693 add esp, 0x14 */
        const uint32_t t72 = (uint32_t)(esp + 0x14u);
        esp = t72;
        /* 483696 mov ecx, esi */
        ecx = esi;
        /* 483698 mov edx, ebp */
        edx = ebp;
        /* 48369a call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x48369fu, 1, 1);
        /* 48369f test eax, eax */
        const uint32_t t73 = (eax & eax);
        /* 4836a1 je 0x48387a */
        if (t73 == 0) {
        fl_z = t73 == 0; fl_s = ((int32_t)t73 < 0);
        goto L_48387a;
        }
        fl_z = t73 == 0; fl_s = ((int32_t)t73 < 0);
        goto L_4836a7;
        L_48360b: COVX(0x48360b);
        /* 48360b mov eax, dword ptr [esp + 0x60] */
        eax = rd32((gp(g, esp) + 0x60));
        /* 48360f fstp st(1) */
        /* 483611 push ebx */
        const uint32_t t74 = ebx;
        esp -= 4; wr32(gp(g, esp), t74);
        /* 483612 fstp st(0) */
        /* 483614 mov ebx, dword ptr [esp + 0x60] */
        ebx = rd32((gp(g, esp) + 0x60));
        /* 483618 call 0x47ed60 */
        CALL(sub_47ed60, 0x47ed60u, 0x48361du, 0, 0);
        /* 48361d fld1  */
        /* 48361f add esp, 0x4 */
        const uint32_t t75 = (uint32_t)(esp + 0x4u);
        esp = t75;
        /* 483622 pop edi */
        const uint32_t t76 = rd32(gp(g, esp));
        esp += 4;
        edi = t76;
        /* 483623 pop esi */
        const uint32_t t77 = rd32(gp(g, esp));
        esp += 4;
        esi = t77;
        /* 483624 pop ebp */
        const uint32_t t78 = rd32(gp(g, esp));
        esp += 4;
        ebp = t78;
        /* 483625 pop ebx */
        const uint32_t t79 = rd32(gp(g, esp));
        esp += 4;
        ebx = t79;
        /* 483626 add esp, 0x48 */
        const uint32_t t80 = (uint32_t)(esp + 0x48u);
        esp = t80;
        /* 483629 ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_4835bd: COVX(0x4835bd);
        /* 4835bd cmp word ptr [esi], 0x0 */
        const uint32_t t81 = rd16z(gp(g, esi));
        const uint32_t t82 = 0x0u;
        /* 4835c1 jne 0x4835db */
        if ((uint16_t)t81 != (uint16_t)t82) {
        fl_z = (uint16_t)t81 == (uint16_t)t82; fl_s = ((int16_t)(uint16_t)(t81 - t82) < 0);
        goto L_4835db;
        }
        fl_z = (uint16_t)t81 == (uint16_t)t82; fl_s = ((int16_t)(uint16_t)(t81 - t82) < 0);
        goto L_4835c3;
        L_483876: COVX(0x483876);
        /* 483876 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_483878;
        L_4836f1: COVX(0x4836f1);
        /* 4836f1 fld dword ptr [esp + 0x14] */
        const double t83 = (double)ldf((gp(g, esp) + 0x14));
        /* 4836f5 fcompp  */
        const unsigned t84 = cmpcc(t83, x[0]);
        /* 4836f7 fnstsw ax */
        ax_sw = X86C_FNSTSW(t84, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4836f9 test ah, 0x41 */
        /* 4836fc jne 0x483878 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_483878;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_483702;
        L_4836a7: COVX(0x4836a7);
        /* 4836a7 cmp word ptr [esi], 0x0 */
        const uint32_t t85 = rd16z(gp(g, esi));
        const uint32_t t86 = 0x0u;
        /* 4836ab jne 0x4836c3 */
        if ((uint16_t)t85 != (uint16_t)t86) {
        fl_z = (uint16_t)t85 == (uint16_t)t86; fl_s = ((int16_t)(uint16_t)(t85 - t86) < 0);
        goto L_4836c3;
        }
        fl_z = (uint16_t)t85 == (uint16_t)t86; fl_s = ((int16_t)(uint16_t)(t85 - t86) < 0);
        goto L_4836ad;
        L_4835db: COVX(0x4835db);
        /* 4835db mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        goto L_4835df;
        L_4835c3: COVX(0x4835c3);
        /* 4835c3 mov eax, dword ptr [esp + 0x5c] */
        eax = rd32((gp(g, esp) + 0x5c));
        /* 4835c7 call 0x4866c0 */
        CALL(sub_4866c0, 0x4866c0u, 0x4835ccu, 2, 2);
        /* 4835cc test eax, eax */
        const uint32_t t87 = (eax & eax);
        /* 4835ce mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 4835d2 je 0x4835df */
        if (t87 == 0) {
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_4835df;
        }
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_4835d4;
        L_483702: COVX(0x483702);
        /* 483702 mov edi, dword ptr [esp + 0x60] */
        edi = rd32((gp(g, esp) + 0x60));
        /* 483706 mov edx, dword ptr [esp + 0x5c] */
        edx = rd32((gp(g, esp) + 0x5c));
        /* 48370a push ebp */
        const uint32_t t88 = ebp;
        esp -= 4; wr32(gp(g, esp), t88);
        /* 48370b push edi */
        const uint32_t t89 = edi;
        esp -= 4; wr32(gp(g, esp), t89);
        /* 48370c push ebx */
        const uint32_t t90 = ebx;
        esp -= 4; wr32(gp(g, esp), t90);
        /* 48370d push edx */
        const uint32_t t91 = edx;
        esp -= 4; wr32(gp(g, esp), t91);
        /* 48370e call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x483713u, 2, 2);
        /* 483713 mov eax, dword ptr [esp + 0x6c] */
        eax = rd32((gp(g, esp) + 0x6c));
        /* 483717 push eax */
        const uint32_t t92 = eax;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 483718 mov ecx, edi */
        ecx = edi;
        /* 48371a mov eax, ebp */
        eax = ebp;
        /* 48371c mov edi, ebx */
        edi = ebx;
        /* 48371e call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x483723u, 2, 2);
        /* 483723 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)x[0]);
        /* 483727 fld dword ptr [0x8af004] */
        const double t93 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48372d add esp, 0x14 */
        const uint32_t t94 = (uint32_t)(esp + 0x14u);
        esp = t94;
        /* 483730 fst dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t93);
        /* 483734 fxch st(1) */
        /* 483736 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)x[1]);
        /* 48373a fld dword ptr [esp + 0x1c] */
        const double t95 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48373e fcom st(1) */
        const unsigned t96 = cmpcc(t95, t93);
        /* 483740 fnstsw ax */
        ax_sw = X86C_FNSTSW(t96, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483742 test ah, 0x41 */
        /* 483745 jne 0x48374b */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t95; const double n1_ = t93; x[0] = n0_; x[1] = n1_; }
        goto L_48374b;
        }
        { const double n0_ = t95; const double n1_ = t93; x[0] = n0_; x[1] = n1_; }
        goto L_483747;
        L_4836c3: COVX(0x4836c3);
        /* 4836c3 fsubr dword ptr [esp + 0x14] */
        const double t97 = R((double)ldf((gp(g, esp) + 0x14)) - x[0]);
        /* 4836c7 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 4836cb or word ptr [eax + 0x4], 0x20 */
        const uint32_t t98 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x20u);
        wr16((gp(g, eax) + 0x4), t98);
        /* 4836d0 fadd dword ptr [eax + 0x18] */
        const double t99 = R(t97 + (double)ldf((gp(g, eax) + 0x18)));
        /* 4836d3 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t99);
        /* 4836d6 fld1  */
        /* 4836d8 pop edi */
        const uint32_t t100 = rd32(gp(g, esp));
        esp += 4;
        edi = t100;
        /* 4836d9 pop esi */
        const uint32_t t101 = rd32(gp(g, esp));
        esp += 4;
        esi = t101;
        /* 4836da pop ebp */
        const uint32_t t102 = rd32(gp(g, esp));
        esp += 4;
        ebp = t102;
        /* 4836db pop ebx */
        const uint32_t t103 = rd32(gp(g, esp));
        esp += 4;
        ebx = t103;
        /* 4836dc add esp, 0x48 */
        const uint32_t t104 = (uint32_t)(esp + 0x48u);
        esp = t104;
        /* 4836df ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_4836ad: COVX(0x4836ad);
        /* 4836ad mov eax, dword ptr [esp + 0x5c] */
        eax = rd32((gp(g, esp) + 0x5c));
        /* 4836b1 call 0x4866c0 */
        CALL(sub_4866c0, 0x4866c0u, 0x4836b6u, 1, 1);
        /* 4836b6 test eax, eax */
        const uint32_t t105 = (eax & eax);
        /* 4836b8 je 0x4836c3 */
        if (t105 == 0) {
        fl_z = t105 == 0; fl_s = ((int32_t)t105 < 0);
        goto L_4836c3;
        }
        fl_z = t105 == 0; fl_s = ((int32_t)t105 < 0);
        goto L_4836ba;
        L_4835df: COVX(0x4835df);
        /* 4835df mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 4835e3 fsubrp st(1), st */
        const double t106 = R(x[0] - x[1]);
        /* 4835e5 or word ptr [ecx + 0x4], 0x10 */
        const uint32_t t107 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x10u);
        wr16((gp(g, ecx) + 0x4), t107);
        /* 4835ea push ebx */
        const uint32_t t108 = ebx;
        esp -= 4; wr32(gp(g, esp), t108);
        /* 4835eb fadd dword ptr [eax + 0x18] */
        const double t109 = R(t106 + (double)ldf((gp(g, eax) + 0x18)));
        /* 4835ee mov ebx, dword ptr [esp + 0x60] */
        ebx = rd32((gp(g, esp) + 0x60));
        /* 4835f2 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t109);
        /* 4835f5 mov eax, dword ptr [esp + 0x64] */
        eax = rd32((gp(g, esp) + 0x64));
        /* 4835f9 call 0x47ed60 */
        CALL(sub_47ed60, 0x47ed60u, 0x4835feu, 0, 0);
        /* 4835fe fld1  */
        /* 483600 add esp, 0x4 */
        const uint32_t t110 = (uint32_t)(esp + 0x4u);
        esp = t110;
        /* 483603 pop edi */
        const uint32_t t111 = rd32(gp(g, esp));
        esp += 4;
        edi = t111;
        /* 483604 pop esi */
        const uint32_t t112 = rd32(gp(g, esp));
        esp += 4;
        esi = t112;
        /* 483605 pop ebp */
        const uint32_t t113 = rd32(gp(g, esp));
        esp += 4;
        ebp = t113;
        /* 483606 pop ebx */
        const uint32_t t114 = rd32(gp(g, esp));
        esp += 4;
        ebx = t114;
        /* 483607 add esp, 0x48 */
        const uint32_t t115 = (uint32_t)(esp + 0x48u);
        esp = t115;
        /* 48360a ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_4835d4: COVX(0x4835d4);
        /* 4835d4 or word ptr [eax + 0x4], 0x20 */
        const uint32_t t116 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x20u);
        wr16((gp(g, eax) + 0x4), t116);
        /* 4835d9 jmp 0x4835df */
        fl_z = t116 == 0; fl_s = ((int32_t)t116 < 0);
        goto L_4835df;
        L_48374b: COVX(0x48374b);
        /* 48374b fstp st(0) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_48374d;
        L_483747: COVX(0x483747);
        /* 483747 fstp st(1) */
        /* 483749 jmp 0x48374d */
        goto L_48374d;
        L_4836ba: COVX(0x4836ba);
        /* 4836ba mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 4836be or word ptr [eax + 0x4], 0x10 */
        const uint32_t t117 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x10u);
        wr16((gp(g, eax) + 0x4), t117);
        fl_z = t117 == 0; fl_s = ((int32_t)t117 < 0);
        goto L_4836c3;
        L_48374d: COVX(0x48374d);
        /* 48374d fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)x[0]);
        /* 483751 fld dword ptr [esp + 0x5c] */
        const double t118 = (double)ldf((gp(g, esp) + 0x5c));
        /* 483755 call 0x8290a0 */
        { const double n0_ = t118; x[0] = n0_; }
        CALL(sub_8290a0, 0x8290a0u, 0x48375au, 1, 1);
        /* 48375a fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)x[0]);
        /* 48375e fld dword ptr [esp + 0x5c] */
        const double t119 = (double)ldf((gp(g, esp) + 0x5c));
        /* 483762 lea eax, [esp + 0x40] */
        eax = (uint32_t)(esp + 0x40u);
        /* 483766 fsubr qword ptr [esp + 0x28] */
        const double t120 = R(ldd((gp(g, esp) + 0x28)) - t119);
        /* 48376a fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t120);
        /* 48376e call 0x77fc30 */
        CALL(nh_77fc30, 0x77fc30u, 0x483773u, 0, 1);
        /* 483773 fld dword ptr [0x8af004] */
        const double t121 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 483779 fucom st(1) */
        const unsigned t122 = cmpcc(t121, x[0]);
        /* 48377b fnstsw ax */
        ax_sw = X86C_FNSTSW(t122, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48377d fstp st(1) */
        /* 48377f test ah, 0x44 */
        /* 483782 jp 0x483798 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t121; x[0] = n0_; }
        goto L_483798;
        }
        { const double n0_ = t121; x[0] = n0_; }
        goto L_483784;
        L_483798: COVX(0x483798);
        /* 483798 fstp st(0) */
        /* 48379a lea esi, [esp + 0x40] */
        esi = (uint32_t)(esp + 0x40u);
        /* 48379e call 0x77f3a0 */
        CALL(nh_77f3a0, 0x77f3a0u, 0x4837a3u, 0, 1);
        /* 4837a3 fstp st(0) */
        /* 4837a5 mov esi, dword ptr [esp + 0x3c] */
        esi = rd32((gp(g, esp) + 0x3c));
        goto L_4837a9;
        L_483784: COVX(0x483784);
        /* 483784 fst dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)x[0]);
        /* 483788 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)x[0]);
        /* 48378c fld dword ptr [0xb5d144] */
        const double t123 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 483792 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t123);
        /* 483796 jmp 0x4837a9 */
        goto L_4837a9;
        L_4837a9: COVX(0x4837a9);
        /* 4837a9 fld dword ptr [esp + 0x5c] */
        const double t124 = (double)ldf((gp(g, esp) + 0x5c));
        /* 4837ad mov ecx, dword ptr [esp + 0x64] */
        ecx = rd32((gp(g, esp) + 0x64));
        /* 4837b1 fmul qword ptr [0x905398] */
        const double t125 = R(t124 * ldd(g + (uint32_t)(0x905398u)));
        /* 4837b7 mov eax, 0x4 */
        eax = 0x4u;
        /* 4837bc or word ptr [esi + 0x4], ax */
        const uint32_t t126 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | (eax & 0xFFFFu));
        wr16((gp(g, esi) + 0x4), t126);
        /* 4837c0 or word ptr [ecx + 0x4], ax */
        const uint32_t t127 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | (eax & 0xFFFFu));
        wr16((gp(g, ecx) + 0x4), t127);
        /* 4837c4 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t125);
        /* 4837c8 mov edi, ebp */
        edi = ebp;
        /* 4837ca fld dword ptr [esp + 0x40] */
        const double t128 = (double)ldf((gp(g, esp) + 0x40));
        /* 4837ce mov edx, ebx */
        edx = ebx;
        /* 4837d0 fst dword ptr [esi + 0x90] */
        stf((gp(g, esi) + 0x90), (float)t128);
        /* 4837d6 mov eax, esi */
        eax = esi;
        /* 4837d8 fld dword ptr [esp + 0x48] */
        const double t129 = (double)ldf((gp(g, esp) + 0x48));
        /* 4837dc fst dword ptr [esi + 0x98] */
        stf((gp(g, esi) + 0x98), (float)t129);
        /* 4837e2 call 0x47eb30 */
        { const double n0_ = t129; const double n1_ = t128; x[0] = n0_; x[1] = n1_; }
        CALL(sub_47eb30, 0x47eb30u, 0x4837e7u, 2, 2);
        /* 4837e7 fld dword ptr [esp + 0x44] */
        const double t130 = (double)ldf((gp(g, esp) + 0x44));
        /* 4837eb test eax, eax */
        const uint32_t t131 = (eax & eax);
        /* 4837ed je 0x48382b */
        if (t131 == 0) {
        { const double n0_ = t130; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t131 == 0; fl_s = ((int32_t)t131 < 0);
        goto L_48382b;
        }
        { const double n0_ = t130; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t131 == 0; fl_s = ((int32_t)t131 < 0);
        goto L_4837ef;
        L_48382b: COVX(0x48382b);
        /* 48382b mov eax, dword ptr [esp + 0x64] */
        eax = rd32((gp(g, esp) + 0x64));
        /* 48382f mov edi, ebx */
        edi = ebx;
        /* 483831 mov ecx, esi */
        ecx = esi;
        /* 483833 mov edx, ebp */
        edx = ebp;
        /* 483835 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x48383au, 3, 3);
        /* 48383a test eax, eax */
        const uint32_t t132 = (eax & eax);
        /* 48383c je 0x483866 */
        if (t132 == 0) {
        fl_z = t132 == 0; fl_s = ((int32_t)t132 < 0);
        goto L_483866;
        }
        fl_z = t132 == 0; fl_s = ((int32_t)t132 < 0);
        goto L_48383e;
        L_4837ef: COVX(0x4837ef);
        /* 4837ef fld dword ptr [esp + 0x5c] */
        const double t133 = (double)ldf((gp(g, esp) + 0x5c));
        /* 4837f3 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 4837f7 fld st(0) */
        /* 4837f9 fmul st, st(4) */
        const double t134 = R(t133 * x[2]);
        /* 4837fb fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t134);
        /* 4837ff fld dword ptr [esp + 0x5c] */
        const double t135 = (double)ldf((gp(g, esp) + 0x5c));
        /* 483803 fadd dword ptr [eax + 0x14] */
        const double t136 = R(t135 + (double)ldf((gp(g, eax) + 0x14)));
        /* 483806 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t136);
        /* 483809 fld st(0) */
        /* 48380b fmul st, st(2) */
        const double t137 = R(t133 * x[0]);
        /* 48380d fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t137);
        /* 483811 fld dword ptr [esp + 0x5c] */
        const double t138 = (double)ldf((gp(g, esp) + 0x5c));
        /* 483815 fadd dword ptr [eax + 0x18] */
        const double t139 = R(t138 + (double)ldf((gp(g, eax) + 0x18)));
        /* 483818 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t139);
        /* 48381b fmul st, st(2) */
        const double t140 = R(t133 * x[1]);
        /* 48381d fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t140);
        /* 483821 fld dword ptr [esp + 0x5c] */
        const double t141 = (double)ldf((gp(g, esp) + 0x5c));
        /* 483825 fadd dword ptr [eax + 0x1c] */
        const double t142 = R(t141 + (double)ldf((gp(g, eax) + 0x1c)));
        /* 483828 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t142);
        goto L_48382b;
        L_483866: COVX(0x483866);
        /* 483866 fstp st(2) */
        /* 483868 fstp st(0) */
        /* 48386a fstp st(0) */
        /* 48386c fld1  */
        /* 48386e pop edi */
        const uint32_t t143 = rd32(gp(g, esp));
        esp += 4;
        edi = t143;
        /* 48386f pop esi */
        const uint32_t t144 = rd32(gp(g, esp));
        esp += 4;
        esi = t144;
        /* 483870 pop ebp */
        const uint32_t t145 = rd32(gp(g, esp));
        esp += 4;
        ebp = t145;
        /* 483871 pop ebx */
        const uint32_t t146 = rd32(gp(g, esp));
        esp += 4;
        ebx = t146;
        /* 483872 add esp, 0x48 */
        const uint32_t t147 = (uint32_t)(esp + 0x48u);
        esp = t147;
        /* 483875 ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_48383e: COVX(0x48383e);
        /* 48383e mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 483842 fld dword ptr [eax + 0x14] */
        const double t148 = (double)ldf((gp(g, eax) + 0x14));
        /* 483845 fsubrp st(3), st */
        const double t149 = R(t148 - x[2]);
        /* 483847 fxch st(2) */
        /* 483849 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t149);
        /* 48384c fld dword ptr [eax + 0x18] */
        const double t150 = (double)ldf((gp(g, eax) + 0x18));
        /* 48384f fsubrp st(2), st */
        const double t151 = R(t150 - x[0]);
        /* 483851 fxch st(1) */
        /* 483853 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t151);
        /* 483856 fsubr dword ptr [eax + 0x1c] */
        const double t152 = R((double)ldf((gp(g, eax) + 0x1c)) - x[1]);
        /* 483859 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t152);
        /* 48385c fld1  */
        /* 48385e pop edi */
        const uint32_t t153 = rd32(gp(g, esp));
        esp += 4;
        edi = t153;
        /* 48385f pop esi */
        const uint32_t t154 = rd32(gp(g, esp));
        esp += 4;
        esi = t154;
        /* 483860 pop ebp */
        const uint32_t t155 = rd32(gp(g, esp));
        esp += 4;
        ebp = t155;
        /* 483861 pop ebx */
        const uint32_t t156 = rd32(gp(g, esp));
        esp += 4;
        ebx = t156;
        /* 483862 add esp, 0x48 */
        const uint32_t t157 = (uint32_t)(esp + 0x48u);
        esp = t157;
        /* 483865 ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_483450_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_483450(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_483450(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x483450U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_483450(s, g, SELF, 2), body_483450(s, g, SELF, 1)); } else body_483450_pc53(s, g, SELF);
    return memory;
}
/* guest 0x484460 (x86c) */
static inline __attribute__((always_inline)) void body_484460(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_484460: COVX(0x484460);
        /* 484460 sub esp, 0x74 */
        const uint32_t t0 = (uint32_t)(esp - 0x74u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 484463 mov eax, dword ptr [esp + 0x78] */
        eax = rd32((gp(g, esp) + 0x78));
        /* 484467 mov ecx, dword ptr [eax + 0x34] */
        ecx = rd32((gp(g, eax) + 0x34));
        /* 48446a mov edx, dword ptr [esp + 0x80] */
        edx = rd32((gp(g, esp) + 0x80));
        /* 484471 mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 484474 push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 484475 mov ebp, dword ptr [esp + 0x80] */
        ebp = rd32((gp(g, esp) + 0x80));
        /* 48447c fld dword ptr [ebp + 0x14] */
        const double t3 = (double)ldf((gp(g, ebp) + 0x14));
        /* 48447f push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 484480 fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t3);
        /* 484484 push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 484485 mov edi, dword ptr [edx + 0x34] */
        edi = rd32((gp(g, edx) + 0x34));
        /* 484488 fld dword ptr [ebx + 0x14] */
        const double t6 = (double)ldf((gp(g, ebx) + 0x14));
        /* 48448b mov esi, dword ptr [edi + 0x2c] */
        esi = rd32((gp(g, edi) + 0x2c));
        /* 48448e fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t6);
        /* 484492 fld dword ptr [ebx + 0x18] */
        const double t7 = (double)ldf((gp(g, ebx) + 0x18));
        /* 484495 lea edx, [esp + 0x38] */
        edx = (uint32_t)(esp + 0x38u);
        /* 484499 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 48449d fstp dword ptr [esp + 0x88] */
        stf((gp(g, esp) + 0x88), (float)t7);
        /* 4844a4 push edx */
        const uint32_t t8 = edx;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 4844a5 mov eax, ebp */
        eax = ebp;
        /* 4844a7 mov dword ptr [esp + 0x20], ecx */
        wr32((gp(g, esp) + 0x20), ecx);
        /* 4844ab mov dword ptr [esp + 0x18], edi */
        wr32((gp(g, esp) + 0x18), edi);
        /* 4844af mov dword ptr [esp + 0x1c], esi */
        wr32((gp(g, esp) + 0x1c), esi);
        /* 4844b3 call 0x47f020 */
        CALL(nh_47f020, 0x47f020u, 0x4844b8u, 0, 0);
        /* 4844b8 add esp, 0x4 */
        const uint32_t t9 = (uint32_t)(esp + 0x4u);
        esp = t9;
        /* 4844bb lea eax, [esp + 0x44] */
        eax = (uint32_t)(esp + 0x44u);
        /* 4844bf push eax */
        const uint32_t t10 = eax;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 4844c0 push ebx */
        const uint32_t t11 = ebx;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 4844c1 mov eax, edi */
        eax = edi;
        /* 4844c3 call 0x47f430 */
        CALL(nh_47f430, 0x47f430u, 0x4844c8u, 0, 0);
        /* 4844c8 mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 4844cc lea ecx, [esp + 0x58] */
        ecx = (uint32_t)(esp + 0x58u);
        /* 4844d0 push ecx */
        const uint32_t t12 = ecx;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 4844d1 mov edi, ebx */
        edi = ebx;
        /* 4844d3 call 0x47f1c0 */
        CALL(nh_47f1c0, 0x47f1c0u, 0x4844d8u, 0, 0);
        /* 4844d8 fld dword ptr [esp + 0x50] */
        const double t13 = (double)ldf((gp(g, esp) + 0x50));
        /* 4844dc fld st(0) */
        /* 4844de add esp, 0xc */
        const uint32_t t14 = (uint32_t)(esp + 0xcu);
        esp = t14;
        /* 4844e1 fld dword ptr [esp + 0x88] */
        const double t15 = (double)ldf((gp(g, esp) + 0x88));
        /* 4844e8 lea edx, [esp + 0x44] */
        edx = (uint32_t)(esp + 0x44u);
        /* 4844ec fld st(0) */
        /* 4844ee lea eax, [esp + 0x50] */
        eax = (uint32_t)(esp + 0x50u);
        /* 4844f2 fmulp st(2), st */
        const double t16 = R(t13 * t15);
        /* 4844f4 lea ecx, [esp + 0x38] */
        ecx = (uint32_t)(esp + 0x38u);
        /* 4844f8 fld dword ptr [esp + 0x50] */
        const double t17 = (double)ldf((gp(g, esp) + 0x50));
        /* 4844fc fld st(0) */
        /* 4844fe fadd st, st(3) */
        const double t18 = R(t17 + t16);
        /* 484500 fstp dword ptr [esp + 0x68] */
        stf((gp(g, esp) + 0x68), (float)t18);
        /* 484504 fld dword ptr [esp + 0x48] */
        const double t19 = (double)ldf((gp(g, esp) + 0x48));
        /* 484508 fld st(0) */
        /* 48450a fmul st, st(3) */
        const double t20 = R(t19 * t15);
        /* 48450c fld dword ptr [esp + 0x54] */
        const double t21 = (double)ldf((gp(g, esp) + 0x54));
        /* 484510 fld st(0) */
        /* 484512 fadd st, st(2) */
        const double t22 = R(t21 + t20);
        /* 484514 fstp dword ptr [esp + 0x6c] */
        stf((gp(g, esp) + 0x6c), (float)t22);
        /* 484518 fld dword ptr [esp + 0x4c] */
        const double t23 = (double)ldf((gp(g, esp) + 0x4c));
        /* 48451c fmulp st(5), st */
        const double t24 = R(t15 * t23);
        /* 48451e fld dword ptr [esp + 0x58] */
        const double t25 = (double)ldf((gp(g, esp) + 0x58));
        /* 484522 fadd st, st(5) */
        const double t26 = R(t25 + t24);
        /* 484524 fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t26);
        /* 484528 fxch st(3) */
        /* 48452a fsubrp st(5), st */
        const double t27 = R(t17 - t16);
        /* 48452c fxch st(4) */
        /* 48452e fstp dword ptr [esp + 0x74] */
        stf((gp(g, esp) + 0x74), (float)t27);
        /* 484532 fxch st(1) */
        /* 484534 fsubrp st(3), st */
        const double t28 = R(t21 - t20);
        /* 484536 fxch st(2) */
        /* 484538 fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t28);
        /* 48453c fsubr dword ptr [esp + 0x58] */
        const double t29 = R((double)ldf((gp(g, esp) + 0x58)) - t24);
        /* 484540 fstp dword ptr [esp + 0x7c] */
        stf((gp(g, esp) + 0x7c), (float)t29);
        /* 484544 fld dword ptr [esp + 0x74] */
        const double t30 = (double)ldf((gp(g, esp) + 0x74));
        /* 484548 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t30);
        /* 48454c fld dword ptr [esp + 0x78] */
        const double t31 = (double)ldf((gp(g, esp) + 0x78));
        /* 484550 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t31);
        /* 484554 fld dword ptr [esp + 0x7c] */
        const double t32 = (double)ldf((gp(g, esp) + 0x7c));
        /* 484558 fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t32);
        /* 48455c fxch st(1) */
        /* 48455e fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t13);
        /* 484562 fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t19);
        /* 484566 fld dword ptr [esp + 0x4c] */
        const double t33 = (double)ldf((gp(g, esp) + 0x4c));
        /* 48456a fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t33);
        /* 48456e call 0x780720 */
        CALL(nh_780720, 0x780720u, 0x484573u, 0, 1);
        /* 484573 fstp dword ptr [esp + 0x88] */
        stf((gp(g, esp) + 0x88), (float)x[0]);
        /* 48457a fld dword ptr [esp + 0x68] */
        const double t34 = (double)ldf((gp(g, esp) + 0x68));
        /* 48457e fld st(0) */
        /* 484580 fld dword ptr [esp + 0x44] */
        const double t35 = (double)ldf((gp(g, esp) + 0x44));
        /* 484584 fld st(0) */
        /* 484586 fsubp st(2), st */
        const double t36 = R(t34 - t35);
        /* 484588 fxch st(1) */
        /* 48458a fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t36);
        /* 48458e fld dword ptr [esp + 0x6c] */
        const double t37 = (double)ldf((gp(g, esp) + 0x6c));
        /* 484592 fld dword ptr [esp + 0x48] */
        const double t38 = (double)ldf((gp(g, esp) + 0x48));
        /* 484596 fld st(0) */
        /* 484598 fsubp st(2), st */
        const double t39 = R(t37 - t38);
        /* 48459a fxch st(1) */
        /* 48459c fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t39);
        /* 4845a0 fld dword ptr [esp + 0x70] */
        const double t40 = (double)ldf((gp(g, esp) + 0x70));
        /* 4845a4 fld dword ptr [esp + 0x4c] */
        const double t41 = (double)ldf((gp(g, esp) + 0x4c));
        /* 4845a8 fld st(0) */
        /* 4845aa fsubp st(2), st */
        const double t42 = R(t40 - t41);
        /* 4845ac fxch st(1) */
        /* 4845ae fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t42);
        /* 4845b2 fld dword ptr [esp + 0x74] */
        const double t43 = (double)ldf((gp(g, esp) + 0x74));
        /* 4845b6 fsub st, st(3) */
        const double t44 = R(t43 - t35);
        /* 4845b8 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t44);
        /* 4845bc fld dword ptr [esp + 0x78] */
        const double t45 = (double)ldf((gp(g, esp) + 0x78));
        /* 4845c0 fsub st, st(2) */
        const double t46 = R(t45 - t38);
        /* 4845c2 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t46);
        /* 4845c6 fld dword ptr [esp + 0x7c] */
        const double t47 = (double)ldf((gp(g, esp) + 0x7c));
        /* 4845ca fsub st, st(1) */
        const double t48 = R(t47 - t41);
        /* 4845cc fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t48);
        /* 4845d0 fld dword ptr [esp + 0x20] */
        const double t49 = (double)ldf((gp(g, esp) + 0x20));
        /* 4845d4 fadd dword ptr [esp + 0x34] */
        const double t50 = R(t49 + (double)ldf((gp(g, esp) + 0x34)));
        /* 4845d8 fst qword ptr [esp + 0x20] */
        std_((gp(g, esp) + 0x20), t50);
        /* 4845dc fld dword ptr [esp + 0x88] */
        const double t51 = (double)ldf((gp(g, esp) + 0x88));
        /* 4845e3 fcom st(1) */
        const unsigned t52 = cmpcc(t51, t50);
        /* 4845e5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t52, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4845e7 test ah, 0x5 */
        /* 4845ea jp 0x484a4b */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t51; const double n1_ = t50; const double n2_ = t41; const double n3_ = t38; const double n4_ = t35; const double n5_ = t34; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_484a4b;
        }
        { const double n0_ = t51; const double n1_ = t50; const double n2_ = t41; const double n3_ = t38; const double n4_ = t35; const double n5_ = t34; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_4845f0;
        L_484a4b: COVX(0x484a4b);
        /* 484a4b fstp st(1) */
        /* 484a4d fstp st(3) */
        /* 484a4f fstp st(1) */
        /* 484a51 fstp st(0) */
        /* 484a53 fstp st(1) */
        /* 484a55 pop edi */
        const uint32_t t53 = rd32(gp(g, esp));
        esp += 4;
        edi = t53;
        /* 484a56 pop esi */
        const uint32_t t54 = rd32(gp(g, esp));
        esp += 4;
        esi = t54;
        /* 484a57 pop ebp */
        const uint32_t t55 = rd32(gp(g, esp));
        esp += 4;
        ebp = t55;
        /* 484a58 add esp, 0x74 */
        const uint32_t t56 = (uint32_t)(esp + 0x74u);
        esp = t56;
        /* 484a5b ret  */
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_4845f0: COVX(0x4845f0);
        /* 4845f0 fstp st(0) */
        /* 4845f2 fld dword ptr [esp + 0x48] */
        const double t57 = (double)ldf((gp(g, esp) + 0x48));
        /* 4845f6 fmul dword ptr [esp + 0x54] */
        const double t58 = R(t57 * (double)ldf((gp(g, esp) + 0x54)));
        /* 4845fa fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t58);
        /* 4845fe fld dword ptr [esp + 0x34] */
        const double t59 = (double)ldf((gp(g, esp) + 0x34));
        /* 484602 fld dword ptr [esp + 0x44] */
        const double t60 = (double)ldf((gp(g, esp) + 0x44));
        /* 484606 fmul dword ptr [esp + 0x50] */
        const double t61 = R(t60 * (double)ldf((gp(g, esp) + 0x50)));
        /* 48460a fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t61);
        /* 48460e fadd dword ptr [esp + 0x34] */
        const double t62 = R(t59 + (double)ldf((gp(g, esp) + 0x34)));
        /* 484612 fld dword ptr [esp + 0x4c] */
        const double t63 = (double)ldf((gp(g, esp) + 0x4c));
        /* 484616 fmul dword ptr [esp + 0x58] */
        const double t64 = R(t63 * (double)ldf((gp(g, esp) + 0x58)));
        /* 48461a fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t64);
        /* 48461e fadd dword ptr [esp + 0x34] */
        const double t65 = R(t62 + (double)ldf((gp(g, esp) + 0x34)));
        /* 484622 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t65);
        /* 484626 fld dword ptr [esp + 0x34] */
        const double t66 = (double)ldf((gp(g, esp) + 0x34));
        /* 48462a fcomp dword ptr [0x8af004] */
        const unsigned t67 = cmpcc(t66, (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 484630 fnstsw ax */
        ax_sw = X86C_FNSTSW(t67, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484632 test ah, 0x5 */
        /* 484635 jp 0x484777 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_484777;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48463b;
        L_484777: COVX(0x484777);
        /* 484777 fstp st(3) */
        /* 484779 fstp st(1) */
        /* 48477b fstp st(0) */
        /* 48477d fld dword ptr [esp + 0x3c] */
        const double t68 = (double)ldf((gp(g, esp) + 0x3c));
        /* 484781 fsub dword ptr [esp + 0x6c] */
        const double t69 = R(t68 - (double)ldf((gp(g, esp) + 0x6c)));
        /* 484785 fld st(0) */
        /* 484787 fld dword ptr [esp + 0x38] */
        const double t70 = (double)ldf((gp(g, esp) + 0x38));
        /* 48478b fsubrp st(4), st */
        const double t71 = R(t70 - x[4]);
        /* 48478d fld st(3) */
        /* 48478f fld dword ptr [esp + 0x40] */
        const double t72 = (double)ldf((gp(g, esp) + 0x40));
        /* 484793 fsub dword ptr [esp + 0x70] */
        const double t73 = R(t72 - (double)ldf((gp(g, esp) + 0x70)));
        /* 484797 fld st(0) */
        /* 484799 fld st(2) */
        /* 48479b fmulp st(3), st */
        const double t74 = R(t71 * t71);
        /* 48479d fld st(3) */
        /* 48479f fmulp st(4), st */
        const double t75 = R(t69 * t69);
        /* 4847a1 fxch st(2) */
        /* 4847a3 faddp st(3), st */
        const double t76 = R(t75 + t74);
        /* 4847a5 fld st(1) */
        /* 4847a7 fmulp st(2), st */
        const double t77 = R(t73 * t73);
        /* 4847a9 fxch st(2) */
        /* 4847ab faddp st(1), st */
        const double t78 = R(t77 + t76);
        /* 4847ad fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t78);
        /* 4847b1 fld st(2) */
        /* 4847b3 fmulp st(3), st */
        const double t79 = R(x[0] * x[0]);
        /* 4847b5 fld dword ptr [esp + 0x14] */
        const double t80 = (double)ldf((gp(g, esp) + 0x14));
        /* 4847b9 fcom st(3) */
        const unsigned t81 = cmpcc(t80, t79);
        /* 4847bb fnstsw ax */
        ax_sw = X86C_FNSTSW(t81, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4847bd test ah, 0x5 */
        /* 4847c0 jp 0x4848fa */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t80; const double n1_ = t73; const double n2_ = t69; const double n3_ = t79; const double n4_ = t71; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4848fa;
        }
        { const double n0_ = t80; const double n1_ = t73; const double n2_ = t69; const double n3_ = t79; const double n4_ = t71; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_4847c6;
        L_48463b: COVX(0x48463b);
        /* 48463b mov edi, dword ptr [esp + 0x8c] */
        edi = rd32((gp(g, esp) + 0x8c));
        /* 484642 fstp st(4) */
        /* 484644 mov edx, dword ptr [esp + 0x84] */
        edx = rd32((gp(g, esp) + 0x84));
        /* 48464b push ebx */
        const uint32_t t82 = ebx;
        esp -= 4; wr32(gp(g, esp), t82);
        /* 48464c push edi */
        const uint32_t t83 = edi;
        esp -= 4; wr32(gp(g, esp), t83);
        /* 48464d push ebp */
        const uint32_t t84 = ebp;
        esp -= 4; wr32(gp(g, esp), t84);
        /* 48464e push edx */
        const uint32_t t85 = edx;
        esp -= 4; wr32(gp(g, esp), t85);
        /* 48464f call 0x47ec50 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        CALL(sub_47ec50, 0x47ec50u, 0x484654u, 4, 4);
        /* 484654 mov eax, dword ptr [esp + 0x94] */
        eax = rd32((gp(g, esp) + 0x94));
        /* 48465b push eax */
        const uint32_t t86 = eax;
        esp -= 4; wr32(gp(g, esp), t86);
        /* 48465c mov ecx, edi */
        ecx = edi;
        /* 48465e mov eax, ebx */
        eax = ebx;
        /* 484660 mov edi, ebp */
        edi = ebp;
        /* 484662 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x484667u, 4, 4);
        /* 484667 fld dword ptr [esp + 0x4c] */
        const double t87 = (double)ldf((gp(g, esp) + 0x4c));
        /* 48466b fsubrp st(3), st */
        const double t88 = R(t87 - x[2]);
        /* 48466d or word ptr [esi + 0x4], 0x4 */
        const uint32_t t89 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x4u);
        wr16((gp(g, esi) + 0x4), t89);
        /* 484672 fxch st(2) */
        /* 484674 add esp, 0x14 */
        const uint32_t t90 = (uint32_t)(esp + 0x14u);
        esp = t90;
        /* 484677 lea eax, [esp + 0x20] */
        eax = (uint32_t)(esp + 0x20u);
        /* 48467b fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t88);
        /* 48467f fsubr dword ptr [esp + 0x3c] */
        const double t91 = R((double)ldf((gp(g, esp) + 0x3c)) - x[1]);
        /* 484683 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t91);
        /* 484687 fsubr dword ptr [esp + 0x40] */
        const double t92 = R((double)ldf((gp(g, esp) + 0x40)) - x[0]);
        /* 48468b fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t92);
        /* 48468f fsub dword ptr [esp + 0x88] */
        const double t93 = R(x[3] - (double)ldf((gp(g, esp) + 0x88)));
        /* 484696 fsub qword ptr [0x905030] */
        const double t94 = R(t93 - ldd(g + (uint32_t)(0x905030u)));
        /* 48469c fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)t94);
        /* 4846a3 call 0x77fc30 */
        CALL(nh_77fc30, 0x77fc30u, 0x4846a8u, 0, 1);
        /* 4846a8 fld dword ptr [0x8af004] */
        const double t95 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4846ae fucom st(1) */
        const unsigned t96 = cmpcc(t95, x[0]);
        /* 4846b0 fnstsw ax */
        ax_sw = X86C_FNSTSW(t96, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4846b2 fstp st(1) */
        /* 4846b4 test ah, 0x44 */
        /* 4846b7 jp 0x4846cd */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t95; x[0] = n0_; }
        goto L_4846cd;
        }
        { const double n0_ = t95; x[0] = n0_; }
        goto L_4846b9;
        L_4848fa: COVX(0x4848fa);
        /* 4848fa fstp st(0) */
        /* 4848fc fstp st(1) */
        /* 4848fe fstp st(2) */
        /* 484900 fstp st(1) */
        /* 484902 fld dword ptr [esp + 0x3c] */
        const double t97 = (double)ldf((gp(g, esp) + 0x3c));
        /* 484906 fsub dword ptr [esp + 0x78] */
        const double t98 = R(t97 - (double)ldf((gp(g, esp) + 0x78)));
        /* 48490a fld st(0) */
        /* 48490c fld dword ptr [esp + 0x38] */
        const double t99 = (double)ldf((gp(g, esp) + 0x38));
        /* 484910 fsub dword ptr [esp + 0x74] */
        const double t100 = R(t99 - (double)ldf((gp(g, esp) + 0x74)));
        /* 484914 fld st(0) */
        /* 484916 fld dword ptr [esp + 0x40] */
        const double t101 = (double)ldf((gp(g, esp) + 0x40));
        /* 48491a fsub dword ptr [esp + 0x7c] */
        const double t102 = R(t101 - (double)ldf((gp(g, esp) + 0x7c)));
        /* 48491e fld st(0) */
        /* 484920 fld st(2) */
        /* 484922 fmulp st(3), st */
        const double t103 = R(t100 * t100);
        /* 484924 fld st(4) */
        /* 484926 fmulp st(5), st */
        const double t104 = R(t98 * t98);
        /* 484928 fxch st(2) */
        /* 48492a faddp st(4), st */
        const double t105 = R(t104 + t103);
        /* 48492c fld st(1) */
        /* 48492e fmulp st(2), st */
        const double t106 = R(t102 * t102);
        /* 484930 fxch st(3) */
        /* 484932 faddp st(1), st */
        const double t107 = R(t106 + t105);
        /* 484934 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t107);
        /* 484938 fld dword ptr [esp + 0x14] */
        const double t108 = (double)ldf((gp(g, esp) + 0x14));
        /* 48493c fcom st(4) */
        const unsigned t109 = cmpcc(t108, x[3]);
        /* 48493e fnstsw ax */
        ax_sw = X86C_FNSTSW(t109, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484940 fstp st(4) */
        /* 484942 test ah, 0x5 */
        /* 484945 jp 0x484a35 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t100; const double n1_ = t102; const double n2_ = t98; const double n3_ = t108; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_484a35;
        }
        { const double n0_ = t100; const double n1_ = t102; const double n2_ = t98; const double n3_ = t108; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48494b;
        L_4847c6: COVX(0x4847c6);
        /* 4847c6 mov edi, dword ptr [esp + 0x8c] */
        edi = rd32((gp(g, esp) + 0x8c));
        /* 4847cd fstp st(3) */
        /* 4847cf mov ecx, dword ptr [esp + 0x84] */
        ecx = rd32((gp(g, esp) + 0x84));
        /* 4847d6 push ebx */
        const uint32_t t110 = ebx;
        esp -= 4; wr32(gp(g, esp), t110);
        /* 4847d7 push edi */
        const uint32_t t111 = edi;
        esp -= 4; wr32(gp(g, esp), t111);
        /* 4847d8 push ebp */
        const uint32_t t112 = ebp;
        esp -= 4; wr32(gp(g, esp), t112);
        /* 4847d9 push ecx */
        const uint32_t t113 = ecx;
        esp -= 4; wr32(gp(g, esp), t113);
        /* 4847da call 0x47ec50 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        CALL(sub_47ec50, 0x47ec50u, 0x4847dfu, 4, 4);
        /* 4847df mov edx, dword ptr [esp + 0x94] */
        edx = rd32((gp(g, esp) + 0x94));
        /* 4847e6 mov ecx, edi */
        ecx = edi;
        /* 4847e8 push edx */
        const uint32_t t114 = edx;
        esp -= 4; wr32(gp(g, esp), t114);
        /* 4847e9 mov eax, ebx */
        eax = ebx;
        /* 4847eb mov edi, ebp */
        edi = ebp;
        /* 4847ed call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x4847f2u, 4, 4);
        /* 4847f2 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 4847f6 add esp, 0x14 */
        const uint32_t t115 = (uint32_t)(esp + 0x14u);
        esp = t115;
        /* 4847f9 mov edi, ebx */
        edi = ebx;
        /* 4847fb mov ecx, esi */
        ecx = esi;
        /* 4847fd mov edx, ebp */
        edx = ebp;
        /* 4847ff call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x484804u, 4, 4);
        /* 484804 test eax, eax */
        const uint32_t t116 = (eax & eax);
        /* 484806 je 0x484a70 */
        if (t116 == 0) {
        fl_z = t116 == 0; fl_s = ((int32_t)t116 < 0);
        goto L_484a70;
        }
        fl_z = t116 == 0; fl_s = ((int32_t)t116 < 0);
        goto L_48480c;
        L_4846cd: COVX(0x4846cd);
        /* 4846cd fstp st(0) */
        /* 4846cf lea esi, [esp + 0x20] */
        esi = (uint32_t)(esp + 0x20u);
        /* 4846d3 call 0x77f3a0 */
        CALL(nh_77f3a0, 0x77f3a0u, 0x4846d8u, 0, 1);
        /* 4846d8 fstp st(0) */
        /* 4846da mov esi, dword ptr [esp + 0x18] */
        esi = rd32((gp(g, esp) + 0x18));
        goto L_4846de;
        L_4846b9: COVX(0x4846b9);
        /* 4846b9 fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)x[0]);
        /* 4846bd fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 4846c1 fld dword ptr [0xb5d144] */
        const double t117 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 4846c7 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t117);
        /* 4846cb jmp 0x4846de */
        goto L_4846de;
        L_484a35: COVX(0x484a35);
        /* 484a35 fstp st(3) */
        /* 484a37 fstp st(1) */
        /* 484a39 fstp st(1) */
        /* 484a3b fstp st(0) */
        /* 484a3d fld dword ptr [esp + 0x88] */
        const double t118 = (double)ldf((gp(g, esp) + 0x88));
        /* 484a44 pop edi */
        const uint32_t t119 = rd32(gp(g, esp));
        esp += 4;
        edi = t119;
        /* 484a45 pop esi */
        const uint32_t t120 = rd32(gp(g, esp));
        esp += 4;
        esi = t120;
        /* 484a46 pop ebp */
        const uint32_t t121 = rd32(gp(g, esp));
        esp += 4;
        ebp = t121;
        /* 484a47 add esp, 0x74 */
        const uint32_t t122 = (uint32_t)(esp + 0x74u);
        esp = t122;
        /* 484a4a ret  */
        { const double n0_ = t118; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_48494b: COVX(0x48494b);
        /* 48494b mov edi, dword ptr [esp + 0x8c] */
        edi = rd32((gp(g, esp) + 0x8c));
        /* 484952 mov eax, dword ptr [esp + 0x84] */
        eax = rd32((gp(g, esp) + 0x84));
        /* 484959 push ebx */
        const uint32_t t123 = ebx;
        esp -= 4; wr32(gp(g, esp), t123);
        /* 48495a push edi */
        const uint32_t t124 = edi;
        esp -= 4; wr32(gp(g, esp), t124);
        /* 48495b push ebp */
        const uint32_t t125 = ebp;
        esp -= 4; wr32(gp(g, esp), t125);
        /* 48495c push eax */
        const uint32_t t126 = eax;
        esp -= 4; wr32(gp(g, esp), t126);
        /* 48495d call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x484962u, 4, 4);
        /* 484962 mov ecx, dword ptr [esp + 0x94] */
        ecx = rd32((gp(g, esp) + 0x94));
        /* 484969 push ecx */
        const uint32_t t127 = ecx;
        esp -= 4; wr32(gp(g, esp), t127);
        /* 48496a mov ecx, edi */
        ecx = edi;
        /* 48496c mov eax, ebx */
        eax = ebx;
        /* 48496e mov edi, ebp */
        edi = ebp;
        /* 484970 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x484975u, 4, 4);
        /* 484975 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 484979 add esp, 0x14 */
        const uint32_t t128 = (uint32_t)(esp + 0x14u);
        esp = t128;
        /* 48497c mov edi, ebx */
        edi = ebx;
        /* 48497e mov ecx, esi */
        ecx = esi;
        /* 484980 mov edx, ebp */
        edx = ebp;
        /* 484982 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x484987u, 4, 4);
        /* 484987 test eax, eax */
        const uint32_t t129 = (eax & eax);
        /* 484989 je 0x484a35 */
        if (t129 == 0) {
        fl_z = t129 == 0; fl_s = ((int32_t)t129 < 0);
        goto L_484a35;
        }
        fl_z = t129 == 0; fl_s = ((int32_t)t129 < 0);
        goto L_48498f;
        L_484a70: COVX(0x484a70);
        /* 484a70 fstp st(2) */
        /* 484a72 pop edi */
        const uint32_t t130 = rd32(gp(g, esp));
        esp += 4;
        edi = t130;
        /* 484a73 fstp st(0) */
        /* 484a75 pop esi */
        const uint32_t t131 = rd32(gp(g, esp));
        esp += 4;
        esi = t131;
        /* 484a76 fstp st(1) */
        /* 484a78 pop ebp */
        const uint32_t t132 = rd32(gp(g, esp));
        esp += 4;
        ebp = t132;
        /* 484a79 fstp st(0) */
        /* 484a7b fld dword ptr [esp + 0x7c] */
        const double t133 = (double)ldf((gp(g, esp) + 0x7c));
        /* 484a7f add esp, 0x74 */
        const uint32_t t134 = (uint32_t)(esp + 0x74u);
        esp = t134;
        /* 484a82 ret  */
        { const double n0_ = t133; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_48480c: COVX(0x48480c);
        /* 48480c fxch st(3) */
        /* 48480e fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)x[3]);
        /* 484812 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)x[1]);
        /* 484816 fxch st(1) */
        /* 484818 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)x[0]);
        /* 48481c fld dword ptr [0x8af004] */
        const double t135 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 484822 fcom st(1) */
        const unsigned t136 = cmpcc(t135, x[2]);
        /* 484824 fnstsw ax */
        ax_sw = X86C_FNSTSW(t136, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484826 test ah, 0x5 */
        /* 484829 jp 0x48482f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t135; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_48482f;
        }
        { const double n0_ = t135; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_48482b;
        L_4846de: COVX(0x4846de);
        /* 4846de fld dword ptr [esp + 0x84] */
        const double t137 = (double)ldf((gp(g, esp) + 0x84));
        /* 4846e5 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 4846e9 fld st(0) */
        /* 4846eb mov edi, ebx */
        edi = ebx;
        /* 4846ed fmul dword ptr [esp + 0x20] */
        const double t138 = R(t137 * (double)ldf((gp(g, esp) + 0x20)));
        /* 4846f1 mov ecx, esi */
        ecx = esi;
        /* 4846f3 mov edx, ebp */
        edx = ebp;
        /* 4846f5 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t138);
        /* 4846f9 fld st(0) */
        /* 4846fb fmul dword ptr [esp + 0x24] */
        const double t139 = R(t137 * (double)ldf((gp(g, esp) + 0x24)));
        /* 4846ff fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t139);
        /* 484703 fmul dword ptr [esp + 0x28] */
        const double t140 = R(t137 * (double)ldf((gp(g, esp) + 0x28)));
        /* 484707 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t140);
        /* 48470b call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x484710u, 0, 0);
        /* 484710 fld dword ptr [esp + 0x28] */
        const double t141 = (double)ldf((gp(g, esp) + 0x28));
        /* 484714 fld dword ptr [esp + 0x24] */
        const double t142 = (double)ldf((gp(g, esp) + 0x24));
        /* 484718 fld dword ptr [esp + 0x20] */
        const double t143 = (double)ldf((gp(g, esp) + 0x20));
        /* 48471c test eax, eax */
        const uint32_t t144 = (eax & eax);
        /* 48471e je 0x48473c */
        if (t144 == 0) {
        { const double n0_ = t143; const double n1_ = t142; const double n2_ = t141; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t144 == 0; fl_s = ((int32_t)t144 < 0);
        goto L_48473c;
        }
        { const double n0_ = t143; const double n1_ = t142; const double n2_ = t141; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t144 == 0; fl_s = ((int32_t)t144 < 0);
        goto L_484720;
        L_48498f: COVX(0x48498f);
        /* 48498f fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)x[0]);
        /* 484993 fxch st(1) */
        /* 484995 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)x[2]);
        /* 484999 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)x[1]);
        /* 48499d fld dword ptr [0x8af004] */
        const double t145 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4849a3 fcom st(1) */
        const unsigned t146 = cmpcc(t145, x[3]);
        /* 4849a5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t146, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4849a7 test ah, 0x5 */
        /* 4849aa jp 0x4849b0 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t145; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_4849b0;
        }
        { const double n0_ = t145; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_4849ac;
        L_48482f: COVX(0x48482f);
        /* 48482f fstp st(1) */
        goto L_484831;
        L_48482b: COVX(0x48482b);
        /* 48482b fstp st(0) */
        /* 48482d jmp 0x484831 */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_484831;
        L_48473c: COVX(0x48473c);
        /* 48473c mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 484740 mov edi, ebp */
        edi = ebp;
        /* 484742 mov edx, ebx */
        edx = ebx;
        /* 484744 mov eax, esi */
        eax = esi;
        /* 484746 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x48474bu, 3, 3);
        /* 48474b test eax, eax */
        const uint32_t t147 = (eax & eax);
        /* 48474d je 0x484a5c */
        if (t147 == 0) {
        fl_z = t147 == 0; fl_s = ((int32_t)t147 < 0);
        goto L_484a5c;
        }
        fl_z = t147 == 0; fl_s = ((int32_t)t147 < 0);
        goto L_484753;
        L_484720: COVX(0x484720);
        /* 484720 mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 484724 fld dword ptr [eax + 0x14] */
        const double t148 = (double)ldf((gp(g, eax) + 0x14));
        /* 484727 fadd st, st(1) */
        const double t149 = R(t148 + x[0]);
        /* 484729 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t149);
        /* 48472c fld dword ptr [eax + 0x18] */
        const double t150 = (double)ldf((gp(g, eax) + 0x18));
        /* 48472f fadd st, st(2) */
        const double t151 = R(t150 + x[1]);
        /* 484731 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t151);
        /* 484734 fld dword ptr [eax + 0x1c] */
        const double t152 = (double)ldf((gp(g, eax) + 0x1c));
        /* 484737 fadd st, st(3) */
        const double t153 = R(t152 + x[2]);
        /* 484739 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t153);
        goto L_48473c;
        L_4849b0: COVX(0x4849b0);
        /* 4849b0 fstp st(1) */
        goto L_4849b2;
        L_4849ac: COVX(0x4849ac);
        /* 4849ac fstp st(0) */
        /* 4849ae jmp 0x4849b2 */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4849b2;
        L_484831: COVX(0x484831);
        /* 484831 fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)x[0]);
        /* 484838 fld dword ptr [esp + 0x84] */
        const double t154 = (double)ldf((gp(g, esp) + 0x84));
        /* 48483f call 0x8290a0 */
        { const double n0_ = t154; x[0] = n0_; }
        CALL(sub_8290a0, 0x8290a0u, 0x484844u, 1, 1);
        /* 484844 fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)x[0]);
        /* 48484b fld dword ptr [esp + 0x84] */
        const double t155 = (double)ldf((gp(g, esp) + 0x84));
        /* 484852 lea eax, [esp + 0x38] */
        eax = (uint32_t)(esp + 0x38u);
        /* 484856 fsubr qword ptr [esp + 0x20] */
        const double t156 = R(ldd((gp(g, esp) + 0x20)) - t155);
        /* 48485a fsub qword ptr [0x905030] */
        const double t157 = R(t156 - ldd(g + (uint32_t)(0x905030u)));
        /* 484860 fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)t157);
        /* 484867 call 0x77fc30 */
        CALL(nh_77fc30, 0x77fc30u, 0x48486cu, 0, 1);
        /* 48486c fld dword ptr [0x8af004] */
        const double t158 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 484872 fucom st(1) */
        const unsigned t159 = cmpcc(t158, x[0]);
        /* 484874 fnstsw ax */
        ax_sw = X86C_FNSTSW(t159, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484876 fstp st(1) */
        /* 484878 test ah, 0x44 */
        /* 48487b jp 0x484891 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t158; x[0] = n0_; }
        goto L_484891;
        }
        { const double n0_ = t158; x[0] = n0_; }
        goto L_48487d;
        L_484a5c: COVX(0x484a5c);
        /* 484a5c fstp st(2) */
        /* 484a5e fstp st(0) */
        /* 484a60 fstp st(0) */
        /* 484a62 fld dword ptr [esp + 0x88] */
        const double t160 = (double)ldf((gp(g, esp) + 0x88));
        /* 484a69 pop edi */
        const uint32_t t161 = rd32(gp(g, esp));
        esp += 4;
        edi = t161;
        /* 484a6a pop esi */
        const uint32_t t162 = rd32(gp(g, esp));
        esp += 4;
        esi = t162;
        /* 484a6b pop ebp */
        const uint32_t t163 = rd32(gp(g, esp));
        esp += 4;
        ebp = t163;
        /* 484a6c add esp, 0x74 */
        const uint32_t t164 = (uint32_t)(esp + 0x74u);
        esp = t164;
        /* 484a6f ret  */
        { const double n0_ = t160; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_484753: COVX(0x484753);
        /* 484753 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 484757 fsubr dword ptr [eax + 0x14] */
        const double t165 = R((double)ldf((gp(g, eax) + 0x14)) - x[0]);
        /* 48475a fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t165);
        /* 48475d fsubr dword ptr [eax + 0x18] */
        const double t166 = R((double)ldf((gp(g, eax) + 0x18)) - x[1]);
        /* 484760 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t166);
        /* 484763 fsubr dword ptr [eax + 0x1c] */
        const double t167 = R((double)ldf((gp(g, eax) + 0x1c)) - x[2]);
        /* 484766 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t167);
        /* 484769 fld dword ptr [esp + 0x88] */
        const double t168 = (double)ldf((gp(g, esp) + 0x88));
        /* 484770 pop edi */
        const uint32_t t169 = rd32(gp(g, esp));
        esp += 4;
        edi = t169;
        /* 484771 pop esi */
        const uint32_t t170 = rd32(gp(g, esp));
        esp += 4;
        esi = t170;
        /* 484772 pop ebp */
        const uint32_t t171 = rd32(gp(g, esp));
        esp += 4;
        ebp = t171;
        /* 484773 add esp, 0x74 */
        const uint32_t t172 = (uint32_t)(esp + 0x74u);
        esp = t172;
        /* 484776 ret  */
        { const double n0_ = t168; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_4849b2: COVX(0x4849b2);
        /* 4849b2 fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)x[0]);
        /* 4849b9 fld dword ptr [esp + 0x84] */
        const double t173 = (double)ldf((gp(g, esp) + 0x84));
        /* 4849c0 call 0x8290a0 */
        { const double n0_ = t173; x[0] = n0_; }
        CALL(sub_8290a0, 0x8290a0u, 0x4849c5u, 1, 1);
        /* 4849c5 fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)x[0]);
        /* 4849cc fld dword ptr [esp + 0x84] */
        const double t174 = (double)ldf((gp(g, esp) + 0x84));
        /* 4849d3 lea eax, [esp + 0x38] */
        eax = (uint32_t)(esp + 0x38u);
        /* 4849d7 fsubr qword ptr [esp + 0x20] */
        const double t175 = R(ldd((gp(g, esp) + 0x20)) - t174);
        /* 4849db fsub qword ptr [0x905030] */
        const double t176 = R(t175 - ldd(g + (uint32_t)(0x905030u)));
        /* 4849e1 fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)t176);
        /* 4849e8 call 0x77fc30 */
        CALL(nh_77fc30, 0x77fc30u, 0x4849edu, 0, 1);
        /* 4849ed fld dword ptr [0x8af004] */
        const double t177 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4849f3 fucom st(1) */
        const unsigned t178 = cmpcc(t177, x[0]);
        /* 4849f5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t178, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4849f7 fstp st(1) */
        /* 4849f9 test ah, 0x44 */
        /* 4849fc jp 0x484a1a */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t177; x[0] = n0_; }
        goto L_484a1a;
        }
        { const double n0_ = t177; x[0] = n0_; }
        goto L_4849fe;
        L_484891: COVX(0x484891);
        /* 484891 fstp st(0) */
        /* 484893 lea esi, [esp + 0x38] */
        esi = (uint32_t)(esp + 0x38u);
        /* 484897 call 0x77f3a0 */
        CALL(nh_77f3a0, 0x77f3a0u, 0x48489cu, 0, 1);
        /* 48489c fstp st(0) */
        /* 48489e mov esi, dword ptr [esp + 0x18] */
        esi = rd32((gp(g, esp) + 0x18));
        goto L_4848a2;
        L_48487d: COVX(0x48487d);
        /* 48487d fst dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)x[0]);
        /* 484881 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)x[0]);
        /* 484885 fld dword ptr [0xb5d144] */
        const double t179 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 48488b fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t179);
        /* 48488f jmp 0x4848a2 */
        goto L_4848a2;
        L_484a1a: COVX(0x484a1a);
        /* 484a1a fstp st(0) */
        /* 484a1c lea esi, [esp + 0x38] */
        esi = (uint32_t)(esp + 0x38u);
        /* 484a20 call 0x77f3a0 */
        CALL(nh_77f3a0, 0x77f3a0u, 0x484a25u, 0, 1);
        /* 484a25 fstp st(0) */
        /* 484a27 mov esi, dword ptr [esp + 0x18] */
        esi = rd32((gp(g, esp) + 0x18));
        /* 484a2b or word ptr [esi + 0x4], 0x8 */
        const uint32_t t180 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x8u);
        wr16((gp(g, esi) + 0x4), t180);
        /* 484a30 jmp 0x4848a7 */
        fl_z = t180 == 0; fl_s = ((int32_t)t180 < 0);
        goto L_4848a7;
        L_4849fe: COVX(0x4849fe);
        /* 4849fe or word ptr [esi + 0x4], 0x8 */
        const uint32_t t181 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x8u);
        wr16((gp(g, esi) + 0x4), t181);
        /* 484a03 fst dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)x[0]);
        /* 484a07 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)x[0]);
        /* 484a0b fld dword ptr [0xb5d144] */
        const double t182 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 484a11 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t182);
        /* 484a15 jmp 0x4848a7 */
        fl_z = t181 == 0; fl_s = ((int32_t)t181 < 0);
        goto L_4848a7;
        L_4848a2: COVX(0x4848a2);
        /* 4848a2 or word ptr [esi + 0x4], 0x2 */
        const uint32_t t183 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x2u);
        wr16((gp(g, esi) + 0x4), t183);
        fl_z = t183 == 0; fl_s = ((int32_t)t183 < 0);
        goto L_4848a7;
        L_4848a7: COVX(0x4848a7);
        /* 4848a7 fld dword ptr [esp + 0x84] */
        const double t184 = (double)ldf((gp(g, esp) + 0x84));
        /* 4848ae mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 4848b2 fld st(0) */
        /* 4848b4 fmul dword ptr [esp + 0x38] */
        const double t185 = R(t184 * (double)ldf((gp(g, esp) + 0x38)));
        /* 4848b8 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t185);
        /* 4848bc fld st(0) */
        /* 4848be fmul dword ptr [esp + 0x3c] */
        const double t186 = R(t184 * (double)ldf((gp(g, esp) + 0x3c)));
        /* 4848c2 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t186);
        /* 4848c6 fmul dword ptr [esp + 0x40] */
        const double t187 = R(t184 * (double)ldf((gp(g, esp) + 0x40)));
        /* 4848ca fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t187);
        /* 4848ce fld dword ptr [eax + 0x14] */
        const double t188 = (double)ldf((gp(g, eax) + 0x14));
        /* 4848d1 fadd dword ptr [esp + 0x38] */
        const double t189 = R(t188 + (double)ldf((gp(g, esp) + 0x38)));
        /* 4848d5 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t189);
        /* 4848d8 fld dword ptr [eax + 0x18] */
        const double t190 = (double)ldf((gp(g, eax) + 0x18));
        /* 4848db fadd dword ptr [esp + 0x3c] */
        const double t191 = R(t190 + (double)ldf((gp(g, esp) + 0x3c)));
        /* 4848df fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t191);
        /* 4848e2 fld dword ptr [eax + 0x1c] */
        const double t192 = (double)ldf((gp(g, eax) + 0x1c));
        /* 4848e5 fadd dword ptr [esp + 0x40] */
        const double t193 = R(t192 + (double)ldf((gp(g, esp) + 0x40)));
        /* 4848e9 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t193);
        /* 4848ec fld dword ptr [esp + 0x88] */
        const double t194 = (double)ldf((gp(g, esp) + 0x88));
        /* 4848f3 pop edi */
        const uint32_t t195 = rd32(gp(g, esp));
        esp += 4;
        edi = t195;
        /* 4848f4 pop esi */
        const uint32_t t196 = rd32(gp(g, esp));
        esp += 4;
        esi = t196;
        /* 4848f5 pop ebp */
        const uint32_t t197 = rd32(gp(g, esp));
        esp += 4;
        ebp = t197;
        /* 4848f6 add esp, 0x74 */
        const uint32_t t198 = (uint32_t)(esp + 0x74u);
        esp = t198;
        /* 4848f9 ret  */
        { const double n0_ = t194; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_484460_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_484460(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_484460(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x484460U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_484460(s, g, SELF, 2), body_484460(s, g, SELF, 1)); } else body_484460_pc53(s, g, SELF);
    return memory;
}
/* guest 0x484A90 (x86c) */
static inline __attribute__((always_inline)) void body_484a90(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_484a90: COVX(0x484a90);
        /* 484a90 sub esp, 0x48 */
        const uint32_t t0 = (uint32_t)(esp - 0x48u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 484a93 mov ecx, dword ptr [esp + 0x50] */
        ecx = rd32((gp(g, esp) + 0x50));
        /* 484a97 mov ecx, dword ptr [ecx + 0x34] */
        ecx = rd32((gp(g, ecx) + 0x34));
        /* 484a9a mov edx, dword ptr [ecx + 0x2c] */
        edx = rd32((gp(g, ecx) + 0x2c));
        /* 484a9d push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 484a9e mov ebx, eax */
        ebx = eax;
        /* 484aa0 fld dword ptr [ebx + 0x14] */
        const double t3 = (double)ldf((gp(g, ebx) + 0x14));
        /* 484aa3 mov eax, dword ptr [esp + 0x50] */
        eax = rd32((gp(g, esp) + 0x50));
        /* 484aa7 mov eax, dword ptr [eax + 0x34] */
        eax = rd32((gp(g, eax) + 0x34));
        /* 484aaa fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t3);
        /* 484aae fld dword ptr [ebx + 0x18] */
        const double t4 = (double)ldf((gp(g, ebx) + 0x18));
        /* 484ab1 push ebp */
        const uint32_t t5 = ebp;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 484ab2 mov ebp, dword ptr [esp + 0x5c] */
        ebp = rd32((gp(g, esp) + 0x5c));
        /* 484ab6 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t4);
        /* 484aba fld dword ptr [ebp + 0x14] */
        const double t6 = (double)ldf((gp(g, ebp) + 0x14));
        /* 484abd push esi */
        const uint32_t t7 = esi;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 484abe mov esi, dword ptr [eax + 0x2c] */
        esi = rd32((gp(g, eax) + 0x2c));
        /* 484ac1 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t6);
        /* 484ac5 fld dword ptr [ebp + 0x18] */
        const double t8 = (double)ldf((gp(g, ebp) + 0x18));
        /* 484ac8 mov dword ptr [esp + 0x14], ecx */
        wr32((gp(g, esp) + 0x14), ecx);
        /* 484acc push edi */
        const uint32_t t9 = edi;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 484acd fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t8);
        /* 484ad1 lea ecx, [esp + 0x40] */
        ecx = (uint32_t)(esp + 0x40u);
        /* 484ad5 push ecx */
        const uint32_t t10 = ecx;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 484ad6 mov edi, ebx */
        edi = ebx;
        /* 484ad8 mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 484adc mov dword ptr [esp + 0x40], esi */
        wr32((gp(g, esp) + 0x40), esi);
        /* 484ae0 mov dword ptr [esp + 0x68], edx */
        wr32((gp(g, esp) + 0x68), edx);
        /* 484ae4 call 0x47f1c0 */
        CALL(nh_47f1c0, 0x47f1c0u, 0x484ae9u, 0, 0);
        /* 484ae9 mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 484aed lea edx, [esp + 0x50] */
        edx = (uint32_t)(esp + 0x50u);
        /* 484af1 add esp, 0x4 */
        const uint32_t t11 = (uint32_t)(esp + 0x4u);
        esp = t11;
        /* 484af4 push edx */
        const uint32_t t12 = edx;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 484af5 mov edi, ebp */
        edi = ebp;
        /* 484af7 call 0x47f1c0 */
        CALL(nh_47f1c0, 0x47f1c0u, 0x484afcu, 0, 0);
        /* 484afc fld dword ptr [esp + 0x4c] */
        const double t13 = (double)ldf((gp(g, esp) + 0x4c));
        /* 484b00 fsub dword ptr [esp + 0x58] */
        const double t14 = R(t13 - (double)ldf((gp(g, esp) + 0x58)));
        /* 484b04 add esp, 0x4 */
        const uint32_t t15 = (uint32_t)(esp + 0x4u);
        esp = t15;
        /* 484b07 fld st(0) */
        /* 484b09 fld dword ptr [esp + 0x40] */
        const double t16 = (double)ldf((gp(g, esp) + 0x40));
        /* 484b0d fsub dword ptr [esp + 0x4c] */
        const double t17 = R(t16 - (double)ldf((gp(g, esp) + 0x4c)));
        /* 484b11 fld st(0) */
        /* 484b13 fmul st(0), st */
        const double t18 = R(t17 * t17);
        /* 484b15 fld st(2) */
        /* 484b17 fmulp st(3), st */
        const double t19 = R(t14 * t14);
        /* 484b19 faddp st(2), st */
        const double t20 = R(t19 + t18);
        /* 484b1b fxch st(1) */
        /* 484b1d fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t20);
        /* 484b21 fld dword ptr [esp + 0x44] */
        const double t21 = (double)ldf((gp(g, esp) + 0x44));
        /* 484b25 fld st(0) */
        /* 484b27 fld dword ptr [esp + 0x14] */
        const double t22 = (double)ldf((gp(g, esp) + 0x14));
        /* 484b2b fld st(0) */
        /* 484b2d faddp st(2), st */
        const double t23 = R(t21 + t22);
        /* 484b2f fxch st(1) */
        /* 484b31 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t23);
        /* 484b35 fsubp st(1), st */
        const double t24 = R(t21 - t22);
        /* 484b37 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t24);
        /* 484b3b fld dword ptr [esp + 0x50] */
        const double t25 = (double)ldf((gp(g, esp) + 0x50));
        /* 484b3f fld st(0) */
        /* 484b41 fld dword ptr [esp + 0x20] */
        const double t26 = (double)ldf((gp(g, esp) + 0x20));
        /* 484b45 fld st(0) */
        /* 484b47 faddp st(2), st */
        const double t27 = R(t25 + t26);
        /* 484b49 fxch st(1) */
        /* 484b4b fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t27);
        /* 484b4f fsubp st(1), st */
        const double t28 = R(t25 - t26);
        /* 484b51 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t28);
        /* 484b55 fld dword ptr [esp + 0x24] */
        const double t29 = (double)ldf((gp(g, esp) + 0x24));
        /* 484b59 fadd dword ptr [esp + 0x28] */
        const double t30 = R(t29 + (double)ldf((gp(g, esp) + 0x28)));
        /* 484b5d fst qword ptr [esp + 0x28] */
        std_((gp(g, esp) + 0x28), t30);
        /* 484b61 fld dword ptr [esp + 0x1c] */
        const double t31 = (double)ldf((gp(g, esp) + 0x1c));
        /* 484b65 fld st(1) */
        /* 484b67 fmulp st(2), st */
        const double t32 = R(t30 * t30);
        /* 484b69 fcompp  */
        const unsigned t33 = cmpcc(t31, t32);
        /* 484b6b fnstsw ax */
        ax_sw = X86C_FNSTSW(t33, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484b6d test ah, 0x5 */
        /* 484b70 jp 0x484ec6 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t17; const double n1_ = t14; x[0] = n0_; x[1] = n1_; }
        goto L_484ec6;
        }
        { const double n0_ = t17; const double n1_ = t14; x[0] = n0_; x[1] = n1_; }
        goto L_484b76;
        L_484ec6: COVX(0x484ec6);
        /* 484ec6 fstp st(1) */
        goto L_484ec8;
        L_484b76: COVX(0x484b76);
        /* 484b76 fld dword ptr [esp + 0x34] */
        const double t34 = (double)ldf((gp(g, esp) + 0x34));
        /* 484b7a fld dword ptr [esp + 0x20] */
        const double t35 = (double)ldf((gp(g, esp) + 0x20));
        /* 484b7e fcom st(1) */
        const unsigned t36 = cmpcc(t35, t34);
        /* 484b80 fnstsw ax */
        ax_sw = X86C_FNSTSW(t36, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484b82 fld dword ptr [esp + 0x38] */
        const double t37 = (double)ldf((gp(g, esp) + 0x38));
        /* 484b86 fld qword ptr [0x9050c0] */
        const double t38 = ldd(g + (uint32_t)(0x9050c0u));
        /* 484b8c test ah, 0x41 */
        /* 484b8f jne 0x484c70 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t38; const double n1_ = t37; const double n2_ = t35; const double n3_ = t34; const double n4_ = x[0]; const double n5_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_484c70;
        }
        { const double n0_ = t38; const double n1_ = t37; const double n2_ = t35; const double n3_ = t34; const double n4_ = x[0]; const double n5_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_484b95;
        L_484ec8: COVX(0x484ec8);
        /* 484ec8 pop edi */
        const uint32_t t39 = rd32(gp(g, esp));
        esp += 4;
        edi = t39;
        /* 484ec9 fstp st(0) */
        /* 484ecb fld1  */
        /* 484ecd pop esi */
        const uint32_t t40 = rd32(gp(g, esp));
        esp += 4;
        esi = t40;
        /* 484ece pop ebp */
        const uint32_t t41 = rd32(gp(g, esp));
        esp += 4;
        ebp = t41;
        /* 484ecf pop ebx */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        ebx = t42;
        /* 484ed0 add esp, 0x48 */
        const uint32_t t43 = (uint32_t)(esp + 0x48u);
        esp = t43;
        /* 484ed3 ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_484c70: COVX(0x484c70);
        /* 484c70 fld dword ptr [esp + 0x14] */
        const double t44 = (double)ldf((gp(g, esp) + 0x14));
        /* 484c74 fcomp st(2) */
        const unsigned t45 = cmpcc(t44, x[1]);
        /* 484c76 fnstsw ax */
        ax_sw = X86C_FNSTSW(t45, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484c78 test ah, 0x41 */
        /* 484c7b jne 0x484d2e */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_484d2e;
        }
        goto L_484c81;
        L_484b95: COVX(0x484b95);
        /* 484b95 fld st(1) */
        /* 484b97 fmul qword ptr [0x9050c8] */
        const double t46 = R(x[1] * ldd(g + (uint32_t)(0x9050c8u)));
        /* 484b9d fld st(3) */
        /* 484b9f fmul st, st(2) */
        const double t47 = R(x[2] * x[0]);
        /* 484ba1 faddp st(1), st */
        const double t48 = R(t46 + t47);
        /* 484ba3 fcomp st(4) */
        const unsigned t49 = cmpcc(t48, x[3]);
        /* 484ba5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t49, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484ba7 test ah, 0x5 */
        /* 484baa jp 0x484c70 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_484c70;
        }
        goto L_484bb0;
        L_484d2e: COVX(0x484d2e);
        /* 484d2e fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_484d30;
        L_484c81: COVX(0x484c81);
        /* 484c81 fld st(3) */
        /* 484c83 fmul qword ptr [0x9050c8] */
        const double t50 = R(x[3] * ldd(g + (uint32_t)(0x9050c8u)));
        /* 484c89 fld dword ptr [esp + 0x14] */
        const double t51 = (double)ldf((gp(g, esp) + 0x14));
        /* 484c8d fmulp st(2), st */
        const double t52 = R(x[0] * t51);
        /* 484c8f faddp st(1), st */
        const double t53 = R(t52 + t50);
        /* 484c91 fcomp st(1) */
        const unsigned t54 = cmpcc(t53, x[1]);
        /* 484c93 fnstsw ax */
        ax_sw = X86C_FNSTSW(t54, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484c95 test ah, 0x5 */
        /* 484c98 jp 0x484d30 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_484d30;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_484c9e;
        L_484bb0: COVX(0x484bb0);
        /* 484bb0 mov edi, dword ptr [esp + 0x60] */
        edi = rd32((gp(g, esp) + 0x60));
        /* 484bb4 fstp st(1) */
        /* 484bb6 mov eax, dword ptr [esp + 0x5c] */
        eax = rd32((gp(g, esp) + 0x5c));
        /* 484bba fstp st(4) */
        /* 484bbc push ebp */
        const uint32_t t55 = ebp;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 484bbd fstp st(2) */
        /* 484bbf push edi */
        const uint32_t t56 = edi;
        esp -= 4; wr32(gp(g, esp), t56);
        /* 484bc0 fstp st(2) */
        /* 484bc2 push ebx */
        const uint32_t t57 = ebx;
        esp -= 4; wr32(gp(g, esp), t57);
        /* 484bc3 push eax */
        const uint32_t t58 = eax;
        esp -= 4; wr32(gp(g, esp), t58);
        /* 484bc4 call 0x47ec50 */
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        CALL(sub_47ec50, 0x47ec50u, 0x484bc9u, 2, 2);
        /* 484bc9 mov ecx, dword ptr [esp + 0x6c] */
        ecx = rd32((gp(g, esp) + 0x6c));
        /* 484bcd mov eax, dword ptr [esp + 0x74] */
        eax = rd32((gp(g, esp) + 0x74));
        /* 484bd1 or word ptr [esi + 0x4], 0x8 */
        const uint32_t t59 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x8u);
        wr16((gp(g, esi) + 0x4), t59);
        /* 484bd6 or word ptr [eax + 0x4], 0x2 */
        const uint32_t t60 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x2u);
        wr16((gp(g, eax) + 0x4), t60);
        /* 484bdb push ecx */
        const uint32_t t61 = ecx;
        esp -= 4; wr32(gp(g, esp), t61);
        /* 484bdc mov ecx, edi */
        ecx = edi;
        /* 484bde mov eax, ebp */
        eax = ebp;
        /* 484be0 mov edi, ebx */
        edi = ebx;
        /* 484be2 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x484be7u, 2, 2);
        /* 484be7 mov ecx, dword ptr [esp + 0x78] */
        ecx = rd32((gp(g, esp) + 0x78));
        /* 484beb add esp, 0x14 */
        const uint32_t t62 = (uint32_t)(esp + 0x14u);
        esp = t62;
        /* 484bee mov edi, ebp */
        edi = ebp;
        /* 484bf0 mov edx, ebx */
        edx = ebx;
        /* 484bf2 mov eax, esi */
        eax = esi;
        /* 484bf4 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x484bf9u, 2, 2);
        /* 484bf9 test eax, eax */
        const uint32_t t63 = (eax & eax);
        /* 484bfb je 0x484c51 */
        if (t63 == 0) {
        fl_z = t63 == 0; fl_s = ((int32_t)t63 < 0);
        goto L_484c51;
        }
        fl_z = t63 == 0; fl_s = ((int32_t)t63 < 0);
        goto L_484bfd;
        L_484d30: COVX(0x484d30);
        /* 484d30 fxch st(2) */
        /* 484d32 fcompp  */
        const unsigned t64 = cmpcc(x[2], x[1]);
        /* 484d34 fnstsw ax */
        ax_sw = X86C_FNSTSW(t64, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484d36 test ah, 0x5 */
        /* 484d39 jp 0x484ec4 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n1_ = x[3]; const double n2_ = x[4]; x[1] = n1_; x[2] = n2_; }
        goto L_484ec4;
        }
        { const double n1_ = x[3]; const double n2_ = x[4]; x[1] = n1_; x[2] = n2_; }
        goto L_484d3f;
        L_484c9e: COVX(0x484c9e);
        /* 484c9e mov edi, dword ptr [esp + 0x60] */
        edi = rd32((gp(g, esp) + 0x60));
        /* 484ca2 fstp st(2) */
        /* 484ca4 mov edx, dword ptr [esp + 0x5c] */
        edx = rd32((gp(g, esp) + 0x5c));
        /* 484ca8 fstp st(3) */
        /* 484caa push ebp */
        const uint32_t t65 = ebp;
        esp -= 4; wr32(gp(g, esp), t65);
        /* 484cab fstp st(1) */
        /* 484cad push edi */
        const uint32_t t66 = edi;
        esp -= 4; wr32(gp(g, esp), t66);
        /* 484cae fstp st(1) */
        /* 484cb0 push ebx */
        const uint32_t t67 = ebx;
        esp -= 4; wr32(gp(g, esp), t67);
        /* 484cb1 push edx */
        const uint32_t t68 = edx;
        esp -= 4; wr32(gp(g, esp), t68);
        /* 484cb2 call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x484cb7u, 1, 1);
        /* 484cb7 mov eax, dword ptr [esp + 0x74] */
        eax = rd32((gp(g, esp) + 0x74));
        /* 484cbb or word ptr [esi + 0x4], 0x2 */
        const uint32_t t69 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x2u);
        wr16((gp(g, esi) + 0x4), t69);
        /* 484cc0 or word ptr [eax + 0x4], 0x8 */
        const uint32_t t70 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x8u);
        wr16((gp(g, eax) + 0x4), t70);
        /* 484cc5 mov eax, dword ptr [esp + 0x6c] */
        eax = rd32((gp(g, esp) + 0x6c));
        /* 484cc9 push eax */
        const uint32_t t71 = eax;
        esp -= 4; wr32(gp(g, esp), t71);
        /* 484cca mov ecx, edi */
        ecx = edi;
        /* 484ccc mov eax, ebp */
        eax = ebp;
        /* 484cce mov edi, ebx */
        edi = ebx;
        /* 484cd0 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x484cd5u, 1, 1);
        /* 484cd5 mov eax, dword ptr [esp + 0x78] */
        eax = rd32((gp(g, esp) + 0x78));
        /* 484cd9 add esp, 0x14 */
        const uint32_t t72 = (uint32_t)(esp + 0x14u);
        esp = t72;
        /* 484cdc mov ecx, esi */
        ecx = esi;
        /* 484cde mov edx, ebp */
        edx = ebp;
        /* 484ce0 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x484ce5u, 1, 1);
        /* 484ce5 test eax, eax */
        const uint32_t t73 = (eax & eax);
        /* 484ce7 je 0x484ec8 */
        if (t73 == 0) {
        fl_z = t73 == 0; fl_s = ((int32_t)t73 < 0);
        goto L_484ec8;
        }
        fl_z = t73 == 0; fl_s = ((int32_t)t73 < 0);
        goto L_484ced;
        L_484c51: COVX(0x484c51);
        /* 484c51 mov eax, dword ptr [esp + 0x60] */
        eax = rd32((gp(g, esp) + 0x60));
        /* 484c55 fstp st(1) */
        /* 484c57 push ebx */
        const uint32_t t74 = ebx;
        esp -= 4; wr32(gp(g, esp), t74);
        /* 484c58 fstp st(0) */
        /* 484c5a mov ebx, dword ptr [esp + 0x60] */
        ebx = rd32((gp(g, esp) + 0x60));
        /* 484c5e call 0x47ed60 */
        CALL(sub_47ed60, 0x47ed60u, 0x484c63u, 0, 0);
        /* 484c63 fld1  */
        /* 484c65 add esp, 0x4 */
        const uint32_t t75 = (uint32_t)(esp + 0x4u);
        esp = t75;
        /* 484c68 pop edi */
        const uint32_t t76 = rd32(gp(g, esp));
        esp += 4;
        edi = t76;
        /* 484c69 pop esi */
        const uint32_t t77 = rd32(gp(g, esp));
        esp += 4;
        esi = t77;
        /* 484c6a pop ebp */
        const uint32_t t78 = rd32(gp(g, esp));
        esp += 4;
        ebp = t78;
        /* 484c6b pop ebx */
        const uint32_t t79 = rd32(gp(g, esp));
        esp += 4;
        ebx = t79;
        /* 484c6c add esp, 0x48 */
        const uint32_t t80 = (uint32_t)(esp + 0x48u);
        esp = t80;
        /* 484c6f ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_484bfd: COVX(0x484bfd);
        /* 484bfd cmp word ptr [esi], 0x0 */
        const uint32_t t81 = rd16z(gp(g, esi));
        const uint32_t t82 = 0x0u;
        /* 484c01 jne 0x484c1b */
        if ((uint16_t)t81 != (uint16_t)t82) {
        fl_z = (uint16_t)t81 == (uint16_t)t82; fl_s = ((int16_t)(uint16_t)(t81 - t82) < 0);
        goto L_484c1b;
        }
        fl_z = (uint16_t)t81 == (uint16_t)t82; fl_s = ((int16_t)(uint16_t)(t81 - t82) < 0);
        goto L_484c03;
        L_484ec4: COVX(0x484ec4);
        /* 484ec4 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_484ec6;
        L_484d3f: COVX(0x484d3f);
        /* 484d3f fld dword ptr [esp + 0x14] */
        const double t83 = (double)ldf((gp(g, esp) + 0x14));
        /* 484d43 fcompp  */
        const unsigned t84 = cmpcc(t83, x[0]);
        /* 484d45 fnstsw ax */
        ax_sw = X86C_FNSTSW(t84, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484d47 test ah, 0x41 */
        /* 484d4a jne 0x484ec6 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_484ec6;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_484d50;
        L_484ced: COVX(0x484ced);
        /* 484ced cmp word ptr [esi], 0x0 */
        const uint32_t t85 = rd16z(gp(g, esi));
        const uint32_t t86 = 0x0u;
        /* 484cf1 jne 0x484d09 */
        if ((uint16_t)t85 != (uint16_t)t86) {
        fl_z = (uint16_t)t85 == (uint16_t)t86; fl_s = ((int16_t)(uint16_t)(t85 - t86) < 0);
        goto L_484d09;
        }
        fl_z = (uint16_t)t85 == (uint16_t)t86; fl_s = ((int16_t)(uint16_t)(t85 - t86) < 0);
        goto L_484cf3;
        L_484c1b: COVX(0x484c1b);
        /* 484c1b mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        goto L_484c1f;
        L_484c03: COVX(0x484c03);
        /* 484c03 mov eax, dword ptr [esp + 0x5c] */
        eax = rd32((gp(g, esp) + 0x5c));
        /* 484c07 call 0x4866c0 */
        CALL(sub_4866c0, 0x4866c0u, 0x484c0cu, 2, 2);
        /* 484c0c test eax, eax */
        const uint32_t t87 = (eax & eax);
        /* 484c0e mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 484c12 je 0x484c1f */
        if (t87 == 0) {
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_484c1f;
        }
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_484c14;
        L_484d50: COVX(0x484d50);
        /* 484d50 mov edi, dword ptr [esp + 0x60] */
        edi = rd32((gp(g, esp) + 0x60));
        /* 484d54 mov ecx, dword ptr [esp + 0x5c] */
        ecx = rd32((gp(g, esp) + 0x5c));
        /* 484d58 push ebp */
        const uint32_t t88 = ebp;
        esp -= 4; wr32(gp(g, esp), t88);
        /* 484d59 push edi */
        const uint32_t t89 = edi;
        esp -= 4; wr32(gp(g, esp), t89);
        /* 484d5a push ebx */
        const uint32_t t90 = ebx;
        esp -= 4; wr32(gp(g, esp), t90);
        /* 484d5b push ecx */
        const uint32_t t91 = ecx;
        esp -= 4; wr32(gp(g, esp), t91);
        /* 484d5c call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x484d61u, 2, 2);
        /* 484d61 mov edx, dword ptr [esp + 0x6c] */
        edx = rd32((gp(g, esp) + 0x6c));
        /* 484d65 mov ecx, edi */
        ecx = edi;
        /* 484d67 push edx */
        const uint32_t t92 = edx;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 484d68 mov eax, ebp */
        eax = ebp;
        /* 484d6a mov edi, ebx */
        edi = ebx;
        /* 484d6c call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x484d71u, 2, 2);
        /* 484d71 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)x[0]);
        /* 484d75 fld dword ptr [0x8af004] */
        const double t93 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 484d7b add esp, 0x14 */
        const uint32_t t94 = (uint32_t)(esp + 0x14u);
        esp = t94;
        /* 484d7e fst dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t93);
        /* 484d82 fxch st(1) */
        /* 484d84 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)x[1]);
        /* 484d88 fld dword ptr [esp + 0x1c] */
        const double t95 = (double)ldf((gp(g, esp) + 0x1c));
        /* 484d8c fcom st(1) */
        const unsigned t96 = cmpcc(t95, t93);
        /* 484d8e fnstsw ax */
        ax_sw = X86C_FNSTSW(t96, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484d90 test ah, 0x41 */
        /* 484d93 jne 0x484d99 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t95; const double n1_ = t93; x[0] = n0_; x[1] = n1_; }
        goto L_484d99;
        }
        { const double n0_ = t95; const double n1_ = t93; x[0] = n0_; x[1] = n1_; }
        goto L_484d95;
        L_484d09: COVX(0x484d09);
        /* 484d09 fld dword ptr [esp + 0x14] */
        const double t97 = (double)ldf((gp(g, esp) + 0x14));
        /* 484d0d mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 484d11 fadd qword ptr [0x9060b0] */
        const double t98 = R(t97 + ldd(g + (uint32_t)(0x9060b0u)));
        /* 484d17 or word ptr [eax + 0x4], 0x20 */
        const uint32_t t99 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x20u);
        wr16((gp(g, eax) + 0x4), t99);
        /* 484d1c fsubrp st(1), st */
        const double t100 = R(t98 - x[0]);
        /* 484d1e fadd dword ptr [eax + 0x18] */
        const double t101 = R(t100 + (double)ldf((gp(g, eax) + 0x18)));
        /* 484d21 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t101);
        /* 484d24 fld1  */
        /* 484d26 pop edi */
        const uint32_t t102 = rd32(gp(g, esp));
        esp += 4;
        edi = t102;
        /* 484d27 pop esi */
        const uint32_t t103 = rd32(gp(g, esp));
        esp += 4;
        esi = t103;
        /* 484d28 pop ebp */
        const uint32_t t104 = rd32(gp(g, esp));
        esp += 4;
        ebp = t104;
        /* 484d29 pop ebx */
        const uint32_t t105 = rd32(gp(g, esp));
        esp += 4;
        ebx = t105;
        /* 484d2a add esp, 0x48 */
        const uint32_t t106 = (uint32_t)(esp + 0x48u);
        esp = t106;
        /* 484d2d ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_484cf3: COVX(0x484cf3);
        /* 484cf3 mov eax, dword ptr [esp + 0x5c] */
        eax = rd32((gp(g, esp) + 0x5c));
        /* 484cf7 call 0x4866c0 */
        CALL(sub_4866c0, 0x4866c0u, 0x484cfcu, 1, 1);
        /* 484cfc test eax, eax */
        const uint32_t t107 = (eax & eax);
        /* 484cfe je 0x484d09 */
        if (t107 == 0) {
        fl_z = t107 == 0; fl_s = ((int32_t)t107 < 0);
        goto L_484d09;
        }
        fl_z = t107 == 0; fl_s = ((int32_t)t107 < 0);
        goto L_484d00;
        L_484c1f: COVX(0x484c1f);
        /* 484c1f fsub qword ptr [0x9060b0] */
        const double t108 = R(x[0] - ldd(g + (uint32_t)(0x9060b0u)));
        /* 484c25 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 484c29 or word ptr [ecx + 0x4], 0x10 */
        const uint32_t t109 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x10u);
        wr16((gp(g, ecx) + 0x4), t109);
        /* 484c2e push ebx */
        const uint32_t t110 = ebx;
        esp -= 4; wr32(gp(g, esp), t110);
        /* 484c2f mov ebx, dword ptr [esp + 0x60] */
        ebx = rd32((gp(g, esp) + 0x60));
        /* 484c33 fsubrp st(1), st */
        const double t111 = R(t108 - x[1]);
        /* 484c35 fadd dword ptr [eax + 0x18] */
        const double t112 = R(t111 + (double)ldf((gp(g, eax) + 0x18)));
        /* 484c38 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t112);
        /* 484c3b mov eax, dword ptr [esp + 0x64] */
        eax = rd32((gp(g, esp) + 0x64));
        /* 484c3f call 0x47ed60 */
        CALL(sub_47ed60, 0x47ed60u, 0x484c44u, 0, 0);
        /* 484c44 fld1  */
        /* 484c46 add esp, 0x4 */
        const uint32_t t113 = (uint32_t)(esp + 0x4u);
        esp = t113;
        /* 484c49 pop edi */
        const uint32_t t114 = rd32(gp(g, esp));
        esp += 4;
        edi = t114;
        /* 484c4a pop esi */
        const uint32_t t115 = rd32(gp(g, esp));
        esp += 4;
        esi = t115;
        /* 484c4b pop ebp */
        const uint32_t t116 = rd32(gp(g, esp));
        esp += 4;
        ebp = t116;
        /* 484c4c pop ebx */
        const uint32_t t117 = rd32(gp(g, esp));
        esp += 4;
        ebx = t117;
        /* 484c4d add esp, 0x48 */
        const uint32_t t118 = (uint32_t)(esp + 0x48u);
        esp = t118;
        /* 484c50 ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_484c14: COVX(0x484c14);
        /* 484c14 or word ptr [eax + 0x4], 0x20 */
        const uint32_t t119 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x20u);
        wr16((gp(g, eax) + 0x4), t119);
        /* 484c19 jmp 0x484c1f */
        fl_z = t119 == 0; fl_s = ((int32_t)t119 < 0);
        goto L_484c1f;
        L_484d99: COVX(0x484d99);
        /* 484d99 fstp st(0) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_484d9b;
        L_484d95: COVX(0x484d95);
        /* 484d95 fstp st(1) */
        /* 484d97 jmp 0x484d9b */
        goto L_484d9b;
        L_484d00: COVX(0x484d00);
        /* 484d00 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 484d04 or word ptr [eax + 0x4], 0x10 */
        const uint32_t t120 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x10u);
        wr16((gp(g, eax) + 0x4), t120);
        fl_z = t120 == 0; fl_s = ((int32_t)t120 < 0);
        goto L_484d09;
        L_484d9b: COVX(0x484d9b);
        /* 484d9b fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)x[0]);
        /* 484d9f fld dword ptr [esp + 0x5c] */
        const double t121 = (double)ldf((gp(g, esp) + 0x5c));
        /* 484da3 call 0x8290a0 */
        { const double n0_ = t121; x[0] = n0_; }
        CALL(sub_8290a0, 0x8290a0u, 0x484da8u, 1, 1);
        /* 484da8 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)x[0]);
        /* 484dac fld dword ptr [esp + 0x5c] */
        const double t122 = (double)ldf((gp(g, esp) + 0x5c));
        /* 484db0 lea eax, [esp + 0x40] */
        eax = (uint32_t)(esp + 0x40u);
        /* 484db4 fsubr qword ptr [esp + 0x28] */
        const double t123 = R(ldd((gp(g, esp) + 0x28)) - t122);
        /* 484db8 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t123);
        /* 484dbc call 0x77fc30 */
        CALL(nh_77fc30, 0x77fc30u, 0x484dc1u, 0, 1);
        /* 484dc1 fld dword ptr [0x8af004] */
        const double t124 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 484dc7 fucom st(1) */
        const unsigned t125 = cmpcc(t124, x[0]);
        /* 484dc9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t125, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484dcb fstp st(1) */
        /* 484dcd test ah, 0x44 */
        /* 484dd0 jp 0x484de6 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t124; x[0] = n0_; }
        goto L_484de6;
        }
        { const double n0_ = t124; x[0] = n0_; }
        goto L_484dd2;
        L_484de6: COVX(0x484de6);
        /* 484de6 fstp st(0) */
        /* 484de8 lea esi, [esp + 0x40] */
        esi = (uint32_t)(esp + 0x40u);
        /* 484dec call 0x77f3a0 */
        CALL(nh_77f3a0, 0x77f3a0u, 0x484df1u, 0, 1);
        /* 484df1 fstp st(0) */
        /* 484df3 mov esi, dword ptr [esp + 0x3c] */
        esi = rd32((gp(g, esp) + 0x3c));
        goto L_484df7;
        L_484dd2: COVX(0x484dd2);
        /* 484dd2 fst dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)x[0]);
        /* 484dd6 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)x[0]);
        /* 484dda fld dword ptr [0xb5d144] */
        const double t126 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 484de0 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t126);
        /* 484de4 jmp 0x484df7 */
        goto L_484df7;
        L_484df7: COVX(0x484df7);
        /* 484df7 fld dword ptr [esp + 0x5c] */
        const double t127 = (double)ldf((gp(g, esp) + 0x5c));
        /* 484dfb mov ecx, dword ptr [esp + 0x64] */
        ecx = rd32((gp(g, esp) + 0x64));
        /* 484dff fmul qword ptr [0x905398] */
        const double t128 = R(t127 * ldd(g + (uint32_t)(0x905398u)));
        /* 484e05 mov eax, 0x4 */
        eax = 0x4u;
        /* 484e0a or word ptr [esi + 0x4], ax */
        const uint32_t t129 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | (eax & 0xFFFFu));
        wr16((gp(g, esi) + 0x4), t129);
        /* 484e0e or word ptr [ecx + 0x4], ax */
        const uint32_t t130 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | (eax & 0xFFFFu));
        wr16((gp(g, ecx) + 0x4), t130);
        /* 484e12 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t128);
        /* 484e16 mov edi, ebp */
        edi = ebp;
        /* 484e18 fld dword ptr [esp + 0x40] */
        const double t131 = (double)ldf((gp(g, esp) + 0x40));
        /* 484e1c mov edx, ebx */
        edx = ebx;
        /* 484e1e fst dword ptr [esi + 0x90] */
        stf((gp(g, esi) + 0x90), (float)t131);
        /* 484e24 mov eax, esi */
        eax = esi;
        /* 484e26 fld dword ptr [esp + 0x48] */
        const double t132 = (double)ldf((gp(g, esp) + 0x48));
        /* 484e2a fst dword ptr [esi + 0x98] */
        stf((gp(g, esi) + 0x98), (float)t132);
        /* 484e30 call 0x47eb30 */
        { const double n0_ = t132; const double n1_ = t131; x[0] = n0_; x[1] = n1_; }
        CALL(sub_47eb30, 0x47eb30u, 0x484e35u, 2, 2);
        /* 484e35 fld dword ptr [esp + 0x44] */
        const double t133 = (double)ldf((gp(g, esp) + 0x44));
        /* 484e39 test eax, eax */
        const uint32_t t134 = (eax & eax);
        /* 484e3b je 0x484e79 */
        if (t134 == 0) {
        { const double n0_ = t133; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t134 == 0; fl_s = ((int32_t)t134 < 0);
        goto L_484e79;
        }
        { const double n0_ = t133; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t134 == 0; fl_s = ((int32_t)t134 < 0);
        goto L_484e3d;
        L_484e79: COVX(0x484e79);
        /* 484e79 mov eax, dword ptr [esp + 0x64] */
        eax = rd32((gp(g, esp) + 0x64));
        /* 484e7d mov edi, ebx */
        edi = ebx;
        /* 484e7f mov ecx, esi */
        ecx = esi;
        /* 484e81 mov edx, ebp */
        edx = ebp;
        /* 484e83 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x484e88u, 3, 3);
        /* 484e88 test eax, eax */
        const uint32_t t135 = (eax & eax);
        /* 484e8a je 0x484eb4 */
        if (t135 == 0) {
        fl_z = t135 == 0; fl_s = ((int32_t)t135 < 0);
        goto L_484eb4;
        }
        fl_z = t135 == 0; fl_s = ((int32_t)t135 < 0);
        goto L_484e8c;
        L_484e3d: COVX(0x484e3d);
        /* 484e3d fld dword ptr [esp + 0x5c] */
        const double t136 = (double)ldf((gp(g, esp) + 0x5c));
        /* 484e41 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 484e45 fld st(0) */
        /* 484e47 fmul st, st(4) */
        const double t137 = R(t136 * x[2]);
        /* 484e49 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t137);
        /* 484e4d fld dword ptr [esp + 0x5c] */
        const double t138 = (double)ldf((gp(g, esp) + 0x5c));
        /* 484e51 fadd dword ptr [eax + 0x14] */
        const double t139 = R(t138 + (double)ldf((gp(g, eax) + 0x14)));
        /* 484e54 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t139);
        /* 484e57 fld st(0) */
        /* 484e59 fmul st, st(2) */
        const double t140 = R(t136 * x[0]);
        /* 484e5b fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t140);
        /* 484e5f fld dword ptr [esp + 0x5c] */
        const double t141 = (double)ldf((gp(g, esp) + 0x5c));
        /* 484e63 fadd dword ptr [eax + 0x18] */
        const double t142 = R(t141 + (double)ldf((gp(g, eax) + 0x18)));
        /* 484e66 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t142);
        /* 484e69 fmul st, st(2) */
        const double t143 = R(t136 * x[1]);
        /* 484e6b fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t143);
        /* 484e6f fld dword ptr [esp + 0x5c] */
        const double t144 = (double)ldf((gp(g, esp) + 0x5c));
        /* 484e73 fadd dword ptr [eax + 0x1c] */
        const double t145 = R(t144 + (double)ldf((gp(g, eax) + 0x1c)));
        /* 484e76 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t145);
        goto L_484e79;
        L_484eb4: COVX(0x484eb4);
        /* 484eb4 fstp st(2) */
        /* 484eb6 fstp st(0) */
        /* 484eb8 fstp st(0) */
        /* 484eba fld1  */
        /* 484ebc pop edi */
        const uint32_t t146 = rd32(gp(g, esp));
        esp += 4;
        edi = t146;
        /* 484ebd pop esi */
        const uint32_t t147 = rd32(gp(g, esp));
        esp += 4;
        esi = t147;
        /* 484ebe pop ebp */
        const uint32_t t148 = rd32(gp(g, esp));
        esp += 4;
        ebp = t148;
        /* 484ebf pop ebx */
        const uint32_t t149 = rd32(gp(g, esp));
        esp += 4;
        ebx = t149;
        /* 484ec0 add esp, 0x48 */
        const uint32_t t150 = (uint32_t)(esp + 0x48u);
        esp = t150;
        /* 484ec3 ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_484e8c: COVX(0x484e8c);
        /* 484e8c mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 484e90 fld dword ptr [eax + 0x14] */
        const double t151 = (double)ldf((gp(g, eax) + 0x14));
        /* 484e93 fsubrp st(3), st */
        const double t152 = R(t151 - x[2]);
        /* 484e95 fxch st(2) */
        /* 484e97 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t152);
        /* 484e9a fld dword ptr [eax + 0x18] */
        const double t153 = (double)ldf((gp(g, eax) + 0x18));
        /* 484e9d fsubrp st(2), st */
        const double t154 = R(t153 - x[0]);
        /* 484e9f fxch st(1) */
        /* 484ea1 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t154);
        /* 484ea4 fsubr dword ptr [eax + 0x1c] */
        const double t155 = R((double)ldf((gp(g, eax) + 0x1c)) - x[1]);
        /* 484ea7 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t155);
        /* 484eaa fld1  */
        /* 484eac pop edi */
        const uint32_t t156 = rd32(gp(g, esp));
        esp += 4;
        edi = t156;
        /* 484ead pop esi */
        const uint32_t t157 = rd32(gp(g, esp));
        esp += 4;
        esi = t157;
        /* 484eae pop ebp */
        const uint32_t t158 = rd32(gp(g, esp));
        esp += 4;
        ebp = t158;
        /* 484eaf pop ebx */
        const uint32_t t159 = rd32(gp(g, esp));
        esp += 4;
        ebx = t159;
        /* 484eb0 add esp, 0x48 */
        const uint32_t t160 = (uint32_t)(esp + 0x48u);
        esp = t160;
        /* 484eb3 ret  */
        { const double n0_ = 1.0; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_484a90_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_484a90(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_484a90(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x484A90U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_484a90(s, g, SELF, 2), body_484a90(s, g, SELF, 1)); } else body_484a90_pc53(s, g, SELF);
    return memory;
}
/* guest 0x483E90 (x86c) */
static inline __attribute__((always_inline)) void body_483e90(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_483e90: COVX(0x483e90);
        /* 483e90 sub esp, 0x6c */
        const uint32_t t0 = (uint32_t)(esp - 0x6cu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 483e93 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 483e94 push ebp */
        const uint32_t t3 = ebp;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 483e95 mov ebp, dword ptr [esp + 0x7c] */
        ebp = rd32((gp(g, esp) + 0x7c));
        /* 483e99 fld dword ptr [ebp + 0x14] */
        const double t4 = (double)ldf((gp(g, ebp) + 0x14));
        /* 483e9c push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 483e9d fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t4);
        /* 483ea1 mov esi, eax */
        esi = eax;
        /* 483ea3 fld dword ptr [esi + 0x14] */
        const double t6 = (double)ldf((gp(g, esi) + 0x14));
        /* 483ea6 mov eax, dword ptr [esp + 0x7c] */
        eax = rd32((gp(g, esp) + 0x7c));
        /* 483eaa fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t6);
        /* 483eae mov ebx, dword ptr [eax + 0x34] */
        ebx = rd32((gp(g, eax) + 0x34));
        /* 483eb1 fld dword ptr [esi + 0x18] */
        const double t7 = (double)ldf((gp(g, esi) + 0x18));
        /* 483eb4 mov ecx, dword ptr [ebx + 0x2c] */
        ecx = rd32((gp(g, ebx) + 0x2c));
        /* 483eb7 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t7);
        /* 483ebb push edi */
        const uint32_t t8 = edi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 483ebc fld dword ptr [esi + 0x1c] */
        const double t9 = (double)ldf((gp(g, esi) + 0x1c));
        /* 483ebf mov edi, dword ptr [esp + 0x88] */
        edi = rd32((gp(g, esp) + 0x88));
        /* 483ec6 mov eax, dword ptr [edi + 0x34] */
        eax = rd32((gp(g, edi) + 0x34));
        /* 483ec9 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t9);
        /* 483ecd fld dword ptr [esp + 0x38] */
        const double t10 = (double)ldf((gp(g, esp) + 0x38));
        /* 483ed1 mov edx, dword ptr [eax + 0x2c] */
        edx = rd32((gp(g, eax) + 0x2c));
        /* 483ed4 fld dword ptr [esp + 0x24] */
        const double t11 = (double)ldf((gp(g, esp) + 0x24));
        /* 483ed8 mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 483edc fld st(0) */
        /* 483ede lea eax, [esp + 0x58] */
        eax = (uint32_t)(esp + 0x58u);
        /* 483ee2 faddp st(2), st */
        const double t12 = R(t10 + t11);
        /* 483ee4 mov dword ptr [esp + 0x1c], ecx */
        wr32((gp(g, esp) + 0x1c), ecx);
        /* 483ee8 fxch st(1) */
        /* 483eea push eax */
        const uint32_t t13 = eax;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 483eeb mov eax, ebp */
        eax = ebp;
        /* 483eed fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t12);
        /* 483ef1 mov ecx, ebx */
        ecx = ebx;
        /* 483ef3 fld dword ptr [esp + 0x30] */
        const double t14 = (double)ldf((gp(g, esp) + 0x30));
        /* 483ef7 mov dword ptr [esp + 0x88], ebx */
        wr32((gp(g, esp) + 0x88), ebx);
        /* 483efe fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t14);
        /* 483f02 mov dword ptr [esp + 0x24], edx */
        wr32((gp(g, esp) + 0x24), edx);
        /* 483f06 fadd dword ptr [esp + 0x38] */
        const double t15 = R(t11 + (double)ldf((gp(g, esp) + 0x38)));
        /* 483f0a fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t15);
        /* 483f0e fld dword ptr [esp + 0x2c] */
        const double t16 = (double)ldf((gp(g, esp) + 0x2c));
        /* 483f12 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t16);
        /* 483f16 call 0x47f020 */
        CALL(nh_47f020, 0x47f020u, 0x483f1bu, 0, 0);
        /* 483f1b mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 483f1f lea ecx, [esp + 0x74] */
        ecx = (uint32_t)(esp + 0x74u);
        /* 483f23 push ecx */
        const uint32_t t17 = ecx;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 483f24 push esi */
        const uint32_t t18 = esi;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 483f25 call 0x47f320 */
        CALL(sub_47f320, 0x47f320u, 0x483f2au, 0, 0);
        /* 483f2a mov edx, dword ptr [ebx + 0x14] */
        edx = rd32((gp(g, ebx) + 0x14));
        /* 483f2d mov ecx, dword ptr [ebx + 0x1c] */
        ecx = rd32((gp(g, ebx) + 0x1c));
        /* 483f30 mov dword ptr [esp + 0x70], edx */
        wr32((gp(g, esp) + 0x70), edx);
        /* 483f34 fld dword ptr [esp + 0x70] */
        const double t19 = (double)ldf((gp(g, esp) + 0x70));
        /* 483f38 fld dword ptr [esp + 0x64] */
        const double t20 = (double)ldf((gp(g, esp) + 0x64));
        /* 483f3c mov dword ptr [esp + 0x78], ecx */
        wr32((gp(g, esp) + 0x78), ecx);
        /* 483f40 fld st(0) */
        /* 483f42 mov eax, dword ptr [ebx + 0x18] */
        eax = rd32((gp(g, ebx) + 0x18));
        /* 483f45 fsubp st(2), st */
        const double t21 = R(t19 - t20);
        /* 483f47 add esp, 0xc */
        const uint32_t t22 = (uint32_t)(esp + 0xcu);
        esp = t22;
        /* 483f4a fxch st(1) */
        /* 483f4c mov dword ptr [esp + 0x68], eax */
        wr32((gp(g, esp) + 0x68), eax);
        /* 483f50 fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t21);
        /* 483f54 fld dword ptr [esp + 0x6c] */
        const double t23 = (double)ldf((gp(g, esp) + 0x6c));
        /* 483f58 fld dword ptr [esp + 0x60] */
        const double t24 = (double)ldf((gp(g, esp) + 0x60));
        /* 483f5c fld st(0) */
        /* 483f5e fsubp st(2), st */
        const double t25 = R(t23 - t24);
        /* 483f60 fxch st(1) */
        /* 483f62 fstp dword ptr [esp + 0x6c] */
        stf((gp(g, esp) + 0x6c), (float)t25);
        /* 483f66 fld dword ptr [esp + 0x5c] */
        const double t26 = (double)ldf((gp(g, esp) + 0x5c));
        /* 483f6a fld st(0) */
        /* 483f6c fld dword ptr [esp + 0x24] */
        const double t27 = (double)ldf((gp(g, esp) + 0x24));
        /* 483f70 fld st(0) */
        /* 483f72 faddp st(2), st */
        const double t28 = R(t26 + t27);
        /* 483f74 fxch st(1) */
        /* 483f76 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t28);
        /* 483f7a fsubr st, st(1) */
        const double t29 = R(t26 - t27);
        /* 483f7c fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t29);
        /* 483f80 fld dword ptr [esp + 0x74] */
        const double t30 = (double)ldf((gp(g, esp) + 0x74));
        /* 483f84 fld st(0) */
        /* 483f86 fld dword ptr [esp + 0x3c] */
        const double t31 = (double)ldf((gp(g, esp) + 0x3c));
        /* 483f8a fld st(0) */
        /* 483f8c faddp st(2), st */
        const double t32 = R(t30 + t31);
        /* 483f8e fxch st(1) */
        /* 483f90 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t32);
        /* 483f94 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 483f9a fsubr st, st(1) */
        const double t33 = R(t30 - t31);
        /* 483f9c add ebx, 0x30 */
        const uint32_t t34 = (uint32_t)(ebx + 0x30u);
        ebx = t34;
        /* 483f9f fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t33);
        /* 483fa3 fld dword ptr [esp + 0x70] */
        const double t35 = (double)ldf((gp(g, esp) + 0x70));
        /* 483fa7 fsubp st(4), st */
        const double t36 = R(t20 - t35);
        /* 483fa9 fxch st(3) */
        /* 483fab fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t36);
        /* 483faf fsubrp st(2), st */
        const double t37 = R(t26 - t30);
        /* 483fb1 fxch st(1) */
        /* 483fb3 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t37);
        /* 483fb7 fsub dword ptr [esp + 0x78] */
        const double t38 = R(t24 - (double)ldf((gp(g, esp) + 0x78)));
        /* 483fbb fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t38);
        /* 483fbf cmp ebx, dword ptr [0x2670588] */
        const uint32_t t39 = ebx;
        const uint32_t t40 = rd32(g + (uint32_t)(0x2670588u));
        /* 483fc5 ja 0x483fdd */
        if (t39 > t40) {
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_483fdd;
        }
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_483fc7;
        L_483fdd: COVX(0x483fdd);
        /* 483fdd mov eax, dword ptr [esi + 0x28] */
        eax = rd32((gp(g, esi) + 0x28));
        /* 483fe0 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 483fe4 add eax, dword ptr [edx + 0xc] */
        const uint32_t t41 = (uint32_t)(eax + rd32((gp(g, edx) + 0xc)));
        eax = t41;
        /* 483fe7 neg eax */
        const uint32_t t42 = (uint32_t)(0u - eax);
        eax = t42;
        /* 483fe9 je 0x483ffa */
        if (t42 == 0) {
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_483ffa;
        }
        fl_z = t42 == 0; fl_s = ((int32_t)t42 < 0);
        goto L_483feb;
        L_483fc7: COVX(0x483fc7);
        /* 483fc7 push 0x30 */
        const uint32_t t43 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 483fc9 push 0x25f02a0 */
        const uint32_t t44 = 0x25f02a0u;
        esp -= 4; wr32(gp(g, esp), t44);
        /* 483fce push ebx */
        const uint32_t t45 = ebx;
        esp -= 4; wr32(gp(g, esp), t45);
        /* 483fcf call 0x7a62f0 */
        CALL(sub_7a62f0, 0x7a62f0u, 0x483fd4u, 0, 0);
        /* 483fd4 add esp, 0xc */
        const uint32_t t46 = (uint32_t)(esp + 0xcu);
        esp = t46;
        /* 483fd7 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        fl_z = t46 == 0; fl_s = ((int32_t)t46 < 0);
        goto L_483fdd;
        L_483ffa: COVX(0x483ffa);
        /* 483ffa mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 484000 lea edx, [esp + 0x40] */
        edx = (uint32_t)(esp + 0x40u);
        /* 484004 lea eax, [esp + 0x58] */
        eax = (uint32_t)(esp + 0x58u);
        /* 484008 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x48400du, 0, 0);
        /* 48400d mov eax, ecx */
        eax = ecx;
        /* 48400f add eax, -0x30 */
        const uint32_t t47 = (uint32_t)(eax + 0xffffffd0u);
        eax = t47;
        /* 484012 cmp eax, dword ptr [0x267053c] */
        const uint32_t t48 = eax;
        const uint32_t t49 = rd32(g + (uint32_t)(0x267053cu));
        /* 484018 jb 0x48401f */
        if (t48 < t49) {
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_48401f;
        }
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_48401a;
        L_483feb: COVX(0x483feb);
        /* 483feb mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 483ff1 push eax */
        const uint32_t t50 = eax;
        esp -= 4; wr32(gp(g, esp), t50);
        /* 483ff2 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x483ff7u, 0, 0);
        /* 483ff7 add esp, 0x4 */
        const uint32_t t51 = (uint32_t)(esp + 0x4u);
        esp = t51;
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_483ffa;
        L_48401f: COVX(0x48401f);
        /* 48401f fld dword ptr [esp + 0x30] */
        const double t52 = (double)ldf((gp(g, esp) + 0x30));
        /* 484023 fld dword ptr [esp + 0x24] */
        const double t53 = (double)ldf((gp(g, esp) + 0x24));
        /* 484027 fcom st(1) */
        const unsigned t54 = cmpcc(t53, t52);
        /* 484029 fnstsw ax */
        ax_sw = X86C_FNSTSW(t54, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48402b fld dword ptr [esp + 0x38] */
        const double t55 = (double)ldf((gp(g, esp) + 0x38));
        /* 48402f test ah, 0x41 */
        /* 484032 jne 0x48412a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t55; const double n1_ = t53; const double n2_ = t52; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48412a;
        }
        { const double n0_ = t55; const double n1_ = t53; const double n2_ = t52; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_484038;
        L_48401a: COVX(0x48401a);
        /* 48401a mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_48401f;
        L_48412a: COVX(0x48412a);
        /* 48412a fld dword ptr [esp + 0x34] */
        const double t56 = (double)ldf((gp(g, esp) + 0x34));
        /* 48412e fcom st(1) */
        const unsigned t57 = cmpcc(t56, x[0]);
        /* 484130 fnstsw ax */
        ax_sw = X86C_FNSTSW(t57, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484132 test ah, 0x5 */
        /* 484135 jp 0x484212 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t56; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_484212;
        }
        { const double n0_ = t56; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48413b;
        L_484038: COVX(0x484038);
        /* 484038 fld st(2) */
        /* 48403a fmul qword ptr [0x905268] */
        const double t58 = R(x[2] * ldd(g + (uint32_t)(0x905268u)));
        /* 484040 fld st(1) */
        /* 484042 fmul qword ptr [0x904eb0] */
        const double t59 = R(x[0] * ldd(g + (uint32_t)(0x904eb0u)));
        /* 484048 faddp st(1), st */
        const double t60 = R(t58 + t59);
        /* 48404a fcomp st(2) */
        const unsigned t61 = cmpcc(t60, x[1]);
        /* 48404c fnstsw ax */
        ax_sw = X86C_FNSTSW(t61, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48404e test ah, 0x41 */
        /* 484051 jne 0x48412a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_48412a;
        }
        goto L_484057;
        L_484212: COVX(0x484212);
        /* 484212 fcompp  */
        const unsigned t62 = cmpcc(x[0], x[1]);
        /* 484214 fnstsw ax */
        ax_sw = X86C_FNSTSW(t62, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484216 test ah, 0x5 */
        /* 484219 jp 0x48443a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_48443a;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_48421f;
        L_48413b: COVX(0x48413b);
        /* 48413b fld qword ptr [0x904f78] */
        const double t63 = ldd(g + (uint32_t)(0x904f78u));
        /* 484141 fadd st, st(1) */
        const double t64 = R(t63 + x[0]);
        /* 484143 fcomp st(2) */
        const unsigned t65 = cmpcc(t64, x[1]);
        /* 484145 fnstsw ax */
        ax_sw = X86C_FNSTSW(t65, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484147 test ah, 0x41 */
        /* 48414a jne 0x484212 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_484212;
        }
        goto L_484150;
        L_484057: COVX(0x484057);
        /* 484057 fstp st(0) */
        /* 484059 sub esp, 0x8 */
        const uint32_t t66 = (uint32_t)(esp - 0x8u);
        const uint32_t t67 = esp;
        esp = t66;
        /* 48405c fstp st(1) */
        /* 48405e lea ecx, [esp + 0x48] */
        ecx = (uint32_t)(esp + 0x48u);
        /* 484062 fstp st(0) */
        /* 484064 fld dword ptr [esp + 0x30] */
        const double t68 = (double)ldf((gp(g, esp) + 0x30));
        /* 484068 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t68);
        /* 48406c fld dword ptr [esp + 0x34] */
        const double t69 = (double)ldf((gp(g, esp) + 0x34));
        /* 484070 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t69);
        /* 484073 call 0x47fd60 */
        CALL(nh_47fd60, 0x47fd60u, 0x484078u, 0, 0);
        /* 484078 add esp, 0x8 */
        const uint32_t t70 = (uint32_t)(esp + 0x8u);
        esp = t70;
        /* 48407b test eax, eax */
        const uint32_t t71 = (eax & eax);
        /* 48407d je 0x48443e */
        if (t71 == 0) {
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_48443e;
        }
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_484083;
        L_48443a: COVX(0x48443a);
        /* 48443a fstp st(1) */
        /* 48443c fstp st(0) */
        goto L_48443e;
        L_48421f: COVX(0x48421f);
        /* 48421f fcompp  */
        const unsigned t72 = cmpcc(x[0], x[1]);
        /* 484221 fnstsw ax */
        ax_sw = X86C_FNSTSW(t72, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 484223 test ah, 0x41 */
        /* 484226 jne 0x48443e */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_48443e;
        }
        goto L_48422c;
        L_484150: COVX(0x484150);
        /* 484150 fstp st(1) */
        /* 484152 sub esp, 0x8 */
        const uint32_t t73 = (uint32_t)(esp - 0x8u);
        const uint32_t t74 = esp;
        esp = t73;
        /* 484155 fstp st(0) */
        /* 484157 lea ecx, [esp + 0x48] */
        ecx = (uint32_t)(esp + 0x48u);
        /* 48415b fstp st(1) */
        /* 48415d fstp st(0) */
        /* 48415f fld dword ptr [esp + 0x1c] */
        const double t75 = (double)ldf((gp(g, esp) + 0x1c));
        /* 484163 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t75);
        /* 484167 fld dword ptr [esp + 0x18] */
        const double t76 = (double)ldf((gp(g, esp) + 0x18));
        /* 48416b fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t76);
        /* 48416e call 0x47fd60 */
        CALL(nh_47fd60, 0x47fd60u, 0x484173u, 0, 0);
        /* 484173 add esp, 0x8 */
        const uint32_t t77 = (uint32_t)(esp + 0x8u);
        esp = t77;
        /* 484176 test eax, eax */
        const uint32_t t78 = (eax & eax);
        /* 484178 je 0x48443e */
        if (t78 == 0) {
        fl_z = t78 == 0; fl_s = ((int32_t)t78 < 0);
        goto L_48443e;
        }
        fl_z = t78 == 0; fl_s = ((int32_t)t78 < 0);
        goto L_48417e;
        L_48443e: COVX(0x48443e);
        /* 48443e pop edi */
        const uint32_t t79 = rd32(gp(g, esp));
        esp += 4;
        edi = t79;
        /* 48443f pop esi */
        const uint32_t t80 = rd32(gp(g, esp));
        esp += 4;
        esi = t80;
        /* 484440 pop ebp */
        const uint32_t t81 = rd32(gp(g, esp));
        esp += 4;
        ebp = t81;
        /* 484441 pop ebx */
        const uint32_t t82 = rd32(gp(g, esp));
        esp += 4;
        ebx = t82;
        /* 484442 add esp, 0x6c */
        const uint32_t t83 = (uint32_t)(esp + 0x6cu);
        esp = t83;
        /* 484445 ret  */
        esp += 4;
        goto out;
        L_484083: COVX(0x484083);
        /* 484083 mov ebx, dword ptr [esp + 0x80] */
        ebx = rd32((gp(g, esp) + 0x80));
        /* 48408a push esi */
        const uint32_t t84 = esi;
        esp -= 4; wr32(gp(g, esp), t84);
        /* 48408b push edi */
        const uint32_t t85 = edi;
        esp -= 4; wr32(gp(g, esp), t85);
        /* 48408c push ebp */
        const uint32_t t86 = ebp;
        esp -= 4; wr32(gp(g, esp), t86);
        /* 48408d push ebx */
        const uint32_t t87 = ebx;
        esp -= 4; wr32(gp(g, esp), t87);
        /* 48408e call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x484093u, 0, 0);
        /* 484093 mov ecx, edi */
        ecx = edi;
        /* 484095 push ebx */
        const uint32_t t88 = ebx;
        esp -= 4; wr32(gp(g, esp), t88);
        /* 484096 mov eax, esi */
        eax = esi;
        /* 484098 mov edi, ebp */
        edi = ebp;
        /* 48409a call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x48409fu, 0, 0);
        /* 48409f mov ebx, dword ptr [esp + 0x30] */
        ebx = rd32((gp(g, esp) + 0x30));
        /* 4840a3 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 4840a7 or word ptr [ebx + 0x4], 0x8 */
        const uint32_t t89 = (uint32_t)(rd16z((gp(g, ebx) + 0x4)) | 0x8u);
        wr16((gp(g, ebx) + 0x4), t89);
        /* 4840ac or word ptr [ecx + 0x4], 0x2 */
        const uint32_t t90 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x2u);
        wr16((gp(g, ecx) + 0x4), t90);
        /* 4840b1 add esp, 0x14 */
        const uint32_t t91 = (uint32_t)(esp + 0x14u);
        esp = t91;
        /* 4840b4 mov edi, esi */
        edi = esi;
        /* 4840b6 mov edx, ebp */
        edx = ebp;
        /* 4840b8 mov eax, ebx */
        eax = ebx;
        /* 4840ba call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x4840bfu, 0, 0);
        /* 4840bf test eax, eax */
        const uint32_t t92 = (eax & eax);
        /* 4840c1 je 0x48410b */
        if (t92 == 0) {
        fl_z = t92 == 0; fl_s = ((int32_t)t92 < 0);
        goto L_48410b;
        }
        fl_z = t92 == 0; fl_s = ((int32_t)t92 < 0);
        goto L_4840c3;
        L_48422c: COVX(0x48422c);
        /* 48422c fld dword ptr [0x8af004] */
        const double t93 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 484232 mov ecx, dword ptr [esp + 0x44] */
        ecx = rd32((gp(g, esp) + 0x44));
        /* 484236 mov eax, dword ptr [esp + 0x40] */
        eax = rd32((gp(g, esp) + 0x40));
        /* 48423a fst dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t93);
        /* 48423e mov edx, dword ptr [esp + 0x48] */
        edx = rd32((gp(g, esp) + 0x48));
        /* 484242 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t93);
        /* 484246 fld dword ptr [0xc5d234] */
        const double t94 = (double)ldf(g + (uint32_t)(0xc5d234u));
        /* 48424c sub esp, 0x8 */
        const uint32_t t95 = (uint32_t)(esp - 0x8u);
        const uint32_t t96 = esp;
        esp = t95;
        /* 48424f fstp dword ptr [esp + 0x68] */
        stf((gp(g, esp) + 0x68), (float)t94);
        /* 484253 mov dword ptr [esp + 0x58], ecx */
        wr32((gp(g, esp) + 0x58), ecx);
        /* 484257 fld dword ptr [esp + 0x1c] */
        const double t97 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48425b lea ecx, [esp + 0x48] */
        ecx = (uint32_t)(esp + 0x48u);
        /* 48425f fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t97);
        /* 484263 mov dword ptr [esp + 0x54], eax */
        wr32((gp(g, esp) + 0x54), eax);
        /* 484267 fld dword ptr [esp + 0x18] */
        const double t98 = (double)ldf((gp(g, esp) + 0x18));
        /* 48426b mov dword ptr [esp + 0x5c], edx */
        wr32((gp(g, esp) + 0x5c), edx);
        /* 48426f fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t98);
        /* 484272 call 0x47fd60 */
        CALL(nh_47fd60, 0x47fd60u, 0x484277u, 0, 0);
        /* 484277 add esp, 0x8 */
        const uint32_t t99 = (uint32_t)(esp + 0x8u);
        esp = t99;
        /* 48427a test eax, eax */
        const uint32_t t100 = (eax & eax);
        /* 48427c je 0x48443e */
        if (t100 == 0) {
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_48443e;
        }
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_484282;
        L_48417e: COVX(0x48417e);
        /* 48417e mov ebx, dword ptr [esp + 0x80] */
        ebx = rd32((gp(g, esp) + 0x80));
        /* 484185 push esi */
        const uint32_t t101 = esi;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 484186 push edi */
        const uint32_t t102 = edi;
        esp -= 4; wr32(gp(g, esp), t102);
        /* 484187 push ebp */
        const uint32_t t103 = ebp;
        esp -= 4; wr32(gp(g, esp), t103);
        /* 484188 push ebx */
        const uint32_t t104 = ebx;
        esp -= 4; wr32(gp(g, esp), t104);
        /* 484189 call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x48418eu, 0, 0);
        /* 48418e mov ecx, edi */
        ecx = edi;
        /* 484190 push ebx */
        const uint32_t t105 = ebx;
        esp -= 4; wr32(gp(g, esp), t105);
        /* 484191 mov eax, esi */
        eax = esi;
        /* 484193 mov edi, ebp */
        edi = ebp;
        /* 484195 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x48419au, 0, 0);
        /* 48419a mov ebx, dword ptr [esp + 0x30] */
        ebx = rd32((gp(g, esp) + 0x30));
        /* 48419e mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 4841a2 or word ptr [ebx + 0x4], 0x2 */
        const uint32_t t106 = (uint32_t)(rd16z((gp(g, ebx) + 0x4)) | 0x2u);
        wr16((gp(g, ebx) + 0x4), t106);
        /* 4841a7 or word ptr [ecx + 0x4], 0x8 */
        const uint32_t t107 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x8u);
        wr16((gp(g, ecx) + 0x4), t107);
        /* 4841ac add esp, 0x14 */
        const uint32_t t108 = (uint32_t)(esp + 0x14u);
        esp = t108;
        /* 4841af mov edi, esi */
        edi = esi;
        /* 4841b1 mov edx, ebp */
        edx = ebp;
        /* 4841b3 mov eax, ebx */
        eax = ebx;
        /* 4841b5 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x4841bau, 0, 0);
        /* 4841ba test eax, eax */
        const uint32_t t109 = (eax & eax);
        /* 4841bc je 0x48443e */
        if (t109 == 0) {
        fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
        goto L_48443e;
        }
        fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
        goto L_4841c2;
        L_48410b: COVX(0x48410b);
        /* 48410b mov eax, dword ptr [esp + 0x88] */
        eax = rd32((gp(g, esp) + 0x88));
        /* 484112 mov ebx, dword ptr [esp + 0x80] */
        ebx = rd32((gp(g, esp) + 0x80));
        /* 484119 push ebp */
        const uint32_t t110 = ebp;
        esp -= 4; wr32(gp(g, esp), t110);
        /* 48411a call 0x47ed60 */
        CALL(sub_47ed60, 0x47ed60u, 0x48411fu, 0, 0);
        /* 48411f add esp, 0x4 */
        const uint32_t t111 = (uint32_t)(esp + 0x4u);
        esp = t111;
        /* 484122 pop edi */
        const uint32_t t112 = rd32(gp(g, esp));
        esp += 4;
        edi = t112;
        /* 484123 pop esi */
        const uint32_t t113 = rd32(gp(g, esp));
        esp += 4;
        esi = t113;
        /* 484124 pop ebp */
        const uint32_t t114 = rd32(gp(g, esp));
        esp += 4;
        ebp = t114;
        /* 484125 pop ebx */
        const uint32_t t115 = rd32(gp(g, esp));
        esp += 4;
        ebx = t115;
        /* 484126 add esp, 0x6c */
        const uint32_t t116 = (uint32_t)(esp + 0x6cu);
        esp = t116;
        /* 484129 ret  */
        esp += 4;
        goto out;
        L_4840c3: COVX(0x4840c3);
        /* 4840c3 cmp word ptr [ebx], 0x0 */
        const uint32_t t117 = rd16z(gp(g, ebx));
        const uint32_t t118 = 0x0u;
        /* 4840c7 jne 0x4840e7 */
        if ((uint16_t)t117 != (uint16_t)t118) {
        fl_z = (uint16_t)t117 == (uint16_t)t118; fl_s = ((int16_t)(uint16_t)(t117 - t118) < 0);
        goto L_4840e7;
        }
        fl_z = (uint16_t)t117 == (uint16_t)t118; fl_s = ((int16_t)(uint16_t)(t117 - t118) < 0);
        goto L_4840c9;
        L_484282: COVX(0x484282);
        /* 484282 mov ebx, dword ptr [esp + 0x80] */
        ebx = rd32((gp(g, esp) + 0x80));
        /* 484289 push esi */
        const uint32_t t119 = esi;
        esp -= 4; wr32(gp(g, esp), t119);
        /* 48428a push edi */
        const uint32_t t120 = edi;
        esp -= 4; wr32(gp(g, esp), t120);
        /* 48428b push ebp */
        const uint32_t t121 = ebp;
        esp -= 4; wr32(gp(g, esp), t121);
        /* 48428c push ebx */
        const uint32_t t122 = ebx;
        esp -= 4; wr32(gp(g, esp), t122);
        /* 48428d call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x484292u, 0, 0);
        /* 484292 mov ecx, edi */
        ecx = edi;
        /* 484294 push ebx */
        const uint32_t t123 = ebx;
        esp -= 4; wr32(gp(g, esp), t123);
        /* 484295 mov eax, esi */
        eax = esi;
        /* 484297 mov edi, ebp */
        edi = ebp;
        /* 484299 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x48429eu, 0, 0);
        /* 48429e fld dword ptr [esp + 0x28] */
        const double t124 = (double)ldf((gp(g, esp) + 0x28));
        /* 4842a2 mov ebx, dword ptr [esp + 0x30] */
        ebx = rd32((gp(g, esp) + 0x30));
        /* 4842a6 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t124);
        /* 4842aa mov edx, dword ptr [esp + 0x34] */
        edx = rd32((gp(g, esp) + 0x34));
        /* 4842ae fld dword ptr [esp + 0x24] */
        const double t125 = (double)ldf((gp(g, esp) + 0x24));
        /* 4842b2 add esp, 0xc */
        const uint32_t t126 = (uint32_t)(esp + 0xcu);
        esp = t126;
        /* 4842b5 mov eax, 0x4 */
        eax = 0x4u;
        /* 4842ba fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t125);
        /* 4842bd or word ptr [ebx + 0x4], ax */
        const uint32_t t127 = (uint32_t)(rd16z((gp(g, ebx) + 0x4)) | (eax & 0xFFFFu));
        wr16((gp(g, ebx) + 0x4), t127);
        /* 4842c1 or word ptr [edx + 0x4], ax */
        const uint32_t t128 = (uint32_t)(rd16z((gp(g, edx) + 0x4)) | (eax & 0xFFFFu));
        wr16((gp(g, edx) + 0x4), t128);
        /* 4842c5 lea ecx, [esp + 0x48] */
        ecx = (uint32_t)(esp + 0x48u);
        /* 4842c9 call 0x47fdb0 */
        CALL(sub_47fdb0, 0x47fdb0u, 0x4842ceu, 0, 0);
        /* 4842ce add esp, 0x8 */
        const uint32_t t129 = (uint32_t)(esp + 0x8u);
        esp = t129;
        /* 4842d1 cmp eax, 0x3 */
        const uint32_t t130 = eax;
        const uint32_t t131 = 0x3u;
        /* 4842d4 ja 0x4843ae */
        if (t130 > t131) {
        fl_z = (uint32_t)t130 == (uint32_t)t131; fl_s = ((int32_t)(uint32_t)(t130 - t131) < 0);
        goto L_4843ae;
        }
        fl_z = (uint32_t)t130 == (uint32_t)t131; fl_s = ((int32_t)(uint32_t)(t130 - t131) < 0);
        goto L_4842da;
        L_4841c2: COVX(0x4841c2);
        /* 4841c2 cmp word ptr [ebx], 0x0 */
        const uint32_t t132 = rd16z(gp(g, ebx));
        const uint32_t t133 = 0x0u;
        /* 4841c6 jne 0x4841e6 */
        if ((uint16_t)t132 != (uint16_t)t133) {
        fl_z = (uint16_t)t132 == (uint16_t)t133; fl_s = ((int16_t)(uint16_t)(t132 - t133) < 0);
        goto L_4841e6;
        }
        fl_z = (uint16_t)t132 == (uint16_t)t133; fl_s = ((int16_t)(uint16_t)(t132 - t133) < 0);
        goto L_4841c8;
        L_4840e7: COVX(0x4840e7);
        /* 4840e7 mov eax, dword ptr [esp + 0x84] */
        eax = rd32((gp(g, esp) + 0x84));
        goto L_4840ee;
        L_4840c9: COVX(0x4840c9);
        /* 4840c9 mov eax, dword ptr [esp + 0x80] */
        eax = rd32((gp(g, esp) + 0x80));
        /* 4840d0 call 0x4866c0 */
        CALL(sub_4866c0, 0x4866c0u, 0x4840d5u, 0, 0);
        /* 4840d5 test eax, eax */
        const uint32_t t134 = (eax & eax);
        /* 4840d7 mov eax, dword ptr [esp + 0x84] */
        eax = rd32((gp(g, esp) + 0x84));
        /* 4840de je 0x4840ee */
        if (t134 == 0) {
        fl_z = t134 == 0; fl_s = ((int32_t)t134 < 0);
        goto L_4840ee;
        }
        fl_z = t134 == 0; fl_s = ((int32_t)t134 < 0);
        goto L_4840e0;
        L_4843ae: COVX(0x4843ae);
        /* 4843ae mov ecx, edx */
        ecx = edx;
        /* 4843b0 mov edi, esi */
        edi = esi;
        /* 4843b2 mov edx, ebp */
        edx = ebp;
        /* 4843b4 mov eax, ebx */
        eax = ebx;
        /* 4843b6 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x4843bbu, 0, 0);
        /* 4843bb test eax, eax */
        const uint32_t t135 = (eax & eax);
        /* 4843bd je 0x48443e */
        if (t135 == 0) {
        fl_z = t135 == 0; fl_s = ((int32_t)t135 < 0);
        goto L_48443e;
        }
        fl_z = t135 == 0; fl_s = ((int32_t)t135 < 0);
        goto L_4843bf;
        L_4842da: COVX(0x4842da);
        /* 4842da jmp dword ptr [4*eax + 0x484448] */
        switch (eax) {
        case 0u:
        goto L_4842e1;
        case 1u:
        goto L_484314;
        case 2u:
        goto L_484348;
        case 3u:
        goto L_484378;
        default: __builtin_unreachable();
        }
        L_4841e6: COVX(0x4841e6);
        /* 4841e6 mov eax, dword ptr [esp + 0x84] */
        eax = rd32((gp(g, esp) + 0x84));
        goto L_4841ed;
        L_4841c8: COVX(0x4841c8);
        /* 4841c8 mov eax, dword ptr [esp + 0x80] */
        eax = rd32((gp(g, esp) + 0x80));
        /* 4841cf call 0x4866c0 */
        CALL(sub_4866c0, 0x4866c0u, 0x4841d4u, 0, 0);
        /* 4841d4 test eax, eax */
        const uint32_t t136 = (eax & eax);
        /* 4841d6 je 0x4841e6 */
        if (t136 == 0) {
        fl_z = t136 == 0; fl_s = ((int32_t)t136 < 0);
        goto L_4841e6;
        }
        fl_z = t136 == 0; fl_s = ((int32_t)t136 < 0);
        goto L_4841d8;
        L_4840ee: COVX(0x4840ee);
        /* 4840ee fld dword ptr [esp + 0x24] */
        const double t137 = (double)ldf((gp(g, esp) + 0x24));
        /* 4840f2 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 4840f6 fsub qword ptr [0x9054b0] */
        const double t138 = R(t137 - ldd(g + (uint32_t)(0x9054b0u)));
        /* 4840fc or word ptr [ecx + 0x4], 0x10 */
        const uint32_t t139 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x10u);
        wr16((gp(g, ecx) + 0x4), t139);
        /* 484101 fsub dword ptr [esp + 0x30] */
        const double t140 = R(t138 - (double)ldf((gp(g, esp) + 0x30)));
        /* 484105 fadd dword ptr [eax + 0x18] */
        const double t141 = R(t140 + (double)ldf((gp(g, eax) + 0x18)));
        /* 484108 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t141);
        fl_z = t139 == 0; fl_s = ((int32_t)t139 < 0);
        goto L_48410b;
        L_4840e0: COVX(0x4840e0);
        /* 4840e0 or word ptr [eax + 0x4], 0x20 */
        const uint32_t t142 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x20u);
        wr16((gp(g, eax) + 0x4), t142);
        /* 4840e5 jmp 0x4840ee */
        fl_z = t142 == 0; fl_s = ((int32_t)t142 < 0);
        goto L_4840ee;
        L_4843bf: COVX(0x4843bf);
        /* 4843bf mov ecx, 0x25f02a0 */
        ecx = 0x25f02a0u;
        /* 4843c4 call 0x77fe10 */
        CALL(sub_77fe10, 0x77fe10u, 0x4843c9u, 0, 0);
        /* 4843c9 mov esi, dword ptr [esi + 0x28] */
        esi = rd32((gp(g, esi) + 0x28));
        /* 4843cc mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 4843d0 add esi, dword ptr [eax + 0xc] */
        const uint32_t t143 = (uint32_t)(esi + rd32((gp(g, eax) + 0xc)));
        esi = t143;
        /* 4843d3 mov edi, dword ptr [0x1a557fc] */
        edi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4843d9 je 0x4843ea */
        if (t143 == 0) {
        fl_z = t143 == 0; fl_s = ((int32_t)t143 < 0);
        goto L_4843ea;
        }
        fl_z = t143 == 0; fl_s = ((int32_t)t143 < 0);
        goto L_4843db;
        L_4842e1: COVX(0x4842e1);
        /* 4842e1 fld dword ptr [esp + 0x10] */
        const double t144 = (double)ldf((gp(g, esp) + 0x10));
        /* 4842e5 fsubr qword ptr [0x9060b0] */
        const double t145 = R(ldd(g + (uint32_t)(0x9060b0u)) - t144);
        /* 4842eb fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t145);
        /* 4842ef fld dword ptr [esp + 0x44] */
        const double t146 = (double)ldf((gp(g, esp) + 0x44));
        /* 4842f3 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t146);
        /* 4842f7 fld dword ptr [esp + 0x48] */
        const double t147 = (double)ldf((gp(g, esp) + 0x48));
        /* 4842fb fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t147);
        /* 4842ff fld1  */
        /* 484301 fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)1.0);
        /* 484305 fld dword ptr [0x8af004] */
        const double t148 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48430b fst dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t148);
        /* 48430f jmp 0x4843aa */
        { const double n0_ = t148; x[0] = n0_; }
        goto L_4843aa;
        L_484314: COVX(0x484314);
        /* 484314 fld dword ptr [esp + 0x10] */
        const double t149 = (double)ldf((gp(g, esp) + 0x10));
        /* 484318 fsub qword ptr [0x9060b0] */
        const double t150 = R(t149 - ldd(g + (uint32_t)(0x9060b0u)));
        /* 48431e fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t150);
        /* 484322 fld dword ptr [esp + 0x44] */
        const double t151 = (double)ldf((gp(g, esp) + 0x44));
        /* 484326 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t151);
        /* 48432a fld dword ptr [esp + 0x48] */
        const double t152 = (double)ldf((gp(g, esp) + 0x48));
        /* 48432e fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t152);
        /* 484332 fld dword ptr [0xb087cc] */
        const double t153 = (double)ldf(g + (uint32_t)(0xb087ccu));
        /* 484338 fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t153);
        /* 48433c fld dword ptr [0x8af004] */
        const double t154 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 484342 fst dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t154);
        /* 484346 jmp 0x4843aa */
        { const double n0_ = t154; x[0] = n0_; }
        goto L_4843aa;
        L_484348: COVX(0x484348);
        /* 484348 fld dword ptr [esp + 0x14] */
        const double t155 = (double)ldf((gp(g, esp) + 0x14));
        /* 48434c fsubr qword ptr [0x9060b0] */
        const double t156 = R(ldd(g + (uint32_t)(0x9060b0u)) - t155);
        /* 484352 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t156);
        /* 484356 fld dword ptr [esp + 0x44] */
        const double t157 = (double)ldf((gp(g, esp) + 0x44));
        /* 48435a fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t157);
        /* 48435e fld dword ptr [esp + 0x40] */
        const double t158 = (double)ldf((gp(g, esp) + 0x40));
        /* 484362 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t158);
        /* 484366 fld dword ptr [0x8af004] */
        const double t159 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48436c fst dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t159);
        /* 484370 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t159);
        /* 484374 fld1  */
        /* 484376 jmp 0x4843aa */
        { const double n0_ = 1.0; x[0] = n0_; }
        goto L_4843aa;
        L_484378: COVX(0x484378);
        /* 484378 fld dword ptr [esp + 0x14] */
        const double t160 = (double)ldf((gp(g, esp) + 0x14));
        /* 48437c fsub qword ptr [0x9060b0] */
        const double t161 = R(t160 - ldd(g + (uint32_t)(0x9060b0u)));
        /* 484382 fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t161);
        /* 484386 fld dword ptr [esp + 0x44] */
        const double t162 = (double)ldf((gp(g, esp) + 0x44));
        /* 48438a fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t162);
        /* 48438e fld dword ptr [esp + 0x40] */
        const double t163 = (double)ldf((gp(g, esp) + 0x40));
        /* 484392 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t163);
        /* 484396 fld dword ptr [0x8af004] */
        const double t164 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48439c fst dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t164);
        /* 4843a0 fstp dword ptr [esp + 0x5c] */
        stf((gp(g, esp) + 0x5c), (float)t164);
        /* 4843a4 fld dword ptr [0xb087cc] */
        const double t165 = (double)ldf(g + (uint32_t)(0xb087ccu));
        { const double n0_ = t165; x[0] = n0_; }
        goto L_4843aa;
        L_4841ed: COVX(0x4841ed);
        /* 4841ed fld dword ptr [esp + 0x34] */
        const double t166 = (double)ldf((gp(g, esp) + 0x34));
        /* 4841f1 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 4841f5 fadd qword ptr [0x9054b0] */
        const double t167 = R(t166 + ldd(g + (uint32_t)(0x9054b0u)));
        /* 4841fb or word ptr [ecx + 0x4], 0x20 */
        const uint32_t t168 = (uint32_t)(rd16z((gp(g, ecx) + 0x4)) | 0x20u);
        wr16((gp(g, ecx) + 0x4), t168);
        /* 484200 pop edi */
        const uint32_t t169 = rd32(gp(g, esp));
        esp += 4;
        edi = t169;
        /* 484201 pop esi */
        const uint32_t t170 = rd32(gp(g, esp));
        esp += 4;
        esi = t170;
        /* 484202 fsub dword ptr [esp + 0x30] */
        const double t171 = R(t167 - (double)ldf((gp(g, esp) + 0x30)));
        /* 484206 pop ebp */
        const uint32_t t172 = rd32(gp(g, esp));
        esp += 4;
        ebp = t172;
        /* 484207 pop ebx */
        const uint32_t t173 = rd32(gp(g, esp));
        esp += 4;
        ebx = t173;
        /* 484208 fadd dword ptr [eax + 0x18] */
        const double t174 = R(t171 + (double)ldf((gp(g, eax) + 0x18)));
        /* 48420b fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t174);
        /* 48420e add esp, 0x6c */
        const uint32_t t175 = (uint32_t)(esp + 0x6cu);
        esp = t175;
        /* 484211 ret  */
        esp += 4;
        goto out;
        L_4841d8: COVX(0x4841d8);
        /* 4841d8 mov eax, dword ptr [esp + 0x84] */
        eax = rd32((gp(g, esp) + 0x84));
        /* 4841df or word ptr [eax + 0x4], 0x10 */
        const uint32_t t176 = (uint32_t)(rd16z((gp(g, eax) + 0x4)) | 0x10u);
        wr16((gp(g, eax) + 0x4), t176);
        /* 4841e4 jmp 0x4841ed */
        fl_z = t176 == 0; fl_s = ((int32_t)t176 < 0);
        goto L_4841ed;
        L_4843ea: COVX(0x4843ea);
        /* 4843ea lea edx, [esp + 0x40] */
        edx = (uint32_t)(esp + 0x40u);
        /* 4843ee lea eax, [esp + 0x4c] */
        eax = (uint32_t)(esp + 0x4cu);
        /* 4843f2 mov ecx, edi */
        ecx = edi;
        /* 4843f4 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x4843f9u, 0, 0);
        /* 4843f9 lea edx, [ebx + 0x90] */
        edx = (uint32_t)(ebx + 0x90u);
        /* 4843ff lea eax, [esp + 0x58] */
        eax = (uint32_t)(esp + 0x58u);
        /* 484403 call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x484408u, 0, 0);
        /* 484408 call 0x429000 */
        CALL(sub_429000, 0x429000u, 0x48440du, 0, 0);
        /* 48440d fld dword ptr [esp + 0x64] */
        const double t177 = (double)ldf((gp(g, esp) + 0x64));
        /* 484411 fadd dword ptr [esp + 0x40] */
        const double t178 = R(t177 + (double)ldf((gp(g, esp) + 0x40)));
        /* 484415 mov eax, dword ptr [esp + 0x84] */
        eax = rd32((gp(g, esp) + 0x84));
        /* 48441c pop edi */
        const uint32_t t179 = rd32(gp(g, esp));
        esp += 4;
        edi = t179;
        /* 48441d pop esi */
        const uint32_t t180 = rd32(gp(g, esp));
        esp += 4;
        esi = t180;
        /* 48441e fadd dword ptr [esp + 0x68] */
        const double t181 = R(t178 + (double)ldf((gp(g, esp) + 0x68)));
        /* 484422 pop ebp */
        const uint32_t t182 = rd32(gp(g, esp));
        esp += 4;
        ebp = t182;
        /* 484423 pop ebx */
        const uint32_t t183 = rd32(gp(g, esp));
        esp += 4;
        ebx = t183;
        /* 484424 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t181);
        /* 484427 fld dword ptr [esp + 0x5c] */
        const double t184 = (double)ldf((gp(g, esp) + 0x5c));
        /* 48442b fadd dword ptr [esp + 0x38] */
        const double t185 = R(t184 + (double)ldf((gp(g, esp) + 0x38)));
        /* 48442f fadd dword ptr [esp + 0x68] */
        const double t186 = R(t185 + (double)ldf((gp(g, esp) + 0x68)));
        /* 484433 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t186);
        /* 484436 add esp, 0x6c */
        const uint32_t t187 = (uint32_t)(esp + 0x6cu);
        esp = t187;
        /* 484439 ret  */
        esp += 4;
        goto out;
        L_4843db: COVX(0x4843db);
        /* 4843db push esi */
        const uint32_t t188 = esi;
        esp -= 4; wr32(gp(g, esp), t188);
        /* 4843dc mov ebx, edi */
        ebx = edi;
        /* 4843de call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x4843e3u, 0, 0);
        /* 4843e3 mov ebx, dword ptr [esp + 0x20] */
        ebx = rd32((gp(g, esp) + 0x20));
        /* 4843e7 add esp, 0x4 */
        const uint32_t t189 = (uint32_t)(esp + 0x4u);
        esp = t189;
        fl_z = t189 == 0; fl_s = ((int32_t)t189 < 0);
        goto L_4843ea;
        L_4843aa: COVX(0x4843aa);
        /* 4843aa fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)x[0]);
        goto L_4843ae;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_483e90_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_483e90(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_483e90(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x483E90U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_483e90(s, g, SELF, 2), body_483e90(s, g, SELF, 1)); } else body_483e90_pc53(s, g, SELF);
    return memory;
}
/* guest 0x483890 (x86c) */
static inline __attribute__((always_inline)) void body_483890(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_483890: COVX(0x483890);
        /* 483890 sub esp, 0x84 */
        const uint32_t t0 = (uint32_t)(esp - 0x84u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 483896 mov eax, dword ptr [esp + 0x88] */
        eax = rd32((gp(g, esp) + 0x88));
        /* 48389d mov ecx, dword ptr [eax + 0x34] */
        ecx = rd32((gp(g, eax) + 0x34));
        /* 4838a0 mov edx, dword ptr [esp + 0x90] */
        edx = rd32((gp(g, esp) + 0x90));
        /* 4838a7 mov eax, dword ptr [ecx + 0x2c] */
        eax = rd32((gp(g, ecx) + 0x2c));
        /* 4838aa push ebp */
        const uint32_t t2 = ebp;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 4838ab mov ebp, dword ptr [esp + 0x90] */
        ebp = rd32((gp(g, esp) + 0x90));
        /* 4838b2 fld dword ptr [ebp + 0x14] */
        const double t3 = (double)ldf((gp(g, ebp) + 0x14));
        /* 4838b5 push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 4838b6 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t3);
        /* 4838ba push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 4838bb mov edi, dword ptr [edx + 0x34] */
        edi = rd32((gp(g, edx) + 0x34));
        /* 4838be fld dword ptr [ebx + 0x14] */
        const double t6 = (double)ldf((gp(g, ebx) + 0x14));
        /* 4838c1 mov esi, dword ptr [edi + 0x2c] */
        esi = rd32((gp(g, edi) + 0x2c));
        /* 4838c4 fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t6);
        /* 4838c8 fld dword ptr [ebx + 0x18] */
        const double t7 = (double)ldf((gp(g, ebx) + 0x18));
        /* 4838cb lea edx, [esp + 0x54] */
        edx = (uint32_t)(esp + 0x54u);
        /* 4838cf mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 4838d3 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t7);
        /* 4838d7 push edx */
        const uint32_t t8 = edx;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 4838d8 mov eax, ebp */
        eax = ebp;
        /* 4838da mov dword ptr [esp + 0x20], ecx */
        wr32((gp(g, esp) + 0x20), ecx);
        /* 4838de mov dword ptr [esp + 0x18], edi */
        wr32((gp(g, esp) + 0x18), edi);
        /* 4838e2 mov dword ptr [esp + 0x1c], esi */
        wr32((gp(g, esp) + 0x1c), esi);
        /* 4838e6 call 0x47f020 */
        CALL(nh_47f020, 0x47f020u, 0x4838ebu, 0, 0);
        /* 4838eb add esp, 0x4 */
        const uint32_t t9 = (uint32_t)(esp + 0x4u);
        esp = t9;
        /* 4838ee lea eax, [esp + 0x3c] */
        eax = (uint32_t)(esp + 0x3cu);
        /* 4838f2 push eax */
        const uint32_t t10 = eax;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 4838f3 push ebx */
        const uint32_t t11 = ebx;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 4838f4 mov eax, edi */
        eax = edi;
        /* 4838f6 call 0x47f430 */
        CALL(nh_47f430, 0x47f430u, 0x4838fbu, 0, 0);
        /* 4838fb mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 4838ff lea ecx, [esp + 0x50] */
        ecx = (uint32_t)(esp + 0x50u);
        /* 483903 push ecx */
        const uint32_t t12 = ecx;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 483904 mov edi, ebx */
        edi = ebx;
        /* 483906 call 0x47f1c0 */
        CALL(nh_47f1c0, 0x47f1c0u, 0x48390bu, 0, 0);
        /* 48390b fld dword ptr [esp + 0x48] */
        const double t13 = (double)ldf((gp(g, esp) + 0x48));
        /* 48390f fld st(0) */
        /* 483911 add esp, 0xc */
        const uint32_t t14 = (uint32_t)(esp + 0xcu);
        esp = t14;
        /* 483914 fld dword ptr [esp + 0xc] */
        const double t15 = (double)ldf((gp(g, esp) + 0xc));
        /* 483918 lea edx, [esp + 0x48] */
        edx = (uint32_t)(esp + 0x48u);
        /* 48391c fld st(0) */
        /* 48391e lea eax, [esp + 0x78] */
        eax = (uint32_t)(esp + 0x78u);
        /* 483922 fmulp st(2), st */
        const double t16 = R(t13 * t15);
        /* 483924 lea ecx, [esp + 0x54] */
        ecx = (uint32_t)(esp + 0x54u);
        /* 483928 fld dword ptr [esp + 0x48] */
        const double t17 = (double)ldf((gp(g, esp) + 0x48));
        /* 48392c fld st(0) */
        /* 48392e fadd st, st(3) */
        const double t18 = R(t17 + t16);
        /* 483930 fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t18);
        /* 483934 fld dword ptr [esp + 0x40] */
        const double t19 = (double)ldf((gp(g, esp) + 0x40));
        /* 483938 fld st(0) */
        /* 48393a fmul st, st(3) */
        const double t20 = R(t19 * t15);
        /* 48393c fld dword ptr [esp + 0x4c] */
        const double t21 = (double)ldf((gp(g, esp) + 0x4c));
        /* 483940 fld st(0) */
        /* 483942 fadd st, st(2) */
        const double t22 = R(t21 + t20);
        /* 483944 fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t22);
        /* 483948 fld dword ptr [esp + 0x44] */
        const double t23 = (double)ldf((gp(g, esp) + 0x44));
        /* 48394c fmulp st(5), st */
        const double t24 = R(t15 * t23);
        /* 48394e fld dword ptr [esp + 0x50] */
        const double t25 = (double)ldf((gp(g, esp) + 0x50));
        /* 483952 fadd st, st(5) */
        const double t26 = R(t25 + t24);
        /* 483954 fstp dword ptr [esp + 0x68] */
        stf((gp(g, esp) + 0x68), (float)t26);
        /* 483958 fxch st(3) */
        /* 48395a fsubrp st(5), st */
        const double t27 = R(t17 - t16);
        /* 48395c fxch st(4) */
        /* 48395e fstp dword ptr [esp + 0x6c] */
        stf((gp(g, esp) + 0x6c), (float)t27);
        /* 483962 fxch st(1) */
        /* 483964 fsubrp st(3), st */
        const double t28 = R(t21 - t20);
        /* 483966 fxch st(2) */
        /* 483968 fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t28);
        /* 48396c fsubr dword ptr [esp + 0x50] */
        const double t29 = R((double)ldf((gp(g, esp) + 0x50)) - t24);
        /* 483970 fstp dword ptr [esp + 0x74] */
        stf((gp(g, esp) + 0x74), (float)t29);
        /* 483974 fld dword ptr [esp + 0x6c] */
        const double t30 = (double)ldf((gp(g, esp) + 0x6c));
        /* 483978 fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t30);
        /* 48397c fld dword ptr [esp + 0x70] */
        const double t31 = (double)ldf((gp(g, esp) + 0x70));
        /* 483980 fstp dword ptr [esp + 0x7c] */
        stf((gp(g, esp) + 0x7c), (float)t31);
        /* 483984 fld dword ptr [esp + 0x74] */
        const double t32 = (double)ldf((gp(g, esp) + 0x74));
        /* 483988 fstp dword ptr [esp + 0x80] */
        stf((gp(g, esp) + 0x80), (float)t32);
        /* 48398f fxch st(1) */
        /* 483991 fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)t13);
        /* 483998 fstp dword ptr [esp + 0x88] */
        stf((gp(g, esp) + 0x88), (float)t19);
        /* 48399f fld dword ptr [esp + 0x44] */
        const double t33 = (double)ldf((gp(g, esp) + 0x44));
        /* 4839a3 fstp dword ptr [esp + 0x8c] */
        stf((gp(g, esp) + 0x8c), (float)t33);
        /* 4839aa call 0x780720 */
        CALL(nh_780720, 0x780720u, 0x4839afu, 0, 1);
        /* 4839af fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 4839b3 fld dword ptr [esp + 0x60] */
        const double t34 = (double)ldf((gp(g, esp) + 0x60));
        /* 4839b7 fld dword ptr [esp + 0x48] */
        const double t35 = (double)ldf((gp(g, esp) + 0x48));
        /* 4839bb fld st(0) */
        /* 4839bd fsubp st(2), st */
        const double t36 = R(t34 - t35);
        /* 4839bf fxch st(1) */
        /* 4839c1 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t36);
        /* 4839c5 fld dword ptr [esp + 0x64] */
        const double t37 = (double)ldf((gp(g, esp) + 0x64));
        /* 4839c9 fld dword ptr [esp + 0x4c] */
        const double t38 = (double)ldf((gp(g, esp) + 0x4c));
        /* 4839cd fld st(0) */
        /* 4839cf fsubp st(2), st */
        const double t39 = R(t37 - t38);
        /* 4839d1 fxch st(1) */
        /* 4839d3 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t39);
        /* 4839d7 fld dword ptr [esp + 0x68] */
        const double t40 = (double)ldf((gp(g, esp) + 0x68));
        /* 4839db fld dword ptr [esp + 0x50] */
        const double t41 = (double)ldf((gp(g, esp) + 0x50));
        /* 4839df fld st(0) */
        /* 4839e1 fsubp st(2), st */
        const double t42 = R(t40 - t41);
        /* 4839e3 fxch st(1) */
        /* 4839e5 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t42);
        /* 4839e9 fld dword ptr [esp + 0x6c] */
        const double t43 = (double)ldf((gp(g, esp) + 0x6c));
        /* 4839ed fsub st, st(3) */
        const double t44 = R(t43 - t35);
        /* 4839ef fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t44);
        /* 4839f3 fld dword ptr [esp + 0x70] */
        const double t45 = (double)ldf((gp(g, esp) + 0x70));
        /* 4839f7 fsub st, st(2) */
        const double t46 = R(t45 - t38);
        /* 4839f9 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t46);
        /* 4839fd fld dword ptr [esp + 0x74] */
        const double t47 = (double)ldf((gp(g, esp) + 0x74));
        /* 483a01 fsub st, st(1) */
        const double t48 = R(t47 - t41);
        /* 483a03 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t48);
        /* 483a07 fld dword ptr [esp + 0x30] */
        const double t49 = (double)ldf((gp(g, esp) + 0x30));
        /* 483a0b fld dword ptr [esp + 0x20] */
        const double t50 = (double)ldf((gp(g, esp) + 0x20));
        /* 483a0f fld st(0) */
        /* 483a11 faddp st(2), st */
        const double t51 = R(t49 + t50);
        /* 483a13 fld dword ptr [esp + 0xc] */
        const double t52 = (double)ldf((gp(g, esp) + 0xc));
        /* 483a17 fcom st(2) */
        const unsigned t53 = cmpcc(t52, t51);
        /* 483a19 fnstsw ax */
        ax_sw = X86C_FNSTSW(t53, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483a1b test ah, 0x5 */
        /* 483a1e jp 0x483e56 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t52; const double n1_ = t50; const double n2_ = t51; const double n3_ = t41; const double n4_ = t38; const double n5_ = t35; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_483e56;
        }
        { const double n0_ = t52; const double n1_ = t50; const double n2_ = t51; const double n3_ = t41; const double n4_ = t38; const double n5_ = t35; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_483a24;
        L_483e56: COVX(0x483e56);
        /* 483e56 fstp st(5) */
        /* 483e58 fstp st(3) */
        /* 483e5a fstp st(1) */
        /* 483e5c fstp st(0) */
        /* 483e5e fstp st(0) */
        /* 483e60 pop edi */
        const uint32_t t54 = rd32(gp(g, esp));
        esp += 4;
        edi = t54;
        /* 483e61 pop esi */
        const uint32_t t55 = rd32(gp(g, esp));
        esp += 4;
        esi = t55;
        /* 483e62 pop ebp */
        const uint32_t t56 = rd32(gp(g, esp));
        esp += 4;
        ebp = t56;
        /* 483e63 add esp, 0x84 */
        const uint32_t t57 = (uint32_t)(esp + 0x84u);
        esp = t57;
        /* 483e69 ret  */
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_483a24: COVX(0x483a24);
        /* 483a24 fstp st(0) */
        /* 483a26 fld dword ptr [esp + 0x4c] */
        const double t58 = (double)ldf((gp(g, esp) + 0x4c));
        /* 483a2a fmul dword ptr [esp + 0x40] */
        const double t59 = R(t58 * (double)ldf((gp(g, esp) + 0x40)));
        /* 483a2e fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t59);
        /* 483a32 fld dword ptr [esp + 0x30] */
        const double t60 = (double)ldf((gp(g, esp) + 0x30));
        /* 483a36 fld dword ptr [esp + 0x48] */
        const double t61 = (double)ldf((gp(g, esp) + 0x48));
        /* 483a3a fmul dword ptr [esp + 0x3c] */
        const double t62 = R(t61 * (double)ldf((gp(g, esp) + 0x3c)));
        /* 483a3e fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t62);
        /* 483a42 fadd dword ptr [esp + 0x30] */
        const double t63 = R(t60 + (double)ldf((gp(g, esp) + 0x30)));
        /* 483a46 fld dword ptr [esp + 0x50] */
        const double t64 = (double)ldf((gp(g, esp) + 0x50));
        /* 483a4a fmul dword ptr [esp + 0x44] */
        const double t65 = R(t64 * (double)ldf((gp(g, esp) + 0x44)));
        /* 483a4e fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t65);
        /* 483a52 fadd dword ptr [esp + 0x30] */
        const double t66 = R(t63 + (double)ldf((gp(g, esp) + 0x30)));
        /* 483a56 fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t66);
        /* 483a5a fld dword ptr [esp + 0x30] */
        const double t67 = (double)ldf((gp(g, esp) + 0x30));
        /* 483a5e fcomp dword ptr [0x8af004] */
        const unsigned t68 = cmpcc(t67, (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 483a64 fnstsw ax */
        ax_sw = X86C_FNSTSW(t68, 5u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483a66 test ah, 0x5 */
        /* 483a69 jp 0x483ba6 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_483ba6;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_483a6f;
        L_483ba6: COVX(0x483ba6);
        /* 483ba6 fstp st(4) */
        /* 483ba8 fstp st(2) */
        /* 483baa fstp st(0) */
        /* 483bac fstp st(0) */
        /* 483bae fld dword ptr [esp + 0x40] */
        const double t69 = (double)ldf((gp(g, esp) + 0x40));
        /* 483bb2 fld st(0) */
        /* 483bb4 fld dword ptr [esp + 0x3c] */
        const double t70 = (double)ldf((gp(g, esp) + 0x3c));
        /* 483bb8 fld st(0) */
        /* 483bba fld dword ptr [esp + 0x44] */
        const double t71 = (double)ldf((gp(g, esp) + 0x44));
        /* 483bbe fld st(0) */
        /* 483bc0 fld st(2) */
        /* 483bc2 fmulp st(3), st */
        const double t72 = R(t70 * t70);
        /* 483bc4 fxch st(2) */
        /* 483bc6 fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t72);
        /* 483bca fld dword ptr [esp + 0x30] */
        const double t73 = (double)ldf((gp(g, esp) + 0x30));
        /* 483bce fld st(4) */
        /* 483bd0 fmulp st(5), st */
        const double t74 = R(t69 * t69);
        /* 483bd2 fxch st(4) */
        /* 483bd4 fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t74);
        /* 483bd8 fld dword ptr [esp + 0x30] */
        const double t75 = (double)ldf((gp(g, esp) + 0x30));
        /* 483bdc faddp st(4), st */
        const double t76 = R(t73 + t75);
        /* 483bde fld st(1) */
        /* 483be0 fmulp st(2), st */
        const double t77 = R(t71 * t71);
        /* 483be2 fxch st(1) */
        /* 483be4 fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t77);
        /* 483be8 fld dword ptr [esp + 0x30] */
        const double t78 = (double)ldf((gp(g, esp) + 0x30));
        /* 483bec faddp st(3), st */
        const double t79 = R(t76 + t78);
        /* 483bee fxch st(2) */
        /* 483bf0 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t79);
        /* 483bf4 fld st(3) */
        /* 483bf6 fmul st(0), st */
        const double t80 = R(x[0] * x[0]);
        /* 483bf8 fst qword ptr [esp + 0x30] */
        std_((gp(g, esp) + 0x30), t80);
        /* 483bfc fld dword ptr [esp + 0x14] */
        const double t81 = (double)ldf((gp(g, esp) + 0x14));
        /* 483c00 fcom st(1) */
        const unsigned t82 = cmpcc(t81, t80);
        /* 483c02 fnstsw ax */
        ax_sw = X86C_FNSTSW(t82, 6u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483c04 fstp st(1) */
        /* 483c06 test ah, 0x5 */
        /* 483c09 jp 0x483d39 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t81; const double n1_ = t70; const double n2_ = t71; const double n3_ = t69; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_483d39;
        }
        { const double n0_ = t81; const double n1_ = t70; const double n2_ = t71; const double n3_ = t69; const double n4_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_483c0f;
        L_483a6f: COVX(0x483a6f);
        /* 483a6f mov edi, dword ptr [esp + 0x9c] */
        edi = rd32((gp(g, esp) + 0x9c));
        /* 483a76 fstp st(0) */
        /* 483a78 mov edx, dword ptr [esp + 0x94] */
        edx = rd32((gp(g, esp) + 0x94));
        /* 483a7f push ebx */
        const uint32_t t83 = ebx;
        esp -= 4; wr32(gp(g, esp), t83);
        /* 483a80 push edi */
        const uint32_t t84 = edi;
        esp -= 4; wr32(gp(g, esp), t84);
        /* 483a81 push ebp */
        const uint32_t t85 = ebp;
        esp -= 4; wr32(gp(g, esp), t85);
        /* 483a82 push edx */
        const uint32_t t86 = edx;
        esp -= 4; wr32(gp(g, esp), t86);
        /* 483a83 call 0x47ec50 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        CALL(sub_47ec50, 0x47ec50u, 0x483a88u, 4, 4);
        /* 483a88 mov eax, dword ptr [esp + 0xa4] */
        eax = rd32((gp(g, esp) + 0xa4));
        /* 483a8f push eax */
        const uint32_t t87 = eax;
        esp -= 4; wr32(gp(g, esp), t87);
        /* 483a90 mov ecx, edi */
        ecx = edi;
        /* 483a92 mov eax, ebx */
        eax = ebx;
        /* 483a94 mov edi, ebp */
        edi = ebp;
        /* 483a96 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x483a9bu, 4, 4);
        /* 483a9b fld dword ptr [esp + 0x68] */
        const double t88 = (double)ldf((gp(g, esp) + 0x68));
        /* 483a9f fsubrp st(4), st */
        const double t89 = R(t88 - x[3]);
        /* 483aa1 or word ptr [esi + 0x4], 0x4 */
        const uint32_t t90 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x4u);
        wr16((gp(g, esi) + 0x4), t90);
        /* 483aa6 fxch st(3) */
        /* 483aa8 add esp, 0x14 */
        const uint32_t t91 = (uint32_t)(esp + 0x14u);
        esp = t91;
        /* 483aab lea eax, [esp + 0x20] */
        eax = (uint32_t)(esp + 0x20u);
        /* 483aaf fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t89);
        /* 483ab3 fld dword ptr [esp + 0x58] */
        const double t92 = (double)ldf((gp(g, esp) + 0x58));
        /* 483ab7 fsubrp st(2), st */
        const double t93 = R(t92 - x[2]);
        /* 483ab9 fxch st(1) */
        /* 483abb fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t93);
        /* 483abf fsubr dword ptr [esp + 0x5c] */
        const double t94 = R((double)ldf((gp(g, esp) + 0x5c)) - x[1]);
        /* 483ac3 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t94);
        /* 483ac7 fsub dword ptr [esp + 0xc] */
        const double t95 = R(x[0] - (double)ldf((gp(g, esp) + 0xc)));
        /* 483acb fsub qword ptr [0x905030] */
        const double t96 = R(t95 - ldd(g + (uint32_t)(0x905030u)));
        /* 483ad1 fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t96);
        /* 483ad5 call 0x77fc30 */
        CALL(nh_77fc30, 0x77fc30u, 0x483adau, 0, 1);
        /* 483ada fld dword ptr [0x8af004] */
        const double t97 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 483ae0 fucom st(1) */
        const unsigned t98 = cmpcc(t97, x[0]);
        /* 483ae2 fnstsw ax */
        ax_sw = X86C_FNSTSW(t98, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483ae4 fstp st(1) */
        /* 483ae6 test ah, 0x44 */
        /* 483ae9 jp 0x483aff */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t97; x[0] = n0_; }
        goto L_483aff;
        }
        { const double n0_ = t97; x[0] = n0_; }
        goto L_483aeb;
        L_483d39: COVX(0x483d39);
        /* 483d39 fstp st(0) */
        /* 483d3b lea eax, [esp + 0x48] */
        eax = (uint32_t)(esp + 0x48u);
        /* 483d3f fstp st(2) */
        /* 483d41 fstp st(2) */
        /* 483d43 fstp st(0) */
        /* 483d45 fstp st(0) */
        /* 483d47 call 0x780420 */
        CALL(nh_780420, 0x780420u, 0x483d4cu, 0, 1);
        /* 483d4c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 483d50 fld dword ptr [esp + 0x14] */
        const double t99 = (double)ldf((gp(g, esp) + 0x14));
        /* 483d54 fcom qword ptr [esp + 0x30] */
        const unsigned t100 = cmpcc(t99, ldd((gp(g, esp) + 0x30)));
        /* 483d58 fnstsw ax */
        ax_sw = X86C_FNSTSW(t100, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483d5a test ah, 0x5 */
        /* 483d5d jp 0x483e72 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t99; x[0] = n0_; }
        goto L_483e72;
        }
        { const double n0_ = t99; x[0] = n0_; }
        goto L_483d63;
        L_483c0f: COVX(0x483c0f);
        /* 483c0f mov edi, dword ptr [esp + 0x9c] */
        edi = rd32((gp(g, esp) + 0x9c));
        /* 483c16 mov ecx, dword ptr [esp + 0x94] */
        ecx = rd32((gp(g, esp) + 0x94));
        /* 483c1d push ebx */
        const uint32_t t101 = ebx;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 483c1e push edi */
        const uint32_t t102 = edi;
        esp -= 4; wr32(gp(g, esp), t102);
        /* 483c1f push ebp */
        const uint32_t t103 = ebp;
        esp -= 4; wr32(gp(g, esp), t103);
        /* 483c20 push ecx */
        const uint32_t t104 = ecx;
        esp -= 4; wr32(gp(g, esp), t104);
        /* 483c21 call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x483c26u, 5, 5);
        /* 483c26 mov edx, dword ptr [esp + 0xa4] */
        edx = rd32((gp(g, esp) + 0xa4));
        /* 483c2d mov ecx, edi */
        ecx = edi;
        /* 483c2f push edx */
        const uint32_t t105 = edx;
        esp -= 4; wr32(gp(g, esp), t105);
        /* 483c30 mov eax, ebx */
        eax = ebx;
        /* 483c32 mov edi, ebp */
        edi = ebp;
        /* 483c34 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x483c39u, 5, 5);
        /* 483c39 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 483c3d add esp, 0x14 */
        const uint32_t t106 = (uint32_t)(esp + 0x14u);
        esp = t106;
        /* 483c40 mov edi, ebx */
        edi = ebx;
        /* 483c42 mov ecx, esi */
        ecx = esi;
        /* 483c44 mov edx, ebp */
        edx = ebp;
        /* 483c46 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x483c4bu, 5, 5);
        /* 483c4b test eax, eax */
        const uint32_t t107 = (eax & eax);
        /* 483c4d je 0x483e6a */
        if (t107 == 0) {
        fl_z = t107 == 0; fl_s = ((int32_t)t107 < 0);
        goto L_483e6a;
        }
        fl_z = t107 == 0; fl_s = ((int32_t)t107 < 0);
        goto L_483c53;
        L_483aff: COVX(0x483aff);
        /* 483aff fstp st(0) */
        /* 483b01 lea esi, [esp + 0x20] */
        esi = (uint32_t)(esp + 0x20u);
        /* 483b05 call 0x77f3a0 */
        CALL(nh_77f3a0, 0x77f3a0u, 0x483b0au, 0, 1);
        /* 483b0a fstp st(0) */
        /* 483b0c mov esi, dword ptr [esp + 0x18] */
        esi = rd32((gp(g, esp) + 0x18));
        goto L_483b10;
        L_483aeb: COVX(0x483aeb);
        /* 483aeb fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)x[0]);
        /* 483aef fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 483af3 fld dword ptr [0xb5d144] */
        const double t108 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 483af9 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t108);
        /* 483afd jmp 0x483b10 */
        goto L_483b10;
        L_483e72: COVX(0x483e72);
        /* 483e72 pop edi */
        const uint32_t t109 = rd32(gp(g, esp));
        esp += 4;
        edi = t109;
        /* 483e73 fstp st(0) */
        /* 483e75 fld dword ptr [esp + 0x8] */
        const double t110 = (double)ldf((gp(g, esp) + 0x8));
        /* 483e79 pop esi */
        const uint32_t t111 = rd32(gp(g, esp));
        esp += 4;
        esi = t111;
        /* 483e7a pop ebp */
        const uint32_t t112 = rd32(gp(g, esp));
        esp += 4;
        ebp = t112;
        /* 483e7b add esp, 0x84 */
        const uint32_t t113 = (uint32_t)(esp + 0x84u);
        esp = t113;
        /* 483e81 ret  */
        { const double n0_ = t110; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_483d63: COVX(0x483d63);
        /* 483d63 mov edi, dword ptr [esp + 0x9c] */
        edi = rd32((gp(g, esp) + 0x9c));
        /* 483d6a mov eax, dword ptr [esp + 0x94] */
        eax = rd32((gp(g, esp) + 0x94));
        /* 483d71 push ebx */
        const uint32_t t114 = ebx;
        esp -= 4; wr32(gp(g, esp), t114);
        /* 483d72 push edi */
        const uint32_t t115 = edi;
        esp -= 4; wr32(gp(g, esp), t115);
        /* 483d73 push ebp */
        const uint32_t t116 = ebp;
        esp -= 4; wr32(gp(g, esp), t116);
        /* 483d74 push eax */
        const uint32_t t117 = eax;
        esp -= 4; wr32(gp(g, esp), t117);
        /* 483d75 call 0x47ec50 */
        CALL(sub_47ec50, 0x47ec50u, 0x483d7au, 1, 1);
        /* 483d7a mov ecx, dword ptr [esp + 0xa4] */
        ecx = rd32((gp(g, esp) + 0xa4));
        /* 483d81 push ecx */
        const uint32_t t118 = ecx;
        esp -= 4; wr32(gp(g, esp), t118);
        /* 483d82 mov ecx, edi */
        ecx = edi;
        /* 483d84 mov eax, ebx */
        eax = ebx;
        /* 483d86 mov edi, ebp */
        edi = ebp;
        /* 483d88 call 0x47ebb0 */
        CALL(sub_47ebb0, 0x47ebb0u, 0x483d8du, 1, 1);
        /* 483d8d mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 483d91 add esp, 0x14 */
        const uint32_t t119 = (uint32_t)(esp + 0x14u);
        esp = t119;
        /* 483d94 mov edi, ebx */
        edi = ebx;
        /* 483d96 mov ecx, esi */
        ecx = esi;
        /* 483d98 mov edx, ebp */
        edx = ebp;
        /* 483d9a call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x483d9fu, 1, 1);
        /* 483d9f test eax, eax */
        const uint32_t t120 = (eax & eax);
        /* 483da1 je 0x483e72 */
        if (t120 == 0) {
        fl_z = t120 == 0; fl_s = ((int32_t)t120 < 0);
        goto L_483e72;
        }
        fl_z = t120 == 0; fl_s = ((int32_t)t120 < 0);
        goto L_483da7;
        L_483e6a: COVX(0x483e6a);
        /* 483e6a fstp st(0) */
        /* 483e6c fstp st(2) */
        { const double n0_ = x[2]; const double n2_ = x[4]; x[0] = n0_; x[2] = n2_; }
        goto L_483e6e;
        L_483c53: COVX(0x483c53);
        /* 483c53 fxch st(1) */
        /* 483c55 fchs  */
        const double t121 = -x[1];
        /* 483c57 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t121);
        /* 483c5b fxch st(2) */
        /* 483c5d fchs  */
        const double t122 = -x[3];
        /* 483c5f fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t122);
        /* 483c63 fchs  */
        const double t123 = -x[2];
        /* 483c65 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t123);
        /* 483c69 fld dword ptr [0x8af004] */
        const double t124 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 483c6f fcom st(1) */
        const unsigned t125 = cmpcc(t124, x[0]);
        /* 483c71 fnstsw ax */
        ax_sw = X86C_FNSTSW(t125, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483c73 test ah, 0x5 */
        /* 483c76 jp 0x483c7c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t124; const double n1_ = x[0]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_483c7c;
        }
        { const double n0_ = t124; const double n1_ = x[0]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_483c78;
        L_483b10: COVX(0x483b10);
        /* 483b10 fld dword ptr [esp + 0x30] */
        const double t126 = (double)ldf((gp(g, esp) + 0x30));
        /* 483b14 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 483b18 fld st(0) */
        /* 483b1a mov edi, ebx */
        edi = ebx;
        /* 483b1c fmul dword ptr [esp + 0x20] */
        const double t127 = R(t126 * (double)ldf((gp(g, esp) + 0x20)));
        /* 483b20 mov ecx, esi */
        ecx = esi;
        /* 483b22 mov edx, ebp */
        edx = ebp;
        /* 483b24 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t127);
        /* 483b28 fld st(0) */
        /* 483b2a fmul dword ptr [esp + 0x24] */
        const double t128 = R(t126 * (double)ldf((gp(g, esp) + 0x24)));
        /* 483b2e fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t128);
        /* 483b32 fmul dword ptr [esp + 0x28] */
        const double t129 = R(t126 * (double)ldf((gp(g, esp) + 0x28)));
        /* 483b36 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t129);
        /* 483b3a call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x483b3fu, 0, 0);
        /* 483b3f fld dword ptr [esp + 0x28] */
        const double t130 = (double)ldf((gp(g, esp) + 0x28));
        /* 483b43 fld dword ptr [esp + 0x24] */
        const double t131 = (double)ldf((gp(g, esp) + 0x24));
        /* 483b47 fld dword ptr [esp + 0x20] */
        const double t132 = (double)ldf((gp(g, esp) + 0x20));
        /* 483b4b test eax, eax */
        const uint32_t t133 = (eax & eax);
        /* 483b4d je 0x483b6b */
        if (t133 == 0) {
        { const double n0_ = t132; const double n1_ = t131; const double n2_ = t130; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t133 == 0; fl_s = ((int32_t)t133 < 0);
        goto L_483b6b;
        }
        { const double n0_ = t132; const double n1_ = t131; const double n2_ = t130; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t133 == 0; fl_s = ((int32_t)t133 < 0);
        goto L_483b4f;
        L_483da7: COVX(0x483da7);
        /* 483da7 fld dword ptr [esp + 0x48] */
        const double t134 = (double)ldf((gp(g, esp) + 0x48));
        /* 483dab fchs  */
        const double t135 = -t134;
        /* 483dad fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t135);
        /* 483db1 fld dword ptr [esp + 0x4c] */
        const double t136 = (double)ldf((gp(g, esp) + 0x4c));
        /* 483db5 fchs  */
        const double t137 = -t136;
        /* 483db7 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t137);
        /* 483dbb fld dword ptr [esp + 0x50] */
        const double t138 = (double)ldf((gp(g, esp) + 0x50));
        /* 483dbf fchs  */
        const double t139 = -t138;
        /* 483dc1 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t139);
        /* 483dc5 fld dword ptr [0x8af004] */
        const double t140 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 483dcb fcom st(1) */
        const unsigned t141 = cmpcc(t140, x[0]);
        /* 483dcd fnstsw ax */
        ax_sw = X86C_FNSTSW(t141, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483dcf test ah, 0x5 */
        /* 483dd2 jp 0x483dd8 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t140; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_483dd8;
        }
        { const double n0_ = t140; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_483dd4;
        L_483e6e: COVX(0x483e6e);
        /* 483e6e fstp st(2) */
        /* 483e70 fstp st(0) */
        goto L_483e72;
        L_483c7c: COVX(0x483c7c);
        /* 483c7c fstp st(1) */
        { const double n1_ = x[2]; x[1] = n1_; }
        goto L_483c7e;
        L_483c78: COVX(0x483c78);
        /* 483c78 fstp st(0) */
        /* 483c7a jmp 0x483c7e */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_483c7e;
        L_483b6b: COVX(0x483b6b);
        /* 483b6b mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 483b6f mov edi, ebp */
        edi = ebp;
        /* 483b71 mov edx, ebx */
        edx = ebx;
        /* 483b73 mov eax, esi */
        eax = esi;
        /* 483b75 call 0x47eb30 */
        CALL(sub_47eb30, 0x47eb30u, 0x483b7au, 3, 3);
        /* 483b7a test eax, eax */
        const uint32_t t142 = (eax & eax);
        /* 483b7c je 0x483e6e */
        if (t142 == 0) {
        fl_z = t142 == 0; fl_s = ((int32_t)t142 < 0);
        goto L_483e6e;
        }
        fl_z = t142 == 0; fl_s = ((int32_t)t142 < 0);
        goto L_483b82;
        L_483b4f: COVX(0x483b4f);
        /* 483b4f mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 483b53 fld dword ptr [eax + 0x14] */
        const double t143 = (double)ldf((gp(g, eax) + 0x14));
        /* 483b56 fadd st, st(1) */
        const double t144 = R(t143 + x[0]);
        /* 483b58 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t144);
        /* 483b5b fld dword ptr [eax + 0x18] */
        const double t145 = (double)ldf((gp(g, eax) + 0x18));
        /* 483b5e fadd st, st(2) */
        const double t146 = R(t145 + x[1]);
        /* 483b60 fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t146);
        /* 483b63 fld dword ptr [eax + 0x1c] */
        const double t147 = (double)ldf((gp(g, eax) + 0x1c));
        /* 483b66 fadd st, st(3) */
        const double t148 = R(t147 + x[2]);
        /* 483b68 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t148);
        goto L_483b6b;
        L_483dd8: COVX(0x483dd8);
        /* 483dd8 fstp st(1) */
        goto L_483dda;
        L_483dd4: COVX(0x483dd4);
        /* 483dd4 fstp st(0) */
        /* 483dd6 jmp 0x483dda */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_483dda;
        L_483c7e: COVX(0x483c7e);
        /* 483c7e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 483c82 fstp qword ptr [esp + 0x20] */
        std_((gp(g, esp) + 0x20), x[1]);
        /* 483c86 fld dword ptr [esp + 0x14] */
        const double t149 = (double)ldf((gp(g, esp) + 0x14));
        /* 483c8a call 0x8290a0 */
        { const double n0_ = t149; x[0] = n0_; }
        CALL(sub_8290a0, 0x8290a0u, 0x483c8fu, 1, 1);
        /* 483c8f fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)x[0]);
        /* 483c93 fld dword ptr [esp + 0x30] */
        const double t150 = (double)ldf((gp(g, esp) + 0x30));
        /* 483c97 lea eax, [esp + 0x3c] */
        eax = (uint32_t)(esp + 0x3cu);
        /* 483c9b fsubr qword ptr [esp + 0x20] */
        const double t151 = R(ldd((gp(g, esp) + 0x20)) - t150);
        /* 483c9f fsub qword ptr [0x905030] */
        const double t152 = R(t151 - ldd(g + (uint32_t)(0x905030u)));
        /* 483ca5 fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t152);
        /* 483ca9 call 0x77fc30 */
        CALL(nh_77fc30, 0x77fc30u, 0x483caeu, 0, 1);
        /* 483cae fld dword ptr [0x8af004] */
        const double t153 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 483cb4 fucom st(1) */
        const unsigned t154 = cmpcc(t153, x[0]);
        /* 483cb6 fnstsw ax */
        ax_sw = X86C_FNSTSW(t154, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483cb8 fstp st(1) */
        /* 483cba test ah, 0x44 */
        /* 483cbd jp 0x483cd3 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t153; x[0] = n0_; }
        goto L_483cd3;
        }
        { const double n0_ = t153; x[0] = n0_; }
        goto L_483cbf;
        L_483b82: COVX(0x483b82);
        /* 483b82 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 483b86 fsubr dword ptr [eax + 0x14] */
        const double t155 = R((double)ldf((gp(g, eax) + 0x14)) - x[0]);
        /* 483b89 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t155);
        /* 483b8c fsubr dword ptr [eax + 0x18] */
        const double t156 = R((double)ldf((gp(g, eax) + 0x18)) - x[1]);
        /* 483b8f fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t156);
        /* 483b92 fsubr dword ptr [eax + 0x1c] */
        const double t157 = R((double)ldf((gp(g, eax) + 0x1c)) - x[2]);
        /* 483b95 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t157);
        /* 483b98 fld dword ptr [esp + 0xc] */
        const double t158 = (double)ldf((gp(g, esp) + 0xc));
        /* 483b9c pop edi */
        const uint32_t t159 = rd32(gp(g, esp));
        esp += 4;
        edi = t159;
        /* 483b9d pop esi */
        const uint32_t t160 = rd32(gp(g, esp));
        esp += 4;
        esi = t160;
        /* 483b9e pop ebp */
        const uint32_t t161 = rd32(gp(g, esp));
        esp += 4;
        ebp = t161;
        /* 483b9f add esp, 0x84 */
        const uint32_t t162 = (uint32_t)(esp + 0x84u);
        esp = t162;
        /* 483ba5 ret  */
        { const double n0_ = t158; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
        L_483dda: COVX(0x483dda);
        /* 483dda fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 483dde fld dword ptr [esp + 0x20] */
        const double t163 = (double)ldf((gp(g, esp) + 0x20));
        /* 483de2 fstp qword ptr [esp + 0x20] */
        std_((gp(g, esp) + 0x20), t163);
        /* 483de6 fld dword ptr [esp + 0x14] */
        const double t164 = (double)ldf((gp(g, esp) + 0x14));
        /* 483dea call 0x8290a0 */
        { const double n0_ = t164; x[0] = n0_; }
        CALL(sub_8290a0, 0x8290a0u, 0x483defu, 1, 1);
        /* 483def fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)x[0]);
        /* 483df3 fld dword ptr [esp + 0x30] */
        const double t165 = (double)ldf((gp(g, esp) + 0x30));
        /* 483df7 lea eax, [esp + 0x3c] */
        eax = (uint32_t)(esp + 0x3cu);
        /* 483dfb fsubr qword ptr [esp + 0x20] */
        const double t166 = R(ldd((gp(g, esp) + 0x20)) - t165);
        /* 483dff fsub qword ptr [0x905030] */
        const double t167 = R(t166 - ldd(g + (uint32_t)(0x905030u)));
        /* 483e05 fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t167);
        /* 483e09 call 0x77fc30 */
        CALL(nh_77fc30, 0x77fc30u, 0x483e0eu, 0, 1);
        /* 483e0e fld dword ptr [0x8af004] */
        const double t168 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 483e14 fucom st(1) */
        const unsigned t169 = cmpcc(t168, x[0]);
        /* 483e16 fnstsw ax */
        ax_sw = X86C_FNSTSW(t169, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 483e18 fstp st(1) */
        /* 483e1a test ah, 0x44 */
        /* 483e1d jp 0x483e3b */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t168; x[0] = n0_; }
        goto L_483e3b;
        }
        { const double n0_ = t168; x[0] = n0_; }
        goto L_483e1f;
        L_483cd3: COVX(0x483cd3);
        /* 483cd3 fstp st(0) */
        /* 483cd5 lea esi, [esp + 0x3c] */
        esi = (uint32_t)(esp + 0x3cu);
        /* 483cd9 call 0x77f3a0 */
        CALL(nh_77f3a0, 0x77f3a0u, 0x483cdeu, 0, 1);
        /* 483cde fstp st(0) */
        /* 483ce0 mov esi, dword ptr [esp + 0x18] */
        esi = rd32((gp(g, esp) + 0x18));
        goto L_483ce4;
        L_483cbf: COVX(0x483cbf);
        /* 483cbf fst dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)x[0]);
        /* 483cc3 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)x[0]);
        /* 483cc7 fld dword ptr [0xb5d144] */
        const double t170 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 483ccd fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t170);
        /* 483cd1 jmp 0x483ce4 */
        goto L_483ce4;
        L_483e3b: COVX(0x483e3b);
        /* 483e3b fstp st(0) */
        /* 483e3d lea esi, [esp + 0x3c] */
        esi = (uint32_t)(esp + 0x3cu);
        /* 483e41 call 0x77f3a0 */
        CALL(nh_77f3a0, 0x77f3a0u, 0x483e46u, 0, 1);
        /* 483e46 fstp st(0) */
        /* 483e48 mov esi, dword ptr [esp + 0x18] */
        esi = rd32((gp(g, esp) + 0x18));
        /* 483e4c or word ptr [esi + 0x4], 0x8 */
        const uint32_t t171 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x8u);
        wr16((gp(g, esi) + 0x4), t171);
        /* 483e51 jmp 0x483ce9 */
        fl_z = t171 == 0; fl_s = ((int32_t)t171 < 0);
        goto L_483ce9;
        L_483e1f: COVX(0x483e1f);
        /* 483e1f or word ptr [esi + 0x4], 0x8 */
        const uint32_t t172 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x8u);
        wr16((gp(g, esi) + 0x4), t172);
        /* 483e24 fst dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)x[0]);
        /* 483e28 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)x[0]);
        /* 483e2c fld dword ptr [0xb5d144] */
        const double t173 = (double)ldf(g + (uint32_t)(0xb5d144u));
        /* 483e32 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t173);
        /* 483e36 jmp 0x483ce9 */
        fl_z = t172 == 0; fl_s = ((int32_t)t172 < 0);
        goto L_483ce9;
        L_483ce4: COVX(0x483ce4);
        /* 483ce4 or word ptr [esi + 0x4], 0x2 */
        const uint32_t t174 = (uint32_t)(rd16z((gp(g, esi) + 0x4)) | 0x2u);
        wr16((gp(g, esi) + 0x4), t174);
        fl_z = t174 == 0; fl_s = ((int32_t)t174 < 0);
        goto L_483ce9;
        L_483ce9: COVX(0x483ce9);
        /* 483ce9 fld dword ptr [esp + 0x30] */
        const double t175 = (double)ldf((gp(g, esp) + 0x30));
        /* 483ced mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 483cf1 fld st(0) */
        /* 483cf3 fmul dword ptr [esp + 0x3c] */
        const double t176 = R(t175 * (double)ldf((gp(g, esp) + 0x3c)));
        /* 483cf7 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t176);
        /* 483cfb fld st(0) */
        /* 483cfd fmul dword ptr [esp + 0x40] */
        const double t177 = R(t175 * (double)ldf((gp(g, esp) + 0x40)));
        /* 483d01 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t177);
        /* 483d05 fmul dword ptr [esp + 0x44] */
        const double t178 = R(t175 * (double)ldf((gp(g, esp) + 0x44)));
        /* 483d09 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t178);
        /* 483d0d fld dword ptr [eax + 0x14] */
        const double t179 = (double)ldf((gp(g, eax) + 0x14));
        /* 483d10 fadd dword ptr [esp + 0x3c] */
        const double t180 = R(t179 + (double)ldf((gp(g, esp) + 0x3c)));
        /* 483d14 fstp dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)t180);
        /* 483d17 fld dword ptr [eax + 0x18] */
        const double t181 = (double)ldf((gp(g, eax) + 0x18));
        /* 483d1a fadd dword ptr [esp + 0x40] */
        const double t182 = R(t181 + (double)ldf((gp(g, esp) + 0x40)));
        /* 483d1e fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t182);
        /* 483d21 fld dword ptr [eax + 0x1c] */
        const double t183 = (double)ldf((gp(g, eax) + 0x1c));
        /* 483d24 fadd dword ptr [esp + 0x44] */
        const double t184 = R(t183 + (double)ldf((gp(g, esp) + 0x44)));
        /* 483d28 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t184);
        /* 483d2b fld dword ptr [esp + 0xc] */
        const double t185 = (double)ldf((gp(g, esp) + 0xc));
        /* 483d2f pop edi */
        const uint32_t t186 = rd32(gp(g, esp));
        esp += 4;
        edi = t186;
        /* 483d30 pop esi */
        const uint32_t t187 = rd32(gp(g, esp));
        esp += 4;
        esi = t187;
        /* 483d31 pop ebp */
        const uint32_t t188 = rd32(gp(g, esp));
        esp += 4;
        ebp = t188;
        /* 483d32 add esp, 0x84 */
        const uint32_t t189 = (uint32_t)(esp + 0x84u);
        esp = t189;
        /* 483d38 ret  */
        { const double n0_ = t185; x[0] = n0_; }
        X86C_RET_ST(1);
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_483890_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_483890(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_483890(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x483890U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_COLL2, body_483890(s, g, SELF, 2), body_483890(s, g, SELF, 1)); } else body_483890_pc53(s, g, SELF);
    return memory;
}
gfn tsx_480c50;   /* the translated handler (renamed) */
void *sub_480c50(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_coll_resp2;
    if (!m_) return tsx_480c50(state, pc, memory);   /* key off: one load, a test, a tail branch */
    CR2_COUNT(0);
    if (m_ & 2) return cr2_verify((u8 *)state, pc, (u8 *)memory, nh_480c50, tsx_480c50);
    return nh_480c50(state, pc, memory);
}
gfn tsx_47ffc0;   /* the translated handler (renamed) */
void *sub_47ffc0(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_coll_resp2;
    if (!m_) return tsx_47ffc0(state, pc, memory);   /* key off: one load, a test, a tail branch */
    CR2_COUNT(1);
    if (m_ & 2) return cr2_verify((u8 *)state, pc, (u8 *)memory, nh_47ffc0, tsx_47ffc0);
    return nh_47ffc0(state, pc, memory);
}
gfn tsx_47f920;   /* the translated handler (renamed) */
void *sub_47f920(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_coll_resp2;
    if (!m_) return tsx_47f920(state, pc, memory);   /* key off: one load, a test, a tail branch */
    CR2_COUNT(2);
    if (m_ & 2) return cr2_verify((u8 *)state, pc, (u8 *)memory, nh_47f920, tsx_47f920);
    return nh_47f920(state, pc, memory);
}
gfn tsx_483450;   /* the translated handler (renamed) */
void *sub_483450(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_coll_resp2;
    if (!m_) return tsx_483450(state, pc, memory);   /* key off: one load, a test, a tail branch */
    CR2_COUNT(3);
    if (m_ & 2) return cr2_verify((u8 *)state, pc, (u8 *)memory, nh_483450, tsx_483450);
    return nh_483450(state, pc, memory);
}
gfn tsx_484460;   /* the translated handler (renamed) */
void *sub_484460(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_coll_resp2;
    if (!m_) return tsx_484460(state, pc, memory);   /* key off: one load, a test, a tail branch */
    CR2_COUNT(4);
    if (m_ & 2) return cr2_verify((u8 *)state, pc, (u8 *)memory, nh_484460, tsx_484460);
    return nh_484460(state, pc, memory);
}
gfn tsx_484a90;   /* the translated handler (renamed) */
void *sub_484a90(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_coll_resp2;
    if (!m_) return tsx_484a90(state, pc, memory);   /* key off: one load, a test, a tail branch */
    CR2_COUNT(5);
    if (m_ & 2) return cr2_verify((u8 *)state, pc, (u8 *)memory, nh_484a90, tsx_484a90);
    return nh_484a90(state, pc, memory);
}
gfn tsx_483e90;   /* the translated handler (renamed) */
void *sub_483e90(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_coll_resp2;
    if (!m_) return tsx_483e90(state, pc, memory);   /* key off: one load, a test, a tail branch */
    CR2_COUNT(6);
    if (m_ & 2) return cr2_verify((u8 *)state, pc, (u8 *)memory, nh_483e90, tsx_483e90);
    return nh_483e90(state, pc, memory);
}
gfn tsx_483890;   /* the translated handler (renamed) */
void *sub_483890(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_coll_resp2;
    if (!m_) return tsx_483890(state, pc, memory);   /* key off: one load, a test, a tail branch */
    CR2_COUNT(7);
    if (m_ & 2) return cr2_verify((u8 *)state, pc, (u8 *)memory, nh_483890, tsx_483890);
    return nh_483890(state, pc, memory);
}
