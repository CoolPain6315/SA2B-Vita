/* sa2v_collresp.c: exact native of the item-response miss path 0x485620 -> 0x483170 (Phase 5 collision helper,
 * 2026-10-28, branch p5-coll; docs/PHASE5_COLLISION_CENSUS.md section 5 part 1, work/phase5/RESULT.md).
 *
 * Why (VERIFIED host census, docs/PHASE5_COLLISION_CENSUS.md section 2): in City Escape's car windows ~170-600 item
 * responses per tick go 0x485620 (jump table on the item types) -> 0x483170 -> 2 x 0x47F020 (item centres) and leave
 * 0x483170 at once ("centres too far apart"), all translated x87 code (Vita ESTIMATE ~5.4 us each). The earlier
 * coll_nat bit 4 skipped only type (7,0) with a margin and still made the last skipped response of every pair test
 * for real ("flush", half of them).
 *
 * Key: run.cfg coll_resp= (host env SA2V_COLL_RESP), default 0 = the translated 0x485620 (linked renamed tsx_485620),
 * unchanged: one load and a branch per call. coll_resp=1: for an A item of type 0 or 7 against a B item of type 0 (the
 * two jump-table routes to 0x483170, VERIFIED from the tables at 0x4857E4 / 0x485808 / 0x485830) whose two centres
 * come from 0x47F020's flag-20h path (the item's own vector at +8), the response runs here:
 *   - the generated body below is the guest's own instruction sequence of that path, translated by x86c
 *     (tools/x87sem/x86c, unchanged) from a listing built by tools/coll5/gen_resp.sh: 0x485620's prologue and the
 *     dispatch's register effect (ECX = the B type), 0x48564D, 0x483170 up to its early-exit test, 0x47F020's flag-20h
 *     path inlined at both calls (CALL = push of the return address, RET = ESP + 4: the same stack bytes), the early
 *     exit 0x483441 and 0x485657. Every guest store (stack frames of the three functions, the centres, the radii,
 *     the double S at [ESP + 20h]), the x87 arithmetic (R(): PC24 rounding as the translated code), FCOM + FNSTSW
 *     (AX image and status word as the translated code builds them), EAX / ECX / EDX / EBX / ESI / EDI / EBP / ESP and
 *     the TOP are as on x86. No margin: the decision is the guest's own compare on the same values.
 *   - anything else leaves the body before it changes any register or the x87 state ("bail", nothing but guest
 *     stack bytes below ESP written, which the translated call then writes again with the same values, and the x87
 *     condition-code bytes, which its FCOM rewrites): the hit path (centres closer than the radii: 0x47EC50 ...),
 *     an item without flag 20h (0x47F020's matrix or 8000h path), an unordered compare (a NaN distance or radius sum:
 *     the translated code then makes the NaN stores itself, so even NaN payload and sign bits are as the translated
 *     code's) and the other type pairs go to tsx_485620 with the registers and the x87 state of the call.
 * Not reproduced (dead after the return, as in the other x86c natives): the integer flags, FOP/FIP, the tag word, the
 * values left in the x87 registers above TOP. */
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "sa2v_tp.h"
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
#  define N_FSB (VITA_DSBASE - 16)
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
#endif

typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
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
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
/* PC24 rounding of a double result exactly as the translated code does it (same as sa2v_collnat.c) */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static inline __attribute__((always_inline)) double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return r24_wide(v);
}
#define R(x) (p24 ? r24(x) : (x))

#ifndef COVX
#define COVX(a)                 /* a coverage hook for the difftest (empty in the game) */
#endif
#define X86C_PROLOGUE_N(din) \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (((unsigned)sw0 >> 11) + (din)) & 7u; unsigned top_out = top0; \
    uint32_t swbase = sw0 & ~0x3800u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; (void)SELF;
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top_out << 11)); memcpy(s + N_SW, &sw_, 2); }
/* Remill state outside offsets_*.h: the x87 status flags FCOM sets and FNSTSW copies (FPUStatusFlags, bytes c0 1,
 * c1 3, c2 5, c3 7, pe 9, ue 11, oe 13, ze 15, de 17, ie 19, 32 bytes before the FXSAVE area) */
#define N_SWF (N_CW - 32)
_Static_assert(N_SWF == (N_ST0 & ~15) + 256, "x87 status flags follow the x87 stack and MMX");
/* FCOM/FUCOM (condition codes fcc as cmpcc gives them) + FNSTSW as the translated code does them (as sa2v_collnat.c) */
#define X86C_FNSTSW(fcc, d) ({ \
        u8 *f_ = s + N_SWF; const unsigned c_ = (fcc); \
        f_[1] = (u8)((c_ >> 8) & 1u); f_[5] = (u8)((c_ >> 10) & 1u); f_[7] = (u8)((c_ >> 14) & 1u); \
        const uint32_t i_ = (swbase & 0x80C0u) | c_ | (f_[3] & 1u) << 9 | (f_[9] & 1u) << 5 | (f_[11] & 1u) << 4 | \
            (f_[13] & 1u) << 3 | (f_[15] & 1u) << 2 | (f_[17] & 1u) << 1 | (f_[19] & 1u); \
        swbase = i_; i_ | (((top0 - (d)) & 7u) << 11); })

gfn tsx_485620;      /* the translated body (renamed) */
int sa2v_coll_resp;  /* run.cfg coll_resp= (main.c) / host env SA2V_COLL_RESP: 1 = the native miss path */
uint64_t cr_calls, cr_native, cr_bail;   /* host statistics (NCOUNT: compiled out on the Vita) */
#if !defined(__arm__)
/* Host-only check on real game data (SA2V_COLL_VERIFY=1; not compiled for the Vita): every native miss path is made
 * again by the translated response from the same inputs (registers, x87 state and the guest stack window below ESP
 * restored), the game goes on with the translated results, and the two results must be equal: eight registers, the
 * status word (TOP, condition codes, flags), the x87 flag bytes C1 / PE..IE, and every byte of the stack window. */
#include <stdio.h>
#include <stdlib.h>
static int cr_von, cr_ton; uint64_t cr_vchecked, cr_vfail;
enum { CR_WIN = 0x200 };
static int nat_485620(u8 *s, u8 *g);
static void *cr_verify(u8 *s, u8 *g, uint32_t pc) {
    static const unsigned o[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    const uint32_t esp = rd32(s + N_ESP);
    uint32_t r0[8], r1[8]; u8 fx0[20], fx1[20], st0[8 * 16], w0[CR_WIN + 8], w1[CR_WIN + 8]; uint16_t sw0, sw1;
    for (int i = 0; i < 8; i++) r0[i] = rd32(s + o[i]);
    memcpy(fx0, s + N_SWF, 20); memcpy(st0, s + N_ST0, sizeof st0); memcpy(&sw0, s + N_SW, 2);
    memcpy(w0, g + esp - CR_WIN, sizeof w0);
    if (!nat_485620(s, g)) { NCOUNT(cr_bail); return tsx_485620(s, pc, g); }
    for (int i = 0; i < 8; i++) r1[i] = rd32(s + o[i]);
    memcpy(fx1, s + N_SWF, 20); memcpy(&sw1, s + N_SW, 2); memcpy(w1, g + esp - CR_WIN, sizeof w1);
    for (int i = 0; i < 8; i++) wr32(s + o[i], r0[i]);
    memcpy(s + N_SWF, fx0, 20); memcpy(s + N_ST0, st0, sizeof st0); memcpy(s + N_SW, &sw0, 2);
    memcpy(g + esp - CR_WIN, w0, sizeof w0);
    tsx_485620(s, pc, g); MARK(0x485620U);
    int ok = 1;
    for (int i = 0; i < 8; i++) ok &= rd32(s + o[i]) == r1[i];
    uint16_t sw2; memcpy(&sw2, s + N_SW, 2); ok &= sw2 == sw1;
    ok &= s[N_SWF + 3] == fx1[3] && !memcmp(s + N_SWF + 9, fx1 + 9, 11);
    ok &= !memcmp(g + esp - CR_WIN, w1, sizeof w1);
    cr_vchecked++;
    if (!ok && cr_vfail++ < 20) {
        printf("CRVERIFY FAIL: eax %08x/%08x sw %04x/%04x", rd32(s + N_EAX), r1[0], sw2, sw1);
        for (unsigned k = 0; k < sizeof w1; k += 4) if (memcmp(g + esp - CR_WIN + k, w1 + k, 4)) { printf(" [ESP-%x] %08x/%08x", CR_WIN - k, rd32(g + esp - CR_WIN + k), rd32(w1 + k)); break; }
        printf("\n"); fflush(stdout);
    }
    if (cr_vchecked % 16384 == 0) { printf("CRVERIFY checked %llu native miss paths, %llu failed (responses %llu, native %llu, bails %llu)\n", (unsigned long long)cr_vchecked, (unsigned long long)cr_vfail, (unsigned long long)cr_calls, (unsigned long long)cr_native, (unsigned long long)cr_bail); fflush(stdout); }
    NCOUNT(cr_native);
    return g;
}
#endif

/* ---- coll_job (sa2v_colljob.c): the item centre of 0x47F020 without the matrix stack ----
 * The generated body below takes the guest's early exit only for items with flag 20h (the centre is the item's own vector); any other
 * item reaches 0x47F020's matrix path (an identity workspace at the matrix stack top, njTranslate of the task block's position, the
 * rotations in the order of flag 200h, njCalcPoint of the item's vector). With job = 1 (the worker of coll_job) that path runs here on a
 * PRIVATE matrix (CJ_MAT, inside the job's private stack block) through the same leaf arithmetic the x86c natives use (sa2v_leafdirect.h:
 * proven against the translated leaves), then the body goes on as after the guest's call. Flag 8000h is the sum path (0x47F150). Everything else
 * bails (the worker aborts). Production (job = 0) is unchanged: the bail. */
#include "sa2v_native_trig.h"
#include "sa2v_leafdirect.h"
#define CJ_MAT 0x02984000u
static __attribute__((noinline)) int cj_centre(u8 *g, uint32_t item, uint32_t blk, uint32_t dest, uint32_t flags, uint32_t esp, int p24) {
    if (flags & 0x8000u) {   /* 0x47F150: dest = the item's vector + the block's position (fadd, PC24) */
        for (uint32_t k = 0; k < 12; k += 4) lfd_st(g, dest + k, LR((double)ldf(g + item + 8u + k) + (double)ldf(g + blk + 0x14u + k)));
        return 1;
    }
    const uint32_t M = CJ_MAT, E = esp - 4u;
    memset(g + M, 0, 0x30);
    wr32(g + M, 0x3F800000u); wr32(g + M + 0x14, 0x3F800000u); wr32(g + M + 0x28, 0x3F800000u);
    lfd_st(g, E + 4, (double)ldf(g + blk + 0x14)); lfd_st(g, E + 8, (double)ldf(g + blk + 0x18)); lfd_st(g, E + 0xC, (double)ldf(g + blk + 0x1C));
    lfd_427470(g, E, p24, M);
    uint32_t a0 = 0, a1 = 0, a2 = 0;
    static const int order0[3] = { 1, 2, 0 }, order1[3] = { 2, 0, 1 };   /* rotation kinds: Y (+0Ch) Z (+10h) X (+8) if flag 200h, else Z X Y */
    const int *ord = (flags & 0x200u) ? order0 : order1;
    for (int i = 0; i < 3; i++) {
        const int kind = ord[i];
        const uint32_t ang = rd32(g + blk + (kind == 1 ? 0xCu : kind == 2 ? 0x10u : 0x8u));
        if (!ang) continue;
        wr32(g + E + 4, ang);
        lfd_rot(g, E, p24, kind, M, 0, 0, 0, &a0, &a1, &a2);
    }
    wr32(g + E + 4, 0);
    lfd_426cc0(g, E, p24, M, item + 8u, dest);
    return 1;
}
extern void sa2v_jt_wst(void *memory, uint32_t a, uint32_t n) __attribute__((weak));
static inline void cj_w8(u8 *g, uint32_t a, uint8_t v, int job)   { if (job) sa2v_jt_wst(g, a, 1u); g[a] = v; }
static inline void cj_w16(u8 *g, uint32_t a, uint16_t v, int job) { if (job) sa2v_jt_wst(g, a, 2u); wr16(g + a, v); }
static inline void cj_w16_or(u8 *g, uint32_t a, uint16_t m, int job) {
    const uint16_t cur = (uint16_t)rd16z(g + a);
    if ((cur & m) == m) return;
    if (job) sa2v_jt_wst(g, a, 2u);
    wr16(g + a, (uint16_t)(cur | m));
}
static inline void cj_w8_or(u8 *g, uint32_t a, uint8_t m, int job) {
    const uint8_t cur = g[a];
    if ((cur & m) == m) return;
    if (job) sa2v_jt_wst(g, a, 1u);
    g[a] = (uint8_t)(cur | m);
}
static inline void cj_w32(u8 *g, uint32_t a, uint32_t v, int job) { if (job) sa2v_jt_wst(g, a, 4u); wr32(g + a, v); }
static inline void cj_wf(u8 *g, uint32_t a, float v, int job)     { if (job) sa2v_jt_wst(g, a, 4u); stf(g + a, v); }
static inline void cj_wf3(u8 *g, uint32_t a, float x, float y, float z, int job) {
    if (job) sa2v_jt_wst(g, a, 12u);
    stf(g + a, x); stf(g + a + 4u, y); stf(g + a + 8u, z);
}

static inline int cj_47eb30(u8 *g, uint32_t ciSelf, uint32_t ciOther, uint32_t itSelf, uint32_t itOther, int job) {
    const uint16_t fl0 = (uint16_t)rd16z(g + ciSelf + 4u);
    const int32_t allow = (int8_t)g[0x0171B2C4u + rd16z(g + ciSelf)];
    const int pass = ((uint32_t)g[itOther + 2u] & (uint32_t)allow) &&
        !((rd32(g + itSelf + 4u) & 0x4000u) && (rd32(g + itOther + 4u) & 0x4000u) && (g[itOther + 3u] & 0x10u)) &&
        !((uint32_t)g[itSelf + 2u] & (uint32_t)(int32_t)(int8_t)g[0x0171B7E4u + rd16z(g + ciOther)]);
    const uint16_t fl1 = (uint16_t)(fl0 | (pass ? 0x11u : 1u));
    if (fl1 != fl0) cj_w16(g, ciSelf + 4u, fl1, job);
    return pass;
}
static inline int32_t cj_46dcc0(const u8 *g, uint32_t task) {
    if (!task) return -1;
    uint32_t twp = rd32(g + task + 0x34u);
    if (!twp) return -1;
    const uint32_t par = rd32(g + task + 8u);
    if (par) { task = par; twp = rd32(g + task + 0x34u); }
    else if (g[twp + 2u] == 5u) return (int8_t)g[twp + 1u];
    const uint8_t c = g[twp + 2u];
    if (c == 0u || c > 4u) return -1;
    return (int8_t)g[rd32(g + task + 0x40u)];
}
static __attribute__((noinline)) int cj_483170_hit(
    u8 *g, uint32_t taskA, uint32_t ia, uint32_t taskB, uint32_t ib,
    uint32_t twpA, uint32_t twpB, double dx, double dz, double dist2, double sumR, int p24, int job)
{
    if (job && !&sa2v_jt_wst) return 0;
    if (!taskA || !taskB || !twpA || !twpB) return 0;
    const uint32_t ciA = rd32(g + twpA + 0x2Cu), ciB = rd32(g + twpB + 0x2Cu);
    if (!ciA || !ciB) return 0;
    const uint32_t arrA = rd32(g + ciA + 0x0Cu), arrB = rd32(g + ciB + 0x0Cu);
    const uint32_t idxA = arrA < ia ? (uint32_t)((((uint64_t)(ia - arrA - 1u) * 0xAAAAAAABull) >> 37) + 1u) : 0u;
    const uint32_t idxB = arrB < ib ? (uint32_t)((((uint64_t)(ib - arrB - 1u) * 0xAAAAAAABull) >> 37) + 1u) : 0u;
    if (!(g[ia + 4u] & 8u) && !(g[ib + 4u] & 4u)) {
        cj_w16_or(g, ciA + 4u, 1u, job);
        uint32_t p = ciA + 0x10u;
        while (p < ciA + 0x90u && g[p + 1u] != 0xFFu) p += 8u;
        if (p < ciA + 0x90u) {
            cj_w16(g, ciA + 2u, (uint16_t)(rd16z(g + ciA + 2u) + 1u), job);
            if (job) sa2v_jt_wst(g, p, 8u);
            g[p] = (uint8_t)idxA; g[p + 1u] = (uint8_t)idxB; wr32(g + p + 4u, taskB);
        }
        if (job) sa2v_jt_wst(g, ciA + 0xA0u, 8u);
        wr16(g + ciA + 0xA0u, (uint16_t)idxA); wr16(g + ciA + 0xA2u, (uint16_t)idxB); wr32(g + ciA + 0xA4u, ciB);
    }
    if (!(g[ib + 4u] & 8u) && !(g[ia + 4u] & 4u)) {
        cj_w16_or(g, ciB + 4u, 1u, job);
        uint32_t p = ciB + 0x10u;
        while (p < ciB + 0x90u && g[p + 1u] != 0xFFu) p += 8u;
        if (p < ciB + 0x90u) {
            cj_w16(g, ciB + 2u, (uint16_t)(rd16z(g + ciB + 2u) + 1u), job);
            if (job) sa2v_jt_wst(g, p, 8u);
            g[p] = (uint8_t)idxB; g[p + 1u] = (uint8_t)idxA; wr32(g + p + 4u, taskA);
        }
        if (job) sa2v_jt_wst(g, ciB + 0xA0u, 8u);
        wr16(g + ciB + 0xA0u, (uint16_t)idxB); wr16(g + ciB + 0xA2u, (uint16_t)idxA); wr32(g + ciB + 0xA4u, ciA);
    }
    if (rd32(g + ib + 4u) & 0x400u) {
        const uint8_t atk = g[ia + 3u] & 3u, def = (g[ib + 3u] >> 2) & 3u;
        if (atk > def && (g[0x0171C2E4u + rd16z(g + ciB)] & g[ia + 3u])) {
            cj_w16_or(g, ciB + 4u, 0x20u, job);
            cj_w8_or(g, ib + 3u, 0x10u, job);
            cj_w16_or(g, twpB + 4u, 4u, job);
        }
    }
    if (rd32(g + ia + 4u) & 0x400u) {
        const uint8_t atk = g[ib + 3u] & 3u, def = (g[ia + 3u] >> 2) & 3u;
        if (atk > def && (g[0x0171C2E4u + rd16z(g + ciA)] & g[ib + 3u])) {
            cj_w16_or(g, ciA + 4u, 0x20u, job);
            cj_w8_or(g, ia + 3u, 0x10u, job);
            cj_w16_or(g, twpA + 4u, 4u, job);
        }
    }
    float vx = (float)dx, vy = 0.0f, vz = (float)dz;
    extern int sa2v_r24x __attribute__((weak));
    float px, py, pz;
    if (__builtin_expect(&sa2v_r24x && sa2v_r24x == 3, 1)) {
        const float d2f = (dist2 > 0.0) ? (float)dist2 : 0.0f;
        const float dist = sqrtf(d2f);
        const float pen = (float)sumR - dist;
        const float sq1 = vx * vx + vz * vz;
        const float len = (sq1 == d2f) ? dist : ((sq1 > 0.0f) ? sqrtf(sq1) : 0.0f);
        if (len == 0.0f) {
            vx = 0.0f; vz = ldf(g + 0x00B5D144u);
        } else {
            const float inv = 1.0f / len;
            vx *= inv; vz *= inv;
        }
        const float hp = pen * (float)ldd(g + 0x009064A8u);
        px = vx * hp; py = 0.0f; pz = vz * hp;
    } else {
        const float d2f = (float)((0.0 > dist2) ? 0.0 : dist2);
        const float dist = (float)R(sqrtf(d2f));
        const float pen  = (float)R(sumR - (double)dist);
        const float sxx = (float)R((double)vx * (double)vx), szz = (float)R((double)vz * (double)vz);
        const double sq1 = R((double)sxx + (double)szz);
        const float len = (sq1 > 0.0) ? (float)R(sqrtf((float)sq1)) : 0.0f;
        if (len == 0.0f) {
            vx = 0.0f; vy = 0.0f; vz = ldf(g + 0x00B5D144u);
        } else {
            const float inv = (float)R(1.0 / (double)len);
            vx = (float)R((double)vx * (double)inv);
            vy = 0.0f;
            vz = (float)R((double)vz * (double)inv);
        }
        const float hp = (float)R((double)pen * ldd(g + 0x009064A8u));
        px = (float)R((double)vx * (double)hp);
        py = (float)R((double)vy * (double)hp);
        pz = (float)R((double)vz * (double)hp);
    }
    if (job) sa2v_jt_wst(g, ciA + 0x90u, 12u);
    stf(g + ciA + 0x90u, vx);
    stf(g + ciA + 0x98u, vz);
    if (cj_47eb30(g, ciA, ciB, ia, ib, job)) {
        const int32_t pid = cj_46dcc0(g, taskA);
        if (rd32(g + taskA + 8u) == 0u && pid >= 0) {
            const uint32_t pco = rd32(g + 0x01DE9600u + 4u * (uint32_t)pid);
            cj_wf3(g, pco + 0x4Cu, px, py, pz, job);
        } else {
            cj_wf3(g, twpA + 0x14u,
                (float)R((double)ldf(g + twpA + 0x14u) + (double)px),
                (float)R((double)ldf(g + twpA + 0x18u) + (double)py),
                (float)R((double)ldf(g + twpA + 0x1Cu) + (double)pz), job);
        }
    }
    if (cj_47eb30(g, ciB, ciA, ib, ia, job)) {
        const int32_t pid = cj_46dcc0(g, taskB);
        if (rd32(g + taskB + 8u) == 0u && pid >= 0) {
            const uint32_t pco = rd32(g + 0x01DE9600u + 4u * (uint32_t)pid);
            cj_wf3(g, pco + 0x4Cu, -px, -py, -pz, job);
        } else {
            cj_wf3(g, twpB + 0x14u,
                (float)R((double)ldf(g + twpB + 0x14u) - (double)px),
                (float)R((double)ldf(g + twpB + 0x18u) - (double)py),
                (float)R((double)ldf(g + twpB + 0x1Cu) - (double)pz), job);
        }
    }
    return 1;
}
/* ==== generated by tools/coll5/gen_resp.sh (do not edit below; regenerate) ==== */
/* the path's body (x86c); returns 1 when the guest's early exit was reached (registers, status word written), 0 for
 * a bail (no register, no TOP, no status word written; the caller then runs the translated response) */
static inline __attribute__((always_inline)) int body_485620(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int job) {
    X86C_PROLOGUE_N(0)
        L_485620: COVX(0x485620);
        /* 485620 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 485621 push ebx */
        const uint32_t t1 = ebx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 485622 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 485623 mov esi, ecx */
        esi = ecx;
        /* 485625 movzx ecx, byte ptr [eax + 0x1] */
        ecx = (uint32_t)g[(uint32_t)(eax + 0x1u)];
        /* 485639 movzx ecx, byte ptr [esi + 0x1] */
        ecx = (uint32_t)g[(uint32_t)(esi + 0x1u)];
        /* 48564d push edx */
        const uint32_t t3 = edx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 48564e push eax */
        const uint32_t t4 = eax;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 48564f push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 485650 mov ebx, esi */
        ebx = esi;
        /* 485652 push 0x485657 */
        const uint32_t t6 = 0x485657u;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 483170 sub esp, 0x3c */
        const uint32_t t7 = (uint32_t)(esp - 0x3cu);
        const uint32_t t8 = esp;
        esp = t7;
        /* 483173 mov eax, dword ptr [esp + 0x40] */
        eax = rd32((gp(g, esp) + 0x40));
        /* 483177 push ebp */
        const uint32_t t9 = ebp;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 483178 mov ebp, dword ptr [esp + 0x48] */
        ebp = rd32((gp(g, esp) + 0x48));
        /* 48317c fld dword ptr [ebp + 0x14] */
        const double t10 = (double)ldf((gp(g, ebp) + 0x14));
        /* 48317f push esi */
        const uint32_t t11 = esi;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 483180 mov esi, dword ptr [eax + 0x34] */
        esi = rd32((gp(g, eax) + 0x34));
        /* 483183 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t10);
        /* 483187 fld dword ptr [ebx + 0x14] */
        const double t12 = (double)ldf((gp(g, ebx) + 0x14));
        /* 48318a push edi */
        const uint32_t t13 = edi;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 48318b mov edi, dword ptr [esp + 0x54] */
        edi = rd32((gp(g, esp) + 0x54));
        /* 48318f fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t12);
        /* 483193 mov ecx, dword ptr [edi + 0x34] */
        ecx = rd32((gp(g, edi) + 0x34));
        /* 483196 lea edx, [esp + 0x30] */
        edx = (uint32_t)(esp + 0x30u);
        /* 48319a mov dword ptr [esp + 0x14], ecx */
        wr32((gp(g, esp) + 0x14), ecx);
        /* 48319e push edx */
        const uint32_t t14 = edx;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 48319f mov eax, ebp */
        eax = ebp;
        /* 4831a1 mov ecx, esi */
        ecx = esi;
        /* 4831a3 mov dword ptr [esp + 0x1c], esi */
        wr32((gp(g, esp) + 0x1c), esi);
        /* 4831a7 push 0x4831ac */
        const uint32_t t15 = 0x4831acu;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 47f020 sub esp, 0x18 */
        const uint32_t t16 = (uint32_t)(esp - 0x18u);
        const uint32_t t17 = esp;
        esp = t16;
        /* 47f023 push ebp */
        const uint32_t t18 = ebp;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 47f024 mov ebp, dword ptr [esp + 0x20] */
        ebp = rd32((gp(g, esp) + 0x20));
        /* 47f028 push esi */
        const uint32_t t19 = esi;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 47f029 push edi */
        const uint32_t t20 = edi;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 47f02a mov edi, eax */
        edi = eax;
        /* 47f02c mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 47f02f mov esi, ecx */
        esi = ecx;
        /* 47f031 test al, 0x20 */
        const uint32_t t21 = (((eax >> 0) & 0xFFu) & 0x20u);
        /* 47f033 je 0x47f053 */
        if (t21 == 0) {
        fl_z = t21 == 0; fl_s = ((int8_t)t21 < 0);
        if (job) goto L_job_c1;   /* coll_job: the matrix path on a private matrix */
        goto bail;
        }
        fl_z = t21 == 0; fl_s = ((int8_t)t21 < 0);
        goto L_47f035;
        L_47f053: COVX(0x47f053);
        /* 47f053 ret  */
        esp += 4;
        goto out;
        L_job_c1:   /* coll_job: 0x47F020's matrix path (A item): edi = item, esi = block, ebp = destination, eax = flags */
        if (!cj_centre(g, edi, esi, ebp, eax, esp, p24)) goto bail;
        { const uint32_t u0 = rd32(gp(g, esp)); esp += 4; edi = u0; const uint32_t u1 = rd32(gp(g, esp)); esp += 4; esi = u1;
          const uint32_t u2 = rd32(gp(g, esp)); esp += 4; ebp = u2; esp += 0x18u; esp += 4u; }
        goto L_4831ac;
        L_47f035: COVX(0x47f035);
        /* 47f035 fld dword ptr [edi + 0x8] */
        const double t22 = (double)ldf((gp(g, edi) + 0x8));
        /* 47f038 lea eax, [edi + 0x8] */
        eax = (uint32_t)(edi + 0x8u);
        /* 47f03b fstp dword ptr [ebp] */
        stf(gp(g, ebp), (float)t22);
        /* 47f03e add eax, 0x4 */
        const uint32_t t23 = (uint32_t)(eax + 0x4u);
        eax = t23;
        /* 47f041 fld dword ptr [eax] */
        const double t24 = (double)ldf(gp(g, eax));
        /* 47f043 pop edi */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        edi = t25;
        /* 47f044 fstp dword ptr [ebp + 0x4] */
        stf((gp(g, ebp) + 0x4), (float)t24);
        /* 47f047 pop esi */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        esi = t26;
        /* 47f048 fld dword ptr [eax + 0x4] */
        const double t27 = (double)ldf((gp(g, eax) + 0x4));
        /* 47f04b fstp dword ptr [ebp + 0x8] */
        stf((gp(g, ebp) + 0x8), (float)t27);
        /* 47f04e pop ebp */
        const uint32_t t28 = rd32(gp(g, esp));
        esp += 4;
        ebp = t28;
        /* 47f04f add esp, 0x18 */
        const uint32_t t29 = (uint32_t)(esp + 0x18u);
        esp = t29;
        /* 47f052 lea esp, [esp + 0x4] */
        esp = (uint32_t)(esp + 0x4u);
        L_4831ac: COVX(0x4831ac);
        /* 4831ac mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 4831b0 lea eax, [esp + 0x40] */
        eax = (uint32_t)(esp + 0x40u);
        /* 4831b4 add esp, 0x4 */
        const uint32_t t30 = (uint32_t)(esp + 0x4u);
        esp = t30;
        /* 4831b7 push eax */
        const uint32_t t31 = eax;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 4831b8 mov eax, ebx */
        eax = ebx;
        /* 4831ba push 0x4831bf */
        const uint32_t t32 = 0x4831bfu;
        esp -= 4; wr32(gp(g, esp), t32);
        /* 57f020 sub esp, 0x18 */
        const uint32_t t33 = (uint32_t)(esp - 0x18u);
        const uint32_t t34 = esp;
        esp = t33;
        /* 57f023 push ebp */
        const uint32_t t35 = ebp;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 57f024 mov ebp, dword ptr [esp + 0x20] */
        ebp = rd32((gp(g, esp) + 0x20));
        /* 57f028 push esi */
        const uint32_t t36 = esi;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 57f029 push edi */
        const uint32_t t37 = edi;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 57f02a mov edi, eax */
        edi = eax;
        /* 57f02c mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 57f02f mov esi, ecx */
        esi = ecx;
        /* 57f031 test al, 0x20 */
        const uint32_t t38 = (((eax >> 0) & 0xFFu) & 0x20u);
        /* 57f033 je 0x57f053 */
        if (t38 == 0) {
        fl_z = t38 == 0; fl_s = ((int8_t)t38 < 0);
        if (job) goto L_job_c2;
        goto bail;
        }
        fl_z = t38 == 0; fl_s = ((int8_t)t38 < 0);
        goto L_57f035;
        L_57f053: COVX(0x57f053);
        /* 57f053 ret  */
        esp += 4;
        goto out;
        L_job_c2:   /* coll_job: the B item's matrix path */
        if (!cj_centre(g, edi, esi, ebp, eax, esp, p24)) goto bail;
        { const uint32_t u0 = rd32(gp(g, esp)); esp += 4; edi = u0; const uint32_t u1 = rd32(gp(g, esp)); esp += 4; esi = u1;
          const uint32_t u2 = rd32(gp(g, esp)); esp += 4; ebp = u2; esp += 0x18u; esp += 4u; }
        goto L_4831bf;
        L_57f035: COVX(0x57f035);
        /* 57f035 fld dword ptr [edi + 0x8] */
        const double t39 = (double)ldf((gp(g, edi) + 0x8));
        /* 57f038 lea eax, [edi + 0x8] */
        eax = (uint32_t)(edi + 0x8u);
        /* 57f03b fstp dword ptr [ebp] */
        stf(gp(g, ebp), (float)t39);
        /* 57f03e add eax, 0x4 */
        const uint32_t t40 = (uint32_t)(eax + 0x4u);
        eax = t40;
        /* 57f041 fld dword ptr [eax] */
        const double t41 = (double)ldf(gp(g, eax));
        /* 57f043 pop edi */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        edi = t42;
        /* 57f044 fstp dword ptr [ebp + 0x4] */
        stf((gp(g, ebp) + 0x4), (float)t41);
        /* 57f047 pop esi */
        const uint32_t t43 = rd32(gp(g, esp));
        esp += 4;
        esi = t43;
        /* 57f048 fld dword ptr [eax + 0x4] */
        const double t44 = (double)ldf((gp(g, eax) + 0x4));
        /* 57f04b fstp dword ptr [ebp + 0x8] */
        stf((gp(g, ebp) + 0x8), (float)t44);
        /* 57f04e pop ebp */
        const uint32_t t45 = rd32(gp(g, esp));
        esp += 4;
        ebp = t45;
        /* 57f04f add esp, 0x18 */
        const uint32_t t46 = (uint32_t)(esp + 0x18u);
        esp = t46;
        /* 57f052 lea esp, [esp + 0x4] */
        esp = (uint32_t)(esp + 0x4u);
        L_4831bf: COVX(0x4831bf);
        /* 4831bf fld dword ptr [esp + 0x34] */
        const double t47 = (double)ldf((gp(g, esp) + 0x34));
        /* 4831c3 fsub dword ptr [esp + 0x40] */
        const double t48 = R(t47 - (double)ldf((gp(g, esp) + 0x40)));
        /* 4831c7 add esp, 0x4 */
        const uint32_t t49 = (uint32_t)(esp + 0x4u);
        esp = t49;
        /* 4831ca fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t48);
        /* 4831ce fld dword ptr [esp + 0x50] */
        const double t50 = (double)ldf((gp(g, esp) + 0x50));
        /* 4831d2 fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t50);
        /* 4831d6 fld dword ptr [esp + 0x34] */
        const double t51 = (double)ldf((gp(g, esp) + 0x34));
        /* 4831da fsub dword ptr [esp + 0x40] */
        const double t52 = R(t51 - (double)ldf((gp(g, esp) + 0x40)));
        /* 4831de fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t52);
        /* 4831e2 fld dword ptr [esp + 0x38] */
        const double t53 = (double)ldf((gp(g, esp) + 0x38));
        /* 4831e6 fsub dword ptr [esp + 0x44] */
        const double t54 = R(t53 - (double)ldf((gp(g, esp) + 0x44)));
        /* 4831ea fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t54);
        /* 4831ee fld dword ptr [esp + 0x50] */
        const double t55 = (double)ldf((gp(g, esp) + 0x50));
        /* 4831f2 fst dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t55);
        /* 4831f6 fld dword ptr [esp + 0x10] */
        const double t56 = (double)ldf((gp(g, esp) + 0x10));
        /* 4831fa fld dword ptr [esp + 0x1c] */
        const double t57 = (double)ldf((gp(g, esp) + 0x1c));
        /* 4831fe fld dword ptr [esp + 0x50] */
        const double t58 = (double)ldf((gp(g, esp) + 0x50));
        /* 483202 fld st(1) */
        /* 483204 fmulp st(2), st */
        const double t59 = R(t57 * t57);
        /* 483206 fld st(2) */
        /* 483208 fmulp st(3), st */
        const double t60 = R(t56 * t56);
        /* 48320a fxch st(1) */
        /* 48320c faddp st(2), st */
        const double t61 = R(t60 + t59);
        /* 48320e fmul st(0), st */
        const double t62 = R(t58 * t58);
        /* 483210 faddp st(1), st */
        const double t63 = R(t61 + t62);
        /* 483212 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t63);
        /* 483216 fld dword ptr [esp + 0x20] */
        const double t64 = (double)ldf((gp(g, esp) + 0x20));
        /* 48321a fadd dword ptr [esp + 0x2c] */
        const double t65 = R(t64 + (double)ldf((gp(g, esp) + 0x2c)));
        /* 48321e fst qword ptr [esp + 0x20] */
        std_((gp(g, esp) + 0x20), t65);
        /* 483222 fld dword ptr [esp + 0x50] */
        const double t66 = (double)ldf((gp(g, esp) + 0x50));
        /* 483226 fld st(1) */
        /* 483228 fmulp st(2), st */
        const double t67 = R(t65 * t65);
        /* 48322a fcom st(1) */
        const unsigned t68 = cmpcc(t66, t67);
        /* 48322c fnstsw ax */
        ax_sw = X86C_FNSTSW(t68, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48322e fstp st(1) */
        /* 483230 test ah, 0x5 */
        /* 483233 jp 0x483441 */
        if (__builtin_expect(t68 == 0x4500u, 0)) goto bail;   /* unordered: NaN */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t66; const double n1_ = t55; const double n2_ = t50; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_483441;
        }
        { const double n0_ = t66; const double n1_ = t55; const double n2_ = t50; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        if (cj_483170_hit(g, rd32(gp(g, esp) + 0x4Cu), ebp, edi, ebx,
                          rd32(gp(g, esp) + 0x18u), rd32(gp(g, esp) + 0x14u),
                          t50, t55, t66, t65, p24, job))
            goto L_483441;
        goto bail;
        L_483441: COVX(0x483441);
        /* 483441 pop edi */
        const uint32_t t69 = rd32(gp(g, esp));
        esp += 4;
        edi = t69;
        /* 483442 fstp st(2) */
        /* 483444 pop esi */
        const uint32_t t70 = rd32(gp(g, esp));
        esp += 4;
        esi = t70;
        /* 483445 fstp st(0) */
        /* 483447 pop ebp */
        const uint32_t t71 = rd32(gp(g, esp));
        esp += 4;
        ebp = t71;
        /* 483448 add esp, 0x3c */
        const uint32_t t72 = (uint32_t)(esp + 0x3cu);
        esp = t72;
        /* 48344b lea esp, [esp + 0x4] */
        esp = (uint32_t)(esp + 0x4u);
        /* 485657 fstp st(0) */
        /* 485659 add esp, 0xc */
        const uint32_t t73 = (uint32_t)(esp + 0xcu);
        esp = t73;
        /* 48565c pop esi */
        const uint32_t t74 = rd32(gp(g, esp));
        esp += 4;
        esi = t74;
        /* 48565d pop ebx */
        const uint32_t t75 = rd32(gp(g, esp));
        esp += 4;
        ebx = t75;
        /* 48565e pop ecx */
        const uint32_t t76 = rd32(gp(g, esp));
        esp += 4;
        ecx = t76;
        /* 48565f ret  */
        esp += 4;
        goto out;
        L_483239: COVX(0x483239);
        /* 483239 fstp st(0) */
        /* 48323b fstp st(0) */
        /* 48323d fstp st(0) */
        /* 48323f ret  */
        esp += 4;
        goto out;
    
out:
    X86C_EPILOGUE
    return 1;
bail:
    return 0;
}
static __attribute__((noinline)) int nat_485620(u8 *s, u8 *g) {   /* (declared above for the host verify mode) */
    const uint32_t SELF = 0x485620U;
    return pc24(s) ? body_485620(s, g, SELF, 1, 0) : body_485620(s, g, SELF, 0, 0);
}
/* the worker's variant (job = 1): see cj_centre */
static __attribute__((noinline)) int nat_485620_job(u8 *s, u8 *g) {
    const uint32_t SELF = 0x485620U;
    return pc24(s) ? body_485620(s, g, SELF, 1, 1) : body_485620(s, g, SELF, 0, 1);
}
static __attribute__((noinline)) void *resp_on(void *state, uint32_t pc, void *memory) {
    {
        u8 *s = (u8 *)state, *g = (u8 *)memory;
        const uint32_t ia = rd32(s + N_EAX), ib = rd32(s + N_ECX);
        const unsigned ta = g[ia + 1u];
        /* A type 0 or 7 against B type 0: the jump tables' routes to 0x483170; both items flag 20h (0x47F020's own-vector
         * path; the body checks it again in the guest's order) */
        if ((ta == 0u || ta == 7u) && g[ib + 1u] == 0u && (g[ia + 4u] & g[ib + 4u] & 0x20u)) {
            MARK(0x485620U);
#if !defined(__arm__)
            if (__builtin_expect(cr_von, 0)) return cr_verify(s, g, pc);
#endif
            if (nat_485620(s, g)) { NCOUNT(cr_native); return memory; }
            NCOUNT(cr_bail);
        }
    }
    return tsx_485620(state, pc, memory);
}
/* coll_job (sa2v_colljob.c): while the job runs on its worker, a response call from the worker's thread must not run translated code. It
 * takes the native miss path (the same decision as resp_on) or aborts the job (the job is undone and 0x486190 runs inline at the join).
 * sa2v_cj_busy is set from the post to the join; sa2v_cj_wtp is the worker's sa2v_self_tp(). */
volatile uint32_t sa2v_cj_busy; uintptr_t sa2v_cj_wtp;
#if defined(__arm__)
uintptr_t sa2v_cj_selfid(void) { return sa2v_self_tp(); }
#else
#include <pthread.h>
uintptr_t sa2v_cj_selfid(void) { return (uintptr_t)pthread_self(); }   /* host: sa2v_self_tp's static __thread differs per translation unit */
#endif
void *(*sa2v_cj_twin_resp)(void *, uint32_t, void *);   /* the twin response dispatch (NULL: abort) */
uint64_t sa2v_cj_tn, sa2v_cj_tt, sa2v_cj_nn, sa2v_cj_nt, sa2v_cj_rt[8][8], sa2v_cj_rn[8][8];   /* host: cycles / calls, native and twin responses on the worker */
volatile int sa2v_cj_inpass;   /* host diagnostic: the pass is running inline under coll_job=4 (sa2v_colljob.c, tools/colljob/reach.sh) */
void sa2v_cj_resp_abort(void) __attribute__((noreturn, weak));   /* sa2v_colljob.c: longjmp to the worker's job entry (weak: builds without it link; the worker never runs there) */
extern uint32_t sa2v_jt_plo __attribute__((weak)), sa2v_jt_phi __attribute__((weak));
extern void *cjc_483450(void *, uint32_t, void *) __attribute__((weak));
extern void *cjc_483890(void *, uint32_t, void *) __attribute__((weak));
extern void *cjc_483e90(void *, uint32_t, void *) __attribute__((weak));
extern void *cjc_484460(void *, uint32_t, void *) __attribute__((weak));
extern void *cjc_484a90(void *, uint32_t, void *) __attribute__((weak));
extern void *cjc_47f920(void *, uint32_t, void *) __attribute__((weak));
extern void *cjc_47ffc0(void *, uint32_t, void *) __attribute__((weak));
extern void *cjc_480c50(void *, uint32_t, void *) __attribute__((weak));
static inline void cj_fstp0(u8 *s) {
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    sw = (uint16_t)((sw & ~0x3800u) | ((((sw >> 11) + 1u) & 7u) << 11));
    memcpy(s + N_SW, &sw, 2);
}
static inline int cj_direct_dispatch(u8 *s, u8 *g, uint32_t ia, uint32_t ib, unsigned ta, unsigned tb) {
    if (!&sa2v_jt_plo || !&sa2v_jt_phi || !cjc_483450) return 0;
    const uint32_t esp0 = rd32(s + N_ESP);
    if (esp0 - sa2v_jt_plo < 0x40u || esp0 > sa2v_jt_phi) return 0;
    const uint32_t edx = rd32(s + N_EDX), edi = rd32(s + N_EDI), ebx0 = rd32(s + N_EBX), esi0 = rd32(s + N_ESI);
    /* push ecx(ib), ebx, esi -> sp1 = esp0 - 12 */
    const uint32_t sp1 = esp0 - 12u;
    gfn *fn = NULL; uint32_t va = 0, retva = 0, narg = 3u; int pop_st0 = 1;
    uint32_t a0 = 0, a1 = 0, a2 = 0, a3 = 0; uint32_t new_eax = ia, new_ebx = ebx0;
    if (ta == 0u) {
        if (tb == 1u) { fn = cjc_483450; va = 0x483450u; retva = 0x485711u; a0 = edi; a1 = edx; a2 = ib; }
        else if (tb == 2u) { fn = cjc_483890; va = 0x483890u; retva = 0x485735u; a0 = edi; a1 = ia; a2 = edx; new_ebx = ib; }
        else if (tb == 3u) { fn = cjc_483e90; va = 0x483e90u; retva = 0x485724u; a0 = edi; a1 = ia; a2 = edx; new_eax = ib; pop_st0 = 0; }
        else if (tb == 6u) { fn = cjc_484460; va = 0x484460u; retva = 0x485748u; a0 = edi; a1 = ia; a2 = edx; new_ebx = ib; }
        else if (tb == 4u || tb == 5u || tb > 6u) { wr32(s + N_ESP, esp0 + 4u); return 1; }
    } else if (ta == 1u) {
        if (tb == 1u) { fn = cjc_484a90; va = 0x484a90u; retva = 0x48577du; a0 = edi; a1 = edx; a2 = ib; }
        else if (tb != 0u && tb != 3u) { wr32(s + N_ESP, esp0 + 4u); return 1; }
    } else if (ta == 7u) {
        if (tb == 1u) {
            if (g[ib + 2u] & 1u) { fn = cjc_47f920; va = 0x47f920u; retva = 0x485683u; a0 = edi; a1 = ia; a2 = edx; new_eax = ib; }
            else { fn = cjc_483450; va = 0x483450u; retva = 0x485694u; a0 = edi; a1 = edx; a2 = ib; }
        } else if (tb == 2u) { fn = cjc_480c50; va = 0x480c50u; retva = 0x4856b9u; narg = 4u; a0 = edi; a1 = ia; a2 = edx; a3 = ib; }
        else if (tb == 3u) { fn = cjc_47ffc0; va = 0x47ffc0u; retva = 0x4856a7u; a0 = edi; a1 = ia; a2 = edx; new_eax = ib; }
        else if (tb == 6u) { fn = cjc_484460; va = 0x484460u; retva = 0x485748u; a0 = edi; a1 = ia; a2 = edx; new_ebx = ib; }
        else if (tb == 8u || tb > 9u) { wr32(s + N_ESP, esp0 + 4u); return 1; }
    } else if (ta == 4u || ta == 5u || ta == 6u || ta > 8u) {
        wr32(s + N_ESP, esp0 + 4u); return 1;
    }
    if (!fn) return 0;
    const uint32_t sp2 = sp1 - 4u * (narg + 1u);
    wr32(g + esp0 - 4u, ib); wr32(g + esp0 - 8u, ebx0); wr32(g + esp0 - 12u, esi0);
    wr32(g + sp2, retva);
    wr32(g + sp2 + 4u, a0); wr32(g + sp2 + 8u, a1); wr32(g + sp2 + 12u, a2);
    if (narg == 4u) wr32(g + sp2 + 16u, a3);
    wr32(s + N_EAX, new_eax); wr32(s + N_ECX, tb); wr32(s + N_EBX, new_ebx); wr32(s + N_ESI, ib); wr32(s + N_ESP, sp2);
    fn(s, va, g);
    if (pop_st0) cj_fstp0(s);
    wr32(s + N_ESI, esi0); wr32(s + N_EBX, ebx0); wr32(s + N_ECX, ib); wr32(s + N_ESP, esp0 + 4u);
    return 1;
}
/* Wave 14: pure-C float32 fast path for (0,0)/(7,0) sphere-sphere responses on the COLLJOB worker
 * Eliminates X86C_PROLOGUE/EPILOGUE, 25 guest stack ops, and 11 double r24() calls on Crazy Gadget! */
static inline int cj_483170_fast(u8 *s, u8 *g, uint32_t ia, uint32_t ib) {
    const uint32_t fa = rd32(g + ia + 4u), fb = rd32(g + ib + 4u);
    if (!(fa & (0x20u | 0x8000u)) || !(fb & (0x20u | 0x8000u))) return 0;
    const uint32_t taskA = rd32(s + N_EDI), taskB = rd32(s + N_EDX);
    if (!taskA || !taskB) return 0;
    const uint32_t twpA = rd32(g + taskA + 0x34u), twpB = rd32(g + taskB + 0x34u);
    if (!twpA || !twpB) return 0;
    float ax = ldf(g + ia + 8u), ay = ldf(g + ia + 0xCu), az = ldf(g + ia + 0x10u);
    if (!(fa & 0x20u)) { ax += ldf(g + twpA + 0x14u); ay += ldf(g + twpA + 0x18u); az += ldf(g + twpA + 0x1Cu); }
    float bx = ldf(g + ib + 8u), by = ldf(g + ib + 0xCu), bz = ldf(g + ib + 0x10u);
    if (!(fb & 0x20u)) { bx += ldf(g + twpB + 0x14u); by += ldf(g + twpB + 0x18u); bz += ldf(g + twpB + 0x1Cu); }
    const float dx = ax - bx, dy = ay - by, dz = az - bz;
    const float dist2 = (dy * dy + dx * dx) + dz * dz;
    const float sumR = ldf(g + ia + 0x14u) + ldf(g + ib + 0x14u);
    const float s2 = sumR * sumR;
    if (!(dist2 == dist2) || !(s2 == s2)) return 0;
    if (dist2 < s2) {
        if (!cj_483170_hit(g, taskA, ia, taskB, ib, twpA, twpB, (double)dx, (double)dz, (double)dist2, (double)sumR, 1, 1))
            return 0;
    }
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
    return 1;
}
static __attribute__((noinline)) void *cj_resp_worker(void *state, uint32_t pc, void *memory) {
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t ia = rd32(s + N_EAX), ib = rd32(s + N_ECX);
    const unsigned ta = g[ia + 1u], tb = g[ib + 1u];
#if !defined(__arm__)
    const uint64_t t0_ = __builtin_readcyclecounter();
#endif
    if ((ta == 0u || ta == 7u) && tb == 0u) {
        extern int sa2v_r24x __attribute__((weak));
        if ((&sa2v_r24x && sa2v_r24x == 3 && pc24(s) && cj_483170_fast(s, g, ia, ib)) || nat_485620_job(s, g)) {
#if !defined(__arm__)
            sa2v_cj_tn += __builtin_readcyclecounter() - t0_; sa2v_cj_nn++;
#endif
            return memory;
        }
    }
    if (cj_direct_dispatch(s, g, ia, ib, ta, tb)) {
#if !defined(__arm__)
        sa2v_cj_tn += __builtin_readcyclecounter() - t0_; sa2v_cj_nn++;
#endif
        return memory;
    }
    {   /* everything else: the job-safe twin of the translated 0x485620 (sa2v_colljob.c sets it; tools/jobtwin/) */
        void *(*tw)(void *, uint32_t, void *) = sa2v_cj_twin_resp;
        if (tw) {
            void *r = tw(state, pc, memory);
#if !defined(__arm__)
            sa2v_cj_tt += __builtin_readcyclecounter() - t0_; sa2v_cj_nt++; if (ta < 8 && g[ib + 1u] < 8) { sa2v_cj_rt[ta][g[ib + 1u]] += __builtin_readcyclecounter() - t0_; sa2v_cj_rn[ta][g[ib + 1u]]++; }
#endif
            return r;
        }
    }
#if !defined(__arm__)
    /* host diagnostics: SA2V_CJ_ASSUME_MISS=1 treats every response the worker cannot do natively as a certain miss (UNSAFE: only with
     * coll_job=2, where the verify then counts the ticks whose result differs, i.e. the ticks with a real hit); SA2V_CJ_HIST prints the first aborts */
    { static int am = -1; if (am < 0) am = getenv("SA2V_CJ_ASSUME_MISS") != NULL; if (am) { wr32(s + N_ESP, rd32(s + N_ESP) + 4u); return memory; } }
    if (getenv("SA2V_CJ_HIST")) { static int shown; if (shown < 40) { shown++; fprintf(stderr, "CJABORT ta %u tb %u fa %08x fb %08x\n", ta, g[ib + 1u], rd32(g + ia + 4u), rd32(g + ib + 4u)); } }
#endif
    sa2v_cj_resp_abort();
}
#if !defined(__arm__)
static uint64_t cj_hist[16][16]; static int cj_hist_on = -1;
static void cj_hist_dump(void) { for (int a = 0; a < 16; a++) for (int b = 0; b < 16; b++) if (cj_hist[a][b]) fprintf(stderr, "CJHIST ta %d tb %d n %llu\n", a, b, (unsigned long long)cj_hist[a][b]); }
#endif
__attribute__((hot)) void *sub_485620(void *state, uint32_t pc, void *memory) {   /* hot: its PGO profile is dropped by the coll_rskip test below, keep it in .text.hot (layout-1206.ld) */
    { extern int sa2v_coll_rskip, sa2v_rskip_try(void *, uint32_t, void *, void **); void *r_; if (__builtin_expect(sa2v_coll_rskip != 0, 0) && (sa2v_coll_rskip != 3 || ((uint32_t)*(const uint16_t *)((const u8 *)memory + 0x01934B70u) < 64u && ((0x1001060501A0ull >> *(const uint16_t *)((const u8 *)memory + 0x01934B70u)) & 1u))) && sa2v_rskip_try(state, pc, memory, &r_)) return r_; }   /* coll_rskip (hunt-obj, end of file) */
#if !defined(__arm__)
    if (cj_hist_on < 0) { cj_hist_on = getenv("SA2V_CJ_HIST") != NULL; if (cj_hist_on) atexit(cj_hist_dump); }
    if (cj_hist_on) { const u8 *s_ = (u8 *)state, *g_ = (u8 *)memory; const uint32_t ia_ = rd32(s_ + N_EAX), ib_ = rd32(s_ + N_ECX); cj_hist[g_[ia_ + 1u] & 15][g_[ib_ + 1u] & 15]++; static unsigned long long tot; if (++tot % 4000 == 0) cj_hist_dump(); }
#endif
    if (__builtin_expect(sa2v_cj_busy != 0, 0) && sa2v_cj_wtp == sa2v_cj_selfid()) return cj_resp_worker(state, pc, memory);
    NCOUNT(cr_calls);
#if !defined(__arm__)
    { if (sa2v_cj_inpass) {   /* host: the inline pass's response costs by route (coll_job=4), next to the worker's (cj_resp_worker) */
          const u8 *s_ = (u8 *)state, *g_ = (u8 *)memory; const unsigned ta_ = g_[rd32(s_ + N_EAX) + 1u], tb_ = g_[rd32(s_ + N_ECX) + 1u];
          const uint64_t t0_ = __builtin_readcyclecounter();
          void *r_ = (sa2v_coll_resp & 1) ? resp_on(state, pc, memory) : tsx_485620(state, pc, memory);
          if (ta_ < 8 && tb_ < 8) { sa2v_cj_rt[ta_][tb_] += __builtin_readcyclecounter() - t0_; sa2v_cj_rn[ta_][tb_]++; }
          return r_;
      } }
    if (__builtin_expect(cr_ton, 0) && cr_calls % 65536 == 0) { printf("COLLRESP responses %llu, native miss paths %llu, bails %llu (coll_resp=%d)\n", (unsigned long long)cr_calls,
                         (unsigned long long)cr_native, (unsigned long long)cr_bail, sa2v_coll_resp); fflush(stdout); }
#endif
    if (!(sa2v_coll_resp & 1)) return tsx_485620(state, pc, memory);   /* key off: one load, a test, a tail branch */
    return resp_on(state, pc, memory);
}
#if !defined(__arm__)
#include <stdlib.h>
__attribute__((constructor)) static void collresp_env(void) {
    const char *e = getenv("SA2V_COLL_RESP"); if (e) sa2v_coll_resp = atoi(e);
    cr_von = getenv("SA2V_COLL_VERIFY") != NULL; cr_ton = getenv("SA2V_COLL_TRACE") != NULL;
}
__attribute__((destructor)) static void collresp_stats(void) {
    if (cr_calls) printf("COLLRESP responses %llu, native miss paths %llu, bails %llu (coll_resp=%d)\n", (unsigned long long)cr_calls,
                         (unsigned long long)cr_native, (unsigned long long)cr_bail, sa2v_coll_resp);
}
#endif

/* ---- coll_rskip (hunt-obj 2026-12-10, docs/HUNT_OBJPASS_20261210.md): far-miss filter of the item response 0x485620 ----
 * Why (HOST census, tools/huntobj/hoc.c): in the hunting stages the hunter's task sphere (0x728D70) is huge, so the pair pass pairs its
 * type-7 items with up to ~100 stage objects per tick and calls 0x485620 for every item pair (Pumpkin Hill 231 responses per tick, 80 % of
 * the pass's host time; VITA PH pass 4.6 ms/frame), and 96-100 % of them are misses by hundreds of units.
 * What: at the entry of 0x485620 (EAX = A item, ECX = B item, EDX = task B, as 0x485850 calls it), when A is a type-7 item whose centre is
 * its own vector (+8, flag 20h) and B's item has no flag 20h (centre = task B's position + its offset, turned by any rotation), and the
 * double-precision bound |cA - posB| > (|a|+|b|+|c|+|d| of A) + |offset B| + (|a|+|b|+|c|+|d| of B), times 1.001 + 1 unit, holds, the
 * response is not called: it returns at once (ESP + 4; EAX / ECX / EDX / the x87 registers / the status word as at the call).
 * The decision reads the live values at the call, the same values the handler would read, so movement before or after the call
 * (teleports, the hunter's sphere changing) does not enter it. HYPOTHESIS until the verify mode says otherwise: every handler routed from
 * a type-7 A item makes no live change when the bound holds (its hit tests need the two shapes to overlap).
 * The Ninja matrix stack: 0x47F020's matrix path (a B item without flag 20h / 8000h) rebuilds the CURRENT matrix [1A557FCh] in place,
 * then pops and pushes, which leaves current := parent copy (pointer unchanged when parent >= [267053Ch] and current <= [2670588h]). So a
 * response is skipped only when those two bounds hold AND the current matrix already equals its parent (48-byte compare): then the
 * handler's matrix effect, whatever path it takes, is no change. Otherwise it runs for real (counted "mtx").
 * Not reproduced on a skip (dead after the return): the guest stack below ESP the handler would write, the Ninja matrix scratch above
 * the matrix-stack top, the x87 registers above TOP and the condition bits, EAX (0x485850 reloads it at once), EDX (the handler's
 * frame address; overwritten before any read by 0x485850 and the pair loops). The response set and order of the calls made are the
 * original's minus the skipped ones.
 * Key: run.cfg coll_rskip= (host env SA2V_COLL_RSKIP), default 0 = off (one load, one branch per response).
 *   3 = skip, on the Treasure Hunt stages only (CurrentLevel 5 7 8 16 18 25 26 32 44 = PH AM SH WC DL DC EQ MH SP; every other stage runs the stock response with one load + one test per call).
 *   1 = skip;  2 = verify: decide, then run the real response anyway and compare the live state it could touch (tasks A / B, their
 *   Data1, collision records, both item arrays, the parent + current matrix, the matrix pointer, EBX / EBP / ESI / EDI / ESP, the x87 TOP;
 *   on the host every 128th decision also every guest page, see rk_hash); BAD = a decided skip whose real response changed any of it.
 * RSKIP line (host: every 65,536 responses; Vita: at stop via sa2v_rskip_line). */
#include <stdio.h>    /* snprintf (the Vita build has these only under !__arm__ above) */
#include <stdlib.h>   /* malloc */
int sa2v_coll_rskip;
static uint64_t rk_mtx, rk_scr, rk_calls, rk_nfar, rk_ver, rk_bad, rk_big, rk_bigbad, rk_edx_same, rk_ecx_same, rk_sw_same;
static uint32_t rk_badtype[4];
static inline double rk_ab(double v) { return v < 0 ? -v : v; }
static inline int rk_fin(double v) { return v == v && v < 1e30 && v > -1e30; }
static inline double rk_bnd(const u8 *g, uint32_t it) {
    return rk_ab(ldf(g + it + 0x14u)) + rk_ab(ldf(g + it + 0x18u)) + rk_ab(ldf(g + it + 0x1Cu)) + rk_ab(ldf(g + it + 0x20u));
}
/* 1 = the response certainly misses (see above) */
static inline __attribute__((always_inline)) int rk_far(const u8 *g, uint32_t ia, uint32_t ib, uint32_t tb) {
    if (g[ia + 1u] != 7u || !(g[ia + 4u] & 0x20u) || (g[ib + 4u] & 0x20u) || !tb) return 0;
    const uint32_t d = rd32(g + tb + 0x34u); if (!d) return 0;
    const double dx = (double)ldf(g + ia + 8u) - ldf(g + d + 0x14u), dy = (double)ldf(g + ia + 0xCu) - ldf(g + d + 0x18u),
                 dz = (double)ldf(g + ia + 0x10u) - ldf(g + d + 0x1Cu);
    const double ox = ldf(g + ib + 8u), oy = ldf(g + ib + 0xCu), oz = ldf(g + ib + 0x10u);
    const double off2 = ox * ox + oy * oy + oz * oz, d2 = dx * dx + dy * dy + dz * dz;
    if (!rk_fin(d2) || !rk_fin(off2)) return 0;
    const double r = (rk_bnd(g, ia) + __builtin_sqrt(off2) + rk_bnd(g, ib)) * 1.001 + 1.0;
    return rk_fin(r) && d2 > r * r;
}
#if !defined(__arm__)
/* host: every RK_BIG_EVERY-th decision hashes every 4 KB page of the guest window 0x400000-0xA000000 (exe data, heap, objects) before and
 * after the real response, with the other guest threads held (the glue's preemption filter, as coll_job=2's page compare), minus the main
 * stack pages 0x2980000-0x2A80000 (dead stack below ESP) and the three pages host threads advance (time / frame counters, VERIFIED by
 * coll_job: 0x1752000, 0x1769000, 0x1AFE000); the matrix scratch above the top is restored to its old bytes for the compare (dead). */
#define RK_BIG_EVERY 128u
#define RK_PLO 0x00400000u
#define RK_PHI 0x0A000000u
#define RK_NPG ((RK_PHI - RK_PLO) >> 12)
static uint64_t *rk_ph0;
static void rk_hash(const u8 *g, uint64_t *out) {
    for (uint32_t p = 0; p < RK_NPG; p++) {
        const uint32_t a = RK_PLO + (p << 12);
        if ((a >= 0x02980000u && a < 0x02A80000u) || a == 0x01752000u || a == 0x01769000u || a == 0x01AFE000u) { out[p] = 0; continue; }
        const uint64_t *w = (const uint64_t *)(g + a); uint64_t h = 1469598103934665603ull;
        for (int i = 0; i < 512; i++) h = (h ^ w[i]) * 1099511628211ull;
        out[p] = h;
    }
}
extern int (*volatile sa2v_preempt_filter)(void *);
static int rk_block(void *st) { (void)st; return 1; }
#endif
typedef struct { uint32_t a, n; } rk_rg;
static int rk_regions(const u8 *g, uint32_t ta, uint32_t tb, uint32_t ia, uint32_t ib, rk_rg *r) {
    int k = 0; const uint32_t t2[2] = { ta, tb }, it[2] = { ia, ib };
    for (int i = 0; i < 2; i++) {
        const uint32_t t = t2[i]; if (!t) continue;
        r[k].a = t; r[k++].n = 0x48u;   /* the task (ObjectMaster) */
        const uint32_t d = rd32(g + t + 0x34u); if (!d) continue;
        r[k].a = d; r[k++].n = 0x40u;   /* Data1 */
        const uint32_t c = rd32(g + d + 0x2Cu); if (!c) continue;
        r[k].a = c; r[k++].n = 0xA8u;   /* the collision record (0x47E520 allocates 0xA8 + a 4-byte tag) */
        const uint32_t ni = rd16z(g + c + 6u), ar = rd32(g + c + 0xCu);
        if (ar && ni && ni <= 64u) { r[k].a = ar; r[k++].n = ni * 0x30u; }
        (void)it;
    }
    r[k].a = 0x1A557FCu; r[k++].n = 4u;
    { const uint32_t top = rd32(g + 0x1A557FCu); r[k].a = top - 0x30u; r[k++].n = 0x60u; }   /* parent + current matrix */
    return k;
}
static __attribute__((noinline)) void *rk_verify(u8 *s, u8 *g, uint32_t pc) {
    const uint32_t ia = rd32(s + N_EAX), ib = rd32(s + N_ECX), tb = rd32(s + N_EDX), ta = rd32(s + N_EDI), esp = rd32(s + N_ESP);
    rk_rg r[12]; const int nr = rk_regions(g, ta, tb, ia, ib, r);
    static u8 snap[0x2000]; uint32_t o = 0;
    for (int i = 0; i < nr; i++) { if (o + r[i].n > sizeof snap) { r[i].n = 0; continue; } memcpy(snap + o, g + r[i].a, r[i].n); o += r[i].n; }
    ++rk_ver;
    const uint32_t top0 = rd32(g + 0x1A557FCu); u8 scr[0x30]; memcpy(scr, g + top0 + 0x30u, 0x30);
#if !defined(__arm__)
    const int big = (rk_ver % RK_BIG_EVERY) == 0;
    int (*pf0)(void *) = sa2v_preempt_filter;
    sa2v_preempt_filter = rk_block;   /* host: the other guest threads held for the whole verified call (no preemption inside it) */
    if (big) { if (!rk_ph0) rk_ph0 = (uint64_t *)malloc(2 * RK_NPG * sizeof(uint64_t)); rk_hash(g, rk_ph0); }
#endif
    uint32_t keep[4] = { rd32(s + N_EBX), rd32(s + N_EBP), rd32(s + N_ESI), rd32(s + N_EDI) };
    uint16_t sw0; memcpy(&sw0, s + N_SW, 2);
    const uint32_t edx0 = tb, ecx0 = ib;
    void *ret = (sa2v_coll_resp & 1) ? resp_on(s, pc, g) : tsx_485620(s, pc, g);
    uint16_t sw1; memcpy(&sw1, s + N_SW, 2);
    int bad = 0; o = 0;
    for (int i = 0; i < nr; i++) { if (r[i].n && memcmp(snap + o, g + r[i].a, r[i].n)) { bad |= 1;
#if !defined(__arm__)
            { static int sh; if (sh < 16) { sh++; uint32_t k = 0; while (k < r[i].n && snap[o + k] == g[r[i].a + k]) k++;
                fprintf(stderr, "RSKIP RDIFF region %d (base %08x) +%x: %02x -> %02x | B item flags %08x sizes %g %g %g %g off %g %g %g\n", i, r[i].a, k, snap[o + k], g[r[i].a + k],
                        rd32(g + ib + 4u), ldf(g + ib + 0x14u), ldf(g + ib + 0x18u), ldf(g + ib + 0x1Cu), ldf(g + ib + 0x20u), ldf(g + ib + 8u), ldf(g + ib + 0xCu), ldf(g + ib + 0x10u)); } }
#endif
        } o += r[i].n; }
    if (rd32(s + N_EBX) != keep[0] || rd32(s + N_EBP) != keep[1] || rd32(s + N_ESI) != keep[2] || rd32(s + N_EDI) != keep[3] || rd32(s + N_ESP) != esp + 4u) bad |= 2;
    if (((sw0 >> 11) & 7u) != ((sw1 >> 11) & 7u)) bad |= 4;
    if (memcmp(scr, g + top0 + 0x30u, 0x30)) rk_scr++;   /* the matrix scratch above the top (dead, informational) */
#if !defined(__arm__)
    if (big && rk_ph0) {
        u8 scr1[0x30]; memcpy(scr1, g + top0 + 0x30u, 0x30); memcpy(g + top0 + 0x30u, scr, 0x30);   /* compare without the dead scratch */
        uint64_t *ph1 = rk_ph0 + RK_NPG; rk_hash(g, ph1); memcpy(g + top0 + 0x30u, scr1, 0x30);
        rk_big++;
        int nd = 0; char b_[400]; int o_ = snprintf(b_, sizeof b_, "RSKIP PAGEDIFF types %u,%u:", g[ia + 1u], g[ib + 1u]);
        for (uint32_t p = 0; p < RK_NPG; p++) if (rk_ph0[p] != ph1[p]) { if (nd < 8) o_ += snprintf(b_ + o_, sizeof b_ - (size_t)o_, " %08x", RK_PLO + (p << 12)); nd++; }
        if (nd) { bad |= 8; rk_bigbad++; static int shown; if (shown < 24) { shown++; fprintf(stderr, "%s (%d pages)\n", b_, nd); } }
    }
    sa2v_preempt_filter = pf0;
#endif
    if (rd32(s + N_EDX) == edx0) rk_edx_same++;
    if (rd32(s + N_ECX) == ecx0) rk_ecx_same++;
    if ((sw0 & 0x4700u) == (sw1 & 0x4700u)) rk_sw_same++;
    if (bad) {
        rk_bad++;
        if (rk_badtype[0] < 8) { rk_badtype[0]++;
#if !defined(__arm__)
            fprintf(stderr, "RSKIP BAD mask %x types %u,%u ia %08x ib %08x ta %08x tb %08x\n", bad, g[ia + 1u], g[ib + 1u], ia, ib, ta, tb);
#endif
        }
    }
    return ret;
}
int sa2v_rskip_line(char *b, int n) {
    if (!rk_calls) return 0;
    return snprintf(b, (size_t)n, "RSKIP mode %d responses %llu far %llu (%.1f%%) mtx-held %llu verified %llu BAD %llu (globals checks %llu bad %llu) | real-miss regs: edx kept %llu ecx kept %llu cc kept %llu scratch-above-top changed %llu",
        sa2v_coll_rskip, (unsigned long long)rk_calls, (unsigned long long)rk_nfar, 100.0 * (double)rk_nfar / (double)rk_calls, (unsigned long long)rk_mtx, (unsigned long long)rk_ver,
        (unsigned long long)rk_bad, (unsigned long long)rk_big, (unsigned long long)rk_bigbad, (unsigned long long)rk_edx_same, (unsigned long long)rk_ecx_same,
        (unsigned long long)rk_sw_same, (unsigned long long)rk_scr);
}
/* called first in sub_485620 when sa2v_coll_rskip != 0; returns 1 when it handled the call */
int sa2v_rskip_try(void *state, uint32_t pc, void *memory, void **ret) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(sa2v_cj_busy != 0, 0) && sa2v_cj_wtp == sa2v_cj_selfid()) return 0;   /* the coll_job worker (private matrix words): unchanged */
    rk_calls++;
#if !defined(__arm__)
    if (rk_calls % 65536u == 0) { char b[400]; if (sa2v_rskip_line(b, sizeof b) > 0) fprintf(stderr, "%s\n", b); }
#endif
    if (!rk_far(g, rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX))) return 0;
    rk_nfar++;
    {   const uint32_t top = rd32(g + 0x1A557FCu);
        if (top - 0x30u < rd32(g + 0x267053Cu) || top > rd32(g + 0x2670588u) || memcmp(g + top, g + top - 0x30u, 0x30)) { rk_mtx++; return 0; } }
    if (sa2v_coll_rskip == 2) {
        *ret = rk_verify(s, g, pc); return 1;
    }
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);   /* RET */
    *ret = memory; return 1;
}
#if !defined(__arm__)
__attribute__((constructor)) static void rskip_env(void) { const char *e = getenv("SA2V_COLL_RSKIP"); if (e) sa2v_coll_rskip = atoi(e); }
#endif
