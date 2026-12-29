/* sa2v_hunt.c: exact x86c natives of the hunter (Knuckles / Rouge) per-tick collision-sensor chain and ground/wall routine
 * (hunt helper, 2026-10-31, branch hunt from rc29 75f43a8; generator tools/hunter/gen.sh).
 *
 * Why (host call-tree probe tools/hunter, rc29 keys, standing starts, 1500 calls of the hunter main 0x728D70, build/hm/logs
 * t8/t7/t18/t25.log): the main's tree is 174-336 us/tick on the host, ~75 % of it already native (0x48C290 collision query,
 * 0x4479E0 deform, 0x48CE40, 0x47CD60); the translated self time is spread over ~40 functions (57 us SH, 84 us AM). The four
 * largest translated pieces that x86c translates whole are this file's set (self us/tick SH / AM / DL / DC):
 *   0x461F10 (ground / wall sensor update, 1 call/tick)               7.6 / 8.0 / 5.7 / 7.3
 *   0x494DF0 (sensor ray: matrix set-up, 0x48C290 query, 0x48E8C0)     3.2 / 5.1 / 1.6 / 3.7
 *   0x48E8C0 (sensor polygon / water test; 6 calls/tick on AM)         2.1 / 23.4 / 1.9 / 1.9
 *   0x4951C0 (sensor driver: 0x47CD60 scan, 0x494DF0 twice)            1.2 / 1.1 / 1.1 / 1.1
 * (0x728D70 itself / 0x72A520 / 0x7358A0 have jump tables or indirect calls, 0x45B610 an undecided callee delta: not here.)
 *
 * What: the four functions translated by x86c (tools/x87sem/x86c, unchanged) from the game executable (listing nops that are no
 * branch target dropped), X86C_FNSTSW_STATE=1, the x87 semantics of sa2v_golemcoll.c (R() = the translated code's PC24
 * rounding, float stores rounded to float with quiet NaN, FCOM + FNSTSW images). Callee x87 deltas: measured on the host
 * (tools/hunter/tree_probe.c HM_DELTA) or derived by x86c (tools/hunter/deltas.py), build/hm/calls2.json. Calls inside the
 * set are C calls of the natives (nh_*); every other callee is called as the translated code calls it (sub_X through the
 * state; the CALL macro's memcpy / memset / _CIsqrt direct paths as in golemcoll). No cache, no skipped work: the same
 * instructions, every guest store, in order. Not reproduced (dead after the return, as in the other x86c natives): FOP/FIP,
 * the tag word, the integer flags, x87 register slots above TOP.
 *
 * Key: run.cfg hunt= (host env SA2V_HUNT), default 0 = the translated code (linked renamed tsx_X): one load and a branch per
 * entry. 1 = the natives. 2 = verify (hardware and host), per top-level entry, without running any callee twice:
 *   phase 1: the native runs (a logging copy: every own guest store is logged with the old bytes) with the REAL callees; each
 *            call leaving the set is recorded (callee, the whole state block before / after, and the bytes it changed in the
 *            guest stack between its ESP and the entry ESP + 40h);
 *   phase 2: the native's own stores are undone (newest first), the state block put back, and a copy of the TRANSLATED code
 *            (hut_*: lifted objects with the callees renamed, inside the set hut_*, outside huc_*) runs; each huc_ call is
 *            checked against the record (callee, EAX..EDI / ESP / CW / SW, its x87 inputs, the 16 argument bytes, a hash of
 *            the stack and matrix-stack windows = the memory it reads there) and its
 *            recorded effect (post-call state block, the changed stack bytes) is applied instead of calling it;
 *   compared: EAX..EDI / ESP, CW, SW, C1 + exception flags; every byte the native stored (its final value); the guest stack
 *   window [entry ESP - 4000h, entry ESP + 40h). The game continues with the translated result. A store the translated code
 *   makes and the native does not is seen only in the stack window (host: tools/hunter/diff.sh adds a page-dirty check of the
 *   whole guest memory, SA2V_HUNT_PAGES=1). HUNT line: entries per function, verified, mismatches (field mask, first field +
 *   byte), desync (a replayed call that did not match), overflow (a log or window too small). Live A/B (ab_live): hunt 0/1. */
#include <stdint.h>
#include <string.h>
typedef struct { uint32_t head, sc_gen, n_obj; uint32_t id[64]; uint32_t obj[64]; uint32_t idc[64]; } hunt_baf0_snap_t;
extern hunt_baf0_snap_t sa2v_baf0_snap __attribute__((weak));
extern volatile uint32_t sa2v_sc_gen __attribute__((weak));
extern uint32_t sa2v_ce40_hint_id __attribute__((weak)), sa2v_ce40_hint_obj __attribute__((weak));
extern void *sa2v_c290_fallback(void *state, uint32_t pc, void *memory) __attribute__((weak));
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
extern int sa2v_c290_direct(u8 *s, u8 *g, uint32_t obj_id, uint32_t edi) __attribute__((weak));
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

int sa2v_hunt;   /* run.cfg hunt= (main.c) / host env SA2V_HUNT: 1 = natives, 2 = verify */
int sa2v_hunt_mask = 15;   /* run.cfg hunt_mask= / host env SA2V_HUNT_MASK: which of the four entries (bit = HU_ENT index) are native */
enum { HU_N = 4 };
static uint32_t hu_ent[HU_N], hu_ver, hu_mism, hu_mfield, hu_first = 0xFFFFFFFFu, hu_first_off, hu_desync, hu_over, hu_nested;
#define HU_ENT(i) (hu_ent[i]++)

/* ---- verify (hunt=2) ---- */
enum { HU_SB = 4096, HU_SLO = 0x4000, HU_SHI = 0x40, HU_SW = HU_SLO + HU_SHI, HU_MLO = 0x60, HU_MW = 0x660, HU_LOG = 8192,
       HU_REC = 512, HU_POOL = 1 << 19, HU_NW = 3 };   /* (host maxima seen: 240 stores, 53 calls per entry) */
/* the verify copies hut_* poll this in place of sa2v_preempt_flag (renamed in the copies: tools/hunter/build_tree.sh, CMake):
 * always 0, so phase 2 never yields the guest baton, as the native in phase 1 does not (another guest thread's stores
 * would land between the two runs) */
volatile uint8_t hu_nopreempt_flag;
#define HU_MTOP 0x1A557FCu   /* the matrix-stack top pointer (the matrix natives push / pop 30h-byte matrices there) */
static uint32_t hu_la[HU_LOG]; static uint8_t hu_ln[HU_LOG], hu_lold[HU_LOG][8], hu_lnew[HU_LOG][8];
static unsigned hu_nlog; static int hu_lover; static uint32_t hu_lfn[HU_LOG];
/* a recorded call leaving the set: callee, x87 in / out counts, the state block before it (the compared inputs), the
 * bytes of the state block and of the guest stack window it changed, its own frame below its ESP included (runs in hu_pool:
 * u16 offset, u16 length, bytes for the state; u32 offset from the window base, u32 length, bytes for the stack) */
typedef struct { uint32_t va, esp, d0, d1, sruns, snr, wruns[HU_NW], wnr[HU_NW]; uint8_t args[16]; uint32_t pre[9], post[8], wh[HU_NW]; uint16_t cw1, sw1; uint8_t st[2][8], st1[2][8]; } hu_rec_t;
static hu_rec_t hu_rec[HU_REC]; static unsigned hu_nrec, hu_rp, hu_pp; static int hu_phase;   /* 1 record, 2 replay */
static uint8_t hu_pool[HU_POOL], hu_spre[HU_SB], hu_wpre[HU_NW][HU_SW], hu_w0[HU_NW][HU_SW], hu_w1[HU_NW][HU_SW];
/* the windows a callee's changes are recorded / replayed in, restored before phase 2 and compared after it: 0 the guest
 * stack [entry ESP - 4000h, entry ESP + 40h), 1 the matrix stack [P - 60h, P + 600h) around the entry top P, 2 the top
 * pointer [0x1A557FC] */
static uint32_t hu_wlo, hu_wl[HU_NW], hu_wn[HU_NW];
static inline int hu_inwin(uint32_t a) { for (unsigned w = 0; w < HU_NW; w++) if (a - hu_wl[w] < hu_wn[w]) return 1; return 0; }
/* a callee's memory inputs in the windows: a hash of each window before the call, checked again at the replay (FNV-1a over
 * words; the windows are whole multiples of 4 bytes) */
static uint32_t hu_hash(const u8 *p, unsigned n) { uint32_t h = 2166136261u; for (unsigned i = 0; i < n; i += 4) { h ^= rd32(p + i); h *= 16777619u; } return h; }
static void hu_logst(u8 *g, u8 *p, unsigned n) {
    if (hu_phase != 1) return;
    if (hu_nlog >= HU_LOG) { hu_lover = 1; return; }
    hu_lfn[hu_nlog] = sa2v_cur_fn; hu_la[hu_nlog] = (uint32_t)(p - g); hu_ln[hu_nlog] = (uint8_t)n; memcpy(hu_lold[hu_nlog], p, n); hu_nlog++;
}
/* the verify bodies' guest stores (state writes use swr32) */
static inline void swr32(u8 *p, uint32_t v) { wr32(p, v); }
static inline void lwr32(u8 *g, u8 *p, uint32_t v) { hu_logst(g, p, 4); wr32(p, v); }
static inline void lwr16(u8 *g, u8 *p, uint32_t v) { hu_logst(g, p, 2); wr16(p, v); }
static inline void lstf(u8 *g, u8 *p, float v) { hu_logst(g, p, 4); stf(p, v); }
static inline void lstd(u8 *g, u8 *p, double v) { hu_logst(g, p, 8); std_(p, v); }
static const unsigned hu_regs[9] = { N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP, N_CW };
static unsigned hu_runs(const u8 *a, const u8 *b, unsigned n, int wide, unsigned *nr) {   /* changed-byte runs of b vs a into the pool */
    unsigned i = 0, start = hu_pp; *nr = 0;
    while (i < n) {
        if (a[i] == b[i]) { i++; continue; }
        unsigned j = i; while (j < n && a[j] != b[j]) j++;
        const unsigned h = wide ? 8u : 4u;
        if (hu_pp + h + (j - i) > HU_POOL) { hu_over |= 1; return start; }
        if (wide) { const uint32_t o = i, l = j - i; memcpy(hu_pool + hu_pp, &o, 4); memcpy(hu_pool + hu_pp + 4, &l, 4); }
        else { const uint16_t o = (uint16_t)i, l = (uint16_t)(j - i); memcpy(hu_pool + hu_pp, &o, 2); memcpy(hu_pool + hu_pp + 2, &l, 2); }
        memcpy(hu_pool + hu_pp + h, b + i, j - i); hu_pp += h + (j - i); (*nr)++; i = j;
    }
    return start;
}
static void hu_apply(u8 *dst, unsigned p, unsigned nr, int wide, unsigned lim) {
    for (unsigned k = 0; k < nr; k++) {
        uint32_t o, l;
        if (wide) { memcpy(&o, hu_pool + p, 4); memcpy(&l, hu_pool + p + 4, 4); p += 8; }
        else { uint16_t o2, l2; memcpy(&o2, hu_pool + p, 2); memcpy(&l2, hu_pool + p + 2, 2); o = o2; l = l2; p += 4; }
        if (o + l <= lim) memcpy(dst + o, hu_pool + p, l);
        p += l;
    }
}
static inline unsigned hu_slot(const u8 *s, unsigned d, unsigned i) {   /* the state offset of x87 value i of d at the call */
    uint16_t sw; memcpy(&sw, s + N_SW, 2); return N_ST0 + N_STS * ((((unsigned)sw >> 11) + i) & 7u); (void)d;
}
/* phase 1: a call leaving the set, made for real and recorded (the CALL macro has written the registers, the x87 inputs
 * and the return address; s + N_ESP = the ESP at the callee's entry) */
static void hu_call_rec(gfn *fn, u8 *s, uint32_t va, u8 *g, unsigned d0, unsigned d1) {
    const uint32_t e = rd32(s + N_ESP);
    if (hu_nrec >= HU_REC) hu_over |= 2;
    hu_rec_t *R = hu_nrec < HU_REC ? &hu_rec[hu_nrec] : NULL;
    memcpy(hu_spre, s, HU_SB);
    for (unsigned w = 0; w < HU_NW; w++) memcpy(hu_wpre[w], g + hu_wl[w], hu_wn[w]);
    if (!(e - hu_wlo < (uint32_t)HU_SW)) hu_over |= 4;
    fn(s, va, g);
    if (!R) return;
    R->va = va; R->esp = e; R->d0 = d0; R->d1 = d1;
    for (unsigned w = 0; w < HU_NW; w++) R->wh[w] = hu_hash(hu_wpre[w], hu_wn[w]);
    for (unsigned i = 0; i < 9; i++) R->pre[i] = rd32(hu_spre + hu_regs[i]);
    memcpy(&R->pre[8], hu_spre + N_CW, 2); { uint16_t sw; memcpy(&sw, hu_spre + N_SW, 2); R->pre[8] = (R->pre[8] & 0xFFFFu) | (uint32_t)sw << 16; }
    for (unsigned i = 0; i < d0 && i < 2; i++) memcpy(R->st[i], hu_spre + hu_slot(hu_spre, d0, i), 8);
    memcpy(R->args, g + e + 4, 16);
    R->sruns = hu_runs(hu_spre, s, HU_SB, 0, &R->snr);
    for (unsigned i = 0; i < 8; i++) R->post[i] = rd32(s + hu_regs[i]);
    memcpy(&R->cw1, s + N_CW, 2); memcpy(&R->sw1, s + N_SW, 2);
    for (unsigned i = 0; i < d1 && i < 2; i++) memcpy(R->st1[i], s + hu_slot(s, d1, i), 8);
    for (unsigned w = 0; w < HU_NW; w++) R->wruns[w] = hu_runs(hu_wpre[w], g + hu_wl[w], hu_wn[w], 1, &R->wnr[w]);
    hu_nrec++;
}
/* phase 2: the translated copy's call leaving the set (huc_X): checked against the record, its effect applied */
static void *hu_replay(void *state, uint32_t va, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if ((hu_phase != 2 && hu_phase != 3) || hu_rp >= hu_nrec) { hu_desync++; hu_phase = 3; return memory; }
    hu_rec_t *R = &hu_rec[hu_rp++];
    const uint32_t e = rd32(s + N_ESP);
    int bad = R->va != va || e != R->esp;
    for (unsigned i = 0; i < 8; i++) bad |= rd32(s + hu_regs[i]) != R->pre[i];
    { uint16_t cw, sw; memcpy(&cw, s + N_CW, 2); memcpy(&sw, s + N_SW, 2); bad |= cw != (R->pre[8] & 0xFFFFu) || (sw & 0x3800u) != ((R->pre[8] >> 16) & 0x3800u); }
    for (unsigned i = 0; i < R->d0 && i < 2; i++) bad |= memcmp(s + hu_slot(s, R->d0, i), R->st[i], 8) != 0;
    bad |= memcmp(g + e + 4, R->args, 16) != 0;
    for (unsigned w = 0; w < HU_NW; w++) bad |= hu_hash(g + hu_wl[w], hu_wn[w]) != R->wh[w];
    if (bad) { hu_desync++; hu_phase = 3; }   /* (the recorded effect is still applied: the copy runs on as far as it can) */
    hu_apply(s, R->sruns, R->snr, 0, HU_SB);
    /* the outputs, also where the callee left a byte as the native's state already had it */
    for (unsigned i = 0; i < 8; i++) wr32(s + hu_regs[i], R->post[i]);
    memcpy(s + N_CW, &R->cw1, 2); memcpy(s + N_SW, &R->sw1, 2);
    for (unsigned i = 0; i < R->d1 && i < 2; i++) memcpy(s + hu_slot(s, R->d1, i), R->st1[i], 8);
    for (unsigned w = 0; w < HU_NW; w++) if (R->wnr[w]) hu_apply(g + hu_wl[w], R->wruns[w], R->wnr[w], 1, hu_wn[w]);
    return memory;
}
/* host only (SA2V_HUNT_PAGES=1): phase 2 runs with the guest memory read-only; the first write to a page saves its content and
 * opens it; afterwards every changed byte outside the native's stores and the stack window is a store the native did not make */
#if !defined(__arm__)
#include <signal.h>
#include <sys/mman.h>
#include <pthread.h>
#include <unistd.h>
#include "sa2v_rt.h"
enum { HU_PG = 4096, HU_MAXPG = 512, HU_GLO = 0x10000 };   /* [HU_GLO, SA2V_WINDOW_HI): the harness's RW guest window */
#define HU_GHI ((uint32_t)SA2V_WINDOW_HI)
static u8 *hu_g; static int hu_pages = -1, hu_pgon; static unsigned hu_npg; static uint32_t hu_pga[HU_MAXPG];
static u8 hu_pgc[HU_MAXPG][HU_PG], hu_pgf[HU_MAXPG]; static pthread_t hu_main; static uint32_t hu_foreign; static uint32_t hu_extra, hu_extra_first = 0xFFFFFFFFu; static struct sigaction hu_old_bus, hu_old_segv;
static void hu_fault(int sig, siginfo_t *si, void *uc) {
    u8 *a = (u8 *)si->si_addr;
    if (hu_pgon && a >= hu_g + HU_GLO && a < hu_g + HU_GHI && hu_npg < HU_MAXPG) {
        const uint32_t pa = (uint32_t)((a - hu_g) & ~(uintptr_t)(HU_PG - 1));
        memcpy(hu_pgc[hu_npg], hu_g + pa, HU_PG); hu_pgf[hu_npg] = !pthread_equal(pthread_self(), hu_main); hu_pga[hu_npg++] = pa;
        mprotect(hu_g + pa, HU_PG, PROT_READ | PROT_WRITE); return;
    }
    struct sigaction *o = sig == SIGBUS ? &hu_old_bus : &hu_old_segv;   /* not ours: the harness's handler */
    if (o->sa_flags & SA_SIGINFO) o->sa_sigaction(sig, si, uc); else { sigaction(sig, o, NULL); }
}
static void hu_pg_begin(u8 *g) {
    if (hu_pages < 0) {
        const char *e = getenv("SA2V_HUNT_PAGES"); hu_pages = e && atoi(e);
        if (hu_pages) { struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = hu_fault; sa.sa_flags = SA_SIGINFO;
            sigaction(SIGBUS, &sa, &hu_old_bus); sigaction(SIGSEGV, &sa, &hu_old_segv); }
    }
    if (!hu_pages) return;
    hu_g = g; hu_npg = 0; hu_main = pthread_self(); hu_pgon = 1; mprotect(g + HU_GLO, HU_GHI - HU_GLO, PROT_READ);
}
static int hu_logged(uint32_t a) { for (unsigned i = 0; i < hu_nlog; i++) if (a - hu_la[i] < hu_ln[i]) return 1; return 0; }
static unsigned hu_pg_end(u8 *g) {
    if (!hu_pages) return 0;
    hu_pgon = 0; mprotect(g + HU_GLO, HU_GHI - HU_GLO, PROT_READ | PROT_WRITE);
    unsigned bad = 0;
    if (hu_npg >= HU_MAXPG) hu_over |= 8;
    for (unsigned k = 0; k < hu_npg; k++)
        if (hu_pgf[k]) hu_foreign++;   /* first written by another thread (the host's job / audio threads): not compared */
        else for (unsigned b = 0; b < HU_PG; b++) {
            const uint32_t a = hu_pga[k] + b;
            if (g[a] == hu_pgc[k][b] || hu_inwin(a) || hu_logged(a)) continue;
            bad = 1; hu_extra++; if (hu_extra_first == 0xFFFFFFFFu) hu_extra_first = a;
        }
    return bad;
}
#else
static void hu_pg_begin(u8 *g) { (void)g; }
static unsigned hu_pg_end(u8 *g) { (void)g; return 0; }
#endif
static uint32_t hu_dbg_a, hu_dbg_n, hu_dbg_t; static int hu_dbg_on = -1;
#if !defined(__arm__)
/* host debug only (hunt=4): full-memory lockstep of one entry: the translated function (real callees) on a copy of the guest
 * window, then the native on the original; the first differences are printed (HULOCK), the native's result is kept */
static void *hu_lock(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *tsx) {
    static u8 *A, *B, sa[HU_SB], sb[HU_SB]; static int busy, n; const uint32_t lo = 0x10000, hi = HU_GHI;
    if (busy || n >= 40) return nat(s, pc, g);
    busy = 1; n++;
    if (!A) { A = malloc(hi - lo); B = malloc(hi - lo); }
    memcpy(A, g + lo, hi - lo); memcpy(sa, s, HU_SB);
    tsx(s, pc, g);
    memcpy(B, g + lo, hi - lo); memcpy(sb, s, HU_SB);
    memcpy(g + lo, A, hi - lo); memcpy(s, sa, HU_SB);
    nat(s, pc, g);
    unsigned c = 0;
    for (unsigned i = 0; i < 8; i++) if (rd32(s + hu_regs[i]) != rd32(sb + hu_regs[i])) printf("HULOCK %06x #%d reg %u nat %08x tsx %08x\n", pc, n, i, rd32(s + hu_regs[i]), rd32(sb + hu_regs[i]));
    for (uint32_t k = 0; k < hi - lo && c < 12; k += 4) if (memcmp(g + lo + k, B + k, 4)) { c++;
        printf("HULOCK %06x #%d mem %08x nat %08x tsx %08x (entry esp %08x)\n", pc, n, lo + k, rd32(g + lo + k), rd32(B + k), rd32(sa + N_ESP)); }
    if (!c) printf("HULOCK %06x #%d same\n", pc, n);
    fflush(stdout); busy = 0; return g;
}
#endif
static void *hu_verify(u8 *s, uint32_t pc, u8 *g, gfn *vnat, gfn *nat, gfn *tcopy) {
    static u8 sv[HU_SB], sn[HU_SB];
    static int busy;
    if (busy) { hu_nested++; return nat(s, pc, g); }   /* reached from a real callee in phase 1: part of that callee's effect */
    busy = 1;
    const uint32_t e = rd32(s + N_ESP); hu_wlo = e - HU_SLO;
    hu_wl[0] = hu_wlo; hu_wn[0] = HU_SW; hu_wl[1] = rd32(g + HU_MTOP) - HU_MLO; hu_wn[1] = HU_MW;
    hu_wl[2] = HU_MTOP; hu_wn[2] = 4;   /* the top pointer itself: the matrix natives' hidden input */
    memcpy(sv, s, HU_SB);
    for (unsigned w = 0; w < HU_NW; w++) memcpy(hu_w0[w], g + hu_wl[w], hu_wn[w]);
    hu_nlog = 0; hu_lover = 0; hu_nrec = 0; hu_rp = 0; hu_pp = 0; hu_phase = 1;
    vnat(s, pc, g);
    hu_phase = 0;
    memcpy(sn, s, HU_SB); for (unsigned w = 0; w < HU_NW; w++) memcpy(hu_w1[w], g + hu_wl[w], hu_wn[w]);
    for (unsigned i = 0; i < hu_nlog; i++) memcpy(hu_lnew[i], g + hu_la[i], hu_ln[i]);
    for (unsigned i = hu_nlog; i-- > 0;) memcpy(g + hu_la[i], hu_lold[i], hu_ln[i]);
    memcpy(s, sv, HU_SB); for (unsigned w = 0; w < HU_NW; w++) memcpy(g + hu_wl[w], hu_w0[w], hu_wn[w]);
    hu_pg_begin(g);
    hu_phase = 2;
    tcopy(s, pc, g);
    const int dsy = hu_phase == 3 || hu_rp != hu_nrec;
    hu_phase = 0;
    unsigned bad = hu_pg_end(g) ? 1u << 15 : 0;
    const struct { unsigned off, len; } F[] = {
        {N_EAX, 4}, {N_ECX, 4}, {N_EDX, 4}, {N_EBX, 4}, {N_EBP, 4}, {N_ESI, 4}, {N_EDI, 4}, {N_ESP, 4},
        {N_CW, 2}, {N_SW, 2}, {N_SWF + 3, 1}, {N_SWF + 9, 11}};   /* x87 flag bytes: C1 + the exception flags (as golemcoll) */
#define HU_BAD(bit, a, b, n) do { if (memcmp((a), (b), (n))) { bad |= 1u << (bit); \
        if (hu_first == 0xFFFFFFFFu) { unsigned k_ = 0; while (k_ < (unsigned)(n) && ((const u8 *)(a))[k_] == ((const u8 *)(b))[k_]) k_++; \
            hu_first = (bit); hu_first_off = k_; } } } while (0)
    for (unsigned i = 0; i < sizeof F / sizeof F[0]; i++) HU_BAD(i, s + F[i].off, sn + F[i].off, F[i].len);
    HU_BAD(12, g + hu_wl[0], hu_w1[0], hu_wn[0]);
    HU_BAD(16, g + hu_wl[1], hu_w1[1], hu_wn[1]);
    HU_BAD(17, g + hu_wl[2], hu_w1[2], hu_wn[2]);
#if !defined(__arm__)
    if (hu_dbg_on < 0) hu_dbg_on = getenv("SA2V_HUNT_DBG") != NULL;
    for (unsigned w = 0; hu_dbg_on && w < HU_NW; w++) if (memcmp(g + hu_wl[w], hu_w1[w], hu_wn[w])) { unsigned k = 0, c = 0; for (; k < hu_wn[w]; k++) if (g[hu_wl[w] + k] != hu_w1[w][k] && c++ < 6)
        printf("HUDBG win %u %08x: tsx %02x nat %02x\n", w, hu_wl[w] + k, g[hu_wl[w] + k], hu_w1[w][k]); }
#endif
    for (unsigned i = 0; i < hu_nlog; i++) {   /* a byte the native stored: its final value (a later store of the same bytes wins) */
        int last = 1; for (unsigned j = i + 1; j < hu_nlog && last; j++) if (hu_la[j] == hu_la[i] && hu_ln[j] == hu_ln[i]) last = 0;
        if (last && !hu_inwin(hu_la[i])) { HU_BAD(13, g + hu_la[i], hu_lnew[i], hu_ln[i]);
#if !defined(__arm__)
            if (hu_dbg_on && memcmp(g + hu_la[i], hu_lnew[i], hu_ln[i])) { uint32_t a_ = 0, b_ = 0; memcpy(&a_, g + hu_la[i], hu_ln[i] > 4 ? 4 : hu_ln[i]); memcpy(&b_, hu_lnew[i], hu_ln[i] > 4 ? 4 : hu_ln[i]);
                printf("HUDBG mem %08x n %u (store %u of %u by %06x): tsx %08x nat %08x old %08x\n", hu_la[i], hu_ln[i], i, hu_nlog, hu_lfn[i], a_, b_, *(uint32_t *)hu_lold[i]); }
#endif
        }
    }
#undef HU_BAD
    if (dsy) bad |= 1u << 14;
    hu_ver++; hu_mfield |= bad; hu_mism += bad != 0; hu_over |= hu_lover ? 16 : 0;
#if !defined(__arm__)
    static int shown;
    if (bad && shown++ < 8) { printf("HUVERIFY FAIL fn %06x fields 0x%x eax %08x/%08x log %u rec %u/%u\n", pc, bad, rd32(s + N_EAX), rd32(sn + N_EAX), hu_nlog, hu_rp, hu_nrec); fflush(stdout); }
#endif
    busy = 0;
    return g;
}
void sa2v_hunt_dump(void (*out)(const char *)) {
    if (!sa2v_hunt && !hu_ver) return;
    char b[360];
    snprintf(b, sizeof b, "HUNT mode %d entries 4951c0 %u 494df0 %u 48e8c0 %u 461f10 %u verify %u mism %u fields 0x%x first %d+%u desync %u nested %u overflow 0x%x"
#if !defined(__arm__)
             " extra %u first_extra %08x foreign_pages %u"
#endif
             , sa2v_hunt, (unsigned)hu_ent[0], (unsigned)hu_ent[1], (unsigned)hu_ent[2], (unsigned)hu_ent[3], (unsigned)hu_ver, (unsigned)hu_mism,
             (unsigned)hu_mfield, hu_first == 0xFFFFFFFFu ? -1 : (int)hu_first, (unsigned)hu_first_off, (unsigned)hu_desync,
             (unsigned)hu_nested, (unsigned)hu_over
#if !defined(__arm__)
             , (unsigned)hu_extra, (unsigned)hu_extra_first, (unsigned)hu_foreign
#endif
             );
    out(b);
}
#if !defined(__arm__)
static void hu_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void hunt_env(void) { const char *e = getenv("SA2V_HUNT"); if (e) sa2v_hunt = atoi(e);
    e = getenv("SA2V_HUNT_MASK"); if (e) sa2v_hunt_mask = atoi(e); }
__attribute__((destructor)) static void hunt_stats(void) { sa2v_hunt_dump(hu_out); }
static uint32_t hu_calls;
#define HU_COUNT() do { if (++hu_calls % 1024u == 0) sa2v_hunt_dump(hu_out); } while (0)
#else
#define HU_COUNT() ((void)0)
#endif
/* the verify bodies' CALL: no direct paths; the state written with swr32, the return address push logged; a call leaving
 * the set recorded (VCALL), a call inside it direct (VCALLN, of the logging native) */
#define VCALL_(fn, va, ret, d0, d1, how) do { \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        lwr32(g, g + (uint32_t)(esp - 4), (ret)); \
        swr32(s + N_EAX, eax); swr32(s + N_ECX, ecx); swr32(s + N_EDX, edx); swr32(s + N_EBX, ebx); \
        swr32(s + N_EBP, ebp); swr32(s + N_ESI, esi); swr32(s + N_EDI, edi); swr32(s + N_ESP, esp - 4); \
        how; MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
#define VCALL(fn, va, ret, d0, d1) VCALL_(fn, va, ret, d0, d1, hu_call_rec(fn, s, (va), g, (d0), (d1)))
#define VCALLN(fn, va, ret, d0, d1) VCALL_(fn, va, ret, d0, d1, fn(s, (va), g))
#define VX86C_EPILOGUE \
    swr32(s + N_EAX, eax); swr32(s + N_ECX, ecx); swr32(s + N_EDX, edx); swr32(s + N_EBX, ebx); \
    swr32(s + N_EBP, ebp); swr32(s + N_ESI, esi); swr32(s + N_EDI, edi); swr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top_out << 11)); memcpy(s + N_SW, &sw_, 2); }

/* ==== generated by tools/hunter/gen.sh (do not edit below; regenerate) ==== */
gfn sub_4273b0, sub_4274e0, sub_4275b0, sub_427680, sub_45a870, sub_476cc0, sub_476d80, sub_47cd60, sub_7acde0, sub_426cc0, sub_48c290, sub_77fc30, sub_427470, sub_427750, sub_48af70, sub_48b020, sub_48b130, sub_48b230, sub_77f3a0, sub_7bdee0, sub_8287c0, sub_859b6a, sub_86bc80, sub_4469e0, sub_44b260, sub_463870, sub_463ee0, sub_464680, sub_464960, sub_464b60, sub_464c70, sub_464cc0, sub_464e30, sub_4659a0, sub_465db0, sub_468e70, sub_468fa0, sub_48baf0, sub_48ce40, sub_77fba0, sub_780310, sub_86bf10;
gfn tsx_48e8c0, tsx_494df0, tsx_4951c0, tsx_461f10;
gfn hut_48e8c0, hut_494df0, hut_4951c0, hut_461f10;
static void *nh_48e8c0(void *, uint32_t, void *); static void *vnh_48e8c0(void *, uint32_t, void *);
static void *nh_494df0(void *, uint32_t, void *); static void *vnh_494df0(void *, uint32_t, void *);
static void *nh_4951c0(void *, uint32_t, void *); static void *vnh_4951c0(void *, uint32_t, void *);
static void *nh_461f10(void *, uint32_t, void *); static void *vnh_461f10(void *, uint32_t, void *);
void *huc_4273b0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x4273b0u, g); }
void *huc_4274e0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x4274e0u, g); }
void *huc_4275b0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x4275b0u, g); }
void *huc_427680(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x427680u, g); }
void *huc_45a870(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x45a870u, g); }
void *huc_476cc0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x476cc0u, g); }
void *huc_476d80(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x476d80u, g); }
void *huc_47cd60(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x47cd60u, g); }
void *huc_7acde0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x7acde0u, g); }
void *huc_426cc0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x426cc0u, g); }
void *huc_48c290(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x48c290u, g); }
void *huc_77fc30(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x77fc30u, g); }
void *huc_427470(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x427470u, g); }
void *huc_427750(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x427750u, g); }
void *huc_48af70(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x48af70u, g); }
void *huc_48b020(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x48b020u, g); }
void *huc_48b130(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x48b130u, g); }
void *huc_48b230(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x48b230u, g); }
void *huc_77f3a0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x77f3a0u, g); }
void *huc_7bdee0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x7bdee0u, g); }
void *huc_8287c0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x8287c0u, g); }
void *huc_8290a0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x8290a0u, g); }
void *huc_859b6a(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x859b6au, g); }
void *huc_86bc80(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x86bc80u, g); }
void *huc_4469e0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x4469e0u, g); }
void *huc_44b260(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x44b260u, g); }
void *huc_463870(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x463870u, g); }
void *huc_463ee0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x463ee0u, g); }
void *huc_464680(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x464680u, g); }
void *huc_464960(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x464960u, g); }
void *huc_464b60(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x464b60u, g); }
void *huc_464c70(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x464c70u, g); }
void *huc_464cc0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x464cc0u, g); }
void *huc_464e30(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x464e30u, g); }
void *huc_4659a0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x4659a0u, g); }
void *huc_465db0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x465db0u, g); }
void *huc_468e70(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x468e70u, g); }
void *huc_468fa0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x468fa0u, g); }
void *huc_48baf0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x48baf0u, g); }
void *huc_48ce40(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x48ce40u, g); }
void *huc_77fba0(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x77fba0u, g); }
void *huc_780310(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x780310u, g); }
void *huc_86bf10(void *s, uint32_t pc, void *g) { (void)pc; return hu_replay(s, 0x86bf10u, g); }

/* guest 0x48E8C0 (x86c) */
#include "sa2v_r24x.h"   /* r24x: fast exact PC24 rounding of the bodies below (tools/r24x/patch.py) */
static inline __attribute__((always_inline)) int body_48e8c0(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE_N(0)
    R24X_ENTER(case 1: goto R24X_L_1; case 2: goto R24X_L_2; case 3: goto R24X_L_3; case 4: goto R24X_L_4; case 5: goto R24X_L_5; case 6: goto R24X_L_6; case 7: goto R24X_L_7; case 8: goto R24X_L_8; case 9: goto R24X_L_9; case 10: goto R24X_L_10; case 11: goto R24X_L_11; case 12: goto R24X_L_12; case 13: goto R24X_L_13; case 14: goto R24X_L_14; case 15: goto R24X_L_15; case 16: goto R24X_L_16; case 17: goto R24X_L_17;, r24x_xd, top_out = top0;, 1)
        L_48e8c0: COVX(0x48e8c0);
        /* 48e8c0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; XW32(gp(g, esp), t0);
        /* 48e8c1 mov ebp, esp */
        ebp = esp;
        /* 48e8c3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 48e8c6 mov eax, 0x3074 */
        eax = 0x3074u;
        /* 48e8cb call 0x7bdee0 */
        R24X_CHK(0);
        CALL(sub_7bdee0, 0x7bdee0u, 0x48e8d0u, 0, 0);
        R24X_L_1: R24X_SEG(1, r24x_xd, 1);
        /* 48e8d0 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 48e8d3 lea ecx, [eax + 0xc] */
        ecx = (uint32_t)(eax + 0xcu);
        /* 48e8d6 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; XW32(gp(g, esp), t2);
        /* 48e8d7 mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 48e8da add eax, 0x2c */
        const uint32_t t3 = (uint32_t)(eax + 0x2cu);
        eax = t3;
        /* 48e8dd push esi */
        const uint32_t t4 = esi;
        esp -= 4; XW32(gp(g, esp), t4);
        /* 48e8de mov dword ptr [eax], 0x0 */
        XW32(gp(g, eax), 0x0u);
        /* 48e8e4 mov dword ptr [ecx], 0x0 */
        XW32(gp(g, ecx), 0x0u);
        /* 48e8ea mov esi, dword ptr [ebx + 0x4] */
        esi = rd32((gp(g, ebx) + 0x4));
        /* 48e8ed push edi */
        const uint32_t t5 = edi;
        esp -= 4; XW32(gp(g, esp), t5);
        /* 48e8ee mov dword ptr [esp + 0x40], ecx */
        XW32((gp(g, esp) + 0x40), ecx);
        /* 48e8f2 mov dword ptr [esp + 0x3c], eax */
        XW32((gp(g, esp) + 0x3c), eax);
        /* 48e8f6 mov ecx, 0xa */
        ecx = 0xau;
        /* 48e8fb lea edi, [esp + 0x48] */
        edi = (uint32_t)(esp + 0x48u);
        /* 48e8ff lea eax, [esp + 0x48] */
        eax = (uint32_t)(esp + 0x48u);
        /* 48e903 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { R24X_LOOPCHK(); XW32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 48e905 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 48e90b mov dword ptr [esp + 0x7c], eax */
        XW32((gp(g, esp) + 0x7c), eax);
        /* 48e90f lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 48e912 mov dword ptr [esp + 0x18], 0x0 */
        XW32((gp(g, esp) + 0x18), 0x0u);
        /* 48e91a cmp eax, dword ptr [0x2670588] */
        const uint32_t t6 = eax;
        const uint32_t t7 = rd32(g + (uint32_t)(0x2670588u));
        /* 48e920 ja 0x48e932 */
        if (t6 > t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_48e932;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_48e922;
        L_48e932: COVX(0x48e932);
        /* 48e932 test esi, esi */
        const uint32_t t8 = (esi & esi);
        /* 48e934 je 0x48e94d */
        if (t8 == 0) {
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_48e94d;
        }
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_48e936;
        L_48e922: COVX(0x48e922);
        /* 48e922 mov ecx, 0xc */
        ecx = 0xcu;
        /* 48e927 mov edi, eax */
        edi = eax;
        /* 48e929 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { R24X_LOOPCHK(); XW32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 48e92b mov dword ptr [0x1a557fc], eax */
        XW32(g + (uint32_t)(0x1a557fcu), eax);
        /* 48e930 mov esi, eax */
        esi = eax;
        R24X_LOOPCHK();
        goto L_48e932;
        L_48e94d: COVX(0x48e94d);
        /* 48e94d test byte ptr [ebx], 0x1 */
        const uint32_t t9 = ((uint32_t)g[(uint32_t)(ebx)] & 0x1u);
        /* 48e950 jne 0x48e973 */
        if (t9 != 0) {
        fl_z = t9 == 0; fl_s = ((int8_t)t9 < 0);
        goto L_48e973;
        }
        fl_z = t9 == 0; fl_s = ((int8_t)t9 < 0);
        goto L_48e952;
        L_48e936: COVX(0x48e936);
        /* 48e936 push 0x30 */
        const uint32_t t10 = 0x30u;
        esp -= 4; XW32(gp(g, esp), t10);
        /* 48e938 push 0x0 */
        const uint32_t t11 = 0x0u;
        esp -= 4; XW32(gp(g, esp), t11);
        /* 48e93a push esi */
        const uint32_t t12 = esi;
        esp -= 4; XW32(gp(g, esp), t12);
        /* 48e93b call 0x7acde0 */
        R24X_CHK(0);
        CALL(sub_7acde0, 0x7acde0u, 0x48e940u, 0, 0);
        R24X_L_2: R24X_SEG(2, r24x_xd, 1);
        /* 48e940 fld1  */
        /* 48e942 fst dword ptr [esi] */
        XSTF(gp(g, esi), (float)1.0);
        /* 48e944 add esp, 0xc */
        const uint32_t t13 = (uint32_t)(esp + 0xcu);
        esp = t13;
        /* 48e947 fst dword ptr [esi + 0x14] */
        XSTF((gp(g, esi) + 0x14), (float)1.0);
        /* 48e94a fstp dword ptr [esi + 0x28] */
        XSTF((gp(g, esi) + 0x28), (float)1.0);
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        R24X_LOOPCHK();
        goto L_48e94d;
        L_48e973: COVX(0x48e973);
        /* 48e973 test byte ptr [ebx], 0x2 */
        const uint32_t t14 = ((uint32_t)g[(uint32_t)(ebx)] & 0x2u);
        /* 48e976 jne 0x48e9b7 */
        if (t14 != 0) {
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_48e9b7;
        }
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_48e978;
        L_48e952: COVX(0x48e952);
        /* 48e952 fld dword ptr [ebx + 0x10] */
        const double t15 = (double)ldf((gp(g, ebx) + 0x10));
        /* 48e955 sub esp, 0xc */
        const uint32_t t16 = (uint32_t)(esp - 0xcu);
        const uint32_t t17 = esp;
        esp = t16;
        /* 48e958 fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t15);
        /* 48e95c mov eax, esi */
        eax = esi;
        /* 48e95e fld dword ptr [ebx + 0xc] */
        const double t18 = (double)ldf((gp(g, ebx) + 0xc));
        /* 48e961 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t18);
        /* 48e965 fld dword ptr [ebx + 0x8] */
        const double t19 = (double)ldf((gp(g, ebx) + 0x8));
        /* 48e968 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t19);
        /* 48e96b call 0x427470 */
        R24X_CHK(0);
        CALL(sub_427470, 0x427470u, 0x48e970u, 0, 0);
        R24X_L_3: R24X_SEG(3, r24x_xd, 1);
        /* 48e970 add esp, 0xc */
        const uint32_t t20 = (uint32_t)(esp + 0xcu);
        esp = t20;
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        R24X_LOOPCHK();
        goto L_48e973;
        L_48e9b7: COVX(0x48e9b7);
        /* 48e9b7 test byte ptr [ebx], 0x4 */
        const uint32_t t21 = ((uint32_t)g[(uint32_t)(ebx)] & 0x4u);
        /* 48e9ba jne 0x48e9db */
        if (t21 != 0) {
        fl_z = t21 == 0; fl_s = ((int8_t)t21 < 0);
        goto L_48e9db;
        }
        fl_z = t21 == 0; fl_s = ((int8_t)t21 < 0);
        goto L_48e9bc;
        L_48e978: COVX(0x48e978);
        /* 48e978 mov eax, dword ptr [ebx + 0x1c] */
        eax = rd32((gp(g, ebx) + 0x1c));
        /* 48e97b test eax, eax */
        const uint32_t t22 = (eax & eax);
        /* 48e97d je 0x48e98d */
        if (t22 == 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_48e98d;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_48e97f;
        L_48e9db: COVX(0x48e9db);
        /* 48e9db cmp word ptr [esp + 0x5c], 0x0 */
        const uint32_t t23 = rd16z((gp(g, esp) + 0x5c));
        const uint32_t t24 = 0x0u;
        /* 48e9e1 je 0x48ed4f */
        if ((uint16_t)t23 == (uint16_t)t24) {
        fl_z = (uint16_t)t23 == (uint16_t)t24; fl_s = ((int16_t)(uint16_t)(t23 - t24) < 0);
        goto L_48ed4f;
        }
        fl_z = (uint16_t)t23 == (uint16_t)t24; fl_s = ((int16_t)(uint16_t)(t23 - t24) < 0);
        goto L_48e9e7;
        L_48e9bc: COVX(0x48e9bc);
        /* 48e9bc fld dword ptr [ebx + 0x28] */
        const double t25 = (double)ldf((gp(g, ebx) + 0x28));
        /* 48e9bf sub esp, 0xc */
        const uint32_t t26 = (uint32_t)(esp - 0xcu);
        const uint32_t t27 = esp;
        esp = t26;
        /* 48e9c2 fstp dword ptr [esp + 0x8] */
        XSTF((gp(g, esp) + 0x8), (float)t25);
        /* 48e9c6 fld dword ptr [ebx + 0x24] */
        const double t28 = (double)ldf((gp(g, ebx) + 0x24));
        /* 48e9c9 fstp dword ptr [esp + 0x4] */
        XSTF((gp(g, esp) + 0x4), (float)t28);
        /* 48e9cd fld dword ptr [ebx + 0x20] */
        const double t29 = (double)ldf((gp(g, ebx) + 0x20));
        /* 48e9d0 fstp dword ptr [esp] */
        XSTF(gp(g, esp), (float)t29);
        /* 48e9d3 call 0x427750 */
        R24X_CHK(0);
        CALL(sub_427750, 0x427750u, 0x48e9d8u, 0, 0);
        R24X_L_4: R24X_SEG(4, r24x_xd, 1);
        /* 48e9d8 add esp, 0xc */
        const uint32_t t30 = (uint32_t)(esp + 0xcu);
        esp = t30;
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        R24X_LOOPCHK();
        goto L_48e9db;
        L_48e98d: COVX(0x48e98d);
        /* 48e98d mov eax, dword ptr [ebx + 0x18] */
        eax = rd32((gp(g, ebx) + 0x18));
        /* 48e990 test eax, eax */
        const uint32_t t31 = (eax & eax);
        /* 48e992 je 0x48e9a2 */
        if (t31 == 0) {
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_48e9a2;
        }
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_48e994;
        L_48e97f: COVX(0x48e97f);
        /* 48e97f push eax */
        const uint32_t t32 = eax;
        esp -= 4; XW32(gp(g, esp), t32);
        /* 48e980 mov ebx, esi */
        ebx = esi;
        /* 48e982 call 0x427680 */
        R24X_CHK(0);
        CALL(sub_427680, 0x427680u, 0x48e987u, 0, 0);
        R24X_L_5: R24X_SEG(5, r24x_xd, 1);
        /* 48e987 mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 48e98a add esp, 0x4 */
        const uint32_t t33 = (uint32_t)(esp + 0x4u);
        esp = t33;
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        R24X_LOOPCHK();
        goto L_48e98d;
        L_48ed4f: COVX(0x48ed4f);
        /* 48ed4f lea eax, [esi - 0x30] */
        eax = (uint32_t)(esi + 0xffffffd0u);
        /* 48ed52 cmp eax, dword ptr [0x267053c] */
        const uint32_t t34 = eax;
        const uint32_t t35 = rd32(g + (uint32_t)(0x267053cu));
        /* 48ed58 jb 0x48ed5f */
        if (t34 < t35) {
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_48ed5f;
        }
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_48ed5a;
        L_48e9e7: COVX(0x48e9e7);
        /* 48e9e7 mov ecx, dword ptr [esp + 0x54] */
        ecx = rd32((gp(g, esp) + 0x54));
        goto L_48e9eb;
        L_48e9a2: COVX(0x48e9a2);
        /* 48e9a2 mov eax, dword ptr [ebx + 0x14] */
        eax = rd32((gp(g, ebx) + 0x14));
        /* 48e9a5 test eax, eax */
        const uint32_t t36 = (eax & eax);
        /* 48e9a7 je 0x48e9b7 */
        if (t36 == 0) {
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        R24X_LOOPCHK();
        goto L_48e9b7;
        }
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_48e9a9;
        L_48e994: COVX(0x48e994);
        /* 48e994 push eax */
        const uint32_t t37 = eax;
        esp -= 4; XW32(gp(g, esp), t37);
        /* 48e995 mov ebx, esi */
        ebx = esi;
        /* 48e997 call 0x4275b0 */
        R24X_CHK(0);
        CALL(sub_4275b0, 0x4275b0u, 0x48e99cu, 0, 0);
        R24X_L_6: R24X_SEG(6, r24x_xd, 1);
        /* 48e99c mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 48e99f add esp, 0x4 */
        const uint32_t t38 = (uint32_t)(esp + 0x4u);
        esp = t38;
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        R24X_LOOPCHK();
        goto L_48e9a2;
        L_48ed5f: COVX(0x48ed5f);
        /* 48ed5f mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 48ed63 pop edi */
        const uint32_t t39 = rd32(gp(g, esp));
        esp += 4;
        edi = t39;
        /* 48ed64 pop esi */
        const uint32_t t40 = rd32(gp(g, esp));
        esp += 4;
        esi = t40;
        /* 48ed65 pop ebx */
        const uint32_t t41 = rd32(gp(g, esp));
        esp += 4;
        ebx = t41;
        /* 48ed66 mov esp, ebp */
        esp = ebp;
        /* 48ed68 pop ebp */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        ebp = t42;
        /* 48ed69 ret  */
        esp += 4;
        goto out;
        L_48ed5a: COVX(0x48ed5a);
        /* 48ed5a mov dword ptr [0x1a557fc], eax */
        XW32(g + (uint32_t)(0x1a557fcu), eax);
        R24X_LOOPCHK();
        goto L_48ed5f;
        L_48e9eb: COVX(0x48e9eb);
        /* 48e9eb movzx eax, word ptr [ecx] */
        eax = rd16z(gp(g, ecx));
        /* 48e9ee and eax, 0xc000 */
        const uint32_t t43 = (uint32_t)(eax & 0xc000u);
        eax = t43;
        /* 48e9f3 cmp eax, 0x8000 */
        const uint32_t t44 = eax;
        const uint32_t t45 = 0x8000u;
        /* 48e9f8 mov dword ptr [esp + 0x70], eax */
        XW32((gp(g, esp) + 0x70), eax);
        /* 48e9fc jg 0x48ea23 */
        if ((int32_t)t44 > (int32_t)t45) {
        fl_z = (uint32_t)t44 == (uint32_t)t45; fl_s = ((int32_t)(uint32_t)(t44 - t45) < 0);
        goto L_48ea23;
        }
        fl_z = (uint32_t)t44 == (uint32_t)t45; fl_s = ((int32_t)(uint32_t)(t44 - t45) < 0);
        goto L_48e9fe;
        L_48e9a9: COVX(0x48e9a9);
        /* 48e9a9 push eax */
        const uint32_t t46 = eax;
        esp -= 4; XW32(gp(g, esp), t46);
        /* 48e9aa mov ebx, esi */
        ebx = esi;
        /* 48e9ac call 0x4274e0 */
        R24X_CHK(0);
        CALL(sub_4274e0, 0x4274e0u, 0x48e9b1u, 0, 0);
        R24X_L_7: R24X_SEG(7, r24x_xd, 1);
        /* 48e9b1 mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 48e9b4 add esp, 0x4 */
        const uint32_t t47 = (uint32_t)(esp + 0x4u);
        esp = t47;
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        R24X_LOOPCHK();
        goto L_48e9b7;
        L_48ea23: COVX(0x48ea23);
        /* 48ea23 cmp eax, 0xc000 */
        const uint32_t t48 = eax;
        const uint32_t t49 = 0xc000u;
        /* 48ea28 jne 0x48ed6a */
        if (t48 != t49) {
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_48ed6a;
        }
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_48ea2e;
        L_48e9fe: COVX(0x48e9fe);
        /* 48e9fe je 0x48ea2e */
        if (fl_z) {
        goto L_48ea2e;
        }
        goto L_48ea00;
        L_48ed6a: COVX(0x48ed6a);
        /* 48ed6a pop edi */
        const uint32_t t50 = rd32(gp(g, esp));
        esp += 4;
        edi = t50;
        /* 48ed6b pop esi */
        const uint32_t t51 = rd32(gp(g, esp));
        esp += 4;
        esi = t51;
        /* 48ed6c xor eax, eax */
        eax = 0u;
        /* 48ed6e pop ebx */
        const uint32_t t52 = rd32(gp(g, esp));
        esp += 4;
        ebx = t52;
        /* 48ed6f mov esp, ebp */
        esp = ebp;
        /* 48ed71 pop ebp */
        const uint32_t t53 = rd32(gp(g, esp));
        esp += 4;
        ebp = t53;
        /* 48ed72 ret  */
        esp += 4;
        goto out;
        L_48ea2e: COVX(0x48ea2e);
        /* 48ea2e movzx eax, word ptr [ecx + 0x2] */
        eax = rd16z((gp(g, ecx) + 0x2));
        /* 48ea32 mov edx, dword ptr [ecx + 0x4] */
        edx = rd32((gp(g, ecx) + 0x4));
        /* 48ea35 mov dword ptr [esp + 0x38], eax */
        XW32((gp(g, esp) + 0x38), eax);
        /* 48ea39 mov dword ptr [esp + 0x78], edx */
        XW32((gp(g, esp) + 0x78), edx);
        /* 48ea3d test eax, eax */
        const uint32_t t54 = (eax & eax);
        /* 48ea3f je 0x48ed38 */
        if (t54 == 0) {
        fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
        goto L_48ed38;
        }
        fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
        goto L_48ea45;
        L_48ea00: COVX(0x48ea00);
        /* 48ea00 test eax, eax */
        const uint32_t t55 = (eax & eax);
        /* 48ea02 je 0x48ea19 */
        if (t55 == 0) {
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_48ea19;
        }
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_48ea04;
        L_48ed38: COVX(0x48ed38);
        /* 48ed38 add ecx, 0x18 */
        const uint32_t t56 = (uint32_t)(ecx + 0x18u);
        ecx = t56;
        /* 48ed3b mov edx, 0xffff */
        edx = 0xffffu;
        /* 48ed40 add word ptr [esp + 0x5c], dx */
        const uint32_t t57 = (uint32_t)(int32_t)(int16_t)(rd16z((gp(g, esp) + 0x5c)) + (edx & 0xFFFFu));
        XW16((gp(g, esp) + 0x5c), t57);
        /* 48ed45 mov dword ptr [esp + 0x54], ecx */
        XW32((gp(g, esp) + 0x54), ecx);
        /* 48ed49 jne 0x48e9eb */
        if (t57 != 0) {
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        R24X_LOOPCHK();
        goto L_48e9eb;
        }
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        R24X_LOOPCHK();
        goto L_48ed4f;
        L_48ea45: COVX(0x48ea45);
        /* 48ea45 mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 48ea47 mov ecx, eax */
        ecx = eax;
        /* 48ea49 and ecx, 0x7 */
        const uint32_t t58 = (uint32_t)(ecx & 0x7u);
        ecx = t58;
        /* 48ea4c cmp cl, 0x7 */
        const uint32_t t59 = ((ecx >> 0) & 0xFFu);
        const uint32_t t60 = 0x7u;
        /* 48ea4f jne 0x48ea5c */
        if ((uint8_t)t59 != (uint8_t)t60) {
        fl_z = (uint8_t)t59 == (uint8_t)t60; fl_s = ((int8_t)(uint8_t)(t59 - t60) < 0);
        goto L_48ea5c;
        }
        fl_z = (uint8_t)t59 == (uint8_t)t60; fl_s = ((int8_t)(uint8_t)(t59 - t60) < 0);
        goto L_48ea51;
        L_48ea19: COVX(0x48ea19);
        /* 48ea19 mov dword ptr [esp + 0x74], 0x3 */
        XW32((gp(g, esp) + 0x74), 0x3u);
        /* 48ea21 jmp 0x48ea2e */
        R24X_LOOPCHK();
        goto L_48ea2e;
        L_48ea04: COVX(0x48ea04);
        /* 48ea04 cmp eax, 0x4000 */
        const uint32_t t61 = eax;
        const uint32_t t62 = 0x4000u;
        /* 48ea09 jne 0x48ed6a */
        if (t61 != t62) {
        fl_z = (uint32_t)t61 == (uint32_t)t62; fl_s = ((int32_t)(uint32_t)(t61 - t62) < 0);
        R24X_LOOPCHK();
        goto L_48ed6a;
        }
        fl_z = (uint32_t)t61 == (uint32_t)t62; fl_s = ((int32_t)(uint32_t)(t61 - t62) < 0);
        goto L_48ea0f;
        L_48ea5c: COVX(0x48ea5c);
        /* 48ea5c and eax, 0x6 */
        const uint32_t t63 = (uint32_t)(eax & 0x6u);
        eax = t63;
        /* 48ea5f cmp al, 0x6 */
        const uint32_t t64 = ((eax >> 0) & 0xFFu);
        const uint32_t t65 = 0x6u;
        /* 48ea61 jne 0x48ea70 */
        if ((uint8_t)t64 != (uint8_t)t65) {
        fl_z = (uint8_t)t64 == (uint8_t)t65; fl_s = ((int8_t)(uint8_t)(t64 - t65) < 0);
        goto L_48ea70;
        }
        fl_z = (uint8_t)t64 == (uint8_t)t65; fl_s = ((int8_t)(uint8_t)(t64 - t65) < 0);
        goto L_48ea63;
        L_48ea51: COVX(0x48ea51);
        /* 48ea51 lea edi, [esp + 0x70] */
        edi = (uint32_t)(esp + 0x70u);
        /* 48ea55 call 0x48b130 */
        R24X_CHK(0);
        CALL(sub_48b130, 0x48b130u, 0x48ea5au, 0, 0);
        R24X_L_8: R24X_SEG(8, r24x_xd, 1);
        /* 48ea5a jmp 0x48ea79 */
        goto L_48ea79;
        L_48ea0f: COVX(0x48ea0f);
        /* 48ea0f mov dword ptr [esp + 0x74], 0x4 */
        XW32((gp(g, esp) + 0x74), 0x4u);
        /* 48ea17 jmp 0x48ea2e */
        R24X_LOOPCHK();
        goto L_48ea2e;
        L_48ea70: COVX(0x48ea70);
        /* 48ea70 lea edi, [esp + 0x70] */
        edi = (uint32_t)(esp + 0x70u);
        /* 48ea74 call 0x48b020 */
        R24X_CHK(0);
        CALL(sub_48b020, 0x48b020u, 0x48ea79u, 0, 0);
        R24X_L_9: R24X_SEG(9, r24x_xd, 1);
        goto L_48ea79;
        L_48ea63: COVX(0x48ea63);
        /* 48ea63 mov ecx, ebx */
        ecx = ebx;
        /* 48ea65 lea eax, [esp + 0x70] */
        eax = (uint32_t)(esp + 0x70u);
        /* 48ea69 call 0x48b230 */
        R24X_CHK(0);
        CALL(sub_48b230, 0x48b230u, 0x48ea6eu, 0, 0);
        R24X_L_10: R24X_SEG(10, r24x_xd, 1);
        /* 48ea6e jmp 0x48ea79 */
        goto L_48ea79;
        L_48ea79: COVX(0x48ea79);
        /* 48ea79 mov dword ptr [esp + 0x2c], eax */
        XW32((gp(g, esp) + 0x2c), eax);
        /* 48ea7d mov eax, dword ptr [esp + 0x74] */
        eax = rd32((gp(g, esp) + 0x74));
        /* 48ea81 add eax, -0x2 */
        const uint32_t t66 = (uint32_t)(eax + 0xfffffffeu);
        eax = t66;
        /* 48ea84 lea ecx, [esp + 0x98] */
        ecx = (uint32_t)(esp + 0x98u);
        /* 48ea8b mov dword ptr [esp + 0x30], 0x0 */
        XW32((gp(g, esp) + 0x30), 0x0u);
        /* 48ea93 lea esi, [esp + 0x80] */
        esi = (uint32_t)(esp + 0x80u);
        /* 48ea9a lea ebx, [esp + 0x8c] */
        ebx = (uint32_t)(esp + 0x8cu);
        /* 48eaa1 mov dword ptr [esp + 0x34], ecx */
        XW32((gp(g, esp) + 0x34), ecx);
        /* 48eaa5 mov dword ptr [esp + 0x44], eax */
        XW32((gp(g, esp) + 0x44), eax);
        /* 48eaa9 test eax, eax */
        const uint32_t t67 = (eax & eax);
        /* 48eaab jle 0x48ed20 */
        if ((int32_t)t67 <= 0) {
        fl_z = t67 == 0; fl_s = ((int32_t)t67 < 0);
        goto L_48ed20;
        }
        fl_z = t67 == 0; fl_s = ((int32_t)t67 < 0);
        goto L_48eab1;
        L_48ed20: COVX(0x48ed20);
        /* 48ed20 sub dword ptr [esp + 0x38], 0x1 */
        const uint32_t t68 = (uint32_t)(rd32((gp(g, esp) + 0x38)) - 0x1u);
        const uint32_t t69 = rd32((gp(g, esp) + 0x38));
        XW32((gp(g, esp) + 0x38), t68);
        /* 48ed25 mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 48ed28 jne 0x48ea45 */
        if (t68 != 0) {
        fl_z = t68 == 0; fl_s = ((int32_t)t68 < 0);
        R24X_LOOPCHK();
        goto L_48ea45;
        }
        fl_z = t68 == 0; fl_s = ((int32_t)t68 < 0);
        goto L_48ed2e;
        L_48eab1: COVX(0x48eab1);
        /* 48eab1 jmp 0x48eab7 */
        goto L_48eab7;
        L_48ed2e: COVX(0x48ed2e);
        /* 48ed2e mov ecx, dword ptr [esp + 0x54] */
        ecx = rd32((gp(g, esp) + 0x54));
        /* 48ed32 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        R24X_LOOPCHK();
        goto L_48ed38;
        L_48eab7: COVX(0x48eab7);
        /* 48eab7 mov edx, dword ptr [esp + 0x30] */
        edx = rd32((gp(g, esp) + 0x30));
        /* 48eabb mov eax, dword ptr [esp + 0x2c] */
        eax = rd32((gp(g, esp) + 0x2c));
        /* 48eabf add edx, eax */
        const uint32_t t70 = (uint32_t)(edx + eax);
        edx = t70;
        /* 48eac1 test dl, 0x1 */
        const uint32_t t71 = (((edx >> 0) & 0xFFu) & 0x1u);
        /* 48eac4 jne 0x48eaca */
        if (t71 != 0) {
        fl_z = t71 == 0; fl_s = ((int8_t)t71 < 0);
        goto L_48eaca;
        }
        fl_z = t71 == 0; fl_s = ((int8_t)t71 < 0);
        goto L_48eac6;
        L_48eaca: COVX(0x48eaca);
        /* 48eaca mov edx, ecx */
        edx = ecx;
        /* 48eacc mov ecx, ebx */
        ecx = ebx;
        goto L_48eace;
        L_48eac6: COVX(0x48eac6);
        /* 48eac6 mov edx, ebx */
        edx = ebx;
        /* 48eac8 jmp 0x48eace */
        goto L_48eace;
        L_48eace: COVX(0x48eace);
        /* 48eace mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 48ead1 fld dword ptr [edi] */
        const double t72 = (double)ldf(gp(g, edi));
        /* 48ead3 fsub dword ptr [esi] */
        const double t73 = RX(t72 - (double)ldf(gp(g, esi)));
        /* 48ead5 fld dword ptr [edx + 0x8] */
        const double t74 = (double)ldf((gp(g, edx) + 0x8));
        /* 48ead8 fsub dword ptr [esi + 0x8] */
        const double t75 = RX(t74 - (double)ldf((gp(g, esi) + 0x8)));
        /* 48eadb fmulp st(1), st */
        const double t76 = RX(t73 * t75);
        /* 48eadd fld dword ptr [edx] */
        const double t77 = (double)ldf(gp(g, edx));
        /* 48eadf fsub dword ptr [esi] */
        const double t78 = RX(t77 - (double)ldf(gp(g, esi)));
        /* 48eae1 fld dword ptr [edi + 0x8] */
        const double t79 = (double)ldf((gp(g, edi) + 0x8));
        /* 48eae4 fsub dword ptr [esi + 0x8] */
        const double t80 = RX(t79 - (double)ldf((gp(g, esi) + 0x8)));
        /* 48eae7 fmulp st(1), st */
        const double t81 = RX(t78 * t80);
        /* 48eae9 fsubp st(1), st */
        const double t82 = RX(t76 - t81);
        /* 48eaeb fstp dword ptr [esp + 0x28] */
        XSTF((gp(g, esp) + 0x28), (float)t82);
        /* 48eaef fld dword ptr [ecx + 0x8] */
        const double t83 = (double)ldf((gp(g, ecx) + 0x8));
        /* 48eaf2 fsub dword ptr [edx + 0x8] */
        const double t84 = RX(t83 - (double)ldf((gp(g, edx) + 0x8)));
        /* 48eaf5 fld dword ptr [edi] */
        const double t85 = (double)ldf(gp(g, edi));
        /* 48eaf7 fsub dword ptr [edx] */
        const double t86 = RX(t85 - (double)ldf(gp(g, edx)));
        /* 48eaf9 fmulp st(1), st */
        const double t87 = RX(t84 * t86);
        /* 48eafb fld dword ptr [ecx] */
        const double t88 = (double)ldf(gp(g, ecx));
        /* 48eafd fsub dword ptr [edx] */
        const double t89 = RX(t88 - (double)ldf(gp(g, edx)));
        /* 48eaff fld dword ptr [edi + 0x8] */
        const double t90 = (double)ldf((gp(g, edi) + 0x8));
        /* 48eb02 fsub dword ptr [edx + 0x8] */
        const double t91 = RX(t90 - (double)ldf((gp(g, edx) + 0x8)));
        /* 48eb05 fmulp st(1), st */
        const double t92 = RX(t89 * t91);
        /* 48eb07 fsubp st(1), st */
        const double t93 = RX(t87 - t92);
        /* 48eb09 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t93);
        /* 48eb0d fld dword ptr [esi + 0x8] */
        const double t94 = (double)ldf((gp(g, esi) + 0x8));
        /* 48eb10 fsub dword ptr [ecx + 0x8] */
        const double t95 = RX(t94 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 48eb13 fld dword ptr [edi] */
        const double t96 = (double)ldf(gp(g, edi));
        /* 48eb15 fsub dword ptr [ecx] */
        const double t97 = RX(t96 - (double)ldf(gp(g, ecx)));
        /* 48eb17 fmulp st(1), st */
        const double t98 = RX(t95 * t97);
        /* 48eb19 fld dword ptr [esi] */
        const double t99 = (double)ldf(gp(g, esi));
        /* 48eb1b fsub dword ptr [ecx] */
        const double t100 = RX(t99 - (double)ldf(gp(g, ecx)));
        /* 48eb1d fld dword ptr [edi + 0x8] */
        const double t101 = (double)ldf((gp(g, edi) + 0x8));
        /* 48eb20 fsub dword ptr [ecx + 0x8] */
        const double t102 = RX(t101 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 48eb23 fmulp st(1), st */
        const double t103 = RX(t100 * t102);
        /* 48eb25 fsubp st(1), st */
        const double t104 = RX(t98 - t103);
        /* 48eb27 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t104);
        /* 48eb2b fld dword ptr [esp + 0x14] */
        const double t105 = (double)ldf((gp(g, esp) + 0x14));
        /* 48eb2f fld st(0) */
        /* 48eb31 fld dword ptr [esp + 0x28] */
        const double t106 = (double)ldf((gp(g, esp) + 0x28));
        /* 48eb35 fld st(0) */
        /* 48eb37 fmulp st(2), st */
        const double t107 = RX(t105 * t106);
        /* 48eb39 fldz  */
        /* 48eb3b fcom st(2) */
        const unsigned t108 = cmpcc(0.0, t107);
        /* 48eb3d fnstsw ax */
        ax_sw = X86C_FNSTSW(t108, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48eb3f fstp st(2) */
        /* 48eb41 test ah, 0x41 */
        /* 48eb44 je 0x48ecf8 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t106; const double n1_ = 0.0; const double n2_ = t105; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ecf8;
        }
        { const double n0_ = t106; const double n1_ = 0.0; const double n2_ = t105; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48eb4a;
        L_48ecf8: COVX(0x48ecf8);
        /* 48ecf8 fstp st(2) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_48ecfa;
        L_48eb4a: COVX(0x48eb4a);
        /* 48eb4a fld dword ptr [esp + 0x10] */
        const double t109 = (double)ldf((gp(g, esp) + 0x10));
        /* 48eb4e fld st(0) */
        /* 48eb50 fmulp st(4), st */
        const double t110 = RX(x[2] * t109);
        /* 48eb52 fxch st(3) */
        /* 48eb54 fcomp st(2) */
        const unsigned t111 = cmpcc(t110, x[1]);
        /* 48eb56 fnstsw ax */
        ax_sw = X86C_FNSTSW(t111, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48eb58 test ah, 0x5 */
        /* 48eb5b jnp 0x48ecf8 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n2_ = t109; x[2] = n2_; }
        R24X_LOOPCHK();
        goto L_48ecf8;
        }
        { const double n2_ = t109; x[2] = n2_; }
        goto L_48eb61;
        L_48ecfa: COVX(0x48ecfa);
        /* 48ecfa fstp st(1) */
        /* 48ecfc fstp st(0) */
        goto L_48ecfe;
        L_48eb61: COVX(0x48eb61);
        /* 48eb61 fmulp st(2), st */
        const double t112 = RX(x[2] * x[0]);
        /* 48eb63 fcompp  */
        const unsigned t113 = cmpcc(x[1], t112);
        /* 48eb65 fnstsw ax */
        ax_sw = X86C_FNSTSW(t113, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48eb67 test ah, 0x41 */
        /* 48eb6a je 0x48ecfe */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_48ecfe;
        }
        goto L_48eb70;
        L_48ecfe: COVX(0x48ecfe);
        /* 48ecfe mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 48ed02 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 48ed06 inc eax */
        const uint32_t t114 = (uint32_t)(eax + 1u);
        eax = t114;
        /* 48ed07 mov esi, ebx */
        esi = ebx;
        /* 48ed09 mov ebx, ecx */
        ebx = ecx;
        /* 48ed0b add ecx, 0xc */
        const uint32_t t115 = (uint32_t)(ecx + 0xcu);
        ecx = t115;
        /* 48ed0e cmp eax, dword ptr [esp + 0x44] */
        const uint32_t t116 = eax;
        const uint32_t t117 = rd32((gp(g, esp) + 0x44));
        /* 48ed12 mov dword ptr [esp + 0x30], eax */
        XW32((gp(g, esp) + 0x30), eax);
        /* 48ed16 mov dword ptr [esp + 0x34], ecx */
        XW32((gp(g, esp) + 0x34), ecx);
        /* 48ed1a jl 0x48eab3 */
        if ((int32_t)t116 < (int32_t)t117) {
        fl_z = (uint32_t)t116 == (uint32_t)t117; fl_s = ((int32_t)(uint32_t)(t116 - t117) < 0);
        goto L_48eab3;
        }
        fl_z = (uint32_t)t116 == (uint32_t)t117; fl_s = ((int32_t)(uint32_t)(t116 - t117) < 0);
        R24X_LOOPCHK();
        goto L_48ed20;
        L_48eb70: COVX(0x48eb70);
        /* 48eb70 lea eax, [esp + 0x1c] */
        eax = (uint32_t)(esp + 0x1cu);
        /* 48eb74 call 0x48af70 */
        R24X_CHK(0);
        CALL(sub_48af70, 0x48af70u, 0x48eb79u, 0, 0);
        R24X_L_11: R24X_SEG(11, r24x_xd, 1);
        /* 48eb79 fld dword ptr [esp + 0x20] */
        const double t118 = (double)ldf((gp(g, esp) + 0x20));
        /* 48eb7d fld st(0) */
        /* 48eb7f fmul st(0), st */
        const double t119 = RX(t118 * t118);
        /* 48eb81 fld qword ptr [0x904ff8] */
        const double t120 = ldd(g + (uint32_t)(0x904ff8u));
        /* 48eb87 fcomp st(1) */
        const unsigned t121 = cmpcc(t120, t119);
        /* 48eb89 fnstsw ax */
        ax_sw = X86C_FNSTSW(t121, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48eb8b test ah, 0x41 */
        /* 48eb8e je 0x48ecfa */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t119; const double n1_ = t118; x[0] = n0_; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_48ecfa;
        }
        { const double n0_ = t119; const double n1_ = t118; x[0] = n0_; x[1] = n1_; }
        goto L_48eb94;
        L_48eab3: COVX(0x48eab3);
        /* 48eab3 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        R24X_LOOPCHK();
        goto L_48eab7;
        L_48eb94: COVX(0x48eb94);
        /* 48eb94 fld dword ptr [esi + 0x4] */
        const double t122 = (double)ldf((gp(g, esi) + 0x4));
        /* 48eb97 fmul st, st(2) */
        const double t123 = RX(t122 * x[1]);
        /* 48eb99 fld dword ptr [esi] */
        const double t124 = (double)ldf(gp(g, esi));
        /* 48eb9b fld dword ptr [esp + 0x1c] */
        const double t125 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48eb9f fld st(0) */
        /* 48eba1 fmulp st(2), st */
        const double t126 = RX(t124 * t125);
        /* 48eba3 fxch st(2) */
        /* 48eba5 faddp st(1), st */
        const double t127 = RX(t126 + t123);
        /* 48eba7 fld dword ptr [esi + 0x8] */
        const double t128 = (double)ldf((gp(g, esi) + 0x8));
        /* 48ebaa fld dword ptr [esp + 0x24] */
        const double t129 = (double)ldf((gp(g, esp) + 0x24));
        /* 48ebae fld st(0) */
        /* 48ebb0 fmulp st(2), st */
        const double t130 = RX(t128 * t129);
        /* 48ebb2 fxch st(2) */
        /* 48ebb4 faddp st(1), st */
        const double t131 = RX(t130 + t127);
        /* 48ebb6 fchs  */
        const double t132 = -t131;
        /* 48ebb8 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)t132);
        /* 48ebbc fld dword ptr [esp + 0x10] */
        const double t133 = (double)ldf((gp(g, esp) + 0x10));
        /* 48ebc0 fld dword ptr [edi + 0x8] */
        const double t134 = (double)ldf((gp(g, edi) + 0x8));
        /* 48ebc3 fmul st, st(2) */
        const double t135 = RX(t134 * t129);
        /* 48ebc5 fld dword ptr [edi] */
        const double t136 = (double)ldf(gp(g, edi));
        /* 48ebc7 fmul st, st(4) */
        const double t137 = RX(t136 * t125);
        /* 48ebc9 faddp st(1), st */
        const double t138 = RX(t135 + t137);
        /* 48ebcb faddp st(1), st */
        const double t139 = RX(t133 + t138);
        /* 48ebcd fdivrp st(4), st */
        const double t140 = RX(t139 / x[1]);
        /* 48ebcf fxch st(3) */
        /* 48ebd1 fchs  */
        const double t141 = -t140;
        /* 48ebd3 fstp dword ptr [esp + 0x14] */
        XSTF((gp(g, esp) + 0x14), (float)t141);
        /* 48ebd7 fld dword ptr [esp + 0x14] */
        const double t142 = (double)ldf((gp(g, esp) + 0x14));
        /* 48ebdb fld dword ptr [edi + 0x4] */
        const double t143 = (double)ldf((gp(g, edi) + 0x4));
        /* 48ebde fcomp st(1) */
        const unsigned t144 = cmpcc(t143, t142);
        /* 48ebe0 fnstsw ax */
        ax_sw = X86C_FNSTSW(t144, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ebe2 test ah, 0x41 */
        /* 48ebe5 jne 0x48ec03 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t142; const double n1_ = t125; const double n2_ = x[0]; const double n3_ = t129; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48ec03;
        }
        { const double n0_ = t142; const double n1_ = t125; const double n2_ = x[0]; const double n3_ = t129; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48ebe7;
        L_48ec03: COVX(0x48ec03);
        /* 48ec03 mov ecx, dword ptr [esp + 0x3c] */
        ecx = rd32((gp(g, esp) + 0x3c));
        /* 48ec07 cmp dword ptr [ecx], 0x0 */
        const uint32_t t145 = rd32(gp(g, ecx));
        const uint32_t t146 = 0x0u;
        /* 48ec0a je 0x48ec1a */
        if (t145 == t146) {
        fl_z = (uint32_t)t145 == (uint32_t)t146; fl_s = ((int32_t)(uint32_t)(t145 - t146) < 0);
        goto L_48ec1a;
        }
        fl_z = (uint32_t)t145 == (uint32_t)t146; fl_s = ((int32_t)(uint32_t)(t145 - t146) < 0);
        goto L_48ec0c;
        L_48ebe7: COVX(0x48ebe7);
        /* 48ebe7 mov ecx, dword ptr [esp + 0x40] */
        ecx = rd32((gp(g, esp) + 0x40));
        /* 48ebeb cmp dword ptr [ecx], 0x0 */
        const uint32_t t147 = rd32(gp(g, ecx));
        const uint32_t t148 = 0x0u;
        /* 48ebee je 0x48ec1a */
        if (t147 == t148) {
        fl_z = (uint32_t)t147 == (uint32_t)t148; fl_s = ((int32_t)(uint32_t)(t147 - t148) < 0);
        goto L_48ec1a;
        }
        fl_z = (uint32_t)t147 == (uint32_t)t148; fl_s = ((int32_t)(uint32_t)(t147 - t148) < 0);
        goto L_48ebf0;
        L_48ec1a: COVX(0x48ec1a);
        /* 48ec1a fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ec1c;
        L_48ec0c: COVX(0x48ec0c);
        /* 48ec0c fld dword ptr [edi + 0x3c] */
        const double t149 = (double)ldf((gp(g, edi) + 0x3c));
        /* 48ec0f fcompp  */
        const unsigned t150 = cmpcc(t149, x[0]);
        /* 48ec11 fnstsw ax */
        ax_sw = X86C_FNSTSW(t150, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ec13 test ah, 0x41 */
        /* 48ec16 jne 0x48ebfc */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ebfc;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ec18;
        L_48ebf0: COVX(0x48ebf0);
        /* 48ebf0 fld dword ptr [edi + 0x1c] */
        const double t151 = (double)ldf((gp(g, edi) + 0x1c));
        /* 48ebf3 fcompp  */
        const unsigned t152 = cmpcc(t151, x[0]);
        /* 48ebf5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t152, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ebf7 test ah, 0x5 */
        /* 48ebfa jnp 0x48ec1c */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ec1c;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ebfc;
        L_48ec1c: COVX(0x48ec1c);
        /* 48ec1c mov edi, ecx */
        edi = ecx;
        /* 48ec1e test edi, edi */
        const uint32_t t153 = (edi & edi);
        /* 48ec20 je 0x48ebfc */
        if (t153 == 0) {
        fl_z = t153 == 0; fl_s = ((int32_t)t153 < 0);
        goto L_48ebfc;
        }
        fl_z = t153 == 0; fl_s = ((int32_t)t153 < 0);
        goto L_48ec22;
        L_48ebfc: COVX(0x48ebfc);
        /* 48ebfc fstp st(0) */
        /* 48ebfe jmp 0x48ecfa */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        R24X_LOOPCHK();
        goto L_48ecfa;
        L_48ec18: COVX(0x48ec18);
        /* 48ec18 jmp 0x48ec1c */
        R24X_LOOPCHK();
        goto L_48ec1c;
        L_48ec22: COVX(0x48ec22);
        /* 48ec22 fmul st(0), st */
        const double t154 = RX(x[0] * x[0]);
        /* 48ec24 fstp dword ptr [esp + 0x28] */
        XSTF((gp(g, esp) + 0x28), (float)t154);
        /* 48ec28 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)x[1]);
        /* 48ec2c fmul st(0), st */
        const double t155 = RX(x[2] * x[2]);
        /* 48ec2e fstp dword ptr [esp + 0x18] */
        XSTF((gp(g, esp) + 0x18), (float)t155);
        /* 48ec32 fld dword ptr [esp + 0x10] */
        const double t156 = (double)ldf((gp(g, esp) + 0x10));
        /* 48ec36 fadd dword ptr [esp + 0x28] */
        const double t157 = RX(t156 + (double)ldf((gp(g, esp) + 0x28)));
        /* 48ec3a fadd dword ptr [esp + 0x18] */
        const double t158 = RX(t157 + (double)ldf((gp(g, esp) + 0x18)));
        /* 48ec3e fldz  */
        /* 48ec40 fcom st(1) */
        const unsigned t159 = cmpcc(0.0, t158);
        /* 48ec42 fnstsw ax */
        ax_sw = X86C_FNSTSW(t159, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ec44 test ah, 0x5 */
        /* 48ec47 jp 0x48ec4d */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t158; x[0] = n0_; x[1] = n1_; }
        goto L_48ec4d;
        }
        { const double n0_ = 0.0; const double n1_ = t158; x[0] = n0_; x[1] = n1_; }
        goto L_48ec49;
        L_48ec4d: COVX(0x48ec4d);
        /* 48ec4d fstp st(1) */
        goto L_48ec4f;
        L_48ec49: COVX(0x48ec49);
        /* 48ec49 fstp st(0) */
        /* 48ec4b jmp 0x48ec4f */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_48ec4f;
        L_48ec4f: COVX(0x48ec4f);
        /* 48ec4f call 0x8290a0 */
        R24X_CHK(1);
        CALL(sub_8290a0, 0x8290a0u, 0x48ec54u, 1, 1);
        R24X_L_12: R24X_SEG(12, r24x_xd, 1);
        /* 48ec54 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)x[0]);
        /* 48ec58 fld dword ptr [esp + 0x10] */
        const double t160 = (double)ldf((gp(g, esp) + 0x10));
        /* 48ec5c fld dword ptr [0x8af004] */
        const double t161 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48ec62 fucom st(1) */
        const unsigned t162 = cmpcc(t161, t160);
        /* 48ec64 fnstsw ax */
        ax_sw = X86C_FNSTSW(t162, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ec66 fstp st(1) */
        /* 48ec68 test ah, 0x44 */
        /* 48ec6b jp 0x48ec7d */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t161; x[0] = n0_; }
        goto L_48ec7d;
        }
        { const double n0_ = t161; x[0] = n0_; }
        goto L_48ec6d;
        L_48ec7d: COVX(0x48ec7d);
        /* 48ec7d fstp st(0) */
        /* 48ec7f lea esi, [esp + 0x1c] */
        esi = (uint32_t)(esp + 0x1cu);
        /* 48ec83 call 0x77f3a0 */
        R24X_CHK(0);
        CALL(sub_77f3a0, 0x77f3a0u, 0x48ec88u, 0, 1);
        R24X_L_13: R24X_SEG(13, r24x_xd, 1);
        /* 48ec88 fstp st(0) */
        goto L_48ec8a;
        L_48ec6d: COVX(0x48ec6d);
        /* 48ec6d fst dword ptr [esp + 0x1c] */
        XSTF((gp(g, esp) + 0x1c), (float)x[0]);
        /* 48ec71 fld1  */
        /* 48ec73 fstp dword ptr [esp + 0x20] */
        XSTF((gp(g, esp) + 0x20), (float)1.0);
        /* 48ec77 fstp dword ptr [esp + 0x24] */
        XSTF((gp(g, esp) + 0x24), (float)x[0]);
        /* 48ec7b jmp 0x48ec8a */
        goto L_48ec8a;
        L_48ec8a: COVX(0x48ec8a);
        /* 48ec8a fld dword ptr [esp + 0x14] */
        const double t163 = (double)ldf((gp(g, esp) + 0x14));
        /* 48ec8e mov ecx, dword ptr [esp + 0x1c] */
        ecx = rd32((gp(g, esp) + 0x1c));
        /* 48ec92 mov edx, dword ptr [esp + 0x20] */
        edx = rd32((gp(g, esp) + 0x20));
        /* 48ec96 fstp dword ptr [edi + 0x10] */
        XSTF((gp(g, edi) + 0x10), (float)t163);
        /* 48ec99 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 48ec9d fld dword ptr [esp + 0x1c] */
        const double t164 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48eca1 fld dword ptr [esp + 0x20] */
        const double t165 = (double)ldf((gp(g, esp) + 0x20));
        /* 48eca5 mov dword ptr [edi + 0x14], ecx */
        XW32((gp(g, edi) + 0x14), ecx);
        /* 48eca8 mov dword ptr [edi + 0x18], edx */
        XW32((gp(g, edi) + 0x18), edx);
        /* 48ecab mov dword ptr [esp + 0x18], 0x1 */
        XW32((gp(g, esp) + 0x18), 0x1u);
        /* 48ecb3 mov dword ptr [edi], 0x1 */
        XW32(gp(g, edi), 0x1u);
        /* 48ecb9 mov dword ptr [edi + 0x1c], eax */
        XW32((gp(g, edi) + 0x1c), eax);
        /* 48ecbc call 0x859b6a */
        { const double n0_ = t165; const double n1_ = t164; x[0] = n0_; x[1] = n1_; }
        R24X_CHK(2);
        CALL(sub_859b6a, 0x859b6au, 0x48ecc1u, 2, 1);
        R24X_L_14: R24X_SEG(14, r24x_xd, 1);
        /* 48ecc1 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)x[0]);
        /* 48ecc5 fld dword ptr [esp + 0x10] */
        const double t166 = (double)ldf((gp(g, esp) + 0x10));
        /* 48ecc9 fmul qword ptr [0x905658] */
        const double t167 = RX(t166 * ldd(g + (uint32_t)(0x905658u)));
        /* 48eccf call 0x8287c0 */
        { const double n0_ = t167; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x48ecd4u, 1, 0);
        R24X_L_15: R24X_SEG(15, r24x_xd, 1);
        /* 48ecd4 fld dword ptr [esp + 0x24] */
        const double t168 = (double)ldf((gp(g, esp) + 0x24));
        /* 48ecd8 mov dword ptr [edi + 0xc], eax */
        XW32((gp(g, edi) + 0xc), eax);
        /* 48ecdb call 0x86bc80 */
        { const double n0_ = t168; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_86bc80, 0x86bc80u, 0x48ece0u, 1, 1);
        R24X_L_16: R24X_SEG(16, r24x_xd, 1);
        /* 48ece0 fstp dword ptr [esp + 0x10] */
        XSTF((gp(g, esp) + 0x10), (float)x[0]);
        /* 48ece4 fld dword ptr [esp + 0x10] */
        const double t169 = (double)ldf((gp(g, esp) + 0x10));
        /* 48ece8 fmul qword ptr [0x904db8] */
        const double t170 = RX(t169 * ldd(g + (uint32_t)(0x904db8u)));
        /* 48ecee call 0x8287c0 */
        { const double n0_ = t170; x[0] = n0_; }
        R24X_CHK(1);
        CALL(sub_8287c0, 0x8287c0u, 0x48ecf3u, 1, 0);
        R24X_L_17: R24X_SEG(17, r24x_xd, 1);
        /* 48ecf3 mov dword ptr [edi + 0x8], eax */
        XW32((gp(g, edi) + 0x8), eax);
        /* 48ecf6 jmp 0x48ecfe */
        R24X_LOOPCHK();
        goto L_48ecfe;
    
out:
    R24X_CHK_OUT();
    X86C_EPILOGUE
    R24X_LEAVE()
}
R24X_CLONES(body_48e8c0)
static __attribute__((noinline)) void *nh_48e8c0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x48E8C0U; MARK(SELF);
    R24X_WRAP(body_48e8c0);
    return memory;
}
#define wr32(p, v) lwr32(g, (p), (v))
#define wr16(p, v) lwr16(g, (p), (v))
#define stf(p, v) lstf(g, (p), (v))
#define std_(p, v) lstd(g, (p), (v))
static __attribute__((noinline)) void vbody_48e8c0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_48e8c0: COVX(0x48e8c0);
        /* 48e8c0 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 48e8c1 mov ebp, esp */
        ebp = esp;
        /* 48e8c3 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 48e8c6 mov eax, 0x3074 */
        eax = 0x3074u;
        /* 48e8cb call 0x7bdee0 */
        VCALL(sub_7bdee0, 0x7bdee0u, 0x48e8d0u, 0, 0);
        /* 48e8d0 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 48e8d3 lea ecx, [eax + 0xc] */
        ecx = (uint32_t)(eax + 0xcu);
        /* 48e8d6 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 48e8d7 mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 48e8da add eax, 0x2c */
        const uint32_t t3 = (uint32_t)(eax + 0x2cu);
        eax = t3;
        /* 48e8dd push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 48e8de mov dword ptr [eax], 0x0 */
        wr32(gp(g, eax), 0x0u);
        /* 48e8e4 mov dword ptr [ecx], 0x0 */
        wr32(gp(g, ecx), 0x0u);
        /* 48e8ea mov esi, dword ptr [ebx + 0x4] */
        esi = rd32((gp(g, ebx) + 0x4));
        /* 48e8ed push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 48e8ee mov dword ptr [esp + 0x40], ecx */
        wr32((gp(g, esp) + 0x40), ecx);
        /* 48e8f2 mov dword ptr [esp + 0x3c], eax */
        wr32((gp(g, esp) + 0x3c), eax);
        /* 48e8f6 mov ecx, 0xa */
        ecx = 0xau;
        /* 48e8fb lea edi, [esp + 0x48] */
        edi = (uint32_t)(esp + 0x48u);
        /* 48e8ff lea eax, [esp + 0x48] */
        eax = (uint32_t)(esp + 0x48u);
        /* 48e903 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 48e905 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 48e90b mov dword ptr [esp + 0x7c], eax */
        wr32((gp(g, esp) + 0x7c), eax);
        /* 48e90f lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 48e912 mov dword ptr [esp + 0x18], 0x0 */
        wr32((gp(g, esp) + 0x18), 0x0u);
        /* 48e91a cmp eax, dword ptr [0x2670588] */
        const uint32_t t6 = eax;
        const uint32_t t7 = rd32(g + (uint32_t)(0x2670588u));
        /* 48e920 ja 0x48e932 */
        if (t6 > t7) {
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_48e932;
        }
        fl_z = (uint32_t)t6 == (uint32_t)t7; fl_s = ((int32_t)(uint32_t)(t6 - t7) < 0);
        goto L_48e922;
        L_48e932: COVX(0x48e932);
        /* 48e932 test esi, esi */
        const uint32_t t8 = (esi & esi);
        /* 48e934 je 0x48e94d */
        if (t8 == 0) {
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_48e94d;
        }
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_48e936;
        L_48e922: COVX(0x48e922);
        /* 48e922 mov ecx, 0xc */
        ecx = 0xcu;
        /* 48e927 mov edi, eax */
        edi = eax;
        /* 48e929 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 48e92b mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 48e930 mov esi, eax */
        esi = eax;
        goto L_48e932;
        L_48e94d: COVX(0x48e94d);
        /* 48e94d test byte ptr [ebx], 0x1 */
        const uint32_t t9 = ((uint32_t)g[(uint32_t)(ebx)] & 0x1u);
        /* 48e950 jne 0x48e973 */
        if (t9 != 0) {
        fl_z = t9 == 0; fl_s = ((int8_t)t9 < 0);
        goto L_48e973;
        }
        fl_z = t9 == 0; fl_s = ((int8_t)t9 < 0);
        goto L_48e952;
        L_48e936: COVX(0x48e936);
        /* 48e936 push 0x30 */
        const uint32_t t10 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 48e938 push 0x0 */
        const uint32_t t11 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 48e93a push esi */
        const uint32_t t12 = esi;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 48e93b call 0x7acde0 */
        VCALL(sub_7acde0, 0x7acde0u, 0x48e940u, 0, 0);
        /* 48e940 fld1  */
        /* 48e942 fst dword ptr [esi] */
        stf(gp(g, esi), (float)1.0);
        /* 48e944 add esp, 0xc */
        const uint32_t t13 = (uint32_t)(esp + 0xcu);
        esp = t13;
        /* 48e947 fst dword ptr [esi + 0x14] */
        stf((gp(g, esi) + 0x14), (float)1.0);
        /* 48e94a fstp dword ptr [esi + 0x28] */
        stf((gp(g, esi) + 0x28), (float)1.0);
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_48e94d;
        L_48e973: COVX(0x48e973);
        /* 48e973 test byte ptr [ebx], 0x2 */
        const uint32_t t14 = ((uint32_t)g[(uint32_t)(ebx)] & 0x2u);
        /* 48e976 jne 0x48e9b7 */
        if (t14 != 0) {
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_48e9b7;
        }
        fl_z = t14 == 0; fl_s = ((int8_t)t14 < 0);
        goto L_48e978;
        L_48e952: COVX(0x48e952);
        /* 48e952 fld dword ptr [ebx + 0x10] */
        const double t15 = (double)ldf((gp(g, ebx) + 0x10));
        /* 48e955 sub esp, 0xc */
        const uint32_t t16 = (uint32_t)(esp - 0xcu);
        const uint32_t t17 = esp;
        esp = t16;
        /* 48e958 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t15);
        /* 48e95c mov eax, esi */
        eax = esi;
        /* 48e95e fld dword ptr [ebx + 0xc] */
        const double t18 = (double)ldf((gp(g, ebx) + 0xc));
        /* 48e961 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t18);
        /* 48e965 fld dword ptr [ebx + 0x8] */
        const double t19 = (double)ldf((gp(g, ebx) + 0x8));
        /* 48e968 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t19);
        /* 48e96b call 0x427470 */
        VCALL(sub_427470, 0x427470u, 0x48e970u, 0, 0);
        /* 48e970 add esp, 0xc */
        const uint32_t t20 = (uint32_t)(esp + 0xcu);
        esp = t20;
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_48e973;
        L_48e9b7: COVX(0x48e9b7);
        /* 48e9b7 test byte ptr [ebx], 0x4 */
        const uint32_t t21 = ((uint32_t)g[(uint32_t)(ebx)] & 0x4u);
        /* 48e9ba jne 0x48e9db */
        if (t21 != 0) {
        fl_z = t21 == 0; fl_s = ((int8_t)t21 < 0);
        goto L_48e9db;
        }
        fl_z = t21 == 0; fl_s = ((int8_t)t21 < 0);
        goto L_48e9bc;
        L_48e978: COVX(0x48e978);
        /* 48e978 mov eax, dword ptr [ebx + 0x1c] */
        eax = rd32((gp(g, ebx) + 0x1c));
        /* 48e97b test eax, eax */
        const uint32_t t22 = (eax & eax);
        /* 48e97d je 0x48e98d */
        if (t22 == 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_48e98d;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_48e97f;
        L_48e9db: COVX(0x48e9db);
        /* 48e9db cmp word ptr [esp + 0x5c], 0x0 */
        const uint32_t t23 = rd16z((gp(g, esp) + 0x5c));
        const uint32_t t24 = 0x0u;
        /* 48e9e1 je 0x48ed4f */
        if ((uint16_t)t23 == (uint16_t)t24) {
        fl_z = (uint16_t)t23 == (uint16_t)t24; fl_s = ((int16_t)(uint16_t)(t23 - t24) < 0);
        goto L_48ed4f;
        }
        fl_z = (uint16_t)t23 == (uint16_t)t24; fl_s = ((int16_t)(uint16_t)(t23 - t24) < 0);
        goto L_48e9e7;
        L_48e9bc: COVX(0x48e9bc);
        /* 48e9bc fld dword ptr [ebx + 0x28] */
        const double t25 = (double)ldf((gp(g, ebx) + 0x28));
        /* 48e9bf sub esp, 0xc */
        const uint32_t t26 = (uint32_t)(esp - 0xcu);
        const uint32_t t27 = esp;
        esp = t26;
        /* 48e9c2 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t25);
        /* 48e9c6 fld dword ptr [ebx + 0x24] */
        const double t28 = (double)ldf((gp(g, ebx) + 0x24));
        /* 48e9c9 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t28);
        /* 48e9cd fld dword ptr [ebx + 0x20] */
        const double t29 = (double)ldf((gp(g, ebx) + 0x20));
        /* 48e9d0 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t29);
        /* 48e9d3 call 0x427750 */
        VCALL(sub_427750, 0x427750u, 0x48e9d8u, 0, 0);
        /* 48e9d8 add esp, 0xc */
        const uint32_t t30 = (uint32_t)(esp + 0xcu);
        esp = t30;
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_48e9db;
        L_48e98d: COVX(0x48e98d);
        /* 48e98d mov eax, dword ptr [ebx + 0x18] */
        eax = rd32((gp(g, ebx) + 0x18));
        /* 48e990 test eax, eax */
        const uint32_t t31 = (eax & eax);
        /* 48e992 je 0x48e9a2 */
        if (t31 == 0) {
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_48e9a2;
        }
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_48e994;
        L_48e97f: COVX(0x48e97f);
        /* 48e97f push eax */
        const uint32_t t32 = eax;
        esp -= 4; wr32(gp(g, esp), t32);
        /* 48e980 mov ebx, esi */
        ebx = esi;
        /* 48e982 call 0x427680 */
        VCALL(sub_427680, 0x427680u, 0x48e987u, 0, 0);
        /* 48e987 mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 48e98a add esp, 0x4 */
        const uint32_t t33 = (uint32_t)(esp + 0x4u);
        esp = t33;
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_48e98d;
        L_48ed4f: COVX(0x48ed4f);
        /* 48ed4f lea eax, [esi - 0x30] */
        eax = (uint32_t)(esi + 0xffffffd0u);
        /* 48ed52 cmp eax, dword ptr [0x267053c] */
        const uint32_t t34 = eax;
        const uint32_t t35 = rd32(g + (uint32_t)(0x267053cu));
        /* 48ed58 jb 0x48ed5f */
        if (t34 < t35) {
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_48ed5f;
        }
        fl_z = (uint32_t)t34 == (uint32_t)t35; fl_s = ((int32_t)(uint32_t)(t34 - t35) < 0);
        goto L_48ed5a;
        L_48e9e7: COVX(0x48e9e7);
        /* 48e9e7 mov ecx, dword ptr [esp + 0x54] */
        ecx = rd32((gp(g, esp) + 0x54));
        goto L_48e9eb;
        L_48e9a2: COVX(0x48e9a2);
        /* 48e9a2 mov eax, dword ptr [ebx + 0x14] */
        eax = rd32((gp(g, ebx) + 0x14));
        /* 48e9a5 test eax, eax */
        const uint32_t t36 = (eax & eax);
        /* 48e9a7 je 0x48e9b7 */
        if (t36 == 0) {
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_48e9b7;
        }
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_48e9a9;
        L_48e994: COVX(0x48e994);
        /* 48e994 push eax */
        const uint32_t t37 = eax;
        esp -= 4; wr32(gp(g, esp), t37);
        /* 48e995 mov ebx, esi */
        ebx = esi;
        /* 48e997 call 0x4275b0 */
        VCALL(sub_4275b0, 0x4275b0u, 0x48e99cu, 0, 0);
        /* 48e99c mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 48e99f add esp, 0x4 */
        const uint32_t t38 = (uint32_t)(esp + 0x4u);
        esp = t38;
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_48e9a2;
        L_48ed5f: COVX(0x48ed5f);
        /* 48ed5f mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 48ed63 pop edi */
        const uint32_t t39 = rd32(gp(g, esp));
        esp += 4;
        edi = t39;
        /* 48ed64 pop esi */
        const uint32_t t40 = rd32(gp(g, esp));
        esp += 4;
        esi = t40;
        /* 48ed65 pop ebx */
        const uint32_t t41 = rd32(gp(g, esp));
        esp += 4;
        ebx = t41;
        /* 48ed66 mov esp, ebp */
        esp = ebp;
        /* 48ed68 pop ebp */
        const uint32_t t42 = rd32(gp(g, esp));
        esp += 4;
        ebp = t42;
        /* 48ed69 ret  */
        esp += 4;
        goto out;
        L_48ed5a: COVX(0x48ed5a);
        /* 48ed5a mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_48ed5f;
        L_48e9eb: COVX(0x48e9eb);
        /* 48e9eb movzx eax, word ptr [ecx] */
        eax = rd16z(gp(g, ecx));
        /* 48e9ee and eax, 0xc000 */
        const uint32_t t43 = (uint32_t)(eax & 0xc000u);
        eax = t43;
        /* 48e9f3 cmp eax, 0x8000 */
        const uint32_t t44 = eax;
        const uint32_t t45 = 0x8000u;
        /* 48e9f8 mov dword ptr [esp + 0x70], eax */
        wr32((gp(g, esp) + 0x70), eax);
        /* 48e9fc jg 0x48ea23 */
        if ((int32_t)t44 > (int32_t)t45) {
        fl_z = (uint32_t)t44 == (uint32_t)t45; fl_s = ((int32_t)(uint32_t)(t44 - t45) < 0);
        goto L_48ea23;
        }
        fl_z = (uint32_t)t44 == (uint32_t)t45; fl_s = ((int32_t)(uint32_t)(t44 - t45) < 0);
        goto L_48e9fe;
        L_48e9a9: COVX(0x48e9a9);
        /* 48e9a9 push eax */
        const uint32_t t46 = eax;
        esp -= 4; wr32(gp(g, esp), t46);
        /* 48e9aa mov ebx, esi */
        ebx = esi;
        /* 48e9ac call 0x4274e0 */
        VCALL(sub_4274e0, 0x4274e0u, 0x48e9b1u, 0, 0);
        /* 48e9b1 mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 48e9b4 add esp, 0x4 */
        const uint32_t t47 = (uint32_t)(esp + 0x4u);
        esp = t47;
        fl_z = t47 == 0; fl_s = ((int32_t)t47 < 0);
        goto L_48e9b7;
        L_48ea23: COVX(0x48ea23);
        /* 48ea23 cmp eax, 0xc000 */
        const uint32_t t48 = eax;
        const uint32_t t49 = 0xc000u;
        /* 48ea28 jne 0x48ed6a */
        if (t48 != t49) {
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_48ed6a;
        }
        fl_z = (uint32_t)t48 == (uint32_t)t49; fl_s = ((int32_t)(uint32_t)(t48 - t49) < 0);
        goto L_48ea2e;
        L_48e9fe: COVX(0x48e9fe);
        /* 48e9fe je 0x48ea2e */
        if (fl_z) {
        goto L_48ea2e;
        }
        goto L_48ea00;
        L_48ed6a: COVX(0x48ed6a);
        /* 48ed6a pop edi */
        const uint32_t t50 = rd32(gp(g, esp));
        esp += 4;
        edi = t50;
        /* 48ed6b pop esi */
        const uint32_t t51 = rd32(gp(g, esp));
        esp += 4;
        esi = t51;
        /* 48ed6c xor eax, eax */
        eax = 0u;
        /* 48ed6e pop ebx */
        const uint32_t t52 = rd32(gp(g, esp));
        esp += 4;
        ebx = t52;
        /* 48ed6f mov esp, ebp */
        esp = ebp;
        /* 48ed71 pop ebp */
        const uint32_t t53 = rd32(gp(g, esp));
        esp += 4;
        ebp = t53;
        /* 48ed72 ret  */
        esp += 4;
        goto out;
        L_48ea2e: COVX(0x48ea2e);
        /* 48ea2e movzx eax, word ptr [ecx + 0x2] */
        eax = rd16z((gp(g, ecx) + 0x2));
        /* 48ea32 mov edx, dword ptr [ecx + 0x4] */
        edx = rd32((gp(g, ecx) + 0x4));
        /* 48ea35 mov dword ptr [esp + 0x38], eax */
        wr32((gp(g, esp) + 0x38), eax);
        /* 48ea39 mov dword ptr [esp + 0x78], edx */
        wr32((gp(g, esp) + 0x78), edx);
        /* 48ea3d test eax, eax */
        const uint32_t t54 = (eax & eax);
        /* 48ea3f je 0x48ed38 */
        if (t54 == 0) {
        fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
        goto L_48ed38;
        }
        fl_z = t54 == 0; fl_s = ((int32_t)t54 < 0);
        goto L_48ea45;
        L_48ea00: COVX(0x48ea00);
        /* 48ea00 test eax, eax */
        const uint32_t t55 = (eax & eax);
        /* 48ea02 je 0x48ea19 */
        if (t55 == 0) {
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_48ea19;
        }
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_48ea04;
        L_48ed38: COVX(0x48ed38);
        /* 48ed38 add ecx, 0x18 */
        const uint32_t t56 = (uint32_t)(ecx + 0x18u);
        ecx = t56;
        /* 48ed3b mov edx, 0xffff */
        edx = 0xffffu;
        /* 48ed40 add word ptr [esp + 0x5c], dx */
        const uint32_t t57 = (uint32_t)(int32_t)(int16_t)(rd16z((gp(g, esp) + 0x5c)) + (edx & 0xFFFFu));
        wr16((gp(g, esp) + 0x5c), t57);
        /* 48ed45 mov dword ptr [esp + 0x54], ecx */
        wr32((gp(g, esp) + 0x54), ecx);
        /* 48ed49 jne 0x48e9eb */
        if (t57 != 0) {
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_48e9eb;
        }
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_48ed4f;
        L_48ea45: COVX(0x48ea45);
        /* 48ea45 mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 48ea47 mov ecx, eax */
        ecx = eax;
        /* 48ea49 and ecx, 0x7 */
        const uint32_t t58 = (uint32_t)(ecx & 0x7u);
        ecx = t58;
        /* 48ea4c cmp cl, 0x7 */
        const uint32_t t59 = ((ecx >> 0) & 0xFFu);
        const uint32_t t60 = 0x7u;
        /* 48ea4f jne 0x48ea5c */
        if ((uint8_t)t59 != (uint8_t)t60) {
        fl_z = (uint8_t)t59 == (uint8_t)t60; fl_s = ((int8_t)(uint8_t)(t59 - t60) < 0);
        goto L_48ea5c;
        }
        fl_z = (uint8_t)t59 == (uint8_t)t60; fl_s = ((int8_t)(uint8_t)(t59 - t60) < 0);
        goto L_48ea51;
        L_48ea19: COVX(0x48ea19);
        /* 48ea19 mov dword ptr [esp + 0x74], 0x3 */
        wr32((gp(g, esp) + 0x74), 0x3u);
        /* 48ea21 jmp 0x48ea2e */
        goto L_48ea2e;
        L_48ea04: COVX(0x48ea04);
        /* 48ea04 cmp eax, 0x4000 */
        const uint32_t t61 = eax;
        const uint32_t t62 = 0x4000u;
        /* 48ea09 jne 0x48ed6a */
        if (t61 != t62) {
        fl_z = (uint32_t)t61 == (uint32_t)t62; fl_s = ((int32_t)(uint32_t)(t61 - t62) < 0);
        goto L_48ed6a;
        }
        fl_z = (uint32_t)t61 == (uint32_t)t62; fl_s = ((int32_t)(uint32_t)(t61 - t62) < 0);
        goto L_48ea0f;
        L_48ea5c: COVX(0x48ea5c);
        /* 48ea5c and eax, 0x6 */
        const uint32_t t63 = (uint32_t)(eax & 0x6u);
        eax = t63;
        /* 48ea5f cmp al, 0x6 */
        const uint32_t t64 = ((eax >> 0) & 0xFFu);
        const uint32_t t65 = 0x6u;
        /* 48ea61 jne 0x48ea70 */
        if ((uint8_t)t64 != (uint8_t)t65) {
        fl_z = (uint8_t)t64 == (uint8_t)t65; fl_s = ((int8_t)(uint8_t)(t64 - t65) < 0);
        goto L_48ea70;
        }
        fl_z = (uint8_t)t64 == (uint8_t)t65; fl_s = ((int8_t)(uint8_t)(t64 - t65) < 0);
        goto L_48ea63;
        L_48ea51: COVX(0x48ea51);
        /* 48ea51 lea edi, [esp + 0x70] */
        edi = (uint32_t)(esp + 0x70u);
        /* 48ea55 call 0x48b130 */
        VCALL(sub_48b130, 0x48b130u, 0x48ea5au, 0, 0);
        /* 48ea5a jmp 0x48ea79 */
        goto L_48ea79;
        L_48ea0f: COVX(0x48ea0f);
        /* 48ea0f mov dword ptr [esp + 0x74], 0x4 */
        wr32((gp(g, esp) + 0x74), 0x4u);
        /* 48ea17 jmp 0x48ea2e */
        goto L_48ea2e;
        L_48ea70: COVX(0x48ea70);
        /* 48ea70 lea edi, [esp + 0x70] */
        edi = (uint32_t)(esp + 0x70u);
        /* 48ea74 call 0x48b020 */
        VCALL(sub_48b020, 0x48b020u, 0x48ea79u, 0, 0);
        goto L_48ea79;
        L_48ea63: COVX(0x48ea63);
        /* 48ea63 mov ecx, ebx */
        ecx = ebx;
        /* 48ea65 lea eax, [esp + 0x70] */
        eax = (uint32_t)(esp + 0x70u);
        /* 48ea69 call 0x48b230 */
        VCALL(sub_48b230, 0x48b230u, 0x48ea6eu, 0, 0);
        /* 48ea6e jmp 0x48ea79 */
        goto L_48ea79;
        L_48ea79: COVX(0x48ea79);
        /* 48ea79 mov dword ptr [esp + 0x2c], eax */
        wr32((gp(g, esp) + 0x2c), eax);
        /* 48ea7d mov eax, dword ptr [esp + 0x74] */
        eax = rd32((gp(g, esp) + 0x74));
        /* 48ea81 add eax, -0x2 */
        const uint32_t t66 = (uint32_t)(eax + 0xfffffffeu);
        eax = t66;
        /* 48ea84 lea ecx, [esp + 0x98] */
        ecx = (uint32_t)(esp + 0x98u);
        /* 48ea8b mov dword ptr [esp + 0x30], 0x0 */
        wr32((gp(g, esp) + 0x30), 0x0u);
        /* 48ea93 lea esi, [esp + 0x80] */
        esi = (uint32_t)(esp + 0x80u);
        /* 48ea9a lea ebx, [esp + 0x8c] */
        ebx = (uint32_t)(esp + 0x8cu);
        /* 48eaa1 mov dword ptr [esp + 0x34], ecx */
        wr32((gp(g, esp) + 0x34), ecx);
        /* 48eaa5 mov dword ptr [esp + 0x44], eax */
        wr32((gp(g, esp) + 0x44), eax);
        /* 48eaa9 test eax, eax */
        const uint32_t t67 = (eax & eax);
        /* 48eaab jle 0x48ed20 */
        if ((int32_t)t67 <= 0) {
        fl_z = t67 == 0; fl_s = ((int32_t)t67 < 0);
        goto L_48ed20;
        }
        fl_z = t67 == 0; fl_s = ((int32_t)t67 < 0);
        goto L_48eab1;
        L_48ed20: COVX(0x48ed20);
        /* 48ed20 sub dword ptr [esp + 0x38], 0x1 */
        const uint32_t t68 = (uint32_t)(rd32((gp(g, esp) + 0x38)) - 0x1u);
        const uint32_t t69 = rd32((gp(g, esp) + 0x38));
        wr32((gp(g, esp) + 0x38), t68);
        /* 48ed25 mov ebx, dword ptr [ebp + 0xc] */
        ebx = rd32((gp(g, ebp) + 0xc));
        /* 48ed28 jne 0x48ea45 */
        if (t68 != 0) {
        fl_z = t68 == 0; fl_s = ((int32_t)t68 < 0);
        goto L_48ea45;
        }
        fl_z = t68 == 0; fl_s = ((int32_t)t68 < 0);
        goto L_48ed2e;
        L_48eab1: COVX(0x48eab1);
        /* 48eab1 jmp 0x48eab7 */
        goto L_48eab7;
        L_48ed2e: COVX(0x48ed2e);
        /* 48ed2e mov ecx, dword ptr [esp + 0x54] */
        ecx = rd32((gp(g, esp) + 0x54));
        /* 48ed32 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_48ed38;
        L_48eab7: COVX(0x48eab7);
        /* 48eab7 mov edx, dword ptr [esp + 0x30] */
        edx = rd32((gp(g, esp) + 0x30));
        /* 48eabb mov eax, dword ptr [esp + 0x2c] */
        eax = rd32((gp(g, esp) + 0x2c));
        /* 48eabf add edx, eax */
        const uint32_t t70 = (uint32_t)(edx + eax);
        edx = t70;
        /* 48eac1 test dl, 0x1 */
        const uint32_t t71 = (((edx >> 0) & 0xFFu) & 0x1u);
        /* 48eac4 jne 0x48eaca */
        if (t71 != 0) {
        fl_z = t71 == 0; fl_s = ((int8_t)t71 < 0);
        goto L_48eaca;
        }
        fl_z = t71 == 0; fl_s = ((int8_t)t71 < 0);
        goto L_48eac6;
        L_48eaca: COVX(0x48eaca);
        /* 48eaca mov edx, ecx */
        edx = ecx;
        /* 48eacc mov ecx, ebx */
        ecx = ebx;
        goto L_48eace;
        L_48eac6: COVX(0x48eac6);
        /* 48eac6 mov edx, ebx */
        edx = ebx;
        /* 48eac8 jmp 0x48eace */
        goto L_48eace;
        L_48eace: COVX(0x48eace);
        /* 48eace mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 48ead1 fld dword ptr [edi] */
        const double t72 = (double)ldf(gp(g, edi));
        /* 48ead3 fsub dword ptr [esi] */
        const double t73 = R(t72 - (double)ldf(gp(g, esi)));
        /* 48ead5 fld dword ptr [edx + 0x8] */
        const double t74 = (double)ldf((gp(g, edx) + 0x8));
        /* 48ead8 fsub dword ptr [esi + 0x8] */
        const double t75 = R(t74 - (double)ldf((gp(g, esi) + 0x8)));
        /* 48eadb fmulp st(1), st */
        const double t76 = R(t73 * t75);
        /* 48eadd fld dword ptr [edx] */
        const double t77 = (double)ldf(gp(g, edx));
        /* 48eadf fsub dword ptr [esi] */
        const double t78 = R(t77 - (double)ldf(gp(g, esi)));
        /* 48eae1 fld dword ptr [edi + 0x8] */
        const double t79 = (double)ldf((gp(g, edi) + 0x8));
        /* 48eae4 fsub dword ptr [esi + 0x8] */
        const double t80 = R(t79 - (double)ldf((gp(g, esi) + 0x8)));
        /* 48eae7 fmulp st(1), st */
        const double t81 = R(t78 * t80);
        /* 48eae9 fsubp st(1), st */
        const double t82 = R(t76 - t81);
        /* 48eaeb fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t82);
        /* 48eaef fld dword ptr [ecx + 0x8] */
        const double t83 = (double)ldf((gp(g, ecx) + 0x8));
        /* 48eaf2 fsub dword ptr [edx + 0x8] */
        const double t84 = R(t83 - (double)ldf((gp(g, edx) + 0x8)));
        /* 48eaf5 fld dword ptr [edi] */
        const double t85 = (double)ldf(gp(g, edi));
        /* 48eaf7 fsub dword ptr [edx] */
        const double t86 = R(t85 - (double)ldf(gp(g, edx)));
        /* 48eaf9 fmulp st(1), st */
        const double t87 = R(t84 * t86);
        /* 48eafb fld dword ptr [ecx] */
        const double t88 = (double)ldf(gp(g, ecx));
        /* 48eafd fsub dword ptr [edx] */
        const double t89 = R(t88 - (double)ldf(gp(g, edx)));
        /* 48eaff fld dword ptr [edi + 0x8] */
        const double t90 = (double)ldf((gp(g, edi) + 0x8));
        /* 48eb02 fsub dword ptr [edx + 0x8] */
        const double t91 = R(t90 - (double)ldf((gp(g, edx) + 0x8)));
        /* 48eb05 fmulp st(1), st */
        const double t92 = R(t89 * t91);
        /* 48eb07 fsubp st(1), st */
        const double t93 = R(t87 - t92);
        /* 48eb09 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t93);
        /* 48eb0d fld dword ptr [esi + 0x8] */
        const double t94 = (double)ldf((gp(g, esi) + 0x8));
        /* 48eb10 fsub dword ptr [ecx + 0x8] */
        const double t95 = R(t94 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 48eb13 fld dword ptr [edi] */
        const double t96 = (double)ldf(gp(g, edi));
        /* 48eb15 fsub dword ptr [ecx] */
        const double t97 = R(t96 - (double)ldf(gp(g, ecx)));
        /* 48eb17 fmulp st(1), st */
        const double t98 = R(t95 * t97);
        /* 48eb19 fld dword ptr [esi] */
        const double t99 = (double)ldf(gp(g, esi));
        /* 48eb1b fsub dword ptr [ecx] */
        const double t100 = R(t99 - (double)ldf(gp(g, ecx)));
        /* 48eb1d fld dword ptr [edi + 0x8] */
        const double t101 = (double)ldf((gp(g, edi) + 0x8));
        /* 48eb20 fsub dword ptr [ecx + 0x8] */
        const double t102 = R(t101 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 48eb23 fmulp st(1), st */
        const double t103 = R(t100 * t102);
        /* 48eb25 fsubp st(1), st */
        const double t104 = R(t98 - t103);
        /* 48eb27 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t104);
        /* 48eb2b fld dword ptr [esp + 0x14] */
        const double t105 = (double)ldf((gp(g, esp) + 0x14));
        /* 48eb2f fld st(0) */
        /* 48eb31 fld dword ptr [esp + 0x28] */
        const double t106 = (double)ldf((gp(g, esp) + 0x28));
        /* 48eb35 fld st(0) */
        /* 48eb37 fmulp st(2), st */
        const double t107 = R(t105 * t106);
        /* 48eb39 fldz  */
        /* 48eb3b fcom st(2) */
        const unsigned t108 = cmpcc(0.0, t107);
        /* 48eb3d fnstsw ax */
        ax_sw = X86C_FNSTSW(t108, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48eb3f fstp st(2) */
        /* 48eb41 test ah, 0x41 */
        /* 48eb44 je 0x48ecf8 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t106; const double n1_ = 0.0; const double n2_ = t105; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ecf8;
        }
        { const double n0_ = t106; const double n1_ = 0.0; const double n2_ = t105; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48eb4a;
        L_48ecf8: COVX(0x48ecf8);
        /* 48ecf8 fstp st(2) */
        { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_48ecfa;
        L_48eb4a: COVX(0x48eb4a);
        /* 48eb4a fld dword ptr [esp + 0x10] */
        const double t109 = (double)ldf((gp(g, esp) + 0x10));
        /* 48eb4e fld st(0) */
        /* 48eb50 fmulp st(4), st */
        const double t110 = R(x[2] * t109);
        /* 48eb52 fxch st(3) */
        /* 48eb54 fcomp st(2) */
        const unsigned t111 = cmpcc(t110, x[1]);
        /* 48eb56 fnstsw ax */
        ax_sw = X86C_FNSTSW(t111, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48eb58 test ah, 0x5 */
        /* 48eb5b jnp 0x48ecf8 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n2_ = t109; x[2] = n2_; }
        goto L_48ecf8;
        }
        { const double n2_ = t109; x[2] = n2_; }
        goto L_48eb61;
        L_48ecfa: COVX(0x48ecfa);
        /* 48ecfa fstp st(1) */
        /* 48ecfc fstp st(0) */
        goto L_48ecfe;
        L_48eb61: COVX(0x48eb61);
        /* 48eb61 fmulp st(2), st */
        const double t112 = R(x[2] * x[0]);
        /* 48eb63 fcompp  */
        const unsigned t113 = cmpcc(x[1], t112);
        /* 48eb65 fnstsw ax */
        ax_sw = X86C_FNSTSW(t113, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48eb67 test ah, 0x41 */
        /* 48eb6a je 0x48ecfe */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_48ecfe;
        }
        goto L_48eb70;
        L_48ecfe: COVX(0x48ecfe);
        /* 48ecfe mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 48ed02 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 48ed06 inc eax */
        const uint32_t t114 = (uint32_t)(eax + 1u);
        eax = t114;
        /* 48ed07 mov esi, ebx */
        esi = ebx;
        /* 48ed09 mov ebx, ecx */
        ebx = ecx;
        /* 48ed0b add ecx, 0xc */
        const uint32_t t115 = (uint32_t)(ecx + 0xcu);
        ecx = t115;
        /* 48ed0e cmp eax, dword ptr [esp + 0x44] */
        const uint32_t t116 = eax;
        const uint32_t t117 = rd32((gp(g, esp) + 0x44));
        /* 48ed12 mov dword ptr [esp + 0x30], eax */
        wr32((gp(g, esp) + 0x30), eax);
        /* 48ed16 mov dword ptr [esp + 0x34], ecx */
        wr32((gp(g, esp) + 0x34), ecx);
        /* 48ed1a jl 0x48eab3 */
        if ((int32_t)t116 < (int32_t)t117) {
        fl_z = (uint32_t)t116 == (uint32_t)t117; fl_s = ((int32_t)(uint32_t)(t116 - t117) < 0);
        goto L_48eab3;
        }
        fl_z = (uint32_t)t116 == (uint32_t)t117; fl_s = ((int32_t)(uint32_t)(t116 - t117) < 0);
        goto L_48ed20;
        L_48eb70: COVX(0x48eb70);
        /* 48eb70 lea eax, [esp + 0x1c] */
        eax = (uint32_t)(esp + 0x1cu);
        /* 48eb74 call 0x48af70 */
        VCALL(sub_48af70, 0x48af70u, 0x48eb79u, 0, 0);
        /* 48eb79 fld dword ptr [esp + 0x20] */
        const double t118 = (double)ldf((gp(g, esp) + 0x20));
        /* 48eb7d fld st(0) */
        /* 48eb7f fmul st(0), st */
        const double t119 = R(t118 * t118);
        /* 48eb81 fld qword ptr [0x904ff8] */
        const double t120 = ldd(g + (uint32_t)(0x904ff8u));
        /* 48eb87 fcomp st(1) */
        const unsigned t121 = cmpcc(t120, t119);
        /* 48eb89 fnstsw ax */
        ax_sw = X86C_FNSTSW(t121, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48eb8b test ah, 0x41 */
        /* 48eb8e je 0x48ecfa */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t119; const double n1_ = t118; x[0] = n0_; x[1] = n1_; }
        goto L_48ecfa;
        }
        { const double n0_ = t119; const double n1_ = t118; x[0] = n0_; x[1] = n1_; }
        goto L_48eb94;
        L_48eab3: COVX(0x48eab3);
        /* 48eab3 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        goto L_48eab7;
        L_48eb94: COVX(0x48eb94);
        /* 48eb94 fld dword ptr [esi + 0x4] */
        const double t122 = (double)ldf((gp(g, esi) + 0x4));
        /* 48eb97 fmul st, st(2) */
        const double t123 = R(t122 * x[1]);
        /* 48eb99 fld dword ptr [esi] */
        const double t124 = (double)ldf(gp(g, esi));
        /* 48eb9b fld dword ptr [esp + 0x1c] */
        const double t125 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48eb9f fld st(0) */
        /* 48eba1 fmulp st(2), st */
        const double t126 = R(t124 * t125);
        /* 48eba3 fxch st(2) */
        /* 48eba5 faddp st(1), st */
        const double t127 = R(t126 + t123);
        /* 48eba7 fld dword ptr [esi + 0x8] */
        const double t128 = (double)ldf((gp(g, esi) + 0x8));
        /* 48ebaa fld dword ptr [esp + 0x24] */
        const double t129 = (double)ldf((gp(g, esp) + 0x24));
        /* 48ebae fld st(0) */
        /* 48ebb0 fmulp st(2), st */
        const double t130 = R(t128 * t129);
        /* 48ebb2 fxch st(2) */
        /* 48ebb4 faddp st(1), st */
        const double t131 = R(t130 + t127);
        /* 48ebb6 fchs  */
        const double t132 = -t131;
        /* 48ebb8 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t132);
        /* 48ebbc fld dword ptr [esp + 0x10] */
        const double t133 = (double)ldf((gp(g, esp) + 0x10));
        /* 48ebc0 fld dword ptr [edi + 0x8] */
        const double t134 = (double)ldf((gp(g, edi) + 0x8));
        /* 48ebc3 fmul st, st(2) */
        const double t135 = R(t134 * t129);
        /* 48ebc5 fld dword ptr [edi] */
        const double t136 = (double)ldf(gp(g, edi));
        /* 48ebc7 fmul st, st(4) */
        const double t137 = R(t136 * t125);
        /* 48ebc9 faddp st(1), st */
        const double t138 = R(t135 + t137);
        /* 48ebcb faddp st(1), st */
        const double t139 = R(t133 + t138);
        /* 48ebcd fdivrp st(4), st */
        const double t140 = R(t139 / x[1]);
        /* 48ebcf fxch st(3) */
        /* 48ebd1 fchs  */
        const double t141 = -t140;
        /* 48ebd3 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t141);
        /* 48ebd7 fld dword ptr [esp + 0x14] */
        const double t142 = (double)ldf((gp(g, esp) + 0x14));
        /* 48ebdb fld dword ptr [edi + 0x4] */
        const double t143 = (double)ldf((gp(g, edi) + 0x4));
        /* 48ebde fcomp st(1) */
        const unsigned t144 = cmpcc(t143, t142);
        /* 48ebe0 fnstsw ax */
        ax_sw = X86C_FNSTSW(t144, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ebe2 test ah, 0x41 */
        /* 48ebe5 jne 0x48ec03 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t142; const double n1_ = t125; const double n2_ = x[0]; const double n3_ = t129; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48ec03;
        }
        { const double n0_ = t142; const double n1_ = t125; const double n2_ = x[0]; const double n3_ = t129; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48ebe7;
        L_48ec03: COVX(0x48ec03);
        /* 48ec03 mov ecx, dword ptr [esp + 0x3c] */
        ecx = rd32((gp(g, esp) + 0x3c));
        /* 48ec07 cmp dword ptr [ecx], 0x0 */
        const uint32_t t145 = rd32(gp(g, ecx));
        const uint32_t t146 = 0x0u;
        /* 48ec0a je 0x48ec1a */
        if (t145 == t146) {
        fl_z = (uint32_t)t145 == (uint32_t)t146; fl_s = ((int32_t)(uint32_t)(t145 - t146) < 0);
        goto L_48ec1a;
        }
        fl_z = (uint32_t)t145 == (uint32_t)t146; fl_s = ((int32_t)(uint32_t)(t145 - t146) < 0);
        goto L_48ec0c;
        L_48ebe7: COVX(0x48ebe7);
        /* 48ebe7 mov ecx, dword ptr [esp + 0x40] */
        ecx = rd32((gp(g, esp) + 0x40));
        /* 48ebeb cmp dword ptr [ecx], 0x0 */
        const uint32_t t147 = rd32(gp(g, ecx));
        const uint32_t t148 = 0x0u;
        /* 48ebee je 0x48ec1a */
        if (t147 == t148) {
        fl_z = (uint32_t)t147 == (uint32_t)t148; fl_s = ((int32_t)(uint32_t)(t147 - t148) < 0);
        goto L_48ec1a;
        }
        fl_z = (uint32_t)t147 == (uint32_t)t148; fl_s = ((int32_t)(uint32_t)(t147 - t148) < 0);
        goto L_48ebf0;
        L_48ec1a: COVX(0x48ec1a);
        /* 48ec1a fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ec1c;
        L_48ec0c: COVX(0x48ec0c);
        /* 48ec0c fld dword ptr [edi + 0x3c] */
        const double t149 = (double)ldf((gp(g, edi) + 0x3c));
        /* 48ec0f fcompp  */
        const unsigned t150 = cmpcc(t149, x[0]);
        /* 48ec11 fnstsw ax */
        ax_sw = X86C_FNSTSW(t150, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ec13 test ah, 0x41 */
        /* 48ec16 jne 0x48ebfc */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ebfc;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ec18;
        L_48ebf0: COVX(0x48ebf0);
        /* 48ebf0 fld dword ptr [edi + 0x1c] */
        const double t151 = (double)ldf((gp(g, edi) + 0x1c));
        /* 48ebf3 fcompp  */
        const unsigned t152 = cmpcc(t151, x[0]);
        /* 48ebf5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t152, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ebf7 test ah, 0x5 */
        /* 48ebfa jnp 0x48ec1c */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ec1c;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48ebfc;
        L_48ec1c: COVX(0x48ec1c);
        /* 48ec1c mov edi, ecx */
        edi = ecx;
        /* 48ec1e test edi, edi */
        const uint32_t t153 = (edi & edi);
        /* 48ec20 je 0x48ebfc */
        if (t153 == 0) {
        fl_z = t153 == 0; fl_s = ((int32_t)t153 < 0);
        goto L_48ebfc;
        }
        fl_z = t153 == 0; fl_s = ((int32_t)t153 < 0);
        goto L_48ec22;
        L_48ebfc: COVX(0x48ebfc);
        /* 48ebfc fstp st(0) */
        /* 48ebfe jmp 0x48ecfa */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_48ecfa;
        L_48ec18: COVX(0x48ec18);
        /* 48ec18 jmp 0x48ec1c */
        goto L_48ec1c;
        L_48ec22: COVX(0x48ec22);
        /* 48ec22 fmul st(0), st */
        const double t154 = R(x[0] * x[0]);
        /* 48ec24 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t154);
        /* 48ec28 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[1]);
        /* 48ec2c fmul st(0), st */
        const double t155 = R(x[2] * x[2]);
        /* 48ec2e fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t155);
        /* 48ec32 fld dword ptr [esp + 0x10] */
        const double t156 = (double)ldf((gp(g, esp) + 0x10));
        /* 48ec36 fadd dword ptr [esp + 0x28] */
        const double t157 = R(t156 + (double)ldf((gp(g, esp) + 0x28)));
        /* 48ec3a fadd dword ptr [esp + 0x18] */
        const double t158 = R(t157 + (double)ldf((gp(g, esp) + 0x18)));
        /* 48ec3e fldz  */
        /* 48ec40 fcom st(1) */
        const unsigned t159 = cmpcc(0.0, t158);
        /* 48ec42 fnstsw ax */
        ax_sw = X86C_FNSTSW(t159, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ec44 test ah, 0x5 */
        /* 48ec47 jp 0x48ec4d */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t158; x[0] = n0_; x[1] = n1_; }
        goto L_48ec4d;
        }
        { const double n0_ = 0.0; const double n1_ = t158; x[0] = n0_; x[1] = n1_; }
        goto L_48ec49;
        L_48ec4d: COVX(0x48ec4d);
        /* 48ec4d fstp st(1) */
        goto L_48ec4f;
        L_48ec49: COVX(0x48ec49);
        /* 48ec49 fstp st(0) */
        /* 48ec4b jmp 0x48ec4f */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_48ec4f;
        L_48ec4f: COVX(0x48ec4f);
        /* 48ec4f call 0x8290a0 */
        VCALL(sub_8290a0, 0x8290a0u, 0x48ec54u, 1, 1);
        /* 48ec54 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 48ec58 fld dword ptr [esp + 0x10] */
        const double t160 = (double)ldf((gp(g, esp) + 0x10));
        /* 48ec5c fld dword ptr [0x8af004] */
        const double t161 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48ec62 fucom st(1) */
        const unsigned t162 = cmpcc(t161, t160);
        /* 48ec64 fnstsw ax */
        ax_sw = X86C_FNSTSW(t162, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48ec66 fstp st(1) */
        /* 48ec68 test ah, 0x44 */
        /* 48ec6b jp 0x48ec7d */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t161; x[0] = n0_; }
        goto L_48ec7d;
        }
        { const double n0_ = t161; x[0] = n0_; }
        goto L_48ec6d;
        L_48ec7d: COVX(0x48ec7d);
        /* 48ec7d fstp st(0) */
        /* 48ec7f lea esi, [esp + 0x1c] */
        esi = (uint32_t)(esp + 0x1cu);
        /* 48ec83 call 0x77f3a0 */
        VCALL(sub_77f3a0, 0x77f3a0u, 0x48ec88u, 0, 1);
        /* 48ec88 fstp st(0) */
        goto L_48ec8a;
        L_48ec6d: COVX(0x48ec6d);
        /* 48ec6d fst dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 48ec71 fld1  */
        /* 48ec73 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)1.0);
        /* 48ec77 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)x[0]);
        /* 48ec7b jmp 0x48ec8a */
        goto L_48ec8a;
        L_48ec8a: COVX(0x48ec8a);
        /* 48ec8a fld dword ptr [esp + 0x14] */
        const double t163 = (double)ldf((gp(g, esp) + 0x14));
        /* 48ec8e mov ecx, dword ptr [esp + 0x1c] */
        ecx = rd32((gp(g, esp) + 0x1c));
        /* 48ec92 mov edx, dword ptr [esp + 0x20] */
        edx = rd32((gp(g, esp) + 0x20));
        /* 48ec96 fstp dword ptr [edi + 0x10] */
        stf((gp(g, edi) + 0x10), (float)t163);
        /* 48ec99 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 48ec9d fld dword ptr [esp + 0x1c] */
        const double t164 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48eca1 fld dword ptr [esp + 0x20] */
        const double t165 = (double)ldf((gp(g, esp) + 0x20));
        /* 48eca5 mov dword ptr [edi + 0x14], ecx */
        wr32((gp(g, edi) + 0x14), ecx);
        /* 48eca8 mov dword ptr [edi + 0x18], edx */
        wr32((gp(g, edi) + 0x18), edx);
        /* 48ecab mov dword ptr [esp + 0x18], 0x1 */
        wr32((gp(g, esp) + 0x18), 0x1u);
        /* 48ecb3 mov dword ptr [edi], 0x1 */
        wr32(gp(g, edi), 0x1u);
        /* 48ecb9 mov dword ptr [edi + 0x1c], eax */
        wr32((gp(g, edi) + 0x1c), eax);
        /* 48ecbc call 0x859b6a */
        { const double n0_ = t165; const double n1_ = t164; x[0] = n0_; x[1] = n1_; }
        VCALL(sub_859b6a, 0x859b6au, 0x48ecc1u, 2, 1);
        /* 48ecc1 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 48ecc5 fld dword ptr [esp + 0x10] */
        const double t166 = (double)ldf((gp(g, esp) + 0x10));
        /* 48ecc9 fmul qword ptr [0x905658] */
        const double t167 = R(t166 * ldd(g + (uint32_t)(0x905658u)));
        /* 48eccf call 0x8287c0 */
        { const double n0_ = t167; x[0] = n0_; }
        VCALL(sub_8287c0, 0x8287c0u, 0x48ecd4u, 1, 0);
        /* 48ecd4 fld dword ptr [esp + 0x24] */
        const double t168 = (double)ldf((gp(g, esp) + 0x24));
        /* 48ecd8 mov dword ptr [edi + 0xc], eax */
        wr32((gp(g, edi) + 0xc), eax);
        /* 48ecdb call 0x86bc80 */
        { const double n0_ = t168; x[0] = n0_; }
        VCALL(sub_86bc80, 0x86bc80u, 0x48ece0u, 1, 1);
        /* 48ece0 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 48ece4 fld dword ptr [esp + 0x10] */
        const double t169 = (double)ldf((gp(g, esp) + 0x10));
        /* 48ece8 fmul qword ptr [0x904db8] */
        const double t170 = R(t169 * ldd(g + (uint32_t)(0x904db8u)));
        /* 48ecee call 0x8287c0 */
        { const double n0_ = t170; x[0] = n0_; }
        VCALL(sub_8287c0, 0x8287c0u, 0x48ecf3u, 1, 0);
        /* 48ecf3 mov dword ptr [edi + 0x8], eax */
        wr32((gp(g, edi) + 0x8), eax);
        /* 48ecf6 jmp 0x48ecfe */
        goto L_48ecfe;
    
out:
    VX86C_EPILOGUE
}
#undef wr32
#undef wr16
#undef stf
#undef std_
static __attribute__((noinline)) void *vnh_48e8c0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x48E8C0U; MARK(SELF);
    if (pc24(s)) vbody_48e8c0(s, g, SELF, 1); else vbody_48e8c0(s, g, SELF, 0);
    return memory;
}
void *sub_48e8c0(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_hunt;
    if (!m_ || !(sa2v_hunt_mask & 4)) return tsx_48e8c0(state, pc, memory);   /* key off: one load, a test, a tail branch */
    HU_ENT(2); HU_COUNT();
#if !defined(__arm__)
    if (m_ == 4) return hu_lock((u8 *)state, pc, (u8 *)memory, nh_48e8c0, tsx_48e8c0);
#endif
    if (m_ & 2) return hu_verify((u8 *)state, pc, (u8 *)memory, vnh_48e8c0, nh_48e8c0, hut_48e8c0);
    return nh_48e8c0(state, pc, memory);
}
/* guest 0x494DF0 (x86c) */
static inline __attribute__((always_inline)) void body_494df0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_494df0: COVX(0x494df0);
        /* 494df0 sub esp, 0x7c */
        const uint32_t t0 = (uint32_t)(esp - 0x7cu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 494df3 mov edx, dword ptr [esp + 0x80] */
        edx = rd32((gp(g, esp) + 0x80));
        /* 494dfa push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 494dfb mov ebx, dword ptr [esp + 0x88] */
        ebx = rd32((gp(g, esp) + 0x88));
        /* 494e02 mov ecx, dword ptr [ebx + 0xc] */
        ecx = rd32((gp(g, ebx) + 0xc));
        /* 494e05 mov eax, dword ptr [ebx + 0x8] */
        eax = rd32((gp(g, ebx) + 0x8));
        /* 494e08 mov dword ptr [ebx + 0x1c], ecx */
        wr32((gp(g, ebx) + 0x1c), ecx);
        /* 494e0b mov ecx, dword ptr [edx + 0x4] */
        ecx = rd32((gp(g, edx) + 0x4));
        /* 494e0e mov dword ptr [esp + 0x34], ecx */
        wr32((gp(g, esp) + 0x34), ecx);
        /* 494e12 fld dword ptr [esp + 0x34] */
        const double t3 = (double)ldf((gp(g, esp) + 0x34));
        /* 494e16 fadd qword ptr [0x904dc0] */
        const double t4 = R(t3 + ldd(g + (uint32_t)(0x904dc0u)));
        /* 494e1c mov ecx, dword ptr [0x1a5a2dc] */
        ecx = rd32(g + (uint32_t)(0x1a5a2dcu));
        /* 494e22 mov dword ptr [ebx + 0x18], eax */
        wr32((gp(g, ebx) + 0x18), eax);
        /* 494e25 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 494e27 mov dword ptr [esp + 0x30], eax */
        wr32((gp(g, esp) + 0x30), eax);
        /* 494e2b fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t4);
        /* 494e2f mov eax, dword ptr [edx + 0x8] */
        eax = rd32((gp(g, edx) + 0x8));
        /* 494e32 fld dword ptr [0x904f38] */
        const double t5 = (double)ldf(g + (uint32_t)(0x904f38u));
        /* 494e38 push ebp */
        const uint32_t t6 = ebp;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 494e39 fstp dword ptr [ebx + 0x10] */
        stf((gp(g, ebx) + 0x10), (float)t5);
        /* 494e3c fld dword ptr [0x906344] */
        const double t7 = (double)ldf(g + (uint32_t)(0x906344u));
        /* 494e42 mov dword ptr [esp + 0x3c], eax */
        wr32((gp(g, esp) + 0x3c), eax);
        /* 494e46 movsx eax, word ptr [0x1de9484] */
        eax = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x1de9484u));
        /* 494e4d fstp dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)t7);
        /* 494e50 push esi */
        const uint32_t t8 = esi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 494e51 xor esi, esi */
        esi = 0u;
        /* 494e53 cmp eax, esi */
        const uint32_t t9 = eax;
        const uint32_t t10 = esi;
        /* 494e55 push edi */
        const uint32_t t11 = edi;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 494e56 mov dword ptr [ebx + 0x8], esi */
        wr32((gp(g, ebx) + 0x8), esi);
        /* 494e59 mov dword ptr [ebx + 0xc], esi */
        wr32((gp(g, ebx) + 0xc), esi);
        /* 494e5c jle 0x4951b4 */
        if ((int32_t)t9 <= (int32_t)t10) {
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_4951b4;
        }
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_494e62;
        L_4951b4: COVX(0x4951b4);
        /* 4951b4 pop edi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        edi = t12;
        /* 4951b5 pop esi */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        esi = t13;
        /* 4951b6 pop ebp */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebp = t14;
        /* 4951b7 pop ebx */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        ebx = t15;
        /* 4951b8 add esp, 0x7c */
        const uint32_t t16 = (uint32_t)(esp + 0x7cu);
        esp = t16;
        /* 4951bb ret  */
        esp += 4;
        goto out;
        L_494e62: COVX(0x494e62);
        /* 494e62 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 494e68 lea edi, [ecx + 0x8] */
        edi = (uint32_t)(ecx + 0x8u);
        /* 494e6b mov dword ptr [esp + 0x18], edi */
        wr32((gp(g, esp) + 0x18), edi);
        /* 494e6f mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 494e73 jmp 0x494e87 */
        goto L_494e87;
        L_494e87: COVX(0x494e87);
        /* 494e87 mov ecx, dword ptr [edi - 0x8] */
        ecx = rd32((gp(g, edi) - 0x8));
        /* 494e8a mov ebp, dword ptr [edi - 0x4] */
        ebp = rd32((gp(g, edi) - 0x4));
        /* 494e8d test ecx, 0x2002 */
        const uint32_t t17 = (ecx & 0x2002u);
        /* 494e93 je 0x494ef5 */
        if (t17 == 0) {
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_494ef5;
        }
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_494e95;
        L_494ef5: COVX(0x494ef5);
        /* 494ef5 mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 494ef7 test eax, eax */
        const uint32_t t18 = (eax & eax);
        /* 494ef9 je 0x4950dc */
        if (t18 == 0) {
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_4950dc;
        }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_494eff;
        L_494e95: COVX(0x494e95);
        /* 494e95 lea ecx, [esp + 0x3c] */
        ecx = (uint32_t)(esp + 0x3cu);
        /* 494e99 push ebp */
        const uint32_t t19 = ebp;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 494e9a push ecx */
        const uint32_t t20 = ecx;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 494e9b call 0x48e8c0 */
        CALL(nh_48e8c0, 0x48e8c0u, 0x494ea0u, 0, 0);
        /* 494ea0 add esp, 0x8 */
        const uint32_t t21 = (uint32_t)(esp + 0x8u);
        esp = t21;
        /* 494ea3 test eax, eax */
        const uint32_t t22 = (eax & eax);
        /* 494ea5 je 0x4950d6 */
        if (t22 == 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_4950d6;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_494eab;
        L_4950dc: COVX(0x4950dc);
        /* 4950dc mov ecx, dword ptr [edi - 0x4] */
        ecx = rd32((gp(g, edi) - 0x4));
        /* 4950df lea edi, [esp + 0x3c] */
        edi = (uint32_t)(esp + 0x3cu);
        if (&sa2v_c290_direct && p24) {
            const int dr_ = sa2v_c290_direct(s, g, ecx, edi);
            if (__builtin_expect(dr_ >= 0, 1)) {
                eax = (uint32_t)dr_;
                if (eax == 0u) { fl_z = 1; fl_s = 0; goto L_49519e; }
                fl_z = 0; fl_s = 0; goto L_4950f0;
            }
            if (&sa2v_c290_fallback) { CALL(sa2v_c290_fallback, 0x48c290u, 0x4950e8u, 0, 0); goto w32_c290_after; }
        }
        /* 4950e3 call 0x48c290 */
        CALL(sub_48c290, 0x48c290u, 0x4950e8u, 0, 0);
        w32_c290_after:;
        /* 4950e8 test eax, eax */
        const uint32_t t23 = (eax & eax);
        /* 4950ea je 0x49519e */
        if (t23 == 0) {
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_49519e;
        }
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_4950f0;
        L_494eff: COVX(0x494eff);
        /* 494eff mov eax, dword ptr [eax + 0x34] */
        eax = rd32((gp(g, eax) + 0x34));
        /* 494f02 test eax, eax */
        const uint32_t t24 = (eax & eax);
        /* 494f04 je 0x494f1c */
        if (t24 == 0) {
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_494f1c;
        }
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_494f06;
        L_4950d6: COVX(0x4950d6);
        /* 4950d6 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_4950dc;
        L_494eab: COVX(0x494eab);
        /* 494eab cmp dword ptr [esp + 0x68], 0x1 */
        const uint32_t t25 = rd32((gp(g, esp) + 0x68));
        const uint32_t t26 = 0x1u;
        /* 494eb0 jne 0x4950d6 */
        if (t25 != t26) {
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_4950d6;
        }
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_494eb6;
        L_49519e: COVX(0x49519e);
        /* 49519e mov edi, dword ptr [esp + 0x18] */
        edi = rd32((gp(g, esp) + 0x18));
        /* 4951a2 add edi, 0xc */
        const uint32_t t27 = (uint32_t)(edi + 0xcu);
        edi = t27;
        /* 4951a5 sub dword ptr [esp + 0x1c], 0x1 */
        const uint32_t t28 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) - 0x1u);
        const uint32_t t29 = rd32((gp(g, esp) + 0x1c));
        wr32((gp(g, esp) + 0x1c), t28);
        /* 4951aa mov dword ptr [esp + 0x18], edi */
        wr32((gp(g, esp) + 0x18), edi);
        /* 4951ae jne 0x494e80 */
        if (t28 != 0) {
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_494e80;
        }
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_4951b4;
        L_4950f0: COVX(0x4950f0);
        /* 4950f0 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 4950f4 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 4950f6 test eax, eax */
        const uint32_t t30 = (eax & eax);
        /* 4950f8 je 0x495117 */
        if (t30 == 0) {
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_495117;
        }
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_4950fa;
        L_494f1c: COVX(0x494f1c);
        /* 494f1c test ecx, 0x10000000 */
        const uint32_t t31 = (ecx & 0x10000000u);
        /* 494f22 je 0x49504a */
        if (t31 == 0) {
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_49504a;
        }
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_494f28;
        L_494f06: COVX(0x494f06);
        /* 494f06 mov edx, 0x100 */
        edx = 0x100u;
        /* 494f0b test word ptr [eax + 0x4], dx */
        const uint32_t t32 = (rd16z((gp(g, eax) + 0x4)) & (edx & 0xFFFFu));
        /* 494f0f je 0x49519e */
        if (t32 == 0) {
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_49519e;
        }
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_494f15;
        L_494eb6: COVX(0x494eb6);
        /* 494eb6 fld dword ptr [esp + 0x40] */
        const double t33 = (double)ldf((gp(g, esp) + 0x40));
        /* 494eba fld dword ptr [esp + 0x78] */
        const double t34 = (double)ldf((gp(g, esp) + 0x78));
        /* 494ebe fcom st(1) */
        const unsigned t35 = cmpcc(t34, t33);
        /* 494ec0 fnstsw ax */
        ax_sw = X86C_FNSTSW(t35, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 494ec2 fstp st(1) */
        /* 494ec4 test ah, 0x41 */
        /* 494ec7 jne 0x4950d4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t34; x[0] = n0_; }
        goto L_4950d4;
        }
        { const double n0_ = t34; x[0] = n0_; }
        goto L_494ecd;
        L_494e80: COVX(0x494e80);
        /* 494e80 mov edx, dword ptr [esp + 0x90] */
        edx = rd32((gp(g, esp) + 0x90));
        goto L_494e87;
        L_495117: COVX(0x495117);
        /* 495117 fld dword ptr [esp + 0x40] */
        const double t36 = (double)ldf((gp(g, esp) + 0x40));
        /* 49511b mov edx, 0x1 */
        edx = 0x1u;
        /* 495120 cmp dword ptr [esp + 0x68], edx */
        const uint32_t t37 = rd32((gp(g, esp) + 0x68));
        const uint32_t t38 = edx;
        /* 495124 jne 0x49515f */
        if (t37 != t38) {
        { const double n0_ = t36; x[0] = n0_; }
        fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
        goto L_49515f;
        }
        { const double n0_ = t36; x[0] = n0_; }
        fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
        goto L_495126;
        L_4950fa: COVX(0x4950fa);
        /* 4950fa mov eax, dword ptr [eax + 0x3c] */
        eax = rd32((gp(g, eax) + 0x3c));
        /* 4950fd test eax, eax */
        const uint32_t t39 = (eax & eax);
        /* 4950ff je 0x495117 */
        if (t39 == 0) {
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_495117;
        }
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_495101;
        L_49504a: COVX(0x49504a);
        /* 49504a fld dword ptr [ebp + 0x8] */
        const double t40 = (double)ldf((gp(g, ebp) + 0x8));
        /* 49504d fsub dword ptr [edx] */
        const double t41 = R(t40 - (double)ldf(gp(g, edx)));
        /* 49504f fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t41);
        /* 495053 fld dword ptr [0x8af004] */
        const double t42 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 495059 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t42);
        /* 49505d fld dword ptr [ebp + 0x10] */
        const double t43 = (double)ldf((gp(g, ebp) + 0x10));
        /* 495060 fsub dword ptr [edx + 0x8] */
        const double t44 = R(t43 - (double)ldf((gp(g, edx) + 0x8)));
        { const double n0_ = t44; x[0] = n0_; }
        goto L_495063;
        L_494f28: COVX(0x494f28);
        /* 494f28 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 494f2b cmp eax, dword ptr [0x2670588] */
        const uint32_t t45 = eax;
        const uint32_t t46 = rd32(g + (uint32_t)(0x2670588u));
        /* 494f31 ja 0x494f44 */
        if (t45 > t46) {
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_494f44;
        }
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_494f33;
        L_494f15: COVX(0x494f15);
        /* 494f15 mov edx, dword ptr [esp + 0x90] */
        edx = rd32((gp(g, esp) + 0x90));
        goto L_494f1c;
        L_4950d4: COVX(0x4950d4);
        /* 4950d4 fstp st(0) */
        goto L_4950d6;
        L_494ecd: COVX(0x494ecd);
        /* 494ecd cmp word ptr [0x1934b70], 0x22 */
        const uint32_t t47 = rd16z(g + (uint32_t)(0x1934b70u));
        const uint32_t t48 = 0x22u;
        /* 494ed5 jne 0x494ee7 */
        if ((uint16_t)t47 != (uint16_t)t48) {
        fl_z = (uint16_t)t47 == (uint16_t)t48; fl_s = ((int16_t)(uint16_t)(t47 - t48) < 0);
        goto L_494ee7;
        }
        fl_z = (uint16_t)t47 == (uint16_t)t48; fl_s = ((int16_t)(uint16_t)(t47 - t48) < 0);
        goto L_494ed7;
        L_49515f: COVX(0x49515f);
        /* 49515f cmp dword ptr [esp + 0x48], edx */
        const uint32_t t49 = rd32((gp(g, esp) + 0x48));
        const uint32_t t50 = edx;
        /* 495163 jne 0x49519c */
        if (t49 != t50) {
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        goto L_49519c;
        }
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        goto L_495165;
        L_495126: COVX(0x495126);
        /* 495126 test dword ptr [ebx + 0x8], 0x2002 */
        const uint32_t t51 = (rd32((gp(g, ebx) + 0x8)) & 0x2002u);
        /* 49512d je 0x495139 */
        if (t51 == 0) {
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_495139;
        }
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_49512f;
        L_495101: COVX(0x495101);
        /* 495101 fld dword ptr [eax + 0x14] */
        const double t52 = (double)ldf((gp(g, eax) + 0x14));
        /* 495104 fadd dword ptr [esp + 0x78] */
        const double t53 = R(t52 + (double)ldf((gp(g, esp) + 0x78)));
        /* 495108 fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t53);
        /* 49510c fld dword ptr [eax + 0x14] */
        const double t54 = (double)ldf((gp(g, eax) + 0x14));
        /* 49510f fadd dword ptr [esp + 0x58] */
        const double t55 = R(t54 + (double)ldf((gp(g, esp) + 0x58)));
        /* 495113 fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t55);
        goto L_495117;
        L_495063: COVX(0x495063);
        /* 495063 lea eax, [esp + 0x24] */
        eax = (uint32_t)(esp + 0x24u);
        /* 495067 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)x[0]);
        /* 49506b call 0x77fc30 */
        CALL(sub_77fc30, 0x77fc30u, 0x495070u, 0, 1);
        /* 495070 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 495074 fld dword ptr [ebp + 0x20] */
        const double t56 = (double)ldf((gp(g, ebp) + 0x20));
        /* 495077 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t56);
        /* 49507b fld dword ptr [esp + 0x14] */
        const double t57 = (double)ldf((gp(g, esp) + 0x14));
        /* 49507f fld dword ptr [ebp + 0x24] */
        const double t58 = (double)ldf((gp(g, ebp) + 0x24));
        /* 495082 fcompp  */
        const unsigned t59 = cmpcc(t58, t57);
        /* 495084 fnstsw ax */
        ax_sw = X86C_FNSTSW(t59, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 495086 test ah, 0x41 */
        /* 495089 jne 0x495092 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_495092;
        }
        goto L_49508b;
        L_494f44: COVX(0x494f44);
        /* 494f44 test esi, esi */
        const uint32_t t60 = (esi & esi);
        /* 494f46 je 0x494f5f */
        if (t60 == 0) {
        fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
        goto L_494f5f;
        }
        fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
        goto L_494f48;
        L_494f33: COVX(0x494f33);
        /* 494f33 mov ecx, 0xc */
        ecx = 0xcu;
        /* 494f38 mov edi, eax */
        edi = eax;
        /* 494f3a rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 494f3c mov esi, eax */
        esi = eax;
        /* 494f3e mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_494f44;
        L_494ee7: COVX(0x494ee7);
        /* 494ee7 fstp dword ptr [ebx + 0x10] */
        stf((gp(g, ebx) + 0x10), (float)x[0]);
        /* 494eea mov edx, dword ptr [edi - 0x8] */
        edx = rd32((gp(g, edi) - 0x8));
        /* 494eed mov dword ptr [ebx + 0x8], edx */
        wr32((gp(g, ebx) + 0x8), edx);
        /* 494ef0 jmp 0x4950d6 */
        goto L_4950d6;
        L_494ed7: COVX(0x494ed7);
        /* 494ed7 fld dword ptr [ebx + 0x10] */
        const double t61 = (double)ldf((gp(g, ebx) + 0x10));
        /* 494eda fcomp st(1) */
        const unsigned t62 = cmpcc(t61, x[0]);
        /* 494edc fnstsw ax */
        ax_sw = X86C_FNSTSW(t62, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 494ede test ah, 0x41 */
        /* 494ee1 jne 0x4950d4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_4950d4;
        }
        goto L_494ee7;
        L_49519c: COVX(0x49519c);
        /* 49519c fstp st(0) */
        goto L_49519e;
        L_495165: COVX(0x495165);
        /* 495165 fld dword ptr [esp + 0x58] */
        const double t63 = (double)ldf((gp(g, esp) + 0x58));
        /* 495169 fcom st(1) */
        const unsigned t64 = cmpcc(t63, x[0]);
        /* 49516b fnstsw ax */
        ax_sw = X86C_FNSTSW(t64, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 49516d fstp st(1) */
        /* 49516f test ah, 0x41 */
        /* 495172 jp 0x49519c */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = t63; x[0] = n0_; }
        goto L_49519c;
        }
        { const double n0_ = t63; x[0] = n0_; }
        goto L_495174;
        L_495139: COVX(0x495139);
        /* 495139 fld dword ptr [esp + 0x78] */
        const double t65 = (double)ldf((gp(g, esp) + 0x78));
        /* 49513d fcom st(1) */
        const unsigned t66 = cmpcc(t65, x[0]);
        /* 49513f fnstsw ax */
        ax_sw = X86C_FNSTSW(t66, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 495141 test ah, 0x41 */
        /* 495144 jne 0x49515d */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t65; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_49515d;
        }
        { const double n0_ = t65; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_495146;
        L_49512f: COVX(0x49512f);
        /* 49512f cmp word ptr [0x1934b70], 0x22 */
        const uint32_t t67 = rd16z(g + (uint32_t)(0x1934b70u));
        const uint32_t t68 = 0x22u;
        /* 495137 jne 0x49515f */
        if ((uint16_t)t67 != (uint16_t)t68) {
        fl_z = (uint16_t)t67 == (uint16_t)t68; fl_s = ((int16_t)(uint16_t)(t67 - t68) < 0);
        goto L_49515f;
        }
        fl_z = (uint16_t)t67 == (uint16_t)t68; fl_s = ((int16_t)(uint16_t)(t67 - t68) < 0);
        goto L_495139;
        L_495092: COVX(0x495092);
        /* 495092 fld dword ptr [esp + 0x14] */
        const double t69 = (double)ldf((gp(g, esp) + 0x14));
        /* 495096 fld dword ptr [ebp + 0x28] */
        const double t70 = (double)ldf((gp(g, ebp) + 0x28));
        /* 495099 fcompp  */
        const unsigned t71 = cmpcc(t70, t69);
        /* 49509b fnstsw ax */
        ax_sw = X86C_FNSTSW(t71, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 49509d test ah, 0x41 */
        /* 4950a0 jne 0x4950a9 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_4950a9;
        }
        goto L_4950a2;
        L_49508b: COVX(0x49508b);
        /* 49508b fld dword ptr [ebp + 0x24] */
        const double t72 = (double)ldf((gp(g, ebp) + 0x24));
        /* 49508e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t72);
        goto L_495092;
        L_494f5f: COVX(0x494f5f);
        /* 494f5f test byte ptr [ebp], 0x20 */
        const uint32_t t73 = ((uint32_t)g[(uint32_t)(ebp)] & 0x20u);
        /* 494f63 je 0x494fa8 */
        if (t73 == 0) {
        fl_z = t73 == 0; fl_s = ((int8_t)t73 < 0);
        goto L_494fa8;
        }
        fl_z = t73 == 0; fl_s = ((int8_t)t73 < 0);
        goto L_494f65;
        L_494f48: COVX(0x494f48);
        /* 494f48 push 0x30 */
        const uint32_t t74 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t74);
        /* 494f4a push 0x0 */
        const uint32_t t75 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t75);
        /* 494f4c push esi */
        const uint32_t t76 = esi;
        esp -= 4; wr32(gp(g, esp), t76);
        /* 494f4d call 0x7acde0 */
        CALL(sub_7acde0, 0x7acde0u, 0x494f52u, 0, 0);
        /* 494f52 fld1  */
        /* 494f54 fst dword ptr [esi] */
        stf(gp(g, esi), (float)1.0);
        /* 494f56 add esp, 0xc */
        const uint32_t t77 = (uint32_t)(esp + 0xcu);
        esp = t77;
        /* 494f59 fst dword ptr [esi + 0x14] */
        stf((gp(g, esi) + 0x14), (float)1.0);
        /* 494f5c fstp dword ptr [esi + 0x28] */
        stf((gp(g, esi) + 0x28), (float)1.0);
        fl_z = t77 == 0; fl_s = ((int32_t)t77 < 0);
        goto L_494f5f;
        L_495174: COVX(0x495174);
        /* 495174 fld dword ptr [ebx + 0x14] */
        const double t78 = (double)ldf((gp(g, ebx) + 0x14));
        /* 495177 fcomp st(1) */
        const unsigned t79 = cmpcc(t78, x[0]);
        /* 495179 fnstsw ax */
        ax_sw = X86C_FNSTSW(t79, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 49517b test ah, 0x5 */
        /* 49517e jp 0x49519c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_49519c;
        }
        goto L_495180;
        L_49515d: COVX(0x49515d);
        /* 49515d fstp st(0) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_49515f;
        L_495146: COVX(0x495146);
        /* 495146 fld dword ptr [ebx + 0x10] */
        const double t80 = (double)ldf((gp(g, ebx) + 0x10));
        /* 495149 fcomp st(1) */
        const unsigned t81 = cmpcc(t80, x[0]);
        /* 49514b fnstsw ax */
        ax_sw = X86C_FNSTSW(t81, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 49514d test ah, 0x41 */
        /* 495150 jne 0x49515d */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_49515d;
        }
        goto L_495152;
        L_4950a9: COVX(0x4950a9);
        /* 4950a9 fld dword ptr [esp + 0x20] */
        const double t82 = (double)ldf((gp(g, esp) + 0x20));
        /* 4950ad mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 4950b0 fld dword ptr [eax + 0x24] */
        const double t83 = (double)ldf((gp(g, eax) + 0x24));
        /* 4950b3 fmul dword ptr [esp + 0x14] */
        const double t84 = R(t83 * (double)ldf((gp(g, esp) + 0x14)));
        /* 4950b7 fadd qword ptr [0x905090] */
        const double t85 = R(t84 + ldd(g + (uint32_t)(0x905090u)));
        /* 4950bd fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t85);
        /* 4950c1 fld dword ptr [esp + 0x20] */
        const double t86 = (double)ldf((gp(g, esp) + 0x20));
        /* 4950c5 fcompp  */
        const unsigned t87 = cmpcc(t86, t82);
        /* 4950c7 fnstsw ax */
        ax_sw = X86C_FNSTSW(t87, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4950c9 test ah, 0x5 */
        /* 4950cc jnp 0x49519e */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_49519e;
        }
        goto L_4950d2;
        L_4950a2: COVX(0x4950a2);
        /* 4950a2 fld dword ptr [ebp + 0x28] */
        const double t88 = (double)ldf((gp(g, ebp) + 0x28));
        /* 4950a5 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t88);
        goto L_4950a9;
        L_494fa8: COVX(0x494fa8);
        /* 494fa8 mov eax, dword ptr [ebp + 0x1c] */
        eax = rd32((gp(g, ebp) + 0x1c));
        /* 494fab test eax, eax */
        const uint32_t t89 = (eax & eax);
        /* 494fad je 0x494fc1 */
        if (t89 == 0) {
        fl_z = t89 == 0; fl_s = ((int32_t)t89 < 0);
        goto L_494fc1;
        }
        fl_z = t89 == 0; fl_s = ((int32_t)t89 < 0);
        goto L_494faf;
        L_494f65: COVX(0x494f65);
        /* 494f65 mov eax, dword ptr [ebp + 0x18] */
        eax = rd32((gp(g, ebp) + 0x18));
        /* 494f68 test eax, eax */
        const uint32_t t90 = (eax & eax);
        /* 494f6a je 0x494f7e */
        if (t90 == 0) {
        fl_z = t90 == 0; fl_s = ((int32_t)t90 < 0);
        goto L_494f7e;
        }
        fl_z = t90 == 0; fl_s = ((int32_t)t90 < 0);
        goto L_494f6c;
        L_495180: COVX(0x495180);
        /* 495180 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 495184 fstp dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)x[0]);
        /* 495187 mov eax, dword ptr [edx - 0x8] */
        eax = rd32((gp(g, edx) - 0x8));
        /* 49518a mov ecx, dword ptr [esp + 0x50] */
        ecx = rd32((gp(g, esp) + 0x50));
        /* 49518e mov edx, dword ptr [esp + 0x54] */
        edx = rd32((gp(g, esp) + 0x54));
        /* 495192 mov dword ptr [ebx + 0xc], eax */
        wr32((gp(g, ebx) + 0xc), eax);
        /* 495195 mov dword ptr [ebx], ecx */
        wr32(gp(g, ebx), ecx);
        /* 495197 mov dword ptr [ebx + 0x4], edx */
        wr32((gp(g, ebx) + 0x4), edx);
        /* 49519a jmp 0x49519e */
        goto L_49519e;
        L_495152: COVX(0x495152);
        /* 495152 fstp dword ptr [ebx + 0x10] */
        stf((gp(g, ebx) + 0x10), (float)x[0]);
        /* 495155 mov ecx, dword ptr [ecx - 0x8] */
        ecx = rd32((gp(g, ecx) - 0x8));
        /* 495158 mov dword ptr [ebx + 0x8], ecx */
        wr32((gp(g, ebx) + 0x8), ecx);
        /* 49515b jmp 0x49515f */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_49515f;
        L_4950d2: COVX(0x4950d2);
        /* 4950d2 jmp 0x4950dc */
        goto L_4950dc;
        L_494fc1: COVX(0x494fc1);
        /* 494fc1 mov eax, dword ptr [ebp + 0x18] */
        eax = rd32((gp(g, ebp) + 0x18));
        /* 494fc4 test eax, eax */
        const uint32_t t91 = (eax & eax);
        /* 494fc6 je 0x494fda */
        if (t91 == 0) {
        fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
        goto L_494fda;
        }
        fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
        goto L_494fc8;
        L_494faf: COVX(0x494faf);
        /* 494faf push eax */
        const uint32_t t92 = eax;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 494fb0 mov ebx, esi */
        ebx = esi;
        /* 494fb2 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x494fb7u, 0, 0);
        /* 494fb7 mov ebx, dword ptr [esp + 0x98] */
        ebx = rd32((gp(g, esp) + 0x98));
        /* 494fbe add esp, 0x4 */
        const uint32_t t93 = (uint32_t)(esp + 0x4u);
        esp = t93;
        fl_z = t93 == 0; fl_s = ((int32_t)t93 < 0);
        goto L_494fc1;
        L_494f7e: COVX(0x494f7e);
        /* 494f7e mov eax, dword ptr [ebp + 0x14] */
        eax = rd32((gp(g, ebp) + 0x14));
        /* 494f81 test eax, eax */
        const uint32_t t94 = (eax & eax);
        /* 494f83 je 0x494f97 */
        if (t94 == 0) {
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_494f97;
        }
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_494f85;
        L_494f6c: COVX(0x494f6c);
        /* 494f6c push eax */
        const uint32_t t95 = eax;
        esp -= 4; wr32(gp(g, esp), t95);
        /* 494f6d mov ebx, esi */
        ebx = esi;
        /* 494f6f call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x494f74u, 0, 0);
        /* 494f74 mov ebx, dword ptr [esp + 0x98] */
        ebx = rd32((gp(g, esp) + 0x98));
        /* 494f7b add esp, 0x4 */
        const uint32_t t96 = (uint32_t)(esp + 0x4u);
        esp = t96;
        fl_z = t96 == 0; fl_s = ((int32_t)t96 < 0);
        goto L_494f7e;
        L_494fda: COVX(0x494fda);
        /* 494fda mov eax, dword ptr [ebp + 0x14] */
        eax = rd32((gp(g, ebp) + 0x14));
        /* 494fdd test eax, eax */
        const uint32_t t97 = (eax & eax);
        /* 494fdf je 0x494ff3 */
        if (t97 == 0) {
        fl_z = t97 == 0; fl_s = ((int32_t)t97 < 0);
        goto L_494ff3;
        }
        fl_z = t97 == 0; fl_s = ((int32_t)t97 < 0);
        goto L_494fe1;
        L_494fc8: COVX(0x494fc8);
        /* 494fc8 push eax */
        const uint32_t t98 = eax;
        esp -= 4; wr32(gp(g, esp), t98);
        /* 494fc9 mov ebx, esi */
        ebx = esi;
        /* 494fcb call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x494fd0u, 0, 0);
        /* 494fd0 mov ebx, dword ptr [esp + 0x98] */
        ebx = rd32((gp(g, esp) + 0x98));
        /* 494fd7 add esp, 0x4 */
        const uint32_t t99 = (uint32_t)(esp + 0x4u);
        esp = t99;
        fl_z = t99 == 0; fl_s = ((int32_t)t99 < 0);
        goto L_494fda;
        L_494f97: COVX(0x494f97);
        /* 494f97 mov eax, dword ptr [ebp + 0x1c] */
        eax = rd32((gp(g, ebp) + 0x1c));
        /* 494f9a test eax, eax */
        const uint32_t t100 = (eax & eax);
        /* 494f9c je 0x494ff3 */
        if (t100 == 0) {
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_494ff3;
        }
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_494f9e;
        L_494f85: COVX(0x494f85);
        /* 494f85 push eax */
        const uint32_t t101 = eax;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 494f86 mov ebx, esi */
        ebx = esi;
        /* 494f88 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x494f8du, 0, 0);
        /* 494f8d mov ebx, dword ptr [esp + 0x98] */
        ebx = rd32((gp(g, esp) + 0x98));
        /* 494f94 add esp, 0x4 */
        const uint32_t t102 = (uint32_t)(esp + 0x4u);
        esp = t102;
        fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
        goto L_494f97;
        L_494ff3: COVX(0x494ff3);
        /* 494ff3 mov ecx, dword ptr [ebp + 0x4] */
        ecx = rd32((gp(g, ebp) + 0x4));
        /* 494ff6 push 0x0 */
        const uint32_t t103 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t103);
        /* 494ff8 add ecx, 0x18 */
        const uint32_t t104 = (uint32_t)(ecx + 0x18u);
        ecx = t104;
        /* 494ffb lea edx, [esp + 0x34] */
        edx = (uint32_t)(esp + 0x34u);
        /* 494fff mov eax, esi */
        eax = esi;
        /* 495001 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x495006u, 0, 0);
        /* 495006 lea eax, [esi - 0x30] */
        eax = (uint32_t)(esi + 0xffffffd0u);
        /* 495009 add esp, 0x4 */
        const uint32_t t105 = (uint32_t)(esp + 0x4u);
        esp = t105;
        /* 49500c cmp eax, dword ptr [0x267053c] */
        const uint32_t t106 = eax;
        const uint32_t t107 = rd32(g + (uint32_t)(0x267053cu));
        /* 495012 jb 0x49501c */
        if (t106 < t107) {
        fl_z = (uint32_t)t106 == (uint32_t)t107; fl_s = ((int32_t)(uint32_t)(t106 - t107) < 0);
        goto L_49501c;
        }
        fl_z = (uint32_t)t106 == (uint32_t)t107; fl_s = ((int32_t)(uint32_t)(t106 - t107) < 0);
        goto L_495014;
        L_494fe1: COVX(0x494fe1);
        /* 494fe1 push eax */
        const uint32_t t108 = eax;
        esp -= 4; wr32(gp(g, esp), t108);
        /* 494fe2 mov ebx, esi */
        ebx = esi;
        /* 494fe4 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x494fe9u, 0, 0);
        goto L_494fe9;
        L_494f9e: COVX(0x494f9e);
        /* 494f9e push eax */
        const uint32_t t109 = eax;
        esp -= 4; wr32(gp(g, esp), t109);
        /* 494f9f mov ebx, esi */
        ebx = esi;
        /* 494fa1 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x494fa6u, 0, 0);
        /* 494fa6 jmp 0x494fe9 */
        goto L_494fe9;
        L_49501c: COVX(0x49501c);
        /* 49501c fld dword ptr [ebp + 0x8] */
        const double t110 = (double)ldf((gp(g, ebp) + 0x8));
        /* 49501f mov eax, dword ptr [esp + 0x90] */
        eax = rd32((gp(g, esp) + 0x90));
        /* 495026 fadd dword ptr [esp + 0x30] */
        const double t111 = R(t110 + (double)ldf((gp(g, esp) + 0x30)));
        /* 49502a mov edi, dword ptr [esp + 0x18] */
        edi = rd32((gp(g, esp) + 0x18));
        /* 49502e fsub dword ptr [eax] */
        const double t112 = R(t111 - (double)ldf(gp(g, eax)));
        /* 495030 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t112);
        /* 495034 fld dword ptr [0x8af004] */
        const double t113 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 49503a fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t113);
        /* 49503e fld dword ptr [ebp + 0x10] */
        const double t114 = (double)ldf((gp(g, ebp) + 0x10));
        /* 495041 fadd dword ptr [esp + 0x38] */
        const double t115 = R(t114 + (double)ldf((gp(g, esp) + 0x38)));
        /* 495045 fsub dword ptr [eax + 0x8] */
        const double t116 = R(t115 - (double)ldf((gp(g, eax) + 0x8)));
        /* 495048 jmp 0x495063 */
        { const double n0_ = t116; x[0] = n0_; }
        goto L_495063;
        L_495014: COVX(0x495014);
        /* 495014 mov esi, eax */
        esi = eax;
        /* 495016 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_49501c;
        L_494fe9: COVX(0x494fe9);
        /* 494fe9 mov ebx, dword ptr [esp + 0x98] */
        ebx = rd32((gp(g, esp) + 0x98));
        /* 494ff0 add esp, 0x4 */
        const uint32_t t117 = (uint32_t)(esp + 0x4u);
        esp = t117;
        fl_z = t117 == 0; fl_s = ((int32_t)t117 < 0);
        goto L_494ff3;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_494df0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_494df0(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_494df0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x494DF0U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_HUNT, body_494df0(s, g, SELF, 2), body_494df0(s, g, SELF, 1)); } else body_494df0_pc53(s, g, SELF);
    return memory;
}
#define wr32(p, v) lwr32(g, (p), (v))
#define wr16(p, v) lwr16(g, (p), (v))
#define stf(p, v) lstf(g, (p), (v))
#define std_(p, v) lstd(g, (p), (v))
static __attribute__((noinline)) void vbody_494df0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_494df0: COVX(0x494df0);
        /* 494df0 sub esp, 0x7c */
        const uint32_t t0 = (uint32_t)(esp - 0x7cu);
        const uint32_t t1 = esp;
        esp = t0;
        /* 494df3 mov edx, dword ptr [esp + 0x80] */
        edx = rd32((gp(g, esp) + 0x80));
        /* 494dfa push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 494dfb mov ebx, dword ptr [esp + 0x88] */
        ebx = rd32((gp(g, esp) + 0x88));
        /* 494e02 mov ecx, dword ptr [ebx + 0xc] */
        ecx = rd32((gp(g, ebx) + 0xc));
        /* 494e05 mov eax, dword ptr [ebx + 0x8] */
        eax = rd32((gp(g, ebx) + 0x8));
        /* 494e08 mov dword ptr [ebx + 0x1c], ecx */
        wr32((gp(g, ebx) + 0x1c), ecx);
        /* 494e0b mov ecx, dword ptr [edx + 0x4] */
        ecx = rd32((gp(g, edx) + 0x4));
        /* 494e0e mov dword ptr [esp + 0x34], ecx */
        wr32((gp(g, esp) + 0x34), ecx);
        /* 494e12 fld dword ptr [esp + 0x34] */
        const double t3 = (double)ldf((gp(g, esp) + 0x34));
        /* 494e16 fadd qword ptr [0x904dc0] */
        const double t4 = R(t3 + ldd(g + (uint32_t)(0x904dc0u)));
        /* 494e1c mov ecx, dword ptr [0x1a5a2dc] */
        ecx = rd32(g + (uint32_t)(0x1a5a2dcu));
        /* 494e22 mov dword ptr [ebx + 0x18], eax */
        wr32((gp(g, ebx) + 0x18), eax);
        /* 494e25 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 494e27 mov dword ptr [esp + 0x30], eax */
        wr32((gp(g, esp) + 0x30), eax);
        /* 494e2b fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t4);
        /* 494e2f mov eax, dword ptr [edx + 0x8] */
        eax = rd32((gp(g, edx) + 0x8));
        /* 494e32 fld dword ptr [0x904f38] */
        const double t5 = (double)ldf(g + (uint32_t)(0x904f38u));
        /* 494e38 push ebp */
        const uint32_t t6 = ebp;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 494e39 fstp dword ptr [ebx + 0x10] */
        stf((gp(g, ebx) + 0x10), (float)t5);
        /* 494e3c fld dword ptr [0x906344] */
        const double t7 = (double)ldf(g + (uint32_t)(0x906344u));
        /* 494e42 mov dword ptr [esp + 0x3c], eax */
        wr32((gp(g, esp) + 0x3c), eax);
        /* 494e46 movsx eax, word ptr [0x1de9484] */
        eax = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x1de9484u));
        /* 494e4d fstp dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)t7);
        /* 494e50 push esi */
        const uint32_t t8 = esi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 494e51 xor esi, esi */
        esi = 0u;
        /* 494e53 cmp eax, esi */
        const uint32_t t9 = eax;
        const uint32_t t10 = esi;
        /* 494e55 push edi */
        const uint32_t t11 = edi;
        esp -= 4; wr32(gp(g, esp), t11);
        /* 494e56 mov dword ptr [ebx + 0x8], esi */
        wr32((gp(g, ebx) + 0x8), esi);
        /* 494e59 mov dword ptr [ebx + 0xc], esi */
        wr32((gp(g, ebx) + 0xc), esi);
        /* 494e5c jle 0x4951b4 */
        if ((int32_t)t9 <= (int32_t)t10) {
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_4951b4;
        }
        fl_z = (uint32_t)t9 == (uint32_t)t10; fl_s = ((int32_t)(uint32_t)(t9 - t10) < 0);
        goto L_494e62;
        L_4951b4: COVX(0x4951b4);
        /* 4951b4 pop edi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        edi = t12;
        /* 4951b5 pop esi */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        esi = t13;
        /* 4951b6 pop ebp */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebp = t14;
        /* 4951b7 pop ebx */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        ebx = t15;
        /* 4951b8 add esp, 0x7c */
        const uint32_t t16 = (uint32_t)(esp + 0x7cu);
        esp = t16;
        /* 4951bb ret  */
        esp += 4;
        goto out;
        L_494e62: COVX(0x494e62);
        /* 494e62 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 494e68 lea edi, [ecx + 0x8] */
        edi = (uint32_t)(ecx + 0x8u);
        /* 494e6b mov dword ptr [esp + 0x18], edi */
        wr32((gp(g, esp) + 0x18), edi);
        /* 494e6f mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 494e73 jmp 0x494e87 */
        goto L_494e87;
        L_494e87: COVX(0x494e87);
        /* 494e87 mov ecx, dword ptr [edi - 0x8] */
        ecx = rd32((gp(g, edi) - 0x8));
        /* 494e8a mov ebp, dword ptr [edi - 0x4] */
        ebp = rd32((gp(g, edi) - 0x4));
        /* 494e8d test ecx, 0x2002 */
        const uint32_t t17 = (ecx & 0x2002u);
        /* 494e93 je 0x494ef5 */
        if (t17 == 0) {
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_494ef5;
        }
        fl_z = t17 == 0; fl_s = ((int32_t)t17 < 0);
        goto L_494e95;
        L_494ef5: COVX(0x494ef5);
        /* 494ef5 mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 494ef7 test eax, eax */
        const uint32_t t18 = (eax & eax);
        /* 494ef9 je 0x4950dc */
        if (t18 == 0) {
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_4950dc;
        }
        fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
        goto L_494eff;
        L_494e95: COVX(0x494e95);
        /* 494e95 lea ecx, [esp + 0x3c] */
        ecx = (uint32_t)(esp + 0x3cu);
        /* 494e99 push ebp */
        const uint32_t t19 = ebp;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 494e9a push ecx */
        const uint32_t t20 = ecx;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 494e9b call 0x48e8c0 */
        VCALLN(vnh_48e8c0, 0x48e8c0u, 0x494ea0u, 0, 0);
        /* 494ea0 add esp, 0x8 */
        const uint32_t t21 = (uint32_t)(esp + 0x8u);
        esp = t21;
        /* 494ea3 test eax, eax */
        const uint32_t t22 = (eax & eax);
        /* 494ea5 je 0x4950d6 */
        if (t22 == 0) {
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_4950d6;
        }
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_494eab;
        L_4950dc: COVX(0x4950dc);
        /* 4950dc mov ecx, dword ptr [edi - 0x4] */
        ecx = rd32((gp(g, edi) - 0x4));
        /* 4950df lea edi, [esp + 0x3c] */
        edi = (uint32_t)(esp + 0x3cu);
        /* 4950e3 call 0x48c290 */
        VCALL(sub_48c290, 0x48c290u, 0x4950e8u, 0, 0);
        /* 4950e8 test eax, eax */
        const uint32_t t23 = (eax & eax);
        /* 4950ea je 0x49519e */
        if (t23 == 0) {
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_49519e;
        }
        fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
        goto L_4950f0;
        L_494eff: COVX(0x494eff);
        /* 494eff mov eax, dword ptr [eax + 0x34] */
        eax = rd32((gp(g, eax) + 0x34));
        /* 494f02 test eax, eax */
        const uint32_t t24 = (eax & eax);
        /* 494f04 je 0x494f1c */
        if (t24 == 0) {
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_494f1c;
        }
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_494f06;
        L_4950d6: COVX(0x4950d6);
        /* 4950d6 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        goto L_4950dc;
        L_494eab: COVX(0x494eab);
        /* 494eab cmp dword ptr [esp + 0x68], 0x1 */
        const uint32_t t25 = rd32((gp(g, esp) + 0x68));
        const uint32_t t26 = 0x1u;
        /* 494eb0 jne 0x4950d6 */
        if (t25 != t26) {
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_4950d6;
        }
        fl_z = (uint32_t)t25 == (uint32_t)t26; fl_s = ((int32_t)(uint32_t)(t25 - t26) < 0);
        goto L_494eb6;
        L_49519e: COVX(0x49519e);
        /* 49519e mov edi, dword ptr [esp + 0x18] */
        edi = rd32((gp(g, esp) + 0x18));
        /* 4951a2 add edi, 0xc */
        const uint32_t t27 = (uint32_t)(edi + 0xcu);
        edi = t27;
        /* 4951a5 sub dword ptr [esp + 0x1c], 0x1 */
        const uint32_t t28 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) - 0x1u);
        const uint32_t t29 = rd32((gp(g, esp) + 0x1c));
        wr32((gp(g, esp) + 0x1c), t28);
        /* 4951aa mov dword ptr [esp + 0x18], edi */
        wr32((gp(g, esp) + 0x18), edi);
        /* 4951ae jne 0x494e80 */
        if (t28 != 0) {
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_494e80;
        }
        fl_z = t28 == 0; fl_s = ((int32_t)t28 < 0);
        goto L_4951b4;
        L_4950f0: COVX(0x4950f0);
        /* 4950f0 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 4950f4 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 4950f6 test eax, eax */
        const uint32_t t30 = (eax & eax);
        /* 4950f8 je 0x495117 */
        if (t30 == 0) {
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_495117;
        }
        fl_z = t30 == 0; fl_s = ((int32_t)t30 < 0);
        goto L_4950fa;
        L_494f1c: COVX(0x494f1c);
        /* 494f1c test ecx, 0x10000000 */
        const uint32_t t31 = (ecx & 0x10000000u);
        /* 494f22 je 0x49504a */
        if (t31 == 0) {
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_49504a;
        }
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_494f28;
        L_494f06: COVX(0x494f06);
        /* 494f06 mov edx, 0x100 */
        edx = 0x100u;
        /* 494f0b test word ptr [eax + 0x4], dx */
        const uint32_t t32 = (rd16z((gp(g, eax) + 0x4)) & (edx & 0xFFFFu));
        /* 494f0f je 0x49519e */
        if (t32 == 0) {
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_49519e;
        }
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_494f15;
        L_494eb6: COVX(0x494eb6);
        /* 494eb6 fld dword ptr [esp + 0x40] */
        const double t33 = (double)ldf((gp(g, esp) + 0x40));
        /* 494eba fld dword ptr [esp + 0x78] */
        const double t34 = (double)ldf((gp(g, esp) + 0x78));
        /* 494ebe fcom st(1) */
        const unsigned t35 = cmpcc(t34, t33);
        /* 494ec0 fnstsw ax */
        ax_sw = X86C_FNSTSW(t35, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 494ec2 fstp st(1) */
        /* 494ec4 test ah, 0x41 */
        /* 494ec7 jne 0x4950d4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t34; x[0] = n0_; }
        goto L_4950d4;
        }
        { const double n0_ = t34; x[0] = n0_; }
        goto L_494ecd;
        L_494e80: COVX(0x494e80);
        /* 494e80 mov edx, dword ptr [esp + 0x90] */
        edx = rd32((gp(g, esp) + 0x90));
        goto L_494e87;
        L_495117: COVX(0x495117);
        /* 495117 fld dword ptr [esp + 0x40] */
        const double t36 = (double)ldf((gp(g, esp) + 0x40));
        /* 49511b mov edx, 0x1 */
        edx = 0x1u;
        /* 495120 cmp dword ptr [esp + 0x68], edx */
        const uint32_t t37 = rd32((gp(g, esp) + 0x68));
        const uint32_t t38 = edx;
        /* 495124 jne 0x49515f */
        if (t37 != t38) {
        { const double n0_ = t36; x[0] = n0_; }
        fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
        goto L_49515f;
        }
        { const double n0_ = t36; x[0] = n0_; }
        fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
        goto L_495126;
        L_4950fa: COVX(0x4950fa);
        /* 4950fa mov eax, dword ptr [eax + 0x3c] */
        eax = rd32((gp(g, eax) + 0x3c));
        /* 4950fd test eax, eax */
        const uint32_t t39 = (eax & eax);
        /* 4950ff je 0x495117 */
        if (t39 == 0) {
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_495117;
        }
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_495101;
        L_49504a: COVX(0x49504a);
        /* 49504a fld dword ptr [ebp + 0x8] */
        const double t40 = (double)ldf((gp(g, ebp) + 0x8));
        /* 49504d fsub dword ptr [edx] */
        const double t41 = R(t40 - (double)ldf(gp(g, edx)));
        /* 49504f fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t41);
        /* 495053 fld dword ptr [0x8af004] */
        const double t42 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 495059 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t42);
        /* 49505d fld dword ptr [ebp + 0x10] */
        const double t43 = (double)ldf((gp(g, ebp) + 0x10));
        /* 495060 fsub dword ptr [edx + 0x8] */
        const double t44 = R(t43 - (double)ldf((gp(g, edx) + 0x8)));
        { const double n0_ = t44; x[0] = n0_; }
        goto L_495063;
        L_494f28: COVX(0x494f28);
        /* 494f28 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 494f2b cmp eax, dword ptr [0x2670588] */
        const uint32_t t45 = eax;
        const uint32_t t46 = rd32(g + (uint32_t)(0x2670588u));
        /* 494f31 ja 0x494f44 */
        if (t45 > t46) {
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_494f44;
        }
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_494f33;
        L_494f15: COVX(0x494f15);
        /* 494f15 mov edx, dword ptr [esp + 0x90] */
        edx = rd32((gp(g, esp) + 0x90));
        goto L_494f1c;
        L_4950d4: COVX(0x4950d4);
        /* 4950d4 fstp st(0) */
        goto L_4950d6;
        L_494ecd: COVX(0x494ecd);
        /* 494ecd cmp word ptr [0x1934b70], 0x22 */
        const uint32_t t47 = rd16z(g + (uint32_t)(0x1934b70u));
        const uint32_t t48 = 0x22u;
        /* 494ed5 jne 0x494ee7 */
        if ((uint16_t)t47 != (uint16_t)t48) {
        fl_z = (uint16_t)t47 == (uint16_t)t48; fl_s = ((int16_t)(uint16_t)(t47 - t48) < 0);
        goto L_494ee7;
        }
        fl_z = (uint16_t)t47 == (uint16_t)t48; fl_s = ((int16_t)(uint16_t)(t47 - t48) < 0);
        goto L_494ed7;
        L_49515f: COVX(0x49515f);
        /* 49515f cmp dword ptr [esp + 0x48], edx */
        const uint32_t t49 = rd32((gp(g, esp) + 0x48));
        const uint32_t t50 = edx;
        /* 495163 jne 0x49519c */
        if (t49 != t50) {
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        goto L_49519c;
        }
        fl_z = (uint32_t)t49 == (uint32_t)t50; fl_s = ((int32_t)(uint32_t)(t49 - t50) < 0);
        goto L_495165;
        L_495126: COVX(0x495126);
        /* 495126 test dword ptr [ebx + 0x8], 0x2002 */
        const uint32_t t51 = (rd32((gp(g, ebx) + 0x8)) & 0x2002u);
        /* 49512d je 0x495139 */
        if (t51 == 0) {
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_495139;
        }
        fl_z = t51 == 0; fl_s = ((int32_t)t51 < 0);
        goto L_49512f;
        L_495101: COVX(0x495101);
        /* 495101 fld dword ptr [eax + 0x14] */
        const double t52 = (double)ldf((gp(g, eax) + 0x14));
        /* 495104 fadd dword ptr [esp + 0x78] */
        const double t53 = R(t52 + (double)ldf((gp(g, esp) + 0x78)));
        /* 495108 fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t53);
        /* 49510c fld dword ptr [eax + 0x14] */
        const double t54 = (double)ldf((gp(g, eax) + 0x14));
        /* 49510f fadd dword ptr [esp + 0x58] */
        const double t55 = R(t54 + (double)ldf((gp(g, esp) + 0x58)));
        /* 495113 fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t55);
        goto L_495117;
        L_495063: COVX(0x495063);
        /* 495063 lea eax, [esp + 0x24] */
        eax = (uint32_t)(esp + 0x24u);
        /* 495067 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)x[0]);
        /* 49506b call 0x77fc30 */
        VCALL(sub_77fc30, 0x77fc30u, 0x495070u, 0, 1);
        /* 495070 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 495074 fld dword ptr [ebp + 0x20] */
        const double t56 = (double)ldf((gp(g, ebp) + 0x20));
        /* 495077 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t56);
        /* 49507b fld dword ptr [esp + 0x14] */
        const double t57 = (double)ldf((gp(g, esp) + 0x14));
        /* 49507f fld dword ptr [ebp + 0x24] */
        const double t58 = (double)ldf((gp(g, ebp) + 0x24));
        /* 495082 fcompp  */
        const unsigned t59 = cmpcc(t58, t57);
        /* 495084 fnstsw ax */
        ax_sw = X86C_FNSTSW(t59, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 495086 test ah, 0x41 */
        /* 495089 jne 0x495092 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_495092;
        }
        goto L_49508b;
        L_494f44: COVX(0x494f44);
        /* 494f44 test esi, esi */
        const uint32_t t60 = (esi & esi);
        /* 494f46 je 0x494f5f */
        if (t60 == 0) {
        fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
        goto L_494f5f;
        }
        fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
        goto L_494f48;
        L_494f33: COVX(0x494f33);
        /* 494f33 mov ecx, 0xc */
        ecx = 0xcu;
        /* 494f38 mov edi, eax */
        edi = eax;
        /* 494f3a rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 494f3c mov esi, eax */
        esi = eax;
        /* 494f3e mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_494f44;
        L_494ee7: COVX(0x494ee7);
        /* 494ee7 fstp dword ptr [ebx + 0x10] */
        stf((gp(g, ebx) + 0x10), (float)x[0]);
        /* 494eea mov edx, dword ptr [edi - 0x8] */
        edx = rd32((gp(g, edi) - 0x8));
        /* 494eed mov dword ptr [ebx + 0x8], edx */
        wr32((gp(g, ebx) + 0x8), edx);
        /* 494ef0 jmp 0x4950d6 */
        goto L_4950d6;
        L_494ed7: COVX(0x494ed7);
        /* 494ed7 fld dword ptr [ebx + 0x10] */
        const double t61 = (double)ldf((gp(g, ebx) + 0x10));
        /* 494eda fcomp st(1) */
        const unsigned t62 = cmpcc(t61, x[0]);
        /* 494edc fnstsw ax */
        ax_sw = X86C_FNSTSW(t62, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 494ede test ah, 0x41 */
        /* 494ee1 jne 0x4950d4 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_4950d4;
        }
        goto L_494ee7;
        L_49519c: COVX(0x49519c);
        /* 49519c fstp st(0) */
        goto L_49519e;
        L_495165: COVX(0x495165);
        /* 495165 fld dword ptr [esp + 0x58] */
        const double t63 = (double)ldf((gp(g, esp) + 0x58));
        /* 495169 fcom st(1) */
        const unsigned t64 = cmpcc(t63, x[0]);
        /* 49516b fnstsw ax */
        ax_sw = X86C_FNSTSW(t64, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 49516d fstp st(1) */
        /* 49516f test ah, 0x41 */
        /* 495172 jp 0x49519c */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = t63; x[0] = n0_; }
        goto L_49519c;
        }
        { const double n0_ = t63; x[0] = n0_; }
        goto L_495174;
        L_495139: COVX(0x495139);
        /* 495139 fld dword ptr [esp + 0x78] */
        const double t65 = (double)ldf((gp(g, esp) + 0x78));
        /* 49513d fcom st(1) */
        const unsigned t66 = cmpcc(t65, x[0]);
        /* 49513f fnstsw ax */
        ax_sw = X86C_FNSTSW(t66, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 495141 test ah, 0x41 */
        /* 495144 jne 0x49515d */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t65; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_49515d;
        }
        { const double n0_ = t65; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_495146;
        L_49512f: COVX(0x49512f);
        /* 49512f cmp word ptr [0x1934b70], 0x22 */
        const uint32_t t67 = rd16z(g + (uint32_t)(0x1934b70u));
        const uint32_t t68 = 0x22u;
        /* 495137 jne 0x49515f */
        if ((uint16_t)t67 != (uint16_t)t68) {
        fl_z = (uint16_t)t67 == (uint16_t)t68; fl_s = ((int16_t)(uint16_t)(t67 - t68) < 0);
        goto L_49515f;
        }
        fl_z = (uint16_t)t67 == (uint16_t)t68; fl_s = ((int16_t)(uint16_t)(t67 - t68) < 0);
        goto L_495139;
        L_495092: COVX(0x495092);
        /* 495092 fld dword ptr [esp + 0x14] */
        const double t69 = (double)ldf((gp(g, esp) + 0x14));
        /* 495096 fld dword ptr [ebp + 0x28] */
        const double t70 = (double)ldf((gp(g, ebp) + 0x28));
        /* 495099 fcompp  */
        const unsigned t71 = cmpcc(t70, t69);
        /* 49509b fnstsw ax */
        ax_sw = X86C_FNSTSW(t71, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 49509d test ah, 0x41 */
        /* 4950a0 jne 0x4950a9 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_4950a9;
        }
        goto L_4950a2;
        L_49508b: COVX(0x49508b);
        /* 49508b fld dword ptr [ebp + 0x24] */
        const double t72 = (double)ldf((gp(g, ebp) + 0x24));
        /* 49508e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t72);
        goto L_495092;
        L_494f5f: COVX(0x494f5f);
        /* 494f5f test byte ptr [ebp], 0x20 */
        const uint32_t t73 = ((uint32_t)g[(uint32_t)(ebp)] & 0x20u);
        /* 494f63 je 0x494fa8 */
        if (t73 == 0) {
        fl_z = t73 == 0; fl_s = ((int8_t)t73 < 0);
        goto L_494fa8;
        }
        fl_z = t73 == 0; fl_s = ((int8_t)t73 < 0);
        goto L_494f65;
        L_494f48: COVX(0x494f48);
        /* 494f48 push 0x30 */
        const uint32_t t74 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t74);
        /* 494f4a push 0x0 */
        const uint32_t t75 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t75);
        /* 494f4c push esi */
        const uint32_t t76 = esi;
        esp -= 4; wr32(gp(g, esp), t76);
        /* 494f4d call 0x7acde0 */
        VCALL(sub_7acde0, 0x7acde0u, 0x494f52u, 0, 0);
        /* 494f52 fld1  */
        /* 494f54 fst dword ptr [esi] */
        stf(gp(g, esi), (float)1.0);
        /* 494f56 add esp, 0xc */
        const uint32_t t77 = (uint32_t)(esp + 0xcu);
        esp = t77;
        /* 494f59 fst dword ptr [esi + 0x14] */
        stf((gp(g, esi) + 0x14), (float)1.0);
        /* 494f5c fstp dword ptr [esi + 0x28] */
        stf((gp(g, esi) + 0x28), (float)1.0);
        fl_z = t77 == 0; fl_s = ((int32_t)t77 < 0);
        goto L_494f5f;
        L_495174: COVX(0x495174);
        /* 495174 fld dword ptr [ebx + 0x14] */
        const double t78 = (double)ldf((gp(g, ebx) + 0x14));
        /* 495177 fcomp st(1) */
        const unsigned t79 = cmpcc(t78, x[0]);
        /* 495179 fnstsw ax */
        ax_sw = X86C_FNSTSW(t79, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 49517b test ah, 0x5 */
        /* 49517e jp 0x49519c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_49519c;
        }
        goto L_495180;
        L_49515d: COVX(0x49515d);
        /* 49515d fstp st(0) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_49515f;
        L_495146: COVX(0x495146);
        /* 495146 fld dword ptr [ebx + 0x10] */
        const double t80 = (double)ldf((gp(g, ebx) + 0x10));
        /* 495149 fcomp st(1) */
        const unsigned t81 = cmpcc(t80, x[0]);
        /* 49514b fnstsw ax */
        ax_sw = X86C_FNSTSW(t81, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 49514d test ah, 0x41 */
        /* 495150 jne 0x49515d */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_49515d;
        }
        goto L_495152;
        L_4950a9: COVX(0x4950a9);
        /* 4950a9 fld dword ptr [esp + 0x20] */
        const double t82 = (double)ldf((gp(g, esp) + 0x20));
        /* 4950ad mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 4950b0 fld dword ptr [eax + 0x24] */
        const double t83 = (double)ldf((gp(g, eax) + 0x24));
        /* 4950b3 fmul dword ptr [esp + 0x14] */
        const double t84 = R(t83 * (double)ldf((gp(g, esp) + 0x14)));
        /* 4950b7 fadd qword ptr [0x905090] */
        const double t85 = R(t84 + ldd(g + (uint32_t)(0x905090u)));
        /* 4950bd fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t85);
        /* 4950c1 fld dword ptr [esp + 0x20] */
        const double t86 = (double)ldf((gp(g, esp) + 0x20));
        /* 4950c5 fcompp  */
        const unsigned t87 = cmpcc(t86, t82);
        /* 4950c7 fnstsw ax */
        ax_sw = X86C_FNSTSW(t87, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4950c9 test ah, 0x5 */
        /* 4950cc jnp 0x49519e */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_49519e;
        }
        goto L_4950d2;
        L_4950a2: COVX(0x4950a2);
        /* 4950a2 fld dword ptr [ebp + 0x28] */
        const double t88 = (double)ldf((gp(g, ebp) + 0x28));
        /* 4950a5 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t88);
        goto L_4950a9;
        L_494fa8: COVX(0x494fa8);
        /* 494fa8 mov eax, dword ptr [ebp + 0x1c] */
        eax = rd32((gp(g, ebp) + 0x1c));
        /* 494fab test eax, eax */
        const uint32_t t89 = (eax & eax);
        /* 494fad je 0x494fc1 */
        if (t89 == 0) {
        fl_z = t89 == 0; fl_s = ((int32_t)t89 < 0);
        goto L_494fc1;
        }
        fl_z = t89 == 0; fl_s = ((int32_t)t89 < 0);
        goto L_494faf;
        L_494f65: COVX(0x494f65);
        /* 494f65 mov eax, dword ptr [ebp + 0x18] */
        eax = rd32((gp(g, ebp) + 0x18));
        /* 494f68 test eax, eax */
        const uint32_t t90 = (eax & eax);
        /* 494f6a je 0x494f7e */
        if (t90 == 0) {
        fl_z = t90 == 0; fl_s = ((int32_t)t90 < 0);
        goto L_494f7e;
        }
        fl_z = t90 == 0; fl_s = ((int32_t)t90 < 0);
        goto L_494f6c;
        L_495180: COVX(0x495180);
        /* 495180 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 495184 fstp dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)x[0]);
        /* 495187 mov eax, dword ptr [edx - 0x8] */
        eax = rd32((gp(g, edx) - 0x8));
        /* 49518a mov ecx, dword ptr [esp + 0x50] */
        ecx = rd32((gp(g, esp) + 0x50));
        /* 49518e mov edx, dword ptr [esp + 0x54] */
        edx = rd32((gp(g, esp) + 0x54));
        /* 495192 mov dword ptr [ebx + 0xc], eax */
        wr32((gp(g, ebx) + 0xc), eax);
        /* 495195 mov dword ptr [ebx], ecx */
        wr32(gp(g, ebx), ecx);
        /* 495197 mov dword ptr [ebx + 0x4], edx */
        wr32((gp(g, ebx) + 0x4), edx);
        /* 49519a jmp 0x49519e */
        goto L_49519e;
        L_495152: COVX(0x495152);
        /* 495152 fstp dword ptr [ebx + 0x10] */
        stf((gp(g, ebx) + 0x10), (float)x[0]);
        /* 495155 mov ecx, dword ptr [ecx - 0x8] */
        ecx = rd32((gp(g, ecx) - 0x8));
        /* 495158 mov dword ptr [ebx + 0x8], ecx */
        wr32((gp(g, ebx) + 0x8), ecx);
        /* 49515b jmp 0x49515f */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_49515f;
        L_4950d2: COVX(0x4950d2);
        /* 4950d2 jmp 0x4950dc */
        goto L_4950dc;
        L_494fc1: COVX(0x494fc1);
        /* 494fc1 mov eax, dword ptr [ebp + 0x18] */
        eax = rd32((gp(g, ebp) + 0x18));
        /* 494fc4 test eax, eax */
        const uint32_t t91 = (eax & eax);
        /* 494fc6 je 0x494fda */
        if (t91 == 0) {
        fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
        goto L_494fda;
        }
        fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
        goto L_494fc8;
        L_494faf: COVX(0x494faf);
        /* 494faf push eax */
        const uint32_t t92 = eax;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 494fb0 mov ebx, esi */
        ebx = esi;
        /* 494fb2 call 0x427680 */
        VCALL(sub_427680, 0x427680u, 0x494fb7u, 0, 0);
        /* 494fb7 mov ebx, dword ptr [esp + 0x98] */
        ebx = rd32((gp(g, esp) + 0x98));
        /* 494fbe add esp, 0x4 */
        const uint32_t t93 = (uint32_t)(esp + 0x4u);
        esp = t93;
        fl_z = t93 == 0; fl_s = ((int32_t)t93 < 0);
        goto L_494fc1;
        L_494f7e: COVX(0x494f7e);
        /* 494f7e mov eax, dword ptr [ebp + 0x14] */
        eax = rd32((gp(g, ebp) + 0x14));
        /* 494f81 test eax, eax */
        const uint32_t t94 = (eax & eax);
        /* 494f83 je 0x494f97 */
        if (t94 == 0) {
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_494f97;
        }
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_494f85;
        L_494f6c: COVX(0x494f6c);
        /* 494f6c push eax */
        const uint32_t t95 = eax;
        esp -= 4; wr32(gp(g, esp), t95);
        /* 494f6d mov ebx, esi */
        ebx = esi;
        /* 494f6f call 0x4275b0 */
        VCALL(sub_4275b0, 0x4275b0u, 0x494f74u, 0, 0);
        /* 494f74 mov ebx, dword ptr [esp + 0x98] */
        ebx = rd32((gp(g, esp) + 0x98));
        /* 494f7b add esp, 0x4 */
        const uint32_t t96 = (uint32_t)(esp + 0x4u);
        esp = t96;
        fl_z = t96 == 0; fl_s = ((int32_t)t96 < 0);
        goto L_494f7e;
        L_494fda: COVX(0x494fda);
        /* 494fda mov eax, dword ptr [ebp + 0x14] */
        eax = rd32((gp(g, ebp) + 0x14));
        /* 494fdd test eax, eax */
        const uint32_t t97 = (eax & eax);
        /* 494fdf je 0x494ff3 */
        if (t97 == 0) {
        fl_z = t97 == 0; fl_s = ((int32_t)t97 < 0);
        goto L_494ff3;
        }
        fl_z = t97 == 0; fl_s = ((int32_t)t97 < 0);
        goto L_494fe1;
        L_494fc8: COVX(0x494fc8);
        /* 494fc8 push eax */
        const uint32_t t98 = eax;
        esp -= 4; wr32(gp(g, esp), t98);
        /* 494fc9 mov ebx, esi */
        ebx = esi;
        /* 494fcb call 0x4275b0 */
        VCALL(sub_4275b0, 0x4275b0u, 0x494fd0u, 0, 0);
        /* 494fd0 mov ebx, dword ptr [esp + 0x98] */
        ebx = rd32((gp(g, esp) + 0x98));
        /* 494fd7 add esp, 0x4 */
        const uint32_t t99 = (uint32_t)(esp + 0x4u);
        esp = t99;
        fl_z = t99 == 0; fl_s = ((int32_t)t99 < 0);
        goto L_494fda;
        L_494f97: COVX(0x494f97);
        /* 494f97 mov eax, dword ptr [ebp + 0x1c] */
        eax = rd32((gp(g, ebp) + 0x1c));
        /* 494f9a test eax, eax */
        const uint32_t t100 = (eax & eax);
        /* 494f9c je 0x494ff3 */
        if (t100 == 0) {
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_494ff3;
        }
        fl_z = t100 == 0; fl_s = ((int32_t)t100 < 0);
        goto L_494f9e;
        L_494f85: COVX(0x494f85);
        /* 494f85 push eax */
        const uint32_t t101 = eax;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 494f86 mov ebx, esi */
        ebx = esi;
        /* 494f88 call 0x4274e0 */
        VCALL(sub_4274e0, 0x4274e0u, 0x494f8du, 0, 0);
        /* 494f8d mov ebx, dword ptr [esp + 0x98] */
        ebx = rd32((gp(g, esp) + 0x98));
        /* 494f94 add esp, 0x4 */
        const uint32_t t102 = (uint32_t)(esp + 0x4u);
        esp = t102;
        fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
        goto L_494f97;
        L_494ff3: COVX(0x494ff3);
        /* 494ff3 mov ecx, dword ptr [ebp + 0x4] */
        ecx = rd32((gp(g, ebp) + 0x4));
        /* 494ff6 push 0x0 */
        const uint32_t t103 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t103);
        /* 494ff8 add ecx, 0x18 */
        const uint32_t t104 = (uint32_t)(ecx + 0x18u);
        ecx = t104;
        /* 494ffb lea edx, [esp + 0x34] */
        edx = (uint32_t)(esp + 0x34u);
        /* 494fff mov eax, esi */
        eax = esi;
        /* 495001 call 0x426cc0 */
        VCALL(sub_426cc0, 0x426cc0u, 0x495006u, 0, 0);
        /* 495006 lea eax, [esi - 0x30] */
        eax = (uint32_t)(esi + 0xffffffd0u);
        /* 495009 add esp, 0x4 */
        const uint32_t t105 = (uint32_t)(esp + 0x4u);
        esp = t105;
        /* 49500c cmp eax, dword ptr [0x267053c] */
        const uint32_t t106 = eax;
        const uint32_t t107 = rd32(g + (uint32_t)(0x267053cu));
        /* 495012 jb 0x49501c */
        if (t106 < t107) {
        fl_z = (uint32_t)t106 == (uint32_t)t107; fl_s = ((int32_t)(uint32_t)(t106 - t107) < 0);
        goto L_49501c;
        }
        fl_z = (uint32_t)t106 == (uint32_t)t107; fl_s = ((int32_t)(uint32_t)(t106 - t107) < 0);
        goto L_495014;
        L_494fe1: COVX(0x494fe1);
        /* 494fe1 push eax */
        const uint32_t t108 = eax;
        esp -= 4; wr32(gp(g, esp), t108);
        /* 494fe2 mov ebx, esi */
        ebx = esi;
        /* 494fe4 call 0x4274e0 */
        VCALL(sub_4274e0, 0x4274e0u, 0x494fe9u, 0, 0);
        goto L_494fe9;
        L_494f9e: COVX(0x494f9e);
        /* 494f9e push eax */
        const uint32_t t109 = eax;
        esp -= 4; wr32(gp(g, esp), t109);
        /* 494f9f mov ebx, esi */
        ebx = esi;
        /* 494fa1 call 0x427680 */
        VCALL(sub_427680, 0x427680u, 0x494fa6u, 0, 0);
        /* 494fa6 jmp 0x494fe9 */
        goto L_494fe9;
        L_49501c: COVX(0x49501c);
        /* 49501c fld dword ptr [ebp + 0x8] */
        const double t110 = (double)ldf((gp(g, ebp) + 0x8));
        /* 49501f mov eax, dword ptr [esp + 0x90] */
        eax = rd32((gp(g, esp) + 0x90));
        /* 495026 fadd dword ptr [esp + 0x30] */
        const double t111 = R(t110 + (double)ldf((gp(g, esp) + 0x30)));
        /* 49502a mov edi, dword ptr [esp + 0x18] */
        edi = rd32((gp(g, esp) + 0x18));
        /* 49502e fsub dword ptr [eax] */
        const double t112 = R(t111 - (double)ldf(gp(g, eax)));
        /* 495030 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t112);
        /* 495034 fld dword ptr [0x8af004] */
        const double t113 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 49503a fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t113);
        /* 49503e fld dword ptr [ebp + 0x10] */
        const double t114 = (double)ldf((gp(g, ebp) + 0x10));
        /* 495041 fadd dword ptr [esp + 0x38] */
        const double t115 = R(t114 + (double)ldf((gp(g, esp) + 0x38)));
        /* 495045 fsub dword ptr [eax + 0x8] */
        const double t116 = R(t115 - (double)ldf((gp(g, eax) + 0x8)));
        /* 495048 jmp 0x495063 */
        { const double n0_ = t116; x[0] = n0_; }
        goto L_495063;
        L_495014: COVX(0x495014);
        /* 495014 mov esi, eax */
        esi = eax;
        /* 495016 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        goto L_49501c;
        L_494fe9: COVX(0x494fe9);
        /* 494fe9 mov ebx, dword ptr [esp + 0x98] */
        ebx = rd32((gp(g, esp) + 0x98));
        /* 494ff0 add esp, 0x4 */
        const uint32_t t117 = (uint32_t)(esp + 0x4u);
        esp = t117;
        fl_z = t117 == 0; fl_s = ((int32_t)t117 < 0);
        goto L_494ff3;
    
out:
    VX86C_EPILOGUE
}
#undef wr32
#undef wr16
#undef stf
#undef std_
static __attribute__((noinline)) void *vnh_494df0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x494DF0U; MARK(SELF);
    if (pc24(s)) vbody_494df0(s, g, SELF, 1); else vbody_494df0(s, g, SELF, 0);
    return memory;
}
void *sub_494df0(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_hunt;
    if (!m_ || !(sa2v_hunt_mask & 2)) return tsx_494df0(state, pc, memory);   /* key off: one load, a test, a tail branch */
    HU_ENT(1); HU_COUNT();
#if !defined(__arm__)
    if (m_ == 4) return hu_lock((u8 *)state, pc, (u8 *)memory, nh_494df0, tsx_494df0);
#endif
    if (m_ & 2) return hu_verify((u8 *)state, pc, (u8 *)memory, vnh_494df0, nh_494df0, hut_494df0);
    return nh_494df0(state, pc, memory);
}
/* guest 0x4951C0 (x86c) */
static inline __attribute__((always_inline)) void body_4951c0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_4951c0: COVX(0x4951c0);
        /* 4951c0 sub esp, 0x28 */
        const uint32_t t0 = (uint32_t)(esp - 0x28u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 4951c3 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 4951c4 push ebp */
        const uint32_t t3 = ebp;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 4951c5 mov ebp, dword ptr [esp + 0x34] */
        ebp = rd32((gp(g, esp) + 0x34));
        /* 4951c9 push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 4951ca mov ebx, 0x2002 */
        ebx = 0x2002u;
        /* 4951cf push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 4951d0 mov esi, eax */
        esi = eax;
        /* 4951d2 test dword ptr [ebp + 0x1a8], ebx */
        const uint32_t t6 = (rd32((gp(g, ebp) + 0x1a8)) & ebx);
        /* 4951d8 je 0x49521d */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_49521d;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_4951da;
        L_49521d: COVX(0x49521d);
        /* 49521d fld dword ptr [0x8ae758] */
        const double t7 = (double)ldf(g + (uint32_t)(0x8ae758u));
        /* 495223 sub esp, 0x10 */
        const uint32_t t8 = (uint32_t)(esp - 0x10u);
        const uint32_t t9 = esp;
        esp = t8;
        /* 495226 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t7);
        /* 49522a fld dword ptr [esi + 0x1c] */
        const double t10 = (double)ldf((gp(g, esi) + 0x1c));
        /* 49522d fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t10);
        /* 495231 fld dword ptr [esi + 0x18] */
        const double t11 = (double)ldf((gp(g, esi) + 0x18));
        /* 495234 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t11);
        /* 495238 fld dword ptr [esi + 0x14] */
        const double t12 = (double)ldf((gp(g, esi) + 0x14));
        /* 49523b fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t12);
        /* 49523e call 0x47cd60 */
        CALL(sub_47cd60, 0x47cd60u, 0x495243u, 0, 0);
        /* 495243 mov eax, dword ptr [esi + 0x14] */
        eax = rd32((gp(g, esi) + 0x14));
        /* 495246 mov ecx, dword ptr [esi + 0x18] */
        ecx = rd32((gp(g, esi) + 0x18));
        /* 495249 mov edx, dword ptr [esi + 0x1c] */
        edx = rd32((gp(g, esi) + 0x1c));
        /* 49524c mov dword ptr [esp + 0x24], eax */
        wr32((gp(g, esp) + 0x24), eax);
        /* 495250 lea eax, [ebp + 0x1a0] */
        eax = (uint32_t)(ebp + 0x1a0u);
        /* 495256 push eax */
        const uint32_t t13 = eax;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 495257 lea eax, [esp + 0x28] */
        eax = (uint32_t)(esp + 0x28u);
        /* 49525b push eax */
        const uint32_t t14 = eax;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 49525c mov dword ptr [esp + 0x30], ecx */
        wr32((gp(g, esp) + 0x30), ecx);
        /* 495260 mov dword ptr [esp + 0x34], edx */
        wr32((gp(g, esp) + 0x34), edx);
        /* 495264 call 0x494df0 */
        CALL(nh_494df0, 0x494df0u, 0x495269u, 0, 0);
        /* 495269 fld dword ptr [ebp + 0x130] */
        const double t15 = (double)ldf((gp(g, ebp) + 0x130));
        /* 49526f fld qword ptr [0x904f78] */
        const double t16 = ldd(g + (uint32_t)(0x904f78u));
        /* 495275 mov edx, dword ptr [esi + 0x8] */
        edx = rd32((gp(g, esi) + 0x8));
        /* 495278 mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 49527b fadd st(1), st */
        const double t17 = R(t15 + t16);
        /* 49527d fxch st(1) */
        /* 49527f mov dword ptr [esp + 0x44], edx */
        wr32((gp(g, esp) + 0x44), edx);
        /* 495283 lea ecx, [ebp + 0x1c4] */
        ecx = (uint32_t)(ebp + 0x1c4u);
        /* 495289 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t17);
        /* 49528d push 0x0 */
        const uint32_t t18 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 49528f lea edx, [esp + 0x4c] */
        edx = (uint32_t)(esp + 0x4cu);
        /* 495293 fadd dword ptr [ebp + 0x134] */
        const double t19 = R(t16 + (double)ldf((gp(g, ebp) + 0x134)));
        /* 495299 mov dword ptr [esp + 0x58], ecx */
        wr32((gp(g, esp) + 0x58), ecx);
        /* 49529d mov ecx, dword ptr [esi + 0x10] */
        ecx = rd32((gp(g, esi) + 0x10));
        /* 4952a0 push edx */
        const uint32_t t20 = edx;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 4952a1 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t19);
        /* 4952a5 mov dword ptr [esp + 0x50], eax */
        wr32((gp(g, esp) + 0x50), eax);
        /* 4952a9 fld dword ptr [0x8af004] */
        const double t21 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4952af push ebp */
        const uint32_t t22 = ebp;
        esp -= 4; wr32(gp(g, esp), t22);
        /* 4952b0 mov eax, esi */
        eax = esi;
        /* 4952b2 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t21);
        /* 4952b6 mov dword ptr [esp + 0x58], ecx */
        wr32((gp(g, esp) + 0x58), ecx);
        /* 4952ba call 0x45a870 */
        CALL(sub_45a870, 0x45a870u, 0x4952bfu, 0, 0);
        /* 4952bf mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4952c5 lea eax, [ebx + 0x30] */
        eax = (uint32_t)(ebx + 0x30u);
        /* 4952c8 add esp, 0x24 */
        const uint32_t t23 = (uint32_t)(esp + 0x24u);
        esp = t23;
        /* 4952cb cmp eax, dword ptr [0x2670588] */
        const uint32_t t24 = eax;
        const uint32_t t25 = rd32(g + (uint32_t)(0x2670588u));
        /* 4952d1 ja 0x4952e6 */
        if (t24 > t25) {
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_4952e6;
        }
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_4952d3;
        L_4951da: COVX(0x4951da);
        /* 4951da cmp dword ptr [0x1a5a2a8], 0x0 */
        const uint32_t t26 = rd32(g + (uint32_t)(0x1a5a2a8u));
        const uint32_t t27 = 0x0u;
        /* 4951e1 fld dword ptr [esi + 0x14] */
        const double t28 = (double)ldf((gp(g, esi) + 0x14));
        /* 4951e4 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t28);
        /* 4951e8 fld dword ptr [ebp + 0x1b0] */
        const double t29 = (double)ldf((gp(g, ebp) + 0x1b0));
        /* 4951ee fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t29);
        /* 4951f2 fld dword ptr [esi + 0x1c] */
        const double t30 = (double)ldf((gp(g, esi) + 0x1c));
        /* 4951f5 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t30);
        /* 4951f9 je 0x495208 */
        if (t26 == t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_495208;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_4951fb;
        L_4952e6: COVX(0x4952e6);
        /* 4952e6 test ebx, ebx */
        const uint32_t t31 = (ebx & ebx);
        /* 4952e8 je 0x495301 */
        if (t31 == 0) {
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_495301;
        }
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_4952ea;
        L_4952d3: COVX(0x4952d3);
        /* 4952d3 mov esi, ebx */
        esi = ebx;
        /* 4952d5 mov ecx, 0xc */
        ecx = 0xcu;
        /* 4952da mov edi, eax */
        edi = eax;
        /* 4952dc mov ebx, eax */
        ebx = eax;
        /* 4952de rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 4952e0 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_4952e6;
        L_495208: COVX(0x495208);
        /* 495208 test dword ptr [ebp + 0x1b8], ebx */
        const uint32_t t32 = (rd32((gp(g, ebp) + 0x1b8)) & ebx);
        /* 49520e jne 0x49521d */
        if (t32 != 0) {
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_49521d;
        }
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_495210;
        L_4951fb: COVX(0x4951fb);
        /* 4951fb movsx eax, byte ptr [ebp] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(ebp)];
        /* 4951ff lea edi, [esp + 0x2c] */
        edi = (uint32_t)(esp + 0x2cu);
        /* 495203 call 0x476cc0 */
        CALL(sub_476cc0, 0x476cc0u, 0x495208u, 0, 0);
        goto L_495208;
        L_495301: COVX(0x495301);
        /* 495301 mov eax, dword ptr [esp + 0x34] */
        eax = rd32((gp(g, esp) + 0x34));
        /* 495305 test eax, eax */
        const uint32_t t33 = (eax & eax);
        /* 495307 je 0x495312 */
        if (t33 == 0) {
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_495312;
        }
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_495309;
        L_4952ea: COVX(0x4952ea);
        /* 4952ea push 0x30 */
        const uint32_t t34 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t34);
        /* 4952ec push 0x0 */
        const uint32_t t35 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 4952ee push ebx */
        const uint32_t t36 = ebx;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 4952ef call 0x7acde0 */
        CALL(sub_7acde0, 0x7acde0u, 0x4952f4u, 0, 0);
        /* 4952f4 fld1  */
        /* 4952f6 fst dword ptr [ebx] */
        stf(gp(g, ebx), (float)1.0);
        /* 4952f8 add esp, 0xc */
        const uint32_t t37 = (uint32_t)(esp + 0xcu);
        esp = t37;
        /* 4952fb fst dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)1.0);
        /* 4952fe fstp dword ptr [ebx + 0x28] */
        stf((gp(g, ebx) + 0x28), (float)1.0);
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_495301;
        L_495210: COVX(0x495210);
        /* 495210 movsx ebx, byte ptr [ebp] */
        ebx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(ebp)];
        /* 495214 lea eax, [esp + 0x2c] */
        eax = (uint32_t)(esp + 0x2cu);
        /* 495218 call 0x476d80 */
        CALL(sub_476d80, 0x476d80u, 0x49521du, 0, 0);
        goto L_49521d;
        L_495312: COVX(0x495312);
        /* 495312 mov eax, dword ptr [esp + 0x2c] */
        eax = rd32((gp(g, esp) + 0x2c));
        /* 495316 test eax, eax */
        const uint32_t t38 = (eax & eax);
        /* 495318 je 0x495323 */
        if (t38 == 0) {
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_495323;
        }
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_49531a;
        L_495309: COVX(0x495309);
        /* 495309 push eax */
        const uint32_t t39 = eax;
        esp -= 4; wr32(gp(g, esp), t39);
        /* 49530a call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x49530fu, 0, 0);
        /* 49530f add esp, 0x4 */
        const uint32_t t40 = (uint32_t)(esp + 0x4u);
        esp = t40;
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_495312;
        L_495323: COVX(0x495323);
        /* 495323 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 495327 neg eax */
        const uint32_t t41 = (uint32_t)(0u - eax);
        eax = t41;
        /* 495329 je 0x495334 */
        if (t41 == 0) {
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_495334;
        }
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_49532b;
        L_49531a: COVX(0x49531a);
        /* 49531a push eax */
        const uint32_t t42 = eax;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 49531b call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x495320u, 0, 0);
        /* 495320 add esp, 0x4 */
        const uint32_t t43 = (uint32_t)(esp + 0x4u);
        esp = t43;
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_495323;
        L_495334: COVX(0x495334);
        /* 495334 lea edx, [esp + 0x20] */
        edx = (uint32_t)(esp + 0x20u);
        /* 495338 mov eax, edx */
        eax = edx;
        /* 49533a mov ecx, ebx */
        ecx = ebx;
        /* 49533c call 0x4273b0 */
        CALL(sub_4273b0, 0x4273b0u, 0x495341u, 0, 0);
        /* 495341 add ebx, -0x30 */
        const uint32_t t44 = (uint32_t)(ebx + 0xffffffd0u);
        ebx = t44;
        /* 495344 cmp ebx, dword ptr [0x267053c] */
        const uint32_t t45 = ebx;
        const uint32_t t46 = rd32(g + (uint32_t)(0x267053cu));
        /* 49534a jb 0x495352 */
        if (t45 < t46) {
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_495352;
        }
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_49534c;
        L_49532b: COVX(0x49532b);
        /* 49532b push eax */
        const uint32_t t47 = eax;
        esp -= 4; wr32(gp(g, esp), t47);
        /* 49532c call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x495331u, 0, 0);
        /* 495331 add esp, 0x4 */
        const uint32_t t48 = (uint32_t)(esp + 0x4u);
        esp = t48;
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_495334;
        L_495352: COVX(0x495352);
        /* 495352 fld dword ptr [esp + 0x14] */
        const double t49 = (double)ldf((gp(g, esp) + 0x14));
        /* 495356 mov eax, dword ptr [esp + 0x3c] */
        eax = rd32((gp(g, esp) + 0x3c));
        /* 49535a fadd dword ptr [esp + 0x20] */
        const double t50 = R(t49 + (double)ldf((gp(g, esp) + 0x20)));
        /* 49535e push eax */
        const uint32_t t51 = eax;
        esp -= 4; wr32(gp(g, esp), t51);
        /* 49535f lea ecx, [esp + 0x18] */
        ecx = (uint32_t)(esp + 0x18u);
        /* 495363 push ecx */
        const uint32_t t52 = ecx;
        esp -= 4; wr32(gp(g, esp), t52);
        /* 495364 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t50);
        /* 495368 fld dword ptr [esp + 0x20] */
        const double t53 = (double)ldf((gp(g, esp) + 0x20));
        /* 49536c fadd dword ptr [esp + 0x2c] */
        const double t54 = R(t53 + (double)ldf((gp(g, esp) + 0x2c)));
        /* 495370 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t54);
        /* 495374 fld dword ptr [esp + 0x24] */
        const double t55 = (double)ldf((gp(g, esp) + 0x24));
        /* 495378 fadd dword ptr [esp + 0x30] */
        const double t56 = R(t55 + (double)ldf((gp(g, esp) + 0x30)));
        /* 49537c fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t56);
        /* 495380 call 0x494df0 */
        CALL(nh_494df0, 0x494df0u, 0x495385u, 0, 0);
        /* 495385 add esp, 0x8 */
        const uint32_t t57 = (uint32_t)(esp + 0x8u);
        esp = t57;
        /* 495388 pop edi */
        const uint32_t t58 = rd32(gp(g, esp));
        esp += 4;
        edi = t58;
        /* 495389 pop esi */
        const uint32_t t59 = rd32(gp(g, esp));
        esp += 4;
        esi = t59;
        /* 49538a pop ebp */
        const uint32_t t60 = rd32(gp(g, esp));
        esp += 4;
        ebp = t60;
        /* 49538b pop ebx */
        const uint32_t t61 = rd32(gp(g, esp));
        esp += 4;
        ebx = t61;
        /* 49538c add esp, 0x28 */
        const uint32_t t62 = (uint32_t)(esp + 0x28u);
        esp = t62;
        /* 49538f ret  */
        esp += 4;
        goto out;
        L_49534c: COVX(0x49534c);
        /* 49534c mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_495352;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_4951c0_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_4951c0(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_4951c0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x4951C0U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_HUNT, body_4951c0(s, g, SELF, 2), body_4951c0(s, g, SELF, 1)); } else body_4951c0_pc53(s, g, SELF);
    return memory;
}
#define wr32(p, v) lwr32(g, (p), (v))
#define wr16(p, v) lwr16(g, (p), (v))
#define stf(p, v) lstf(g, (p), (v))
#define std_(p, v) lstd(g, (p), (v))
static __attribute__((noinline)) void vbody_4951c0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_4951c0: COVX(0x4951c0);
        /* 4951c0 sub esp, 0x28 */
        const uint32_t t0 = (uint32_t)(esp - 0x28u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 4951c3 push ebx */
        const uint32_t t2 = ebx;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 4951c4 push ebp */
        const uint32_t t3 = ebp;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 4951c5 mov ebp, dword ptr [esp + 0x34] */
        ebp = rd32((gp(g, esp) + 0x34));
        /* 4951c9 push esi */
        const uint32_t t4 = esi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 4951ca mov ebx, 0x2002 */
        ebx = 0x2002u;
        /* 4951cf push edi */
        const uint32_t t5 = edi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 4951d0 mov esi, eax */
        esi = eax;
        /* 4951d2 test dword ptr [ebp + 0x1a8], ebx */
        const uint32_t t6 = (rd32((gp(g, ebp) + 0x1a8)) & ebx);
        /* 4951d8 je 0x49521d */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_49521d;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_4951da;
        L_49521d: COVX(0x49521d);
        /* 49521d fld dword ptr [0x8ae758] */
        const double t7 = (double)ldf(g + (uint32_t)(0x8ae758u));
        /* 495223 sub esp, 0x10 */
        const uint32_t t8 = (uint32_t)(esp - 0x10u);
        const uint32_t t9 = esp;
        esp = t8;
        /* 495226 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t7);
        /* 49522a fld dword ptr [esi + 0x1c] */
        const double t10 = (double)ldf((gp(g, esi) + 0x1c));
        /* 49522d fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t10);
        /* 495231 fld dword ptr [esi + 0x18] */
        const double t11 = (double)ldf((gp(g, esi) + 0x18));
        /* 495234 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t11);
        /* 495238 fld dword ptr [esi + 0x14] */
        const double t12 = (double)ldf((gp(g, esi) + 0x14));
        /* 49523b fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t12);
        /* 49523e call 0x47cd60 */
        VCALL(sub_47cd60, 0x47cd60u, 0x495243u, 0, 0);
        /* 495243 mov eax, dword ptr [esi + 0x14] */
        eax = rd32((gp(g, esi) + 0x14));
        /* 495246 mov ecx, dword ptr [esi + 0x18] */
        ecx = rd32((gp(g, esi) + 0x18));
        /* 495249 mov edx, dword ptr [esi + 0x1c] */
        edx = rd32((gp(g, esi) + 0x1c));
        /* 49524c mov dword ptr [esp + 0x24], eax */
        wr32((gp(g, esp) + 0x24), eax);
        /* 495250 lea eax, [ebp + 0x1a0] */
        eax = (uint32_t)(ebp + 0x1a0u);
        /* 495256 push eax */
        const uint32_t t13 = eax;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 495257 lea eax, [esp + 0x28] */
        eax = (uint32_t)(esp + 0x28u);
        /* 49525b push eax */
        const uint32_t t14 = eax;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 49525c mov dword ptr [esp + 0x30], ecx */
        wr32((gp(g, esp) + 0x30), ecx);
        /* 495260 mov dword ptr [esp + 0x34], edx */
        wr32((gp(g, esp) + 0x34), edx);
        /* 495264 call 0x494df0 */
        VCALLN(vnh_494df0, 0x494df0u, 0x495269u, 0, 0);
        /* 495269 fld dword ptr [ebp + 0x130] */
        const double t15 = (double)ldf((gp(g, ebp) + 0x130));
        /* 49526f fld qword ptr [0x904f78] */
        const double t16 = ldd(g + (uint32_t)(0x904f78u));
        /* 495275 mov edx, dword ptr [esi + 0x8] */
        edx = rd32((gp(g, esi) + 0x8));
        /* 495278 mov eax, dword ptr [esi + 0xc] */
        eax = rd32((gp(g, esi) + 0xc));
        /* 49527b fadd st(1), st */
        const double t17 = R(t15 + t16);
        /* 49527d fxch st(1) */
        /* 49527f mov dword ptr [esp + 0x44], edx */
        wr32((gp(g, esp) + 0x44), edx);
        /* 495283 lea ecx, [ebp + 0x1c4] */
        ecx = (uint32_t)(ebp + 0x1c4u);
        /* 495289 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t17);
        /* 49528d push 0x0 */
        const uint32_t t18 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 49528f lea edx, [esp + 0x4c] */
        edx = (uint32_t)(esp + 0x4cu);
        /* 495293 fadd dword ptr [ebp + 0x134] */
        const double t19 = R(t16 + (double)ldf((gp(g, ebp) + 0x134)));
        /* 495299 mov dword ptr [esp + 0x58], ecx */
        wr32((gp(g, esp) + 0x58), ecx);
        /* 49529d mov ecx, dword ptr [esi + 0x10] */
        ecx = rd32((gp(g, esi) + 0x10));
        /* 4952a0 push edx */
        const uint32_t t20 = edx;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 4952a1 fstp dword ptr [esp + 0x44] */
        stf((gp(g, esp) + 0x44), (float)t19);
        /* 4952a5 mov dword ptr [esp + 0x50], eax */
        wr32((gp(g, esp) + 0x50), eax);
        /* 4952a9 fld dword ptr [0x8af004] */
        const double t21 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4952af push ebp */
        const uint32_t t22 = ebp;
        esp -= 4; wr32(gp(g, esp), t22);
        /* 4952b0 mov eax, esi */
        eax = esi;
        /* 4952b2 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t21);
        /* 4952b6 mov dword ptr [esp + 0x58], ecx */
        wr32((gp(g, esp) + 0x58), ecx);
        /* 4952ba call 0x45a870 */
        VCALL(sub_45a870, 0x45a870u, 0x4952bfu, 0, 0);
        /* 4952bf mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4952c5 lea eax, [ebx + 0x30] */
        eax = (uint32_t)(ebx + 0x30u);
        /* 4952c8 add esp, 0x24 */
        const uint32_t t23 = (uint32_t)(esp + 0x24u);
        esp = t23;
        /* 4952cb cmp eax, dword ptr [0x2670588] */
        const uint32_t t24 = eax;
        const uint32_t t25 = rd32(g + (uint32_t)(0x2670588u));
        /* 4952d1 ja 0x4952e6 */
        if (t24 > t25) {
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_4952e6;
        }
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_4952d3;
        L_4951da: COVX(0x4951da);
        /* 4951da cmp dword ptr [0x1a5a2a8], 0x0 */
        const uint32_t t26 = rd32(g + (uint32_t)(0x1a5a2a8u));
        const uint32_t t27 = 0x0u;
        /* 4951e1 fld dword ptr [esi + 0x14] */
        const double t28 = (double)ldf((gp(g, esi) + 0x14));
        /* 4951e4 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t28);
        /* 4951e8 fld dword ptr [ebp + 0x1b0] */
        const double t29 = (double)ldf((gp(g, ebp) + 0x1b0));
        /* 4951ee fstp dword ptr [esp + 0x30] */
        stf((gp(g, esp) + 0x30), (float)t29);
        /* 4951f2 fld dword ptr [esi + 0x1c] */
        const double t30 = (double)ldf((gp(g, esi) + 0x1c));
        /* 4951f5 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t30);
        /* 4951f9 je 0x495208 */
        if (t26 == t27) {
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_495208;
        }
        fl_z = (uint32_t)t26 == (uint32_t)t27; fl_s = ((int32_t)(uint32_t)(t26 - t27) < 0);
        goto L_4951fb;
        L_4952e6: COVX(0x4952e6);
        /* 4952e6 test ebx, ebx */
        const uint32_t t31 = (ebx & ebx);
        /* 4952e8 je 0x495301 */
        if (t31 == 0) {
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_495301;
        }
        fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
        goto L_4952ea;
        L_4952d3: COVX(0x4952d3);
        /* 4952d3 mov esi, ebx */
        esi = ebx;
        /* 4952d5 mov ecx, 0xc */
        ecx = 0xcu;
        /* 4952da mov edi, eax */
        edi = eax;
        /* 4952dc mov ebx, eax */
        ebx = eax;
        /* 4952de rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 4952e0 mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_4952e6;
        L_495208: COVX(0x495208);
        /* 495208 test dword ptr [ebp + 0x1b8], ebx */
        const uint32_t t32 = (rd32((gp(g, ebp) + 0x1b8)) & ebx);
        /* 49520e jne 0x49521d */
        if (t32 != 0) {
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_49521d;
        }
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_495210;
        L_4951fb: COVX(0x4951fb);
        /* 4951fb movsx eax, byte ptr [ebp] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(ebp)];
        /* 4951ff lea edi, [esp + 0x2c] */
        edi = (uint32_t)(esp + 0x2cu);
        /* 495203 call 0x476cc0 */
        VCALL(sub_476cc0, 0x476cc0u, 0x495208u, 0, 0);
        goto L_495208;
        L_495301: COVX(0x495301);
        /* 495301 mov eax, dword ptr [esp + 0x34] */
        eax = rd32((gp(g, esp) + 0x34));
        /* 495305 test eax, eax */
        const uint32_t t33 = (eax & eax);
        /* 495307 je 0x495312 */
        if (t33 == 0) {
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_495312;
        }
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_495309;
        L_4952ea: COVX(0x4952ea);
        /* 4952ea push 0x30 */
        const uint32_t t34 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t34);
        /* 4952ec push 0x0 */
        const uint32_t t35 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 4952ee push ebx */
        const uint32_t t36 = ebx;
        esp -= 4; wr32(gp(g, esp), t36);
        /* 4952ef call 0x7acde0 */
        VCALL(sub_7acde0, 0x7acde0u, 0x4952f4u, 0, 0);
        /* 4952f4 fld1  */
        /* 4952f6 fst dword ptr [ebx] */
        stf(gp(g, ebx), (float)1.0);
        /* 4952f8 add esp, 0xc */
        const uint32_t t37 = (uint32_t)(esp + 0xcu);
        esp = t37;
        /* 4952fb fst dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)1.0);
        /* 4952fe fstp dword ptr [ebx + 0x28] */
        stf((gp(g, ebx) + 0x28), (float)1.0);
        fl_z = t37 == 0; fl_s = ((int32_t)t37 < 0);
        goto L_495301;
        L_495210: COVX(0x495210);
        /* 495210 movsx ebx, byte ptr [ebp] */
        ebx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(ebp)];
        /* 495214 lea eax, [esp + 0x2c] */
        eax = (uint32_t)(esp + 0x2cu);
        /* 495218 call 0x476d80 */
        VCALL(sub_476d80, 0x476d80u, 0x49521du, 0, 0);
        goto L_49521d;
        L_495312: COVX(0x495312);
        /* 495312 mov eax, dword ptr [esp + 0x2c] */
        eax = rd32((gp(g, esp) + 0x2c));
        /* 495316 test eax, eax */
        const uint32_t t38 = (eax & eax);
        /* 495318 je 0x495323 */
        if (t38 == 0) {
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_495323;
        }
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_49531a;
        L_495309: COVX(0x495309);
        /* 495309 push eax */
        const uint32_t t39 = eax;
        esp -= 4; wr32(gp(g, esp), t39);
        /* 49530a call 0x427680 */
        VCALL(sub_427680, 0x427680u, 0x49530fu, 0, 0);
        /* 49530f add esp, 0x4 */
        const uint32_t t40 = (uint32_t)(esp + 0x4u);
        esp = t40;
        fl_z = t40 == 0; fl_s = ((int32_t)t40 < 0);
        goto L_495312;
        L_495323: COVX(0x495323);
        /* 495323 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 495327 neg eax */
        const uint32_t t41 = (uint32_t)(0u - eax);
        eax = t41;
        /* 495329 je 0x495334 */
        if (t41 == 0) {
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_495334;
        }
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_49532b;
        L_49531a: COVX(0x49531a);
        /* 49531a push eax */
        const uint32_t t42 = eax;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 49531b call 0x4274e0 */
        VCALL(sub_4274e0, 0x4274e0u, 0x495320u, 0, 0);
        /* 495320 add esp, 0x4 */
        const uint32_t t43 = (uint32_t)(esp + 0x4u);
        esp = t43;
        fl_z = t43 == 0; fl_s = ((int32_t)t43 < 0);
        goto L_495323;
        L_495334: COVX(0x495334);
        /* 495334 lea edx, [esp + 0x20] */
        edx = (uint32_t)(esp + 0x20u);
        /* 495338 mov eax, edx */
        eax = edx;
        /* 49533a mov ecx, ebx */
        ecx = ebx;
        /* 49533c call 0x4273b0 */
        VCALL(sub_4273b0, 0x4273b0u, 0x495341u, 0, 0);
        /* 495341 add ebx, -0x30 */
        const uint32_t t44 = (uint32_t)(ebx + 0xffffffd0u);
        ebx = t44;
        /* 495344 cmp ebx, dword ptr [0x267053c] */
        const uint32_t t45 = ebx;
        const uint32_t t46 = rd32(g + (uint32_t)(0x267053cu));
        /* 49534a jb 0x495352 */
        if (t45 < t46) {
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_495352;
        }
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_49534c;
        L_49532b: COVX(0x49532b);
        /* 49532b push eax */
        const uint32_t t47 = eax;
        esp -= 4; wr32(gp(g, esp), t47);
        /* 49532c call 0x4275b0 */
        VCALL(sub_4275b0, 0x4275b0u, 0x495331u, 0, 0);
        /* 495331 add esp, 0x4 */
        const uint32_t t48 = (uint32_t)(esp + 0x4u);
        esp = t48;
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_495334;
        L_495352: COVX(0x495352);
        /* 495352 fld dword ptr [esp + 0x14] */
        const double t49 = (double)ldf((gp(g, esp) + 0x14));
        /* 495356 mov eax, dword ptr [esp + 0x3c] */
        eax = rd32((gp(g, esp) + 0x3c));
        /* 49535a fadd dword ptr [esp + 0x20] */
        const double t50 = R(t49 + (double)ldf((gp(g, esp) + 0x20)));
        /* 49535e push eax */
        const uint32_t t51 = eax;
        esp -= 4; wr32(gp(g, esp), t51);
        /* 49535f lea ecx, [esp + 0x18] */
        ecx = (uint32_t)(esp + 0x18u);
        /* 495363 push ecx */
        const uint32_t t52 = ecx;
        esp -= 4; wr32(gp(g, esp), t52);
        /* 495364 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t50);
        /* 495368 fld dword ptr [esp + 0x20] */
        const double t53 = (double)ldf((gp(g, esp) + 0x20));
        /* 49536c fadd dword ptr [esp + 0x2c] */
        const double t54 = R(t53 + (double)ldf((gp(g, esp) + 0x2c)));
        /* 495370 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t54);
        /* 495374 fld dword ptr [esp + 0x24] */
        const double t55 = (double)ldf((gp(g, esp) + 0x24));
        /* 495378 fadd dword ptr [esp + 0x30] */
        const double t56 = R(t55 + (double)ldf((gp(g, esp) + 0x30)));
        /* 49537c fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t56);
        /* 495380 call 0x494df0 */
        VCALLN(vnh_494df0, 0x494df0u, 0x495385u, 0, 0);
        /* 495385 add esp, 0x8 */
        const uint32_t t57 = (uint32_t)(esp + 0x8u);
        esp = t57;
        /* 495388 pop edi */
        const uint32_t t58 = rd32(gp(g, esp));
        esp += 4;
        edi = t58;
        /* 495389 pop esi */
        const uint32_t t59 = rd32(gp(g, esp));
        esp += 4;
        esi = t59;
        /* 49538a pop ebp */
        const uint32_t t60 = rd32(gp(g, esp));
        esp += 4;
        ebp = t60;
        /* 49538b pop ebx */
        const uint32_t t61 = rd32(gp(g, esp));
        esp += 4;
        ebx = t61;
        /* 49538c add esp, 0x28 */
        const uint32_t t62 = (uint32_t)(esp + 0x28u);
        esp = t62;
        /* 49538f ret  */
        esp += 4;
        goto out;
        L_49534c: COVX(0x49534c);
        /* 49534c mov dword ptr [0x1a557fc], ebx */
        wr32(g + (uint32_t)(0x1a557fcu), ebx);
        goto L_495352;
    
out:
    VX86C_EPILOGUE
}
#undef wr32
#undef wr16
#undef stf
#undef std_
static __attribute__((noinline)) void *vnh_4951c0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x4951C0U; MARK(SELF);
    if (pc24(s)) vbody_4951c0(s, g, SELF, 1); else vbody_4951c0(s, g, SELF, 0);
    return memory;
}
void *sub_4951c0(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_hunt;
    if (!m_ || !(sa2v_hunt_mask & 1)) return tsx_4951c0(state, pc, memory);   /* key off: one load, a test, a tail branch */
    HU_ENT(0); HU_COUNT();
#if !defined(__arm__)
    if (m_ == 4) return hu_lock((u8 *)state, pc, (u8 *)memory, nh_4951c0, tsx_4951c0);
#endif
    if (m_ & 2) return hu_verify((u8 *)state, pc, (u8 *)memory, vnh_4951c0, nh_4951c0, hut_4951c0);
    return nh_4951c0(state, pc, memory);
}
/* guest 0x461F10 (x86c) */
static inline __attribute__((always_inline)) void body_461f10(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_461f10: COVX(0x461f10);
        /* 461f10 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 461f11 mov ebp, esp */
        ebp = esp;
        /* 461f13 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 461f16 sub esp, 0x3f4 */
        const uint32_t t2 = (uint32_t)(esp - 0x3f4u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 461f1c xor eax, eax */
        eax = 0u;
        /* 461f1e push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 461f1f push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 461f20 mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        /* 461f23 mov ebx, dword ptr [esi + 0x90] */
        ebx = rd32((gp(g, esi) + 0x90));
        /* 461f29 mov dword ptr [esp + 0x24], eax */
        wr32((gp(g, esp) + 0x24), eax);
        /* 461f2d mov dword ptr [0x1a5a244], eax */
        wr32(g + (uint32_t)(0x1a5a244u), eax);
        /* 461f32 mov dword ptr [0x1a5a248], eax */
        wr32(g + (uint32_t)(0x1a5a248u), eax);
        /* 461f37 movsx eax, word ptr [esi + 0x1c] */
        eax = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, esi) + 0x1c));
        /* 461f3b mov dword ptr [esp + 0x6c], eax */
        wr32((gp(g, esp) + 0x6c), eax);
        /* 461f3f mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 461f42 mov cx, word ptr [eax + 0x4] */
        ecx = (ecx & 0xFFFF0000u) | ((rd16z((gp(g, eax) + 0x4))) & 0xFFFFu);
        /* 461f46 mov word ptr [esi + 0x1c], cx */
        wr16((gp(g, esi) + 0x1c), (ecx & 0xFFFFu));
        /* 461f4a and word ptr [eax + 0x4], -0x2 */
        const uint32_t t6 = (uint32_t)(int32_t)(int16_t)(rd16z((gp(g, eax) + 0x4)) & 0xfffffffeu);
        wr16((gp(g, eax) + 0x4), t6);
        /* 461f4f lea ecx, [ebx + 0x1c] */
        ecx = (uint32_t)(ebx + 0x1cu);
        /* 461f52 fld dword ptr [0x8af004] */
        const double t7 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 461f58 push edi */
        const uint32_t t8 = edi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 461f59 fst dword ptr [ebx + 0x24] */
        stf((gp(g, ebx) + 0x24), (float)t7);
        /* 461f5c mov dword ptr [esp + 0x24], ebx */
        wr32((gp(g, esp) + 0x24), ebx);
        /* 461f60 fst dword ptr [ecx] */
        stf(gp(g, ecx), (float)t7);
        /* 461f62 mov dword ptr [esp + 0x44], ecx */
        wr32((gp(g, esp) + 0x44), ecx);
        /* 461f66 fld1  */
        /* 461f68 fstp dword ptr [ebx + 0x20] */
        stf((gp(g, ebx) + 0x20), (float)1.0);
        /* 461f6b mov edx, dword ptr [eax + 0x8] */
        edx = rd32((gp(g, eax) + 0x8));
        /* 461f6e mov dword ptr [ebx + 0x34], edx */
        wr32((gp(g, ebx) + 0x34), edx);
        /* 461f71 mov eax, dword ptr [eax + 0x10] */
        eax = rd32((gp(g, eax) + 0x10));
        /* 461f74 fst dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t7);
        /* 461f78 mov dword ptr [ebx + 0x38], eax */
        wr32((gp(g, ebx) + 0x38), eax);
        /* 461f7b test dword ptr [esi + 0x8c], 0x100 */
        const uint32_t t9 = (rd32((gp(g, esi) + 0x8c)) & 0x100u);
        /* 461f85 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t7);
        /* 461f89 fld dword ptr [esi + 0x134] */
        const double t10 = (double)ldf((gp(g, esi) + 0x134));
        /* 461f8f mov edx, dword ptr [esp + 0x4c] */
        edx = rd32((gp(g, esp) + 0x4c));
        /* 461f93 fmul qword ptr [0x904e98] */
        const double t11 = R(t10 * ldd(g + (uint32_t)(0x904e98u)));
        /* 461f99 mov dword ptr [esp + 0x58], edx */
        wr32((gp(g, esp) + 0x58), edx);
        /* 461f9d mov edx, dword ptr [esp + 0x54] */
        edx = rd32((gp(g, esp) + 0x54));
        /* 461fa1 mov dword ptr [esp + 0x60], edx */
        wr32((gp(g, esp) + 0x60), edx);
        /* 461fa5 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t11);
        /* 461fa9 mov eax, dword ptr [esp + 0x50] */
        eax = rd32((gp(g, esp) + 0x50));
        /* 461fad mov dword ptr [esp + 0x5c], eax */
        wr32((gp(g, esp) + 0x5c), eax);
        /* 461fb1 je 0x462003 */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_462003;
        }
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_461fb3;
        L_462003: COVX(0x462003);
        /* 462003 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 462006 mov esi, ecx */
        esi = ecx;
        /* 462008 call 0x468e70 */
        CALL(sub_468e70, 0x468e70u, 0x46200du, 0, 0);
        /* 46200d lea esi, [esp + 0x4c] */
        esi = (uint32_t)(esp + 0x4cu);
        /* 462011 call 0x468e70 */
        CALL(sub_468e70, 0x468e70u, 0x462016u, 0, 0);
        /* 462016 mov ecx, dword ptr [ebp + 0xc] */
        ecx = rd32((gp(g, ebp) + 0xc));
        /* 462019 push ecx */
        const uint32_t t12 = ecx;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 46201a mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 46201d lea edi, [esp + 0x5c] */
        edi = (uint32_t)(esp + 0x5cu);
        /* 462021 mov eax, ebx */
        eax = ebx;
        /* 462023 call 0x464680 */
        CALL(sub_464680, 0x464680u, 0x462028u, 0, 0);
        /* 462028 mov esi, edi */
        esi = edi;
        /* 46202a mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 46202d add esp, 0x4 */
        const uint32_t t13 = (uint32_t)(esp + 0x4u);
        esp = t13;
        /* 462030 call 0x468e70 */
        CALL(sub_468e70, 0x468e70u, 0x462035u, 0, 0);
        /* 462035 mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_462038;
        L_461fb3: COVX(0x461fb3);
        /* 461fb3 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 461fb6 mov edx, dword ptr [eax + 0xc] */
        edx = rd32((gp(g, eax) + 0xc));
        /* 461fb9 push edx */
        const uint32_t t14 = edx;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 461fba lea edi, [esi + 0x7c] */
        edi = (uint32_t)(esi + 0x7cu);
        /* 461fbd push ecx */
        const uint32_t t15 = ecx;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 461fbe mov eax, edi */
        eax = edi;
        /* 461fc0 call 0x468fa0 */
        CALL(sub_468fa0, 0x468fa0u, 0x461fc5u, 0, 0);
        /* 461fc5 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 461fc8 mov ecx, dword ptr [eax + 0xc] */
        ecx = rd32((gp(g, eax) + 0xc));
        /* 461fcb push ecx */
        const uint32_t t16 = ecx;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 461fcc lea edx, [esp + 0x58] */
        edx = (uint32_t)(esp + 0x58u);
        /* 461fd0 push edx */
        const uint32_t t17 = edx;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 461fd1 mov eax, edi */
        eax = edi;
        /* 461fd3 call 0x468fa0 */
        CALL(sub_468fa0, 0x468fa0u, 0x461fd8u, 0, 0);
        /* 461fd8 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 461fdb push eax */
        const uint32_t t18 = eax;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 461fdc lea edi, [esp + 0x6c] */
        edi = (uint32_t)(esp + 0x6cu);
        /* 461fe0 mov eax, ebx */
        eax = ebx;
        /* 461fe2 mov ecx, esi */
        ecx = esi;
        /* 461fe4 call 0x464680 */
        CALL(sub_464680, 0x464680u, 0x461fe9u, 0, 0);
        /* 461fe9 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 461fec mov edx, dword ptr [ecx + 0xc] */
        edx = rd32((gp(g, ecx) + 0xc));
        /* 461fef add esp, 0x14 */
        const uint32_t t19 = (uint32_t)(esp + 0x14u);
        esp = t19;
        /* 461ff2 push edx */
        const uint32_t t20 = edx;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 461ff3 mov eax, edi */
        eax = edi;
        /* 461ff5 push eax */
        const uint32_t t21 = eax;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 461ff6 lea eax, [esi + 0x7c] */
        eax = (uint32_t)(esi + 0x7cu);
        /* 461ff9 call 0x468fa0 */
        CALL(sub_468fa0, 0x468fa0u, 0x461ffeu, 0, 0);
        /* 461ffe add esp, 0x8 */
        const uint32_t t22 = (uint32_t)(esp + 0x8u);
        esp = t22;
        /* 462001 jmp 0x462038 */
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_462038;
        L_462038: COVX(0x462038);
        /* 462038 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 46203b fld dword ptr [eax + 0x14] */
        const double t23 = (double)ldf((gp(g, eax) + 0x14));
        /* 46203e lea ecx, [eax + 0x14] */
        ecx = (uint32_t)(eax + 0x14u);
        /* 462041 fadd dword ptr [esp + 0x58] */
        const double t24 = R(t23 + (double)ldf((gp(g, esp) + 0x58)));
        /* 462045 lea edx, [ebx + 0x4] */
        edx = (uint32_t)(ebx + 0x4u);
        /* 462048 mov dword ptr [esp + 0x68], edx */
        wr32((gp(g, esp) + 0x68), edx);
        /* 46204c push ebx */
        const uint32_t t25 = ebx;
        esp -= 4; wr32(gp(g, esp), t25);
        /* 46204d fstp dword ptr [edx] */
        stf(gp(g, edx), (float)t24);
        /* 46204f mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 462052 fld dword ptr [esp + 0x60] */
        const double t26 = (double)ldf((gp(g, esp) + 0x60));
        /* 462056 mov dword ptr [esp + 0x34], ecx */
        wr32((gp(g, esp) + 0x34), ecx);
        /* 46205a fadd dword ptr [eax + 0x18] */
        const double t27 = R(t26 + (double)ldf((gp(g, eax) + 0x18)));
        /* 46205d fstp dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)t27);
        /* 462060 fld dword ptr [eax + 0x1c] */
        const double t28 = (double)ldf((gp(g, eax) + 0x1c));
        /* 462063 lea eax, [ebx + 0x10] */
        eax = (uint32_t)(ebx + 0x10u);
        /* 462066 fadd dword ptr [esp + 0x64] */
        const double t29 = R(t28 + (double)ldf((gp(g, esp) + 0x64)));
        /* 46206a mov dword ptr [esp + 0x70], eax */
        wr32((gp(g, esp) + 0x70), eax);
        /* 46206e fstp dword ptr [ebx + 0xc] */
        stf((gp(g, ebx) + 0xc), (float)t29);
        /* 462071 fld dword ptr [esi + 0x134] */
        const double t30 = (double)ldf((gp(g, esi) + 0x134));
        /* 462077 fmul qword ptr [0x904e98] */
        const double t31 = R(t30 * ldd(g + (uint32_t)(0x904e98u)));
        /* 46207d fstp dword ptr [ebx] */
        stf(gp(g, ebx), (float)t31);
        /* 46207f mov edi, dword ptr [edx] */
        edi = rd32(gp(g, edx));
        /* 462081 mov dword ptr [eax], edi */
        wr32(gp(g, eax), edi);
        /* 462083 mov edi, dword ptr [edx + 0x4] */
        edi = rd32((gp(g, edx) + 0x4));
        /* 462086 mov dword ptr [eax + 0x4], edi */
        wr32((gp(g, eax) + 0x4), edi);
        /* 462089 mov edx, dword ptr [edx + 0x8] */
        edx = rd32((gp(g, edx) + 0x8));
        /* 46208c mov dword ptr [eax + 0x8], edx */
        wr32((gp(g, eax) + 0x8), edx);
        /* 46208f fld dword ptr [esi + 0x4c] */
        const double t32 = (double)ldf((gp(g, esi) + 0x4c));
        /* 462092 fadd dword ptr [eax] */
        const double t33 = R(t32 + (double)ldf(gp(g, eax)));
        /* 462094 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t33);
        /* 462096 fld dword ptr [esi + 0x50] */
        const double t34 = (double)ldf((gp(g, esi) + 0x50));
        /* 462099 fadd dword ptr [eax + 0x4] */
        const double t35 = R(t34 + (double)ldf((gp(g, eax) + 0x4)));
        /* 46209c fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t35);
        /* 46209f fld dword ptr [esi + 0x54] */
        const double t36 = (double)ldf((gp(g, esi) + 0x54));
        /* 4620a2 fadd dword ptr [eax + 0x8] */
        const double t37 = R(t36 + (double)ldf((gp(g, eax) + 0x8)));
        /* 4620a5 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t37);
        /* 4620a8 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 4620aa mov edx, dword ptr [ecx + 0x4] */
        edx = rd32((gp(g, ecx) + 0x4));
        /* 4620ad mov dword ptr [esp + 0xc8], eax */
        wr32((gp(g, esp) + 0xc8), eax);
        /* 4620b4 mov eax, dword ptr [ecx + 0x8] */
        eax = rd32((gp(g, ecx) + 0x8));
        /* 4620b7 mov dword ptr [esp + 0xcc], edx */
        wr32((gp(g, esp) + 0xcc), edx);
        /* 4620be mov dword ptr [esp + 0xd0], eax */
        wr32((gp(g, esp) + 0xd0), eax);
        /* 4620c5 call 0x48baf0 */
        CALL(sub_48baf0, 0x48baf0u, 0x4620cau, 0, 0);
        /* 4620ca mov dx, word ptr [0x1de9484] */
        edx = (edx & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de9484u))) & 0xFFFFu);
        /* 4620d1 add esp, 0x4 */
        const uint32_t t38 = (uint32_t)(esp + 0x4u);
        esp = t38;
        /* 4620d4 test dx, dx */
        const uint32_t t39 = ((edx & 0xFFFFu) & (edx & 0xFFFFu));
        /* 4620d7 jne 0x462133 */
        if (t39 != 0) {
        fl_z = t39 == 0; fl_s = ((int16_t)t39 < 0);
        goto L_462133;
        }
        fl_z = t39 == 0; fl_s = ((int16_t)t39 < 0);
        goto L_4620d9;
        L_462133: COVX(0x462133);
        /* 462133 mov edi, dword ptr [0x1a5a2dc] */
        edi = rd32(g + (uint32_t)(0x1a5a2dcu));
        /* 462139 xor eax, eax */
        eax = 0u;
        /* 46213b xor ecx, ecx */
        ecx = 0u;
        /* 46213d cmp cx, dx */
        const uint32_t t40 = (ecx & 0xFFFFu);
        const uint32_t t41 = (edx & 0xFFFFu);
        /* 462140 mov dword ptr [esp + 0xb4], eax */
        wr32((gp(g, esp) + 0xb4), eax);
        /* 462147 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 46214b mov dword ptr [esp + 0x74], eax */
        wr32((gp(g, esp) + 0x74), eax);
        /* 46214f mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 462153 mov dword ptr [esp + 0x34], eax */
        wr32((gp(g, esp) + 0x34), eax);
        /* 462157 mov dword ptr [esp + 0x64], eax */
        wr32((gp(g, esp) + 0x64), eax);
        /* 46215b jge 0x462290 */
        if ((int16_t)(uint16_t)t40 >= (int16_t)(uint16_t)t41) {
        fl_z = (uint16_t)t40 == (uint16_t)t41; fl_s = ((int16_t)(uint16_t)(t40 - t41) < 0);
        goto L_462290;
        }
        fl_z = (uint16_t)t40 == (uint16_t)t41; fl_s = ((int16_t)(uint16_t)(t40 - t41) < 0);
        goto L_462161;
        L_4620d9: COVX(0x4620d9);
        /* 4620d9 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 4620dd fld dword ptr [eax] */
        const double t42 = (double)ldf(gp(g, eax));
        /* 4620df mov ecx, dword ptr [ebp + 0xc] */
        ecx = rd32((gp(g, ebp) + 0xc));
        /* 4620e2 fadd dword ptr [esi + 0x4c] */
        const double t43 = R(t42 + (double)ldf((gp(g, esi) + 0x4c)));
        /* 4620e5 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 4620e8 xor ebx, ebx */
        ebx = 0u;
        /* 4620ea fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t43);
        /* 4620ec fld dword ptr [esi + 0x50] */
        const double t44 = (double)ldf((gp(g, esi) + 0x50));
        /* 4620ef fadd dword ptr [eax + 0x4] */
        const double t45 = R(t44 + (double)ldf((gp(g, eax) + 0x4)));
        /* 4620f2 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t45);
        /* 4620f5 fld dword ptr [esi + 0x54] */
        const double t46 = (double)ldf((gp(g, esi) + 0x54));
        /* 4620f8 fadd dword ptr [eax + 0x8] */
        const double t47 = R(t46 + (double)ldf((gp(g, eax) + 0x8)));
        /* 4620fb fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t47);
        /* 4620fe fld dword ptr [eax] */
        const double t48 = (double)ldf(gp(g, eax));
        /* 462100 fadd dword ptr [ecx] */
        const double t49 = R(t48 + (double)ldf(gp(g, ecx)));
        /* 462102 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t49);
        /* 462104 fld dword ptr [ecx + 0x4] */
        const double t50 = (double)ldf((gp(g, ecx) + 0x4));
        /* 462107 fadd dword ptr [eax + 0x4] */
        const double t51 = R(t50 + (double)ldf((gp(g, eax) + 0x4)));
        /* 46210a fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t51);
        /* 46210d fld dword ptr [ecx + 0x8] */
        const double t52 = (double)ldf((gp(g, ecx) + 0x8));
        /* 462110 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 462113 fadd dword ptr [eax + 0x8] */
        const double t53 = R(t52 + (double)ldf((gp(g, eax) + 0x8)));
        /* 462116 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t53);
        /* 462119 call 0x464cc0 */
        CALL(sub_464cc0, 0x464cc0u, 0x46211eu, 0, 0);
        /* 46211e xor eax, eax */
        eax = 0u;
        /* 462120 mov dword ptr [ecx + 0xa0], eax */
        wr32((gp(g, ecx) + 0xa0), eax);
        /* 462126 mov dword ptr [ecx + 0xb0], eax */
        wr32((gp(g, ecx) + 0xb0), eax);
        /* 46212c pop edi */
        const uint32_t t54 = rd32(gp(g, esp));
        esp += 4;
        edi = t54;
        /* 46212d pop esi */
        const uint32_t t55 = rd32(gp(g, esp));
        esp += 4;
        esi = t55;
        /* 46212e pop ebx */
        const uint32_t t56 = rd32(gp(g, esp));
        esp += 4;
        ebx = t56;
        /* 46212f mov esp, ebp */
        esp = ebp;
        /* 462131 pop ebp */
        const uint32_t t57 = rd32(gp(g, esp));
        esp += 4;
        ebp = t57;
        /* 462132 ret  */
        esp += 4;
        goto out;
        L_462290: COVX(0x462290);
        /* 462290 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 462294 fld dword ptr [esi + 0x4c] */
        const double t58 = (double)ldf((gp(g, esi) + 0x4c));
        /* 462297 fadd dword ptr [eax] */
        const double t59 = R(t58 + (double)ldf(gp(g, eax)));
        /* 462299 mov ecx, dword ptr [ebp + 0xc] */
        ecx = rd32((gp(g, ebp) + 0xc));
        /* 46229c mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 46229f xor ebx, ebx */
        ebx = 0u;
        /* 4622a1 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t59);
        /* 4622a3 fld dword ptr [esi + 0x50] */
        const double t60 = (double)ldf((gp(g, esi) + 0x50));
        /* 4622a6 fadd dword ptr [eax + 0x4] */
        const double t61 = R(t60 + (double)ldf((gp(g, eax) + 0x4)));
        /* 4622a9 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t61);
        /* 4622ac fld dword ptr [esi + 0x54] */
        const double t62 = (double)ldf((gp(g, esi) + 0x54));
        /* 4622af fadd dword ptr [eax + 0x8] */
        const double t63 = R(t62 + (double)ldf((gp(g, eax) + 0x8)));
        /* 4622b2 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t63);
        /* 4622b5 fld dword ptr [eax] */
        const double t64 = (double)ldf(gp(g, eax));
        /* 4622b7 fadd dword ptr [ecx] */
        const double t65 = R(t64 + (double)ldf(gp(g, ecx)));
        /* 4622b9 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t65);
        /* 4622bb fld dword ptr [ecx + 0x4] */
        const double t66 = (double)ldf((gp(g, ecx) + 0x4));
        /* 4622be fadd dword ptr [eax + 0x4] */
        const double t67 = R(t66 + (double)ldf((gp(g, eax) + 0x4)));
        /* 4622c1 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t67);
        /* 4622c4 fld dword ptr [ecx + 0x8] */
        const double t68 = (double)ldf((gp(g, ecx) + 0x8));
        /* 4622c7 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 4622ca fadd dword ptr [eax + 0x8] */
        const double t69 = R(t68 + (double)ldf((gp(g, eax) + 0x8)));
        /* 4622cd fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t69);
        /* 4622d0 call 0x464cc0 */
        CALL(sub_464cc0, 0x464cc0u, 0x4622d5u, 0, 0);
        /* 4622d5 xor eax, eax */
        eax = 0u;
        /* 4622d7 mov dword ptr [ecx + 0xa0], eax */
        wr32((gp(g, ecx) + 0xa0), eax);
        /* 4622dd mov dword ptr [ecx + 0xb0], eax */
        wr32((gp(g, ecx) + 0xb0), eax);
        /* 4622e3 mov eax, dword ptr [esp + 0x28] */
        eax = rd32((gp(g, esp) + 0x28));
        /* 4622e7 pop edi */
        const uint32_t t70 = rd32(gp(g, esp));
        esp += 4;
        edi = t70;
        /* 4622e8 pop esi */
        const uint32_t t71 = rd32(gp(g, esp));
        esp += 4;
        esi = t71;
        /* 4622e9 pop ebx */
        const uint32_t t72 = rd32(gp(g, esp));
        esp += 4;
        ebx = t72;
        /* 4622ea mov esp, ebp */
        esp = ebp;
        /* 4622ec pop ebp */
        const uint32_t t73 = rd32(gp(g, esp));
        esp += 4;
        ebp = t73;
        /* 4622ed ret  */
        esp += 4;
        goto out;
        L_462161: COVX(0x462161);
        /* 462161 lea eax, [esp + 0x280] */
        eax = (uint32_t)(esp + 0x280u);
        /* 462168 mov dword ptr [esp + 0x2c], eax */
        wr32((gp(g, esp) + 0x2c), eax);
        goto L_46216c;
        L_46216c: COVX(0x46216c);
        /* 46216c mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 46216e test eax, 0x2002 */
        const uint32_t t74 = (eax & 0x2002u);
        /* 462173 jne 0x462274 */
        if (t74 != 0) {
        fl_z = t74 == 0; fl_s = ((int32_t)t74 < 0);
        goto L_462274;
        }
        fl_z = t74 == 0; fl_s = ((int32_t)t74 < 0);
        goto L_462179;
        L_462274: COVX(0x462274);
        /* 462274 inc dword ptr [esp + 0x64] */
        const uint32_t t75 = (uint32_t)(rd32((gp(g, esp) + 0x64)) + 1u);
        wr32((gp(g, esp) + 0x64), t75);
        /* 462278 movsx eax, dx */
        eax = (uint32_t)(int32_t)(int16_t)(edx & 0xFFFFu);
        /* 46227b add edi, 0xc */
        const uint32_t t76 = (uint32_t)(edi + 0xcu);
        edi = t76;
        /* 46227e cmp dword ptr [esp + 0x64], eax */
        const uint32_t t77 = rd32((gp(g, esp) + 0x64));
        const uint32_t t78 = eax;
        /* 462282 jl 0x46216c */
        if ((int32_t)t77 < (int32_t)t78) {
        fl_z = (uint32_t)t77 == (uint32_t)t78; fl_s = ((int32_t)(uint32_t)(t77 - t78) < 0);
        goto L_46216c;
        }
        fl_z = (uint32_t)t77 == (uint32_t)t78; fl_s = ((int32_t)(uint32_t)(t77 - t78) < 0);
        goto L_462288;
        L_462179: COVX(0x462179);
        /* 462179 test byte ptr [esi + 0x1c], 0x3 */
        const uint32_t t79 = ((uint32_t)g[(uint32_t)(esi + 0x1cu)] & 0x3u);
        /* 46217d jne 0x46218a */
        if (t79 != 0) {
        fl_z = t79 == 0; fl_s = ((int8_t)t79 < 0);
        goto L_46218a;
        }
        fl_z = t79 == 0; fl_s = ((int8_t)t79 < 0);
        goto L_46217f;
        L_462288: COVX(0x462288);
        /* 462288 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        goto L_46228c;
        L_46218a: COVX(0x46218a);
        /* 46218a mov eax, dword ptr [edi + 0x8] */
        eax = rd32((gp(g, edi) + 0x8));
        /* 46218d test eax, eax */
        const uint32_t t80 = (eax & eax);
        /* 46218f je 0x4621a3 */
        if (t80 == 0) {
        fl_z = t80 == 0; fl_s = ((int32_t)t80 < 0);
        goto L_4621a3;
        }
        fl_z = t80 == 0; fl_s = ((int32_t)t80 < 0);
        goto L_462191;
        L_46217f: COVX(0x46217f);
        /* 46217f test eax, 0x1000000 */
        const uint32_t t81 = (eax & 0x1000000u);
        /* 462184 jne 0x462274 */
        if (t81 != 0) {
        fl_z = t81 == 0; fl_s = ((int32_t)t81 < 0);
        goto L_462274;
        }
        fl_z = t81 == 0; fl_s = ((int32_t)t81 < 0);
        goto L_46218a;
        L_46228c: COVX(0x46228c);
        /* 46228c test ecx, ecx */
        const uint32_t t82 = (ecx & ecx);
        /* 46228e jne 0x4622ee */
        if (t82 != 0) {
        fl_z = t82 == 0; fl_s = ((int32_t)t82 < 0);
        goto L_4622ee;
        }
        fl_z = t82 == 0; fl_s = ((int32_t)t82 < 0);
        goto L_462290;
        L_4621a3: COVX(0x4621a3);
        /* 4621a3 fld dword ptr [0x8af004] */
        const double t83 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4621a9 mov ecx, dword ptr [edi + 0x4] */
        ecx = rd32((gp(g, edi) + 0x4));
        /* 4621ac fst dword ptr [0x194a214] */
        stf(g + (uint32_t)(0x194a214u), (float)t83);
        /* 4621b2 fst dword ptr [0x194a210] */
        stf(g + (uint32_t)(0x194a210u), (float)t83);
        /* 4621b8 fst dword ptr [0x194a20c] */
        stf(g + (uint32_t)(0x194a20cu), (float)t83);
        /* 4621be fcomp dword ptr [ebx] */
        const unsigned t84 = cmpcc(t83, (double)ldf(gp(g, ebx)));
        /* 4621c0 fnstsw ax */
        ax_sw = X86C_FNSTSW(t84, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4621c2 test ah, 0x1 */
        /* 4621c5 je 0x462232 */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        goto L_462232;
        }
        goto L_4621c7;
        L_462191: COVX(0x462191);
        /* 462191 mov ecx, dword ptr [eax + 0x34] */
        ecx = rd32((gp(g, eax) + 0x34));
        /* 462194 mov eax, 0x100 */
        eax = 0x100u;
        /* 462199 test word ptr [ecx + 0x4], ax */
        const uint32_t t85 = (rd16z((gp(g, ecx) + 0x4)) & (eax & 0xFFFFu));
        /* 46219d je 0x462274 */
        if (t85 == 0) {
        fl_z = t85 == 0; fl_s = ((int32_t)t85 < 0);
        goto L_462274;
        }
        fl_z = t85 == 0; fl_s = ((int32_t)t85 < 0);
        goto L_4621a3;
        L_4622ee: COVX(0x4622ee);
        /* 4622ee xor eax, eax */
        eax = 0u;
        /* 4622f0 cmp dword ptr [esp + 0x10], 0x1 */
        const uint32_t t86 = rd32((gp(g, esp) + 0x10));
        const uint32_t t87 = 0x1u;
        /* 4622f5 jne 0x46232c */
        if (t86 != t87) {
        fl_z = (uint32_t)t86 == (uint32_t)t87; fl_s = ((int32_t)(uint32_t)(t86 - t87) < 0);
        goto L_46232c;
        }
        fl_z = (uint32_t)t86 == (uint32_t)t87; fl_s = ((int32_t)(uint32_t)(t86 - t87) < 0);
        goto L_4622f7;
        L_462232: COVX(0x462232);
        /* 462232 mov eax, dword ptr [esp + 0x2c] */
        eax = rd32((gp(g, esp) + 0x2c));
        /* 462236 mov edx, dword ptr [edi] */
        edx = rd32(gp(g, edi));
        /* 462238 mov ecx, dword ptr [edi + 0x4] */
        ecx = rd32((gp(g, edi) + 0x4));
        /* 46223b mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 46223d mov edx, dword ptr [edi + 0x8] */
        edx = rd32((gp(g, edi) + 0x8));
        /* 462240 mov dword ptr [eax + 0x4], ecx */
        wr32((gp(g, eax) + 0x4), ecx);
        /* 462243 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 462247 mov dword ptr [eax + 0x8], edx */
        wr32((gp(g, eax) + 0x8), edx);
        /* 46224a inc ecx */
        const uint32_t t88 = (uint32_t)(ecx + 1u);
        ecx = t88;
        /* 46224b add eax, 0xc */
        const uint32_t t89 = (uint32_t)(eax + 0xcu);
        eax = t89;
        /* 46224e test dword ptr [edi], 0x100 */
        const uint32_t t90 = (rd32(gp(g, edi)) & 0x100u);
        /* 462254 mov dword ptr [esp + 0x34], ecx */
        wr32((gp(g, esp) + 0x34), ecx);
        /* 462258 mov dword ptr [esp + 0x2c], eax */
        wr32((gp(g, esp) + 0x2c), eax);
        /* 46225c je 0x462268 */
        if (t90 == 0) {
        fl_z = t90 == 0; fl_s = ((int32_t)t90 < 0);
        goto L_462268;
        }
        fl_z = t90 == 0; fl_s = ((int32_t)t90 < 0);
        goto L_46225e;
        L_4621c7: COVX(0x4621c7);
        /* 4621c7 push 0x0 */
        const uint32_t t91 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t91);
        /* 4621c9 push ebx */
        const uint32_t t92 = ebx;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 4621ca mov eax, ecx */
        eax = ecx;
        /* Wave 32: inline sa2v_baf0_snap O(1) skip before 0x48CE40 (avoids full x86c CALL save/restore on snap miss) */
        {
            if (&sa2v_baf0_snap && &sa2v_sc_gen && ldf(gp(g, ebx)) > 0.0f &&
                sa2v_baf0_snap.head == rd32(gp(g, 0x1A5A400u)) && sa2v_baf0_snap.sc_gen == sa2v_sc_gen) {
                const uint32_t ns_ = sa2v_baf0_snap.n_obj;
                uint32_t k_ = 0u;
                for (; k_ < ns_; k_++) if (sa2v_baf0_snap.id[k_] == eax) break;
                if (k_ == ns_) {
                    wr32(gp(g, 0x19471B0u), 0u);
                    eax = 0u;
                    esp = (uint32_t)(esp + 0x8u);
                    fl_z = 1; fl_s = 0;
                    goto L_462232;
                }
                if (&sa2v_ce40_hint_id && &sa2v_ce40_hint_obj) { sa2v_ce40_hint_id = eax; sa2v_ce40_hint_obj = sa2v_baf0_snap.obj[k_]; }
            }
        }
        /* 4621cc call 0x48ce40 */
        CALL(sub_48ce40, 0x48ce40u, 0x4621d1u, 0, 0);
        /* 4621d1 add esp, 0x8 */
        const uint32_t t93 = (uint32_t)(esp + 0x8u);
        esp = t93;
        /* 4621d4 test eax, eax */
        const uint32_t t94 = (eax & eax);
        /* 4621d6 je 0x462232 */
        if (t94 == 0) {
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_462232;
        }
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_4621d8;
        L_46232c: COVX(0x46232c);
        /* 46232c cmp dword ptr [esi + 0xa0], 0x0 */
        const uint32_t t95 = rd32((gp(g, esi) + 0xa0));
        const uint32_t t96 = 0x0u;
        /* 462333 je 0x4623ca */
        if (t95 == t96) {
        fl_z = (uint32_t)t95 == (uint32_t)t96; fl_s = ((int32_t)(uint32_t)(t95 - t96) < 0);
        goto L_4623ca;
        }
        fl_z = (uint32_t)t95 == (uint32_t)t96; fl_s = ((int32_t)(uint32_t)(t95 - t96) < 0);
        goto L_462339;
        L_4622f7: COVX(0x4622f7);
        /* 4622f7 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 4622fb lea eax, [eax + 2*eax] */
        eax = (uint32_t)(eax + 2*eax);
        /* 4622fe mov edx, dword ptr [esp + 4*eax + 0x280] */
        edx = rd32(g + (uint32_t)(esp + 4*eax + 0x280u));
        /* 462305 lea eax, [esp + 4*eax + 0x280] */
        eax = (uint32_t)(esp + 4*eax + 0x280u);
        /* 46230c mov dword ptr [esp + 0x100], edx */
        wr32((gp(g, esp) + 0x100), edx);
        /* 462313 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 462316 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 462319 mov dword ptr [esp + 0x108], eax */
        wr32((gp(g, esp) + 0x108), eax);
        /* 462320 mov dword ptr [esp + 0x104], edx */
        wr32((gp(g, esp) + 0x104), edx);
        /* 462327 mov eax, 0x1 */
        eax = 0x1u;
        goto L_46232c;
        L_462268: COVX(0x462268);
        /* 462268 cmp ecx, 0x1f */
        const uint32_t t97 = ecx;
        const uint32_t t98 = 0x1fu;
        /* 46226b jge 0x46228c */
        if ((int32_t)t97 >= (int32_t)t98) {
        fl_z = (uint32_t)t97 == (uint32_t)t98; fl_s = ((int32_t)(uint32_t)(t97 - t98) < 0);
        goto L_46228c;
        }
        fl_z = (uint32_t)t97 == (uint32_t)t98; fl_s = ((int32_t)(uint32_t)(t97 - t98) < 0);
        goto L_46226d;
        L_46225e: COVX(0x46225e);
        /* 46225e mov dword ptr [0x1a5a244], 0x1 */
        wr32(g + (uint32_t)(0x1a5a244u), 0x1u);
        goto L_462268;
        L_4621d8: COVX(0x4621d8);
        /* 4621d8 test byte ptr [esi + 0x1c], 0x3 */
        const uint32_t t99 = ((uint32_t)g[(uint32_t)(esi + 0x1cu)] & 0x3u);
        /* 4621dc push edi */
        const uint32_t t100 = edi;
        esp -= 4; wr32(gp(g, esp), t100);
        /* 4621dd push ebx */
        const uint32_t t101 = ebx;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 4621de push esi */
        const uint32_t t102 = esi;
        esp -= 4; wr32(gp(g, esp), t102);
        /* 4621df je 0x462211 */
        if (t99 == 0) {
        fl_z = t99 == 0; fl_s = ((int8_t)t99 < 0);
        goto L_462211;
        }
        fl_z = t99 == 0; fl_s = ((int8_t)t99 < 0);
        goto L_4621e1;
        L_4623ca: COVX(0x4623ca);
        /* 4623ca add ecx, -0x1 */
        const uint32_t t103 = (uint32_t)(ecx + 0xffffffffu);
        ecx = t103;
        /* 4623cd js 0x46244c */
        if (((int32_t)t103 < 0)) {
        fl_z = t103 == 0; fl_s = ((int32_t)t103 < 0);
        goto L_46244c;
        }
        fl_z = t103 == 0; fl_s = ((int32_t)t103 < 0);
        goto L_4623cf;
        L_462339: COVX(0x462339);
        /* 462339 xor edx, edx */
        edx = 0u;
        /* 46233b cmp dword ptr [esp + 0x34], edx */
        const uint32_t t104 = rd32((gp(g, esp) + 0x34));
        const uint32_t t105 = edx;
        /* 46233f jle 0x46244c */
        if ((int32_t)t104 <= (int32_t)t105) {
        fl_z = (uint32_t)t104 == (uint32_t)t105; fl_s = ((int32_t)(uint32_t)(t104 - t105) < 0);
        goto L_46244c;
        }
        fl_z = (uint32_t)t104 == (uint32_t)t105; fl_s = ((int32_t)(uint32_t)(t104 - t105) < 0);
        goto L_462345;
        L_46226d: COVX(0x46226d);
        /* 46226d mov dx, word ptr [0x1de9484] */
        edx = (edx & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de9484u))) & 0xFFFFu);
        goto L_462274;
        L_462211: COVX(0x462211);
        /* 462211 mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 462214 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 462217 push edx */
        const uint32_t t106 = edx;
        esp -= 4; wr32(gp(g, esp), t106);
        /* 462218 push eax */
        const uint32_t t107 = eax;
        esp -= 4; wr32(gp(g, esp), t107);
        /* 462219 call 0x4659a0 */
        CALL(sub_4659a0, 0x4659a0u, 0x46221eu, 0, 0);
        /* 46221e add esp, 0x14 */
        const uint32_t t108 = (uint32_t)(esp + 0x14u);
        esp = t108;
        /* 462221 cmp eax, 0x1 */
        const uint32_t t109 = eax;
        const uint32_t t110 = 0x1u;
        /* 462224 jne 0x462232 */
        if (t109 != t110) {
        fl_z = (uint32_t)t109 == (uint32_t)t110; fl_s = ((int32_t)(uint32_t)(t109 - t110) < 0);
        goto L_462232;
        }
        fl_z = (uint32_t)t109 == (uint32_t)t110; fl_s = ((int32_t)(uint32_t)(t109 - t110) < 0);
        goto L_462226;
        L_4621e1: COVX(0x4621e1);
        /* 4621e1 mov ecx, dword ptr [ebp + 0xc] */
        ecx = rd32((gp(g, ebp) + 0xc));
        /* 4621e4 mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 4621e7 push ecx */
        const uint32_t t111 = ecx;
        esp -= 4; wr32(gp(g, esp), t111);
        /* 4621e8 push edx */
        const uint32_t t112 = edx;
        esp -= 4; wr32(gp(g, esp), t112);
        /* 4621e9 call 0x464e30 */
        CALL(sub_464e30, 0x464e30u, 0x4621eeu, 0, 0);
        /* 4621ee add esp, 0x14 */
        const uint32_t t113 = (uint32_t)(esp + 0x14u);
        esp = t113;
        /* 4621f1 test eax, eax */
        const uint32_t t114 = (eax & eax);
        /* 4621f3 je 0x462232 */
        if (t114 == 0) {
        fl_z = t114 == 0; fl_s = ((int32_t)t114 < 0);
        goto L_462232;
        }
        fl_z = t114 == 0; fl_s = ((int32_t)t114 < 0);
        goto L_4621f5;
        L_46244c: COVX(0x46244c);
        /* 46244c mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 462450 fld dword ptr [eax] */
        const double t115 = (double)ldf(gp(g, eax));
        /* 462452 mov ecx, dword ptr [esp + 0x68] */
        ecx = rd32((gp(g, esp) + 0x68));
        /* 462456 fadd dword ptr [esp + 0x58] */
        const double t116 = R(t115 + (double)ldf((gp(g, esp) + 0x58)));
        /* 46245a mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 46245d fstp dword ptr [ecx] */
        stf(gp(g, ecx), (float)t116);
        /* 46245f mov ecx, dword ptr [ebp + 0xc] */
        ecx = rd32((gp(g, ebp) + 0xc));
        /* 462462 fld dword ptr [esp + 0x5c] */
        const double t117 = (double)ldf((gp(g, esp) + 0x5c));
        /* 462466 fadd dword ptr [eax + 0x18] */
        const double t118 = R(t117 + (double)ldf((gp(g, eax) + 0x18)));
        /* 462469 fstp dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)t118);
        /* 46246c fld dword ptr [eax + 0x1c] */
        const double t119 = (double)ldf((gp(g, eax) + 0x1c));
        /* 46246f mov eax, dword ptr [esp + 0x6c] */
        eax = rd32((gp(g, esp) + 0x6c));
        /* 462473 fadd dword ptr [esp + 0x60] */
        const double t120 = R(t119 + (double)ldf((gp(g, esp) + 0x60)));
        /* 462477 fstp dword ptr [ebx + 0xc] */
        stf((gp(g, ebx) + 0xc), (float)t120);
        /* 46247a mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 46247c mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 46247e mov edx, dword ptr [ecx + 0x4] */
        edx = rd32((gp(g, ecx) + 0x4));
        /* 462481 mov dword ptr [eax + 0x4], edx */
        wr32((gp(g, eax) + 0x4), edx);
        /* 462484 mov ecx, dword ptr [ecx + 0x8] */
        ecx = rd32((gp(g, ecx) + 0x8));
        /* 462487 mov dword ptr [eax + 0x8], ecx */
        wr32((gp(g, eax) + 0x8), ecx);
        /* 46248a fld dword ptr [eax] */
        const double t121 = (double)ldf(gp(g, eax));
        /* 46248c fadd dword ptr [esi + 0x4c] */
        const double t122 = R(t121 + (double)ldf((gp(g, esi) + 0x4c)));
        /* 46248f fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t122);
        /* 462491 fld dword ptr [esi + 0x50] */
        const double t123 = (double)ldf((gp(g, esi) + 0x50));
        /* 462494 fadd dword ptr [eax + 0x4] */
        const double t124 = R(t123 + (double)ldf((gp(g, eax) + 0x4)));
        /* 462497 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t124);
        /* 46249a fld dword ptr [esi + 0x54] */
        const double t125 = (double)ldf((gp(g, esi) + 0x54));
        /* 46249d fadd dword ptr [eax + 0x8] */
        const double t126 = R(t125 + (double)ldf((gp(g, eax) + 0x8)));
        /* 4624a0 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t126);
        /* 4624a3 xor eax, eax */
        eax = 0u;
        /* 4624a5 cmp dword ptr [esp + 0x34], eax */
        const uint32_t t127 = rd32((gp(g, esp) + 0x34));
        const uint32_t t128 = eax;
        /* 4624a9 mov dword ptr [esi + 0xa0], eax */
        wr32((gp(g, esi) + 0xa0), eax);
        /* 4624af mov dword ptr [esp + 0x64], eax */
        wr32((gp(g, esp) + 0x64), eax);
        /* 4624b3 jle 0x4636a6 */
        if ((int32_t)t127 <= (int32_t)t128) {
        fl_z = (uint32_t)t127 == (uint32_t)t128; fl_s = ((int32_t)(uint32_t)(t127 - t128) < 0);
        goto L_4636a6;
        }
        fl_z = (uint32_t)t127 == (uint32_t)t128; fl_s = ((int32_t)(uint32_t)(t127 - t128) < 0);
        goto L_4624b9;
        L_4623cf: COVX(0x4623cf);
        /* 4623cf lea edi, [eax + 2*eax] */
        edi = (uint32_t)(eax + 2*eax);
        /* 4623d2 lea edi, [esp + 4*edi + 0x100] */
        edi = (uint32_t)(esp + 4*edi + 0x100u);
        /* 4623d9 lea eax, [ecx + 2*ecx] */
        eax = (uint32_t)(ecx + 2*ecx);
        /* 4623dc mov dword ptr [esp + 0x2c], edi */
        wr32((gp(g, esp) + 0x2c), edi);
        /* 4623e0 lea eax, [esp + 4*eax + 0x280] */
        eax = (uint32_t)(esp + 4*eax + 0x280u);
        goto L_4623e7;
        L_462345: COVX(0x462345);
        /* 462345 lea ecx, [eax + 2*eax] */
        ecx = (uint32_t)(eax + 2*eax);
        /* 462348 lea ecx, [esp + 4*ecx + 0x100] */
        ecx = (uint32_t)(esp + 4*ecx + 0x100u);
        /* 46234f mov dword ptr [esp + 0x2c], ecx */
        wr32((gp(g, esp) + 0x2c), ecx);
        /* 462353 lea eax, [esp + 0x280] */
        eax = (uint32_t)(esp + 0x280u);
        /* 46235a lea ebx, [ebx] */
        ebx = (uint32_t)(ebx);
        goto L_462360;
        L_462226: COVX(0x462226);
        /* 462226 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 46222a mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 46222e mov dword ptr [esp + 0x18], ecx */
        wr32((gp(g, esp) + 0x18), ecx);
        goto L_462232;
        L_4621f5: COVX(0x4621f5);
        /* 4621f5 cmp dword ptr [esp + 0x28], eax */
        const uint32_t t129 = rd32((gp(g, esp) + 0x28));
        const uint32_t t130 = eax;
        /* 4621f9 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 4621fd mov dword ptr [esp + 0x10], 0x1 */
        wr32((gp(g, esp) + 0x10), 0x1u);
        /* 462205 mov dword ptr [esp + 0x18], ecx */
        wr32((gp(g, esp) + 0x18), ecx);
        /* 462209 jge 0x462232 */
        if ((int32_t)t129 >= (int32_t)t130) {
        fl_z = (uint32_t)t129 == (uint32_t)t130; fl_s = ((int32_t)(uint32_t)(t129 - t130) < 0);
        goto L_462232;
        }
        fl_z = (uint32_t)t129 == (uint32_t)t130; fl_s = ((int32_t)(uint32_t)(t129 - t130) < 0);
        goto L_46220b;
        L_4636a6: COVX(0x4636a6);
        /* 4636a6 mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 4636a9 movzx eax, word ptr [edx + 0x1c] */
        eax = rd16z((gp(g, edx) + 0x1c));
        /* 4636ad test al, 0x1 */
        const uint32_t t131 = (((eax >> 0) & 0xFFu) & 0x1u);
        /* 4636af je 0x4637a8 */
        if (t131 == 0) {
        fl_z = t131 == 0; fl_s = ((int8_t)t131 < 0);
        goto L_4637a8;
        }
        fl_z = t131 == 0; fl_s = ((int8_t)t131 < 0);
        goto L_4636b5;
        L_4624b9: COVX(0x4624b9);
        /* 4624b9 lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_4624c0;
        L_4623e7: COVX(0x4623e7);
        /* 4623e7 cmp dword ptr [esp + 0x10], 0x1 */
        const uint32_t t132 = rd32((gp(g, esp) + 0x10));
        const uint32_t t133 = 0x1u;
        /* 4623ec jne 0x4623fe */
        if (t132 != t133) {
        fl_z = (uint32_t)t132 == (uint32_t)t133; fl_s = ((int32_t)(uint32_t)(t132 - t133) < 0);
        goto L_4623fe;
        }
        fl_z = (uint32_t)t132 == (uint32_t)t133; fl_s = ((int32_t)(uint32_t)(t132 - t133) < 0);
        goto L_4623ee;
        L_462360: COVX(0x462360);
        /* 462360 cmp dword ptr [esp + 0x10], 0x1 */
        const uint32_t t134 = rd32((gp(g, esp) + 0x10));
        const uint32_t t135 = 0x1u;
        /* 462365 jne 0x462377 */
        if (t134 != t135) {
        fl_z = (uint32_t)t134 == (uint32_t)t135; fl_s = ((int32_t)(uint32_t)(t134 - t135) < 0);
        goto L_462377;
        }
        fl_z = (uint32_t)t134 == (uint32_t)t135; fl_s = ((int32_t)(uint32_t)(t134 - t135) < 0);
        goto L_462367;
        L_46220b: COVX(0x46220b);
        /* 46220b mov dword ptr [esp + 0x28], eax */
        wr32((gp(g, esp) + 0x28), eax);
        /* 46220f jmp 0x462232 */
        goto L_462232;
        L_4637a8: COVX(0x4637a8);
        /* 4637a8 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 4637ab jmp 0x4637af */
        goto L_4637af;
        L_4636b5: COVX(0x4636b5);
        /* 4636b5 test eax, 0x4000 */
        const uint32_t t136 = (eax & 0x4000u);
        /* 4636ba jne 0x4637a8 */
        if (t136 != 0) {
        fl_z = t136 == 0; fl_s = ((int32_t)t136 < 0);
        goto L_4637a8;
        }
        fl_z = t136 == 0; fl_s = ((int32_t)t136 < 0);
        goto L_4636c0;
        L_4624c0: COVX(0x4624c0);
        /* 4624c0 fld dword ptr [0x8af004] */
        const double t137 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4624c6 lea edi, [eax + 2*eax] */
        edi = (uint32_t)(eax + 2*eax);
        /* 4624c9 mov edx, dword ptr [esp + 4*edi + 0x108] */
        edx = rd32(g + (uint32_t)(esp + 4*edi + 0x108u));
        /* 4624d0 mov ecx, dword ptr [esp + 4*edi + 0x104] */
        ecx = rd32(g + (uint32_t)(esp + 4*edi + 0x104u));
        /* 4624d7 fst dword ptr [0x194a214] */
        stf(g + (uint32_t)(0x194a214u), (float)t137);
        /* 4624dd lea edi, [esp + 4*edi + 0x100] */
        edi = (uint32_t)(esp + 4*edi + 0x100u);
        /* 4624e4 fst dword ptr [0x194a210] */
        stf(g + (uint32_t)(0x194a210u), (float)t137);
        /* 4624ea fst dword ptr [0x194a20c] */
        stf(g + (uint32_t)(0x194a20cu), (float)t137);
        /* 4624f0 mov dword ptr [esp + 0x18], edi */
        wr32((gp(g, esp) + 0x18), edi);
        /* 4624f4 fcomp dword ptr [ebx] */
        const unsigned t138 = cmpcc(t137, (double)ldf(gp(g, ebx)));
        /* 4624f6 mov dword ptr [esp + 0x2c], edx */
        wr32((gp(g, esp) + 0x2c), edx);
        /* 4624fa fnstsw ax */
        ax_sw = X86C_FNSTSW(t138, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4624fc test ah, 0x1 */
        /* 4624ff je 0x463685 */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        goto L_463685;
        }
        goto L_462505;
        L_4623fe: COVX(0x4623fe);
        /* 4623fe mov edx, dword ptr [esi + 0xb0] */
        edx = rd32((gp(g, esi) + 0xb0));
        /* 462404 cmp edx, dword ptr [eax + 0x4] */
        const uint32_t t139 = edx;
        const uint32_t t140 = rd32((gp(g, eax) + 0x4));
        /* 462407 jne 0x46242d */
        if (t139 != t140) {
        fl_z = (uint32_t)t139 == (uint32_t)t140; fl_s = ((int32_t)(uint32_t)(t139 - t140) < 0);
        goto L_46242d;
        }
        fl_z = (uint32_t)t139 == (uint32_t)t140; fl_s = ((int32_t)(uint32_t)(t139 - t140) < 0);
        goto L_462409;
        L_4623ee: COVX(0x4623ee);
        /* 4623ee cmp ecx, dword ptr [esp + 0x18] */
        const uint32_t t141 = ecx;
        const uint32_t t142 = rd32((gp(g, esp) + 0x18));
        /* 4623f2 jne 0x4623fe */
        if (t141 != t142) {
        fl_z = (uint32_t)t141 == (uint32_t)t142; fl_s = ((int32_t)(uint32_t)(t141 - t142) < 0);
        goto L_4623fe;
        }
        fl_z = (uint32_t)t141 == (uint32_t)t142; fl_s = ((int32_t)(uint32_t)(t141 - t142) < 0);
        goto L_4623f4;
        L_462377: COVX(0x462377);
        /* 462377 mov edi, dword ptr [esi + 0xb0] */
        edi = rd32((gp(g, esi) + 0xb0));
        /* 46237d cmp edi, dword ptr [eax + 0x4] */
        const uint32_t t143 = edi;
        const uint32_t t144 = rd32((gp(g, eax) + 0x4));
        /* 462380 mov edi, dword ptr [eax] */
        edi = rd32(gp(g, eax));
        /* 462382 jne 0x4623a6 */
        if (t143 != t144) {
        fl_z = (uint32_t)t143 == (uint32_t)t144; fl_s = ((int32_t)(uint32_t)(t143 - t144) < 0);
        goto L_4623a6;
        }
        fl_z = (uint32_t)t143 == (uint32_t)t144; fl_s = ((int32_t)(uint32_t)(t143 - t144) < 0);
        goto L_462384;
        L_462367: COVX(0x462367);
        /* 462367 cmp edx, dword ptr [esp + 0x18] */
        const uint32_t t145 = edx;
        const uint32_t t146 = rd32((gp(g, esp) + 0x18));
        /* 46236b jne 0x462377 */
        if (t145 != t146) {
        fl_z = (uint32_t)t145 == (uint32_t)t146; fl_s = ((int32_t)(uint32_t)(t145 - t146) < 0);
        goto L_462377;
        }
        fl_z = (uint32_t)t145 == (uint32_t)t146; fl_s = ((int32_t)(uint32_t)(t145 - t146) < 0);
        goto L_46236d;
        L_4637af: COVX(0x4637af);
        /* 4637af mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 4637b3 fld dword ptr [eax] */
        const double t147 = (double)ldf(gp(g, eax));
        /* 4637b5 mov edx, dword ptr [esp + 0x6c] */
        edx = rd32((gp(g, esp) + 0x6c));
        /* 4637b9 fadd dword ptr [edx] */
        const double t148 = R(t147 + (double)ldf(gp(g, edx)));
        /* 4637bb mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 4637be fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t148);
        /* 4637c0 fld dword ptr [ebx + 0x14] */
        const double t149 = (double)ldf((gp(g, ebx) + 0x14));
        /* 4637c3 fadd dword ptr [ecx + 0x18] */
        const double t150 = R(t149 + (double)ldf((gp(g, ecx) + 0x18)));
        /* 4637c6 fstp dword ptr [ecx + 0x18] */
        stf((gp(g, ecx) + 0x18), (float)t150);
        /* 4637c9 fld dword ptr [ebx + 0x18] */
        const double t151 = (double)ldf((gp(g, ebx) + 0x18));
        /* 4637cc xor ebx, ebx */
        ebx = 0u;
        /* 4637ce fadd dword ptr [ecx + 0x1c] */
        const double t152 = R(t151 + (double)ldf((gp(g, ecx) + 0x1c)));
        /* 4637d1 fstp dword ptr [ecx + 0x1c] */
        stf((gp(g, ecx) + 0x1c), (float)t152);
        /* 4637d4 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 4637d7 call 0x464cc0 */
        CALL(sub_464cc0, 0x464cc0u, 0x4637dcu, 0, 0);
        /* 4637dc mov eax, dword ptr [esp + 0x28] */
        eax = rd32((gp(g, esp) + 0x28));
        /* 4637e0 pop edi */
        const uint32_t t153 = rd32(gp(g, esp));
        esp += 4;
        edi = t153;
        /* 4637e1 pop esi */
        const uint32_t t154 = rd32(gp(g, esp));
        esp += 4;
        esi = t154;
        /* 4637e2 pop ebx */
        const uint32_t t155 = rd32(gp(g, esp));
        esp += 4;
        ebx = t155;
        /* 4637e3 mov esp, ebp */
        esp = ebp;
        /* 4637e5 pop ebp */
        const uint32_t t156 = rd32(gp(g, esp));
        esp += 4;
        ebp = t156;
        /* 4637e6 ret  */
        esp += 4;
        goto out;
        L_4636c0: COVX(0x4636c0);
        /* 4636c0 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 4636c3 fld dword ptr [0x8af004] */
        const double t157 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4636c9 movzx esi, word ptr [ecx + 0x4] */
        esi = rd16z((gp(g, ecx) + 0x4));
        /* 4636cd test esi, 0x4000 */
        const uint32_t t158 = (esi & 0x4000u);
        /* 4636d3 jne 0x463720 */
        if (t158 != 0) {
        { const double n0_ = t157; x[0] = n0_; }
        fl_z = t158 == 0; fl_s = ((int32_t)t158 < 0);
        goto L_463720;
        }
        { const double n0_ = t157; x[0] = n0_; }
        fl_z = t158 == 0; fl_s = ((int32_t)t158 < 0);
        goto L_4636d5;
        L_463685: COVX(0x463685);
        /* 463685 mov eax, dword ptr [esp + 0x64] */
        eax = rd32((gp(g, esp) + 0x64));
        /* 463689 inc eax */
        const uint32_t t159 = (uint32_t)(eax + 1u);
        eax = t159;
        /* 46368a cmp eax, dword ptr [esp + 0x34] */
        const uint32_t t160 = eax;
        const uint32_t t161 = rd32((gp(g, esp) + 0x34));
        /* 46368e mov dword ptr [esp + 0x64], eax */
        wr32((gp(g, esp) + 0x64), eax);
        /* 463692 jl 0x4624c0 */
        if ((int32_t)t160 < (int32_t)t161) {
        fl_z = (uint32_t)t160 == (uint32_t)t161; fl_s = ((int32_t)(uint32_t)(t160 - t161) < 0);
        goto L_4624c0;
        }
        fl_z = (uint32_t)t160 == (uint32_t)t161; fl_s = ((int32_t)(uint32_t)(t160 - t161) < 0);
        goto L_463698;
        L_462505: COVX(0x462505);
        /* 462505 push 0x0 */
        const uint32_t t162 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t162);
        /* 462507 push ebx */
        const uint32_t t163 = ebx;
        esp -= 4; wr32(gp(g, esp), t163);
        /* 462508 mov eax, ecx */
        eax = ecx;
        /* Wave 32: inline sa2v_baf0_snap O(1) skip before 0x48CE40 */
        {
            if (&sa2v_baf0_snap && &sa2v_sc_gen && ldf(gp(g, ebx)) > 0.0f &&
                sa2v_baf0_snap.head == rd32(gp(g, 0x1A5A400u)) && sa2v_baf0_snap.sc_gen == sa2v_sc_gen) {
                const uint32_t ns_ = sa2v_baf0_snap.n_obj;
                uint32_t k_ = 0u;
                for (; k_ < ns_; k_++) if (sa2v_baf0_snap.id[k_] == eax) break;
                if (k_ == ns_) {
                    wr32(gp(g, 0x19471B0u), 0u);
                    eax = 0u;
                    esp = (uint32_t)(esp + 0x8u);
                    fl_z = 1; fl_s = 0;
                    goto L_463685;
                }
                if (&sa2v_ce40_hint_id && &sa2v_ce40_hint_obj) { sa2v_ce40_hint_id = eax; sa2v_ce40_hint_obj = sa2v_baf0_snap.obj[k_]; }
            }
        }
        /* 46250a call 0x48ce40 */
        CALL(sub_48ce40, 0x48ce40u, 0x46250fu, 0, 0);
        /* 46250f add esp, 0x8 */
        const uint32_t t164 = (uint32_t)(esp + 0x8u);
        esp = t164;
        /* 462512 test eax, eax */
        const uint32_t t165 = (eax & eax);
        /* 462514 je 0x463685 */
        if (t165 == 0) {
        fl_z = t165 == 0; fl_s = ((int32_t)t165 < 0);
        goto L_463685;
        }
        fl_z = t165 == 0; fl_s = ((int32_t)t165 < 0);
        goto L_46251a;
        L_46242d: COVX(0x46242d);
        /* 46242d mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 46242f mov dword ptr [edi], edx */
        wr32(gp(g, edi), edx);
        /* 462431 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 462434 mov dword ptr [edi + 0x4], edx */
        wr32((gp(g, edi) + 0x4), edx);
        /* 462437 mov edx, dword ptr [eax + 0x8] */
        edx = rd32((gp(g, eax) + 0x8));
        /* 46243a mov dword ptr [edi + 0x8], edx */
        wr32((gp(g, edi) + 0x8), edx);
        /* 46243d add edi, 0xc */
        const uint32_t t166 = (uint32_t)(edi + 0xcu);
        edi = t166;
        /* 462440 mov dword ptr [esp + 0x2c], edi */
        wr32((gp(g, esp) + 0x2c), edi);
        fl_z = t166 == 0; fl_s = ((int32_t)t166 < 0);
        goto L_462444;
        L_462409: COVX(0x462409);
        /* 462409 mov edx, dword ptr [esp + 0x34] */
        edx = rd32((gp(g, esp) + 0x34));
        /* 46240d mov edi, dword ptr [eax] */
        edi = rd32(gp(g, eax));
        /* 46240f lea edx, [edx + 2*edx] */
        edx = (uint32_t)(edx + 2*edx);
        /* 462412 lea edx, [esp + 4*edx + 0xf4] */
        edx = (uint32_t)(esp + 4*edx + 0xf4u);
        /* 462419 mov dword ptr [edx], edi */
        wr32(gp(g, edx), edi);
        /* 46241b mov edi, dword ptr [eax + 0x4] */
        edi = rd32((gp(g, eax) + 0x4));
        /* 46241e mov dword ptr [edx + 0x4], edi */
        wr32((gp(g, edx) + 0x4), edi);
        /* 462421 mov edi, dword ptr [eax + 0x8] */
        edi = rd32((gp(g, eax) + 0x8));
        /* 462424 mov dword ptr [edx + 0x8], edi */
        wr32((gp(g, edx) + 0x8), edi);
        /* 462427 mov edi, dword ptr [esp + 0x2c] */
        edi = rd32((gp(g, esp) + 0x2c));
        /* 46242b jmp 0x462444 */
        goto L_462444;
        L_4623f4: COVX(0x4623f4);
        /* 4623f4 mov dword ptr [esp + 0x10], 0x0 */
        wr32((gp(g, esp) + 0x10), 0x0u);
        /* 4623fc jmp 0x462444 */
        goto L_462444;
        L_4623a6: COVX(0x4623a6);
        /* 4623a6 mov dword ptr [ecx], edi */
        wr32(gp(g, ecx), edi);
        /* 4623a8 mov edi, dword ptr [eax + 0x4] */
        edi = rd32((gp(g, eax) + 0x4));
        /* 4623ab mov dword ptr [ecx + 0x4], edi */
        wr32((gp(g, ecx) + 0x4), edi);
        /* 4623ae mov edi, dword ptr [eax + 0x8] */
        edi = rd32((gp(g, eax) + 0x8));
        /* 4623b1 mov dword ptr [ecx + 0x8], edi */
        wr32((gp(g, ecx) + 0x8), edi);
        /* 4623b4 add ecx, 0xc */
        const uint32_t t167 = (uint32_t)(ecx + 0xcu);
        ecx = t167;
        /* 4623b7 mov dword ptr [esp + 0x2c], ecx */
        wr32((gp(g, esp) + 0x2c), ecx);
        fl_z = t167 == 0; fl_s = ((int32_t)t167 < 0);
        goto L_4623bb;
        L_462384: COVX(0x462384);
        /* 462384 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 462388 lea ecx, [ecx + 2*ecx] */
        ecx = (uint32_t)(ecx + 2*ecx);
        /* 46238b lea ecx, [esp + 4*ecx + 0xf4] */
        ecx = (uint32_t)(esp + 4*ecx + 0xf4u);
        /* 462392 mov dword ptr [ecx], edi */
        wr32(gp(g, ecx), edi);
        /* 462394 mov edi, dword ptr [eax + 0x4] */
        edi = rd32((gp(g, eax) + 0x4));
        /* 462397 mov dword ptr [ecx + 0x4], edi */
        wr32((gp(g, ecx) + 0x4), edi);
        /* 46239a mov edi, dword ptr [eax + 0x8] */
        edi = rd32((gp(g, eax) + 0x8));
        /* 46239d mov dword ptr [ecx + 0x8], edi */
        wr32((gp(g, ecx) + 0x8), edi);
        /* 4623a0 mov ecx, dword ptr [esp + 0x2c] */
        ecx = rd32((gp(g, esp) + 0x2c));
        /* 4623a4 jmp 0x4623bb */
        goto L_4623bb;
        L_46236d: COVX(0x46236d);
        /* 46236d mov dword ptr [esp + 0x10], 0x0 */
        wr32((gp(g, esp) + 0x10), 0x0u);
        /* 462375 jmp 0x4623bb */
        goto L_4623bb;
        L_463720: COVX(0x463720);
        /* 463720 fcom dword ptr [edx + 0x68] */
        const unsigned t168 = cmpcc(x[0], (double)ldf((gp(g, edx) + 0x68)));
        /* 463723 fnstsw ax */
        ax_sw = X86C_FNSTSW(t168, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463725 test ah, 0x1 */
        /* 463728 jne 0x4637ad */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_4637ad;
        }
        goto L_46372e;
        L_4636d5: COVX(0x4636d5);
        /* 4636d5 movsx edi, byte ptr [edx] */
        edi = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(edx)];
        /* 4636d8 fcom dword ptr [8*edi + 0x1defba4] */
        const unsigned t169 = cmpcc(x[0], (double)ldf(g + (uint32_t)(8*edi + 0x1defba4u)));
        /* 4636df fnstsw ax */
        ax_sw = X86C_FNSTSW(t169, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4636e1 test ah, 0x44 */
        /* 4636e4 jnp 0x463720 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_463720;
        }
        goto L_4636e6;
        L_463698: COVX(0x463698);
        /* 463698 cmp dword ptr [esp + 0xb4], 0x1 */
        const uint32_t t170 = rd32((gp(g, esp) + 0xb4));
        const uint32_t t171 = 0x1u;
        /* 4636a0 je 0x4637e7 */
        if (t170 == t171) {
        fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
        goto L_4637e7;
        }
        fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
        goto L_4636a6;
        L_46251a: COVX(0x46251a);
        /* 46251a mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 46251d movzx ecx, word ptr [eax + 0x4] */
        ecx = rd16z((gp(g, eax) + 0x4));
        /* 462521 mov edx, 0x1 */
        edx = 0x1u;
        /* 462526 mov dword ptr [esp + 0x1c], edx */
        wr32((gp(g, esp) + 0x1c), edx);
        /* 46252a test dl, cl */
        const uint32_t t172 = (((edx >> 0) & 0xFFu) & ((ecx >> 0) & 0xFFu));
        /* 46252c je 0x462665 */
        if (t172 == 0) {
        fl_z = t172 == 0; fl_s = ((int8_t)t172 < 0);
        goto L_462665;
        }
        fl_z = t172 == 0; fl_s = ((int8_t)t172 < 0);
        goto L_462532;
        L_462444: COVX(0x462444);
        /* 462444 dec ecx */
        const uint32_t t173 = (uint32_t)(ecx - 1u);
        ecx = t173;
        /* 462445 sub eax, 0xc */
        const uint32_t t174 = (uint32_t)(eax - 0xcu);
        const uint32_t t175 = eax;
        eax = t174;
        /* 462448 test ecx, ecx */
        const uint32_t t176 = (ecx & ecx);
        /* 46244a jge 0x4623e7 */
        if (!((int32_t)t176 < 0)) {
        fl_z = t176 == 0; fl_s = ((int32_t)t176 < 0);
        goto L_4623e7;
        }
        fl_z = t176 == 0; fl_s = ((int32_t)t176 < 0);
        goto L_46244c;
        L_4623bb: COVX(0x4623bb);
        /* 4623bb inc edx */
        const uint32_t t177 = (uint32_t)(edx + 1u);
        edx = t177;
        /* 4623bc add eax, 0xc */
        const uint32_t t178 = (uint32_t)(eax + 0xcu);
        eax = t178;
        /* 4623bf cmp edx, dword ptr [esp + 0x34] */
        const uint32_t t179 = edx;
        const uint32_t t180 = rd32((gp(g, esp) + 0x34));
        /* 4623c3 jl 0x462360 */
        if ((int32_t)t179 < (int32_t)t180) {
        fl_z = (uint32_t)t179 == (uint32_t)t180; fl_s = ((int32_t)(uint32_t)(t179 - t180) < 0);
        goto L_462360;
        }
        fl_z = (uint32_t)t179 == (uint32_t)t180; fl_s = ((int32_t)(uint32_t)(t179 - t180) < 0);
        goto L_4623c5;
        L_4637ad: COVX(0x4637ad);
        /* 4637ad fstp st(0) */
        goto L_4637af;
        L_46372e: COVX(0x46372e);
        /* 46372e fld dword ptr [edx + 0x64] */
        const double t181 = (double)ldf((gp(g, edx) + 0x64));
        /* 463731 fld dword ptr [edx + 0xe8] */
        const double t182 = (double)ldf((gp(g, edx) + 0xe8));
        /* 463737 fcompp  */
        const unsigned t183 = cmpcc(t182, t181);
        /* 463739 fnstsw ax */
        ax_sw = X86C_FNSTSW(t183, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46373b test ah, 0x1 */
        /* 46373e jne 0x4637ad */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_4637ad;
        }
        goto L_463740;
        L_4636e6: COVX(0x4636e6);
        /* 4636e6 test esi, 0x2000 */
        const uint32_t t184 = (esi & 0x2000u);
        /* 4636ec jne 0x4636f5 */
        if (t184 != 0) {
        fl_z = t184 == 0; fl_s = ((int32_t)t184 < 0);
        goto L_4636f5;
        }
        fl_z = t184 == 0; fl_s = ((int32_t)t184 < 0);
        goto L_4636ee;
        L_4637e7: COVX(0x4637e7);
        /* 4637e7 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 4637ea mov ecx, dword ptr [esp + 0x74] */
        ecx = rd32((gp(g, esp) + 0x74));
        /* 4637ee mov edx, dword ptr [esp + 0x6c] */
        edx = rd32((gp(g, esp) + 0x6c));
        /* 4637f2 mov dword ptr [eax + 0xb0], ecx */
        wr32((gp(g, eax) + 0xb0), ecx);
        /* 4637f8 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 4637fc fld dword ptr [eax] */
        const double t185 = (double)ldf(gp(g, eax));
        /* 4637fe pop edi */
        const uint32_t t186 = rd32(gp(g, esp));
        esp += 4;
        edi = t186;
        /* 4637ff fadd dword ptr [edx] */
        const double t187 = R(t185 + (double)ldf(gp(g, edx)));
        /* 463801 pop esi */
        const uint32_t t188 = rd32(gp(g, esp));
        esp += 4;
        esi = t188;
        /* 463802 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t187);
        /* 463804 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 463807 fld dword ptr [ebx + 0x14] */
        const double t189 = (double)ldf((gp(g, ebx) + 0x14));
        /* 46380a fadd dword ptr [eax + 0x18] */
        const double t190 = R(t189 + (double)ldf((gp(g, eax) + 0x18)));
        /* 46380d fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t190);
        /* 463810 fld dword ptr [ebx + 0x18] */
        const double t191 = (double)ldf((gp(g, ebx) + 0x18));
        /* 463813 pop ebx */
        const uint32_t t192 = rd32(gp(g, esp));
        esp += 4;
        ebx = t192;
        /* 463814 fadd dword ptr [eax + 0x1c] */
        const double t193 = R(t191 + (double)ldf((gp(g, eax) + 0x1c)));
        /* 463817 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t193);
        /* 46381a mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 46381e mov esp, ebp */
        esp = ebp;
        /* 463820 pop ebp */
        const uint32_t t194 = rd32(gp(g, esp));
        esp += 4;
        ebp = t194;
        /* 463821 ret  */
        esp += 4;
        goto out;
        L_462665: COVX(0x462665);
        /* 462665 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 462668 movzx eax, word ptr [eax + 0x4] */
        eax = rd16z((gp(g, eax) + 0x4));
        /* 46266c or dword ptr [esp + 0x1c], 0x4 */
        const uint32_t t195 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) | 0x4u);
        wr32((gp(g, esp) + 0x1c), t195);
        /* 462671 test al, 0x3 */
        const uint32_t t196 = (((eax >> 0) & 0xFFu) & 0x3u);
        /* 462673 je 0x46280a */
        if (t196 == 0) {
        fl_z = t196 == 0; fl_s = ((int8_t)t196 < 0);
        goto L_46280a;
        }
        fl_z = t196 == 0; fl_s = ((int8_t)t196 < 0);
        goto L_462679;
        L_462532: COVX(0x462532);
        /* 462532 mov ecx, dword ptr [esp + 0x74] */
        ecx = rd32((gp(g, esp) + 0x74));
        /* 462536 cmp ecx, dword ptr [edi + 0x4] */
        const uint32_t t197 = ecx;
        const uint32_t t198 = rd32((gp(g, edi) + 0x4));
        /* 462539 je 0x462665 */
        if (t197 == t198) {
        fl_z = (uint32_t)t197 == (uint32_t)t198; fl_s = ((int32_t)(uint32_t)(t197 - t198) < 0);
        goto L_462665;
        }
        fl_z = (uint32_t)t197 == (uint32_t)t198; fl_s = ((int32_t)(uint32_t)(t197 - t198) < 0);
        goto L_46253f;
        L_4623c5: COVX(0x4623c5);
        /* 4623c5 jmp 0x46244c */
        goto L_46244c;
        L_463740: COVX(0x463740);
        /* 463740 test byte ptr [edx + 0x8c], 0x1c */
        const uint32_t t199 = ((uint32_t)g[(uint32_t)(edx + 0x8cu)] & 0x1cu);
        /* 463747 jne 0x4637ad */
        if (t199 != 0) {
        fl_z = t199 == 0; fl_s = ((int8_t)t199 < 0);
        goto L_4637ad;
        }
        fl_z = t199 == 0; fl_s = ((int8_t)t199 < 0);
        goto L_463749;
        L_4636f5: COVX(0x4636f5);
        /* 4636f5 fld dword ptr [8*edi + 0x1defba4] */
        const double t200 = (double)ldf(g + (uint32_t)(8*edi + 0x1defba4u));
        /* 4636fc fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t200);
        /* 463700 fld dword ptr [esp + 0x70] */
        const double t201 = (double)ldf((gp(g, esp) + 0x70));
        /* 463704 fcomp qword ptr [0x904e28] */
        const unsigned t202 = cmpcc(t201, ldd(g + (uint32_t)(0x904e28u)));
        /* 46370a fnstsw ax */
        ax_sw = X86C_FNSTSW(t202, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46370c test ah, 0x41 */
        /* 46370f jp 0x4637ad */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        goto L_4637ad;
        }
        goto L_463715;
        L_4636ee: COVX(0x4636ee);
        /* 4636ee cmp word ptr [edx + 0x14], 0x0 */
        const uint32_t t203 = rd16z((gp(g, edx) + 0x14));
        const uint32_t t204 = 0x0u;
        /* 4636f3 jne 0x463720 */
        if ((uint16_t)t203 != (uint16_t)t204) {
        fl_z = (uint16_t)t203 == (uint16_t)t204; fl_s = ((int16_t)(uint16_t)(t203 - t204) < 0);
        goto L_463720;
        }
        fl_z = (uint16_t)t203 == (uint16_t)t204; fl_s = ((int16_t)(uint16_t)(t203 - t204) < 0);
        goto L_4636f5;
        L_46280a: COVX(0x46280a);
        /* 46280a mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 46280d mov ax, word ptr [ecx + 0x1c] */
        eax = (eax & 0xFFFF0000u) | ((rd16z((gp(g, ecx) + 0x1c))) & 0xFFFFu);
        /* 462811 or dword ptr [esp + 0x1c], 0x8 */
        const uint32_t t205 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) | 0x8u);
        wr32((gp(g, esp) + 0x1c), t205);
        /* 462816 and ax, 0x3 */
        const uint32_t t206 = (uint32_t)(int32_t)(int16_t)((eax & 0xFFFFu) & 0x3u);
        eax = (eax & 0xFFFF0000u) | (((t206 & 0xFFFFu)) & 0xFFFFu);
        /* 46281a mov word ptr [esp + 0x48], ax */
        wr16((gp(g, esp) + 0x48), (eax & 0xFFFFu));
        /* 46281f je 0x4629f9 */
        if (t206 == 0) {
        fl_z = t206 == 0; fl_s = ((int32_t)t206 < 0);
        goto L_4629f9;
        }
        fl_z = t206 == 0; fl_s = ((int32_t)t206 < 0);
        goto L_462825;
        L_462679: COVX(0x462679);
        /* 462679 test eax, 0x2000 */
        const uint32_t t207 = (eax & 0x2000u);
        /* 46267e jne 0x46280a */
        if (t207 != 0) {
        fl_z = t207 == 0; fl_s = ((int32_t)t207 < 0);
        goto L_46280a;
        }
        fl_z = t207 == 0; fl_s = ((int32_t)t207 < 0);
        goto L_462684;
        L_46253f: COVX(0x46253f);
        /* 46253f fld dword ptr [ebx + 0x6c] */
        const double t208 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 462542 cmp dword ptr [0x1a5a244], edx */
        const uint32_t t209 = rd32(g + (uint32_t)(0x1a5a244u));
        const uint32_t t210 = edx;
        /* 462548 jne 0x46256c */
        if (t209 != t210) {
        { const double n0_ = t208; x[0] = n0_; }
        fl_z = (uint32_t)t209 == (uint32_t)t210; fl_s = ((int32_t)(uint32_t)(t209 - t210) < 0);
        goto L_46256c;
        }
        { const double n0_ = t208; x[0] = n0_; }
        fl_z = (uint32_t)t209 == (uint32_t)t210; fl_s = ((int32_t)(uint32_t)(t209 - t210) < 0);
        goto L_46254a;
        L_463749: COVX(0x463749);
        /* 463749 fld dword ptr [0x109dff0] */
        const double t211 = (double)ldf(g + (uint32_t)(0x109dff0u));
        /* 46374f fcomp dword ptr [edx + 0x34] */
        const unsigned t212 = cmpcc(t211, (double)ldf((gp(g, edx) + 0x34)));
        /* 463752 fnstsw ax */
        ax_sw = X86C_FNSTSW(t212, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463754 test ah, 0x5 */
        /* 463757 jp 0x4637ad */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4637ad;
        }
        goto L_463759;
        L_463715: COVX(0x463715);
        /* 463715 cmp word ptr [edx + 0x14], 0x0 */
        const uint32_t t213 = rd16z((gp(g, edx) + 0x14));
        const uint32_t t214 = 0x0u;
        /* 46371a jne 0x4637ad */
        if ((uint16_t)t213 != (uint16_t)t214) {
        fl_z = (uint16_t)t213 == (uint16_t)t214; fl_s = ((int16_t)(uint16_t)(t213 - t214) < 0);
        goto L_4637ad;
        }
        fl_z = (uint16_t)t213 == (uint16_t)t214; fl_s = ((int16_t)(uint16_t)(t213 - t214) < 0);
        goto L_463720;
        L_4629f9: COVX(0x4629f9);
        /* 4629f9 mov edi, dword ptr [esp + 0x44] */
        edi = rd32((gp(g, esp) + 0x44));
        /* 4629fd lea esi, [ebx + 0x48] */
        esi = (uint32_t)(ebx + 0x48u);
        /* 462a00 xor ebx, ebx */
        ebx = 0u;
        /* 462a02 mov dword ptr [esp + 0x10], esi */
        wr32((gp(g, esp) + 0x10), esi);
        /* 462a06 call 0x4469e0 */
        CALL(sub_4469e0, 0x4469e0u, 0x462a0bu, 0, 0);
        /* 462a0b mov esi, eax */
        esi = eax;
        /* 462a0d cmp esi, 0x2c00 */
        const uint32_t t215 = esi;
        const uint32_t t216 = 0x2c00u;
        /* 462a13 jle 0x462af9 */
        if ((int32_t)t215 <= (int32_t)t216) {
        fl_z = (uint32_t)t215 == (uint32_t)t216; fl_s = ((int32_t)(uint32_t)(t215 - t216) < 0);
        goto L_462af9;
        }
        fl_z = (uint32_t)t215 == (uint32_t)t216; fl_s = ((int32_t)(uint32_t)(t215 - t216) < 0);
        goto L_462a19;
        L_462825: COVX(0x462825);
        /* 462825 mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 462828 mov eax, 0x2000 */
        eax = 0x2000u;
        /* 46282d test word ptr [edx + 0x4], ax */
        const uint32_t t217 = (rd16z((gp(g, edx) + 0x4)) & (eax & 0xFFFFu));
        /* 462831 jne 0x4629f9 */
        if (t217 != 0) {
        fl_z = t217 == 0; fl_s = ((int32_t)t217 < 0);
        goto L_4629f9;
        }
        fl_z = t217 == 0; fl_s = ((int32_t)t217 < 0);
        goto L_462837;
        L_462684: COVX(0x462684);
        /* 462684 cmp dword ptr [0x1a5a244], 0x0 */
        const uint32_t t218 = rd32(g + (uint32_t)(0x1a5a244u));
        const uint32_t t219 = 0x0u;
        /* 46268b fld dword ptr [ebx + 0x6c] */
        const double t220 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 46268e fadd dword ptr [ebx + 0x54] */
        const double t221 = R(t220 + (double)ldf((gp(g, ebx) + 0x54)));
        /* 462691 mov ecx, dword ptr [esp + 0x68] */
        ecx = rd32((gp(g, esp) + 0x68));
        /* 462695 fsub dword ptr [ecx] */
        const double t222 = R(t221 - (double)ldf(gp(g, ecx)));
        /* 462697 fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)t222);
        /* 46269e je 0x4626a8 */
        if (t218 == t219) {
        fl_z = (uint32_t)t218 == (uint32_t)t219; fl_s = ((int32_t)(uint32_t)(t218 - t219) < 0);
        goto L_4626a8;
        }
        fl_z = (uint32_t)t218 == (uint32_t)t219; fl_s = ((int32_t)(uint32_t)(t218 - t219) < 0);
        goto L_4626a0;
        L_46256c: COVX(0x46256c);
        /* 46256c fadd dword ptr [ebx + 0x60] */
        const double t223 = R(x[0] + (double)ldf((gp(g, ebx) + 0x60)));
        /* 46256f mov ecx, dword ptr [esp + 0x30] */
        ecx = rd32((gp(g, esp) + 0x30));
        /* 462573 fsub dword ptr [esp + 0x4c] */
        const double t224 = R(t223 - (double)ldf((gp(g, esp) + 0x4c)));
        /* 462577 fsub dword ptr [ecx] */
        const double t225 = R(t224 - (double)ldf(gp(g, ecx)));
        /* 462579 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t225);
        /* 46257d fld dword ptr [ebx + 0x70] */
        const double t226 = (double)ldf((gp(g, ebx) + 0x70));
        /* 462580 fadd dword ptr [ebx + 0x64] */
        const double t227 = R(t226 + (double)ldf((gp(g, ebx) + 0x64)));
        /* 462583 fsub dword ptr [esp + 0x50] */
        const double t228 = R(t227 - (double)ldf((gp(g, esp) + 0x50)));
        /* 462587 fsub dword ptr [eax + 0x18] */
        const double t229 = R(t228 - (double)ldf((gp(g, eax) + 0x18)));
        /* 46258a fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t229);
        /* 46258e fld dword ptr [ebx + 0x74] */
        const double t230 = (double)ldf((gp(g, ebx) + 0x74));
        /* 462591 fadd dword ptr [ebx + 0x68] */
        const double t231 = R(t230 + (double)ldf((gp(g, ebx) + 0x68)));
        /* 462594 fsub dword ptr [esp + 0x54] */
        const double t232 = R(t231 - (double)ldf((gp(g, esp) + 0x54)));
        { const double n0_ = t232; x[0] = n0_; }
        goto L_462598;
        L_46254a: COVX(0x46254a);
        /* 46254a fadd dword ptr [ebx + 0x54] */
        const double t233 = R(x[0] + (double)ldf((gp(g, ebx) + 0x54)));
        /* 46254d mov edx, dword ptr [esp + 0x30] */
        edx = rd32((gp(g, esp) + 0x30));
        /* 462551 fsub dword ptr [edx] */
        const double t234 = R(t233 - (double)ldf(gp(g, edx)));
        /* 462553 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t234);
        /* 462557 fld dword ptr [ebx + 0x70] */
        const double t235 = (double)ldf((gp(g, ebx) + 0x70));
        /* 46255a fadd dword ptr [ebx + 0x58] */
        const double t236 = R(t235 + (double)ldf((gp(g, ebx) + 0x58)));
        /* 46255d fsub dword ptr [eax + 0x18] */
        const double t237 = R(t236 - (double)ldf((gp(g, eax) + 0x18)));
        /* 462560 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t237);
        /* 462564 fld dword ptr [ebx + 0x74] */
        const double t238 = (double)ldf((gp(g, ebx) + 0x74));
        /* 462567 fadd dword ptr [ebx + 0x5c] */
        const double t239 = R(t238 + (double)ldf((gp(g, ebx) + 0x5c)));
        /* 46256a jmp 0x462598 */
        { const double n0_ = t239; x[0] = n0_; }
        goto L_462598;
        L_463759: COVX(0x463759);
        /* 463759 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 46375c fld dword ptr [eax] */
        const double t240 = (double)ldf(gp(g, eax));
        /* 46375e mov edx, dword ptr [esp + 0x30] */
        edx = rd32((gp(g, esp) + 0x30));
        /* 463762 fld qword ptr [0x904e98] */
        const double t241 = ldd(g + (uint32_t)(0x904e98u));
        /* 463768 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 46376b fmul st(1), st */
        const double t242 = R(t240 * t241);
        /* 46376d xor ebx, ebx */
        ebx = 0u;
        /* 46376f fxch st(1) */
        /* 463771 fsubr dword ptr [edx] */
        const double t243 = R((double)ldf(gp(g, edx)) - t242);
        /* 463773 fstp dword ptr [edx] */
        stf(gp(g, edx), (float)t243);
        /* 463775 fld dword ptr [ecx + 0x18] */
        const double t244 = (double)ldf((gp(g, ecx) + 0x18));
        /* 463778 fld dword ptr [eax + 0x4] */
        const double t245 = (double)ldf((gp(g, eax) + 0x4));
        /* 46377b fmul st, st(2) */
        const double t246 = R(t245 * t241);
        /* 46377d fsubp st(1), st */
        const double t247 = R(t244 - t246);
        /* 46377f fstp dword ptr [ecx + 0x18] */
        stf((gp(g, ecx) + 0x18), (float)t247);
        /* 463782 fld dword ptr [eax + 0x8] */
        const double t248 = (double)ldf((gp(g, eax) + 0x8));
        /* 463785 fmulp st(1), st */
        const double t249 = R(t241 * t248);
        /* 463787 fsubr dword ptr [ecx + 0x1c] */
        const double t250 = R((double)ldf((gp(g, ecx) + 0x1c)) - t249);
        /* 46378a fstp dword ptr [ecx + 0x1c] */
        stf((gp(g, ecx) + 0x1c), (float)t250);
        /* 46378d mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 463790 fst dword ptr [eax] */
        stf(gp(g, eax), (float)x[0]);
        /* 463792 fst dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)x[0]);
        /* 463795 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)x[0]);
        /* 463798 call 0x464cc0 */
        CALL(sub_464cc0, 0x464cc0u, 0x46379du, 0, 0);
        /* 46379d mov eax, dword ptr [esp + 0x28] */
        eax = rd32((gp(g, esp) + 0x28));
        /* 4637a1 pop edi */
        const uint32_t t251 = rd32(gp(g, esp));
        esp += 4;
        edi = t251;
        /* 4637a2 pop esi */
        const uint32_t t252 = rd32(gp(g, esp));
        esp += 4;
        esi = t252;
        /* 4637a3 pop ebx */
        const uint32_t t253 = rd32(gp(g, esp));
        esp += 4;
        ebx = t253;
        /* 4637a4 mov esp, ebp */
        esp = ebp;
        /* 4637a6 pop ebp */
        const uint32_t t254 = rd32(gp(g, esp));
        esp += 4;
        ebp = t254;
        /* 4637a7 ret  */
        esp += 4;
        goto out;
        L_462af9: COVX(0x462af9);
        /* 462af9 mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        /* 462afd mov eax, dword ptr [ebx + 0x6c] */
        eax = rd32((gp(g, ebx) + 0x6c));
        /* 462b00 mov ecx, dword ptr [ebx + 0x70] */
        ecx = rd32((gp(g, ebx) + 0x70));
        /* 462b03 mov edx, dword ptr [ebx + 0x74] */
        edx = rd32((gp(g, ebx) + 0x74));
        /* 462b06 mov dword ptr [esp + 0xb8], eax */
        wr32((gp(g, esp) + 0xb8), eax);
        /* 462b0d mov eax, dword ptr [ebx + 0x54] */
        eax = rd32((gp(g, ebx) + 0x54));
        /* 462b10 mov dword ptr [esp + 0x78], eax */
        wr32((gp(g, esp) + 0x78), eax);
        /* 462b14 fld dword ptr [esp + 0x78] */
        const double t255 = (double)ldf((gp(g, esp) + 0x78));
        /* 462b18 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 462b1c fsub dword ptr [eax] */
        const double t256 = R(t255 - (double)ldf(gp(g, eax)));
        /* 462b1e mov dword ptr [esp + 0xbc], ecx */
        wr32((gp(g, esp) + 0xbc), ecx);
        /* 462b25 mov ecx, dword ptr [ebx + 0x58] */
        ecx = rd32((gp(g, ebx) + 0x58));
        /* 462b28 mov dword ptr [esp + 0x7c], ecx */
        wr32((gp(g, esp) + 0x7c), ecx);
        /* 462b2c fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t256);
        /* 462b30 mov dword ptr [esp + 0xc0], edx */
        wr32((gp(g, esp) + 0xc0), edx);
        /* 462b37 fld dword ptr [esp + 0x7c] */
        const double t257 = (double)ldf((gp(g, esp) + 0x7c));
        /* 462b3b mov edx, dword ptr [ebx + 0x5c] */
        edx = rd32((gp(g, ebx) + 0x5c));
        /* 462b3e fsub dword ptr [eax + 0x4] */
        const double t258 = R(t257 - (double)ldf((gp(g, eax) + 0x4)));
        /* 462b41 mov dword ptr [esp + 0x80], edx */
        wr32((gp(g, esp) + 0x80), edx);
        /* 462b48 fstp dword ptr [esp + 0x7c] */
        stf((gp(g, esp) + 0x7c), (float)t258);
        /* 462b4c fld dword ptr [esp + 0x80] */
        const double t259 = (double)ldf((gp(g, esp) + 0x80));
        /* 462b53 fsub dword ptr [eax + 0x8] */
        const double t260 = R(t259 - (double)ldf((gp(g, eax) + 0x8)));
        /* 462b56 fstp dword ptr [esp + 0x80] */
        stf((gp(g, esp) + 0x80), (float)t260);
        /* 462b5d fld dword ptr [esp + 0xb8] */
        const double t261 = (double)ldf((gp(g, esp) + 0xb8));
        /* 462b64 fmul st(0), st */
        const double t262 = R(t261 * t261);
        /* 462b66 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t262);
        /* 462b6a fld dword ptr [esp + 0xbc] */
        const double t263 = (double)ldf((gp(g, esp) + 0xbc));
        /* 462b71 fmul st(0), st */
        const double t264 = R(t263 * t263);
        /* 462b73 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t264);
        /* 462b77 fld dword ptr [esp + 0xc0] */
        const double t265 = (double)ldf((gp(g, esp) + 0xc0));
        /* 462b7e fmul st(0), st */
        const double t266 = R(t265 * t265);
        /* 462b80 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t266);
        /* 462b84 fld dword ptr [esp + 0x14] */
        const double t267 = (double)ldf((gp(g, esp) + 0x14));
        /* 462b88 fadd dword ptr [esp + 0x20] */
        const double t268 = R(t267 + (double)ldf((gp(g, esp) + 0x20)));
        /* 462b8c fadd dword ptr [esp + 0xc] */
        const double t269 = R(t268 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462b90 fldz  */
        /* 462b92 fcom st(1) */
        const unsigned t270 = cmpcc(0.0, t269);
        /* 462b94 fnstsw ax */
        ax_sw = X86C_FNSTSW(t270, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462b96 test ah, 0x5 */
        /* 462b99 jp 0x462b9f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t269; x[0] = n0_; x[1] = n1_; }
        goto L_462b9f;
        }
        { const double n0_ = 0.0; const double n1_ = t269; x[0] = n0_; x[1] = n1_; }
        goto L_462b9b;
        L_462a19: COVX(0x462a19);
        /* 462a19 mov esi, dword ptr [esp + 0x10] */
        esi = rd32((gp(g, esp) + 0x10));
        /* 462a1d fld dword ptr [esi + 0x4] */
        const double t271 = (double)ldf((gp(g, esi) + 0x4));
        /* 462a20 fld dword ptr [0x1de94a4] */
        const double t272 = (double)ldf(g + (uint32_t)(0x1de94a4u));
        /* 462a26 fld st(0) */
        /* 462a28 fmulp st(2), st */
        const double t273 = R(t271 * t272);
        /* 462a2a fxch st(1) */
        /* 462a2c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t273);
        /* 462a30 fld dword ptr [esp + 0x14] */
        const double t274 = (double)ldf((gp(g, esp) + 0x14));
        /* 462a34 fld dword ptr [0x1de94a0] */
        const double t275 = (double)ldf(g + (uint32_t)(0x1de94a0u));
        /* 462a3a fld st(0) */
        /* 462a3c fmul dword ptr [esi] */
        const double t276 = R(t275 * (double)ldf(gp(g, esi)));
        /* 462a3e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t276);
        /* 462a42 fld dword ptr [esp + 0x14] */
        const double t277 = (double)ldf((gp(g, esp) + 0x14));
        /* 462a46 faddp st(2), st */
        const double t278 = R(t274 + t277);
        /* 462a48 fld dword ptr [esi + 0x8] */
        const double t279 = (double)ldf((gp(g, esi) + 0x8));
        /* 462a4b fld dword ptr [0x1de94a8] */
        const double t280 = (double)ldf(g + (uint32_t)(0x1de94a8u));
        /* 462a51 fld st(0) */
        /* 462a53 fmulp st(2), st */
        const double t281 = R(t279 * t280);
        /* 462a55 fxch st(1) */
        /* 462a57 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t281);
        /* 462a5b fld dword ptr [esp + 0x14] */
        const double t282 = (double)ldf((gp(g, esp) + 0x14));
        /* 462a5f faddp st(3), st */
        const double t283 = R(t278 + t282);
        /* 462a61 fxch st(2) */
        /* 462a63 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t283);
        /* 462a67 fld dword ptr [esp + 0x14] */
        const double t284 = (double)ldf((gp(g, esp) + 0x14));
        /* 462a6b fcomp dword ptr [0x8af004] */
        const unsigned t285 = cmpcc(t284, (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 462a71 fnstsw ax */
        ax_sw = X86C_FNSTSW(t285, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462a73 test ah, 0x5 */
        /* 462a76 jp 0x462abf */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t275; const double n1_ = t280; const double n2_ = t272; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_462abf;
        }
        { const double n0_ = t275; const double n1_ = t280; const double n2_ = t272; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_462a78;
        L_462837: COVX(0x462837);
        /* 462837 test dword ptr [ecx + 0x8c], 0x100 */
        const uint32_t t286 = (rd32((gp(g, ecx) + 0x8c)) & 0x100u);
        /* 462841 jne 0x4629f9 */
        if (t286 != 0) {
        fl_z = t286 == 0; fl_s = ((int32_t)t286 < 0);
        goto L_4629f9;
        }
        fl_z = t286 == 0; fl_s = ((int32_t)t286 < 0);
        goto L_462847;
        L_4626a8: COVX(0x4626a8);
        /* 4626a8 fld dword ptr [ebx + 0x70] */
        const double t287 = (double)ldf((gp(g, ebx) + 0x70));
        /* 4626ab fadd dword ptr [ebx + 0x58] */
        const double t288 = R(t287 + (double)ldf((gp(g, ebx) + 0x58)));
        /* 4626ae fsub dword ptr [ebx + 0x8] */
        const double t289 = R(t288 - (double)ldf((gp(g, ebx) + 0x8)));
        { const double n0_ = t289; x[0] = n0_; }
        goto L_4626b1;
        L_4626a0: COVX(0x4626a0);
        /* 4626a0 fld dword ptr [0x8af004] */
        const double t290 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4626a6 jmp 0x4626b1 */
        { const double n0_ = t290; x[0] = n0_; }
        goto L_4626b1;
        L_462598: COVX(0x462598);
        /* 462598 fsub dword ptr [eax + 0x1c] */
        const double t291 = R(x[0] - (double)ldf((gp(g, eax) + 0x1c)));
        /* 46259b lea eax, [esp + 0x38] */
        eax = (uint32_t)(esp + 0x38u);
        /* 46259f fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t291);
        /* 4625a3 call 0x77fc30 */
        CALL(sub_77fc30, 0x77fc30u, 0x4625a8u, 0, 1);
        /* 4625a8 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)x[0]);
        /* 4625ac fld dword ptr [0x8af004] */
        const double t292 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4625b2 fcomp dword ptr [esp + 0x48] */
        const unsigned t293 = cmpcc(t292, (double)ldf((gp(g, esp) + 0x48)));
        /* 4625b6 fnstsw ax */
        ax_sw = X86C_FNSTSW(t293, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4625b8 test ah, 0x44 */
        /* 4625bb jnp 0x462665 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_462665;
        }
        goto L_4625c1;
        L_462b9f: COVX(0x462b9f);
        /* 462b9f fstp st(1) */
        goto L_462ba1;
        L_462b9b: COVX(0x462b9b);
        /* 462b9b fstp st(0) */
        /* 462b9d jmp 0x462ba1 */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_462ba1;
        L_462abf: COVX(0x462abf);
        /* 462abf mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 462ac3 fstp st(0) */
        /* 462ac5 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 462ac9 fstp st(0) */
        /* 462acb mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 462ace fstp st(0) */
        /* 462ad0 push edx */
        const uint32_t t294 = edx;
        esp -= 4; wr32(gp(g, esp), t294);
        /* 462ad1 mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 462ad4 push eax */
        const uint32_t t295 = eax;
        esp -= 4; wr32(gp(g, esp), t295);
        /* 462ad5 movsx eax, byte ptr [edx] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(edx)];
        /* 462ad8 push ecx */
        const uint32_t t296 = ecx;
        esp -= 4; wr32(gp(g, esp), t296);
        /* 462ad9 call 0x463870 */
        CALL(sub_463870, 0x463870u, 0x462adeu, 0, 0);
        /* 462ade add esp, 0xc */
        const uint32_t t297 = (uint32_t)(esp + 0xcu);
        esp = t297;
        /* 462ae1 xor ebx, ebx */
        ebx = 0u;
        /* 462ae3 call 0x4469e0 */
        CALL(sub_4469e0, 0x4469e0u, 0x462ae8u, 0, 0);
        /* 462ae8 fld dword ptr [0x8af004] */
        const double t298 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462aee mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        /* 462af2 mov esi, eax */
        esi = eax;
        /* 462af4 jmp 0x462c14 */
        { const double n0_ = t298; x[0] = n0_; }
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_462c14;
        L_462a78: COVX(0x462a78);
        /* 462a78 fld qword ptr [0x904dd0] */
        const double t299 = ldd(g + (uint32_t)(0x904dd0u));
        /* 462a7e lea edi, [esp + 0xd0] */
        edi = (uint32_t)(esp + 0xd0u);
        /* 462a85 fmul st(1), st */
        const double t300 = R(x[0] * t299);
        /* 462a87 fxch st(1) */
        /* 462a89 fstp dword ptr [esp + 0xd0] */
        stf((gp(g, esp) + 0xd0), (float)t300);
        /* 462a90 fmul st(2), st */
        const double t301 = R(x[2] * t299);
        /* 462a92 fxch st(2) */
        /* 462a94 fstp dword ptr [esp + 0xd4] */
        stf((gp(g, esp) + 0xd4), (float)t301);
        /* 462a9b fmulp st(1), st */
        const double t302 = R(t299 * x[1]);
        /* 462a9d fstp dword ptr [esp + 0xd8] */
        stf((gp(g, esp) + 0xd8), (float)t302);
        /* 462aa4 call 0x4469e0 */
        CALL(sub_4469e0, 0x4469e0u, 0x462aa9u, 0, 0);
        /* 462aa9 or dword ptr [esp + 0x1c], 0x12 */
        const uint32_t t303 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) | 0x12u);
        wr32((gp(g, esp) + 0x1c), t303);
        /* 462aae fld dword ptr [0x8af004] */
        const double t304 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462ab4 mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        /* 462ab8 mov esi, eax */
        esi = eax;
        /* 462aba jmp 0x462c19 */
        { const double n0_ = t304; x[0] = n0_; }
        fl_z = t303 == 0; fl_s = ((int32_t)t303 < 0);
        goto L_462c19;
        L_462847: COVX(0x462847);
        /* 462847 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 46284a mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 46284c mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 46284f mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 462852 mov dword ptr [esp + 0x90], ecx */
        wr32((gp(g, esp) + 0x90), ecx);
        /* 462859 fld dword ptr [esp + 0x90] */
        const double t305 = (double)ldf((gp(g, esp) + 0x90));
        /* 462860 fmul st(0), st */
        const double t306 = R(t305 * t305);
        /* 462862 mov dword ptr [esp + 0x94], edx */
        wr32((gp(g, esp) + 0x94), edx);
        /* 462869 mov dword ptr [esp + 0x98], eax */
        wr32((gp(g, esp) + 0x98), eax);
        /* 462870 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t306);
        /* 462874 fld dword ptr [esp + 0x94] */
        const double t307 = (double)ldf((gp(g, esp) + 0x94));
        /* 46287b fmul st(0), st */
        const double t308 = R(t307 * t307);
        /* 46287d fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t308);
        /* 462881 fld dword ptr [esp + 0x98] */
        const double t309 = (double)ldf((gp(g, esp) + 0x98));
        /* 462888 fmul st(0), st */
        const double t310 = R(t309 * t309);
        /* 46288a fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t310);
        /* 46288e fld dword ptr [esp + 0x20] */
        const double t311 = (double)ldf((gp(g, esp) + 0x20));
        /* 462892 fadd dword ptr [esp + 0x10] */
        const double t312 = R(t311 + (double)ldf((gp(g, esp) + 0x10)));
        /* 462896 fadd dword ptr [esp + 0x14] */
        const double t313 = R(t312 + (double)ldf((gp(g, esp) + 0x14)));
        /* 46289a fldz  */
        /* 46289c fcom st(1) */
        const unsigned t314 = cmpcc(0.0, t313);
        /* 46289e fnstsw ax */
        ax_sw = X86C_FNSTSW(t314, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4628a0 test ah, 0x5 */
        /* 4628a3 jp 0x4628a9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t313; x[0] = n0_; x[1] = n1_; }
        goto L_4628a9;
        }
        { const double n0_ = 0.0; const double n1_ = t313; x[0] = n0_; x[1] = n1_; }
        goto L_4628a5;
        L_4626b1: COVX(0x4626b1);
        /* 4626b1 fstp dword ptr [esp + 0x88] */
        stf((gp(g, esp) + 0x88), (float)x[0]);
        /* 4626b8 fld dword ptr [ebx + 0x74] */
        const double t315 = (double)ldf((gp(g, ebx) + 0x74));
        /* 4626bb fadd dword ptr [ebx + 0x5c] */
        const double t316 = R(t315 + (double)ldf((gp(g, ebx) + 0x5c)));
        /* 4626be fsub dword ptr [ebx + 0xc] */
        const double t317 = R(t316 - (double)ldf((gp(g, ebx) + 0xc)));
        /* 4626c1 fstp dword ptr [esp + 0x8c] */
        stf((gp(g, esp) + 0x8c), (float)t317);
        /* 4626c8 fld dword ptr [esp + 0x84] */
        const double t318 = (double)ldf((gp(g, esp) + 0x84));
        /* 4626cf fmul st(0), st */
        const double t319 = R(t318 * t318);
        /* 4626d1 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t319);
        /* 4626d5 fld dword ptr [esp + 0x88] */
        const double t320 = (double)ldf((gp(g, esp) + 0x88));
        /* 4626dc fmul st(0), st */
        const double t321 = R(t320 * t320);
        /* 4626de fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t321);
        /* 4626e2 fld dword ptr [esp + 0x8c] */
        const double t322 = (double)ldf((gp(g, esp) + 0x8c));
        /* 4626e9 fmul st(0), st */
        const double t323 = R(t322 * t322);
        /* 4626eb fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t323);
        /* 4626ef fld dword ptr [esp + 0x10] */
        const double t324 = (double)ldf((gp(g, esp) + 0x10));
        /* 4626f3 fadd dword ptr [esp + 0x48] */
        const double t325 = R(t324 + (double)ldf((gp(g, esp) + 0x48)));
        /* 4626f7 fadd dword ptr [esp + 0x20] */
        const double t326 = R(t325 + (double)ldf((gp(g, esp) + 0x20)));
        /* 4626fb fldz  */
        /* 4626fd fcom st(1) */
        const unsigned t327 = cmpcc(0.0, t326);
        /* 4626ff fnstsw ax */
        ax_sw = X86C_FNSTSW(t327, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462701 test ah, 0x5 */
        /* 462704 jp 0x46270a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t326; x[0] = n0_; x[1] = n1_; }
        goto L_46270a;
        }
        { const double n0_ = 0.0; const double n1_ = t326; x[0] = n0_; x[1] = n1_; }
        goto L_462706;
        L_4625c1: COVX(0x4625c1);
        /* 4625c1 lea esi, [esp + 0x38] */
        esi = (uint32_t)(esp + 0x38u);
        /* 4625c5 call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x4625cau, 0, 1);
        /* 4625ca fstp st(0) */
        /* 4625cc test dword ptr [edi], 0x100 */
        const uint32_t t328 = (rd32(gp(g, edi)) & 0x100u);
        /* 4625d2 fld dword ptr [esp + 0x3c] */
        const double t329 = (double)ldf((gp(g, esp) + 0x3c));
        /* 4625d6 je 0x462609 */
        if (t328 == 0) {
        { const double n0_ = t329; x[0] = n0_; }
        fl_z = t328 == 0; fl_s = ((int32_t)t328 < 0);
        goto L_462609;
        }
        { const double n0_ = t329; x[0] = n0_; }
        fl_z = t328 == 0; fl_s = ((int32_t)t328 < 0);
        goto L_4625d8;
        L_462ba1: COVX(0x462ba1);
        /* 462ba1 call 0x8290a0 */
        CALL(sub_8290a0, 0x8290a0u, 0x462ba6u, 1, 1);
        /* 462ba6 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 462baa fld dword ptr [esp + 0xc] */
        const double t330 = (double)ldf((gp(g, esp) + 0xc));
        /* 462bae fld dword ptr [0x8af004] */
        const double t331 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462bb4 fcom st(1) */
        const unsigned t332 = cmpcc(t331, t330);
        /* 462bb6 fnstsw ax */
        ax_sw = X86C_FNSTSW(t332, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462bb8 fstp st(1) */
        /* 462bba test ah, 0x1 */
        /* 462bbd je 0x462c14 */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        { const double n0_ = t331; x[0] = n0_; }
        goto L_462c14;
        }
        { const double n0_ = t331; x[0] = n0_; }
        goto L_462bbf;
        L_462c14: COVX(0x462c14);
        /* 462c14 or dword ptr [esp + 0x1c], 0x2 */
        const uint32_t t333 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) | 0x2u);
        wr32((gp(g, esp) + 0x1c), t333);
        fl_z = t333 == 0; fl_s = ((int32_t)t333 < 0);
        goto L_462c19;
        L_462c19: COVX(0x462c19);
        /* 462c19 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 462c1c movzx ecx, word ptr [edi + 0x4] */
        ecx = rd16z((gp(g, edi) + 0x4));
        /* 462c20 test cl, 0x2 */
        const uint32_t t334 = (((ecx >> 0) & 0xFFu) & 0x2u);
        /* 462c23 jne 0x463644 */
        if (t334 != 0) {
        fl_z = t334 == 0; fl_s = ((int8_t)t334 < 0);
        goto L_463644;
        }
        fl_z = t334 == 0; fl_s = ((int8_t)t334 < 0);
        goto L_462c29;
        L_4628a9: COVX(0x4628a9);
        /* 4628a9 fstp st(1) */
        goto L_4628ab;
        L_4628a5: COVX(0x4628a5);
        /* 4628a5 fstp st(0) */
        /* 4628a7 jmp 0x4628ab */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4628ab;
        L_46270a: COVX(0x46270a);
        /* 46270a fstp st(1) */
        goto L_46270c;
        L_462706: COVX(0x462706);
        /* 462706 fstp st(0) */
        /* 462708 jmp 0x46270c */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_46270c;
        L_462609: COVX(0x462609);
        /* 462609 fmul dword ptr [ebx + 0x4c] */
        const double t335 = R(x[0] * (double)ldf((gp(g, ebx) + 0x4c)));
        /* 46260c fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t335);
        /* 462610 fld dword ptr [esp + 0x10] */
        const double t336 = (double)ldf((gp(g, esp) + 0x10));
        /* 462614 fld dword ptr [ebx + 0x48] */
        const double t337 = (double)ldf((gp(g, ebx) + 0x48));
        /* 462617 fmul dword ptr [esp + 0x38] */
        const double t338 = R(t337 * (double)ldf((gp(g, esp) + 0x38)));
        /* 46261b fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t338);
        /* 46261f fadd dword ptr [esp + 0x10] */
        const double t339 = R(t336 + (double)ldf((gp(g, esp) + 0x10)));
        /* 462623 fld dword ptr [ebx + 0x50] */
        const double t340 = (double)ldf((gp(g, ebx) + 0x50));
        /* 462626 fmul dword ptr [esp + 0x40] */
        const double t341 = R(t340 * (double)ldf((gp(g, esp) + 0x40)));
        /* 46262a fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t341);
        /* 46262e fadd dword ptr [esp + 0x10] */
        const double t342 = R(t339 + (double)ldf((gp(g, esp) + 0x10)));
        { const double n0_ = t342; x[0] = n0_; }
        goto L_462632;
        L_4625d8: COVX(0x4625d8);
        /* 4625d8 fld dword ptr [0x8af004] */
        const double t343 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4625de fcomp st(1) */
        const unsigned t344 = cmpcc(t343, x[0]);
        /* 4625e0 fnstsw ax */
        ax_sw = X86C_FNSTSW(t344, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4625e2 test ah, 0x5 */
        /* 4625e5 jp 0x462609 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_462609;
        }
        goto L_4625e7;
        L_462bbf: COVX(0x462bbf);
        /* 462bbf cmp word ptr [esp + 0x48], 0x0 */
        const uint32_t t345 = rd16z((gp(g, esp) + 0x48));
        const uint32_t t346 = 0x0u;
        /* 462bc5 je 0x462c19 */
        if ((uint16_t)t345 == (uint16_t)t346) {
        fl_z = (uint16_t)t345 == (uint16_t)t346; fl_s = ((int16_t)(uint16_t)(t345 - t346) < 0);
        goto L_462c19;
        }
        fl_z = (uint16_t)t345 == (uint16_t)t346; fl_s = ((int16_t)(uint16_t)(t345 - t346) < 0);
        goto L_462bc7;
        L_463644: COVX(0x463644);
        /* 463644 mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        /* 463647 jmp 0x46364f */
        goto L_46364f;
        L_462c29: COVX(0x462c29);
        /* 462c29 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 462c2d mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 462c2f test edx, 0x401000 */
        const uint32_t t347 = (edx & 0x401000u);
        /* 462c35 jne 0x463644 */
        if (t347 != 0) {
        fl_z = t347 == 0; fl_s = ((int32_t)t347 < 0);
        goto L_463644;
        }
        fl_z = t347 == 0; fl_s = ((int32_t)t347 < 0);
        goto L_462c3b;
        L_4628ab: COVX(0x4628ab);
        /* 4628ab call 0x8290a0 */
        CALL(sub_8290a0, 0x8290a0u, 0x4628b0u, 1, 1);
        /* 4628b0 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 4628b4 fld dword ptr [esp + 0x14] */
        const double t348 = (double)ldf((gp(g, esp) + 0x14));
        /* 4628b8 fcomp dword ptr [0x8af004] */
        const unsigned t349 = cmpcc(t348, (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 4628be fnstsw ax */
        ax_sw = X86C_FNSTSW(t349, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4628c0 test ah, 0x44 */
        /* 4628c3 jnp 0x4629f9 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_4629f9;
        }
        goto L_4628c9;
        L_46270c: COVX(0x46270c);
        /* 46270c call 0x8290a0 */
        CALL(sub_8290a0, 0x8290a0u, 0x462711u, 1, 1);
        /* 462711 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 462715 fld dword ptr [esp + 0x20] */
        const double t350 = (double)ldf((gp(g, esp) + 0x20));
        /* 462719 fcomp dword ptr [0x8af004] */
        const unsigned t351 = cmpcc(t350, (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 46271f fnstsw ax */
        ax_sw = X86C_FNSTSW(t351, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462721 test ah, 0x44 */
        /* 462724 jnp 0x46280a */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_46280a;
        }
        goto L_46272a;
        L_462632: COVX(0x462632);
        /* 462632 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 462636 fld dword ptr [esp + 0x10] */
        const double t352 = (double)ldf((gp(g, esp) + 0x10));
        /* 46263a fcomp qword ptr [0x905818] */
        const unsigned t353 = cmpcc(t352, ldd(g + (uint32_t)(0x905818u)));
        /* 462640 fnstsw ax */
        ax_sw = X86C_FNSTSW(t353, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462642 test ah, 0x5 */
        /* 462645 jnp 0x46265d */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_46265d;
        }
        goto L_462647;
        L_4625e7: COVX(0x4625e7);
        /* 4625e7 call 0x86bf10 */
        CALL(sub_86bf10, 0x86bf10u, 0x4625ecu, 1, 1);
        /* 4625ec fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 4625f0 fld dword ptr [esp + 0x10] */
        const double t354 = (double)ldf((gp(g, esp) + 0x10));
        /* 4625f4 fmul qword ptr [0x904db8] */
        const double t355 = R(t354 * ldd(g + (uint32_t)(0x904db8u)));
        /* 4625fa call 0x8287c0 */
        { const double n0_ = t355; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x4625ffu, 1, 0);
        /* 4625ff mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 462603 fild dword ptr [esp + 0x10] */
        const double t356 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 462607 jmp 0x462632 */
        { const double n0_ = t356; x[0] = n0_; }
        goto L_462632;
        L_462bc7: COVX(0x462bc7);
        /* 462bc7 fld dword ptr [esp + 0xb8] */
        const double t357 = (double)ldf((gp(g, esp) + 0xb8));
        /* 462bce fmul dword ptr [esp + 0x78] */
        const double t358 = R(t357 * (double)ldf((gp(g, esp) + 0x78)));
        /* 462bd2 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t358);
        /* 462bd6 fld dword ptr [esp + 0xc] */
        const double t359 = (double)ldf((gp(g, esp) + 0xc));
        /* 462bda fld dword ptr [esp + 0xbc] */
        const double t360 = (double)ldf((gp(g, esp) + 0xbc));
        /* 462be1 fmul dword ptr [esp + 0x7c] */
        const double t361 = R(t360 * (double)ldf((gp(g, esp) + 0x7c)));
        /* 462be5 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t361);
        /* 462be9 fadd dword ptr [esp + 0xc] */
        const double t362 = R(t359 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462bed fld dword ptr [esp + 0xc0] */
        const double t363 = (double)ldf((gp(g, esp) + 0xc0));
        /* 462bf4 fmul dword ptr [esp + 0x80] */
        const double t364 = R(t363 * (double)ldf((gp(g, esp) + 0x80)));
        /* 462bfb fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t364);
        /* 462bff fadd dword ptr [esp + 0xc] */
        const double t365 = R(t362 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462c03 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t365);
        /* 462c07 fld dword ptr [esp + 0xc] */
        const double t366 = (double)ldf((gp(g, esp) + 0xc));
        /* 462c0b fcomp st(1) */
        const unsigned t367 = cmpcc(t366, x[0]);
        /* 462c0d fnstsw ax */
        ax_sw = X86C_FNSTSW(t367, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462c0f test ah, 0x41 */
        /* 462c12 jne 0x462c19 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_462c19;
        }
        goto L_462c14;
        L_46364f: COVX(0x46364f);
        /* 46364f fstp st(0) */
        goto L_463651;
        L_462c3b: COVX(0x462c3b);
        /* 462c3b cmp esi, 0x2c00 */
        const uint32_t t368 = esi;
        const uint32_t t369 = 0x2c00u;
        /* 462c41 mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        /* 462c44 jg 0x462d08 */
        if ((int32_t)t368 > (int32_t)t369) {
        fl_z = (uint32_t)t368 == (uint32_t)t369; fl_s = ((int32_t)(uint32_t)(t368 - t369) < 0);
        goto L_462d08;
        }
        fl_z = (uint32_t)t368 == (uint32_t)t369; fl_s = ((int32_t)(uint32_t)(t368 - t369) < 0);
        goto L_462c4a;
        L_4628c9: COVX(0x4628c9);
        /* 4628c9 lea esi, [esp + 0x90] */
        esi = (uint32_t)(esp + 0x90u);
        /* 4628d0 call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x4628d5u, 0, 1);
        /* 4628d5 fstp st(0) */
        /* 4628d7 fld dword ptr [ebx + 0x6c] */
        const double t370 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 4628da mov ecx, dword ptr [esp + 0x68] */
        ecx = rd32((gp(g, esp) + 0x68));
        /* 4628de fadd dword ptr [ebx + 0x54] */
        const double t371 = R(t370 + (double)ldf((gp(g, ebx) + 0x54)));
        /* 4628e1 fsub dword ptr [ecx] */
        const double t372 = R(t371 - (double)ldf(gp(g, ecx)));
        /* 4628e3 fadd dword ptr [esp + 0x58] */
        const double t373 = R(t372 + (double)ldf((gp(g, esp) + 0x58)));
        /* 4628e7 fstp dword ptr [esp + 0x9c] */
        stf((gp(g, esp) + 0x9c), (float)t373);
        /* 4628ee fld dword ptr [ebx + 0x70] */
        const double t374 = (double)ldf((gp(g, ebx) + 0x70));
        /* 4628f1 fadd dword ptr [ebx + 0x58] */
        const double t375 = R(t374 + (double)ldf((gp(g, ebx) + 0x58)));
        /* 4628f4 fsub dword ptr [ebx + 0x8] */
        const double t376 = R(t375 - (double)ldf((gp(g, ebx) + 0x8)));
        /* 4628f7 fadd dword ptr [esp + 0x5c] */
        const double t377 = R(t376 + (double)ldf((gp(g, esp) + 0x5c)));
        /* 4628fb fstp dword ptr [esp + 0xa0] */
        stf((gp(g, esp) + 0xa0), (float)t377);
        /* 462902 fld dword ptr [ebx + 0x74] */
        const double t378 = (double)ldf((gp(g, ebx) + 0x74));
        /* 462905 fadd dword ptr [ebx + 0x5c] */
        const double t379 = R(t378 + (double)ldf((gp(g, ebx) + 0x5c)));
        /* 462908 fsub dword ptr [ebx + 0xc] */
        const double t380 = R(t379 - (double)ldf((gp(g, ebx) + 0xc)));
        /* 46290b fadd dword ptr [esp + 0x60] */
        const double t381 = R(t380 + (double)ldf((gp(g, esp) + 0x60)));
        /* 46290f fstp dword ptr [esp + 0xa4] */
        stf((gp(g, esp) + 0xa4), (float)t381);
        /* 462916 fld dword ptr [esp + 0x9c] */
        const double t382 = (double)ldf((gp(g, esp) + 0x9c));
        /* 46291d fmul st(0), st */
        const double t383 = R(t382 * t382);
        /* 46291f fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t383);
        /* 462923 fld dword ptr [esp + 0xa0] */
        const double t384 = (double)ldf((gp(g, esp) + 0xa0));
        /* 46292a fmul st(0), st */
        const double t385 = R(t384 * t384);
        /* 46292c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t385);
        /* 462930 fld dword ptr [esp + 0xa4] */
        const double t386 = (double)ldf((gp(g, esp) + 0xa4));
        /* 462937 fmul st(0), st */
        const double t387 = R(t386 * t386);
        /* 462939 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t387);
        /* 46293d fld dword ptr [esp + 0x14] */
        const double t388 = (double)ldf((gp(g, esp) + 0x14));
        /* 462941 fadd dword ptr [esp + 0x20] */
        const double t389 = R(t388 + (double)ldf((gp(g, esp) + 0x20)));
        /* 462945 fadd dword ptr [esp + 0x10] */
        const double t390 = R(t389 + (double)ldf((gp(g, esp) + 0x10)));
        /* 462949 fldz  */
        /* 46294b fcom st(1) */
        const unsigned t391 = cmpcc(0.0, t390);
        /* 46294d fnstsw ax */
        ax_sw = X86C_FNSTSW(t391, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46294f test ah, 0x5 */
        /* 462952 jp 0x462958 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t390; x[0] = n0_; x[1] = n1_; }
        goto L_462958;
        }
        { const double n0_ = 0.0; const double n1_ = t390; x[0] = n0_; x[1] = n1_; }
        goto L_462954;
        L_46272a: COVX(0x46272a);
        /* 46272a lea esi, [esp + 0x84] */
        esi = (uint32_t)(esp + 0x84u);
        /* 462731 call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x462736u, 0, 1);
        /* 462736 fstp st(0) */
        /* 462738 fld dword ptr [0x8af004] */
        const double t392 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 46273e mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 462741 fcom dword ptr [edx + 0x64] */
        const unsigned t393 = cmpcc(t392, (double)ldf((gp(g, edx) + 0x64)));
        /* 462744 fnstsw ax */
        ax_sw = X86C_FNSTSW(t393, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462746 test ah, 0x41 */
        /* 462749 jp 0x46274f */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = t392; x[0] = n0_; }
        goto L_46274f;
        }
        { const double n0_ = t392; x[0] = n0_; }
        goto L_46274b;
        L_46265d: COVX(0x46265d);
        /* 46265d mov dword ptr [esp + 0x1c], 0x0 */
        wr32((gp(g, esp) + 0x1c), 0x0u);
        goto L_462665;
        L_462647: COVX(0x462647);
        /* 462647 fld dword ptr [esp + 0x48] */
        const double t394 = (double)ldf((gp(g, esp) + 0x48));
        /* 46264b mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 46264e fld dword ptr [edx + 0x134] */
        const double t395 = (double)ldf((gp(g, edx) + 0x134));
        /* 462654 fcompp  */
        const unsigned t396 = cmpcc(t395, t394);
        /* 462656 fnstsw ax */
        ax_sw = X86C_FNSTSW(t396, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462658 test ah, 0x5 */
        /* 46265b jp 0x462665 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_462665;
        }
        goto L_46265d;
        L_463651: COVX(0x463651);
        /* 463651 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 463655 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 463657 mov edx, dword ptr [esp + 0x28] */
        edx = rd32((gp(g, esp) + 0x28));
        /* 46365b push ecx */
        const uint32_t t397 = ecx;
        esp -= 4; wr32(gp(g, esp), t397);
        /* 46365c push edx */
        const uint32_t t398 = edx;
        esp -= 4; wr32(gp(g, esp), t398);
        /* 46365d mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 463660 lea eax, [esp + 0x60] */
        eax = (uint32_t)(esp + 0x60u);
        /* 463664 push eax */
        const uint32_t t399 = eax;
        esp -= 4; wr32(gp(g, esp), t399);
        /* 463665 lea ecx, [esp + 0x58] */
        ecx = (uint32_t)(esp + 0x58u);
        /* 463669 push ecx */
        const uint32_t t400 = ecx;
        esp -= 4; wr32(gp(g, esp), t400);
        /* 46366a push ebx */
        const uint32_t t401 = ebx;
        esp -= 4; wr32(gp(g, esp), t401);
        /* 46366b push esi */
        const uint32_t t402 = esi;
        esp -= 4; wr32(gp(g, esp), t402);
        /* 46366c push edx */
        const uint32_t t403 = edx;
        esp -= 4; wr32(gp(g, esp), t403);
        goto L_46366d;
        L_462d08: COVX(0x462d08);
        /* 462d08 fld dword ptr [0x1de94a0] */
        const double t404 = (double)ldf(g + (uint32_t)(0x1de94a0u));
        /* 462d0e mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 462d12 fld dword ptr [0x1de94a4] */
        const double t405 = (double)ldf(g + (uint32_t)(0x1de94a4u));
        /* 462d18 fld dword ptr [0x1de94a8] */
        const double t406 = (double)ldf(g + (uint32_t)(0x1de94a8u));
        /* 462d1e jmp 0x462d24 */
        { const double n0_ = t406; const double n1_ = t405; const double n2_ = t404; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_462d24;
        L_462c4a: COVX(0x462c4a);
        /* 462c4a test ecx, 0x4000 */
        const uint32_t t407 = (ecx & 0x4000u);
        /* 462c50 jne 0x462c76 */
        if (t407 != 0) {
        fl_z = t407 == 0; fl_s = ((int32_t)t407 < 0);
        goto L_462c76;
        }
        fl_z = t407 == 0; fl_s = ((int32_t)t407 < 0);
        goto L_462c52;
        L_462958: COVX(0x462958);
        /* 462958 fstp st(1) */
        goto L_46295a;
        L_462954: COVX(0x462954);
        /* 462954 fstp st(0) */
        /* 462956 jmp 0x46295a */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_46295a;
        L_46274f: COVX(0x46274f);
        /* 46274f fld dword ptr [0xb087cc] */
        const double t408 = (double)ldf(g + (uint32_t)(0xb087ccu));
        { const double n0_ = t408; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_462755;
        L_46274b: COVX(0x46274b);
        /* 46274b fld1  */
        /* 46274d jmp 0x462755 */
        { const double n0_ = 1.0; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_462755;
        L_46366d: COVX(0x46366d);
        /* 46366d push edi */
        const uint32_t t409 = edi;
        esp -= 4; wr32(gp(g, esp), t409);
        /* 46366e lea ecx, [esp + 0xe4] */
        ecx = (uint32_t)(esp + 0xe4u);
        /* 463675 call 0x463ee0 */
        CALL(sub_463ee0, 0x463ee0u, 0x46367au, 0, 0);
        /* 46367a mov dword ptr [esp + 0x48], eax */
        wr32((gp(g, esp) + 0x48), eax);
        /* 46367e add esp, 0x20 */
        const uint32_t t410 = (uint32_t)(esp + 0x20u);
        esp = t410;
        fl_z = t410 == 0; fl_s = ((int32_t)t410 < 0);
        goto L_463681;
        L_462d24: COVX(0x462d24);
        /* 462d24 mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 462d28 fld dword ptr [eax + 0x4] */
        const double t411 = (double)ldf((gp(g, eax) + 0x4));
        /* 462d2b fmul st, st(2) */
        const double t412 = R(t411 * x[1]);
        /* 462d2d fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t412);
        /* 462d31 fld dword ptr [esp + 0xc] */
        const double t413 = (double)ldf((gp(g, esp) + 0xc));
        /* 462d35 fld dword ptr [eax] */
        const double t414 = (double)ldf(gp(g, eax));
        /* 462d37 fmul st, st(4) */
        const double t415 = R(t414 * x[2]);
        /* 462d39 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t415);
        /* 462d3d fadd dword ptr [esp + 0xc] */
        const double t416 = R(t413 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462d41 fld dword ptr [eax + 0x8] */
        const double t417 = (double)ldf((gp(g, eax) + 0x8));
        /* 462d44 fmul st, st(2) */
        const double t418 = R(t417 * x[0]);
        /* 462d46 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t418);
        /* 462d4a fadd dword ptr [esp + 0xc] */
        const double t419 = R(t416 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462d4e fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t419);
        /* 462d52 fld dword ptr [esp + 0xc] */
        const double t420 = (double)ldf((gp(g, esp) + 0xc));
        /* 462d56 fld dword ptr [ecx + 0x4] */
        const double t421 = (double)ldf((gp(g, ecx) + 0x4));
        /* 462d59 fmul st, st(3) */
        const double t422 = R(t421 * x[1]);
        /* 462d5b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t422);
        /* 462d5f fld dword ptr [esp + 0xc] */
        const double t423 = (double)ldf((gp(g, esp) + 0xc));
        /* 462d63 fld dword ptr [ecx] */
        const double t424 = (double)ldf(gp(g, ecx));
        /* 462d65 fmul st, st(5) */
        const double t425 = R(t424 * x[2]);
        /* 462d67 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t425);
        /* 462d6b fadd dword ptr [esp + 0xc] */
        const double t426 = R(t423 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462d6f fld dword ptr [ecx + 0x8] */
        const double t427 = (double)ldf((gp(g, ecx) + 0x8));
        /* 462d72 fmul st, st(3) */
        const double t428 = R(t427 * x[0]);
        /* 462d74 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t428);
        /* 462d78 fadd dword ptr [esp + 0xc] */
        const double t429 = R(t426 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462d7c fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t429);
        /* 462d80 fld dword ptr [esp + 0xc] */
        const double t430 = (double)ldf((gp(g, esp) + 0xc));
        /* 462d84 fcompp  */
        const unsigned t431 = cmpcc(t430, t420);
        /* 462d86 fnstsw ax */
        ax_sw = X86C_FNSTSW(t431, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462d88 test ah, 0x5 */
        /* 462d8b jnp 0x462da9 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_462da9;
        }
        goto L_462d8d;
        L_462c76: COVX(0x462c76);
        /* 462c76 mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 462c7a fld dword ptr [ecx + 0x4] */
        const double t432 = (double)ldf((gp(g, ecx) + 0x4));
        /* 462c7d fld dword ptr [0x1de94a4] */
        const double t433 = (double)ldf(g + (uint32_t)(0x1de94a4u));
        /* 462c83 fld st(0) */
        /* 462c85 fmulp st(2), st */
        const double t434 = R(t432 * t433);
        /* 462c87 fxch st(1) */
        /* 462c89 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t434);
        /* 462c8d fld dword ptr [esp + 0xc] */
        const double t435 = (double)ldf((gp(g, esp) + 0xc));
        /* 462c91 fld dword ptr [ecx] */
        const double t436 = (double)ldf(gp(g, ecx));
        /* 462c93 fld dword ptr [0x1de94a0] */
        const double t437 = (double)ldf(g + (uint32_t)(0x1de94a0u));
        /* 462c99 fld st(0) */
        /* 462c9b fmulp st(2), st */
        const double t438 = R(t436 * t437);
        /* 462c9d fxch st(1) */
        /* 462c9f fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t438);
        /* 462ca3 fld dword ptr [esp + 0xc] */
        const double t439 = (double)ldf((gp(g, esp) + 0xc));
        /* 462ca7 faddp st(2), st */
        const double t440 = R(t435 + t439);
        /* 462ca9 fld dword ptr [ecx + 0x8] */
        const double t441 = (double)ldf((gp(g, ecx) + 0x8));
        /* 462cac fld dword ptr [0x1de94a8] */
        const double t442 = (double)ldf(g + (uint32_t)(0x1de94a8u));
        /* 462cb2 fld st(0) */
        /* 462cb4 fmulp st(2), st */
        const double t443 = R(t441 * t442);
        /* 462cb6 fxch st(1) */
        /* 462cb8 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t443);
        /* 462cbc fld dword ptr [esp + 0xc] */
        const double t444 = (double)ldf((gp(g, esp) + 0xc));
        /* 462cc0 faddp st(3), st */
        const double t445 = R(t440 + t444);
        /* 462cc2 fxch st(2) */
        /* 462cc4 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t445);
        /* 462cc8 fld dword ptr [esp + 0xc] */
        const double t446 = (double)ldf((gp(g, esp) + 0xc));
        /* 462ccc fcomp st(4) */
        const unsigned t447 = cmpcc(t446, x[0]);
        /* 462cce fnstsw ax */
        ax_sw = X86C_FNSTSW(t447, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462cd0 test ah, 0x1 */
        /* 462cd3 jne 0x462cdb */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = t437; const double n1_ = t442; const double n2_ = t433; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_462cdb;
        }
        { const double n0_ = t437; const double n1_ = t442; const double n2_ = t433; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_462cd5;
        L_462c52: COVX(0x462c52);
        /* 462c52 movsx eax, byte ptr [esi] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(esi)];
        /* 462c55 fcom dword ptr [8*eax + 0x1defba4] */
        const unsigned t448 = cmpcc(x[0], (double)ldf(g + (uint32_t)(8*eax + 0x1defba4u)));
        /* 462c5c fnstsw ax */
        ax_sw = X86C_FNSTSW(t448, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462c5e test ah, 0x44 */
        /* 462c61 jnp 0x462c76 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_462c76;
        }
        goto L_462c63;
        L_46295a: COVX(0x46295a);
        /* 46295a call 0x8290a0 */
        CALL(sub_8290a0, 0x8290a0u, 0x46295fu, 1, 1);
        /* 46295f fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 462963 fld dword ptr [esp + 0x14] */
        const double t449 = (double)ldf((gp(g, esp) + 0x14));
        /* 462967 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t449);
        /* 46296b fld dword ptr [0x8af004] */
        const double t450 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462971 fld dword ptr [esp + 0x14] */
        const double t451 = (double)ldf((gp(g, esp) + 0x14));
        /* 462975 fucom st(1) */
        const unsigned t452 = cmpcc(t451, t450);
        /* 462977 fnstsw ax */
        ax_sw = X86C_FNSTSW(t452, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462979 fstp st(1) */
        /* 46297b test ah, 0x44 */
        /* 46297e jnp 0x4629f7 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t451; x[0] = n0_; }
        goto L_4629f7;
        }
        { const double n0_ = t451; x[0] = n0_; }
        goto L_462980;
        L_462755: COVX(0x462755);
        /* 462755 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 462758 fstp dword ptr [esp + 0xa8] */
        stf((gp(g, esp) + 0xa8), (float)x[0]);
        /* 46275f lea esi, [esp + 0xa8] */
        esi = (uint32_t)(esp + 0xa8u);
        /* 462766 fst dword ptr [esp + 0xac] */
        stf((gp(g, esp) + 0xac), (float)x[1]);
        /* 46276d fstp dword ptr [esp + 0xb0] */
        stf((gp(g, esp) + 0xb0), (float)x[1]);
        /* 462774 call 0x468e70 */
        CALL(sub_468e70, 0x468e70u, 0x462779u, 0, 0);
        /* 462779 cmp dword ptr [0x1a5a244], 0x0 */
        const uint32_t t453 = rd32(g + (uint32_t)(0x1a5a244u));
        const uint32_t t454 = 0x0u;
        /* 462780 je 0x4627a0 */
        if (t453 == t454) {
        fl_z = (uint32_t)t453 == (uint32_t)t454; fl_s = ((int32_t)(uint32_t)(t453 - t454) < 0);
        goto L_4627a0;
        }
        fl_z = (uint32_t)t453 == (uint32_t)t454; fl_s = ((int32_t)(uint32_t)(t453 - t454) < 0);
        goto L_462782;
        L_463681: COVX(0x463681);
        /* 463681 mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        goto L_463685;
        L_462da9: COVX(0x462da9);
        /* 462da9 test byte ptr [esp + 0x70], 0x3 */
        const uint32_t t455 = ((uint32_t)g[(uint32_t)(esp + 0x70u)] & 0x3u);
        /* 462dae je 0x462dba */
        if (t455 == 0) {
        fl_z = t455 == 0; fl_s = ((int8_t)t455 < 0);
        goto L_462dba;
        }
        fl_z = t455 == 0; fl_s = ((int8_t)t455 < 0);
        goto L_462db0;
        L_462d8d: COVX(0x462d8d);
        /* 462d8d test edx, 0x100 */
        const uint32_t t456 = (edx & 0x100u);
        /* 462d93 je 0x463649 */
        if (t456 == 0) {
        fl_z = t456 == 0; fl_s = ((int32_t)t456 < 0);
        goto L_463649;
        }
        fl_z = t456 == 0; fl_s = ((int32_t)t456 < 0);
        goto L_462d99;
        L_462cdb: COVX(0x462cdb);
        /* 462cdb fxch st(2) */
        /* 462cdd fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_462cdf;
        L_462cd5: COVX(0x462cd5);
        /* 462cd5 test byte ptr [esi + 0x1c], 0x3 */
        const uint32_t t457 = ((uint32_t)g[(uint32_t)(esi + 0x1cu)] & 0x3u);
        /* 462cd9 je 0x462d20 */
        if (t457 == 0) {
        fl_z = t457 == 0; fl_s = ((int8_t)t457 < 0);
        goto L_462d20;
        }
        fl_z = t457 == 0; fl_s = ((int8_t)t457 < 0);
        goto L_462cdb;
        L_462c63: COVX(0x462c63);
        /* 462c63 test ecx, 0x2000 */
        const uint32_t t458 = (ecx & 0x2000u);
        /* 462c69 jne 0x462cf0 */
        if (t458 != 0) {
        fl_z = t458 == 0; fl_s = ((int32_t)t458 < 0);
        goto L_462cf0;
        }
        fl_z = t458 == 0; fl_s = ((int32_t)t458 < 0);
        goto L_462c6f;
        L_4629f7: COVX(0x4629f7);
        /* 4629f7 fstp st(0) */
        goto L_4629f9;
        L_462980: COVX(0x462980);
        /* 462980 fld1  */
        /* 462982 fcompp  */
        const unsigned t459 = cmpcc(1.0, x[0]);
        /* 462984 fnstsw ax */
        ax_sw = X86C_FNSTSW(t459, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462986 test ah, 0x5 */
        /* 462989 jp 0x4629f9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4629f9;
        }
        goto L_46298b;
        L_4627a0: COVX(0x4627a0);
        /* 4627a0 lea esi, [esp + 0xa8] */
        esi = (uint32_t)(esp + 0xa8u);
        /* 4627a7 call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x4627acu, 0, 1);
        /* 4627ac fstp st(0) */
        /* 4627ae fld dword ptr [esp + 0xac] */
        const double t460 = (double)ldf((gp(g, esp) + 0xac));
        /* 4627b5 fmul dword ptr [esp + 0x88] */
        const double t461 = R(t460 * (double)ldf((gp(g, esp) + 0x88)));
        /* 4627bc fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t461);
        /* 4627c0 fld dword ptr [esp + 0x20] */
        const double t462 = (double)ldf((gp(g, esp) + 0x20));
        /* 4627c4 fld dword ptr [esp + 0xa8] */
        const double t463 = (double)ldf((gp(g, esp) + 0xa8));
        /* 4627cb fmul dword ptr [esp + 0x84] */
        const double t464 = R(t463 * (double)ldf((gp(g, esp) + 0x84)));
        /* 4627d2 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t464);
        /* 4627d6 fadd dword ptr [esp + 0x20] */
        const double t465 = R(t462 + (double)ldf((gp(g, esp) + 0x20)));
        /* 4627da fld dword ptr [esp + 0xb0] */
        const double t466 = (double)ldf((gp(g, esp) + 0xb0));
        /* 4627e1 fmul dword ptr [esp + 0x8c] */
        const double t467 = R(t466 * (double)ldf((gp(g, esp) + 0x8c)));
        /* 4627e8 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t467);
        /* 4627ec fadd dword ptr [esp + 0x20] */
        const double t468 = R(t465 + (double)ldf((gp(g, esp) + 0x20)));
        /* 4627f0 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t468);
        /* 4627f4 fld dword ptr [esp + 0x20] */
        const double t469 = (double)ldf((gp(g, esp) + 0x20));
        /* 4627f8 fcomp qword ptr [0x9064f0] */
        const unsigned t470 = cmpcc(t469, ldd(g + (uint32_t)(0x9064f0u)));
        /* 4627fe fnstsw ax */
        ax_sw = X86C_FNSTSW(t470, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462800 test ah, 0x5 */
        /* 462803 jp 0x46280a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_46280a;
        }
        goto L_462805;
        L_462782: COVX(0x462782);
        /* 462782 fld dword ptr [esp + 0xac] */
        const double t471 = (double)ldf((gp(g, esp) + 0xac));
        /* 462789 fabs  */
        const double t472 = __builtin_fabs(t471);
        /* 46278b fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t472);
        /* 46278f fld dword ptr [esp + 0x20] */
        const double t473 = (double)ldf((gp(g, esp) + 0x20));
        /* 462793 fcomp dword ptr [0x1283704] */
        const unsigned t474 = cmpcc(t473, (double)ldf(g + (uint32_t)(0x1283704u)));
        /* 462799 fnstsw ax */
        ax_sw = X86C_FNSTSW(t474, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46279b test ah, 0x44 */
        /* 46279e jnp 0x46280a */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_46280a;
        }
        goto L_4627a0;
        L_462dba: COVX(0x462dba);
        /* 462dba mov dl, byte ptr [esp + 0x1c] */
        edx = (edx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0x1cu)]) & 0xFFu) << 0);
        /* 462dbe test dl, 0x8 */
        const uint32_t t475 = (((edx >> 0) & 0xFFu) & 0x8u);
        /* 462dc1 je 0x463649 */
        if (t475 == 0) {
        fl_z = t475 == 0; fl_s = ((int8_t)t475 < 0);
        goto L_463649;
        }
        fl_z = t475 == 0; fl_s = ((int8_t)t475 < 0);
        goto L_462dc7;
        L_462db0: COVX(0x462db0);
        /* 462db0 test byte ptr [esi + 0x1c], 0x3 */
        const uint32_t t476 = ((uint32_t)g[(uint32_t)(esi + 0x1cu)] & 0x3u);
        /* 462db4 je 0x463649 */
        if (t476 == 0) {
        fl_z = t476 == 0; fl_s = ((int8_t)t476 < 0);
        goto L_463649;
        }
        fl_z = t476 == 0; fl_s = ((int8_t)t476 < 0);
        goto L_462dba;
        L_463649: COVX(0x463649);
        /* 463649 fstp st(3) */
        /* 46364b fstp st(2) */
        /* 46364d fstp st(1) */
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_46364f;
        L_462d99: COVX(0x462d99);
        /* 462d99 mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 462d9d and edx, 0x5 */
        const uint32_t t477 = (uint32_t)(edx & 0x5u);
        edx = t477;
        /* 462da0 cmp dl, 0x5 */
        const uint32_t t478 = ((edx >> 0) & 0xFFu);
        const uint32_t t479 = 0x5u;
        /* 462da3 jne 0x463649 */
        if ((uint8_t)t478 != (uint8_t)t479) {
        fl_z = (uint8_t)t478 == (uint8_t)t479; fl_s = ((int8_t)(uint8_t)(t478 - t479) < 0);
        goto L_463649;
        }
        fl_z = (uint8_t)t478 == (uint8_t)t479; fl_s = ((int8_t)(uint8_t)(t478 - t479) < 0);
        goto L_462da9;
        L_462cdf: COVX(0x462cdf);
        /* 462cdf mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 462ce3 and eax, 0x5 */
        const uint32_t t480 = (uint32_t)(eax & 0x5u);
        eax = t480;
        /* 462ce6 cmp al, 0x5 */
        const uint32_t t481 = ((eax >> 0) & 0xFFu);
        const uint32_t t482 = 0x5u;
        /* 462ce8 je 0x462da9 */
        if ((uint8_t)t481 == (uint8_t)t482) {
        fl_z = (uint8_t)t481 == (uint8_t)t482; fl_s = ((int8_t)(uint8_t)(t481 - t482) < 0);
        goto L_462da9;
        }
        fl_z = (uint8_t)t481 == (uint8_t)t482; fl_s = ((int8_t)(uint8_t)(t481 - t482) < 0);
        goto L_462cee;
        L_462d20: COVX(0x462d20);
        /* 462d20 fxch st(2) */
        /* 462d22 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_462d24;
        L_462cf0: COVX(0x462cf0);
        /* 462cf0 fld dword ptr [0x1de94a0] */
        const double t483 = (double)ldf(g + (uint32_t)(0x1de94a0u));
        /* 462cf6 mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 462cfa fld dword ptr [0x1de94a4] */
        const double t484 = (double)ldf(g + (uint32_t)(0x1de94a4u));
        /* 462d00 fld dword ptr [0x1de94a8] */
        const double t485 = (double)ldf(g + (uint32_t)(0x1de94a8u));
        /* 462d06 jmp 0x462cdf */
        { const double n0_ = t485; const double n1_ = t484; const double n2_ = t483; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_462cdf;
        L_462c6f: COVX(0x462c6f);
        /* 462c6f cmp word ptr [esi + 0x14], 0x0 */
        const uint32_t t486 = rd16z((gp(g, esi) + 0x14));
        const uint32_t t487 = 0x0u;
        /* 462c74 je 0x462cf0 */
        if ((uint16_t)t486 == (uint16_t)t487) {
        fl_z = (uint16_t)t486 == (uint16_t)t487; fl_s = ((int16_t)(uint16_t)(t486 - t487) < 0);
        goto L_462cf0;
        }
        fl_z = (uint16_t)t486 == (uint16_t)t487; fl_s = ((int16_t)(uint16_t)(t486 - t487) < 0);
        goto L_462c76;
        L_46298b: COVX(0x46298b);
        /* 46298b lea esi, [esp + 0x9c] */
        esi = (uint32_t)(esp + 0x9cu);
        /* 462992 call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x462997u, 0, 1);
        /* 462997 fstp st(0) */
        /* 462999 fld dword ptr [esp + 0xa0] */
        const double t488 = (double)ldf((gp(g, esp) + 0xa0));
        /* 4629a0 fmul dword ptr [esp + 0x94] */
        const double t489 = R(t488 * (double)ldf((gp(g, esp) + 0x94)));
        /* 4629a7 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t489);
        /* 4629ab fld dword ptr [esp + 0x14] */
        const double t490 = (double)ldf((gp(g, esp) + 0x14));
        /* 4629af fld dword ptr [esp + 0x90] */
        const double t491 = (double)ldf((gp(g, esp) + 0x90));
        /* 4629b6 fmul dword ptr [esp + 0x9c] */
        const double t492 = R(t491 * (double)ldf((gp(g, esp) + 0x9c)));
        /* 4629bd fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t492);
        /* 4629c1 fadd dword ptr [esp + 0x14] */
        const double t493 = R(t490 + (double)ldf((gp(g, esp) + 0x14)));
        /* 4629c5 fld dword ptr [esp + 0xa4] */
        const double t494 = (double)ldf((gp(g, esp) + 0xa4));
        /* 4629cc fmul dword ptr [esp + 0x98] */
        const double t495 = R(t494 * (double)ldf((gp(g, esp) + 0x98)));
        /* 4629d3 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t495);
        /* 4629d7 fadd dword ptr [esp + 0x14] */
        const double t496 = R(t493 + (double)ldf((gp(g, esp) + 0x14)));
        /* 4629db fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t496);
        /* 4629df fld dword ptr [esp + 0x14] */
        const double t497 = (double)ldf((gp(g, esp) + 0x14));
        /* 4629e3 fcomp dword ptr [0x8af004] */
        const unsigned t498 = cmpcc(t497, (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 4629e9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t498, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4629eb test ah, 0x5 */
        /* 4629ee jp 0x4629f9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4629f9;
        }
        goto L_4629f0;
        L_462805: COVX(0x462805);
        /* 462805 and dword ptr [esp + 0x1c], -0x5 */
        const uint32_t t499 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) & 0xfffffffbu);
        wr32((gp(g, esp) + 0x1c), t499);
        fl_z = t499 == 0; fl_s = ((int32_t)t499 < 0);
        goto L_46280a;
        L_462dc7: COVX(0x462dc7);
        /* 462dc7 fld dword ptr [ecx + 0x4] */
        const double t500 = (double)ldf((gp(g, ecx) + 0x4));
        /* 462dca fmulp st(2), st */
        const double t501 = R(x[1] * t500);
        /* 462dcc fxch st(1) */
        /* 462dce fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t501);
        /* 462dd2 fld dword ptr [esp + 0xc] */
        const double t502 = (double)ldf((gp(g, esp) + 0xc));
        /* 462dd6 fld dword ptr [ecx] */
        const double t503 = (double)ldf(gp(g, ecx));
        /* 462dd8 fmulp st(3), st */
        const double t504 = R(x[2] * t503);
        /* 462dda fxch st(2) */
        /* 462ddc fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t504);
        /* 462de0 fld dword ptr [esp + 0xc] */
        const double t505 = (double)ldf((gp(g, esp) + 0xc));
        /* 462de4 faddp st(2), st */
        const double t506 = R(t502 + t505);
        /* 462de6 fmul dword ptr [ecx + 0x8] */
        const double t507 = R(x[0] * (double)ldf((gp(g, ecx) + 0x8)));
        /* 462de9 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t507);
        /* 462ded fadd dword ptr [esp + 0xc] */
        const double t508 = R(t506 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462df1 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t508);
        /* 462df5 fcomp dword ptr [esp + 0xc] */
        const unsigned t509 = cmpcc(x[3], (double)ldf((gp(g, esp) + 0xc)));
        /* 462df9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t509, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462dfb test ah, 0x5 */
        /* 462dfe jp 0x462e0a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_462e0a;
        }
        goto L_462e00;
        L_462cee: COVX(0x462cee);
        /* 462cee jmp 0x462d24 */
        goto L_462d24;
        L_4629f0: COVX(0x4629f0);
        /* 4629f0 and dword ptr [esp + 0x1c], -0x9 */
        const uint32_t t510 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) & 0xfffffff7u);
        wr32((gp(g, esp) + 0x1c), t510);
        /* 4629f5 jmp 0x4629f9 */
        fl_z = t510 == 0; fl_s = ((int32_t)t510 < 0);
        goto L_4629f9;
        L_462e0a: COVX(0x462e0a);
        /* 462e0a test dl, 0x2 */
        const uint32_t t511 = (((edx >> 0) & 0xFFu) & 0x2u);
        /* 462e0d jne 0x462e29 */
        if (t511 != 0) {
        fl_z = t511 == 0; fl_s = ((int8_t)t511 < 0);
        goto L_462e29;
        }
        fl_z = t511 == 0; fl_s = ((int8_t)t511 < 0);
        goto L_462e0f;
        L_462e00: COVX(0x462e00);
        /* 462e00 test byte ptr [esi + 0x1c], 0x3 */
        const uint32_t t512 = ((uint32_t)g[(uint32_t)(esi + 0x1cu)] & 0x3u);
        /* 462e04 je 0x463651 */
        if (t512 == 0) {
        fl_z = t512 == 0; fl_s = ((int8_t)t512 < 0);
        goto L_463651;
        }
        fl_z = t512 == 0; fl_s = ((int8_t)t512 < 0);
        goto L_462e0a;
        L_462e29: COVX(0x462e29);
        /* 462e29 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 462e2c call 0x77fc30 */
        CALL(sub_77fc30, 0x77fc30u, 0x462e31u, 0, 1);
        /* 462e31 fld dword ptr [esi + 0xe8] */
        const double t513 = (double)ldf((gp(g, esi) + 0xe8));
        /* 462e37 fcompp  */
        const unsigned t514 = cmpcc(t513, x[0]);
        /* 462e39 fnstsw ax */
        ax_sw = X86C_FNSTSW(t514, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462e3b test ah, 0x41 */
        /* 462e3e jp 0x462e56 */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        goto L_462e56;
        }
        goto L_462e40;
        L_462e0f: COVX(0x462e0f);
        /* 462e0f mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 462e13 push eax */
        const uint32_t t515 = eax;
        esp -= 4; wr32(gp(g, esp), t515);
        /* 462e14 movsx eax, byte ptr [esi] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(esi)];
        /* 462e17 push ebx */
        const uint32_t t516 = ebx;
        esp -= 4; wr32(gp(g, esp), t516);
        /* 462e18 push edi */
        const uint32_t t517 = edi;
        esp -= 4; wr32(gp(g, esp), t517);
        /* 462e19 call 0x463870 */
        CALL(sub_463870, 0x463870u, 0x462e1eu, 0, 0);
        /* 462e1e add esp, 0xc */
        const uint32_t t518 = (uint32_t)(esp + 0xcu);
        esp = t518;
        /* 462e21 test eax, eax */
        const uint32_t t519 = (eax & eax);
        /* 462e23 je 0x463651 */
        if (t519 == 0) {
        fl_z = t519 == 0; fl_s = ((int32_t)t519 < 0);
        goto L_463651;
        }
        fl_z = t519 == 0; fl_s = ((int32_t)t519 < 0);
        goto L_462e29;
        L_462e56: COVX(0x462e56);
        /* 462e56 fld dword ptr [0x8af004] */
        const double t520 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462e5c mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 462e5f fcom dword ptr [ecx + 0x68] */
        const unsigned t521 = cmpcc(t520, (double)ldf((gp(g, ecx) + 0x68)));
        /* 462e62 fnstsw ax */
        ax_sw = X86C_FNSTSW(t521, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462e64 test ah, 0x1 */
        /* 462e67 je 0x462f56 */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        { const double n0_ = t520; x[0] = n0_; }
        goto L_462f56;
        }
        { const double n0_ = t520; x[0] = n0_; }
        goto L_462e6d;
        L_462e40: COVX(0x462e40);
        /* 462e40 cmp byte ptr [edi], 0x6 */
        const uint32_t t522 = (uint32_t)g[(uint32_t)(edi)];
        const uint32_t t523 = 0x6u;
        /* 462e43 je 0x462ead */
        if ((uint8_t)t522 == (uint8_t)t523) {
        fl_z = (uint8_t)t522 == (uint8_t)t523; fl_s = ((int8_t)(uint8_t)(t522 - t523) < 0);
        goto L_462ead;
        }
        fl_z = (uint8_t)t522 == (uint8_t)t523; fl_s = ((int8_t)(uint8_t)(t522 - t523) < 0);
        goto L_462e45;
        L_462f56: COVX(0x462f56);
        /* 462f56 fstp st(0) */
        goto L_462f58;
        L_462e6d: COVX(0x462e6d);
        /* 462e6d fcomp dword ptr [ecx + 0x68] */
        const unsigned t524 = cmpcc(x[0], (double)ldf((gp(g, ecx) + 0x68)));
        /* 462e70 fnstsw ax */
        ax_sw = X86C_FNSTSW(t524, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462e72 test ah, 0x5 */
        /* 462e75 jp 0x462e81 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_462e81;
        }
        goto L_462e77;
        L_462ead: COVX(0x462ead);
        /* 462ead mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 462eb1 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 462eb3 mov dword ptr [esp + 0x48], eax */
        wr32((gp(g, esp) + 0x48), eax);
        /* 462eb7 test eax, 0x100 */
        const uint32_t t525 = (eax & 0x100u);
        /* 462ebc je 0x462e56 */
        if (t525 == 0) {
        fl_z = t525 == 0; fl_s = ((int32_t)t525 < 0);
        goto L_462e56;
        }
        fl_z = t525 == 0; fl_s = ((int32_t)t525 < 0);
        goto L_462ebe;
        L_462e45: COVX(0x462e45);
        /* 462e45 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 462e49 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 462e4b mov dword ptr [esp + 0x48], eax */
        wr32((gp(g, esp) + 0x48), eax);
        /* 462e4f test eax, 0x100 */
        const uint32_t t526 = (eax & 0x100u);
        /* 462e54 je 0x462ebe */
        if (t526 == 0) {
        fl_z = t526 == 0; fl_s = ((int32_t)t526 < 0);
        goto L_462ebe;
        }
        fl_z = t526 == 0; fl_s = ((int32_t)t526 < 0);
        goto L_462e56;
        L_462f58: COVX(0x462f58);
        /* 462f58 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 462f5c mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 462f5e mov ecx, dword ptr [eax + 0x4] */
        ecx = rd32((gp(g, eax) + 0x4));
        /* 462f61 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 462f64 mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        /* 462f67 push edx */
        const uint32_t t527 = edx;
        esp -= 4; wr32(gp(g, esp), t527);
        /* 462f68 push ebx */
        const uint32_t t528 = ebx;
        esp -= 4; wr32(gp(g, esp), t528);
        /* 462f69 push eax */
        const uint32_t t529 = eax;
        esp -= 4; wr32(gp(g, esp), t529);
        /* 462f6a push esi */
        const uint32_t t530 = esi;
        esp -= 4; wr32(gp(g, esp), t530);
        /* 462f6b push edi */
        const uint32_t t531 = edi;
        esp -= 4; wr32(gp(g, esp), t531);
        /* 462f6c mov dword ptr [esp + 0xc8], 0x1 */
        wr32((gp(g, esp) + 0xc8), 0x1u);
        /* 462f77 mov dword ptr [esp + 0x88], ecx */
        wr32((gp(g, esp) + 0x88), ecx);
        /* 462f7e call 0x465db0 */
        CALL(sub_465db0, 0x465db0u, 0x462f83u, 0, 0);
        /* 462f83 add esp, 0x14 */
        const uint32_t t532 = (uint32_t)(esp + 0x14u);
        esp = t532;
        /* 462f86 test eax, eax */
        const uint32_t t533 = (eax & eax);
        /* 462f88 je 0x462fa0 */
        if (t533 == 0) {
        fl_z = t533 == 0; fl_s = ((int32_t)t533 < 0);
        goto L_462fa0;
        }
        fl_z = t533 == 0; fl_s = ((int32_t)t533 < 0);
        goto L_462f8a;
        L_462e81: COVX(0x462e81);
        /* 462e81 test byte ptr [esp + 0x1c], 0x10 */
        const uint32_t t534 = ((uint32_t)g[(uint32_t)(esp + 0x1cu)] & 0x10u);
        /* 462e86 jne 0x462f58 */
        if (t534 != 0) {
        fl_z = t534 == 0; fl_s = ((int8_t)t534 < 0);
        goto L_462f58;
        }
        fl_z = t534 == 0; fl_s = ((int8_t)t534 < 0);
        goto L_462e8c;
        L_462e77: COVX(0x462e77);
        /* 462e77 test byte ptr [ecx + 0x1c], 0x3 */
        const uint32_t t535 = ((uint32_t)g[(uint32_t)(ecx + 0x1cu)] & 0x3u);
        /* 462e7b je 0x462f58 */
        if (t535 == 0) {
        fl_z = t535 == 0; fl_s = ((int8_t)t535 < 0);
        goto L_462f58;
        }
        fl_z = t535 == 0; fl_s = ((int8_t)t535 < 0);
        goto L_462e81;
        L_462ebe: COVX(0x462ebe);
        /* 462ebe mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 462ec1 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 462ec3 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 462ec6 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 462ec9 lea esi, [esp + 0x38] */
        esi = (uint32_t)(esp + 0x38u);
        /* 462ecd mov dword ptr [esp + 0x38], ecx */
        wr32((gp(g, esp) + 0x38), ecx);
        /* 462ed1 mov dword ptr [esp + 0x3c], edx */
        wr32((gp(g, esp) + 0x3c), edx);
        /* 462ed5 mov dword ptr [esp + 0x40], eax */
        wr32((gp(g, esp) + 0x40), eax);
        /* 462ed9 call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x462edeu, 0, 1);
        /* 462ede fstp st(0) */
        /* 462ee0 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 462ee4 fld dword ptr [eax + 0x4] */
        const double t536 = (double)ldf((gp(g, eax) + 0x4));
        /* 462ee7 fmul dword ptr [esp + 0x3c] */
        const double t537 = R(t536 * (double)ldf((gp(g, esp) + 0x3c)));
        /* 462eeb fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t537);
        /* 462eef fld dword ptr [esp + 0xc] */
        const double t538 = (double)ldf((gp(g, esp) + 0xc));
        /* 462ef3 fld dword ptr [esp + 0x38] */
        const double t539 = (double)ldf((gp(g, esp) + 0x38));
        /* 462ef7 fmul dword ptr [eax] */
        const double t540 = R(t539 * (double)ldf(gp(g, eax)));
        /* 462ef9 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t540);
        /* 462efd fadd dword ptr [esp + 0xc] */
        const double t541 = R(t538 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462f01 fld dword ptr [eax + 0x8] */
        const double t542 = (double)ldf((gp(g, eax) + 0x8));
        /* 462f04 fmul dword ptr [esp + 0x40] */
        const double t543 = R(t542 * (double)ldf((gp(g, esp) + 0x40)));
        /* 462f08 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t543);
        /* 462f0c fadd dword ptr [esp + 0xc] */
        const double t544 = R(t541 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462f10 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t544);
        /* 462f14 fld dword ptr [esp + 0xc] */
        const double t545 = (double)ldf((gp(g, esp) + 0xc));
        /* 462f18 fcomp dword ptr [0x9064e8] */
        const unsigned t546 = cmpcc(t545, (double)ldf(g + (uint32_t)(0x9064e8u)));
        /* 462f1e fnstsw ax */
        ax_sw = X86C_FNSTSW(t546, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462f20 test ah, 0x41 */
        /* 462f23 jne 0x462e56 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_462e56;
        }
        goto L_462f29;
        L_462fa0: COVX(0x462fa0);
        /* 462fa0 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 462fa4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 462fa6 test edx, 0x100 */
        const uint32_t t547 = (edx & 0x100u);
        /* 462fac je 0x462fbb */
        if (t547 == 0) {
        fl_z = t547 == 0; fl_s = ((int32_t)t547 < 0);
        goto L_462fbb;
        }
        fl_z = t547 == 0; fl_s = ((int32_t)t547 < 0);
        goto L_462fae;
        L_462f8a: COVX(0x462f8a);
        /* 462f8a cmp dword ptr [esp + 0x28], 0x0 */
        const uint32_t t548 = rd32((gp(g, esp) + 0x28));
        const uint32_t t549 = 0x0u;
        /* 462f8f jne 0x462f97 */
        if (t548 != t549) {
        fl_z = (uint32_t)t548 == (uint32_t)t549; fl_s = ((int32_t)(uint32_t)(t548 - t549) < 0);
        goto L_462f97;
        }
        fl_z = (uint32_t)t548 == (uint32_t)t549; fl_s = ((int32_t)(uint32_t)(t548 - t549) < 0);
        goto L_462f91;
        L_462e8c: COVX(0x462e8c);
        /* 462e8c mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 462e90 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 462e92 mov edx, dword ptr [esp + 0x28] */
        edx = rd32((gp(g, esp) + 0x28));
        /* 462e96 push eax */
        const uint32_t t550 = eax;
        esp -= 4; wr32(gp(g, esp), t550);
        /* 462e97 push edx */
        const uint32_t t551 = edx;
        esp -= 4; wr32(gp(g, esp), t551);
        /* 462e98 lea eax, [esp + 0x60] */
        eax = (uint32_t)(esp + 0x60u);
        /* 462e9c push eax */
        const uint32_t t552 = eax;
        esp -= 4; wr32(gp(g, esp), t552);
        /* 462e9d mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 462ea0 lea edx, [esp + 0x58] */
        edx = (uint32_t)(esp + 0x58u);
        /* 462ea4 push edx */
        const uint32_t t553 = edx;
        esp -= 4; wr32(gp(g, esp), t553);
        /* 462ea5 push ebx */
        const uint32_t t554 = ebx;
        esp -= 4; wr32(gp(g, esp), t554);
        /* 462ea6 push ecx */
        const uint32_t t555 = ecx;
        esp -= 4; wr32(gp(g, esp), t555);
        /* 462ea7 push eax */
        const uint32_t t556 = eax;
        esp -= 4; wr32(gp(g, esp), t556);
        /* 462ea8 jmp 0x46366d */
        goto L_46366d;
        L_462f29: COVX(0x462f29);
        /* 462f29 test byte ptr [esp + 0x1c], 0x10 */
        const uint32_t t557 = ((uint32_t)g[(uint32_t)(esp + 0x1cu)] & 0x10u);
        /* 462f2e jne 0x462e56 */
        if (t557 != 0) {
        fl_z = t557 == 0; fl_s = ((int8_t)t557 < 0);
        goto L_462e56;
        }
        fl_z = t557 == 0; fl_s = ((int8_t)t557 < 0);
        goto L_462f34;
        L_462fbb: COVX(0x462fbb);
        /* 462fbb test dl, 0x1c */
        const uint32_t t558 = (((edx >> 0) & 0xFFu) & 0x1cu);
        /* 462fbe je 0x463029 */
        if (t558 == 0) {
        fl_z = t558 == 0; fl_s = ((int8_t)t558 < 0);
        goto L_463029;
        }
        fl_z = t558 == 0; fl_s = ((int8_t)t558 < 0);
        goto L_462fc0;
        L_462fae: COVX(0x462fae);
        /* 462fae xor eax, eax */
        eax = 0u;
        /* 462fb0 mov dword ptr [edi + 0x10], eax */
        wr32((gp(g, edi) + 0x10), eax);
        /* 462fb3 mov dword ptr [edi + 0x8], eax */
        wr32((gp(g, edi) + 0x8), eax);
        /* 462fb6 jmp 0x4631ad */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4631ad;
        L_462f97: COVX(0x462f97);
        /* 462f97 cmp eax, 0x2 */
        const uint32_t t559 = eax;
        const uint32_t t560 = 0x2u;
        /* 462f9a jne 0x462fa0 */
        if (t559 != t560) {
        fl_z = (uint32_t)t559 == (uint32_t)t560; fl_s = ((int32_t)(uint32_t)(t559 - t560) < 0);
        goto L_462fa0;
        }
        fl_z = (uint32_t)t559 == (uint32_t)t560; fl_s = ((int32_t)(uint32_t)(t559 - t560) < 0);
        goto L_462f9c;
        L_462f91: COVX(0x462f91);
        /* 462f91 mov dword ptr [esp + 0x28], eax */
        wr32((gp(g, esp) + 0x28), eax);
        /* 462f95 jmp 0x462fa0 */
        goto L_462fa0;
        L_462f34: COVX(0x462f34);
        /* 462f34 mov ecx, dword ptr [esp + 0x48] */
        ecx = rd32((gp(g, esp) + 0x48));
        /* 462f38 mov edx, dword ptr [esp + 0x28] */
        edx = rd32((gp(g, esp) + 0x28));
        /* 462f3c push ecx */
        const uint32_t t561 = ecx;
        esp -= 4; wr32(gp(g, esp), t561);
        /* 462f3d push edx */
        const uint32_t t562 = edx;
        esp -= 4; wr32(gp(g, esp), t562);
        /* 462f3e mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 462f41 lea eax, [esp + 0x60] */
        eax = (uint32_t)(esp + 0x60u);
        /* 462f45 push eax */
        const uint32_t t563 = eax;
        esp -= 4; wr32(gp(g, esp), t563);
        /* 462f46 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 462f49 lea ecx, [esp + 0x58] */
        ecx = (uint32_t)(esp + 0x58u);
        /* 462f4d push ecx */
        const uint32_t t564 = ecx;
        esp -= 4; wr32(gp(g, esp), t564);
        /* 462f4e push ebx */
        const uint32_t t565 = ebx;
        esp -= 4; wr32(gp(g, esp), t565);
        /* 462f4f push edx */
        const uint32_t t566 = edx;
        esp -= 4; wr32(gp(g, esp), t566);
        /* 462f50 push eax */
        const uint32_t t567 = eax;
        esp -= 4; wr32(gp(g, esp), t567);
        /* 462f51 jmp 0x46366d */
        goto L_46366d;
        L_463029: COVX(0x463029);
        /* 463029 test byte ptr [esp + 0x1c], 0x10 */
        const uint32_t t568 = ((uint32_t)g[(uint32_t)(esp + 0x1cu)] & 0x10u);
        /* 46302e je 0x46307b */
        if (t568 == 0) {
        fl_z = t568 == 0; fl_s = ((int8_t)t568 < 0);
        goto L_46307b;
        }
        fl_z = t568 == 0; fl_s = ((int8_t)t568 < 0);
        goto L_463030;
        L_462fc0: COVX(0x462fc0);
        /* 462fc0 fld dword ptr [0x8af004] */
        const double t569 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462fc6 fcom dword ptr [esi] */
        const unsigned t570 = cmpcc(t569, (double)ldf(gp(g, esi)));
        /* 462fc8 fnstsw ax */
        ax_sw = X86C_FNSTSW(t570, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462fca test ah, 0x44 */
        /* 462fcd jp 0x46301d */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t569; x[0] = n0_; }
        goto L_46301d;
        }
        { const double n0_ = t569; x[0] = n0_; }
        goto L_462fcf;
        L_4631ad: COVX(0x4631ad);
        /* 4631ad cmp dword ptr [esp + 0x28], 0x0 */
        const uint32_t t571 = rd32((gp(g, esp) + 0x28));
        const uint32_t t572 = 0x0u;
        /* 4631b2 jne 0x4632b7 */
        if (t571 != t572) {
        fl_z = (uint32_t)t571 == (uint32_t)t572; fl_s = ((int32_t)(uint32_t)(t571 - t572) < 0);
        goto L_4632b7;
        }
        fl_z = (uint32_t)t571 == (uint32_t)t572; fl_s = ((int32_t)(uint32_t)(t571 - t572) < 0);
        goto L_4631b8;
        L_462f9c: COVX(0x462f9c);
        /* 462f9c mov dword ptr [esp + 0x28], eax */
        wr32((gp(g, esp) + 0x28), eax);
        goto L_462fa0;
        L_46307b: COVX(0x46307b);
        /* 46307b fld dword ptr [0x8af004] */
        const double t573 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 463081 fcom dword ptr [esi] */
        const unsigned t574 = cmpcc(t573, (double)ldf(gp(g, esi)));
        /* 463083 fnstsw ax */
        ax_sw = X86C_FNSTSW(t574, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463085 test ah, 0x44 */
        /* 463088 jp 0x4630d6 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t573; x[0] = n0_; }
        goto L_4630d6;
        }
        { const double n0_ = t573; x[0] = n0_; }
        goto L_46308a;
        L_463030: COVX(0x463030);
        /* 463030 mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 463033 test byte ptr [edx + 0x1c], 0x1 */
        const uint32_t t575 = ((uint32_t)g[(uint32_t)(edx + 0x1cu)] & 0x1u);
        /* 463037 je 0x46306a */
        if (t575 == 0) {
        fl_z = t575 == 0; fl_s = ((int8_t)t575 < 0);
        goto L_46306a;
        }
        fl_z = t575 == 0; fl_s = ((int8_t)t575 < 0);
        goto L_463039;
        L_46301d: COVX(0x46301d);
        /* 46301d fstp st(0) */
        goto L_46301f;
        L_462fcf: COVX(0x462fcf);
        /* 462fcf fcomp dword ptr [esi + 0x8] */
        const unsigned t576 = cmpcc(x[0], (double)ldf((gp(g, esi) + 0x8)));
        /* 462fd2 fnstsw ax */
        ax_sw = X86C_FNSTSW(t576, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462fd4 test ah, 0x44 */
        /* 462fd7 jp 0x46301f */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        goto L_46301f;
        }
        goto L_462fd9;
        L_4632b7: COVX(0x4632b7);
        /* 4632b7 mov edx, dword ptr [ebx + 0x34] */
        edx = rd32((gp(g, ebx) + 0x34));
        /* 4632ba mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 4632be mov dword ptr [esi + 0x18], edx */
        wr32((gp(g, esi) + 0x18), edx);
        /* 4632c1 mov eax, dword ptr [ebx + 0x38] */
        eax = rd32((gp(g, ebx) + 0x38));
        /* 4632c4 mov dword ptr [esi + 0x20], eax */
        wr32((gp(g, esi) + 0x20), eax);
        /* 4632c7 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4632c9 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 4632cc mov dword ptr [eax + 0x7c], edx */
        wr32((gp(g, eax) + 0x7c), edx);
        /* 4632cf mov edx, dword ptr [ecx + 0x4] */
        edx = rd32((gp(g, ecx) + 0x4));
        /* 4632d2 mov dword ptr [eax + 0x80], edx */
        wr32((gp(g, eax) + 0x80), edx);
        /* 4632d8 mov ecx, dword ptr [ecx + 0x8] */
        ecx = rd32((gp(g, ecx) + 0x8));
        /* 4632db mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 4632df mov dword ptr [eax + 0x84], ecx */
        wr32((gp(g, eax) + 0x84), ecx);
        /* 4632e5 test dword ptr [edx], 0x100 */
        const uint32_t t577 = (rd32(gp(g, edx)) & 0x100u);
        /* 4632eb je 0x463353 */
        if (t577 == 0) {
        fl_z = t577 == 0; fl_s = ((int32_t)t577 < 0);
        goto L_463353;
        }
        fl_z = t577 == 0; fl_s = ((int32_t)t577 < 0);
        goto L_4632ed;
        L_4631b8: COVX(0x4631b8);
        /* 4631b8 fld dword ptr [0x8af004] */
        const double t578 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4631be mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 4631c2 fst dword ptr [ebx + 0x24] */
        stf((gp(g, ebx) + 0x24), (float)t578);
        /* 4631c5 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t578);
        /* 4631c7 fld1  */
        /* 4631c9 fstp dword ptr [ebx + 0x20] */
        stf((gp(g, ebx) + 0x20), (float)1.0);
        /* 4631cc mov ecx, dword ptr [edi + 0x8] */
        ecx = rd32((gp(g, edi) + 0x8));
        /* 4631cf mov dword ptr [ebx + 0x34], ecx */
        wr32((gp(g, ebx) + 0x34), ecx);
        /* 4631d2 mov edx, dword ptr [edi + 0x10] */
        edx = rd32((gp(g, edi) + 0x10));
        /* 4631d5 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 4631d9 mov dword ptr [ebx + 0x38], edx */
        wr32((gp(g, ebx) + 0x38), edx);
        /* 4631dc test dword ptr [ecx], 0x100 */
        const uint32_t t579 = (rd32(gp(g, ecx)) & 0x100u);
        /* 4631e2 je 0x4631f7 */
        if (t579 == 0) {
        fl_z = t579 == 0; fl_s = ((int32_t)t579 < 0);
        goto L_4631f7;
        }
        fl_z = t579 == 0; fl_s = ((int32_t)t579 < 0);
        goto L_4631e4;
        L_4630d6: COVX(0x4630d6);
        /* 4630d6 mov ecx, dword ptr [ebx + 0x38] */
        ecx = rd32((gp(g, ebx) + 0x38));
        /* 4630d9 mov edx, dword ptr [ebx + 0x34] */
        edx = rd32((gp(g, ebx) + 0x34));
        /* 4630dc mov ax, cx */
        eax = (eax & 0xFFFF0000u) | (((ecx & 0xFFFFu)) & 0xFFFFu);
        /* 4630df sub ax, word ptr [edi + 0x10] */
        const uint32_t t580 = (uint32_t)(int32_t)(int16_t)((eax & 0xFFFFu) - rd16z((gp(g, edi) + 0x10)));
        eax = (eax & 0xFFFF0000u) | (((t580 & 0xFFFFu)) & 0xFFFFu);
        /* 4630e3 movzx eax, ax */
        eax = (eax & 0xFFFFu);
        /* 4630e6 test ax, ax */
        const uint32_t t581 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 4630e9 jge 0x4630f0 */
        if (!((int16_t)t581 < 0)) {
        fl_z = t581 == 0; fl_s = ((int16_t)t581 < 0);
        goto L_4630f0;
        }
        fl_z = t581 == 0; fl_s = ((int16_t)t581 < 0);
        goto L_4630eb;
        L_46308a: COVX(0x46308a);
        /* 46308a fcom dword ptr [esi + 0x8] */
        const unsigned t582 = cmpcc(x[0], (double)ldf((gp(g, esi) + 0x8)));
        /* 46308d fnstsw ax */
        ax_sw = X86C_FNSTSW(t582, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46308f test ah, 0x44 */
        /* 463092 jp 0x4630d6 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        goto L_4630d6;
        }
        goto L_463094;
        L_46306a: COVX(0x46306a);
        /* 46306a mov eax, dword ptr [ebx + 0x34] */
        eax = rd32((gp(g, ebx) + 0x34));
        /* 46306d mov dword ptr [edi + 0x8], eax */
        wr32((gp(g, edi) + 0x8), eax);
        /* 463070 mov ecx, dword ptr [ebx + 0x38] */
        ecx = rd32((gp(g, ebx) + 0x38));
        /* 463073 mov dword ptr [edi + 0x10], ecx */
        wr32((gp(g, edi) + 0x10), ecx);
        /* 463076 jmp 0x4631ad */
        goto L_4631ad;
        L_463039: COVX(0x463039);
        /* 463039 mov ax, word ptr [ebx + 0x38] */
        eax = (eax & 0xFFFF0000u) | ((rd16z((gp(g, ebx) + 0x38))) & 0xFFFFu);
        /* 46303d sub ax, word ptr [edi + 0x10] */
        const uint32_t t583 = (uint32_t)(int32_t)(int16_t)((eax & 0xFFFFu) - rd16z((gp(g, edi) + 0x10)));
        eax = (eax & 0xFFFF0000u) | (((t583 & 0xFFFFu)) & 0xFFFFu);
        /* 463041 movzx eax, ax */
        eax = (eax & 0xFFFFu);
        /* 463044 test ax, ax */
        const uint32_t t584 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 463047 jge 0x46304e */
        if (!((int16_t)t584 < 0)) {
        fl_z = t584 == 0; fl_s = ((int16_t)t584 < 0);
        goto L_46304e;
        }
        fl_z = t584 == 0; fl_s = ((int16_t)t584 < 0);
        goto L_463049;
        L_46301f: COVX(0x46301f);
        /* 46301f mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 463022 push edx */
        const uint32_t t585 = edx;
        esp -= 4; wr32(gp(g, esp), t585);
        /* 463023 push ecx */
        const uint32_t t586 = ecx;
        esp -= 4; wr32(gp(g, esp), t586);
        /* 463024 jmp 0x4631a3 */
        goto L_4631a3;
        L_462fd9: COVX(0x462fd9);
        /* 462fd9 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 462fdc test byte ptr [eax + 0x1c], 0x1 */
        const uint32_t t587 = ((uint32_t)g[(uint32_t)(eax + 0x1cu)] & 0x1u);
        /* 462fe0 je 0x46301f */
        if (t587 == 0) {
        fl_z = t587 == 0; fl_s = ((int8_t)t587 < 0);
        goto L_46301f;
        }
        fl_z = t587 == 0; fl_s = ((int8_t)t587 < 0);
        goto L_462fe2;
        L_463353: COVX(0x463353);
        /* 463353 fld dword ptr [0x8af004] */
        const double t588 = (double)ldf(g + (uint32_t)(0x8af004u));
        { const double n0_ = t588; x[0] = n0_; }
        goto L_463359;
        L_4632ed: COVX(0x4632ed);
        /* 4632ed mov eax, dword ptr [ebx + 0x6c] */
        eax = rd32((gp(g, ebx) + 0x6c));
        /* 4632f0 mov ecx, dword ptr [ebx + 0x70] */
        ecx = rd32((gp(g, ebx) + 0x70));
        /* 4632f3 mov edx, dword ptr [ebx + 0x74] */
        edx = rd32((gp(g, ebx) + 0x74));
        /* 4632f6 mov dword ptr [esp + 0x38], eax */
        wr32((gp(g, esp) + 0x38), eax);
        /* 4632fa lea eax, [esp + 0x38] */
        eax = (uint32_t)(esp + 0x38u);
        /* 4632fe mov dword ptr [esp + 0x3c], ecx */
        wr32((gp(g, esp) + 0x3c), ecx);
        /* 463302 mov dword ptr [esp + 0x40], edx */
        wr32((gp(g, esp) + 0x40), edx);
        /* 463306 call 0x77fc30 */
        CALL(sub_77fc30, 0x77fc30u, 0x46330bu, 0, 1);
        /* 46330b fld dword ptr [0x8af004] */
        const double t589 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 463311 fucom st(1) */
        const unsigned t590 = cmpcc(t589, x[0]);
        /* 463313 fnstsw ax */
        ax_sw = X86C_FNSTSW(t590, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463315 fstp st(1) */
        /* 463317 test ah, 0x44 */
        /* 46331a jnp 0x463359 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t589; x[0] = n0_; }
        goto L_463359;
        }
        { const double n0_ = t589; x[0] = n0_; }
        goto L_46331c;
        L_4631f7: COVX(0x4631f7);
        /* 4631f7 mov esi, eax */
        esi = eax;
        /* 4631f9 call 0x468e70 */
        CALL(sub_468e70, 0x468e70u, 0x4631feu, 0, 0);
        /* 4631fe mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        goto L_463201;
        L_4631e4: COVX(0x4631e4);
        /* 4631e4 mov edx, dword ptr [edi + 0xc] */
        edx = rd32((gp(g, edi) + 0xc));
        /* 4631e7 push edx */
        const uint32_t t591 = edx;
        esp -= 4; wr32(gp(g, esp), t591);
        /* 4631e8 push eax */
        const uint32_t t592 = eax;
        esp -= 4; wr32(gp(g, esp), t592);
        /* 4631e9 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 4631ed call 0x468fa0 */
        CALL(sub_468fa0, 0x468fa0u, 0x4631f2u, 0, 0);
        /* 4631f2 add esp, 0x8 */
        const uint32_t t593 = (uint32_t)(esp + 0x8u);
        esp = t593;
        /* 4631f5 jmp 0x463201 */
        fl_z = t593 == 0; fl_s = ((int32_t)t593 < 0);
        goto L_463201;
        L_4630f0: COVX(0x4630f0);
        /* 4630f0 mov esi, 0x4000 */
        esi = 0x4000u;
        /* 4630f5 cmp ax, si */
        const uint32_t t594 = (eax & 0xFFFFu);
        const uint32_t t595 = (esi & 0xFFFFu);
        /* 4630f8 jbe 0x463103 */
        if ((uint16_t)t594 <= (uint16_t)t595) {
        fl_z = (uint16_t)t594 == (uint16_t)t595; fl_s = ((int16_t)(uint16_t)(t594 - t595) < 0);
        goto L_463103;
        }
        fl_z = (uint16_t)t594 == (uint16_t)t595; fl_s = ((int16_t)(uint16_t)(t594 - t595) < 0);
        goto L_4630fa;
        L_4630eb: COVX(0x4630eb);
        /* 4630eb neg eax */
        const uint32_t t596 = (uint32_t)(0u - eax);
        eax = t596;
        /* 4630ed movzx eax, ax */
        eax = (eax & 0xFFFFu);
        fl_z = t596 == 0; fl_s = ((int32_t)t596 < 0);
        goto L_4630f0;
        L_463094: COVX(0x463094);
        /* 463094 mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 463097 test byte ptr [edx + 0x1c], 0x1 */
        const uint32_t t597 = ((uint32_t)g[(uint32_t)(edx + 0x1cu)] & 0x1u);
        /* 46309b je 0x4630d6 */
        if (t597 == 0) {
        fl_z = t597 == 0; fl_s = ((int8_t)t597 < 0);
        goto L_4630d6;
        }
        fl_z = t597 == 0; fl_s = ((int8_t)t597 < 0);
        goto L_46309d;
        L_46304e: COVX(0x46304e);
        /* 46304e mov ecx, 0x4000 */
        ecx = 0x4000u;
        /* 463053 cmp ax, cx */
        const uint32_t t598 = (eax & 0xFFFFu);
        const uint32_t t599 = (ecx & 0xFFFFu);
        /* 463056 jbe 0x46306a */
        if ((uint16_t)t598 <= (uint16_t)t599) {
        fl_z = (uint16_t)t598 == (uint16_t)t599; fl_s = ((int16_t)(uint16_t)(t598 - t599) < 0);
        goto L_46306a;
        }
        fl_z = (uint16_t)t598 == (uint16_t)t599; fl_s = ((int16_t)(uint16_t)(t598 - t599) < 0);
        goto L_463058;
        L_463049: COVX(0x463049);
        /* 463049 neg eax */
        const uint32_t t600 = (uint32_t)(0u - eax);
        eax = t600;
        /* 46304b movzx eax, ax */
        eax = (eax & 0xFFFFu);
        fl_z = t600 == 0; fl_s = ((int32_t)t600 < 0);
        goto L_46304e;
        L_4631a3: COVX(0x4631a3);
        /* 4631a3 mov eax, edi */
        eax = edi;
        /* 4631a5 call 0x464960 */
        CALL(sub_464960, 0x464960u, 0x4631aau, 0, 0);
        /* 4631aa add esp, 0x8 */
        const uint32_t t601 = (uint32_t)(esp + 0x8u);
        esp = t601;
        fl_z = t601 == 0; fl_s = ((int32_t)t601 < 0);
        goto L_4631ad;
        L_462fe2: COVX(0x462fe2);
        /* 462fe2 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 462fe6 mov ecx, 0x1de94a0 */
        ecx = 0x1de94a0u;
        /* 462feb call 0x77fba0 */
        CALL(sub_77fba0, 0x77fba0u, 0x462ff0u, 0, 1);
        /* 462ff0 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 462ff4 mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 462ff8 mov ecx, 0x1de94a0 */
        ecx = 0x1de94a0u;
        /* 462ffd call 0x77fba0 */
        CALL(sub_77fba0, 0x77fba0u, 0x463002u, 0, 1);
        /* 463002 fld dword ptr [esp + 0xc] */
        const double t602 = (double)ldf((gp(g, esp) + 0xc));
        /* 463006 fcompp  */
        const unsigned t603 = cmpcc(t602, x[0]);
        /* 463008 fnstsw ax */
        ax_sw = X86C_FNSTSW(t603, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46300a test ah, 0x5 */
        /* 46300d jp 0x4631ad */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4631ad;
        }
        goto L_463013;
        L_463359: COVX(0x463359);
        /* 463359 cmp dword ptr [0x1a5a248], 0x0 */
        const uint32_t t604 = rd32(g + (uint32_t)(0x1a5a248u));
        const uint32_t t605 = 0x0u;
        /* 463360 fst dword ptr [ebx + 0x18] */
        stf((gp(g, ebx) + 0x18), (float)x[0]);
        /* 463363 mov eax, dword ptr [esp + 0x6c] */
        eax = rd32((gp(g, esp) + 0x6c));
        /* 463367 fst dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)x[0]);
        /* 46336a fst dword ptr [eax] */
        stf(gp(g, eax), (float)x[0]);
        /* 46336c je 0x463379 */
        if (t604 == t605) {
        fl_z = (uint32_t)t604 == (uint32_t)t605; fl_s = ((int32_t)(uint32_t)(t604 - t605) < 0);
        goto L_463379;
        }
        fl_z = (uint32_t)t604 == (uint32_t)t605; fl_s = ((int32_t)(uint32_t)(t604 - t605) < 0);
        goto L_46336e;
        L_46331c: COVX(0x46331c);
        /* 46331c mov eax, dword ptr [esp + 0x6c] */
        eax = rd32((gp(g, esp) + 0x6c));
        /* 463320 fstp st(0) */
        /* 463322 call 0x77fc30 */
        CALL(sub_77fc30, 0x77fc30u, 0x463327u, 0, 1);
        /* 463327 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 46332b lea esi, [esp + 0x38] */
        esi = (uint32_t)(esp + 0x38u);
        /* 46332f call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x463334u, 0, 1);
        /* 463334 fstp st(0) */
        /* 463336 fld dword ptr [esp + 0xc] */
        const double t606 = (double)ldf((gp(g, esp) + 0xc));
        /* 46333a fld st(0) */
        /* 46333c fmul dword ptr [esp + 0x38] */
        const double t607 = R(t606 * (double)ldf((gp(g, esp) + 0x38)));
        /* 463340 fstp dword ptr [ebx + 0x6c] */
        stf((gp(g, ebx) + 0x6c), (float)t607);
        /* 463343 fld st(0) */
        /* 463345 fmul dword ptr [esp + 0x3c] */
        const double t608 = R(t606 * (double)ldf((gp(g, esp) + 0x3c)));
        /* 463349 fstp dword ptr [ebx + 0x70] */
        stf((gp(g, ebx) + 0x70), (float)t608);
        /* 46334c fmul dword ptr [esp + 0x40] */
        const double t609 = R(t606 * (double)ldf((gp(g, esp) + 0x40)));
        /* 463350 fstp dword ptr [ebx + 0x74] */
        stf((gp(g, ebx) + 0x74), (float)t609);
        goto L_463353;
        L_463201: COVX(0x463201);
        /* 463201 fld dword ptr [0x8af004] */
        const double t610 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 463207 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 46320a fst dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t610);
        /* 46320e fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t610);
        /* 463212 mov ecx, dword ptr [esp + 0x4c] */
        ecx = rd32((gp(g, esp) + 0x4c));
        /* 463216 fld dword ptr [eax + 0x134] */
        const double t611 = (double)ldf((gp(g, eax) + 0x134));
        /* 46321c mov eax, dword ptr [esp + 0x54] */
        eax = rd32((gp(g, esp) + 0x54));
        /* 463220 fmul qword ptr [0x904e98] */
        const double t612 = R(t611 * ldd(g + (uint32_t)(0x904e98u)));
        /* 463226 mov dword ptr [esp + 0x58], ecx */
        wr32((gp(g, esp) + 0x58), ecx);
        /* 46322a mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 46322e test dword ptr [ecx], 0x100 */
        const uint32_t t613 = (rd32(gp(g, ecx)) & 0x100u);
        /* 463234 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t612);
        /* 463238 mov edx, dword ptr [esp + 0x50] */
        edx = rd32((gp(g, esp) + 0x50));
        /* 46323c mov dword ptr [esp + 0x5c], edx */
        wr32((gp(g, esp) + 0x5c), edx);
        /* 463240 mov dword ptr [esp + 0x60], eax */
        wr32((gp(g, esp) + 0x60), eax);
        /* 463244 je 0x46325d */
        if (t613 == 0) {
        fl_z = t613 == 0; fl_s = ((int32_t)t613 < 0);
        goto L_46325d;
        }
        fl_z = t613 == 0; fl_s = ((int32_t)t613 < 0);
        goto L_463246;
        L_463103: COVX(0x463103);
        /* 463103 fcomp dword ptr [ebx + 0x4c] */
        const unsigned t614 = cmpcc(x[0], (double)ldf((gp(g, ebx) + 0x4c)));
        /* 463106 fnstsw ax */
        ax_sw = X86C_FNSTSW(t614, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463108 test ah, 0x1 */
        /* 46310b jne 0x463132 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_463132;
        }
        goto L_46310d;
        L_4630fa: COVX(0x4630fa);
        /* 4630fa add ecx, 0xffff8000 */
        const uint32_t t615 = (uint32_t)(ecx + 0xffff8000u);
        ecx = t615;
        /* 463100 mov dword ptr [ebx + 0x38], ecx */
        wr32((gp(g, ebx) + 0x38), ecx);
        fl_z = t615 == 0; fl_s = ((int32_t)t615 < 0);
        goto L_463103;
        L_46309d: COVX(0x46309d);
        /* 46309d mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 4630a1 fstp st(0) */
        /* 4630a3 mov ecx, 0x1de94a0 */
        ecx = 0x1de94a0u;
        /* 4630a8 call 0x77fba0 */
        CALL(sub_77fba0, 0x77fba0u, 0x4630adu, 0, 1);
        /* 4630ad fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 4630b1 mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 4630b5 mov ecx, 0x1de94a0 */
        ecx = 0x1de94a0u;
        /* 4630ba call 0x77fba0 */
        CALL(sub_77fba0, 0x77fba0u, 0x4630bfu, 0, 1);
        /* 4630bf fld dword ptr [esp + 0xc] */
        const double t616 = (double)ldf((gp(g, esp) + 0xc));
        /* 4630c3 fcompp  */
        const unsigned t617 = cmpcc(t616, x[0]);
        /* 4630c5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t617, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4630c7 test ah, 0x5 */
        /* 4630ca jp 0x4631ad */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4631ad;
        }
        goto L_4630d0;
        L_463058: COVX(0x463058);
        /* 463058 mov edx, 0xffff8000 */
        edx = 0xffff8000u;
        /* 46305d add dx, word ptr [edi + 0xc] */
        const uint32_t t618 = (uint32_t)(int32_t)(int16_t)((edx & 0xFFFFu) + rd16z((gp(g, edi) + 0xc)));
        edx = (edx & 0xFFFF0000u) | (((t618 & 0xFFFFu)) & 0xFFFFu);
        /* 463061 movsx eax, dx */
        eax = (uint32_t)(int32_t)(int16_t)(edx & 0xFFFFu);
        /* 463064 mov dword ptr [edi + 0xc], eax */
        wr32((gp(g, edi) + 0xc), eax);
        /* 463067 mov dword ptr [esi + 0x1c], eax */
        wr32((gp(g, esi) + 0x1c), eax);
        fl_z = t618 == 0; fl_s = ((int32_t)t618 < 0);
        goto L_46306a;
        L_463013: COVX(0x463013);
        /* 463013 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 463016 push edx */
        const uint32_t t619 = edx;
        esp -= 4; wr32(gp(g, esp), t619);
        /* 463017 push ecx */
        const uint32_t t620 = ecx;
        esp -= 4; wr32(gp(g, esp), t620);
        /* 463018 jmp 0x4631a3 */
        goto L_4631a3;
        L_463379: COVX(0x463379);
        /* 463379 fstp st(0) */
        goto L_46337b;
        L_46336e: COVX(0x46336e);
        /* 46336e fst dword ptr [ebx + 0x74] */
        stf((gp(g, ebx) + 0x74), (float)x[0]);
        /* 463371 fst dword ptr [ebx + 0x70] */
        stf((gp(g, ebx) + 0x70), (float)x[0]);
        /* 463374 fstp dword ptr [ebx + 0x6c] */
        stf((gp(g, ebx) + 0x6c), (float)x[0]);
        /* 463377 jmp 0x46337b */
        goto L_46337b;
        L_46325d: COVX(0x46325d);
        /* 46325d lea esi, [esp + 0x4c] */
        esi = (uint32_t)(esp + 0x4cu);
        /* 463261 call 0x468e70 */
        CALL(sub_468e70, 0x468e70u, 0x463266u, 0, 0);
        /* 463266 mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        goto L_463269;
        L_463246: COVX(0x463246);
        /* 463246 mov edx, dword ptr [edi + 0xc] */
        edx = rd32((gp(g, edi) + 0xc));
        /* 463249 push edx */
        const uint32_t t621 = edx;
        esp -= 4; wr32(gp(g, esp), t621);
        /* 46324a lea eax, [esp + 0x50] */
        eax = (uint32_t)(esp + 0x50u);
        /* 46324e push eax */
        const uint32_t t622 = eax;
        esp -= 4; wr32(gp(g, esp), t622);
        /* 46324f mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 463253 call 0x468fa0 */
        CALL(sub_468fa0, 0x468fa0u, 0x463258u, 0, 0);
        /* 463258 add esp, 0x8 */
        const uint32_t t623 = (uint32_t)(esp + 0x8u);
        esp = t623;
        /* 46325b jmp 0x463269 */
        fl_z = t623 == 0; fl_s = ((int32_t)t623 < 0);
        goto L_463269;
        L_463132: COVX(0x463132);
        /* 463132 mov edx, dword ptr [ebx + 0x34] */
        edx = rd32((gp(g, ebx) + 0x34));
        /* 463135 lea ecx, [edx + 0x3800] */
        ecx = (uint32_t)(edx + 0x3800u);
        /* 46313b movzx eax, cx */
        eax = (ecx & 0xFFFFu);
        /* 46313e test ax, ax */
        const uint32_t t624 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 463141 jge 0x463148 */
        if (!((int16_t)t624 < 0)) {
        fl_z = t624 == 0; fl_s = ((int16_t)t624 < 0);
        goto L_463148;
        }
        fl_z = t624 == 0; fl_s = ((int16_t)t624 < 0);
        goto L_463143;
        L_46310d: COVX(0x46310d);
        /* 46310d mov cx, word ptr [ebx + 0x38] */
        ecx = (ecx & 0xFFFF0000u) | ((rd16z((gp(g, ebx) + 0x38))) & 0xFFFFu);
        /* 463111 neg cx */
        const uint32_t t625 = (uint32_t)(0u - (ecx & 0xFFFFu));
        ecx = (ecx & 0xFFFF0000u) | ((t625) & 0xFFFFu);
        /* 463114 movzx eax, cx */
        eax = (ecx & 0xFFFFu);
        /* 463117 test ax, ax */
        const uint32_t t626 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 46311a jge 0x463121 */
        if (!((int16_t)t626 < 0)) {
        fl_z = t626 == 0; fl_s = ((int16_t)t626 < 0);
        goto L_463121;
        }
        fl_z = t626 == 0; fl_s = ((int16_t)t626 < 0);
        goto L_46311c;
        L_4630d0: COVX(0x4630d0);
        /* 4630d0 fld dword ptr [0x8af004] */
        const double t627 = (double)ldf(g + (uint32_t)(0x8af004u));
        { const double n0_ = t627; x[0] = n0_; }
        goto L_4630d6;
        L_46337b: COVX(0x46337b);
        /* 46337b fld dword ptr [ebx + 0x6c] */
        const double t628 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 46337e mov esi, dword ptr [esp + 0x68] */
        esi = rd32((gp(g, esp) + 0x68));
        /* 463382 fadd dword ptr [ebx + 0x60] */
        const double t629 = R(t628 + (double)ldf((gp(g, ebx) + 0x60)));
        /* 463385 movzx eax, word ptr [ebx + 0x2a] */
        eax = rd16z((gp(g, ebx) + 0x2a));
        /* 463389 mov ecx, dword ptr [esp + 0x44] */
        ecx = rd32((gp(g, esp) + 0x44));
        /* 46338d imul eax, eax, 0x58 */
        const uint32_t t630 = (uint32_t)(eax * 0x58u);
        eax = t630;
        /* 463390 fstp dword ptr [esi] */
        stf(gp(g, esi), (float)t629);
        /* 463392 fld dword ptr [ebx + 0x70] */
        const double t631 = (double)ldf((gp(g, ebx) + 0x70));
        /* 463395 fadd dword ptr [ebx + 0x64] */
        const double t632 = R(t631 + (double)ldf((gp(g, ebx) + 0x64)));
        /* 463398 fstp dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)t632);
        /* 46339b fld dword ptr [ebx + 0x74] */
        const double t633 = (double)ldf((gp(g, ebx) + 0x74));
        /* 46339e fadd dword ptr [ebx + 0x68] */
        const double t634 = R(t633 + (double)ldf((gp(g, ebx) + 0x68)));
        /* 4633a1 add eax, 0x1ddb660 */
        const uint32_t t635 = (uint32_t)(eax + 0x1ddb660u);
        eax = t635;
        /* 4633a6 fstp dword ptr [ebx + 0xc] */
        stf((gp(g, ebx) + 0xc), (float)t634);
        /* 4633a9 lea edx, [esp + 0xdc] */
        edx = (uint32_t)(esp + 0xdcu);
        /* 4633b0 fld dword ptr [ecx] */
        const double t636 = (double)ldf(gp(g, ecx));
        /* 4633b2 mov ecx, esi */
        ecx = esi;
        /* 4633b4 fstp dword ptr [esp + 0xf4] */
        stf((gp(g, esp) + 0xf4), (float)t636);
        /* 4633bb fld dword ptr [ebx + 0x20] */
        const double t637 = (double)ldf((gp(g, ebx) + 0x20));
        /* 4633be fstp dword ptr [esp + 0xf8] */
        stf((gp(g, esp) + 0xf8), (float)t637);
        /* 4633c5 fld dword ptr [ebx + 0x24] */
        const double t638 = (double)ldf((gp(g, ebx) + 0x24));
        /* 4633c8 fstp dword ptr [esp + 0xfc] */
        stf((gp(g, esp) + 0xfc), (float)t638);
        /* 4633cf fld dword ptr [eax + 0x20] */
        const double t639 = (double)ldf((gp(g, eax) + 0x20));
        /* 4633d2 fstp dword ptr [esp + 0xe8] */
        stf((gp(g, esp) + 0xe8), (float)t639);
        /* 4633d9 fld dword ptr [eax + 0x24] */
        const double t640 = (double)ldf((gp(g, eax) + 0x24));
        /* 4633dc fstp dword ptr [esp + 0xec] */
        stf((gp(g, esp) + 0xec), (float)t640);
        /* 4633e3 fld dword ptr [eax + 0x28] */
        const double t641 = (double)ldf((gp(g, eax) + 0x28));
        /* 4633e6 lea eax, [esp + 0xe8] */
        eax = (uint32_t)(esp + 0xe8u);
        /* 4633ed fstp dword ptr [esp + 0xf0] */
        stf((gp(g, esp) + 0xf0), (float)t641);
        /* 4633f4 call 0x780310 */
        CALL(sub_780310, 0x780310u, 0x4633f9u, 0, 1);
        /* 4633f9 cmp dword ptr [esp + 0x2c], 0x0 */
        const uint32_t t642 = rd32((gp(g, esp) + 0x2c));
        const uint32_t t643 = 0x0u;
        /* 4633fe fstp st(0) */
        /* 463400 fld dword ptr [esp + 0xdc] */
        const double t644 = (double)ldf((gp(g, esp) + 0xdc));
        /* 463407 fadd dword ptr [esp + 0x4c] */
        const double t645 = R(t644 + (double)ldf((gp(g, esp) + 0x4c)));
        /* 46340b fstp dword ptr [esi] */
        stf(gp(g, esi), (float)t645);
        /* 46340d fld dword ptr [esp + 0xe0] */
        const double t646 = (double)ldf((gp(g, esp) + 0xe0));
        /* 463414 fadd dword ptr [esp + 0x50] */
        const double t647 = R(t646 + (double)ldf((gp(g, esp) + 0x50)));
        /* 463418 fstp dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)t647);
        /* 46341b fld dword ptr [esp + 0xe4] */
        const double t648 = (double)ldf((gp(g, esp) + 0xe4));
        /* 463422 fadd dword ptr [esp + 0x54] */
        const double t649 = R(t648 + (double)ldf((gp(g, esp) + 0x54)));
        /* 463426 fstp dword ptr [ebx + 0xc] */
        stf((gp(g, ebx) + 0xc), (float)t649);
        /* 463429 je 0x46345a */
        if (t642 == t643) {
        fl_z = (uint32_t)t642 == (uint32_t)t643; fl_s = ((int32_t)(uint32_t)(t642 - t643) < 0);
        goto L_46345a;
        }
        fl_z = (uint32_t)t642 == (uint32_t)t643; fl_s = ((int32_t)(uint32_t)(t642 - t643) < 0);
        goto L_46342b;
        L_463269: COVX(0x463269);
        /* 463269 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 46326d mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 463270 push esi */
        const uint32_t t650 = esi;
        esp -= 4; wr32(gp(g, esp), t650);
        /* 463271 lea edi, [esp + 0x5c] */
        edi = (uint32_t)(esp + 0x5cu);
        /* 463275 call 0x464680 */
        CALL(sub_464680, 0x464680u, 0x46327au, 0, 0);
        /* 46327a mov ecx, dword ptr [esp + 0x1c] */
        ecx = rd32((gp(g, esp) + 0x1c));
        /* 46327e add esp, 0x4 */
        const uint32_t t651 = (uint32_t)(esp + 0x4u);
        esp = t651;
        /* 463281 test dword ptr [ecx], 0x100 */
        const uint32_t t652 = (rd32(gp(g, ecx)) & 0x100u);
        /* 463287 je 0x4632a4 */
        if (t652 == 0) {
        fl_z = t652 == 0; fl_s = ((int32_t)t652 < 0);
        goto L_4632a4;
        }
        fl_z = t652 == 0; fl_s = ((int32_t)t652 < 0);
        goto L_463289;
        L_463148: COVX(0x463148);
        /* 463148 mov ecx, 0x1000 */
        ecx = 0x1000u;
        /* 46314d cmp ax, cx */
        const uint32_t t653 = (eax & 0xFFFFu);
        const uint32_t t654 = (ecx & 0xFFFFu);
        /* 463150 jae 0x463195 */
        if ((uint16_t)t653 >= (uint16_t)t654) {
        fl_z = (uint16_t)t653 == (uint16_t)t654; fl_s = ((int16_t)(uint16_t)(t653 - t654) < 0);
        goto L_463195;
        }
        fl_z = (uint16_t)t653 == (uint16_t)t654; fl_s = ((int16_t)(uint16_t)(t653 - t654) < 0);
        goto L_463152;
        L_463143: COVX(0x463143);
        /* 463143 neg eax */
        const uint32_t t655 = (uint32_t)(0u - eax);
        eax = t655;
        /* 463145 movzx eax, ax */
        eax = (eax & 0xFFFFu);
        fl_z = t655 == 0; fl_s = ((int32_t)t655 < 0);
        goto L_463148;
        L_463121: COVX(0x463121);
        /* 463121 mov ecx, esi */
        ecx = esi;
        /* 463123 cmp ax, cx */
        const uint32_t t656 = (eax & 0xFFFFu);
        const uint32_t t657 = (ecx & 0xFFFFu);
        /* 463126 jae 0x463132 */
        if ((uint16_t)t656 >= (uint16_t)t657) {
        fl_z = (uint16_t)t656 == (uint16_t)t657; fl_s = ((int16_t)(uint16_t)(t656 - t657) < 0);
        goto L_463132;
        }
        fl_z = (uint16_t)t656 == (uint16_t)t657; fl_s = ((int16_t)(uint16_t)(t656 - t657) < 0);
        goto L_463128;
        L_46311c: COVX(0x46311c);
        /* 46311c neg eax */
        const uint32_t t658 = (uint32_t)(0u - eax);
        eax = t658;
        /* 46311e movzx eax, ax */
        eax = (eax & 0xFFFFu);
        fl_z = t658 == 0; fl_s = ((int32_t)t658 < 0);
        goto L_463121;
        L_46345a: COVX(0x46345a);
        /* 46345a mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 46345d mov dword ptr [edx + 0xa0], 0x0 */
        wr32((gp(g, edx) + 0xa0), 0x0u);
        /* 463467 mov esi, edx */
        esi = edx;
        /* 463469 jmp 0x463471 */
        goto L_463471;
        L_46342b: COVX(0x46342b);
        /* 46342b mov edx, dword ptr [esp + 0x2c] */
        edx = rd32((gp(g, esp) + 0x2c));
        /* 46342f mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 463432 mov esi, dword ptr [ebp + 0x8] */
        esi = rd32((gp(g, ebp) + 0x8));
        /* 463435 lea ecx, [esp + 0x4c] */
        ecx = (uint32_t)(esp + 0x4cu);
        /* 463439 push ecx */
        const uint32_t t659 = ecx;
        esp -= 4; wr32(gp(g, esp), t659);
        /* 46343a mov edi, ebx */
        edi = ebx;
        /* 46343c mov dword ptr [eax + 0xa0], edx */
        wr32((gp(g, eax) + 0xa0), edx);
        /* 463442 call 0x464b60 */
        CALL(sub_464b60, 0x464b60u, 0x463447u, 0, 0);
        /* 463447 mov ebx, dword ptr [esp + 0x28] */
        ebx = rd32((gp(g, esp) + 0x28));
        /* 46344b add esp, 0x4 */
        const uint32_t t660 = (uint32_t)(esp + 0x4u);
        esp = t660;
        /* 46344e test eax, eax */
        const uint32_t t661 = (eax & eax);
        /* 463450 jne 0x46346b */
        if (t661 != 0) {
        fl_z = t661 == 0; fl_s = ((int32_t)t661 < 0);
        goto L_46346b;
        }
        fl_z = t661 == 0; fl_s = ((int32_t)t661 < 0);
        goto L_463452;
        L_4632a4: COVX(0x4632a4);
        /* 4632a4 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 4632a7 lea esi, [esp + 0x58] */
        esi = (uint32_t)(esp + 0x58u);
        /* 4632ab call 0x468e70 */
        CALL(sub_468e70, 0x468e70u, 0x4632b0u, 0, 0);
        goto L_4632b0;
        L_463289: COVX(0x463289);
        /* 463289 mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 46328c mov eax, dword ptr [edx + 0xc] */
        eax = rd32((gp(g, edx) + 0xc));
        /* 46328f push eax */
        const uint32_t t662 = eax;
        esp -= 4; wr32(gp(g, esp), t662);
        /* 463290 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 463294 mov ecx, edi */
        ecx = edi;
        /* 463296 push ecx */
        const uint32_t t663 = ecx;
        esp -= 4; wr32(gp(g, esp), t663);
        /* 463297 call 0x468fa0 */
        CALL(sub_468fa0, 0x468fa0u, 0x46329cu, 0, 0);
        /* 46329c mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 46329f add esp, 0x8 */
        const uint32_t t664 = (uint32_t)(esp + 0x8u);
        esp = t664;
        /* 4632a2 jmp 0x4632b0 */
        fl_z = t664 == 0; fl_s = ((int32_t)t664 < 0);
        goto L_4632b0;
        L_463195: COVX(0x463195);
        /* 463195 mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        goto L_463198;
        L_463152: COVX(0x463152);
        /* 463152 mov eax, dword ptr [ebx + 0x38] */
        eax = rd32((gp(g, ebx) + 0x38));
        /* 463155 movzx ecx, ax */
        ecx = (eax & 0xFFFFu);
        /* 463158 test cx, cx */
        const uint32_t t665 = ((ecx & 0xFFFFu) & (ecx & 0xFFFFu));
        /* 46315b jge 0x463162 */
        if (!((int16_t)t665 < 0)) {
        fl_z = t665 == 0; fl_s = ((int16_t)t665 < 0);
        goto L_463162;
        }
        fl_z = t665 == 0; fl_s = ((int16_t)t665 < 0);
        goto L_46315d;
        L_463128: COVX(0x463128);
        /* 463128 mov eax, 0x8000 */
        eax = 0x8000u;
        /* 46312d sub eax, edx */
        const uint32_t t666 = (uint32_t)(eax - edx);
        const uint32_t t667 = eax;
        eax = t666;
        /* 46312f mov dword ptr [ebx + 0x34], eax */
        wr32((gp(g, ebx) + 0x34), eax);
        fl_z = t666 == 0; fl_s = ((int32_t)t666 < 0);
        goto L_463132;
        L_463471: COVX(0x463471);
        /* 463471 mov eax, dword ptr [esp + 0x68] */
        eax = rd32((gp(g, esp) + 0x68));
        /* 463475 fld dword ptr [eax] */
        const double t668 = (double)ldf(gp(g, eax));
        /* 463477 mov ecx, dword ptr [esp + 0x30] */
        ecx = rd32((gp(g, esp) + 0x30));
        /* 46347b fsub dword ptr [esp + 0x4c] */
        const double t669 = R(t668 - (double)ldf((gp(g, esp) + 0x4c)));
        /* 46347f lea eax, [esp + 0x38] */
        eax = (uint32_t)(esp + 0x38u);
        /* 463483 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t669);
        /* 463487 fld dword ptr [ebx + 0x8] */
        const double t670 = (double)ldf((gp(g, ebx) + 0x8));
        /* 46348a fsub dword ptr [esp + 0x50] */
        const double t671 = R(t670 - (double)ldf((gp(g, esp) + 0x50)));
        /* 46348e fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t671);
        /* 463492 fld dword ptr [ebx + 0xc] */
        const double t672 = (double)ldf((gp(g, ebx) + 0xc));
        /* 463495 fsub dword ptr [esp + 0x54] */
        const double t673 = R(t672 - (double)ldf((gp(g, esp) + 0x54)));
        /* 463499 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t673);
        /* 46349d call 0x44b260 */
        CALL(sub_44b260, 0x44b260u, 0x4634a2u, 0, 1);
        /* 4634a2 cmp dword ptr [esp + 0x2c], 0x0 */
        const uint32_t t674 = rd32((gp(g, esp) + 0x2c));
        const uint32_t t675 = 0x0u;
        /* 4634a7 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 4634ab mov ecx, dword ptr [0x1a5a23c] */
        ecx = rd32(g + (uint32_t)(0x1a5a23cu));
        /* 4634b1 fld dword ptr [esp + 0xc] */
        const double t676 = (double)ldf((gp(g, esp) + 0xc));
        /* 4634b5 jne 0x4635cf */
        if (t674 != t675) {
        { const double n0_ = t676; x[0] = n0_; }
        fl_z = (uint32_t)t674 == (uint32_t)t675; fl_s = ((int32_t)(uint32_t)(t674 - t675) < 0);
        goto L_4635cf;
        }
        { const double n0_ = t676; x[0] = n0_; }
        fl_z = (uint32_t)t674 == (uint32_t)t675; fl_s = ((int32_t)(uint32_t)(t674 - t675) < 0);
        goto L_4634bb;
        L_46346b: COVX(0x46346b);
        /* 46346b mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        goto L_46346e;
        L_463452: COVX(0x463452);
        /* 463452 mov dword ptr [esp + 0x2c], eax */
        wr32((gp(g, esp) + 0x2c), eax);
        /* 463456 mov edi, esi */
        edi = esi;
        /* 463458 jmp 0x46346e */
        goto L_46346e;
        L_4632b0: COVX(0x4632b0);
        /* 4632b0 mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        /* 4632b3 mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        goto L_4632b7;
        L_463198: COVX(0x463198);
        /* 463198 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 46319c mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 46319e mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 4631a1 push edx */
        const uint32_t t677 = edx;
        esp -= 4; wr32(gp(g, esp), t677);
        /* 4631a2 push eax */
        const uint32_t t678 = eax;
        esp -= 4; wr32(gp(g, esp), t678);
        goto L_4631a3;
        L_463162: COVX(0x463162);
        /* 463162 mov esi, 0x7000 */
        esi = 0x7000u;
        /* 463167 cmp cx, si */
        const uint32_t t679 = (ecx & 0xFFFFu);
        const uint32_t t680 = (esi & 0xFFFFu);
        /* 46316a mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        /* 46316d jbe 0x463198 */
        if ((uint16_t)t679 <= (uint16_t)t680) {
        fl_z = (uint16_t)t679 == (uint16_t)t680; fl_s = ((int16_t)(uint16_t)(t679 - t680) < 0);
        goto L_463198;
        }
        fl_z = (uint16_t)t679 == (uint16_t)t680; fl_s = ((int16_t)(uint16_t)(t679 - t680) < 0);
        goto L_46316f;
        L_46315d: COVX(0x46315d);
        /* 46315d neg ecx */
        const uint32_t t681 = (uint32_t)(0u - ecx);
        ecx = t681;
        /* 46315f movzx ecx, cx */
        ecx = (ecx & 0xFFFFu);
        fl_z = t681 == 0; fl_s = ((int32_t)t681 < 0);
        goto L_463162;
        L_4635cf: COVX(0x4635cf);
        /* 4635cf fcomp qword ptr [0x904ff8] */
        const unsigned t682 = cmpcc(x[0], ldd(g + (uint32_t)(0x904ff8u)));
        /* 4635d5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t682, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4635d7 test ah, 0x41 */
        /* 4635da je 0x4635e4 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_4635e4;
        }
        goto L_4635dc;
        L_4634bb: COVX(0x4634bb);
        /* 4634bb fld dword ptr [0x8af004] */
        const double t683 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4634c1 fcom dword ptr [esi + 0x64] */
        const unsigned t684 = cmpcc(t683, (double)ldf((gp(g, esi) + 0x64)));
        /* 4634c4 fnstsw ax */
        ax_sw = X86C_FNSTSW(t684, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4634c6 test ah, 0x44 */
        /* 4634c9 jp 0x4635cd */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t683; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_4635cd;
        }
        { const double n0_ = t683; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_4634cf;
        L_46346e: COVX(0x46346e);
        /* 46346e mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        goto L_463471;
        L_46316f: COVX(0x46316f);
        /* 46316f mov ecx, 0xffff8000 */
        ecx = 0xffff8000u;
        /* 463174 sub ecx, edx */
        const uint32_t t685 = (uint32_t)(ecx - edx);
        const uint32_t t686 = ecx;
        ecx = t685;
        /* 463176 mov edx, 0x8000 */
        edx = 0x8000u;
        /* 46317b sub edx, eax */
        const uint32_t t687 = (uint32_t)(edx - eax);
        const uint32_t t688 = edx;
        edx = t687;
        /* 46317d mov dword ptr [ebx + 0x34], ecx */
        wr32((gp(g, ebx) + 0x34), ecx);
        /* 463180 mov dword ptr [ebx + 0x38], edx */
        wr32((gp(g, ebx) + 0x38), edx);
        /* 463183 mov eax, 0xffff8000 */
        eax = 0xffff8000u;
        /* 463188 add ax, word ptr [edi + 0xc] */
        const uint32_t t689 = (uint32_t)(int32_t)(int16_t)((eax & 0xFFFFu) + rd16z((gp(g, edi) + 0xc)));
        eax = (eax & 0xFFFF0000u) | (((t689 & 0xFFFFu)) & 0xFFFFu);
        /* 46318c cwde  */
        eax = (uint32_t)(int32_t)(int16_t)(eax & 0xFFFFu);
        /* 46318d mov dword ptr [edi + 0xc], eax */
        wr32((gp(g, edi) + 0xc), eax);
        /* 463190 mov dword ptr [esi + 0x1c], eax */
        wr32((gp(g, esi) + 0x1c), eax);
        /* 463193 jmp 0x463198 */
        fl_z = t689 == 0; fl_s = ((int32_t)t689 < 0);
        goto L_463198;
        L_4635e4: COVX(0x4635e4);
        /* 4635e4 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 4635e8 mov ecx, dword ptr [esp + 0x38] */
        ecx = rd32((gp(g, esp) + 0x38));
        /* 4635ec mov edx, dword ptr [esp + 0x3c] */
        edx = rd32((gp(g, esp) + 0x3c));
        /* 4635f0 mov dword ptr [eax], ecx */
        wr32(gp(g, eax), ecx);
        /* 4635f2 mov ecx, dword ptr [esp + 0x40] */
        ecx = rd32((gp(g, esp) + 0x40));
        /* 4635f6 mov dword ptr [eax + 0x4], edx */
        wr32((gp(g, eax) + 0x4), edx);
        /* 4635f9 mov dword ptr [eax + 0x8], ecx */
        wr32((gp(g, eax) + 0x8), ecx);
        /* 4635fc jmp 0x4634f6 */
        goto L_4634f6;
        L_4635dc: COVX(0x4635dc);
        /* 4635dc test ecx, ecx */
        const uint32_t t690 = (ecx & ecx);
        /* 4635de je 0x4634f6 */
        if (t690 == 0) {
        fl_z = t690 == 0; fl_s = ((int32_t)t690 < 0);
        goto L_4634f6;
        }
        fl_z = t690 == 0; fl_s = ((int32_t)t690 < 0);
        goto L_4635e4;
        L_4635cd: COVX(0x4635cd);
        /* 4635cd fstp st(0) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4635cf;
        L_4634cf: COVX(0x4634cf);
        /* 4634cf fcomp dword ptr [esi + 0x6c] */
        const unsigned t691 = cmpcc(x[0], (double)ldf((gp(g, esi) + 0x6c)));
        /* 4634d2 fnstsw ax */
        ax_sw = X86C_FNSTSW(t691, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4634d4 test ah, 0x44 */
        /* 4634d7 jp 0x4635cf */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4635cf;
        }
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4634dd;
        L_4634f6: COVX(0x4634f6);
        /* 4634f6 fld dword ptr [esi + 0x64] */
        const double t692 = (double)ldf((gp(g, esi) + 0x64));
        /* 4634f9 fcomp qword ptr [0x9064e0] */
        const unsigned t693 = cmpcc(t692, ldd(g + (uint32_t)(0x9064e0u)));
        /* 4634ff fnstsw ax */
        ax_sw = X86C_FNSTSW(t693, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463501 test ah, 0x1 */
        /* 463504 je 0x463630 */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        goto L_463630;
        }
        goto L_46350a;
        L_4634dd: COVX(0x4634dd);
        /* 4634dd fld1  */
        /* 4634df fcomp st(1) */
        const unsigned t694 = cmpcc(1.0, x[0]);
        /* 4634e1 fnstsw ax */
        ax_sw = X86C_FNSTSW(t694, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4634e3 test ah, 0x5 */
        /* 4634e6 jnp 0x4635cf */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4635cf;
        }
        goto L_4634ec;
        L_463630: COVX(0x463630);
        /* 463630 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 463634 or word ptr [edi + 0x4], 0x1 */
        const uint32_t t695 = (uint32_t)(int32_t)(int16_t)(rd16z((gp(g, edi) + 0x4)) | 0x1u);
        wr16((gp(g, edi) + 0x4), t695);
        /* 463639 mov ebx, dword ptr [edx] */
        ebx = rd32(gp(g, edx));
        /* 46363b mov ecx, esi */
        ecx = esi;
        /* 46363d call 0x464cc0 */
        CALL(sub_464cc0, 0x464cc0u, 0x463642u, 0, 0);
        /* 463642 jmp 0x463681 */
        fl_z = t695 == 0; fl_s = ((int32_t)t695 < 0);
        goto L_463681;
        L_46350a: COVX(0x46350a);
        /* 46350a fld dword ptr [esi + 0x64] */
        const double t696 = (double)ldf((gp(g, esi) + 0x64));
        /* 46350d fcomp qword ptr [0x9064d8] */
        const unsigned t697 = cmpcc(t696, ldd(g + (uint32_t)(0x9064d8u)));
        /* 463513 fnstsw ax */
        ax_sw = X86C_FNSTSW(t697, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463515 test ah, 0x41 */
        /* 463518 jnp 0x463630 */
        if (par8(((ax_sw >> 8) & 0x41u))) {
        goto L_463630;
        }
        goto L_46351e;
        L_4634ec: COVX(0x4634ec);
        /* 4634ec test ecx, ecx */
        const uint32_t t698 = (ecx & ecx);
        /* 4634ee jne 0x4635cf */
        if (t698 != 0) {
        fl_z = t698 == 0; fl_s = ((int32_t)t698 < 0);
        goto L_4635cf;
        }
        fl_z = t698 == 0; fl_s = ((int32_t)t698 < 0);
        goto L_4634f4;
        L_46351e: COVX(0x46351e);
        /* 46351e mov ecx, dword ptr [esp + 0x44] */
        ecx = rd32((gp(g, esp) + 0x44));
        /* 463522 fld dword ptr [ecx + 0x4] */
        const double t699 = (double)ldf((gp(g, ecx) + 0x4));
        /* 463525 fmul dword ptr [0x1de94a4] */
        const double t700 = R(t699 * (double)ldf(g + (uint32_t)(0x1de94a4u)));
        /* 46352b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t700);
        /* 46352f fld dword ptr [esp + 0xc] */
        const double t701 = (double)ldf((gp(g, esp) + 0xc));
        /* 463533 fld dword ptr [0x1de94a0] */
        const double t702 = (double)ldf(g + (uint32_t)(0x1de94a0u));
        /* 463539 fmul dword ptr [ecx] */
        const double t703 = R(t702 * (double)ldf(gp(g, ecx)));
        /* 46353b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t703);
        /* 46353f fadd dword ptr [esp + 0xc] */
        const double t704 = R(t701 + (double)ldf((gp(g, esp) + 0xc)));
        /* 463543 fld dword ptr [ecx + 0x8] */
        const double t705 = (double)ldf((gp(g, ecx) + 0x8));
        /* 463546 fmul dword ptr [0x1de94a8] */
        const double t706 = R(t705 * (double)ldf(g + (uint32_t)(0x1de94a8u)));
        /* 46354c fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t706);
        /* 463550 fadd dword ptr [esp + 0xc] */
        const double t707 = R(t704 + (double)ldf((gp(g, esp) + 0xc)));
        /* 463554 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t707);
        /* 463558 fld dword ptr [esp + 0xc] */
        const double t708 = (double)ldf((gp(g, esp) + 0xc));
        /* 46355c fcomp dword ptr [0x9064d0] */
        const unsigned t709 = cmpcc(t708, (double)ldf(g + (uint32_t)(0x9064d0u)));
        /* 463562 fnstsw ax */
        ax_sw = X86C_FNSTSW(t709, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463564 test ah, 0x5 */
        /* 463567 jnp 0x463630 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_463630;
        }
        goto L_46356d;
        L_4634f4: COVX(0x4634f4);
        /* 4634f4 fstp st(0) */
        goto L_4634f6;
        L_46356d: COVX(0x46356d);
        /* 46356d mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 463571 test dword ptr [edx], 0x100 */
        const uint32_t t710 = (rd32(gp(g, edx)) & 0x100u);
        /* 463577 jne 0x463630 */
        if (t710 != 0) {
        fl_z = t710 == 0; fl_s = ((int32_t)t710 < 0);
        goto L_463630;
        }
        fl_z = t710 == 0; fl_s = ((int32_t)t710 < 0);
        goto L_46357d;
        L_46357d: COVX(0x46357d);
        /* 46357d fld dword ptr [0x9064cc] */
        const double t711 = (double)ldf(g + (uint32_t)(0x9064ccu));
        /* 463583 fcomp dword ptr [esi + 0x64] */
        const unsigned t712 = cmpcc(t711, (double)ldf((gp(g, esi) + 0x64)));
        /* 463586 fnstsw ax */
        ax_sw = X86C_FNSTSW(t712, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463588 test ah, 0x41 */
        /* 46358b jnp 0x46359d */
        if (par8(((ax_sw >> 8) & 0x41u))) {
        goto L_46359d;
        }
        goto L_46358d;
        L_46359d: COVX(0x46359d);
        /* 46359d mov eax, ecx */
        eax = ecx;
        /* 46359f mov ecx, 0x1de94a0 */
        ecx = 0x1de94a0u;
        /* 4635a4 call 0x77fba0 */
        CALL(sub_77fba0, 0x77fba0u, 0x4635a9u, 0, 1);
        /* 4635a9 fcomp dword ptr [0x9064d0] */
        const unsigned t713 = cmpcc(x[0], (double)ldf(g + (uint32_t)(0x9064d0u)));
        /* 4635af fnstsw ax */
        ax_sw = X86C_FNSTSW(t713, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4635b1 test ah, 0x5 */
        /* 4635b4 jp 0x463601 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_463601;
        }
        goto L_4635b6;
        L_46358d: COVX(0x46358d);
        /* 46358d fld dword ptr [0x9064c8] */
        const double t714 = (double)ldf(g + (uint32_t)(0x9064c8u));
        /* 463593 fcomp dword ptr [esi + 0x64] */
        const unsigned t715 = cmpcc(t714, (double)ldf((gp(g, esi) + 0x64)));
        /* 463596 fnstsw ax */
        ax_sw = X86C_FNSTSW(t715, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463598 test ah, 0x1 */
        /* 46359b jne 0x463601 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_463601;
        }
        goto L_46359d;
        L_463601: COVX(0x463601);
        /* 463601 xor ebx, ebx */
        ebx = 0u;
        /* 463603 mov ecx, esi */
        ecx = esi;
        /* 463605 call 0x464cc0 */
        CALL(sub_464cc0, 0x464cc0u, 0x46360au, 0, 0);
        /* 46360a fld dword ptr [0x8af004] */
        const double t716 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 463610 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 463613 fcomp dword ptr [ecx + 0x64] */
        const unsigned t717 = cmpcc(t716, (double)ldf((gp(g, ecx) + 0x64)));
        /* 463616 fnstsw ax */
        ax_sw = X86C_FNSTSW(t717, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463618 test ah, 0x5 */
        /* 46361b jp 0x463681 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_463681;
        }
        goto L_46361d;
        L_4635b6: COVX(0x4635b6);
        /* 4635b6 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 4635ba or word ptr [edi + 0x4], 0x1 */
        const uint32_t t718 = (uint32_t)(int32_t)(int16_t)(rd16z((gp(g, edi) + 0x4)) | 0x1u);
        wr16((gp(g, edi) + 0x4), t718);
        /* 4635bf mov ebx, dword ptr [eax] */
        ebx = rd32(gp(g, eax));
        /* 4635c1 mov ecx, esi */
        ecx = esi;
        /* 4635c3 call 0x464cc0 */
        CALL(sub_464cc0, 0x464cc0u, 0x4635c8u, 0, 0);
        /* 4635c8 jmp 0x463681 */
        fl_z = t718 == 0; fl_s = ((int32_t)t718 < 0);
        goto L_463681;
        L_46361d: COVX(0x46361d);
        /* 46361d mov ecx, dword ptr [esp + 0x24] */
        ecx = rd32((gp(g, esp) + 0x24));
        /* 463621 mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 463624 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 463627 call 0x464c70 */
        CALL(sub_464c70, 0x464c70u, 0x46362cu, 0, 0);
        /* 46362c mov ebx, ecx */
        ebx = ecx;
        /* 46362e jmp 0x463685 */
        goto L_463685;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_461f10_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_461f10(s, g, SELF, 0); }
static __attribute__((noinline)) void *nh_461f10(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x461F10U; MARK(SELF);
    if (__builtin_expect(pc24(s), 1)) { LEAN_DISPATCH(LEAN_G_HUNT, body_461f10(s, g, SELF, 2), body_461f10(s, g, SELF, 1)); } else body_461f10_pc53(s, g, SELF);
    return memory;
}
#define wr32(p, v) lwr32(g, (p), (v))
#define wr16(p, v) lwr16(g, (p), (v))
#define stf(p, v) lstf(g, (p), (v))
#define std_(p, v) lstd(g, (p), (v))
static __attribute__((noinline)) void vbody_461f10(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE_N(0)
        L_461f10: COVX(0x461f10);
        /* 461f10 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 461f11 mov ebp, esp */
        ebp = esp;
        /* 461f13 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 461f16 sub esp, 0x3f4 */
        const uint32_t t2 = (uint32_t)(esp - 0x3f4u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 461f1c xor eax, eax */
        eax = 0u;
        /* 461f1e push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 461f1f push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 461f20 mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        /* 461f23 mov ebx, dword ptr [esi + 0x90] */
        ebx = rd32((gp(g, esi) + 0x90));
        /* 461f29 mov dword ptr [esp + 0x24], eax */
        wr32((gp(g, esp) + 0x24), eax);
        /* 461f2d mov dword ptr [0x1a5a244], eax */
        wr32(g + (uint32_t)(0x1a5a244u), eax);
        /* 461f32 mov dword ptr [0x1a5a248], eax */
        wr32(g + (uint32_t)(0x1a5a248u), eax);
        /* 461f37 movsx eax, word ptr [esi + 0x1c] */
        eax = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, esi) + 0x1c));
        /* 461f3b mov dword ptr [esp + 0x6c], eax */
        wr32((gp(g, esp) + 0x6c), eax);
        /* 461f3f mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 461f42 mov cx, word ptr [eax + 0x4] */
        ecx = (ecx & 0xFFFF0000u) | ((rd16z((gp(g, eax) + 0x4))) & 0xFFFFu);
        /* 461f46 mov word ptr [esi + 0x1c], cx */
        wr16((gp(g, esi) + 0x1c), (ecx & 0xFFFFu));
        /* 461f4a and word ptr [eax + 0x4], -0x2 */
        const uint32_t t6 = (uint32_t)(int32_t)(int16_t)(rd16z((gp(g, eax) + 0x4)) & 0xfffffffeu);
        wr16((gp(g, eax) + 0x4), t6);
        /* 461f4f lea ecx, [ebx + 0x1c] */
        ecx = (uint32_t)(ebx + 0x1cu);
        /* 461f52 fld dword ptr [0x8af004] */
        const double t7 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 461f58 push edi */
        const uint32_t t8 = edi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 461f59 fst dword ptr [ebx + 0x24] */
        stf((gp(g, ebx) + 0x24), (float)t7);
        /* 461f5c mov dword ptr [esp + 0x24], ebx */
        wr32((gp(g, esp) + 0x24), ebx);
        /* 461f60 fst dword ptr [ecx] */
        stf(gp(g, ecx), (float)t7);
        /* 461f62 mov dword ptr [esp + 0x44], ecx */
        wr32((gp(g, esp) + 0x44), ecx);
        /* 461f66 fld1  */
        /* 461f68 fstp dword ptr [ebx + 0x20] */
        stf((gp(g, ebx) + 0x20), (float)1.0);
        /* 461f6b mov edx, dword ptr [eax + 0x8] */
        edx = rd32((gp(g, eax) + 0x8));
        /* 461f6e mov dword ptr [ebx + 0x34], edx */
        wr32((gp(g, ebx) + 0x34), edx);
        /* 461f71 mov eax, dword ptr [eax + 0x10] */
        eax = rd32((gp(g, eax) + 0x10));
        /* 461f74 fst dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t7);
        /* 461f78 mov dword ptr [ebx + 0x38], eax */
        wr32((gp(g, ebx) + 0x38), eax);
        /* 461f7b test dword ptr [esi + 0x8c], 0x100 */
        const uint32_t t9 = (rd32((gp(g, esi) + 0x8c)) & 0x100u);
        /* 461f85 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t7);
        /* 461f89 fld dword ptr [esi + 0x134] */
        const double t10 = (double)ldf((gp(g, esi) + 0x134));
        /* 461f8f mov edx, dword ptr [esp + 0x4c] */
        edx = rd32((gp(g, esp) + 0x4c));
        /* 461f93 fmul qword ptr [0x904e98] */
        const double t11 = R(t10 * ldd(g + (uint32_t)(0x904e98u)));
        /* 461f99 mov dword ptr [esp + 0x58], edx */
        wr32((gp(g, esp) + 0x58), edx);
        /* 461f9d mov edx, dword ptr [esp + 0x54] */
        edx = rd32((gp(g, esp) + 0x54));
        /* 461fa1 mov dword ptr [esp + 0x60], edx */
        wr32((gp(g, esp) + 0x60), edx);
        /* 461fa5 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t11);
        /* 461fa9 mov eax, dword ptr [esp + 0x50] */
        eax = rd32((gp(g, esp) + 0x50));
        /* 461fad mov dword ptr [esp + 0x5c], eax */
        wr32((gp(g, esp) + 0x5c), eax);
        /* 461fb1 je 0x462003 */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_462003;
        }
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_461fb3;
        L_462003: COVX(0x462003);
        /* 462003 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 462006 mov esi, ecx */
        esi = ecx;
        /* 462008 call 0x468e70 */
        VCALL(sub_468e70, 0x468e70u, 0x46200du, 0, 0);
        /* 46200d lea esi, [esp + 0x4c] */
        esi = (uint32_t)(esp + 0x4cu);
        /* 462011 call 0x468e70 */
        VCALL(sub_468e70, 0x468e70u, 0x462016u, 0, 0);
        /* 462016 mov ecx, dword ptr [ebp + 0xc] */
        ecx = rd32((gp(g, ebp) + 0xc));
        /* 462019 push ecx */
        const uint32_t t12 = ecx;
        esp -= 4; wr32(gp(g, esp), t12);
        /* 46201a mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 46201d lea edi, [esp + 0x5c] */
        edi = (uint32_t)(esp + 0x5cu);
        /* 462021 mov eax, ebx */
        eax = ebx;
        /* 462023 call 0x464680 */
        VCALL(sub_464680, 0x464680u, 0x462028u, 0, 0);
        /* 462028 mov esi, edi */
        esi = edi;
        /* 46202a mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 46202d add esp, 0x4 */
        const uint32_t t13 = (uint32_t)(esp + 0x4u);
        esp = t13;
        /* 462030 call 0x468e70 */
        VCALL(sub_468e70, 0x468e70u, 0x462035u, 0, 0);
        /* 462035 mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        fl_z = t13 == 0; fl_s = ((int32_t)t13 < 0);
        goto L_462038;
        L_461fb3: COVX(0x461fb3);
        /* 461fb3 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 461fb6 mov edx, dword ptr [eax + 0xc] */
        edx = rd32((gp(g, eax) + 0xc));
        /* 461fb9 push edx */
        const uint32_t t14 = edx;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 461fba lea edi, [esi + 0x7c] */
        edi = (uint32_t)(esi + 0x7cu);
        /* 461fbd push ecx */
        const uint32_t t15 = ecx;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 461fbe mov eax, edi */
        eax = edi;
        /* 461fc0 call 0x468fa0 */
        VCALL(sub_468fa0, 0x468fa0u, 0x461fc5u, 0, 0);
        /* 461fc5 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 461fc8 mov ecx, dword ptr [eax + 0xc] */
        ecx = rd32((gp(g, eax) + 0xc));
        /* 461fcb push ecx */
        const uint32_t t16 = ecx;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 461fcc lea edx, [esp + 0x58] */
        edx = (uint32_t)(esp + 0x58u);
        /* 461fd0 push edx */
        const uint32_t t17 = edx;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 461fd1 mov eax, edi */
        eax = edi;
        /* 461fd3 call 0x468fa0 */
        VCALL(sub_468fa0, 0x468fa0u, 0x461fd8u, 0, 0);
        /* 461fd8 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 461fdb push eax */
        const uint32_t t18 = eax;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 461fdc lea edi, [esp + 0x6c] */
        edi = (uint32_t)(esp + 0x6cu);
        /* 461fe0 mov eax, ebx */
        eax = ebx;
        /* 461fe2 mov ecx, esi */
        ecx = esi;
        /* 461fe4 call 0x464680 */
        VCALL(sub_464680, 0x464680u, 0x461fe9u, 0, 0);
        /* 461fe9 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 461fec mov edx, dword ptr [ecx + 0xc] */
        edx = rd32((gp(g, ecx) + 0xc));
        /* 461fef add esp, 0x14 */
        const uint32_t t19 = (uint32_t)(esp + 0x14u);
        esp = t19;
        /* 461ff2 push edx */
        const uint32_t t20 = edx;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 461ff3 mov eax, edi */
        eax = edi;
        /* 461ff5 push eax */
        const uint32_t t21 = eax;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 461ff6 lea eax, [esi + 0x7c] */
        eax = (uint32_t)(esi + 0x7cu);
        /* 461ff9 call 0x468fa0 */
        VCALL(sub_468fa0, 0x468fa0u, 0x461ffeu, 0, 0);
        /* 461ffe add esp, 0x8 */
        const uint32_t t22 = (uint32_t)(esp + 0x8u);
        esp = t22;
        /* 462001 jmp 0x462038 */
        fl_z = t22 == 0; fl_s = ((int32_t)t22 < 0);
        goto L_462038;
        L_462038: COVX(0x462038);
        /* 462038 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 46203b fld dword ptr [eax + 0x14] */
        const double t23 = (double)ldf((gp(g, eax) + 0x14));
        /* 46203e lea ecx, [eax + 0x14] */
        ecx = (uint32_t)(eax + 0x14u);
        /* 462041 fadd dword ptr [esp + 0x58] */
        const double t24 = R(t23 + (double)ldf((gp(g, esp) + 0x58)));
        /* 462045 lea edx, [ebx + 0x4] */
        edx = (uint32_t)(ebx + 0x4u);
        /* 462048 mov dword ptr [esp + 0x68], edx */
        wr32((gp(g, esp) + 0x68), edx);
        /* 46204c push ebx */
        const uint32_t t25 = ebx;
        esp -= 4; wr32(gp(g, esp), t25);
        /* 46204d fstp dword ptr [edx] */
        stf(gp(g, edx), (float)t24);
        /* 46204f mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 462052 fld dword ptr [esp + 0x60] */
        const double t26 = (double)ldf((gp(g, esp) + 0x60));
        /* 462056 mov dword ptr [esp + 0x34], ecx */
        wr32((gp(g, esp) + 0x34), ecx);
        /* 46205a fadd dword ptr [eax + 0x18] */
        const double t27 = R(t26 + (double)ldf((gp(g, eax) + 0x18)));
        /* 46205d fstp dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)t27);
        /* 462060 fld dword ptr [eax + 0x1c] */
        const double t28 = (double)ldf((gp(g, eax) + 0x1c));
        /* 462063 lea eax, [ebx + 0x10] */
        eax = (uint32_t)(ebx + 0x10u);
        /* 462066 fadd dword ptr [esp + 0x64] */
        const double t29 = R(t28 + (double)ldf((gp(g, esp) + 0x64)));
        /* 46206a mov dword ptr [esp + 0x70], eax */
        wr32((gp(g, esp) + 0x70), eax);
        /* 46206e fstp dword ptr [ebx + 0xc] */
        stf((gp(g, ebx) + 0xc), (float)t29);
        /* 462071 fld dword ptr [esi + 0x134] */
        const double t30 = (double)ldf((gp(g, esi) + 0x134));
        /* 462077 fmul qword ptr [0x904e98] */
        const double t31 = R(t30 * ldd(g + (uint32_t)(0x904e98u)));
        /* 46207d fstp dword ptr [ebx] */
        stf(gp(g, ebx), (float)t31);
        /* 46207f mov edi, dword ptr [edx] */
        edi = rd32(gp(g, edx));
        /* 462081 mov dword ptr [eax], edi */
        wr32(gp(g, eax), edi);
        /* 462083 mov edi, dword ptr [edx + 0x4] */
        edi = rd32((gp(g, edx) + 0x4));
        /* 462086 mov dword ptr [eax + 0x4], edi */
        wr32((gp(g, eax) + 0x4), edi);
        /* 462089 mov edx, dword ptr [edx + 0x8] */
        edx = rd32((gp(g, edx) + 0x8));
        /* 46208c mov dword ptr [eax + 0x8], edx */
        wr32((gp(g, eax) + 0x8), edx);
        /* 46208f fld dword ptr [esi + 0x4c] */
        const double t32 = (double)ldf((gp(g, esi) + 0x4c));
        /* 462092 fadd dword ptr [eax] */
        const double t33 = R(t32 + (double)ldf(gp(g, eax)));
        /* 462094 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t33);
        /* 462096 fld dword ptr [esi + 0x50] */
        const double t34 = (double)ldf((gp(g, esi) + 0x50));
        /* 462099 fadd dword ptr [eax + 0x4] */
        const double t35 = R(t34 + (double)ldf((gp(g, eax) + 0x4)));
        /* 46209c fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t35);
        /* 46209f fld dword ptr [esi + 0x54] */
        const double t36 = (double)ldf((gp(g, esi) + 0x54));
        /* 4620a2 fadd dword ptr [eax + 0x8] */
        const double t37 = R(t36 + (double)ldf((gp(g, eax) + 0x8)));
        /* 4620a5 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t37);
        /* 4620a8 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 4620aa mov edx, dword ptr [ecx + 0x4] */
        edx = rd32((gp(g, ecx) + 0x4));
        /* 4620ad mov dword ptr [esp + 0xc8], eax */
        wr32((gp(g, esp) + 0xc8), eax);
        /* 4620b4 mov eax, dword ptr [ecx + 0x8] */
        eax = rd32((gp(g, ecx) + 0x8));
        /* 4620b7 mov dword ptr [esp + 0xcc], edx */
        wr32((gp(g, esp) + 0xcc), edx);
        /* 4620be mov dword ptr [esp + 0xd0], eax */
        wr32((gp(g, esp) + 0xd0), eax);
        /* 4620c5 call 0x48baf0 */
        VCALL(sub_48baf0, 0x48baf0u, 0x4620cau, 0, 0);
        /* 4620ca mov dx, word ptr [0x1de9484] */
        edx = (edx & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de9484u))) & 0xFFFFu);
        /* 4620d1 add esp, 0x4 */
        const uint32_t t38 = (uint32_t)(esp + 0x4u);
        esp = t38;
        /* 4620d4 test dx, dx */
        const uint32_t t39 = ((edx & 0xFFFFu) & (edx & 0xFFFFu));
        /* 4620d7 jne 0x462133 */
        if (t39 != 0) {
        fl_z = t39 == 0; fl_s = ((int16_t)t39 < 0);
        goto L_462133;
        }
        fl_z = t39 == 0; fl_s = ((int16_t)t39 < 0);
        goto L_4620d9;
        L_462133: COVX(0x462133);
        /* 462133 mov edi, dword ptr [0x1a5a2dc] */
        edi = rd32(g + (uint32_t)(0x1a5a2dcu));
        /* 462139 xor eax, eax */
        eax = 0u;
        /* 46213b xor ecx, ecx */
        ecx = 0u;
        /* 46213d cmp cx, dx */
        const uint32_t t40 = (ecx & 0xFFFFu);
        const uint32_t t41 = (edx & 0xFFFFu);
        /* 462140 mov dword ptr [esp + 0xb4], eax */
        wr32((gp(g, esp) + 0xb4), eax);
        /* 462147 mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 46214b mov dword ptr [esp + 0x74], eax */
        wr32((gp(g, esp) + 0x74), eax);
        /* 46214f mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 462153 mov dword ptr [esp + 0x34], eax */
        wr32((gp(g, esp) + 0x34), eax);
        /* 462157 mov dword ptr [esp + 0x64], eax */
        wr32((gp(g, esp) + 0x64), eax);
        /* 46215b jge 0x462290 */
        if ((int16_t)(uint16_t)t40 >= (int16_t)(uint16_t)t41) {
        fl_z = (uint16_t)t40 == (uint16_t)t41; fl_s = ((int16_t)(uint16_t)(t40 - t41) < 0);
        goto L_462290;
        }
        fl_z = (uint16_t)t40 == (uint16_t)t41; fl_s = ((int16_t)(uint16_t)(t40 - t41) < 0);
        goto L_462161;
        L_4620d9: COVX(0x4620d9);
        /* 4620d9 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 4620dd fld dword ptr [eax] */
        const double t42 = (double)ldf(gp(g, eax));
        /* 4620df mov ecx, dword ptr [ebp + 0xc] */
        ecx = rd32((gp(g, ebp) + 0xc));
        /* 4620e2 fadd dword ptr [esi + 0x4c] */
        const double t43 = R(t42 + (double)ldf((gp(g, esi) + 0x4c)));
        /* 4620e5 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 4620e8 xor ebx, ebx */
        ebx = 0u;
        /* 4620ea fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t43);
        /* 4620ec fld dword ptr [esi + 0x50] */
        const double t44 = (double)ldf((gp(g, esi) + 0x50));
        /* 4620ef fadd dword ptr [eax + 0x4] */
        const double t45 = R(t44 + (double)ldf((gp(g, eax) + 0x4)));
        /* 4620f2 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t45);
        /* 4620f5 fld dword ptr [esi + 0x54] */
        const double t46 = (double)ldf((gp(g, esi) + 0x54));
        /* 4620f8 fadd dword ptr [eax + 0x8] */
        const double t47 = R(t46 + (double)ldf((gp(g, eax) + 0x8)));
        /* 4620fb fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t47);
        /* 4620fe fld dword ptr [eax] */
        const double t48 = (double)ldf(gp(g, eax));
        /* 462100 fadd dword ptr [ecx] */
        const double t49 = R(t48 + (double)ldf(gp(g, ecx)));
        /* 462102 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t49);
        /* 462104 fld dword ptr [ecx + 0x4] */
        const double t50 = (double)ldf((gp(g, ecx) + 0x4));
        /* 462107 fadd dword ptr [eax + 0x4] */
        const double t51 = R(t50 + (double)ldf((gp(g, eax) + 0x4)));
        /* 46210a fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t51);
        /* 46210d fld dword ptr [ecx + 0x8] */
        const double t52 = (double)ldf((gp(g, ecx) + 0x8));
        /* 462110 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 462113 fadd dword ptr [eax + 0x8] */
        const double t53 = R(t52 + (double)ldf((gp(g, eax) + 0x8)));
        /* 462116 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t53);
        /* 462119 call 0x464cc0 */
        VCALL(sub_464cc0, 0x464cc0u, 0x46211eu, 0, 0);
        /* 46211e xor eax, eax */
        eax = 0u;
        /* 462120 mov dword ptr [ecx + 0xa0], eax */
        wr32((gp(g, ecx) + 0xa0), eax);
        /* 462126 mov dword ptr [ecx + 0xb0], eax */
        wr32((gp(g, ecx) + 0xb0), eax);
        /* 46212c pop edi */
        const uint32_t t54 = rd32(gp(g, esp));
        esp += 4;
        edi = t54;
        /* 46212d pop esi */
        const uint32_t t55 = rd32(gp(g, esp));
        esp += 4;
        esi = t55;
        /* 46212e pop ebx */
        const uint32_t t56 = rd32(gp(g, esp));
        esp += 4;
        ebx = t56;
        /* 46212f mov esp, ebp */
        esp = ebp;
        /* 462131 pop ebp */
        const uint32_t t57 = rd32(gp(g, esp));
        esp += 4;
        ebp = t57;
        /* 462132 ret  */
        esp += 4;
        goto out;
        L_462290: COVX(0x462290);
        /* 462290 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 462294 fld dword ptr [esi + 0x4c] */
        const double t58 = (double)ldf((gp(g, esi) + 0x4c));
        /* 462297 fadd dword ptr [eax] */
        const double t59 = R(t58 + (double)ldf(gp(g, eax)));
        /* 462299 mov ecx, dword ptr [ebp + 0xc] */
        ecx = rd32((gp(g, ebp) + 0xc));
        /* 46229c mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 46229f xor ebx, ebx */
        ebx = 0u;
        /* 4622a1 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t59);
        /* 4622a3 fld dword ptr [esi + 0x50] */
        const double t60 = (double)ldf((gp(g, esi) + 0x50));
        /* 4622a6 fadd dword ptr [eax + 0x4] */
        const double t61 = R(t60 + (double)ldf((gp(g, eax) + 0x4)));
        /* 4622a9 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t61);
        /* 4622ac fld dword ptr [esi + 0x54] */
        const double t62 = (double)ldf((gp(g, esi) + 0x54));
        /* 4622af fadd dword ptr [eax + 0x8] */
        const double t63 = R(t62 + (double)ldf((gp(g, eax) + 0x8)));
        /* 4622b2 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t63);
        /* 4622b5 fld dword ptr [eax] */
        const double t64 = (double)ldf(gp(g, eax));
        /* 4622b7 fadd dword ptr [ecx] */
        const double t65 = R(t64 + (double)ldf(gp(g, ecx)));
        /* 4622b9 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t65);
        /* 4622bb fld dword ptr [ecx + 0x4] */
        const double t66 = (double)ldf((gp(g, ecx) + 0x4));
        /* 4622be fadd dword ptr [eax + 0x4] */
        const double t67 = R(t66 + (double)ldf((gp(g, eax) + 0x4)));
        /* 4622c1 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t67);
        /* 4622c4 fld dword ptr [ecx + 0x8] */
        const double t68 = (double)ldf((gp(g, ecx) + 0x8));
        /* 4622c7 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 4622ca fadd dword ptr [eax + 0x8] */
        const double t69 = R(t68 + (double)ldf((gp(g, eax) + 0x8)));
        /* 4622cd fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t69);
        /* 4622d0 call 0x464cc0 */
        VCALL(sub_464cc0, 0x464cc0u, 0x4622d5u, 0, 0);
        /* 4622d5 xor eax, eax */
        eax = 0u;
        /* 4622d7 mov dword ptr [ecx + 0xa0], eax */
        wr32((gp(g, ecx) + 0xa0), eax);
        /* 4622dd mov dword ptr [ecx + 0xb0], eax */
        wr32((gp(g, ecx) + 0xb0), eax);
        /* 4622e3 mov eax, dword ptr [esp + 0x28] */
        eax = rd32((gp(g, esp) + 0x28));
        /* 4622e7 pop edi */
        const uint32_t t70 = rd32(gp(g, esp));
        esp += 4;
        edi = t70;
        /* 4622e8 pop esi */
        const uint32_t t71 = rd32(gp(g, esp));
        esp += 4;
        esi = t71;
        /* 4622e9 pop ebx */
        const uint32_t t72 = rd32(gp(g, esp));
        esp += 4;
        ebx = t72;
        /* 4622ea mov esp, ebp */
        esp = ebp;
        /* 4622ec pop ebp */
        const uint32_t t73 = rd32(gp(g, esp));
        esp += 4;
        ebp = t73;
        /* 4622ed ret  */
        esp += 4;
        goto out;
        L_462161: COVX(0x462161);
        /* 462161 lea eax, [esp + 0x280] */
        eax = (uint32_t)(esp + 0x280u);
        /* 462168 mov dword ptr [esp + 0x2c], eax */
        wr32((gp(g, esp) + 0x2c), eax);
        goto L_46216c;
        L_46216c: COVX(0x46216c);
        /* 46216c mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 46216e test eax, 0x2002 */
        const uint32_t t74 = (eax & 0x2002u);
        /* 462173 jne 0x462274 */
        if (t74 != 0) {
        fl_z = t74 == 0; fl_s = ((int32_t)t74 < 0);
        goto L_462274;
        }
        fl_z = t74 == 0; fl_s = ((int32_t)t74 < 0);
        goto L_462179;
        L_462274: COVX(0x462274);
        /* 462274 inc dword ptr [esp + 0x64] */
        const uint32_t t75 = (uint32_t)(rd32((gp(g, esp) + 0x64)) + 1u);
        wr32((gp(g, esp) + 0x64), t75);
        /* 462278 movsx eax, dx */
        eax = (uint32_t)(int32_t)(int16_t)(edx & 0xFFFFu);
        /* 46227b add edi, 0xc */
        const uint32_t t76 = (uint32_t)(edi + 0xcu);
        edi = t76;
        /* 46227e cmp dword ptr [esp + 0x64], eax */
        const uint32_t t77 = rd32((gp(g, esp) + 0x64));
        const uint32_t t78 = eax;
        /* 462282 jl 0x46216c */
        if ((int32_t)t77 < (int32_t)t78) {
        fl_z = (uint32_t)t77 == (uint32_t)t78; fl_s = ((int32_t)(uint32_t)(t77 - t78) < 0);
        goto L_46216c;
        }
        fl_z = (uint32_t)t77 == (uint32_t)t78; fl_s = ((int32_t)(uint32_t)(t77 - t78) < 0);
        goto L_462288;
        L_462179: COVX(0x462179);
        /* 462179 test byte ptr [esi + 0x1c], 0x3 */
        const uint32_t t79 = ((uint32_t)g[(uint32_t)(esi + 0x1cu)] & 0x3u);
        /* 46217d jne 0x46218a */
        if (t79 != 0) {
        fl_z = t79 == 0; fl_s = ((int8_t)t79 < 0);
        goto L_46218a;
        }
        fl_z = t79 == 0; fl_s = ((int8_t)t79 < 0);
        goto L_46217f;
        L_462288: COVX(0x462288);
        /* 462288 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        goto L_46228c;
        L_46218a: COVX(0x46218a);
        /* 46218a mov eax, dword ptr [edi + 0x8] */
        eax = rd32((gp(g, edi) + 0x8));
        /* 46218d test eax, eax */
        const uint32_t t80 = (eax & eax);
        /* 46218f je 0x4621a3 */
        if (t80 == 0) {
        fl_z = t80 == 0; fl_s = ((int32_t)t80 < 0);
        goto L_4621a3;
        }
        fl_z = t80 == 0; fl_s = ((int32_t)t80 < 0);
        goto L_462191;
        L_46217f: COVX(0x46217f);
        /* 46217f test eax, 0x1000000 */
        const uint32_t t81 = (eax & 0x1000000u);
        /* 462184 jne 0x462274 */
        if (t81 != 0) {
        fl_z = t81 == 0; fl_s = ((int32_t)t81 < 0);
        goto L_462274;
        }
        fl_z = t81 == 0; fl_s = ((int32_t)t81 < 0);
        goto L_46218a;
        L_46228c: COVX(0x46228c);
        /* 46228c test ecx, ecx */
        const uint32_t t82 = (ecx & ecx);
        /* 46228e jne 0x4622ee */
        if (t82 != 0) {
        fl_z = t82 == 0; fl_s = ((int32_t)t82 < 0);
        goto L_4622ee;
        }
        fl_z = t82 == 0; fl_s = ((int32_t)t82 < 0);
        goto L_462290;
        L_4621a3: COVX(0x4621a3);
        /* 4621a3 fld dword ptr [0x8af004] */
        const double t83 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4621a9 mov ecx, dword ptr [edi + 0x4] */
        ecx = rd32((gp(g, edi) + 0x4));
        /* 4621ac fst dword ptr [0x194a214] */
        stf(g + (uint32_t)(0x194a214u), (float)t83);
        /* 4621b2 fst dword ptr [0x194a210] */
        stf(g + (uint32_t)(0x194a210u), (float)t83);
        /* 4621b8 fst dword ptr [0x194a20c] */
        stf(g + (uint32_t)(0x194a20cu), (float)t83);
        /* 4621be fcomp dword ptr [ebx] */
        const unsigned t84 = cmpcc(t83, (double)ldf(gp(g, ebx)));
        /* 4621c0 fnstsw ax */
        ax_sw = X86C_FNSTSW(t84, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4621c2 test ah, 0x1 */
        /* 4621c5 je 0x462232 */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        goto L_462232;
        }
        goto L_4621c7;
        L_462191: COVX(0x462191);
        /* 462191 mov ecx, dword ptr [eax + 0x34] */
        ecx = rd32((gp(g, eax) + 0x34));
        /* 462194 mov eax, 0x100 */
        eax = 0x100u;
        /* 462199 test word ptr [ecx + 0x4], ax */
        const uint32_t t85 = (rd16z((gp(g, ecx) + 0x4)) & (eax & 0xFFFFu));
        /* 46219d je 0x462274 */
        if (t85 == 0) {
        fl_z = t85 == 0; fl_s = ((int32_t)t85 < 0);
        goto L_462274;
        }
        fl_z = t85 == 0; fl_s = ((int32_t)t85 < 0);
        goto L_4621a3;
        L_4622ee: COVX(0x4622ee);
        /* 4622ee xor eax, eax */
        eax = 0u;
        /* 4622f0 cmp dword ptr [esp + 0x10], 0x1 */
        const uint32_t t86 = rd32((gp(g, esp) + 0x10));
        const uint32_t t87 = 0x1u;
        /* 4622f5 jne 0x46232c */
        if (t86 != t87) {
        fl_z = (uint32_t)t86 == (uint32_t)t87; fl_s = ((int32_t)(uint32_t)(t86 - t87) < 0);
        goto L_46232c;
        }
        fl_z = (uint32_t)t86 == (uint32_t)t87; fl_s = ((int32_t)(uint32_t)(t86 - t87) < 0);
        goto L_4622f7;
        L_462232: COVX(0x462232);
        /* 462232 mov eax, dword ptr [esp + 0x2c] */
        eax = rd32((gp(g, esp) + 0x2c));
        /* 462236 mov edx, dword ptr [edi] */
        edx = rd32(gp(g, edi));
        /* 462238 mov ecx, dword ptr [edi + 0x4] */
        ecx = rd32((gp(g, edi) + 0x4));
        /* 46223b mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 46223d mov edx, dword ptr [edi + 0x8] */
        edx = rd32((gp(g, edi) + 0x8));
        /* 462240 mov dword ptr [eax + 0x4], ecx */
        wr32((gp(g, eax) + 0x4), ecx);
        /* 462243 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 462247 mov dword ptr [eax + 0x8], edx */
        wr32((gp(g, eax) + 0x8), edx);
        /* 46224a inc ecx */
        const uint32_t t88 = (uint32_t)(ecx + 1u);
        ecx = t88;
        /* 46224b add eax, 0xc */
        const uint32_t t89 = (uint32_t)(eax + 0xcu);
        eax = t89;
        /* 46224e test dword ptr [edi], 0x100 */
        const uint32_t t90 = (rd32(gp(g, edi)) & 0x100u);
        /* 462254 mov dword ptr [esp + 0x34], ecx */
        wr32((gp(g, esp) + 0x34), ecx);
        /* 462258 mov dword ptr [esp + 0x2c], eax */
        wr32((gp(g, esp) + 0x2c), eax);
        /* 46225c je 0x462268 */
        if (t90 == 0) {
        fl_z = t90 == 0; fl_s = ((int32_t)t90 < 0);
        goto L_462268;
        }
        fl_z = t90 == 0; fl_s = ((int32_t)t90 < 0);
        goto L_46225e;
        L_4621c7: COVX(0x4621c7);
        /* 4621c7 push 0x0 */
        const uint32_t t91 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t91);
        /* 4621c9 push ebx */
        const uint32_t t92 = ebx;
        esp -= 4; wr32(gp(g, esp), t92);
        /* 4621ca mov eax, ecx */
        eax = ecx;
        /* 4621cc call 0x48ce40 */
        VCALL(sub_48ce40, 0x48ce40u, 0x4621d1u, 0, 0);
        /* 4621d1 add esp, 0x8 */
        const uint32_t t93 = (uint32_t)(esp + 0x8u);
        esp = t93;
        /* 4621d4 test eax, eax */
        const uint32_t t94 = (eax & eax);
        /* 4621d6 je 0x462232 */
        if (t94 == 0) {
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_462232;
        }
        fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
        goto L_4621d8;
        L_46232c: COVX(0x46232c);
        /* 46232c cmp dword ptr [esi + 0xa0], 0x0 */
        const uint32_t t95 = rd32((gp(g, esi) + 0xa0));
        const uint32_t t96 = 0x0u;
        /* 462333 je 0x4623ca */
        if (t95 == t96) {
        fl_z = (uint32_t)t95 == (uint32_t)t96; fl_s = ((int32_t)(uint32_t)(t95 - t96) < 0);
        goto L_4623ca;
        }
        fl_z = (uint32_t)t95 == (uint32_t)t96; fl_s = ((int32_t)(uint32_t)(t95 - t96) < 0);
        goto L_462339;
        L_4622f7: COVX(0x4622f7);
        /* 4622f7 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 4622fb lea eax, [eax + 2*eax] */
        eax = (uint32_t)(eax + 2*eax);
        /* 4622fe mov edx, dword ptr [esp + 4*eax + 0x280] */
        edx = rd32(g + (uint32_t)(esp + 4*eax + 0x280u));
        /* 462305 lea eax, [esp + 4*eax + 0x280] */
        eax = (uint32_t)(esp + 4*eax + 0x280u);
        /* 46230c mov dword ptr [esp + 0x100], edx */
        wr32((gp(g, esp) + 0x100), edx);
        /* 462313 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 462316 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 462319 mov dword ptr [esp + 0x108], eax */
        wr32((gp(g, esp) + 0x108), eax);
        /* 462320 mov dword ptr [esp + 0x104], edx */
        wr32((gp(g, esp) + 0x104), edx);
        /* 462327 mov eax, 0x1 */
        eax = 0x1u;
        goto L_46232c;
        L_462268: COVX(0x462268);
        /* 462268 cmp ecx, 0x1f */
        const uint32_t t97 = ecx;
        const uint32_t t98 = 0x1fu;
        /* 46226b jge 0x46228c */
        if ((int32_t)t97 >= (int32_t)t98) {
        fl_z = (uint32_t)t97 == (uint32_t)t98; fl_s = ((int32_t)(uint32_t)(t97 - t98) < 0);
        goto L_46228c;
        }
        fl_z = (uint32_t)t97 == (uint32_t)t98; fl_s = ((int32_t)(uint32_t)(t97 - t98) < 0);
        goto L_46226d;
        L_46225e: COVX(0x46225e);
        /* 46225e mov dword ptr [0x1a5a244], 0x1 */
        wr32(g + (uint32_t)(0x1a5a244u), 0x1u);
        goto L_462268;
        L_4621d8: COVX(0x4621d8);
        /* 4621d8 test byte ptr [esi + 0x1c], 0x3 */
        const uint32_t t99 = ((uint32_t)g[(uint32_t)(esi + 0x1cu)] & 0x3u);
        /* 4621dc push edi */
        const uint32_t t100 = edi;
        esp -= 4; wr32(gp(g, esp), t100);
        /* 4621dd push ebx */
        const uint32_t t101 = ebx;
        esp -= 4; wr32(gp(g, esp), t101);
        /* 4621de push esi */
        const uint32_t t102 = esi;
        esp -= 4; wr32(gp(g, esp), t102);
        /* 4621df je 0x462211 */
        if (t99 == 0) {
        fl_z = t99 == 0; fl_s = ((int8_t)t99 < 0);
        goto L_462211;
        }
        fl_z = t99 == 0; fl_s = ((int8_t)t99 < 0);
        goto L_4621e1;
        L_4623ca: COVX(0x4623ca);
        /* 4623ca add ecx, -0x1 */
        const uint32_t t103 = (uint32_t)(ecx + 0xffffffffu);
        ecx = t103;
        /* 4623cd js 0x46244c */
        if (((int32_t)t103 < 0)) {
        fl_z = t103 == 0; fl_s = ((int32_t)t103 < 0);
        goto L_46244c;
        }
        fl_z = t103 == 0; fl_s = ((int32_t)t103 < 0);
        goto L_4623cf;
        L_462339: COVX(0x462339);
        /* 462339 xor edx, edx */
        edx = 0u;
        /* 46233b cmp dword ptr [esp + 0x34], edx */
        const uint32_t t104 = rd32((gp(g, esp) + 0x34));
        const uint32_t t105 = edx;
        /* 46233f jle 0x46244c */
        if ((int32_t)t104 <= (int32_t)t105) {
        fl_z = (uint32_t)t104 == (uint32_t)t105; fl_s = ((int32_t)(uint32_t)(t104 - t105) < 0);
        goto L_46244c;
        }
        fl_z = (uint32_t)t104 == (uint32_t)t105; fl_s = ((int32_t)(uint32_t)(t104 - t105) < 0);
        goto L_462345;
        L_46226d: COVX(0x46226d);
        /* 46226d mov dx, word ptr [0x1de9484] */
        edx = (edx & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de9484u))) & 0xFFFFu);
        goto L_462274;
        L_462211: COVX(0x462211);
        /* 462211 mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 462214 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 462217 push edx */
        const uint32_t t106 = edx;
        esp -= 4; wr32(gp(g, esp), t106);
        /* 462218 push eax */
        const uint32_t t107 = eax;
        esp -= 4; wr32(gp(g, esp), t107);
        /* 462219 call 0x4659a0 */
        VCALL(sub_4659a0, 0x4659a0u, 0x46221eu, 0, 0);
        /* 46221e add esp, 0x14 */
        const uint32_t t108 = (uint32_t)(esp + 0x14u);
        esp = t108;
        /* 462221 cmp eax, 0x1 */
        const uint32_t t109 = eax;
        const uint32_t t110 = 0x1u;
        /* 462224 jne 0x462232 */
        if (t109 != t110) {
        fl_z = (uint32_t)t109 == (uint32_t)t110; fl_s = ((int32_t)(uint32_t)(t109 - t110) < 0);
        goto L_462232;
        }
        fl_z = (uint32_t)t109 == (uint32_t)t110; fl_s = ((int32_t)(uint32_t)(t109 - t110) < 0);
        goto L_462226;
        L_4621e1: COVX(0x4621e1);
        /* 4621e1 mov ecx, dword ptr [ebp + 0xc] */
        ecx = rd32((gp(g, ebp) + 0xc));
        /* 4621e4 mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 4621e7 push ecx */
        const uint32_t t111 = ecx;
        esp -= 4; wr32(gp(g, esp), t111);
        /* 4621e8 push edx */
        const uint32_t t112 = edx;
        esp -= 4; wr32(gp(g, esp), t112);
        /* 4621e9 call 0x464e30 */
        VCALL(sub_464e30, 0x464e30u, 0x4621eeu, 0, 0);
        /* 4621ee add esp, 0x14 */
        const uint32_t t113 = (uint32_t)(esp + 0x14u);
        esp = t113;
        /* 4621f1 test eax, eax */
        const uint32_t t114 = (eax & eax);
        /* 4621f3 je 0x462232 */
        if (t114 == 0) {
        fl_z = t114 == 0; fl_s = ((int32_t)t114 < 0);
        goto L_462232;
        }
        fl_z = t114 == 0; fl_s = ((int32_t)t114 < 0);
        goto L_4621f5;
        L_46244c: COVX(0x46244c);
        /* 46244c mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 462450 fld dword ptr [eax] */
        const double t115 = (double)ldf(gp(g, eax));
        /* 462452 mov ecx, dword ptr [esp + 0x68] */
        ecx = rd32((gp(g, esp) + 0x68));
        /* 462456 fadd dword ptr [esp + 0x58] */
        const double t116 = R(t115 + (double)ldf((gp(g, esp) + 0x58)));
        /* 46245a mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 46245d fstp dword ptr [ecx] */
        stf(gp(g, ecx), (float)t116);
        /* 46245f mov ecx, dword ptr [ebp + 0xc] */
        ecx = rd32((gp(g, ebp) + 0xc));
        /* 462462 fld dword ptr [esp + 0x5c] */
        const double t117 = (double)ldf((gp(g, esp) + 0x5c));
        /* 462466 fadd dword ptr [eax + 0x18] */
        const double t118 = R(t117 + (double)ldf((gp(g, eax) + 0x18)));
        /* 462469 fstp dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)t118);
        /* 46246c fld dword ptr [eax + 0x1c] */
        const double t119 = (double)ldf((gp(g, eax) + 0x1c));
        /* 46246f mov eax, dword ptr [esp + 0x6c] */
        eax = rd32((gp(g, esp) + 0x6c));
        /* 462473 fadd dword ptr [esp + 0x60] */
        const double t120 = R(t119 + (double)ldf((gp(g, esp) + 0x60)));
        /* 462477 fstp dword ptr [ebx + 0xc] */
        stf((gp(g, ebx) + 0xc), (float)t120);
        /* 46247a mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 46247c mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 46247e mov edx, dword ptr [ecx + 0x4] */
        edx = rd32((gp(g, ecx) + 0x4));
        /* 462481 mov dword ptr [eax + 0x4], edx */
        wr32((gp(g, eax) + 0x4), edx);
        /* 462484 mov ecx, dword ptr [ecx + 0x8] */
        ecx = rd32((gp(g, ecx) + 0x8));
        /* 462487 mov dword ptr [eax + 0x8], ecx */
        wr32((gp(g, eax) + 0x8), ecx);
        /* 46248a fld dword ptr [eax] */
        const double t121 = (double)ldf(gp(g, eax));
        /* 46248c fadd dword ptr [esi + 0x4c] */
        const double t122 = R(t121 + (double)ldf((gp(g, esi) + 0x4c)));
        /* 46248f fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t122);
        /* 462491 fld dword ptr [esi + 0x50] */
        const double t123 = (double)ldf((gp(g, esi) + 0x50));
        /* 462494 fadd dword ptr [eax + 0x4] */
        const double t124 = R(t123 + (double)ldf((gp(g, eax) + 0x4)));
        /* 462497 fstp dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)t124);
        /* 46249a fld dword ptr [esi + 0x54] */
        const double t125 = (double)ldf((gp(g, esi) + 0x54));
        /* 46249d fadd dword ptr [eax + 0x8] */
        const double t126 = R(t125 + (double)ldf((gp(g, eax) + 0x8)));
        /* 4624a0 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)t126);
        /* 4624a3 xor eax, eax */
        eax = 0u;
        /* 4624a5 cmp dword ptr [esp + 0x34], eax */
        const uint32_t t127 = rd32((gp(g, esp) + 0x34));
        const uint32_t t128 = eax;
        /* 4624a9 mov dword ptr [esi + 0xa0], eax */
        wr32((gp(g, esi) + 0xa0), eax);
        /* 4624af mov dword ptr [esp + 0x64], eax */
        wr32((gp(g, esp) + 0x64), eax);
        /* 4624b3 jle 0x4636a6 */
        if ((int32_t)t127 <= (int32_t)t128) {
        fl_z = (uint32_t)t127 == (uint32_t)t128; fl_s = ((int32_t)(uint32_t)(t127 - t128) < 0);
        goto L_4636a6;
        }
        fl_z = (uint32_t)t127 == (uint32_t)t128; fl_s = ((int32_t)(uint32_t)(t127 - t128) < 0);
        goto L_4624b9;
        L_4623cf: COVX(0x4623cf);
        /* 4623cf lea edi, [eax + 2*eax] */
        edi = (uint32_t)(eax + 2*eax);
        /* 4623d2 lea edi, [esp + 4*edi + 0x100] */
        edi = (uint32_t)(esp + 4*edi + 0x100u);
        /* 4623d9 lea eax, [ecx + 2*ecx] */
        eax = (uint32_t)(ecx + 2*ecx);
        /* 4623dc mov dword ptr [esp + 0x2c], edi */
        wr32((gp(g, esp) + 0x2c), edi);
        /* 4623e0 lea eax, [esp + 4*eax + 0x280] */
        eax = (uint32_t)(esp + 4*eax + 0x280u);
        goto L_4623e7;
        L_462345: COVX(0x462345);
        /* 462345 lea ecx, [eax + 2*eax] */
        ecx = (uint32_t)(eax + 2*eax);
        /* 462348 lea ecx, [esp + 4*ecx + 0x100] */
        ecx = (uint32_t)(esp + 4*ecx + 0x100u);
        /* 46234f mov dword ptr [esp + 0x2c], ecx */
        wr32((gp(g, esp) + 0x2c), ecx);
        /* 462353 lea eax, [esp + 0x280] */
        eax = (uint32_t)(esp + 0x280u);
        /* 46235a lea ebx, [ebx] */
        ebx = (uint32_t)(ebx);
        goto L_462360;
        L_462226: COVX(0x462226);
        /* 462226 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 46222a mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 46222e mov dword ptr [esp + 0x18], ecx */
        wr32((gp(g, esp) + 0x18), ecx);
        goto L_462232;
        L_4621f5: COVX(0x4621f5);
        /* 4621f5 cmp dword ptr [esp + 0x28], eax */
        const uint32_t t129 = rd32((gp(g, esp) + 0x28));
        const uint32_t t130 = eax;
        /* 4621f9 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 4621fd mov dword ptr [esp + 0x10], 0x1 */
        wr32((gp(g, esp) + 0x10), 0x1u);
        /* 462205 mov dword ptr [esp + 0x18], ecx */
        wr32((gp(g, esp) + 0x18), ecx);
        /* 462209 jge 0x462232 */
        if ((int32_t)t129 >= (int32_t)t130) {
        fl_z = (uint32_t)t129 == (uint32_t)t130; fl_s = ((int32_t)(uint32_t)(t129 - t130) < 0);
        goto L_462232;
        }
        fl_z = (uint32_t)t129 == (uint32_t)t130; fl_s = ((int32_t)(uint32_t)(t129 - t130) < 0);
        goto L_46220b;
        L_4636a6: COVX(0x4636a6);
        /* 4636a6 mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 4636a9 movzx eax, word ptr [edx + 0x1c] */
        eax = rd16z((gp(g, edx) + 0x1c));
        /* 4636ad test al, 0x1 */
        const uint32_t t131 = (((eax >> 0) & 0xFFu) & 0x1u);
        /* 4636af je 0x4637a8 */
        if (t131 == 0) {
        fl_z = t131 == 0; fl_s = ((int8_t)t131 < 0);
        goto L_4637a8;
        }
        fl_z = t131 == 0; fl_s = ((int8_t)t131 < 0);
        goto L_4636b5;
        L_4624b9: COVX(0x4624b9);
        /* 4624b9 lea esp, [esp] */
        esp = (uint32_t)(esp);
        goto L_4624c0;
        L_4623e7: COVX(0x4623e7);
        /* 4623e7 cmp dword ptr [esp + 0x10], 0x1 */
        const uint32_t t132 = rd32((gp(g, esp) + 0x10));
        const uint32_t t133 = 0x1u;
        /* 4623ec jne 0x4623fe */
        if (t132 != t133) {
        fl_z = (uint32_t)t132 == (uint32_t)t133; fl_s = ((int32_t)(uint32_t)(t132 - t133) < 0);
        goto L_4623fe;
        }
        fl_z = (uint32_t)t132 == (uint32_t)t133; fl_s = ((int32_t)(uint32_t)(t132 - t133) < 0);
        goto L_4623ee;
        L_462360: COVX(0x462360);
        /* 462360 cmp dword ptr [esp + 0x10], 0x1 */
        const uint32_t t134 = rd32((gp(g, esp) + 0x10));
        const uint32_t t135 = 0x1u;
        /* 462365 jne 0x462377 */
        if (t134 != t135) {
        fl_z = (uint32_t)t134 == (uint32_t)t135; fl_s = ((int32_t)(uint32_t)(t134 - t135) < 0);
        goto L_462377;
        }
        fl_z = (uint32_t)t134 == (uint32_t)t135; fl_s = ((int32_t)(uint32_t)(t134 - t135) < 0);
        goto L_462367;
        L_46220b: COVX(0x46220b);
        /* 46220b mov dword ptr [esp + 0x28], eax */
        wr32((gp(g, esp) + 0x28), eax);
        /* 46220f jmp 0x462232 */
        goto L_462232;
        L_4637a8: COVX(0x4637a8);
        /* 4637a8 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 4637ab jmp 0x4637af */
        goto L_4637af;
        L_4636b5: COVX(0x4636b5);
        /* 4636b5 test eax, 0x4000 */
        const uint32_t t136 = (eax & 0x4000u);
        /* 4636ba jne 0x4637a8 */
        if (t136 != 0) {
        fl_z = t136 == 0; fl_s = ((int32_t)t136 < 0);
        goto L_4637a8;
        }
        fl_z = t136 == 0; fl_s = ((int32_t)t136 < 0);
        goto L_4636c0;
        L_4624c0: COVX(0x4624c0);
        /* 4624c0 fld dword ptr [0x8af004] */
        const double t137 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4624c6 lea edi, [eax + 2*eax] */
        edi = (uint32_t)(eax + 2*eax);
        /* 4624c9 mov edx, dword ptr [esp + 4*edi + 0x108] */
        edx = rd32(g + (uint32_t)(esp + 4*edi + 0x108u));
        /* 4624d0 mov ecx, dword ptr [esp + 4*edi + 0x104] */
        ecx = rd32(g + (uint32_t)(esp + 4*edi + 0x104u));
        /* 4624d7 fst dword ptr [0x194a214] */
        stf(g + (uint32_t)(0x194a214u), (float)t137);
        /* 4624dd lea edi, [esp + 4*edi + 0x100] */
        edi = (uint32_t)(esp + 4*edi + 0x100u);
        /* 4624e4 fst dword ptr [0x194a210] */
        stf(g + (uint32_t)(0x194a210u), (float)t137);
        /* 4624ea fst dword ptr [0x194a20c] */
        stf(g + (uint32_t)(0x194a20cu), (float)t137);
        /* 4624f0 mov dword ptr [esp + 0x18], edi */
        wr32((gp(g, esp) + 0x18), edi);
        /* 4624f4 fcomp dword ptr [ebx] */
        const unsigned t138 = cmpcc(t137, (double)ldf(gp(g, ebx)));
        /* 4624f6 mov dword ptr [esp + 0x2c], edx */
        wr32((gp(g, esp) + 0x2c), edx);
        /* 4624fa fnstsw ax */
        ax_sw = X86C_FNSTSW(t138, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4624fc test ah, 0x1 */
        /* 4624ff je 0x463685 */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        goto L_463685;
        }
        goto L_462505;
        L_4623fe: COVX(0x4623fe);
        /* 4623fe mov edx, dword ptr [esi + 0xb0] */
        edx = rd32((gp(g, esi) + 0xb0));
        /* 462404 cmp edx, dword ptr [eax + 0x4] */
        const uint32_t t139 = edx;
        const uint32_t t140 = rd32((gp(g, eax) + 0x4));
        /* 462407 jne 0x46242d */
        if (t139 != t140) {
        fl_z = (uint32_t)t139 == (uint32_t)t140; fl_s = ((int32_t)(uint32_t)(t139 - t140) < 0);
        goto L_46242d;
        }
        fl_z = (uint32_t)t139 == (uint32_t)t140; fl_s = ((int32_t)(uint32_t)(t139 - t140) < 0);
        goto L_462409;
        L_4623ee: COVX(0x4623ee);
        /* 4623ee cmp ecx, dword ptr [esp + 0x18] */
        const uint32_t t141 = ecx;
        const uint32_t t142 = rd32((gp(g, esp) + 0x18));
        /* 4623f2 jne 0x4623fe */
        if (t141 != t142) {
        fl_z = (uint32_t)t141 == (uint32_t)t142; fl_s = ((int32_t)(uint32_t)(t141 - t142) < 0);
        goto L_4623fe;
        }
        fl_z = (uint32_t)t141 == (uint32_t)t142; fl_s = ((int32_t)(uint32_t)(t141 - t142) < 0);
        goto L_4623f4;
        L_462377: COVX(0x462377);
        /* 462377 mov edi, dword ptr [esi + 0xb0] */
        edi = rd32((gp(g, esi) + 0xb0));
        /* 46237d cmp edi, dword ptr [eax + 0x4] */
        const uint32_t t143 = edi;
        const uint32_t t144 = rd32((gp(g, eax) + 0x4));
        /* 462380 mov edi, dword ptr [eax] */
        edi = rd32(gp(g, eax));
        /* 462382 jne 0x4623a6 */
        if (t143 != t144) {
        fl_z = (uint32_t)t143 == (uint32_t)t144; fl_s = ((int32_t)(uint32_t)(t143 - t144) < 0);
        goto L_4623a6;
        }
        fl_z = (uint32_t)t143 == (uint32_t)t144; fl_s = ((int32_t)(uint32_t)(t143 - t144) < 0);
        goto L_462384;
        L_462367: COVX(0x462367);
        /* 462367 cmp edx, dword ptr [esp + 0x18] */
        const uint32_t t145 = edx;
        const uint32_t t146 = rd32((gp(g, esp) + 0x18));
        /* 46236b jne 0x462377 */
        if (t145 != t146) {
        fl_z = (uint32_t)t145 == (uint32_t)t146; fl_s = ((int32_t)(uint32_t)(t145 - t146) < 0);
        goto L_462377;
        }
        fl_z = (uint32_t)t145 == (uint32_t)t146; fl_s = ((int32_t)(uint32_t)(t145 - t146) < 0);
        goto L_46236d;
        L_4637af: COVX(0x4637af);
        /* 4637af mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 4637b3 fld dword ptr [eax] */
        const double t147 = (double)ldf(gp(g, eax));
        /* 4637b5 mov edx, dword ptr [esp + 0x6c] */
        edx = rd32((gp(g, esp) + 0x6c));
        /* 4637b9 fadd dword ptr [edx] */
        const double t148 = R(t147 + (double)ldf(gp(g, edx)));
        /* 4637bb mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 4637be fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t148);
        /* 4637c0 fld dword ptr [ebx + 0x14] */
        const double t149 = (double)ldf((gp(g, ebx) + 0x14));
        /* 4637c3 fadd dword ptr [ecx + 0x18] */
        const double t150 = R(t149 + (double)ldf((gp(g, ecx) + 0x18)));
        /* 4637c6 fstp dword ptr [ecx + 0x18] */
        stf((gp(g, ecx) + 0x18), (float)t150);
        /* 4637c9 fld dword ptr [ebx + 0x18] */
        const double t151 = (double)ldf((gp(g, ebx) + 0x18));
        /* 4637cc xor ebx, ebx */
        ebx = 0u;
        /* 4637ce fadd dword ptr [ecx + 0x1c] */
        const double t152 = R(t151 + (double)ldf((gp(g, ecx) + 0x1c)));
        /* 4637d1 fstp dword ptr [ecx + 0x1c] */
        stf((gp(g, ecx) + 0x1c), (float)t152);
        /* 4637d4 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 4637d7 call 0x464cc0 */
        VCALL(sub_464cc0, 0x464cc0u, 0x4637dcu, 0, 0);
        /* 4637dc mov eax, dword ptr [esp + 0x28] */
        eax = rd32((gp(g, esp) + 0x28));
        /* 4637e0 pop edi */
        const uint32_t t153 = rd32(gp(g, esp));
        esp += 4;
        edi = t153;
        /* 4637e1 pop esi */
        const uint32_t t154 = rd32(gp(g, esp));
        esp += 4;
        esi = t154;
        /* 4637e2 pop ebx */
        const uint32_t t155 = rd32(gp(g, esp));
        esp += 4;
        ebx = t155;
        /* 4637e3 mov esp, ebp */
        esp = ebp;
        /* 4637e5 pop ebp */
        const uint32_t t156 = rd32(gp(g, esp));
        esp += 4;
        ebp = t156;
        /* 4637e6 ret  */
        esp += 4;
        goto out;
        L_4636c0: COVX(0x4636c0);
        /* 4636c0 mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 4636c3 fld dword ptr [0x8af004] */
        const double t157 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4636c9 movzx esi, word ptr [ecx + 0x4] */
        esi = rd16z((gp(g, ecx) + 0x4));
        /* 4636cd test esi, 0x4000 */
        const uint32_t t158 = (esi & 0x4000u);
        /* 4636d3 jne 0x463720 */
        if (t158 != 0) {
        { const double n0_ = t157; x[0] = n0_; }
        fl_z = t158 == 0; fl_s = ((int32_t)t158 < 0);
        goto L_463720;
        }
        { const double n0_ = t157; x[0] = n0_; }
        fl_z = t158 == 0; fl_s = ((int32_t)t158 < 0);
        goto L_4636d5;
        L_463685: COVX(0x463685);
        /* 463685 mov eax, dword ptr [esp + 0x64] */
        eax = rd32((gp(g, esp) + 0x64));
        /* 463689 inc eax */
        const uint32_t t159 = (uint32_t)(eax + 1u);
        eax = t159;
        /* 46368a cmp eax, dword ptr [esp + 0x34] */
        const uint32_t t160 = eax;
        const uint32_t t161 = rd32((gp(g, esp) + 0x34));
        /* 46368e mov dword ptr [esp + 0x64], eax */
        wr32((gp(g, esp) + 0x64), eax);
        /* 463692 jl 0x4624c0 */
        if ((int32_t)t160 < (int32_t)t161) {
        fl_z = (uint32_t)t160 == (uint32_t)t161; fl_s = ((int32_t)(uint32_t)(t160 - t161) < 0);
        goto L_4624c0;
        }
        fl_z = (uint32_t)t160 == (uint32_t)t161; fl_s = ((int32_t)(uint32_t)(t160 - t161) < 0);
        goto L_463698;
        L_462505: COVX(0x462505);
        /* 462505 push 0x0 */
        const uint32_t t162 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t162);
        /* 462507 push ebx */
        const uint32_t t163 = ebx;
        esp -= 4; wr32(gp(g, esp), t163);
        /* 462508 mov eax, ecx */
        eax = ecx;
        /* 46250a call 0x48ce40 */
        VCALL(sub_48ce40, 0x48ce40u, 0x46250fu, 0, 0);
        /* 46250f add esp, 0x8 */
        const uint32_t t164 = (uint32_t)(esp + 0x8u);
        esp = t164;
        /* 462512 test eax, eax */
        const uint32_t t165 = (eax & eax);
        /* 462514 je 0x463685 */
        if (t165 == 0) {
        fl_z = t165 == 0; fl_s = ((int32_t)t165 < 0);
        goto L_463685;
        }
        fl_z = t165 == 0; fl_s = ((int32_t)t165 < 0);
        goto L_46251a;
        L_46242d: COVX(0x46242d);
        /* 46242d mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 46242f mov dword ptr [edi], edx */
        wr32(gp(g, edi), edx);
        /* 462431 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 462434 mov dword ptr [edi + 0x4], edx */
        wr32((gp(g, edi) + 0x4), edx);
        /* 462437 mov edx, dword ptr [eax + 0x8] */
        edx = rd32((gp(g, eax) + 0x8));
        /* 46243a mov dword ptr [edi + 0x8], edx */
        wr32((gp(g, edi) + 0x8), edx);
        /* 46243d add edi, 0xc */
        const uint32_t t166 = (uint32_t)(edi + 0xcu);
        edi = t166;
        /* 462440 mov dword ptr [esp + 0x2c], edi */
        wr32((gp(g, esp) + 0x2c), edi);
        fl_z = t166 == 0; fl_s = ((int32_t)t166 < 0);
        goto L_462444;
        L_462409: COVX(0x462409);
        /* 462409 mov edx, dword ptr [esp + 0x34] */
        edx = rd32((gp(g, esp) + 0x34));
        /* 46240d mov edi, dword ptr [eax] */
        edi = rd32(gp(g, eax));
        /* 46240f lea edx, [edx + 2*edx] */
        edx = (uint32_t)(edx + 2*edx);
        /* 462412 lea edx, [esp + 4*edx + 0xf4] */
        edx = (uint32_t)(esp + 4*edx + 0xf4u);
        /* 462419 mov dword ptr [edx], edi */
        wr32(gp(g, edx), edi);
        /* 46241b mov edi, dword ptr [eax + 0x4] */
        edi = rd32((gp(g, eax) + 0x4));
        /* 46241e mov dword ptr [edx + 0x4], edi */
        wr32((gp(g, edx) + 0x4), edi);
        /* 462421 mov edi, dword ptr [eax + 0x8] */
        edi = rd32((gp(g, eax) + 0x8));
        /* 462424 mov dword ptr [edx + 0x8], edi */
        wr32((gp(g, edx) + 0x8), edi);
        /* 462427 mov edi, dword ptr [esp + 0x2c] */
        edi = rd32((gp(g, esp) + 0x2c));
        /* 46242b jmp 0x462444 */
        goto L_462444;
        L_4623f4: COVX(0x4623f4);
        /* 4623f4 mov dword ptr [esp + 0x10], 0x0 */
        wr32((gp(g, esp) + 0x10), 0x0u);
        /* 4623fc jmp 0x462444 */
        goto L_462444;
        L_4623a6: COVX(0x4623a6);
        /* 4623a6 mov dword ptr [ecx], edi */
        wr32(gp(g, ecx), edi);
        /* 4623a8 mov edi, dword ptr [eax + 0x4] */
        edi = rd32((gp(g, eax) + 0x4));
        /* 4623ab mov dword ptr [ecx + 0x4], edi */
        wr32((gp(g, ecx) + 0x4), edi);
        /* 4623ae mov edi, dword ptr [eax + 0x8] */
        edi = rd32((gp(g, eax) + 0x8));
        /* 4623b1 mov dword ptr [ecx + 0x8], edi */
        wr32((gp(g, ecx) + 0x8), edi);
        /* 4623b4 add ecx, 0xc */
        const uint32_t t167 = (uint32_t)(ecx + 0xcu);
        ecx = t167;
        /* 4623b7 mov dword ptr [esp + 0x2c], ecx */
        wr32((gp(g, esp) + 0x2c), ecx);
        fl_z = t167 == 0; fl_s = ((int32_t)t167 < 0);
        goto L_4623bb;
        L_462384: COVX(0x462384);
        /* 462384 mov ecx, dword ptr [esp + 0x34] */
        ecx = rd32((gp(g, esp) + 0x34));
        /* 462388 lea ecx, [ecx + 2*ecx] */
        ecx = (uint32_t)(ecx + 2*ecx);
        /* 46238b lea ecx, [esp + 4*ecx + 0xf4] */
        ecx = (uint32_t)(esp + 4*ecx + 0xf4u);
        /* 462392 mov dword ptr [ecx], edi */
        wr32(gp(g, ecx), edi);
        /* 462394 mov edi, dword ptr [eax + 0x4] */
        edi = rd32((gp(g, eax) + 0x4));
        /* 462397 mov dword ptr [ecx + 0x4], edi */
        wr32((gp(g, ecx) + 0x4), edi);
        /* 46239a mov edi, dword ptr [eax + 0x8] */
        edi = rd32((gp(g, eax) + 0x8));
        /* 46239d mov dword ptr [ecx + 0x8], edi */
        wr32((gp(g, ecx) + 0x8), edi);
        /* 4623a0 mov ecx, dword ptr [esp + 0x2c] */
        ecx = rd32((gp(g, esp) + 0x2c));
        /* 4623a4 jmp 0x4623bb */
        goto L_4623bb;
        L_46236d: COVX(0x46236d);
        /* 46236d mov dword ptr [esp + 0x10], 0x0 */
        wr32((gp(g, esp) + 0x10), 0x0u);
        /* 462375 jmp 0x4623bb */
        goto L_4623bb;
        L_463720: COVX(0x463720);
        /* 463720 fcom dword ptr [edx + 0x68] */
        const unsigned t168 = cmpcc(x[0], (double)ldf((gp(g, edx) + 0x68)));
        /* 463723 fnstsw ax */
        ax_sw = X86C_FNSTSW(t168, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463725 test ah, 0x1 */
        /* 463728 jne 0x4637ad */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_4637ad;
        }
        goto L_46372e;
        L_4636d5: COVX(0x4636d5);
        /* 4636d5 movsx edi, byte ptr [edx] */
        edi = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(edx)];
        /* 4636d8 fcom dword ptr [8*edi + 0x1defba4] */
        const unsigned t169 = cmpcc(x[0], (double)ldf(g + (uint32_t)(8*edi + 0x1defba4u)));
        /* 4636df fnstsw ax */
        ax_sw = X86C_FNSTSW(t169, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4636e1 test ah, 0x44 */
        /* 4636e4 jnp 0x463720 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_463720;
        }
        goto L_4636e6;
        L_463698: COVX(0x463698);
        /* 463698 cmp dword ptr [esp + 0xb4], 0x1 */
        const uint32_t t170 = rd32((gp(g, esp) + 0xb4));
        const uint32_t t171 = 0x1u;
        /* 4636a0 je 0x4637e7 */
        if (t170 == t171) {
        fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
        goto L_4637e7;
        }
        fl_z = (uint32_t)t170 == (uint32_t)t171; fl_s = ((int32_t)(uint32_t)(t170 - t171) < 0);
        goto L_4636a6;
        L_46251a: COVX(0x46251a);
        /* 46251a mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 46251d movzx ecx, word ptr [eax + 0x4] */
        ecx = rd16z((gp(g, eax) + 0x4));
        /* 462521 mov edx, 0x1 */
        edx = 0x1u;
        /* 462526 mov dword ptr [esp + 0x1c], edx */
        wr32((gp(g, esp) + 0x1c), edx);
        /* 46252a test dl, cl */
        const uint32_t t172 = (((edx >> 0) & 0xFFu) & ((ecx >> 0) & 0xFFu));
        /* 46252c je 0x462665 */
        if (t172 == 0) {
        fl_z = t172 == 0; fl_s = ((int8_t)t172 < 0);
        goto L_462665;
        }
        fl_z = t172 == 0; fl_s = ((int8_t)t172 < 0);
        goto L_462532;
        L_462444: COVX(0x462444);
        /* 462444 dec ecx */
        const uint32_t t173 = (uint32_t)(ecx - 1u);
        ecx = t173;
        /* 462445 sub eax, 0xc */
        const uint32_t t174 = (uint32_t)(eax - 0xcu);
        const uint32_t t175 = eax;
        eax = t174;
        /* 462448 test ecx, ecx */
        const uint32_t t176 = (ecx & ecx);
        /* 46244a jge 0x4623e7 */
        if (!((int32_t)t176 < 0)) {
        fl_z = t176 == 0; fl_s = ((int32_t)t176 < 0);
        goto L_4623e7;
        }
        fl_z = t176 == 0; fl_s = ((int32_t)t176 < 0);
        goto L_46244c;
        L_4623bb: COVX(0x4623bb);
        /* 4623bb inc edx */
        const uint32_t t177 = (uint32_t)(edx + 1u);
        edx = t177;
        /* 4623bc add eax, 0xc */
        const uint32_t t178 = (uint32_t)(eax + 0xcu);
        eax = t178;
        /* 4623bf cmp edx, dword ptr [esp + 0x34] */
        const uint32_t t179 = edx;
        const uint32_t t180 = rd32((gp(g, esp) + 0x34));
        /* 4623c3 jl 0x462360 */
        if ((int32_t)t179 < (int32_t)t180) {
        fl_z = (uint32_t)t179 == (uint32_t)t180; fl_s = ((int32_t)(uint32_t)(t179 - t180) < 0);
        goto L_462360;
        }
        fl_z = (uint32_t)t179 == (uint32_t)t180; fl_s = ((int32_t)(uint32_t)(t179 - t180) < 0);
        goto L_4623c5;
        L_4637ad: COVX(0x4637ad);
        /* 4637ad fstp st(0) */
        goto L_4637af;
        L_46372e: COVX(0x46372e);
        /* 46372e fld dword ptr [edx + 0x64] */
        const double t181 = (double)ldf((gp(g, edx) + 0x64));
        /* 463731 fld dword ptr [edx + 0xe8] */
        const double t182 = (double)ldf((gp(g, edx) + 0xe8));
        /* 463737 fcompp  */
        const unsigned t183 = cmpcc(t182, t181);
        /* 463739 fnstsw ax */
        ax_sw = X86C_FNSTSW(t183, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46373b test ah, 0x1 */
        /* 46373e jne 0x4637ad */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_4637ad;
        }
        goto L_463740;
        L_4636e6: COVX(0x4636e6);
        /* 4636e6 test esi, 0x2000 */
        const uint32_t t184 = (esi & 0x2000u);
        /* 4636ec jne 0x4636f5 */
        if (t184 != 0) {
        fl_z = t184 == 0; fl_s = ((int32_t)t184 < 0);
        goto L_4636f5;
        }
        fl_z = t184 == 0; fl_s = ((int32_t)t184 < 0);
        goto L_4636ee;
        L_4637e7: COVX(0x4637e7);
        /* 4637e7 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 4637ea mov ecx, dword ptr [esp + 0x74] */
        ecx = rd32((gp(g, esp) + 0x74));
        /* 4637ee mov edx, dword ptr [esp + 0x6c] */
        edx = rd32((gp(g, esp) + 0x6c));
        /* 4637f2 mov dword ptr [eax + 0xb0], ecx */
        wr32((gp(g, eax) + 0xb0), ecx);
        /* 4637f8 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 4637fc fld dword ptr [eax] */
        const double t185 = (double)ldf(gp(g, eax));
        /* 4637fe pop edi */
        const uint32_t t186 = rd32(gp(g, esp));
        esp += 4;
        edi = t186;
        /* 4637ff fadd dword ptr [edx] */
        const double t187 = R(t185 + (double)ldf(gp(g, edx)));
        /* 463801 pop esi */
        const uint32_t t188 = rd32(gp(g, esp));
        esp += 4;
        esi = t188;
        /* 463802 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t187);
        /* 463804 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 463807 fld dword ptr [ebx + 0x14] */
        const double t189 = (double)ldf((gp(g, ebx) + 0x14));
        /* 46380a fadd dword ptr [eax + 0x18] */
        const double t190 = R(t189 + (double)ldf((gp(g, eax) + 0x18)));
        /* 46380d fstp dword ptr [eax + 0x18] */
        stf((gp(g, eax) + 0x18), (float)t190);
        /* 463810 fld dword ptr [ebx + 0x18] */
        const double t191 = (double)ldf((gp(g, ebx) + 0x18));
        /* 463813 pop ebx */
        const uint32_t t192 = rd32(gp(g, esp));
        esp += 4;
        ebx = t192;
        /* 463814 fadd dword ptr [eax + 0x1c] */
        const double t193 = R(t191 + (double)ldf((gp(g, eax) + 0x1c)));
        /* 463817 fstp dword ptr [eax + 0x1c] */
        stf((gp(g, eax) + 0x1c), (float)t193);
        /* 46381a mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 46381e mov esp, ebp */
        esp = ebp;
        /* 463820 pop ebp */
        const uint32_t t194 = rd32(gp(g, esp));
        esp += 4;
        ebp = t194;
        /* 463821 ret  */
        esp += 4;
        goto out;
        L_462665: COVX(0x462665);
        /* 462665 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 462668 movzx eax, word ptr [eax + 0x4] */
        eax = rd16z((gp(g, eax) + 0x4));
        /* 46266c or dword ptr [esp + 0x1c], 0x4 */
        const uint32_t t195 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) | 0x4u);
        wr32((gp(g, esp) + 0x1c), t195);
        /* 462671 test al, 0x3 */
        const uint32_t t196 = (((eax >> 0) & 0xFFu) & 0x3u);
        /* 462673 je 0x46280a */
        if (t196 == 0) {
        fl_z = t196 == 0; fl_s = ((int8_t)t196 < 0);
        goto L_46280a;
        }
        fl_z = t196 == 0; fl_s = ((int8_t)t196 < 0);
        goto L_462679;
        L_462532: COVX(0x462532);
        /* 462532 mov ecx, dword ptr [esp + 0x74] */
        ecx = rd32((gp(g, esp) + 0x74));
        /* 462536 cmp ecx, dword ptr [edi + 0x4] */
        const uint32_t t197 = ecx;
        const uint32_t t198 = rd32((gp(g, edi) + 0x4));
        /* 462539 je 0x462665 */
        if (t197 == t198) {
        fl_z = (uint32_t)t197 == (uint32_t)t198; fl_s = ((int32_t)(uint32_t)(t197 - t198) < 0);
        goto L_462665;
        }
        fl_z = (uint32_t)t197 == (uint32_t)t198; fl_s = ((int32_t)(uint32_t)(t197 - t198) < 0);
        goto L_46253f;
        L_4623c5: COVX(0x4623c5);
        /* 4623c5 jmp 0x46244c */
        goto L_46244c;
        L_463740: COVX(0x463740);
        /* 463740 test byte ptr [edx + 0x8c], 0x1c */
        const uint32_t t199 = ((uint32_t)g[(uint32_t)(edx + 0x8cu)] & 0x1cu);
        /* 463747 jne 0x4637ad */
        if (t199 != 0) {
        fl_z = t199 == 0; fl_s = ((int8_t)t199 < 0);
        goto L_4637ad;
        }
        fl_z = t199 == 0; fl_s = ((int8_t)t199 < 0);
        goto L_463749;
        L_4636f5: COVX(0x4636f5);
        /* 4636f5 fld dword ptr [8*edi + 0x1defba4] */
        const double t200 = (double)ldf(g + (uint32_t)(8*edi + 0x1defba4u));
        /* 4636fc fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t200);
        /* 463700 fld dword ptr [esp + 0x70] */
        const double t201 = (double)ldf((gp(g, esp) + 0x70));
        /* 463704 fcomp qword ptr [0x904e28] */
        const unsigned t202 = cmpcc(t201, ldd(g + (uint32_t)(0x904e28u)));
        /* 46370a fnstsw ax */
        ax_sw = X86C_FNSTSW(t202, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46370c test ah, 0x41 */
        /* 46370f jp 0x4637ad */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        goto L_4637ad;
        }
        goto L_463715;
        L_4636ee: COVX(0x4636ee);
        /* 4636ee cmp word ptr [edx + 0x14], 0x0 */
        const uint32_t t203 = rd16z((gp(g, edx) + 0x14));
        const uint32_t t204 = 0x0u;
        /* 4636f3 jne 0x463720 */
        if ((uint16_t)t203 != (uint16_t)t204) {
        fl_z = (uint16_t)t203 == (uint16_t)t204; fl_s = ((int16_t)(uint16_t)(t203 - t204) < 0);
        goto L_463720;
        }
        fl_z = (uint16_t)t203 == (uint16_t)t204; fl_s = ((int16_t)(uint16_t)(t203 - t204) < 0);
        goto L_4636f5;
        L_46280a: COVX(0x46280a);
        /* 46280a mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 46280d mov ax, word ptr [ecx + 0x1c] */
        eax = (eax & 0xFFFF0000u) | ((rd16z((gp(g, ecx) + 0x1c))) & 0xFFFFu);
        /* 462811 or dword ptr [esp + 0x1c], 0x8 */
        const uint32_t t205 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) | 0x8u);
        wr32((gp(g, esp) + 0x1c), t205);
        /* 462816 and ax, 0x3 */
        const uint32_t t206 = (uint32_t)(int32_t)(int16_t)((eax & 0xFFFFu) & 0x3u);
        eax = (eax & 0xFFFF0000u) | (((t206 & 0xFFFFu)) & 0xFFFFu);
        /* 46281a mov word ptr [esp + 0x48], ax */
        wr16((gp(g, esp) + 0x48), (eax & 0xFFFFu));
        /* 46281f je 0x4629f9 */
        if (t206 == 0) {
        fl_z = t206 == 0; fl_s = ((int32_t)t206 < 0);
        goto L_4629f9;
        }
        fl_z = t206 == 0; fl_s = ((int32_t)t206 < 0);
        goto L_462825;
        L_462679: COVX(0x462679);
        /* 462679 test eax, 0x2000 */
        const uint32_t t207 = (eax & 0x2000u);
        /* 46267e jne 0x46280a */
        if (t207 != 0) {
        fl_z = t207 == 0; fl_s = ((int32_t)t207 < 0);
        goto L_46280a;
        }
        fl_z = t207 == 0; fl_s = ((int32_t)t207 < 0);
        goto L_462684;
        L_46253f: COVX(0x46253f);
        /* 46253f fld dword ptr [ebx + 0x6c] */
        const double t208 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 462542 cmp dword ptr [0x1a5a244], edx */
        const uint32_t t209 = rd32(g + (uint32_t)(0x1a5a244u));
        const uint32_t t210 = edx;
        /* 462548 jne 0x46256c */
        if (t209 != t210) {
        { const double n0_ = t208; x[0] = n0_; }
        fl_z = (uint32_t)t209 == (uint32_t)t210; fl_s = ((int32_t)(uint32_t)(t209 - t210) < 0);
        goto L_46256c;
        }
        { const double n0_ = t208; x[0] = n0_; }
        fl_z = (uint32_t)t209 == (uint32_t)t210; fl_s = ((int32_t)(uint32_t)(t209 - t210) < 0);
        goto L_46254a;
        L_463749: COVX(0x463749);
        /* 463749 fld dword ptr [0x109dff0] */
        const double t211 = (double)ldf(g + (uint32_t)(0x109dff0u));
        /* 46374f fcomp dword ptr [edx + 0x34] */
        const unsigned t212 = cmpcc(t211, (double)ldf((gp(g, edx) + 0x34)));
        /* 463752 fnstsw ax */
        ax_sw = X86C_FNSTSW(t212, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463754 test ah, 0x5 */
        /* 463757 jp 0x4637ad */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4637ad;
        }
        goto L_463759;
        L_463715: COVX(0x463715);
        /* 463715 cmp word ptr [edx + 0x14], 0x0 */
        const uint32_t t213 = rd16z((gp(g, edx) + 0x14));
        const uint32_t t214 = 0x0u;
        /* 46371a jne 0x4637ad */
        if ((uint16_t)t213 != (uint16_t)t214) {
        fl_z = (uint16_t)t213 == (uint16_t)t214; fl_s = ((int16_t)(uint16_t)(t213 - t214) < 0);
        goto L_4637ad;
        }
        fl_z = (uint16_t)t213 == (uint16_t)t214; fl_s = ((int16_t)(uint16_t)(t213 - t214) < 0);
        goto L_463720;
        L_4629f9: COVX(0x4629f9);
        /* 4629f9 mov edi, dword ptr [esp + 0x44] */
        edi = rd32((gp(g, esp) + 0x44));
        /* 4629fd lea esi, [ebx + 0x48] */
        esi = (uint32_t)(ebx + 0x48u);
        /* 462a00 xor ebx, ebx */
        ebx = 0u;
        /* 462a02 mov dword ptr [esp + 0x10], esi */
        wr32((gp(g, esp) + 0x10), esi);
        /* 462a06 call 0x4469e0 */
        VCALL(sub_4469e0, 0x4469e0u, 0x462a0bu, 0, 0);
        /* 462a0b mov esi, eax */
        esi = eax;
        /* 462a0d cmp esi, 0x2c00 */
        const uint32_t t215 = esi;
        const uint32_t t216 = 0x2c00u;
        /* 462a13 jle 0x462af9 */
        if ((int32_t)t215 <= (int32_t)t216) {
        fl_z = (uint32_t)t215 == (uint32_t)t216; fl_s = ((int32_t)(uint32_t)(t215 - t216) < 0);
        goto L_462af9;
        }
        fl_z = (uint32_t)t215 == (uint32_t)t216; fl_s = ((int32_t)(uint32_t)(t215 - t216) < 0);
        goto L_462a19;
        L_462825: COVX(0x462825);
        /* 462825 mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 462828 mov eax, 0x2000 */
        eax = 0x2000u;
        /* 46282d test word ptr [edx + 0x4], ax */
        const uint32_t t217 = (rd16z((gp(g, edx) + 0x4)) & (eax & 0xFFFFu));
        /* 462831 jne 0x4629f9 */
        if (t217 != 0) {
        fl_z = t217 == 0; fl_s = ((int32_t)t217 < 0);
        goto L_4629f9;
        }
        fl_z = t217 == 0; fl_s = ((int32_t)t217 < 0);
        goto L_462837;
        L_462684: COVX(0x462684);
        /* 462684 cmp dword ptr [0x1a5a244], 0x0 */
        const uint32_t t218 = rd32(g + (uint32_t)(0x1a5a244u));
        const uint32_t t219 = 0x0u;
        /* 46268b fld dword ptr [ebx + 0x6c] */
        const double t220 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 46268e fadd dword ptr [ebx + 0x54] */
        const double t221 = R(t220 + (double)ldf((gp(g, ebx) + 0x54)));
        /* 462691 mov ecx, dword ptr [esp + 0x68] */
        ecx = rd32((gp(g, esp) + 0x68));
        /* 462695 fsub dword ptr [ecx] */
        const double t222 = R(t221 - (double)ldf(gp(g, ecx)));
        /* 462697 fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)t222);
        /* 46269e je 0x4626a8 */
        if (t218 == t219) {
        fl_z = (uint32_t)t218 == (uint32_t)t219; fl_s = ((int32_t)(uint32_t)(t218 - t219) < 0);
        goto L_4626a8;
        }
        fl_z = (uint32_t)t218 == (uint32_t)t219; fl_s = ((int32_t)(uint32_t)(t218 - t219) < 0);
        goto L_4626a0;
        L_46256c: COVX(0x46256c);
        /* 46256c fadd dword ptr [ebx + 0x60] */
        const double t223 = R(x[0] + (double)ldf((gp(g, ebx) + 0x60)));
        /* 46256f mov ecx, dword ptr [esp + 0x30] */
        ecx = rd32((gp(g, esp) + 0x30));
        /* 462573 fsub dword ptr [esp + 0x4c] */
        const double t224 = R(t223 - (double)ldf((gp(g, esp) + 0x4c)));
        /* 462577 fsub dword ptr [ecx] */
        const double t225 = R(t224 - (double)ldf(gp(g, ecx)));
        /* 462579 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t225);
        /* 46257d fld dword ptr [ebx + 0x70] */
        const double t226 = (double)ldf((gp(g, ebx) + 0x70));
        /* 462580 fadd dword ptr [ebx + 0x64] */
        const double t227 = R(t226 + (double)ldf((gp(g, ebx) + 0x64)));
        /* 462583 fsub dword ptr [esp + 0x50] */
        const double t228 = R(t227 - (double)ldf((gp(g, esp) + 0x50)));
        /* 462587 fsub dword ptr [eax + 0x18] */
        const double t229 = R(t228 - (double)ldf((gp(g, eax) + 0x18)));
        /* 46258a fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t229);
        /* 46258e fld dword ptr [ebx + 0x74] */
        const double t230 = (double)ldf((gp(g, ebx) + 0x74));
        /* 462591 fadd dword ptr [ebx + 0x68] */
        const double t231 = R(t230 + (double)ldf((gp(g, ebx) + 0x68)));
        /* 462594 fsub dword ptr [esp + 0x54] */
        const double t232 = R(t231 - (double)ldf((gp(g, esp) + 0x54)));
        { const double n0_ = t232; x[0] = n0_; }
        goto L_462598;
        L_46254a: COVX(0x46254a);
        /* 46254a fadd dword ptr [ebx + 0x54] */
        const double t233 = R(x[0] + (double)ldf((gp(g, ebx) + 0x54)));
        /* 46254d mov edx, dword ptr [esp + 0x30] */
        edx = rd32((gp(g, esp) + 0x30));
        /* 462551 fsub dword ptr [edx] */
        const double t234 = R(t233 - (double)ldf(gp(g, edx)));
        /* 462553 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t234);
        /* 462557 fld dword ptr [ebx + 0x70] */
        const double t235 = (double)ldf((gp(g, ebx) + 0x70));
        /* 46255a fadd dword ptr [ebx + 0x58] */
        const double t236 = R(t235 + (double)ldf((gp(g, ebx) + 0x58)));
        /* 46255d fsub dword ptr [eax + 0x18] */
        const double t237 = R(t236 - (double)ldf((gp(g, eax) + 0x18)));
        /* 462560 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t237);
        /* 462564 fld dword ptr [ebx + 0x74] */
        const double t238 = (double)ldf((gp(g, ebx) + 0x74));
        /* 462567 fadd dword ptr [ebx + 0x5c] */
        const double t239 = R(t238 + (double)ldf((gp(g, ebx) + 0x5c)));
        /* 46256a jmp 0x462598 */
        { const double n0_ = t239; x[0] = n0_; }
        goto L_462598;
        L_463759: COVX(0x463759);
        /* 463759 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 46375c fld dword ptr [eax] */
        const double t240 = (double)ldf(gp(g, eax));
        /* 46375e mov edx, dword ptr [esp + 0x30] */
        edx = rd32((gp(g, esp) + 0x30));
        /* 463762 fld qword ptr [0x904e98] */
        const double t241 = ldd(g + (uint32_t)(0x904e98u));
        /* 463768 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 46376b fmul st(1), st */
        const double t242 = R(t240 * t241);
        /* 46376d xor ebx, ebx */
        ebx = 0u;
        /* 46376f fxch st(1) */
        /* 463771 fsubr dword ptr [edx] */
        const double t243 = R((double)ldf(gp(g, edx)) - t242);
        /* 463773 fstp dword ptr [edx] */
        stf(gp(g, edx), (float)t243);
        /* 463775 fld dword ptr [ecx + 0x18] */
        const double t244 = (double)ldf((gp(g, ecx) + 0x18));
        /* 463778 fld dword ptr [eax + 0x4] */
        const double t245 = (double)ldf((gp(g, eax) + 0x4));
        /* 46377b fmul st, st(2) */
        const double t246 = R(t245 * t241);
        /* 46377d fsubp st(1), st */
        const double t247 = R(t244 - t246);
        /* 46377f fstp dword ptr [ecx + 0x18] */
        stf((gp(g, ecx) + 0x18), (float)t247);
        /* 463782 fld dword ptr [eax + 0x8] */
        const double t248 = (double)ldf((gp(g, eax) + 0x8));
        /* 463785 fmulp st(1), st */
        const double t249 = R(t241 * t248);
        /* 463787 fsubr dword ptr [ecx + 0x1c] */
        const double t250 = R((double)ldf((gp(g, ecx) + 0x1c)) - t249);
        /* 46378a fstp dword ptr [ecx + 0x1c] */
        stf((gp(g, ecx) + 0x1c), (float)t250);
        /* 46378d mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 463790 fst dword ptr [eax] */
        stf(gp(g, eax), (float)x[0]);
        /* 463792 fst dword ptr [eax + 0x4] */
        stf((gp(g, eax) + 0x4), (float)x[0]);
        /* 463795 fstp dword ptr [eax + 0x8] */
        stf((gp(g, eax) + 0x8), (float)x[0]);
        /* 463798 call 0x464cc0 */
        VCALL(sub_464cc0, 0x464cc0u, 0x46379du, 0, 0);
        /* 46379d mov eax, dword ptr [esp + 0x28] */
        eax = rd32((gp(g, esp) + 0x28));
        /* 4637a1 pop edi */
        const uint32_t t251 = rd32(gp(g, esp));
        esp += 4;
        edi = t251;
        /* 4637a2 pop esi */
        const uint32_t t252 = rd32(gp(g, esp));
        esp += 4;
        esi = t252;
        /* 4637a3 pop ebx */
        const uint32_t t253 = rd32(gp(g, esp));
        esp += 4;
        ebx = t253;
        /* 4637a4 mov esp, ebp */
        esp = ebp;
        /* 4637a6 pop ebp */
        const uint32_t t254 = rd32(gp(g, esp));
        esp += 4;
        ebp = t254;
        /* 4637a7 ret  */
        esp += 4;
        goto out;
        L_462af9: COVX(0x462af9);
        /* 462af9 mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        /* 462afd mov eax, dword ptr [ebx + 0x6c] */
        eax = rd32((gp(g, ebx) + 0x6c));
        /* 462b00 mov ecx, dword ptr [ebx + 0x70] */
        ecx = rd32((gp(g, ebx) + 0x70));
        /* 462b03 mov edx, dword ptr [ebx + 0x74] */
        edx = rd32((gp(g, ebx) + 0x74));
        /* 462b06 mov dword ptr [esp + 0xb8], eax */
        wr32((gp(g, esp) + 0xb8), eax);
        /* 462b0d mov eax, dword ptr [ebx + 0x54] */
        eax = rd32((gp(g, ebx) + 0x54));
        /* 462b10 mov dword ptr [esp + 0x78], eax */
        wr32((gp(g, esp) + 0x78), eax);
        /* 462b14 fld dword ptr [esp + 0x78] */
        const double t255 = (double)ldf((gp(g, esp) + 0x78));
        /* 462b18 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 462b1c fsub dword ptr [eax] */
        const double t256 = R(t255 - (double)ldf(gp(g, eax)));
        /* 462b1e mov dword ptr [esp + 0xbc], ecx */
        wr32((gp(g, esp) + 0xbc), ecx);
        /* 462b25 mov ecx, dword ptr [ebx + 0x58] */
        ecx = rd32((gp(g, ebx) + 0x58));
        /* 462b28 mov dword ptr [esp + 0x7c], ecx */
        wr32((gp(g, esp) + 0x7c), ecx);
        /* 462b2c fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t256);
        /* 462b30 mov dword ptr [esp + 0xc0], edx */
        wr32((gp(g, esp) + 0xc0), edx);
        /* 462b37 fld dword ptr [esp + 0x7c] */
        const double t257 = (double)ldf((gp(g, esp) + 0x7c));
        /* 462b3b mov edx, dword ptr [ebx + 0x5c] */
        edx = rd32((gp(g, ebx) + 0x5c));
        /* 462b3e fsub dword ptr [eax + 0x4] */
        const double t258 = R(t257 - (double)ldf((gp(g, eax) + 0x4)));
        /* 462b41 mov dword ptr [esp + 0x80], edx */
        wr32((gp(g, esp) + 0x80), edx);
        /* 462b48 fstp dword ptr [esp + 0x7c] */
        stf((gp(g, esp) + 0x7c), (float)t258);
        /* 462b4c fld dword ptr [esp + 0x80] */
        const double t259 = (double)ldf((gp(g, esp) + 0x80));
        /* 462b53 fsub dword ptr [eax + 0x8] */
        const double t260 = R(t259 - (double)ldf((gp(g, eax) + 0x8)));
        /* 462b56 fstp dword ptr [esp + 0x80] */
        stf((gp(g, esp) + 0x80), (float)t260);
        /* 462b5d fld dword ptr [esp + 0xb8] */
        const double t261 = (double)ldf((gp(g, esp) + 0xb8));
        /* 462b64 fmul st(0), st */
        const double t262 = R(t261 * t261);
        /* 462b66 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t262);
        /* 462b6a fld dword ptr [esp + 0xbc] */
        const double t263 = (double)ldf((gp(g, esp) + 0xbc));
        /* 462b71 fmul st(0), st */
        const double t264 = R(t263 * t263);
        /* 462b73 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t264);
        /* 462b77 fld dword ptr [esp + 0xc0] */
        const double t265 = (double)ldf((gp(g, esp) + 0xc0));
        /* 462b7e fmul st(0), st */
        const double t266 = R(t265 * t265);
        /* 462b80 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t266);
        /* 462b84 fld dword ptr [esp + 0x14] */
        const double t267 = (double)ldf((gp(g, esp) + 0x14));
        /* 462b88 fadd dword ptr [esp + 0x20] */
        const double t268 = R(t267 + (double)ldf((gp(g, esp) + 0x20)));
        /* 462b8c fadd dword ptr [esp + 0xc] */
        const double t269 = R(t268 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462b90 fldz  */
        /* 462b92 fcom st(1) */
        const unsigned t270 = cmpcc(0.0, t269);
        /* 462b94 fnstsw ax */
        ax_sw = X86C_FNSTSW(t270, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462b96 test ah, 0x5 */
        /* 462b99 jp 0x462b9f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t269; x[0] = n0_; x[1] = n1_; }
        goto L_462b9f;
        }
        { const double n0_ = 0.0; const double n1_ = t269; x[0] = n0_; x[1] = n1_; }
        goto L_462b9b;
        L_462a19: COVX(0x462a19);
        /* 462a19 mov esi, dword ptr [esp + 0x10] */
        esi = rd32((gp(g, esp) + 0x10));
        /* 462a1d fld dword ptr [esi + 0x4] */
        const double t271 = (double)ldf((gp(g, esi) + 0x4));
        /* 462a20 fld dword ptr [0x1de94a4] */
        const double t272 = (double)ldf(g + (uint32_t)(0x1de94a4u));
        /* 462a26 fld st(0) */
        /* 462a28 fmulp st(2), st */
        const double t273 = R(t271 * t272);
        /* 462a2a fxch st(1) */
        /* 462a2c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t273);
        /* 462a30 fld dword ptr [esp + 0x14] */
        const double t274 = (double)ldf((gp(g, esp) + 0x14));
        /* 462a34 fld dword ptr [0x1de94a0] */
        const double t275 = (double)ldf(g + (uint32_t)(0x1de94a0u));
        /* 462a3a fld st(0) */
        /* 462a3c fmul dword ptr [esi] */
        const double t276 = R(t275 * (double)ldf(gp(g, esi)));
        /* 462a3e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t276);
        /* 462a42 fld dword ptr [esp + 0x14] */
        const double t277 = (double)ldf((gp(g, esp) + 0x14));
        /* 462a46 faddp st(2), st */
        const double t278 = R(t274 + t277);
        /* 462a48 fld dword ptr [esi + 0x8] */
        const double t279 = (double)ldf((gp(g, esi) + 0x8));
        /* 462a4b fld dword ptr [0x1de94a8] */
        const double t280 = (double)ldf(g + (uint32_t)(0x1de94a8u));
        /* 462a51 fld st(0) */
        /* 462a53 fmulp st(2), st */
        const double t281 = R(t279 * t280);
        /* 462a55 fxch st(1) */
        /* 462a57 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t281);
        /* 462a5b fld dword ptr [esp + 0x14] */
        const double t282 = (double)ldf((gp(g, esp) + 0x14));
        /* 462a5f faddp st(3), st */
        const double t283 = R(t278 + t282);
        /* 462a61 fxch st(2) */
        /* 462a63 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t283);
        /* 462a67 fld dword ptr [esp + 0x14] */
        const double t284 = (double)ldf((gp(g, esp) + 0x14));
        /* 462a6b fcomp dword ptr [0x8af004] */
        const unsigned t285 = cmpcc(t284, (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 462a71 fnstsw ax */
        ax_sw = X86C_FNSTSW(t285, 3u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462a73 test ah, 0x5 */
        /* 462a76 jp 0x462abf */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t275; const double n1_ = t280; const double n2_ = t272; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_462abf;
        }
        { const double n0_ = t275; const double n1_ = t280; const double n2_ = t272; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_462a78;
        L_462837: COVX(0x462837);
        /* 462837 test dword ptr [ecx + 0x8c], 0x100 */
        const uint32_t t286 = (rd32((gp(g, ecx) + 0x8c)) & 0x100u);
        /* 462841 jne 0x4629f9 */
        if (t286 != 0) {
        fl_z = t286 == 0; fl_s = ((int32_t)t286 < 0);
        goto L_4629f9;
        }
        fl_z = t286 == 0; fl_s = ((int32_t)t286 < 0);
        goto L_462847;
        L_4626a8: COVX(0x4626a8);
        /* 4626a8 fld dword ptr [ebx + 0x70] */
        const double t287 = (double)ldf((gp(g, ebx) + 0x70));
        /* 4626ab fadd dword ptr [ebx + 0x58] */
        const double t288 = R(t287 + (double)ldf((gp(g, ebx) + 0x58)));
        /* 4626ae fsub dword ptr [ebx + 0x8] */
        const double t289 = R(t288 - (double)ldf((gp(g, ebx) + 0x8)));
        { const double n0_ = t289; x[0] = n0_; }
        goto L_4626b1;
        L_4626a0: COVX(0x4626a0);
        /* 4626a0 fld dword ptr [0x8af004] */
        const double t290 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4626a6 jmp 0x4626b1 */
        { const double n0_ = t290; x[0] = n0_; }
        goto L_4626b1;
        L_462598: COVX(0x462598);
        /* 462598 fsub dword ptr [eax + 0x1c] */
        const double t291 = R(x[0] - (double)ldf((gp(g, eax) + 0x1c)));
        /* 46259b lea eax, [esp + 0x38] */
        eax = (uint32_t)(esp + 0x38u);
        /* 46259f fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t291);
        /* 4625a3 call 0x77fc30 */
        VCALL(sub_77fc30, 0x77fc30u, 0x4625a8u, 0, 1);
        /* 4625a8 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)x[0]);
        /* 4625ac fld dword ptr [0x8af004] */
        const double t292 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4625b2 fcomp dword ptr [esp + 0x48] */
        const unsigned t293 = cmpcc(t292, (double)ldf((gp(g, esp) + 0x48)));
        /* 4625b6 fnstsw ax */
        ax_sw = X86C_FNSTSW(t293, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4625b8 test ah, 0x44 */
        /* 4625bb jnp 0x462665 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_462665;
        }
        goto L_4625c1;
        L_462b9f: COVX(0x462b9f);
        /* 462b9f fstp st(1) */
        goto L_462ba1;
        L_462b9b: COVX(0x462b9b);
        /* 462b9b fstp st(0) */
        /* 462b9d jmp 0x462ba1 */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_462ba1;
        L_462abf: COVX(0x462abf);
        /* 462abf mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 462ac3 fstp st(0) */
        /* 462ac5 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 462ac9 fstp st(0) */
        /* 462acb mov ecx, dword ptr [ebp + 0x8] */
        ecx = rd32((gp(g, ebp) + 0x8));
        /* 462ace fstp st(0) */
        /* 462ad0 push edx */
        const uint32_t t294 = edx;
        esp -= 4; wr32(gp(g, esp), t294);
        /* 462ad1 mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 462ad4 push eax */
        const uint32_t t295 = eax;
        esp -= 4; wr32(gp(g, esp), t295);
        /* 462ad5 movsx eax, byte ptr [edx] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(edx)];
        /* 462ad8 push ecx */
        const uint32_t t296 = ecx;
        esp -= 4; wr32(gp(g, esp), t296);
        /* 462ad9 call 0x463870 */
        VCALL(sub_463870, 0x463870u, 0x462adeu, 0, 0);
        /* 462ade add esp, 0xc */
        const uint32_t t297 = (uint32_t)(esp + 0xcu);
        esp = t297;
        /* 462ae1 xor ebx, ebx */
        ebx = 0u;
        /* 462ae3 call 0x4469e0 */
        VCALL(sub_4469e0, 0x4469e0u, 0x462ae8u, 0, 0);
        /* 462ae8 fld dword ptr [0x8af004] */
        const double t298 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462aee mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        /* 462af2 mov esi, eax */
        esi = eax;
        /* 462af4 jmp 0x462c14 */
        { const double n0_ = t298; x[0] = n0_; }
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_462c14;
        L_462a78: COVX(0x462a78);
        /* 462a78 fld qword ptr [0x904dd0] */
        const double t299 = ldd(g + (uint32_t)(0x904dd0u));
        /* 462a7e lea edi, [esp + 0xd0] */
        edi = (uint32_t)(esp + 0xd0u);
        /* 462a85 fmul st(1), st */
        const double t300 = R(x[0] * t299);
        /* 462a87 fxch st(1) */
        /* 462a89 fstp dword ptr [esp + 0xd0] */
        stf((gp(g, esp) + 0xd0), (float)t300);
        /* 462a90 fmul st(2), st */
        const double t301 = R(x[2] * t299);
        /* 462a92 fxch st(2) */
        /* 462a94 fstp dword ptr [esp + 0xd4] */
        stf((gp(g, esp) + 0xd4), (float)t301);
        /* 462a9b fmulp st(1), st */
        const double t302 = R(t299 * x[1]);
        /* 462a9d fstp dword ptr [esp + 0xd8] */
        stf((gp(g, esp) + 0xd8), (float)t302);
        /* 462aa4 call 0x4469e0 */
        VCALL(sub_4469e0, 0x4469e0u, 0x462aa9u, 0, 0);
        /* 462aa9 or dword ptr [esp + 0x1c], 0x12 */
        const uint32_t t303 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) | 0x12u);
        wr32((gp(g, esp) + 0x1c), t303);
        /* 462aae fld dword ptr [0x8af004] */
        const double t304 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462ab4 mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        /* 462ab8 mov esi, eax */
        esi = eax;
        /* 462aba jmp 0x462c19 */
        { const double n0_ = t304; x[0] = n0_; }
        fl_z = t303 == 0; fl_s = ((int32_t)t303 < 0);
        goto L_462c19;
        L_462847: COVX(0x462847);
        /* 462847 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 46284a mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 46284c mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 46284f mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 462852 mov dword ptr [esp + 0x90], ecx */
        wr32((gp(g, esp) + 0x90), ecx);
        /* 462859 fld dword ptr [esp + 0x90] */
        const double t305 = (double)ldf((gp(g, esp) + 0x90));
        /* 462860 fmul st(0), st */
        const double t306 = R(t305 * t305);
        /* 462862 mov dword ptr [esp + 0x94], edx */
        wr32((gp(g, esp) + 0x94), edx);
        /* 462869 mov dword ptr [esp + 0x98], eax */
        wr32((gp(g, esp) + 0x98), eax);
        /* 462870 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t306);
        /* 462874 fld dword ptr [esp + 0x94] */
        const double t307 = (double)ldf((gp(g, esp) + 0x94));
        /* 46287b fmul st(0), st */
        const double t308 = R(t307 * t307);
        /* 46287d fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t308);
        /* 462881 fld dword ptr [esp + 0x98] */
        const double t309 = (double)ldf((gp(g, esp) + 0x98));
        /* 462888 fmul st(0), st */
        const double t310 = R(t309 * t309);
        /* 46288a fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t310);
        /* 46288e fld dword ptr [esp + 0x20] */
        const double t311 = (double)ldf((gp(g, esp) + 0x20));
        /* 462892 fadd dword ptr [esp + 0x10] */
        const double t312 = R(t311 + (double)ldf((gp(g, esp) + 0x10)));
        /* 462896 fadd dword ptr [esp + 0x14] */
        const double t313 = R(t312 + (double)ldf((gp(g, esp) + 0x14)));
        /* 46289a fldz  */
        /* 46289c fcom st(1) */
        const unsigned t314 = cmpcc(0.0, t313);
        /* 46289e fnstsw ax */
        ax_sw = X86C_FNSTSW(t314, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4628a0 test ah, 0x5 */
        /* 4628a3 jp 0x4628a9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t313; x[0] = n0_; x[1] = n1_; }
        goto L_4628a9;
        }
        { const double n0_ = 0.0; const double n1_ = t313; x[0] = n0_; x[1] = n1_; }
        goto L_4628a5;
        L_4626b1: COVX(0x4626b1);
        /* 4626b1 fstp dword ptr [esp + 0x88] */
        stf((gp(g, esp) + 0x88), (float)x[0]);
        /* 4626b8 fld dword ptr [ebx + 0x74] */
        const double t315 = (double)ldf((gp(g, ebx) + 0x74));
        /* 4626bb fadd dword ptr [ebx + 0x5c] */
        const double t316 = R(t315 + (double)ldf((gp(g, ebx) + 0x5c)));
        /* 4626be fsub dword ptr [ebx + 0xc] */
        const double t317 = R(t316 - (double)ldf((gp(g, ebx) + 0xc)));
        /* 4626c1 fstp dword ptr [esp + 0x8c] */
        stf((gp(g, esp) + 0x8c), (float)t317);
        /* 4626c8 fld dword ptr [esp + 0x84] */
        const double t318 = (double)ldf((gp(g, esp) + 0x84));
        /* 4626cf fmul st(0), st */
        const double t319 = R(t318 * t318);
        /* 4626d1 fstp dword ptr [esp + 0x48] */
        stf((gp(g, esp) + 0x48), (float)t319);
        /* 4626d5 fld dword ptr [esp + 0x88] */
        const double t320 = (double)ldf((gp(g, esp) + 0x88));
        /* 4626dc fmul st(0), st */
        const double t321 = R(t320 * t320);
        /* 4626de fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t321);
        /* 4626e2 fld dword ptr [esp + 0x8c] */
        const double t322 = (double)ldf((gp(g, esp) + 0x8c));
        /* 4626e9 fmul st(0), st */
        const double t323 = R(t322 * t322);
        /* 4626eb fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t323);
        /* 4626ef fld dword ptr [esp + 0x10] */
        const double t324 = (double)ldf((gp(g, esp) + 0x10));
        /* 4626f3 fadd dword ptr [esp + 0x48] */
        const double t325 = R(t324 + (double)ldf((gp(g, esp) + 0x48)));
        /* 4626f7 fadd dword ptr [esp + 0x20] */
        const double t326 = R(t325 + (double)ldf((gp(g, esp) + 0x20)));
        /* 4626fb fldz  */
        /* 4626fd fcom st(1) */
        const unsigned t327 = cmpcc(0.0, t326);
        /* 4626ff fnstsw ax */
        ax_sw = X86C_FNSTSW(t327, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462701 test ah, 0x5 */
        /* 462704 jp 0x46270a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t326; x[0] = n0_; x[1] = n1_; }
        goto L_46270a;
        }
        { const double n0_ = 0.0; const double n1_ = t326; x[0] = n0_; x[1] = n1_; }
        goto L_462706;
        L_4625c1: COVX(0x4625c1);
        /* 4625c1 lea esi, [esp + 0x38] */
        esi = (uint32_t)(esp + 0x38u);
        /* 4625c5 call 0x77f3a0 */
        VCALL(sub_77f3a0, 0x77f3a0u, 0x4625cau, 0, 1);
        /* 4625ca fstp st(0) */
        /* 4625cc test dword ptr [edi], 0x100 */
        const uint32_t t328 = (rd32(gp(g, edi)) & 0x100u);
        /* 4625d2 fld dword ptr [esp + 0x3c] */
        const double t329 = (double)ldf((gp(g, esp) + 0x3c));
        /* 4625d6 je 0x462609 */
        if (t328 == 0) {
        { const double n0_ = t329; x[0] = n0_; }
        fl_z = t328 == 0; fl_s = ((int32_t)t328 < 0);
        goto L_462609;
        }
        { const double n0_ = t329; x[0] = n0_; }
        fl_z = t328 == 0; fl_s = ((int32_t)t328 < 0);
        goto L_4625d8;
        L_462ba1: COVX(0x462ba1);
        /* 462ba1 call 0x8290a0 */
        VCALL(sub_8290a0, 0x8290a0u, 0x462ba6u, 1, 1);
        /* 462ba6 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 462baa fld dword ptr [esp + 0xc] */
        const double t330 = (double)ldf((gp(g, esp) + 0xc));
        /* 462bae fld dword ptr [0x8af004] */
        const double t331 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462bb4 fcom st(1) */
        const unsigned t332 = cmpcc(t331, t330);
        /* 462bb6 fnstsw ax */
        ax_sw = X86C_FNSTSW(t332, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462bb8 fstp st(1) */
        /* 462bba test ah, 0x1 */
        /* 462bbd je 0x462c14 */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        { const double n0_ = t331; x[0] = n0_; }
        goto L_462c14;
        }
        { const double n0_ = t331; x[0] = n0_; }
        goto L_462bbf;
        L_462c14: COVX(0x462c14);
        /* 462c14 or dword ptr [esp + 0x1c], 0x2 */
        const uint32_t t333 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) | 0x2u);
        wr32((gp(g, esp) + 0x1c), t333);
        fl_z = t333 == 0; fl_s = ((int32_t)t333 < 0);
        goto L_462c19;
        L_462c19: COVX(0x462c19);
        /* 462c19 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 462c1c movzx ecx, word ptr [edi + 0x4] */
        ecx = rd16z((gp(g, edi) + 0x4));
        /* 462c20 test cl, 0x2 */
        const uint32_t t334 = (((ecx >> 0) & 0xFFu) & 0x2u);
        /* 462c23 jne 0x463644 */
        if (t334 != 0) {
        fl_z = t334 == 0; fl_s = ((int8_t)t334 < 0);
        goto L_463644;
        }
        fl_z = t334 == 0; fl_s = ((int8_t)t334 < 0);
        goto L_462c29;
        L_4628a9: COVX(0x4628a9);
        /* 4628a9 fstp st(1) */
        goto L_4628ab;
        L_4628a5: COVX(0x4628a5);
        /* 4628a5 fstp st(0) */
        /* 4628a7 jmp 0x4628ab */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4628ab;
        L_46270a: COVX(0x46270a);
        /* 46270a fstp st(1) */
        goto L_46270c;
        L_462706: COVX(0x462706);
        /* 462706 fstp st(0) */
        /* 462708 jmp 0x46270c */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_46270c;
        L_462609: COVX(0x462609);
        /* 462609 fmul dword ptr [ebx + 0x4c] */
        const double t335 = R(x[0] * (double)ldf((gp(g, ebx) + 0x4c)));
        /* 46260c fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t335);
        /* 462610 fld dword ptr [esp + 0x10] */
        const double t336 = (double)ldf((gp(g, esp) + 0x10));
        /* 462614 fld dword ptr [ebx + 0x48] */
        const double t337 = (double)ldf((gp(g, ebx) + 0x48));
        /* 462617 fmul dword ptr [esp + 0x38] */
        const double t338 = R(t337 * (double)ldf((gp(g, esp) + 0x38)));
        /* 46261b fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t338);
        /* 46261f fadd dword ptr [esp + 0x10] */
        const double t339 = R(t336 + (double)ldf((gp(g, esp) + 0x10)));
        /* 462623 fld dword ptr [ebx + 0x50] */
        const double t340 = (double)ldf((gp(g, ebx) + 0x50));
        /* 462626 fmul dword ptr [esp + 0x40] */
        const double t341 = R(t340 * (double)ldf((gp(g, esp) + 0x40)));
        /* 46262a fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t341);
        /* 46262e fadd dword ptr [esp + 0x10] */
        const double t342 = R(t339 + (double)ldf((gp(g, esp) + 0x10)));
        { const double n0_ = t342; x[0] = n0_; }
        goto L_462632;
        L_4625d8: COVX(0x4625d8);
        /* 4625d8 fld dword ptr [0x8af004] */
        const double t343 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4625de fcomp st(1) */
        const unsigned t344 = cmpcc(t343, x[0]);
        /* 4625e0 fnstsw ax */
        ax_sw = X86C_FNSTSW(t344, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4625e2 test ah, 0x5 */
        /* 4625e5 jp 0x462609 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_462609;
        }
        goto L_4625e7;
        L_462bbf: COVX(0x462bbf);
        /* 462bbf cmp word ptr [esp + 0x48], 0x0 */
        const uint32_t t345 = rd16z((gp(g, esp) + 0x48));
        const uint32_t t346 = 0x0u;
        /* 462bc5 je 0x462c19 */
        if ((uint16_t)t345 == (uint16_t)t346) {
        fl_z = (uint16_t)t345 == (uint16_t)t346; fl_s = ((int16_t)(uint16_t)(t345 - t346) < 0);
        goto L_462c19;
        }
        fl_z = (uint16_t)t345 == (uint16_t)t346; fl_s = ((int16_t)(uint16_t)(t345 - t346) < 0);
        goto L_462bc7;
        L_463644: COVX(0x463644);
        /* 463644 mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        /* 463647 jmp 0x46364f */
        goto L_46364f;
        L_462c29: COVX(0x462c29);
        /* 462c29 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 462c2d mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 462c2f test edx, 0x401000 */
        const uint32_t t347 = (edx & 0x401000u);
        /* 462c35 jne 0x463644 */
        if (t347 != 0) {
        fl_z = t347 == 0; fl_s = ((int32_t)t347 < 0);
        goto L_463644;
        }
        fl_z = t347 == 0; fl_s = ((int32_t)t347 < 0);
        goto L_462c3b;
        L_4628ab: COVX(0x4628ab);
        /* 4628ab call 0x8290a0 */
        VCALL(sub_8290a0, 0x8290a0u, 0x4628b0u, 1, 1);
        /* 4628b0 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 4628b4 fld dword ptr [esp + 0x14] */
        const double t348 = (double)ldf((gp(g, esp) + 0x14));
        /* 4628b8 fcomp dword ptr [0x8af004] */
        const unsigned t349 = cmpcc(t348, (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 4628be fnstsw ax */
        ax_sw = X86C_FNSTSW(t349, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4628c0 test ah, 0x44 */
        /* 4628c3 jnp 0x4629f9 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_4629f9;
        }
        goto L_4628c9;
        L_46270c: COVX(0x46270c);
        /* 46270c call 0x8290a0 */
        VCALL(sub_8290a0, 0x8290a0u, 0x462711u, 1, 1);
        /* 462711 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 462715 fld dword ptr [esp + 0x20] */
        const double t350 = (double)ldf((gp(g, esp) + 0x20));
        /* 462719 fcomp dword ptr [0x8af004] */
        const unsigned t351 = cmpcc(t350, (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 46271f fnstsw ax */
        ax_sw = X86C_FNSTSW(t351, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462721 test ah, 0x44 */
        /* 462724 jnp 0x46280a */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_46280a;
        }
        goto L_46272a;
        L_462632: COVX(0x462632);
        /* 462632 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 462636 fld dword ptr [esp + 0x10] */
        const double t352 = (double)ldf((gp(g, esp) + 0x10));
        /* 46263a fcomp qword ptr [0x905818] */
        const unsigned t353 = cmpcc(t352, ldd(g + (uint32_t)(0x905818u)));
        /* 462640 fnstsw ax */
        ax_sw = X86C_FNSTSW(t353, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462642 test ah, 0x5 */
        /* 462645 jnp 0x46265d */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_46265d;
        }
        goto L_462647;
        L_4625e7: COVX(0x4625e7);
        /* 4625e7 call 0x86bf10 */
        VCALL(sub_86bf10, 0x86bf10u, 0x4625ecu, 1, 1);
        /* 4625ec fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)x[0]);
        /* 4625f0 fld dword ptr [esp + 0x10] */
        const double t354 = (double)ldf((gp(g, esp) + 0x10));
        /* 4625f4 fmul qword ptr [0x904db8] */
        const double t355 = R(t354 * ldd(g + (uint32_t)(0x904db8u)));
        /* 4625fa call 0x8287c0 */
        { const double n0_ = t355; x[0] = n0_; }
        VCALL(sub_8287c0, 0x8287c0u, 0x4625ffu, 1, 0);
        /* 4625ff mov dword ptr [esp + 0x10], eax */
        wr32((gp(g, esp) + 0x10), eax);
        /* 462603 fild dword ptr [esp + 0x10] */
        const double t356 = (double)(int32_t)rd32((gp(g, esp) + 0x10));
        /* 462607 jmp 0x462632 */
        { const double n0_ = t356; x[0] = n0_; }
        goto L_462632;
        L_462bc7: COVX(0x462bc7);
        /* 462bc7 fld dword ptr [esp + 0xb8] */
        const double t357 = (double)ldf((gp(g, esp) + 0xb8));
        /* 462bce fmul dword ptr [esp + 0x78] */
        const double t358 = R(t357 * (double)ldf((gp(g, esp) + 0x78)));
        /* 462bd2 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t358);
        /* 462bd6 fld dword ptr [esp + 0xc] */
        const double t359 = (double)ldf((gp(g, esp) + 0xc));
        /* 462bda fld dword ptr [esp + 0xbc] */
        const double t360 = (double)ldf((gp(g, esp) + 0xbc));
        /* 462be1 fmul dword ptr [esp + 0x7c] */
        const double t361 = R(t360 * (double)ldf((gp(g, esp) + 0x7c)));
        /* 462be5 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t361);
        /* 462be9 fadd dword ptr [esp + 0xc] */
        const double t362 = R(t359 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462bed fld dword ptr [esp + 0xc0] */
        const double t363 = (double)ldf((gp(g, esp) + 0xc0));
        /* 462bf4 fmul dword ptr [esp + 0x80] */
        const double t364 = R(t363 * (double)ldf((gp(g, esp) + 0x80)));
        /* 462bfb fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t364);
        /* 462bff fadd dword ptr [esp + 0xc] */
        const double t365 = R(t362 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462c03 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t365);
        /* 462c07 fld dword ptr [esp + 0xc] */
        const double t366 = (double)ldf((gp(g, esp) + 0xc));
        /* 462c0b fcomp st(1) */
        const unsigned t367 = cmpcc(t366, x[0]);
        /* 462c0d fnstsw ax */
        ax_sw = X86C_FNSTSW(t367, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462c0f test ah, 0x41 */
        /* 462c12 jne 0x462c19 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_462c19;
        }
        goto L_462c14;
        L_46364f: COVX(0x46364f);
        /* 46364f fstp st(0) */
        goto L_463651;
        L_462c3b: COVX(0x462c3b);
        /* 462c3b cmp esi, 0x2c00 */
        const uint32_t t368 = esi;
        const uint32_t t369 = 0x2c00u;
        /* 462c41 mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        /* 462c44 jg 0x462d08 */
        if ((int32_t)t368 > (int32_t)t369) {
        fl_z = (uint32_t)t368 == (uint32_t)t369; fl_s = ((int32_t)(uint32_t)(t368 - t369) < 0);
        goto L_462d08;
        }
        fl_z = (uint32_t)t368 == (uint32_t)t369; fl_s = ((int32_t)(uint32_t)(t368 - t369) < 0);
        goto L_462c4a;
        L_4628c9: COVX(0x4628c9);
        /* 4628c9 lea esi, [esp + 0x90] */
        esi = (uint32_t)(esp + 0x90u);
        /* 4628d0 call 0x77f3a0 */
        VCALL(sub_77f3a0, 0x77f3a0u, 0x4628d5u, 0, 1);
        /* 4628d5 fstp st(0) */
        /* 4628d7 fld dword ptr [ebx + 0x6c] */
        const double t370 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 4628da mov ecx, dword ptr [esp + 0x68] */
        ecx = rd32((gp(g, esp) + 0x68));
        /* 4628de fadd dword ptr [ebx + 0x54] */
        const double t371 = R(t370 + (double)ldf((gp(g, ebx) + 0x54)));
        /* 4628e1 fsub dword ptr [ecx] */
        const double t372 = R(t371 - (double)ldf(gp(g, ecx)));
        /* 4628e3 fadd dword ptr [esp + 0x58] */
        const double t373 = R(t372 + (double)ldf((gp(g, esp) + 0x58)));
        /* 4628e7 fstp dword ptr [esp + 0x9c] */
        stf((gp(g, esp) + 0x9c), (float)t373);
        /* 4628ee fld dword ptr [ebx + 0x70] */
        const double t374 = (double)ldf((gp(g, ebx) + 0x70));
        /* 4628f1 fadd dword ptr [ebx + 0x58] */
        const double t375 = R(t374 + (double)ldf((gp(g, ebx) + 0x58)));
        /* 4628f4 fsub dword ptr [ebx + 0x8] */
        const double t376 = R(t375 - (double)ldf((gp(g, ebx) + 0x8)));
        /* 4628f7 fadd dword ptr [esp + 0x5c] */
        const double t377 = R(t376 + (double)ldf((gp(g, esp) + 0x5c)));
        /* 4628fb fstp dword ptr [esp + 0xa0] */
        stf((gp(g, esp) + 0xa0), (float)t377);
        /* 462902 fld dword ptr [ebx + 0x74] */
        const double t378 = (double)ldf((gp(g, ebx) + 0x74));
        /* 462905 fadd dword ptr [ebx + 0x5c] */
        const double t379 = R(t378 + (double)ldf((gp(g, ebx) + 0x5c)));
        /* 462908 fsub dword ptr [ebx + 0xc] */
        const double t380 = R(t379 - (double)ldf((gp(g, ebx) + 0xc)));
        /* 46290b fadd dword ptr [esp + 0x60] */
        const double t381 = R(t380 + (double)ldf((gp(g, esp) + 0x60)));
        /* 46290f fstp dword ptr [esp + 0xa4] */
        stf((gp(g, esp) + 0xa4), (float)t381);
        /* 462916 fld dword ptr [esp + 0x9c] */
        const double t382 = (double)ldf((gp(g, esp) + 0x9c));
        /* 46291d fmul st(0), st */
        const double t383 = R(t382 * t382);
        /* 46291f fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t383);
        /* 462923 fld dword ptr [esp + 0xa0] */
        const double t384 = (double)ldf((gp(g, esp) + 0xa0));
        /* 46292a fmul st(0), st */
        const double t385 = R(t384 * t384);
        /* 46292c fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t385);
        /* 462930 fld dword ptr [esp + 0xa4] */
        const double t386 = (double)ldf((gp(g, esp) + 0xa4));
        /* 462937 fmul st(0), st */
        const double t387 = R(t386 * t386);
        /* 462939 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t387);
        /* 46293d fld dword ptr [esp + 0x14] */
        const double t388 = (double)ldf((gp(g, esp) + 0x14));
        /* 462941 fadd dword ptr [esp + 0x20] */
        const double t389 = R(t388 + (double)ldf((gp(g, esp) + 0x20)));
        /* 462945 fadd dword ptr [esp + 0x10] */
        const double t390 = R(t389 + (double)ldf((gp(g, esp) + 0x10)));
        /* 462949 fldz  */
        /* 46294b fcom st(1) */
        const unsigned t391 = cmpcc(0.0, t390);
        /* 46294d fnstsw ax */
        ax_sw = X86C_FNSTSW(t391, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46294f test ah, 0x5 */
        /* 462952 jp 0x462958 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t390; x[0] = n0_; x[1] = n1_; }
        goto L_462958;
        }
        { const double n0_ = 0.0; const double n1_ = t390; x[0] = n0_; x[1] = n1_; }
        goto L_462954;
        L_46272a: COVX(0x46272a);
        /* 46272a lea esi, [esp + 0x84] */
        esi = (uint32_t)(esp + 0x84u);
        /* 462731 call 0x77f3a0 */
        VCALL(sub_77f3a0, 0x77f3a0u, 0x462736u, 0, 1);
        /* 462736 fstp st(0) */
        /* 462738 fld dword ptr [0x8af004] */
        const double t392 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 46273e mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 462741 fcom dword ptr [edx + 0x64] */
        const unsigned t393 = cmpcc(t392, (double)ldf((gp(g, edx) + 0x64)));
        /* 462744 fnstsw ax */
        ax_sw = X86C_FNSTSW(t393, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462746 test ah, 0x41 */
        /* 462749 jp 0x46274f */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = t392; x[0] = n0_; }
        goto L_46274f;
        }
        { const double n0_ = t392; x[0] = n0_; }
        goto L_46274b;
        L_46265d: COVX(0x46265d);
        /* 46265d mov dword ptr [esp + 0x1c], 0x0 */
        wr32((gp(g, esp) + 0x1c), 0x0u);
        goto L_462665;
        L_462647: COVX(0x462647);
        /* 462647 fld dword ptr [esp + 0x48] */
        const double t394 = (double)ldf((gp(g, esp) + 0x48));
        /* 46264b mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 46264e fld dword ptr [edx + 0x134] */
        const double t395 = (double)ldf((gp(g, edx) + 0x134));
        /* 462654 fcompp  */
        const unsigned t396 = cmpcc(t395, t394);
        /* 462656 fnstsw ax */
        ax_sw = X86C_FNSTSW(t396, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462658 test ah, 0x5 */
        /* 46265b jp 0x462665 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_462665;
        }
        goto L_46265d;
        L_463651: COVX(0x463651);
        /* 463651 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 463655 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 463657 mov edx, dword ptr [esp + 0x28] */
        edx = rd32((gp(g, esp) + 0x28));
        /* 46365b push ecx */
        const uint32_t t397 = ecx;
        esp -= 4; wr32(gp(g, esp), t397);
        /* 46365c push edx */
        const uint32_t t398 = edx;
        esp -= 4; wr32(gp(g, esp), t398);
        /* 46365d mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 463660 lea eax, [esp + 0x60] */
        eax = (uint32_t)(esp + 0x60u);
        /* 463664 push eax */
        const uint32_t t399 = eax;
        esp -= 4; wr32(gp(g, esp), t399);
        /* 463665 lea ecx, [esp + 0x58] */
        ecx = (uint32_t)(esp + 0x58u);
        /* 463669 push ecx */
        const uint32_t t400 = ecx;
        esp -= 4; wr32(gp(g, esp), t400);
        /* 46366a push ebx */
        const uint32_t t401 = ebx;
        esp -= 4; wr32(gp(g, esp), t401);
        /* 46366b push esi */
        const uint32_t t402 = esi;
        esp -= 4; wr32(gp(g, esp), t402);
        /* 46366c push edx */
        const uint32_t t403 = edx;
        esp -= 4; wr32(gp(g, esp), t403);
        goto L_46366d;
        L_462d08: COVX(0x462d08);
        /* 462d08 fld dword ptr [0x1de94a0] */
        const double t404 = (double)ldf(g + (uint32_t)(0x1de94a0u));
        /* 462d0e mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 462d12 fld dword ptr [0x1de94a4] */
        const double t405 = (double)ldf(g + (uint32_t)(0x1de94a4u));
        /* 462d18 fld dword ptr [0x1de94a8] */
        const double t406 = (double)ldf(g + (uint32_t)(0x1de94a8u));
        /* 462d1e jmp 0x462d24 */
        { const double n0_ = t406; const double n1_ = t405; const double n2_ = t404; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_462d24;
        L_462c4a: COVX(0x462c4a);
        /* 462c4a test ecx, 0x4000 */
        const uint32_t t407 = (ecx & 0x4000u);
        /* 462c50 jne 0x462c76 */
        if (t407 != 0) {
        fl_z = t407 == 0; fl_s = ((int32_t)t407 < 0);
        goto L_462c76;
        }
        fl_z = t407 == 0; fl_s = ((int32_t)t407 < 0);
        goto L_462c52;
        L_462958: COVX(0x462958);
        /* 462958 fstp st(1) */
        goto L_46295a;
        L_462954: COVX(0x462954);
        /* 462954 fstp st(0) */
        /* 462956 jmp 0x46295a */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_46295a;
        L_46274f: COVX(0x46274f);
        /* 46274f fld dword ptr [0xb087cc] */
        const double t408 = (double)ldf(g + (uint32_t)(0xb087ccu));
        { const double n0_ = t408; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_462755;
        L_46274b: COVX(0x46274b);
        /* 46274b fld1  */
        /* 46274d jmp 0x462755 */
        { const double n0_ = 1.0; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_462755;
        L_46366d: COVX(0x46366d);
        /* 46366d push edi */
        const uint32_t t409 = edi;
        esp -= 4; wr32(gp(g, esp), t409);
        /* 46366e lea ecx, [esp + 0xe4] */
        ecx = (uint32_t)(esp + 0xe4u);
        /* 463675 call 0x463ee0 */
        VCALL(sub_463ee0, 0x463ee0u, 0x46367au, 0, 0);
        /* 46367a mov dword ptr [esp + 0x48], eax */
        wr32((gp(g, esp) + 0x48), eax);
        /* 46367e add esp, 0x20 */
        const uint32_t t410 = (uint32_t)(esp + 0x20u);
        esp = t410;
        fl_z = t410 == 0; fl_s = ((int32_t)t410 < 0);
        goto L_463681;
        L_462d24: COVX(0x462d24);
        /* 462d24 mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 462d28 fld dword ptr [eax + 0x4] */
        const double t411 = (double)ldf((gp(g, eax) + 0x4));
        /* 462d2b fmul st, st(2) */
        const double t412 = R(t411 * x[1]);
        /* 462d2d fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t412);
        /* 462d31 fld dword ptr [esp + 0xc] */
        const double t413 = (double)ldf((gp(g, esp) + 0xc));
        /* 462d35 fld dword ptr [eax] */
        const double t414 = (double)ldf(gp(g, eax));
        /* 462d37 fmul st, st(4) */
        const double t415 = R(t414 * x[2]);
        /* 462d39 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t415);
        /* 462d3d fadd dword ptr [esp + 0xc] */
        const double t416 = R(t413 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462d41 fld dword ptr [eax + 0x8] */
        const double t417 = (double)ldf((gp(g, eax) + 0x8));
        /* 462d44 fmul st, st(2) */
        const double t418 = R(t417 * x[0]);
        /* 462d46 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t418);
        /* 462d4a fadd dword ptr [esp + 0xc] */
        const double t419 = R(t416 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462d4e fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t419);
        /* 462d52 fld dword ptr [esp + 0xc] */
        const double t420 = (double)ldf((gp(g, esp) + 0xc));
        /* 462d56 fld dword ptr [ecx + 0x4] */
        const double t421 = (double)ldf((gp(g, ecx) + 0x4));
        /* 462d59 fmul st, st(3) */
        const double t422 = R(t421 * x[1]);
        /* 462d5b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t422);
        /* 462d5f fld dword ptr [esp + 0xc] */
        const double t423 = (double)ldf((gp(g, esp) + 0xc));
        /* 462d63 fld dword ptr [ecx] */
        const double t424 = (double)ldf(gp(g, ecx));
        /* 462d65 fmul st, st(5) */
        const double t425 = R(t424 * x[2]);
        /* 462d67 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t425);
        /* 462d6b fadd dword ptr [esp + 0xc] */
        const double t426 = R(t423 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462d6f fld dword ptr [ecx + 0x8] */
        const double t427 = (double)ldf((gp(g, ecx) + 0x8));
        /* 462d72 fmul st, st(3) */
        const double t428 = R(t427 * x[0]);
        /* 462d74 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t428);
        /* 462d78 fadd dword ptr [esp + 0xc] */
        const double t429 = R(t426 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462d7c fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t429);
        /* 462d80 fld dword ptr [esp + 0xc] */
        const double t430 = (double)ldf((gp(g, esp) + 0xc));
        /* 462d84 fcompp  */
        const unsigned t431 = cmpcc(t430, t420);
        /* 462d86 fnstsw ax */
        ax_sw = X86C_FNSTSW(t431, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462d88 test ah, 0x5 */
        /* 462d8b jnp 0x462da9 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_462da9;
        }
        goto L_462d8d;
        L_462c76: COVX(0x462c76);
        /* 462c76 mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 462c7a fld dword ptr [ecx + 0x4] */
        const double t432 = (double)ldf((gp(g, ecx) + 0x4));
        /* 462c7d fld dword ptr [0x1de94a4] */
        const double t433 = (double)ldf(g + (uint32_t)(0x1de94a4u));
        /* 462c83 fld st(0) */
        /* 462c85 fmulp st(2), st */
        const double t434 = R(t432 * t433);
        /* 462c87 fxch st(1) */
        /* 462c89 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t434);
        /* 462c8d fld dword ptr [esp + 0xc] */
        const double t435 = (double)ldf((gp(g, esp) + 0xc));
        /* 462c91 fld dword ptr [ecx] */
        const double t436 = (double)ldf(gp(g, ecx));
        /* 462c93 fld dword ptr [0x1de94a0] */
        const double t437 = (double)ldf(g + (uint32_t)(0x1de94a0u));
        /* 462c99 fld st(0) */
        /* 462c9b fmulp st(2), st */
        const double t438 = R(t436 * t437);
        /* 462c9d fxch st(1) */
        /* 462c9f fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t438);
        /* 462ca3 fld dword ptr [esp + 0xc] */
        const double t439 = (double)ldf((gp(g, esp) + 0xc));
        /* 462ca7 faddp st(2), st */
        const double t440 = R(t435 + t439);
        /* 462ca9 fld dword ptr [ecx + 0x8] */
        const double t441 = (double)ldf((gp(g, ecx) + 0x8));
        /* 462cac fld dword ptr [0x1de94a8] */
        const double t442 = (double)ldf(g + (uint32_t)(0x1de94a8u));
        /* 462cb2 fld st(0) */
        /* 462cb4 fmulp st(2), st */
        const double t443 = R(t441 * t442);
        /* 462cb6 fxch st(1) */
        /* 462cb8 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t443);
        /* 462cbc fld dword ptr [esp + 0xc] */
        const double t444 = (double)ldf((gp(g, esp) + 0xc));
        /* 462cc0 faddp st(3), st */
        const double t445 = R(t440 + t444);
        /* 462cc2 fxch st(2) */
        /* 462cc4 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t445);
        /* 462cc8 fld dword ptr [esp + 0xc] */
        const double t446 = (double)ldf((gp(g, esp) + 0xc));
        /* 462ccc fcomp st(4) */
        const unsigned t447 = cmpcc(t446, x[0]);
        /* 462cce fnstsw ax */
        ax_sw = X86C_FNSTSW(t447, 4u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462cd0 test ah, 0x1 */
        /* 462cd3 jne 0x462cdb */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = t437; const double n1_ = t442; const double n2_ = t433; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_462cdb;
        }
        { const double n0_ = t437; const double n1_ = t442; const double n2_ = t433; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_462cd5;
        L_462c52: COVX(0x462c52);
        /* 462c52 movsx eax, byte ptr [esi] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(esi)];
        /* 462c55 fcom dword ptr [8*eax + 0x1defba4] */
        const unsigned t448 = cmpcc(x[0], (double)ldf(g + (uint32_t)(8*eax + 0x1defba4u)));
        /* 462c5c fnstsw ax */
        ax_sw = X86C_FNSTSW(t448, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462c5e test ah, 0x44 */
        /* 462c61 jnp 0x462c76 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_462c76;
        }
        goto L_462c63;
        L_46295a: COVX(0x46295a);
        /* 46295a call 0x8290a0 */
        VCALL(sub_8290a0, 0x8290a0u, 0x46295fu, 1, 1);
        /* 46295f fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)x[0]);
        /* 462963 fld dword ptr [esp + 0x14] */
        const double t449 = (double)ldf((gp(g, esp) + 0x14));
        /* 462967 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t449);
        /* 46296b fld dword ptr [0x8af004] */
        const double t450 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462971 fld dword ptr [esp + 0x14] */
        const double t451 = (double)ldf((gp(g, esp) + 0x14));
        /* 462975 fucom st(1) */
        const unsigned t452 = cmpcc(t451, t450);
        /* 462977 fnstsw ax */
        ax_sw = X86C_FNSTSW(t452, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462979 fstp st(1) */
        /* 46297b test ah, 0x44 */
        /* 46297e jnp 0x4629f7 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t451; x[0] = n0_; }
        goto L_4629f7;
        }
        { const double n0_ = t451; x[0] = n0_; }
        goto L_462980;
        L_462755: COVX(0x462755);
        /* 462755 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 462758 fstp dword ptr [esp + 0xa8] */
        stf((gp(g, esp) + 0xa8), (float)x[0]);
        /* 46275f lea esi, [esp + 0xa8] */
        esi = (uint32_t)(esp + 0xa8u);
        /* 462766 fst dword ptr [esp + 0xac] */
        stf((gp(g, esp) + 0xac), (float)x[1]);
        /* 46276d fstp dword ptr [esp + 0xb0] */
        stf((gp(g, esp) + 0xb0), (float)x[1]);
        /* 462774 call 0x468e70 */
        VCALL(sub_468e70, 0x468e70u, 0x462779u, 0, 0);
        /* 462779 cmp dword ptr [0x1a5a244], 0x0 */
        const uint32_t t453 = rd32(g + (uint32_t)(0x1a5a244u));
        const uint32_t t454 = 0x0u;
        /* 462780 je 0x4627a0 */
        if (t453 == t454) {
        fl_z = (uint32_t)t453 == (uint32_t)t454; fl_s = ((int32_t)(uint32_t)(t453 - t454) < 0);
        goto L_4627a0;
        }
        fl_z = (uint32_t)t453 == (uint32_t)t454; fl_s = ((int32_t)(uint32_t)(t453 - t454) < 0);
        goto L_462782;
        L_463681: COVX(0x463681);
        /* 463681 mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        goto L_463685;
        L_462da9: COVX(0x462da9);
        /* 462da9 test byte ptr [esp + 0x70], 0x3 */
        const uint32_t t455 = ((uint32_t)g[(uint32_t)(esp + 0x70u)] & 0x3u);
        /* 462dae je 0x462dba */
        if (t455 == 0) {
        fl_z = t455 == 0; fl_s = ((int8_t)t455 < 0);
        goto L_462dba;
        }
        fl_z = t455 == 0; fl_s = ((int8_t)t455 < 0);
        goto L_462db0;
        L_462d8d: COVX(0x462d8d);
        /* 462d8d test edx, 0x100 */
        const uint32_t t456 = (edx & 0x100u);
        /* 462d93 je 0x463649 */
        if (t456 == 0) {
        fl_z = t456 == 0; fl_s = ((int32_t)t456 < 0);
        goto L_463649;
        }
        fl_z = t456 == 0; fl_s = ((int32_t)t456 < 0);
        goto L_462d99;
        L_462cdb: COVX(0x462cdb);
        /* 462cdb fxch st(2) */
        /* 462cdd fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_462cdf;
        L_462cd5: COVX(0x462cd5);
        /* 462cd5 test byte ptr [esi + 0x1c], 0x3 */
        const uint32_t t457 = ((uint32_t)g[(uint32_t)(esi + 0x1cu)] & 0x3u);
        /* 462cd9 je 0x462d20 */
        if (t457 == 0) {
        fl_z = t457 == 0; fl_s = ((int8_t)t457 < 0);
        goto L_462d20;
        }
        fl_z = t457 == 0; fl_s = ((int8_t)t457 < 0);
        goto L_462cdb;
        L_462c63: COVX(0x462c63);
        /* 462c63 test ecx, 0x2000 */
        const uint32_t t458 = (ecx & 0x2000u);
        /* 462c69 jne 0x462cf0 */
        if (t458 != 0) {
        fl_z = t458 == 0; fl_s = ((int32_t)t458 < 0);
        goto L_462cf0;
        }
        fl_z = t458 == 0; fl_s = ((int32_t)t458 < 0);
        goto L_462c6f;
        L_4629f7: COVX(0x4629f7);
        /* 4629f7 fstp st(0) */
        goto L_4629f9;
        L_462980: COVX(0x462980);
        /* 462980 fld1  */
        /* 462982 fcompp  */
        const unsigned t459 = cmpcc(1.0, x[0]);
        /* 462984 fnstsw ax */
        ax_sw = X86C_FNSTSW(t459, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462986 test ah, 0x5 */
        /* 462989 jp 0x4629f9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4629f9;
        }
        goto L_46298b;
        L_4627a0: COVX(0x4627a0);
        /* 4627a0 lea esi, [esp + 0xa8] */
        esi = (uint32_t)(esp + 0xa8u);
        /* 4627a7 call 0x77f3a0 */
        VCALL(sub_77f3a0, 0x77f3a0u, 0x4627acu, 0, 1);
        /* 4627ac fstp st(0) */
        /* 4627ae fld dword ptr [esp + 0xac] */
        const double t460 = (double)ldf((gp(g, esp) + 0xac));
        /* 4627b5 fmul dword ptr [esp + 0x88] */
        const double t461 = R(t460 * (double)ldf((gp(g, esp) + 0x88)));
        /* 4627bc fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t461);
        /* 4627c0 fld dword ptr [esp + 0x20] */
        const double t462 = (double)ldf((gp(g, esp) + 0x20));
        /* 4627c4 fld dword ptr [esp + 0xa8] */
        const double t463 = (double)ldf((gp(g, esp) + 0xa8));
        /* 4627cb fmul dword ptr [esp + 0x84] */
        const double t464 = R(t463 * (double)ldf((gp(g, esp) + 0x84)));
        /* 4627d2 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t464);
        /* 4627d6 fadd dword ptr [esp + 0x20] */
        const double t465 = R(t462 + (double)ldf((gp(g, esp) + 0x20)));
        /* 4627da fld dword ptr [esp + 0xb0] */
        const double t466 = (double)ldf((gp(g, esp) + 0xb0));
        /* 4627e1 fmul dword ptr [esp + 0x8c] */
        const double t467 = R(t466 * (double)ldf((gp(g, esp) + 0x8c)));
        /* 4627e8 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t467);
        /* 4627ec fadd dword ptr [esp + 0x20] */
        const double t468 = R(t465 + (double)ldf((gp(g, esp) + 0x20)));
        /* 4627f0 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t468);
        /* 4627f4 fld dword ptr [esp + 0x20] */
        const double t469 = (double)ldf((gp(g, esp) + 0x20));
        /* 4627f8 fcomp qword ptr [0x9064f0] */
        const unsigned t470 = cmpcc(t469, ldd(g + (uint32_t)(0x9064f0u)));
        /* 4627fe fnstsw ax */
        ax_sw = X86C_FNSTSW(t470, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462800 test ah, 0x5 */
        /* 462803 jp 0x46280a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_46280a;
        }
        goto L_462805;
        L_462782: COVX(0x462782);
        /* 462782 fld dword ptr [esp + 0xac] */
        const double t471 = (double)ldf((gp(g, esp) + 0xac));
        /* 462789 fabs  */
        const double t472 = __builtin_fabs(t471);
        /* 46278b fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t472);
        /* 46278f fld dword ptr [esp + 0x20] */
        const double t473 = (double)ldf((gp(g, esp) + 0x20));
        /* 462793 fcomp dword ptr [0x1283704] */
        const unsigned t474 = cmpcc(t473, (double)ldf(g + (uint32_t)(0x1283704u)));
        /* 462799 fnstsw ax */
        ax_sw = X86C_FNSTSW(t474, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46279b test ah, 0x44 */
        /* 46279e jnp 0x46280a */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        goto L_46280a;
        }
        goto L_4627a0;
        L_462dba: COVX(0x462dba);
        /* 462dba mov dl, byte ptr [esp + 0x1c] */
        edx = (edx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0x1cu)]) & 0xFFu) << 0);
        /* 462dbe test dl, 0x8 */
        const uint32_t t475 = (((edx >> 0) & 0xFFu) & 0x8u);
        /* 462dc1 je 0x463649 */
        if (t475 == 0) {
        fl_z = t475 == 0; fl_s = ((int8_t)t475 < 0);
        goto L_463649;
        }
        fl_z = t475 == 0; fl_s = ((int8_t)t475 < 0);
        goto L_462dc7;
        L_462db0: COVX(0x462db0);
        /* 462db0 test byte ptr [esi + 0x1c], 0x3 */
        const uint32_t t476 = ((uint32_t)g[(uint32_t)(esi + 0x1cu)] & 0x3u);
        /* 462db4 je 0x463649 */
        if (t476 == 0) {
        fl_z = t476 == 0; fl_s = ((int8_t)t476 < 0);
        goto L_463649;
        }
        fl_z = t476 == 0; fl_s = ((int8_t)t476 < 0);
        goto L_462dba;
        L_463649: COVX(0x463649);
        /* 463649 fstp st(3) */
        /* 46364b fstp st(2) */
        /* 46364d fstp st(1) */
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_46364f;
        L_462d99: COVX(0x462d99);
        /* 462d99 mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 462d9d and edx, 0x5 */
        const uint32_t t477 = (uint32_t)(edx & 0x5u);
        edx = t477;
        /* 462da0 cmp dl, 0x5 */
        const uint32_t t478 = ((edx >> 0) & 0xFFu);
        const uint32_t t479 = 0x5u;
        /* 462da3 jne 0x463649 */
        if ((uint8_t)t478 != (uint8_t)t479) {
        fl_z = (uint8_t)t478 == (uint8_t)t479; fl_s = ((int8_t)(uint8_t)(t478 - t479) < 0);
        goto L_463649;
        }
        fl_z = (uint8_t)t478 == (uint8_t)t479; fl_s = ((int8_t)(uint8_t)(t478 - t479) < 0);
        goto L_462da9;
        L_462cdf: COVX(0x462cdf);
        /* 462cdf mov eax, dword ptr [esp + 0x1c] */
        eax = rd32((gp(g, esp) + 0x1c));
        /* 462ce3 and eax, 0x5 */
        const uint32_t t480 = (uint32_t)(eax & 0x5u);
        eax = t480;
        /* 462ce6 cmp al, 0x5 */
        const uint32_t t481 = ((eax >> 0) & 0xFFu);
        const uint32_t t482 = 0x5u;
        /* 462ce8 je 0x462da9 */
        if ((uint8_t)t481 == (uint8_t)t482) {
        fl_z = (uint8_t)t481 == (uint8_t)t482; fl_s = ((int8_t)(uint8_t)(t481 - t482) < 0);
        goto L_462da9;
        }
        fl_z = (uint8_t)t481 == (uint8_t)t482; fl_s = ((int8_t)(uint8_t)(t481 - t482) < 0);
        goto L_462cee;
        L_462d20: COVX(0x462d20);
        /* 462d20 fxch st(2) */
        /* 462d22 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_462d24;
        L_462cf0: COVX(0x462cf0);
        /* 462cf0 fld dword ptr [0x1de94a0] */
        const double t483 = (double)ldf(g + (uint32_t)(0x1de94a0u));
        /* 462cf6 mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 462cfa fld dword ptr [0x1de94a4] */
        const double t484 = (double)ldf(g + (uint32_t)(0x1de94a4u));
        /* 462d00 fld dword ptr [0x1de94a8] */
        const double t485 = (double)ldf(g + (uint32_t)(0x1de94a8u));
        /* 462d06 jmp 0x462cdf */
        { const double n0_ = t485; const double n1_ = t484; const double n2_ = t483; const double n3_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_462cdf;
        L_462c6f: COVX(0x462c6f);
        /* 462c6f cmp word ptr [esi + 0x14], 0x0 */
        const uint32_t t486 = rd16z((gp(g, esi) + 0x14));
        const uint32_t t487 = 0x0u;
        /* 462c74 je 0x462cf0 */
        if ((uint16_t)t486 == (uint16_t)t487) {
        fl_z = (uint16_t)t486 == (uint16_t)t487; fl_s = ((int16_t)(uint16_t)(t486 - t487) < 0);
        goto L_462cf0;
        }
        fl_z = (uint16_t)t486 == (uint16_t)t487; fl_s = ((int16_t)(uint16_t)(t486 - t487) < 0);
        goto L_462c76;
        L_46298b: COVX(0x46298b);
        /* 46298b lea esi, [esp + 0x9c] */
        esi = (uint32_t)(esp + 0x9cu);
        /* 462992 call 0x77f3a0 */
        VCALL(sub_77f3a0, 0x77f3a0u, 0x462997u, 0, 1);
        /* 462997 fstp st(0) */
        /* 462999 fld dword ptr [esp + 0xa0] */
        const double t488 = (double)ldf((gp(g, esp) + 0xa0));
        /* 4629a0 fmul dword ptr [esp + 0x94] */
        const double t489 = R(t488 * (double)ldf((gp(g, esp) + 0x94)));
        /* 4629a7 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t489);
        /* 4629ab fld dword ptr [esp + 0x14] */
        const double t490 = (double)ldf((gp(g, esp) + 0x14));
        /* 4629af fld dword ptr [esp + 0x90] */
        const double t491 = (double)ldf((gp(g, esp) + 0x90));
        /* 4629b6 fmul dword ptr [esp + 0x9c] */
        const double t492 = R(t491 * (double)ldf((gp(g, esp) + 0x9c)));
        /* 4629bd fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t492);
        /* 4629c1 fadd dword ptr [esp + 0x14] */
        const double t493 = R(t490 + (double)ldf((gp(g, esp) + 0x14)));
        /* 4629c5 fld dword ptr [esp + 0xa4] */
        const double t494 = (double)ldf((gp(g, esp) + 0xa4));
        /* 4629cc fmul dword ptr [esp + 0x98] */
        const double t495 = R(t494 * (double)ldf((gp(g, esp) + 0x98)));
        /* 4629d3 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t495);
        /* 4629d7 fadd dword ptr [esp + 0x14] */
        const double t496 = R(t493 + (double)ldf((gp(g, esp) + 0x14)));
        /* 4629db fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t496);
        /* 4629df fld dword ptr [esp + 0x14] */
        const double t497 = (double)ldf((gp(g, esp) + 0x14));
        /* 4629e3 fcomp dword ptr [0x8af004] */
        const unsigned t498 = cmpcc(t497, (double)ldf(g + (uint32_t)(0x8af004u)));
        /* 4629e9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t498, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4629eb test ah, 0x5 */
        /* 4629ee jp 0x4629f9 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4629f9;
        }
        goto L_4629f0;
        L_462805: COVX(0x462805);
        /* 462805 and dword ptr [esp + 0x1c], -0x5 */
        const uint32_t t499 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) & 0xfffffffbu);
        wr32((gp(g, esp) + 0x1c), t499);
        fl_z = t499 == 0; fl_s = ((int32_t)t499 < 0);
        goto L_46280a;
        L_462dc7: COVX(0x462dc7);
        /* 462dc7 fld dword ptr [ecx + 0x4] */
        const double t500 = (double)ldf((gp(g, ecx) + 0x4));
        /* 462dca fmulp st(2), st */
        const double t501 = R(x[1] * t500);
        /* 462dcc fxch st(1) */
        /* 462dce fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t501);
        /* 462dd2 fld dword ptr [esp + 0xc] */
        const double t502 = (double)ldf((gp(g, esp) + 0xc));
        /* 462dd6 fld dword ptr [ecx] */
        const double t503 = (double)ldf(gp(g, ecx));
        /* 462dd8 fmulp st(3), st */
        const double t504 = R(x[2] * t503);
        /* 462dda fxch st(2) */
        /* 462ddc fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t504);
        /* 462de0 fld dword ptr [esp + 0xc] */
        const double t505 = (double)ldf((gp(g, esp) + 0xc));
        /* 462de4 faddp st(2), st */
        const double t506 = R(t502 + t505);
        /* 462de6 fmul dword ptr [ecx + 0x8] */
        const double t507 = R(x[0] * (double)ldf((gp(g, ecx) + 0x8)));
        /* 462de9 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t507);
        /* 462ded fadd dword ptr [esp + 0xc] */
        const double t508 = R(t506 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462df1 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t508);
        /* 462df5 fcomp dword ptr [esp + 0xc] */
        const unsigned t509 = cmpcc(x[3], (double)ldf((gp(g, esp) + 0xc)));
        /* 462df9 fnstsw ax */
        ax_sw = X86C_FNSTSW(t509, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462dfb test ah, 0x5 */
        /* 462dfe jp 0x462e0a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_462e0a;
        }
        goto L_462e00;
        L_462cee: COVX(0x462cee);
        /* 462cee jmp 0x462d24 */
        goto L_462d24;
        L_4629f0: COVX(0x4629f0);
        /* 4629f0 and dword ptr [esp + 0x1c], -0x9 */
        const uint32_t t510 = (uint32_t)(rd32((gp(g, esp) + 0x1c)) & 0xfffffff7u);
        wr32((gp(g, esp) + 0x1c), t510);
        /* 4629f5 jmp 0x4629f9 */
        fl_z = t510 == 0; fl_s = ((int32_t)t510 < 0);
        goto L_4629f9;
        L_462e0a: COVX(0x462e0a);
        /* 462e0a test dl, 0x2 */
        const uint32_t t511 = (((edx >> 0) & 0xFFu) & 0x2u);
        /* 462e0d jne 0x462e29 */
        if (t511 != 0) {
        fl_z = t511 == 0; fl_s = ((int8_t)t511 < 0);
        goto L_462e29;
        }
        fl_z = t511 == 0; fl_s = ((int8_t)t511 < 0);
        goto L_462e0f;
        L_462e00: COVX(0x462e00);
        /* 462e00 test byte ptr [esi + 0x1c], 0x3 */
        const uint32_t t512 = ((uint32_t)g[(uint32_t)(esi + 0x1cu)] & 0x3u);
        /* 462e04 je 0x463651 */
        if (t512 == 0) {
        fl_z = t512 == 0; fl_s = ((int8_t)t512 < 0);
        goto L_463651;
        }
        fl_z = t512 == 0; fl_s = ((int8_t)t512 < 0);
        goto L_462e0a;
        L_462e29: COVX(0x462e29);
        /* 462e29 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 462e2c call 0x77fc30 */
        VCALL(sub_77fc30, 0x77fc30u, 0x462e31u, 0, 1);
        /* 462e31 fld dword ptr [esi + 0xe8] */
        const double t513 = (double)ldf((gp(g, esi) + 0xe8));
        /* 462e37 fcompp  */
        const unsigned t514 = cmpcc(t513, x[0]);
        /* 462e39 fnstsw ax */
        ax_sw = X86C_FNSTSW(t514, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462e3b test ah, 0x41 */
        /* 462e3e jp 0x462e56 */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        goto L_462e56;
        }
        goto L_462e40;
        L_462e0f: COVX(0x462e0f);
        /* 462e0f mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 462e13 push eax */
        const uint32_t t515 = eax;
        esp -= 4; wr32(gp(g, esp), t515);
        /* 462e14 movsx eax, byte ptr [esi] */
        eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(esi)];
        /* 462e17 push ebx */
        const uint32_t t516 = ebx;
        esp -= 4; wr32(gp(g, esp), t516);
        /* 462e18 push edi */
        const uint32_t t517 = edi;
        esp -= 4; wr32(gp(g, esp), t517);
        /* 462e19 call 0x463870 */
        VCALL(sub_463870, 0x463870u, 0x462e1eu, 0, 0);
        /* 462e1e add esp, 0xc */
        const uint32_t t518 = (uint32_t)(esp + 0xcu);
        esp = t518;
        /* 462e21 test eax, eax */
        const uint32_t t519 = (eax & eax);
        /* 462e23 je 0x463651 */
        if (t519 == 0) {
        fl_z = t519 == 0; fl_s = ((int32_t)t519 < 0);
        goto L_463651;
        }
        fl_z = t519 == 0; fl_s = ((int32_t)t519 < 0);
        goto L_462e29;
        L_462e56: COVX(0x462e56);
        /* 462e56 fld dword ptr [0x8af004] */
        const double t520 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462e5c mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 462e5f fcom dword ptr [ecx + 0x68] */
        const unsigned t521 = cmpcc(t520, (double)ldf((gp(g, ecx) + 0x68)));
        /* 462e62 fnstsw ax */
        ax_sw = X86C_FNSTSW(t521, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462e64 test ah, 0x1 */
        /* 462e67 je 0x462f56 */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        { const double n0_ = t520; x[0] = n0_; }
        goto L_462f56;
        }
        { const double n0_ = t520; x[0] = n0_; }
        goto L_462e6d;
        L_462e40: COVX(0x462e40);
        /* 462e40 cmp byte ptr [edi], 0x6 */
        const uint32_t t522 = (uint32_t)g[(uint32_t)(edi)];
        const uint32_t t523 = 0x6u;
        /* 462e43 je 0x462ead */
        if ((uint8_t)t522 == (uint8_t)t523) {
        fl_z = (uint8_t)t522 == (uint8_t)t523; fl_s = ((int8_t)(uint8_t)(t522 - t523) < 0);
        goto L_462ead;
        }
        fl_z = (uint8_t)t522 == (uint8_t)t523; fl_s = ((int8_t)(uint8_t)(t522 - t523) < 0);
        goto L_462e45;
        L_462f56: COVX(0x462f56);
        /* 462f56 fstp st(0) */
        goto L_462f58;
        L_462e6d: COVX(0x462e6d);
        /* 462e6d fcomp dword ptr [ecx + 0x68] */
        const unsigned t524 = cmpcc(x[0], (double)ldf((gp(g, ecx) + 0x68)));
        /* 462e70 fnstsw ax */
        ax_sw = X86C_FNSTSW(t524, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462e72 test ah, 0x5 */
        /* 462e75 jp 0x462e81 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_462e81;
        }
        goto L_462e77;
        L_462ead: COVX(0x462ead);
        /* 462ead mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 462eb1 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 462eb3 mov dword ptr [esp + 0x48], eax */
        wr32((gp(g, esp) + 0x48), eax);
        /* 462eb7 test eax, 0x100 */
        const uint32_t t525 = (eax & 0x100u);
        /* 462ebc je 0x462e56 */
        if (t525 == 0) {
        fl_z = t525 == 0; fl_s = ((int32_t)t525 < 0);
        goto L_462e56;
        }
        fl_z = t525 == 0; fl_s = ((int32_t)t525 < 0);
        goto L_462ebe;
        L_462e45: COVX(0x462e45);
        /* 462e45 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 462e49 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 462e4b mov dword ptr [esp + 0x48], eax */
        wr32((gp(g, esp) + 0x48), eax);
        /* 462e4f test eax, 0x100 */
        const uint32_t t526 = (eax & 0x100u);
        /* 462e54 je 0x462ebe */
        if (t526 == 0) {
        fl_z = t526 == 0; fl_s = ((int32_t)t526 < 0);
        goto L_462ebe;
        }
        fl_z = t526 == 0; fl_s = ((int32_t)t526 < 0);
        goto L_462e56;
        L_462f58: COVX(0x462f58);
        /* 462f58 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 462f5c mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 462f5e mov ecx, dword ptr [eax + 0x4] */
        ecx = rd32((gp(g, eax) + 0x4));
        /* 462f61 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 462f64 mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        /* 462f67 push edx */
        const uint32_t t527 = edx;
        esp -= 4; wr32(gp(g, esp), t527);
        /* 462f68 push ebx */
        const uint32_t t528 = ebx;
        esp -= 4; wr32(gp(g, esp), t528);
        /* 462f69 push eax */
        const uint32_t t529 = eax;
        esp -= 4; wr32(gp(g, esp), t529);
        /* 462f6a push esi */
        const uint32_t t530 = esi;
        esp -= 4; wr32(gp(g, esp), t530);
        /* 462f6b push edi */
        const uint32_t t531 = edi;
        esp -= 4; wr32(gp(g, esp), t531);
        /* 462f6c mov dword ptr [esp + 0xc8], 0x1 */
        wr32((gp(g, esp) + 0xc8), 0x1u);
        /* 462f77 mov dword ptr [esp + 0x88], ecx */
        wr32((gp(g, esp) + 0x88), ecx);
        /* 462f7e call 0x465db0 */
        VCALL(sub_465db0, 0x465db0u, 0x462f83u, 0, 0);
        /* 462f83 add esp, 0x14 */
        const uint32_t t532 = (uint32_t)(esp + 0x14u);
        esp = t532;
        /* 462f86 test eax, eax */
        const uint32_t t533 = (eax & eax);
        /* 462f88 je 0x462fa0 */
        if (t533 == 0) {
        fl_z = t533 == 0; fl_s = ((int32_t)t533 < 0);
        goto L_462fa0;
        }
        fl_z = t533 == 0; fl_s = ((int32_t)t533 < 0);
        goto L_462f8a;
        L_462e81: COVX(0x462e81);
        /* 462e81 test byte ptr [esp + 0x1c], 0x10 */
        const uint32_t t534 = ((uint32_t)g[(uint32_t)(esp + 0x1cu)] & 0x10u);
        /* 462e86 jne 0x462f58 */
        if (t534 != 0) {
        fl_z = t534 == 0; fl_s = ((int8_t)t534 < 0);
        goto L_462f58;
        }
        fl_z = t534 == 0; fl_s = ((int8_t)t534 < 0);
        goto L_462e8c;
        L_462e77: COVX(0x462e77);
        /* 462e77 test byte ptr [ecx + 0x1c], 0x3 */
        const uint32_t t535 = ((uint32_t)g[(uint32_t)(ecx + 0x1cu)] & 0x3u);
        /* 462e7b je 0x462f58 */
        if (t535 == 0) {
        fl_z = t535 == 0; fl_s = ((int8_t)t535 < 0);
        goto L_462f58;
        }
        fl_z = t535 == 0; fl_s = ((int8_t)t535 < 0);
        goto L_462e81;
        L_462ebe: COVX(0x462ebe);
        /* 462ebe mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 462ec1 mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 462ec3 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 462ec6 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 462ec9 lea esi, [esp + 0x38] */
        esi = (uint32_t)(esp + 0x38u);
        /* 462ecd mov dword ptr [esp + 0x38], ecx */
        wr32((gp(g, esp) + 0x38), ecx);
        /* 462ed1 mov dword ptr [esp + 0x3c], edx */
        wr32((gp(g, esp) + 0x3c), edx);
        /* 462ed5 mov dword ptr [esp + 0x40], eax */
        wr32((gp(g, esp) + 0x40), eax);
        /* 462ed9 call 0x77f3a0 */
        VCALL(sub_77f3a0, 0x77f3a0u, 0x462edeu, 0, 1);
        /* 462ede fstp st(0) */
        /* 462ee0 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 462ee4 fld dword ptr [eax + 0x4] */
        const double t536 = (double)ldf((gp(g, eax) + 0x4));
        /* 462ee7 fmul dword ptr [esp + 0x3c] */
        const double t537 = R(t536 * (double)ldf((gp(g, esp) + 0x3c)));
        /* 462eeb fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t537);
        /* 462eef fld dword ptr [esp + 0xc] */
        const double t538 = (double)ldf((gp(g, esp) + 0xc));
        /* 462ef3 fld dword ptr [esp + 0x38] */
        const double t539 = (double)ldf((gp(g, esp) + 0x38));
        /* 462ef7 fmul dword ptr [eax] */
        const double t540 = R(t539 * (double)ldf(gp(g, eax)));
        /* 462ef9 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t540);
        /* 462efd fadd dword ptr [esp + 0xc] */
        const double t541 = R(t538 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462f01 fld dword ptr [eax + 0x8] */
        const double t542 = (double)ldf((gp(g, eax) + 0x8));
        /* 462f04 fmul dword ptr [esp + 0x40] */
        const double t543 = R(t542 * (double)ldf((gp(g, esp) + 0x40)));
        /* 462f08 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t543);
        /* 462f0c fadd dword ptr [esp + 0xc] */
        const double t544 = R(t541 + (double)ldf((gp(g, esp) + 0xc)));
        /* 462f10 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t544);
        /* 462f14 fld dword ptr [esp + 0xc] */
        const double t545 = (double)ldf((gp(g, esp) + 0xc));
        /* 462f18 fcomp dword ptr [0x9064e8] */
        const unsigned t546 = cmpcc(t545, (double)ldf(g + (uint32_t)(0x9064e8u)));
        /* 462f1e fnstsw ax */
        ax_sw = X86C_FNSTSW(t546, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462f20 test ah, 0x41 */
        /* 462f23 jne 0x462e56 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_462e56;
        }
        goto L_462f29;
        L_462fa0: COVX(0x462fa0);
        /* 462fa0 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 462fa4 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 462fa6 test edx, 0x100 */
        const uint32_t t547 = (edx & 0x100u);
        /* 462fac je 0x462fbb */
        if (t547 == 0) {
        fl_z = t547 == 0; fl_s = ((int32_t)t547 < 0);
        goto L_462fbb;
        }
        fl_z = t547 == 0; fl_s = ((int32_t)t547 < 0);
        goto L_462fae;
        L_462f8a: COVX(0x462f8a);
        /* 462f8a cmp dword ptr [esp + 0x28], 0x0 */
        const uint32_t t548 = rd32((gp(g, esp) + 0x28));
        const uint32_t t549 = 0x0u;
        /* 462f8f jne 0x462f97 */
        if (t548 != t549) {
        fl_z = (uint32_t)t548 == (uint32_t)t549; fl_s = ((int32_t)(uint32_t)(t548 - t549) < 0);
        goto L_462f97;
        }
        fl_z = (uint32_t)t548 == (uint32_t)t549; fl_s = ((int32_t)(uint32_t)(t548 - t549) < 0);
        goto L_462f91;
        L_462e8c: COVX(0x462e8c);
        /* 462e8c mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 462e90 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 462e92 mov edx, dword ptr [esp + 0x28] */
        edx = rd32((gp(g, esp) + 0x28));
        /* 462e96 push eax */
        const uint32_t t550 = eax;
        esp -= 4; wr32(gp(g, esp), t550);
        /* 462e97 push edx */
        const uint32_t t551 = edx;
        esp -= 4; wr32(gp(g, esp), t551);
        /* 462e98 lea eax, [esp + 0x60] */
        eax = (uint32_t)(esp + 0x60u);
        /* 462e9c push eax */
        const uint32_t t552 = eax;
        esp -= 4; wr32(gp(g, esp), t552);
        /* 462e9d mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 462ea0 lea edx, [esp + 0x58] */
        edx = (uint32_t)(esp + 0x58u);
        /* 462ea4 push edx */
        const uint32_t t553 = edx;
        esp -= 4; wr32(gp(g, esp), t553);
        /* 462ea5 push ebx */
        const uint32_t t554 = ebx;
        esp -= 4; wr32(gp(g, esp), t554);
        /* 462ea6 push ecx */
        const uint32_t t555 = ecx;
        esp -= 4; wr32(gp(g, esp), t555);
        /* 462ea7 push eax */
        const uint32_t t556 = eax;
        esp -= 4; wr32(gp(g, esp), t556);
        /* 462ea8 jmp 0x46366d */
        goto L_46366d;
        L_462f29: COVX(0x462f29);
        /* 462f29 test byte ptr [esp + 0x1c], 0x10 */
        const uint32_t t557 = ((uint32_t)g[(uint32_t)(esp + 0x1cu)] & 0x10u);
        /* 462f2e jne 0x462e56 */
        if (t557 != 0) {
        fl_z = t557 == 0; fl_s = ((int8_t)t557 < 0);
        goto L_462e56;
        }
        fl_z = t557 == 0; fl_s = ((int8_t)t557 < 0);
        goto L_462f34;
        L_462fbb: COVX(0x462fbb);
        /* 462fbb test dl, 0x1c */
        const uint32_t t558 = (((edx >> 0) & 0xFFu) & 0x1cu);
        /* 462fbe je 0x463029 */
        if (t558 == 0) {
        fl_z = t558 == 0; fl_s = ((int8_t)t558 < 0);
        goto L_463029;
        }
        fl_z = t558 == 0; fl_s = ((int8_t)t558 < 0);
        goto L_462fc0;
        L_462fae: COVX(0x462fae);
        /* 462fae xor eax, eax */
        eax = 0u;
        /* 462fb0 mov dword ptr [edi + 0x10], eax */
        wr32((gp(g, edi) + 0x10), eax);
        /* 462fb3 mov dword ptr [edi + 0x8], eax */
        wr32((gp(g, edi) + 0x8), eax);
        /* 462fb6 jmp 0x4631ad */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4631ad;
        L_462f97: COVX(0x462f97);
        /* 462f97 cmp eax, 0x2 */
        const uint32_t t559 = eax;
        const uint32_t t560 = 0x2u;
        /* 462f9a jne 0x462fa0 */
        if (t559 != t560) {
        fl_z = (uint32_t)t559 == (uint32_t)t560; fl_s = ((int32_t)(uint32_t)(t559 - t560) < 0);
        goto L_462fa0;
        }
        fl_z = (uint32_t)t559 == (uint32_t)t560; fl_s = ((int32_t)(uint32_t)(t559 - t560) < 0);
        goto L_462f9c;
        L_462f91: COVX(0x462f91);
        /* 462f91 mov dword ptr [esp + 0x28], eax */
        wr32((gp(g, esp) + 0x28), eax);
        /* 462f95 jmp 0x462fa0 */
        goto L_462fa0;
        L_462f34: COVX(0x462f34);
        /* 462f34 mov ecx, dword ptr [esp + 0x48] */
        ecx = rd32((gp(g, esp) + 0x48));
        /* 462f38 mov edx, dword ptr [esp + 0x28] */
        edx = rd32((gp(g, esp) + 0x28));
        /* 462f3c push ecx */
        const uint32_t t561 = ecx;
        esp -= 4; wr32(gp(g, esp), t561);
        /* 462f3d push edx */
        const uint32_t t562 = edx;
        esp -= 4; wr32(gp(g, esp), t562);
        /* 462f3e mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 462f41 lea eax, [esp + 0x60] */
        eax = (uint32_t)(esp + 0x60u);
        /* 462f45 push eax */
        const uint32_t t563 = eax;
        esp -= 4; wr32(gp(g, esp), t563);
        /* 462f46 mov eax, dword ptr [ebp + 0xc] */
        eax = rd32((gp(g, ebp) + 0xc));
        /* 462f49 lea ecx, [esp + 0x58] */
        ecx = (uint32_t)(esp + 0x58u);
        /* 462f4d push ecx */
        const uint32_t t564 = ecx;
        esp -= 4; wr32(gp(g, esp), t564);
        /* 462f4e push ebx */
        const uint32_t t565 = ebx;
        esp -= 4; wr32(gp(g, esp), t565);
        /* 462f4f push edx */
        const uint32_t t566 = edx;
        esp -= 4; wr32(gp(g, esp), t566);
        /* 462f50 push eax */
        const uint32_t t567 = eax;
        esp -= 4; wr32(gp(g, esp), t567);
        /* 462f51 jmp 0x46366d */
        goto L_46366d;
        L_463029: COVX(0x463029);
        /* 463029 test byte ptr [esp + 0x1c], 0x10 */
        const uint32_t t568 = ((uint32_t)g[(uint32_t)(esp + 0x1cu)] & 0x10u);
        /* 46302e je 0x46307b */
        if (t568 == 0) {
        fl_z = t568 == 0; fl_s = ((int8_t)t568 < 0);
        goto L_46307b;
        }
        fl_z = t568 == 0; fl_s = ((int8_t)t568 < 0);
        goto L_463030;
        L_462fc0: COVX(0x462fc0);
        /* 462fc0 fld dword ptr [0x8af004] */
        const double t569 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 462fc6 fcom dword ptr [esi] */
        const unsigned t570 = cmpcc(t569, (double)ldf(gp(g, esi)));
        /* 462fc8 fnstsw ax */
        ax_sw = X86C_FNSTSW(t570, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462fca test ah, 0x44 */
        /* 462fcd jp 0x46301d */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t569; x[0] = n0_; }
        goto L_46301d;
        }
        { const double n0_ = t569; x[0] = n0_; }
        goto L_462fcf;
        L_4631ad: COVX(0x4631ad);
        /* 4631ad cmp dword ptr [esp + 0x28], 0x0 */
        const uint32_t t571 = rd32((gp(g, esp) + 0x28));
        const uint32_t t572 = 0x0u;
        /* 4631b2 jne 0x4632b7 */
        if (t571 != t572) {
        fl_z = (uint32_t)t571 == (uint32_t)t572; fl_s = ((int32_t)(uint32_t)(t571 - t572) < 0);
        goto L_4632b7;
        }
        fl_z = (uint32_t)t571 == (uint32_t)t572; fl_s = ((int32_t)(uint32_t)(t571 - t572) < 0);
        goto L_4631b8;
        L_462f9c: COVX(0x462f9c);
        /* 462f9c mov dword ptr [esp + 0x28], eax */
        wr32((gp(g, esp) + 0x28), eax);
        goto L_462fa0;
        L_46307b: COVX(0x46307b);
        /* 46307b fld dword ptr [0x8af004] */
        const double t573 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 463081 fcom dword ptr [esi] */
        const unsigned t574 = cmpcc(t573, (double)ldf(gp(g, esi)));
        /* 463083 fnstsw ax */
        ax_sw = X86C_FNSTSW(t574, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463085 test ah, 0x44 */
        /* 463088 jp 0x4630d6 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t573; x[0] = n0_; }
        goto L_4630d6;
        }
        { const double n0_ = t573; x[0] = n0_; }
        goto L_46308a;
        L_463030: COVX(0x463030);
        /* 463030 mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 463033 test byte ptr [edx + 0x1c], 0x1 */
        const uint32_t t575 = ((uint32_t)g[(uint32_t)(edx + 0x1cu)] & 0x1u);
        /* 463037 je 0x46306a */
        if (t575 == 0) {
        fl_z = t575 == 0; fl_s = ((int8_t)t575 < 0);
        goto L_46306a;
        }
        fl_z = t575 == 0; fl_s = ((int8_t)t575 < 0);
        goto L_463039;
        L_46301d: COVX(0x46301d);
        /* 46301d fstp st(0) */
        goto L_46301f;
        L_462fcf: COVX(0x462fcf);
        /* 462fcf fcomp dword ptr [esi + 0x8] */
        const unsigned t576 = cmpcc(x[0], (double)ldf((gp(g, esi) + 0x8)));
        /* 462fd2 fnstsw ax */
        ax_sw = X86C_FNSTSW(t576, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 462fd4 test ah, 0x44 */
        /* 462fd7 jp 0x46301f */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        goto L_46301f;
        }
        goto L_462fd9;
        L_4632b7: COVX(0x4632b7);
        /* 4632b7 mov edx, dword ptr [ebx + 0x34] */
        edx = rd32((gp(g, ebx) + 0x34));
        /* 4632ba mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 4632be mov dword ptr [esi + 0x18], edx */
        wr32((gp(g, esi) + 0x18), edx);
        /* 4632c1 mov eax, dword ptr [ebx + 0x38] */
        eax = rd32((gp(g, ebx) + 0x38));
        /* 4632c4 mov dword ptr [esi + 0x20], eax */
        wr32((gp(g, esi) + 0x20), eax);
        /* 4632c7 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 4632c9 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 4632cc mov dword ptr [eax + 0x7c], edx */
        wr32((gp(g, eax) + 0x7c), edx);
        /* 4632cf mov edx, dword ptr [ecx + 0x4] */
        edx = rd32((gp(g, ecx) + 0x4));
        /* 4632d2 mov dword ptr [eax + 0x80], edx */
        wr32((gp(g, eax) + 0x80), edx);
        /* 4632d8 mov ecx, dword ptr [ecx + 0x8] */
        ecx = rd32((gp(g, ecx) + 0x8));
        /* 4632db mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 4632df mov dword ptr [eax + 0x84], ecx */
        wr32((gp(g, eax) + 0x84), ecx);
        /* 4632e5 test dword ptr [edx], 0x100 */
        const uint32_t t577 = (rd32(gp(g, edx)) & 0x100u);
        /* 4632eb je 0x463353 */
        if (t577 == 0) {
        fl_z = t577 == 0; fl_s = ((int32_t)t577 < 0);
        goto L_463353;
        }
        fl_z = t577 == 0; fl_s = ((int32_t)t577 < 0);
        goto L_4632ed;
        L_4631b8: COVX(0x4631b8);
        /* 4631b8 fld dword ptr [0x8af004] */
        const double t578 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4631be mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 4631c2 fst dword ptr [ebx + 0x24] */
        stf((gp(g, ebx) + 0x24), (float)t578);
        /* 4631c5 fstp dword ptr [eax] */
        stf(gp(g, eax), (float)t578);
        /* 4631c7 fld1  */
        /* 4631c9 fstp dword ptr [ebx + 0x20] */
        stf((gp(g, ebx) + 0x20), (float)1.0);
        /* 4631cc mov ecx, dword ptr [edi + 0x8] */
        ecx = rd32((gp(g, edi) + 0x8));
        /* 4631cf mov dword ptr [ebx + 0x34], ecx */
        wr32((gp(g, ebx) + 0x34), ecx);
        /* 4631d2 mov edx, dword ptr [edi + 0x10] */
        edx = rd32((gp(g, edi) + 0x10));
        /* 4631d5 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 4631d9 mov dword ptr [ebx + 0x38], edx */
        wr32((gp(g, ebx) + 0x38), edx);
        /* 4631dc test dword ptr [ecx], 0x100 */
        const uint32_t t579 = (rd32(gp(g, ecx)) & 0x100u);
        /* 4631e2 je 0x4631f7 */
        if (t579 == 0) {
        fl_z = t579 == 0; fl_s = ((int32_t)t579 < 0);
        goto L_4631f7;
        }
        fl_z = t579 == 0; fl_s = ((int32_t)t579 < 0);
        goto L_4631e4;
        L_4630d6: COVX(0x4630d6);
        /* 4630d6 mov ecx, dword ptr [ebx + 0x38] */
        ecx = rd32((gp(g, ebx) + 0x38));
        /* 4630d9 mov edx, dword ptr [ebx + 0x34] */
        edx = rd32((gp(g, ebx) + 0x34));
        /* 4630dc mov ax, cx */
        eax = (eax & 0xFFFF0000u) | (((ecx & 0xFFFFu)) & 0xFFFFu);
        /* 4630df sub ax, word ptr [edi + 0x10] */
        const uint32_t t580 = (uint32_t)(int32_t)(int16_t)((eax & 0xFFFFu) - rd16z((gp(g, edi) + 0x10)));
        eax = (eax & 0xFFFF0000u) | (((t580 & 0xFFFFu)) & 0xFFFFu);
        /* 4630e3 movzx eax, ax */
        eax = (eax & 0xFFFFu);
        /* 4630e6 test ax, ax */
        const uint32_t t581 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 4630e9 jge 0x4630f0 */
        if (!((int16_t)t581 < 0)) {
        fl_z = t581 == 0; fl_s = ((int16_t)t581 < 0);
        goto L_4630f0;
        }
        fl_z = t581 == 0; fl_s = ((int16_t)t581 < 0);
        goto L_4630eb;
        L_46308a: COVX(0x46308a);
        /* 46308a fcom dword ptr [esi + 0x8] */
        const unsigned t582 = cmpcc(x[0], (double)ldf((gp(g, esi) + 0x8)));
        /* 46308d fnstsw ax */
        ax_sw = X86C_FNSTSW(t582, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46308f test ah, 0x44 */
        /* 463092 jp 0x4630d6 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        goto L_4630d6;
        }
        goto L_463094;
        L_46306a: COVX(0x46306a);
        /* 46306a mov eax, dword ptr [ebx + 0x34] */
        eax = rd32((gp(g, ebx) + 0x34));
        /* 46306d mov dword ptr [edi + 0x8], eax */
        wr32((gp(g, edi) + 0x8), eax);
        /* 463070 mov ecx, dword ptr [ebx + 0x38] */
        ecx = rd32((gp(g, ebx) + 0x38));
        /* 463073 mov dword ptr [edi + 0x10], ecx */
        wr32((gp(g, edi) + 0x10), ecx);
        /* 463076 jmp 0x4631ad */
        goto L_4631ad;
        L_463039: COVX(0x463039);
        /* 463039 mov ax, word ptr [ebx + 0x38] */
        eax = (eax & 0xFFFF0000u) | ((rd16z((gp(g, ebx) + 0x38))) & 0xFFFFu);
        /* 46303d sub ax, word ptr [edi + 0x10] */
        const uint32_t t583 = (uint32_t)(int32_t)(int16_t)((eax & 0xFFFFu) - rd16z((gp(g, edi) + 0x10)));
        eax = (eax & 0xFFFF0000u) | (((t583 & 0xFFFFu)) & 0xFFFFu);
        /* 463041 movzx eax, ax */
        eax = (eax & 0xFFFFu);
        /* 463044 test ax, ax */
        const uint32_t t584 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 463047 jge 0x46304e */
        if (!((int16_t)t584 < 0)) {
        fl_z = t584 == 0; fl_s = ((int16_t)t584 < 0);
        goto L_46304e;
        }
        fl_z = t584 == 0; fl_s = ((int16_t)t584 < 0);
        goto L_463049;
        L_46301f: COVX(0x46301f);
        /* 46301f mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 463022 push edx */
        const uint32_t t585 = edx;
        esp -= 4; wr32(gp(g, esp), t585);
        /* 463023 push ecx */
        const uint32_t t586 = ecx;
        esp -= 4; wr32(gp(g, esp), t586);
        /* 463024 jmp 0x4631a3 */
        goto L_4631a3;
        L_462fd9: COVX(0x462fd9);
        /* 462fd9 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 462fdc test byte ptr [eax + 0x1c], 0x1 */
        const uint32_t t587 = ((uint32_t)g[(uint32_t)(eax + 0x1cu)] & 0x1u);
        /* 462fe0 je 0x46301f */
        if (t587 == 0) {
        fl_z = t587 == 0; fl_s = ((int8_t)t587 < 0);
        goto L_46301f;
        }
        fl_z = t587 == 0; fl_s = ((int8_t)t587 < 0);
        goto L_462fe2;
        L_463353: COVX(0x463353);
        /* 463353 fld dword ptr [0x8af004] */
        const double t588 = (double)ldf(g + (uint32_t)(0x8af004u));
        { const double n0_ = t588; x[0] = n0_; }
        goto L_463359;
        L_4632ed: COVX(0x4632ed);
        /* 4632ed mov eax, dword ptr [ebx + 0x6c] */
        eax = rd32((gp(g, ebx) + 0x6c));
        /* 4632f0 mov ecx, dword ptr [ebx + 0x70] */
        ecx = rd32((gp(g, ebx) + 0x70));
        /* 4632f3 mov edx, dword ptr [ebx + 0x74] */
        edx = rd32((gp(g, ebx) + 0x74));
        /* 4632f6 mov dword ptr [esp + 0x38], eax */
        wr32((gp(g, esp) + 0x38), eax);
        /* 4632fa lea eax, [esp + 0x38] */
        eax = (uint32_t)(esp + 0x38u);
        /* 4632fe mov dword ptr [esp + 0x3c], ecx */
        wr32((gp(g, esp) + 0x3c), ecx);
        /* 463302 mov dword ptr [esp + 0x40], edx */
        wr32((gp(g, esp) + 0x40), edx);
        /* 463306 call 0x77fc30 */
        VCALL(sub_77fc30, 0x77fc30u, 0x46330bu, 0, 1);
        /* 46330b fld dword ptr [0x8af004] */
        const double t589 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 463311 fucom st(1) */
        const unsigned t590 = cmpcc(t589, x[0]);
        /* 463313 fnstsw ax */
        ax_sw = X86C_FNSTSW(t590, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463315 fstp st(1) */
        /* 463317 test ah, 0x44 */
        /* 46331a jnp 0x463359 */
        if (par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t589; x[0] = n0_; }
        goto L_463359;
        }
        { const double n0_ = t589; x[0] = n0_; }
        goto L_46331c;
        L_4631f7: COVX(0x4631f7);
        /* 4631f7 mov esi, eax */
        esi = eax;
        /* 4631f9 call 0x468e70 */
        VCALL(sub_468e70, 0x468e70u, 0x4631feu, 0, 0);
        /* 4631fe mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        goto L_463201;
        L_4631e4: COVX(0x4631e4);
        /* 4631e4 mov edx, dword ptr [edi + 0xc] */
        edx = rd32((gp(g, edi) + 0xc));
        /* 4631e7 push edx */
        const uint32_t t591 = edx;
        esp -= 4; wr32(gp(g, esp), t591);
        /* 4631e8 push eax */
        const uint32_t t592 = eax;
        esp -= 4; wr32(gp(g, esp), t592);
        /* 4631e9 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 4631ed call 0x468fa0 */
        VCALL(sub_468fa0, 0x468fa0u, 0x4631f2u, 0, 0);
        /* 4631f2 add esp, 0x8 */
        const uint32_t t593 = (uint32_t)(esp + 0x8u);
        esp = t593;
        /* 4631f5 jmp 0x463201 */
        fl_z = t593 == 0; fl_s = ((int32_t)t593 < 0);
        goto L_463201;
        L_4630f0: COVX(0x4630f0);
        /* 4630f0 mov esi, 0x4000 */
        esi = 0x4000u;
        /* 4630f5 cmp ax, si */
        const uint32_t t594 = (eax & 0xFFFFu);
        const uint32_t t595 = (esi & 0xFFFFu);
        /* 4630f8 jbe 0x463103 */
        if ((uint16_t)t594 <= (uint16_t)t595) {
        fl_z = (uint16_t)t594 == (uint16_t)t595; fl_s = ((int16_t)(uint16_t)(t594 - t595) < 0);
        goto L_463103;
        }
        fl_z = (uint16_t)t594 == (uint16_t)t595; fl_s = ((int16_t)(uint16_t)(t594 - t595) < 0);
        goto L_4630fa;
        L_4630eb: COVX(0x4630eb);
        /* 4630eb neg eax */
        const uint32_t t596 = (uint32_t)(0u - eax);
        eax = t596;
        /* 4630ed movzx eax, ax */
        eax = (eax & 0xFFFFu);
        fl_z = t596 == 0; fl_s = ((int32_t)t596 < 0);
        goto L_4630f0;
        L_463094: COVX(0x463094);
        /* 463094 mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 463097 test byte ptr [edx + 0x1c], 0x1 */
        const uint32_t t597 = ((uint32_t)g[(uint32_t)(edx + 0x1cu)] & 0x1u);
        /* 46309b je 0x4630d6 */
        if (t597 == 0) {
        fl_z = t597 == 0; fl_s = ((int8_t)t597 < 0);
        goto L_4630d6;
        }
        fl_z = t597 == 0; fl_s = ((int8_t)t597 < 0);
        goto L_46309d;
        L_46304e: COVX(0x46304e);
        /* 46304e mov ecx, 0x4000 */
        ecx = 0x4000u;
        /* 463053 cmp ax, cx */
        const uint32_t t598 = (eax & 0xFFFFu);
        const uint32_t t599 = (ecx & 0xFFFFu);
        /* 463056 jbe 0x46306a */
        if ((uint16_t)t598 <= (uint16_t)t599) {
        fl_z = (uint16_t)t598 == (uint16_t)t599; fl_s = ((int16_t)(uint16_t)(t598 - t599) < 0);
        goto L_46306a;
        }
        fl_z = (uint16_t)t598 == (uint16_t)t599; fl_s = ((int16_t)(uint16_t)(t598 - t599) < 0);
        goto L_463058;
        L_463049: COVX(0x463049);
        /* 463049 neg eax */
        const uint32_t t600 = (uint32_t)(0u - eax);
        eax = t600;
        /* 46304b movzx eax, ax */
        eax = (eax & 0xFFFFu);
        fl_z = t600 == 0; fl_s = ((int32_t)t600 < 0);
        goto L_46304e;
        L_4631a3: COVX(0x4631a3);
        /* 4631a3 mov eax, edi */
        eax = edi;
        /* 4631a5 call 0x464960 */
        VCALL(sub_464960, 0x464960u, 0x4631aau, 0, 0);
        /* 4631aa add esp, 0x8 */
        const uint32_t t601 = (uint32_t)(esp + 0x8u);
        esp = t601;
        fl_z = t601 == 0; fl_s = ((int32_t)t601 < 0);
        goto L_4631ad;
        L_462fe2: COVX(0x462fe2);
        /* 462fe2 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 462fe6 mov ecx, 0x1de94a0 */
        ecx = 0x1de94a0u;
        /* 462feb call 0x77fba0 */
        VCALL(sub_77fba0, 0x77fba0u, 0x462ff0u, 0, 1);
        /* 462ff0 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 462ff4 mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 462ff8 mov ecx, 0x1de94a0 */
        ecx = 0x1de94a0u;
        /* 462ffd call 0x77fba0 */
        VCALL(sub_77fba0, 0x77fba0u, 0x463002u, 0, 1);
        /* 463002 fld dword ptr [esp + 0xc] */
        const double t602 = (double)ldf((gp(g, esp) + 0xc));
        /* 463006 fcompp  */
        const unsigned t603 = cmpcc(t602, x[0]);
        /* 463008 fnstsw ax */
        ax_sw = X86C_FNSTSW(t603, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 46300a test ah, 0x5 */
        /* 46300d jp 0x4631ad */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4631ad;
        }
        goto L_463013;
        L_463359: COVX(0x463359);
        /* 463359 cmp dword ptr [0x1a5a248], 0x0 */
        const uint32_t t604 = rd32(g + (uint32_t)(0x1a5a248u));
        const uint32_t t605 = 0x0u;
        /* 463360 fst dword ptr [ebx + 0x18] */
        stf((gp(g, ebx) + 0x18), (float)x[0]);
        /* 463363 mov eax, dword ptr [esp + 0x6c] */
        eax = rd32((gp(g, esp) + 0x6c));
        /* 463367 fst dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)x[0]);
        /* 46336a fst dword ptr [eax] */
        stf(gp(g, eax), (float)x[0]);
        /* 46336c je 0x463379 */
        if (t604 == t605) {
        fl_z = (uint32_t)t604 == (uint32_t)t605; fl_s = ((int32_t)(uint32_t)(t604 - t605) < 0);
        goto L_463379;
        }
        fl_z = (uint32_t)t604 == (uint32_t)t605; fl_s = ((int32_t)(uint32_t)(t604 - t605) < 0);
        goto L_46336e;
        L_46331c: COVX(0x46331c);
        /* 46331c mov eax, dword ptr [esp + 0x6c] */
        eax = rd32((gp(g, esp) + 0x6c));
        /* 463320 fstp st(0) */
        /* 463322 call 0x77fc30 */
        VCALL(sub_77fc30, 0x77fc30u, 0x463327u, 0, 1);
        /* 463327 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 46332b lea esi, [esp + 0x38] */
        esi = (uint32_t)(esp + 0x38u);
        /* 46332f call 0x77f3a0 */
        VCALL(sub_77f3a0, 0x77f3a0u, 0x463334u, 0, 1);
        /* 463334 fstp st(0) */
        /* 463336 fld dword ptr [esp + 0xc] */
        const double t606 = (double)ldf((gp(g, esp) + 0xc));
        /* 46333a fld st(0) */
        /* 46333c fmul dword ptr [esp + 0x38] */
        const double t607 = R(t606 * (double)ldf((gp(g, esp) + 0x38)));
        /* 463340 fstp dword ptr [ebx + 0x6c] */
        stf((gp(g, ebx) + 0x6c), (float)t607);
        /* 463343 fld st(0) */
        /* 463345 fmul dword ptr [esp + 0x3c] */
        const double t608 = R(t606 * (double)ldf((gp(g, esp) + 0x3c)));
        /* 463349 fstp dword ptr [ebx + 0x70] */
        stf((gp(g, ebx) + 0x70), (float)t608);
        /* 46334c fmul dword ptr [esp + 0x40] */
        const double t609 = R(t606 * (double)ldf((gp(g, esp) + 0x40)));
        /* 463350 fstp dword ptr [ebx + 0x74] */
        stf((gp(g, ebx) + 0x74), (float)t609);
        goto L_463353;
        L_463201: COVX(0x463201);
        /* 463201 fld dword ptr [0x8af004] */
        const double t610 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 463207 mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 46320a fst dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t610);
        /* 46320e fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t610);
        /* 463212 mov ecx, dword ptr [esp + 0x4c] */
        ecx = rd32((gp(g, esp) + 0x4c));
        /* 463216 fld dword ptr [eax + 0x134] */
        const double t611 = (double)ldf((gp(g, eax) + 0x134));
        /* 46321c mov eax, dword ptr [esp + 0x54] */
        eax = rd32((gp(g, esp) + 0x54));
        /* 463220 fmul qword ptr [0x904e98] */
        const double t612 = R(t611 * ldd(g + (uint32_t)(0x904e98u)));
        /* 463226 mov dword ptr [esp + 0x58], ecx */
        wr32((gp(g, esp) + 0x58), ecx);
        /* 46322a mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 46322e test dword ptr [ecx], 0x100 */
        const uint32_t t613 = (rd32(gp(g, ecx)) & 0x100u);
        /* 463234 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t612);
        /* 463238 mov edx, dword ptr [esp + 0x50] */
        edx = rd32((gp(g, esp) + 0x50));
        /* 46323c mov dword ptr [esp + 0x5c], edx */
        wr32((gp(g, esp) + 0x5c), edx);
        /* 463240 mov dword ptr [esp + 0x60], eax */
        wr32((gp(g, esp) + 0x60), eax);
        /* 463244 je 0x46325d */
        if (t613 == 0) {
        fl_z = t613 == 0; fl_s = ((int32_t)t613 < 0);
        goto L_46325d;
        }
        fl_z = t613 == 0; fl_s = ((int32_t)t613 < 0);
        goto L_463246;
        L_463103: COVX(0x463103);
        /* 463103 fcomp dword ptr [ebx + 0x4c] */
        const unsigned t614 = cmpcc(x[0], (double)ldf((gp(g, ebx) + 0x4c)));
        /* 463106 fnstsw ax */
        ax_sw = X86C_FNSTSW(t614, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463108 test ah, 0x1 */
        /* 46310b jne 0x463132 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_463132;
        }
        goto L_46310d;
        L_4630fa: COVX(0x4630fa);
        /* 4630fa add ecx, 0xffff8000 */
        const uint32_t t615 = (uint32_t)(ecx + 0xffff8000u);
        ecx = t615;
        /* 463100 mov dword ptr [ebx + 0x38], ecx */
        wr32((gp(g, ebx) + 0x38), ecx);
        fl_z = t615 == 0; fl_s = ((int32_t)t615 < 0);
        goto L_463103;
        L_46309d: COVX(0x46309d);
        /* 46309d mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 4630a1 fstp st(0) */
        /* 4630a3 mov ecx, 0x1de94a0 */
        ecx = 0x1de94a0u;
        /* 4630a8 call 0x77fba0 */
        VCALL(sub_77fba0, 0x77fba0u, 0x4630adu, 0, 1);
        /* 4630ad fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 4630b1 mov eax, dword ptr [esp + 0x44] */
        eax = rd32((gp(g, esp) + 0x44));
        /* 4630b5 mov ecx, 0x1de94a0 */
        ecx = 0x1de94a0u;
        /* 4630ba call 0x77fba0 */
        VCALL(sub_77fba0, 0x77fba0u, 0x4630bfu, 0, 1);
        /* 4630bf fld dword ptr [esp + 0xc] */
        const double t616 = (double)ldf((gp(g, esp) + 0xc));
        /* 4630c3 fcompp  */
        const unsigned t617 = cmpcc(t616, x[0]);
        /* 4630c5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t617, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4630c7 test ah, 0x5 */
        /* 4630ca jp 0x4631ad */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4631ad;
        }
        goto L_4630d0;
        L_463058: COVX(0x463058);
        /* 463058 mov edx, 0xffff8000 */
        edx = 0xffff8000u;
        /* 46305d add dx, word ptr [edi + 0xc] */
        const uint32_t t618 = (uint32_t)(int32_t)(int16_t)((edx & 0xFFFFu) + rd16z((gp(g, edi) + 0xc)));
        edx = (edx & 0xFFFF0000u) | (((t618 & 0xFFFFu)) & 0xFFFFu);
        /* 463061 movsx eax, dx */
        eax = (uint32_t)(int32_t)(int16_t)(edx & 0xFFFFu);
        /* 463064 mov dword ptr [edi + 0xc], eax */
        wr32((gp(g, edi) + 0xc), eax);
        /* 463067 mov dword ptr [esi + 0x1c], eax */
        wr32((gp(g, esi) + 0x1c), eax);
        fl_z = t618 == 0; fl_s = ((int32_t)t618 < 0);
        goto L_46306a;
        L_463013: COVX(0x463013);
        /* 463013 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 463016 push edx */
        const uint32_t t619 = edx;
        esp -= 4; wr32(gp(g, esp), t619);
        /* 463017 push ecx */
        const uint32_t t620 = ecx;
        esp -= 4; wr32(gp(g, esp), t620);
        /* 463018 jmp 0x4631a3 */
        goto L_4631a3;
        L_463379: COVX(0x463379);
        /* 463379 fstp st(0) */
        goto L_46337b;
        L_46336e: COVX(0x46336e);
        /* 46336e fst dword ptr [ebx + 0x74] */
        stf((gp(g, ebx) + 0x74), (float)x[0]);
        /* 463371 fst dword ptr [ebx + 0x70] */
        stf((gp(g, ebx) + 0x70), (float)x[0]);
        /* 463374 fstp dword ptr [ebx + 0x6c] */
        stf((gp(g, ebx) + 0x6c), (float)x[0]);
        /* 463377 jmp 0x46337b */
        goto L_46337b;
        L_46325d: COVX(0x46325d);
        /* 46325d lea esi, [esp + 0x4c] */
        esi = (uint32_t)(esp + 0x4cu);
        /* 463261 call 0x468e70 */
        VCALL(sub_468e70, 0x468e70u, 0x463266u, 0, 0);
        /* 463266 mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        goto L_463269;
        L_463246: COVX(0x463246);
        /* 463246 mov edx, dword ptr [edi + 0xc] */
        edx = rd32((gp(g, edi) + 0xc));
        /* 463249 push edx */
        const uint32_t t621 = edx;
        esp -= 4; wr32(gp(g, esp), t621);
        /* 46324a lea eax, [esp + 0x50] */
        eax = (uint32_t)(esp + 0x50u);
        /* 46324e push eax */
        const uint32_t t622 = eax;
        esp -= 4; wr32(gp(g, esp), t622);
        /* 46324f mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 463253 call 0x468fa0 */
        VCALL(sub_468fa0, 0x468fa0u, 0x463258u, 0, 0);
        /* 463258 add esp, 0x8 */
        const uint32_t t623 = (uint32_t)(esp + 0x8u);
        esp = t623;
        /* 46325b jmp 0x463269 */
        fl_z = t623 == 0; fl_s = ((int32_t)t623 < 0);
        goto L_463269;
        L_463132: COVX(0x463132);
        /* 463132 mov edx, dword ptr [ebx + 0x34] */
        edx = rd32((gp(g, ebx) + 0x34));
        /* 463135 lea ecx, [edx + 0x3800] */
        ecx = (uint32_t)(edx + 0x3800u);
        /* 46313b movzx eax, cx */
        eax = (ecx & 0xFFFFu);
        /* 46313e test ax, ax */
        const uint32_t t624 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 463141 jge 0x463148 */
        if (!((int16_t)t624 < 0)) {
        fl_z = t624 == 0; fl_s = ((int16_t)t624 < 0);
        goto L_463148;
        }
        fl_z = t624 == 0; fl_s = ((int16_t)t624 < 0);
        goto L_463143;
        L_46310d: COVX(0x46310d);
        /* 46310d mov cx, word ptr [ebx + 0x38] */
        ecx = (ecx & 0xFFFF0000u) | ((rd16z((gp(g, ebx) + 0x38))) & 0xFFFFu);
        /* 463111 neg cx */
        const uint32_t t625 = (uint32_t)(0u - (ecx & 0xFFFFu));
        ecx = (ecx & 0xFFFF0000u) | ((t625) & 0xFFFFu);
        /* 463114 movzx eax, cx */
        eax = (ecx & 0xFFFFu);
        /* 463117 test ax, ax */
        const uint32_t t626 = ((eax & 0xFFFFu) & (eax & 0xFFFFu));
        /* 46311a jge 0x463121 */
        if (!((int16_t)t626 < 0)) {
        fl_z = t626 == 0; fl_s = ((int16_t)t626 < 0);
        goto L_463121;
        }
        fl_z = t626 == 0; fl_s = ((int16_t)t626 < 0);
        goto L_46311c;
        L_4630d0: COVX(0x4630d0);
        /* 4630d0 fld dword ptr [0x8af004] */
        const double t627 = (double)ldf(g + (uint32_t)(0x8af004u));
        { const double n0_ = t627; x[0] = n0_; }
        goto L_4630d6;
        L_46337b: COVX(0x46337b);
        /* 46337b fld dword ptr [ebx + 0x6c] */
        const double t628 = (double)ldf((gp(g, ebx) + 0x6c));
        /* 46337e mov esi, dword ptr [esp + 0x68] */
        esi = rd32((gp(g, esp) + 0x68));
        /* 463382 fadd dword ptr [ebx + 0x60] */
        const double t629 = R(t628 + (double)ldf((gp(g, ebx) + 0x60)));
        /* 463385 movzx eax, word ptr [ebx + 0x2a] */
        eax = rd16z((gp(g, ebx) + 0x2a));
        /* 463389 mov ecx, dword ptr [esp + 0x44] */
        ecx = rd32((gp(g, esp) + 0x44));
        /* 46338d imul eax, eax, 0x58 */
        const uint32_t t630 = (uint32_t)(eax * 0x58u);
        eax = t630;
        /* 463390 fstp dword ptr [esi] */
        stf(gp(g, esi), (float)t629);
        /* 463392 fld dword ptr [ebx + 0x70] */
        const double t631 = (double)ldf((gp(g, ebx) + 0x70));
        /* 463395 fadd dword ptr [ebx + 0x64] */
        const double t632 = R(t631 + (double)ldf((gp(g, ebx) + 0x64)));
        /* 463398 fstp dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)t632);
        /* 46339b fld dword ptr [ebx + 0x74] */
        const double t633 = (double)ldf((gp(g, ebx) + 0x74));
        /* 46339e fadd dword ptr [ebx + 0x68] */
        const double t634 = R(t633 + (double)ldf((gp(g, ebx) + 0x68)));
        /* 4633a1 add eax, 0x1ddb660 */
        const uint32_t t635 = (uint32_t)(eax + 0x1ddb660u);
        eax = t635;
        /* 4633a6 fstp dword ptr [ebx + 0xc] */
        stf((gp(g, ebx) + 0xc), (float)t634);
        /* 4633a9 lea edx, [esp + 0xdc] */
        edx = (uint32_t)(esp + 0xdcu);
        /* 4633b0 fld dword ptr [ecx] */
        const double t636 = (double)ldf(gp(g, ecx));
        /* 4633b2 mov ecx, esi */
        ecx = esi;
        /* 4633b4 fstp dword ptr [esp + 0xf4] */
        stf((gp(g, esp) + 0xf4), (float)t636);
        /* 4633bb fld dword ptr [ebx + 0x20] */
        const double t637 = (double)ldf((gp(g, ebx) + 0x20));
        /* 4633be fstp dword ptr [esp + 0xf8] */
        stf((gp(g, esp) + 0xf8), (float)t637);
        /* 4633c5 fld dword ptr [ebx + 0x24] */
        const double t638 = (double)ldf((gp(g, ebx) + 0x24));
        /* 4633c8 fstp dword ptr [esp + 0xfc] */
        stf((gp(g, esp) + 0xfc), (float)t638);
        /* 4633cf fld dword ptr [eax + 0x20] */
        const double t639 = (double)ldf((gp(g, eax) + 0x20));
        /* 4633d2 fstp dword ptr [esp + 0xe8] */
        stf((gp(g, esp) + 0xe8), (float)t639);
        /* 4633d9 fld dword ptr [eax + 0x24] */
        const double t640 = (double)ldf((gp(g, eax) + 0x24));
        /* 4633dc fstp dword ptr [esp + 0xec] */
        stf((gp(g, esp) + 0xec), (float)t640);
        /* 4633e3 fld dword ptr [eax + 0x28] */
        const double t641 = (double)ldf((gp(g, eax) + 0x28));
        /* 4633e6 lea eax, [esp + 0xe8] */
        eax = (uint32_t)(esp + 0xe8u);
        /* 4633ed fstp dword ptr [esp + 0xf0] */
        stf((gp(g, esp) + 0xf0), (float)t641);
        /* 4633f4 call 0x780310 */
        VCALL(sub_780310, 0x780310u, 0x4633f9u, 0, 1);
        /* 4633f9 cmp dword ptr [esp + 0x2c], 0x0 */
        const uint32_t t642 = rd32((gp(g, esp) + 0x2c));
        const uint32_t t643 = 0x0u;
        /* 4633fe fstp st(0) */
        /* 463400 fld dword ptr [esp + 0xdc] */
        const double t644 = (double)ldf((gp(g, esp) + 0xdc));
        /* 463407 fadd dword ptr [esp + 0x4c] */
        const double t645 = R(t644 + (double)ldf((gp(g, esp) + 0x4c)));
        /* 46340b fstp dword ptr [esi] */
        stf(gp(g, esi), (float)t645);
        /* 46340d fld dword ptr [esp + 0xe0] */
        const double t646 = (double)ldf((gp(g, esp) + 0xe0));
        /* 463414 fadd dword ptr [esp + 0x50] */
        const double t647 = R(t646 + (double)ldf((gp(g, esp) + 0x50)));
        /* 463418 fstp dword ptr [ebx + 0x8] */
        stf((gp(g, ebx) + 0x8), (float)t647);
        /* 46341b fld dword ptr [esp + 0xe4] */
        const double t648 = (double)ldf((gp(g, esp) + 0xe4));
        /* 463422 fadd dword ptr [esp + 0x54] */
        const double t649 = R(t648 + (double)ldf((gp(g, esp) + 0x54)));
        /* 463426 fstp dword ptr [ebx + 0xc] */
        stf((gp(g, ebx) + 0xc), (float)t649);
        /* 463429 je 0x46345a */
        if (t642 == t643) {
        fl_z = (uint32_t)t642 == (uint32_t)t643; fl_s = ((int32_t)(uint32_t)(t642 - t643) < 0);
        goto L_46345a;
        }
        fl_z = (uint32_t)t642 == (uint32_t)t643; fl_s = ((int32_t)(uint32_t)(t642 - t643) < 0);
        goto L_46342b;
        L_463269: COVX(0x463269);
        /* 463269 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 46326d mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 463270 push esi */
        const uint32_t t650 = esi;
        esp -= 4; wr32(gp(g, esp), t650);
        /* 463271 lea edi, [esp + 0x5c] */
        edi = (uint32_t)(esp + 0x5cu);
        /* 463275 call 0x464680 */
        VCALL(sub_464680, 0x464680u, 0x46327au, 0, 0);
        /* 46327a mov ecx, dword ptr [esp + 0x1c] */
        ecx = rd32((gp(g, esp) + 0x1c));
        /* 46327e add esp, 0x4 */
        const uint32_t t651 = (uint32_t)(esp + 0x4u);
        esp = t651;
        /* 463281 test dword ptr [ecx], 0x100 */
        const uint32_t t652 = (rd32(gp(g, ecx)) & 0x100u);
        /* 463287 je 0x4632a4 */
        if (t652 == 0) {
        fl_z = t652 == 0; fl_s = ((int32_t)t652 < 0);
        goto L_4632a4;
        }
        fl_z = t652 == 0; fl_s = ((int32_t)t652 < 0);
        goto L_463289;
        L_463148: COVX(0x463148);
        /* 463148 mov ecx, 0x1000 */
        ecx = 0x1000u;
        /* 46314d cmp ax, cx */
        const uint32_t t653 = (eax & 0xFFFFu);
        const uint32_t t654 = (ecx & 0xFFFFu);
        /* 463150 jae 0x463195 */
        if ((uint16_t)t653 >= (uint16_t)t654) {
        fl_z = (uint16_t)t653 == (uint16_t)t654; fl_s = ((int16_t)(uint16_t)(t653 - t654) < 0);
        goto L_463195;
        }
        fl_z = (uint16_t)t653 == (uint16_t)t654; fl_s = ((int16_t)(uint16_t)(t653 - t654) < 0);
        goto L_463152;
        L_463143: COVX(0x463143);
        /* 463143 neg eax */
        const uint32_t t655 = (uint32_t)(0u - eax);
        eax = t655;
        /* 463145 movzx eax, ax */
        eax = (eax & 0xFFFFu);
        fl_z = t655 == 0; fl_s = ((int32_t)t655 < 0);
        goto L_463148;
        L_463121: COVX(0x463121);
        /* 463121 mov ecx, esi */
        ecx = esi;
        /* 463123 cmp ax, cx */
        const uint32_t t656 = (eax & 0xFFFFu);
        const uint32_t t657 = (ecx & 0xFFFFu);
        /* 463126 jae 0x463132 */
        if ((uint16_t)t656 >= (uint16_t)t657) {
        fl_z = (uint16_t)t656 == (uint16_t)t657; fl_s = ((int16_t)(uint16_t)(t656 - t657) < 0);
        goto L_463132;
        }
        fl_z = (uint16_t)t656 == (uint16_t)t657; fl_s = ((int16_t)(uint16_t)(t656 - t657) < 0);
        goto L_463128;
        L_46311c: COVX(0x46311c);
        /* 46311c neg eax */
        const uint32_t t658 = (uint32_t)(0u - eax);
        eax = t658;
        /* 46311e movzx eax, ax */
        eax = (eax & 0xFFFFu);
        fl_z = t658 == 0; fl_s = ((int32_t)t658 < 0);
        goto L_463121;
        L_46345a: COVX(0x46345a);
        /* 46345a mov edx, dword ptr [ebp + 0x10] */
        edx = rd32((gp(g, ebp) + 0x10));
        /* 46345d mov dword ptr [edx + 0xa0], 0x0 */
        wr32((gp(g, edx) + 0xa0), 0x0u);
        /* 463467 mov esi, edx */
        esi = edx;
        /* 463469 jmp 0x463471 */
        goto L_463471;
        L_46342b: COVX(0x46342b);
        /* 46342b mov edx, dword ptr [esp + 0x2c] */
        edx = rd32((gp(g, esp) + 0x2c));
        /* 46342f mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 463432 mov esi, dword ptr [ebp + 0x8] */
        esi = rd32((gp(g, ebp) + 0x8));
        /* 463435 lea ecx, [esp + 0x4c] */
        ecx = (uint32_t)(esp + 0x4cu);
        /* 463439 push ecx */
        const uint32_t t659 = ecx;
        esp -= 4; wr32(gp(g, esp), t659);
        /* 46343a mov edi, ebx */
        edi = ebx;
        /* 46343c mov dword ptr [eax + 0xa0], edx */
        wr32((gp(g, eax) + 0xa0), edx);
        /* 463442 call 0x464b60 */
        VCALL(sub_464b60, 0x464b60u, 0x463447u, 0, 0);
        /* 463447 mov ebx, dword ptr [esp + 0x28] */
        ebx = rd32((gp(g, esp) + 0x28));
        /* 46344b add esp, 0x4 */
        const uint32_t t660 = (uint32_t)(esp + 0x4u);
        esp = t660;
        /* 46344e test eax, eax */
        const uint32_t t661 = (eax & eax);
        /* 463450 jne 0x46346b */
        if (t661 != 0) {
        fl_z = t661 == 0; fl_s = ((int32_t)t661 < 0);
        goto L_46346b;
        }
        fl_z = t661 == 0; fl_s = ((int32_t)t661 < 0);
        goto L_463452;
        L_4632a4: COVX(0x4632a4);
        /* 4632a4 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 4632a7 lea esi, [esp + 0x58] */
        esi = (uint32_t)(esp + 0x58u);
        /* 4632ab call 0x468e70 */
        VCALL(sub_468e70, 0x468e70u, 0x4632b0u, 0, 0);
        goto L_4632b0;
        L_463289: COVX(0x463289);
        /* 463289 mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 46328c mov eax, dword ptr [edx + 0xc] */
        eax = rd32((gp(g, edx) + 0xc));
        /* 46328f push eax */
        const uint32_t t662 = eax;
        esp -= 4; wr32(gp(g, esp), t662);
        /* 463290 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 463294 mov ecx, edi */
        ecx = edi;
        /* 463296 push ecx */
        const uint32_t t663 = ecx;
        esp -= 4; wr32(gp(g, esp), t663);
        /* 463297 call 0x468fa0 */
        VCALL(sub_468fa0, 0x468fa0u, 0x46329cu, 0, 0);
        /* 46329c mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 46329f add esp, 0x8 */
        const uint32_t t664 = (uint32_t)(esp + 0x8u);
        esp = t664;
        /* 4632a2 jmp 0x4632b0 */
        fl_z = t664 == 0; fl_s = ((int32_t)t664 < 0);
        goto L_4632b0;
        L_463195: COVX(0x463195);
        /* 463195 mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        goto L_463198;
        L_463152: COVX(0x463152);
        /* 463152 mov eax, dword ptr [ebx + 0x38] */
        eax = rd32((gp(g, ebx) + 0x38));
        /* 463155 movzx ecx, ax */
        ecx = (eax & 0xFFFFu);
        /* 463158 test cx, cx */
        const uint32_t t665 = ((ecx & 0xFFFFu) & (ecx & 0xFFFFu));
        /* 46315b jge 0x463162 */
        if (!((int16_t)t665 < 0)) {
        fl_z = t665 == 0; fl_s = ((int16_t)t665 < 0);
        goto L_463162;
        }
        fl_z = t665 == 0; fl_s = ((int16_t)t665 < 0);
        goto L_46315d;
        L_463128: COVX(0x463128);
        /* 463128 mov eax, 0x8000 */
        eax = 0x8000u;
        /* 46312d sub eax, edx */
        const uint32_t t666 = (uint32_t)(eax - edx);
        const uint32_t t667 = eax;
        eax = t666;
        /* 46312f mov dword ptr [ebx + 0x34], eax */
        wr32((gp(g, ebx) + 0x34), eax);
        fl_z = t666 == 0; fl_s = ((int32_t)t666 < 0);
        goto L_463132;
        L_463471: COVX(0x463471);
        /* 463471 mov eax, dword ptr [esp + 0x68] */
        eax = rd32((gp(g, esp) + 0x68));
        /* 463475 fld dword ptr [eax] */
        const double t668 = (double)ldf(gp(g, eax));
        /* 463477 mov ecx, dword ptr [esp + 0x30] */
        ecx = rd32((gp(g, esp) + 0x30));
        /* 46347b fsub dword ptr [esp + 0x4c] */
        const double t669 = R(t668 - (double)ldf((gp(g, esp) + 0x4c)));
        /* 46347f lea eax, [esp + 0x38] */
        eax = (uint32_t)(esp + 0x38u);
        /* 463483 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t669);
        /* 463487 fld dword ptr [ebx + 0x8] */
        const double t670 = (double)ldf((gp(g, ebx) + 0x8));
        /* 46348a fsub dword ptr [esp + 0x50] */
        const double t671 = R(t670 - (double)ldf((gp(g, esp) + 0x50)));
        /* 46348e fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t671);
        /* 463492 fld dword ptr [ebx + 0xc] */
        const double t672 = (double)ldf((gp(g, ebx) + 0xc));
        /* 463495 fsub dword ptr [esp + 0x54] */
        const double t673 = R(t672 - (double)ldf((gp(g, esp) + 0x54)));
        /* 463499 fstp dword ptr [esp + 0x40] */
        stf((gp(g, esp) + 0x40), (float)t673);
        /* 46349d call 0x44b260 */
        VCALL(sub_44b260, 0x44b260u, 0x4634a2u, 0, 1);
        /* 4634a2 cmp dword ptr [esp + 0x2c], 0x0 */
        const uint32_t t674 = rd32((gp(g, esp) + 0x2c));
        const uint32_t t675 = 0x0u;
        /* 4634a7 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 4634ab mov ecx, dword ptr [0x1a5a23c] */
        ecx = rd32(g + (uint32_t)(0x1a5a23cu));
        /* 4634b1 fld dword ptr [esp + 0xc] */
        const double t676 = (double)ldf((gp(g, esp) + 0xc));
        /* 4634b5 jne 0x4635cf */
        if (t674 != t675) {
        { const double n0_ = t676; x[0] = n0_; }
        fl_z = (uint32_t)t674 == (uint32_t)t675; fl_s = ((int32_t)(uint32_t)(t674 - t675) < 0);
        goto L_4635cf;
        }
        { const double n0_ = t676; x[0] = n0_; }
        fl_z = (uint32_t)t674 == (uint32_t)t675; fl_s = ((int32_t)(uint32_t)(t674 - t675) < 0);
        goto L_4634bb;
        L_46346b: COVX(0x46346b);
        /* 46346b mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        goto L_46346e;
        L_463452: COVX(0x463452);
        /* 463452 mov dword ptr [esp + 0x2c], eax */
        wr32((gp(g, esp) + 0x2c), eax);
        /* 463456 mov edi, esi */
        edi = esi;
        /* 463458 jmp 0x46346e */
        goto L_46346e;
        L_4632b0: COVX(0x4632b0);
        /* 4632b0 mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        /* 4632b3 mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        goto L_4632b7;
        L_463198: COVX(0x463198);
        /* 463198 mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 46319c mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 46319e mov eax, dword ptr [ebp + 0x10] */
        eax = rd32((gp(g, ebp) + 0x10));
        /* 4631a1 push edx */
        const uint32_t t677 = edx;
        esp -= 4; wr32(gp(g, esp), t677);
        /* 4631a2 push eax */
        const uint32_t t678 = eax;
        esp -= 4; wr32(gp(g, esp), t678);
        goto L_4631a3;
        L_463162: COVX(0x463162);
        /* 463162 mov esi, 0x7000 */
        esi = 0x7000u;
        /* 463167 cmp cx, si */
        const uint32_t t679 = (ecx & 0xFFFFu);
        const uint32_t t680 = (esi & 0xFFFFu);
        /* 46316a mov esi, dword ptr [ebp + 0xc] */
        esi = rd32((gp(g, ebp) + 0xc));
        /* 46316d jbe 0x463198 */
        if ((uint16_t)t679 <= (uint16_t)t680) {
        fl_z = (uint16_t)t679 == (uint16_t)t680; fl_s = ((int16_t)(uint16_t)(t679 - t680) < 0);
        goto L_463198;
        }
        fl_z = (uint16_t)t679 == (uint16_t)t680; fl_s = ((int16_t)(uint16_t)(t679 - t680) < 0);
        goto L_46316f;
        L_46315d: COVX(0x46315d);
        /* 46315d neg ecx */
        const uint32_t t681 = (uint32_t)(0u - ecx);
        ecx = t681;
        /* 46315f movzx ecx, cx */
        ecx = (ecx & 0xFFFFu);
        fl_z = t681 == 0; fl_s = ((int32_t)t681 < 0);
        goto L_463162;
        L_4635cf: COVX(0x4635cf);
        /* 4635cf fcomp qword ptr [0x904ff8] */
        const unsigned t682 = cmpcc(x[0], ldd(g + (uint32_t)(0x904ff8u)));
        /* 4635d5 fnstsw ax */
        ax_sw = X86C_FNSTSW(t682, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4635d7 test ah, 0x41 */
        /* 4635da je 0x4635e4 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_4635e4;
        }
        goto L_4635dc;
        L_4634bb: COVX(0x4634bb);
        /* 4634bb fld dword ptr [0x8af004] */
        const double t683 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 4634c1 fcom dword ptr [esi + 0x64] */
        const unsigned t684 = cmpcc(t683, (double)ldf((gp(g, esi) + 0x64)));
        /* 4634c4 fnstsw ax */
        ax_sw = X86C_FNSTSW(t684, 2u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4634c6 test ah, 0x44 */
        /* 4634c9 jp 0x4635cd */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t683; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_4635cd;
        }
        { const double n0_ = t683; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_4634cf;
        L_46346e: COVX(0x46346e);
        /* 46346e mov esi, dword ptr [ebp + 0x10] */
        esi = rd32((gp(g, ebp) + 0x10));
        goto L_463471;
        L_46316f: COVX(0x46316f);
        /* 46316f mov ecx, 0xffff8000 */
        ecx = 0xffff8000u;
        /* 463174 sub ecx, edx */
        const uint32_t t685 = (uint32_t)(ecx - edx);
        const uint32_t t686 = ecx;
        ecx = t685;
        /* 463176 mov edx, 0x8000 */
        edx = 0x8000u;
        /* 46317b sub edx, eax */
        const uint32_t t687 = (uint32_t)(edx - eax);
        const uint32_t t688 = edx;
        edx = t687;
        /* 46317d mov dword ptr [ebx + 0x34], ecx */
        wr32((gp(g, ebx) + 0x34), ecx);
        /* 463180 mov dword ptr [ebx + 0x38], edx */
        wr32((gp(g, ebx) + 0x38), edx);
        /* 463183 mov eax, 0xffff8000 */
        eax = 0xffff8000u;
        /* 463188 add ax, word ptr [edi + 0xc] */
        const uint32_t t689 = (uint32_t)(int32_t)(int16_t)((eax & 0xFFFFu) + rd16z((gp(g, edi) + 0xc)));
        eax = (eax & 0xFFFF0000u) | (((t689 & 0xFFFFu)) & 0xFFFFu);
        /* 46318c cwde  */
        eax = (uint32_t)(int32_t)(int16_t)(eax & 0xFFFFu);
        /* 46318d mov dword ptr [edi + 0xc], eax */
        wr32((gp(g, edi) + 0xc), eax);
        /* 463190 mov dword ptr [esi + 0x1c], eax */
        wr32((gp(g, esi) + 0x1c), eax);
        /* 463193 jmp 0x463198 */
        fl_z = t689 == 0; fl_s = ((int32_t)t689 < 0);
        goto L_463198;
        L_4635e4: COVX(0x4635e4);
        /* 4635e4 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 4635e8 mov ecx, dword ptr [esp + 0x38] */
        ecx = rd32((gp(g, esp) + 0x38));
        /* 4635ec mov edx, dword ptr [esp + 0x3c] */
        edx = rd32((gp(g, esp) + 0x3c));
        /* 4635f0 mov dword ptr [eax], ecx */
        wr32(gp(g, eax), ecx);
        /* 4635f2 mov ecx, dword ptr [esp + 0x40] */
        ecx = rd32((gp(g, esp) + 0x40));
        /* 4635f6 mov dword ptr [eax + 0x4], edx */
        wr32((gp(g, eax) + 0x4), edx);
        /* 4635f9 mov dword ptr [eax + 0x8], ecx */
        wr32((gp(g, eax) + 0x8), ecx);
        /* 4635fc jmp 0x4634f6 */
        goto L_4634f6;
        L_4635dc: COVX(0x4635dc);
        /* 4635dc test ecx, ecx */
        const uint32_t t690 = (ecx & ecx);
        /* 4635de je 0x4634f6 */
        if (t690 == 0) {
        fl_z = t690 == 0; fl_s = ((int32_t)t690 < 0);
        goto L_4634f6;
        }
        fl_z = t690 == 0; fl_s = ((int32_t)t690 < 0);
        goto L_4635e4;
        L_4635cd: COVX(0x4635cd);
        /* 4635cd fstp st(0) */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4635cf;
        L_4634cf: COVX(0x4634cf);
        /* 4634cf fcomp dword ptr [esi + 0x6c] */
        const unsigned t691 = cmpcc(x[0], (double)ldf((gp(g, esi) + 0x6c)));
        /* 4634d2 fnstsw ax */
        ax_sw = X86C_FNSTSW(t691, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4634d4 test ah, 0x44 */
        /* 4634d7 jp 0x4635cf */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4635cf;
        }
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_4634dd;
        L_4634f6: COVX(0x4634f6);
        /* 4634f6 fld dword ptr [esi + 0x64] */
        const double t692 = (double)ldf((gp(g, esi) + 0x64));
        /* 4634f9 fcomp qword ptr [0x9064e0] */
        const unsigned t693 = cmpcc(t692, ldd(g + (uint32_t)(0x9064e0u)));
        /* 4634ff fnstsw ax */
        ax_sw = X86C_FNSTSW(t693, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463501 test ah, 0x1 */
        /* 463504 je 0x463630 */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        goto L_463630;
        }
        goto L_46350a;
        L_4634dd: COVX(0x4634dd);
        /* 4634dd fld1  */
        /* 4634df fcomp st(1) */
        const unsigned t694 = cmpcc(1.0, x[0]);
        /* 4634e1 fnstsw ax */
        ax_sw = X86C_FNSTSW(t694, 1u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4634e3 test ah, 0x5 */
        /* 4634e6 jnp 0x4635cf */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_4635cf;
        }
        goto L_4634ec;
        L_463630: COVX(0x463630);
        /* 463630 mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 463634 or word ptr [edi + 0x4], 0x1 */
        const uint32_t t695 = (uint32_t)(int32_t)(int16_t)(rd16z((gp(g, edi) + 0x4)) | 0x1u);
        wr16((gp(g, edi) + 0x4), t695);
        /* 463639 mov ebx, dword ptr [edx] */
        ebx = rd32(gp(g, edx));
        /* 46363b mov ecx, esi */
        ecx = esi;
        /* 46363d call 0x464cc0 */
        VCALL(sub_464cc0, 0x464cc0u, 0x463642u, 0, 0);
        /* 463642 jmp 0x463681 */
        fl_z = t695 == 0; fl_s = ((int32_t)t695 < 0);
        goto L_463681;
        L_46350a: COVX(0x46350a);
        /* 46350a fld dword ptr [esi + 0x64] */
        const double t696 = (double)ldf((gp(g, esi) + 0x64));
        /* 46350d fcomp qword ptr [0x9064d8] */
        const unsigned t697 = cmpcc(t696, ldd(g + (uint32_t)(0x9064d8u)));
        /* 463513 fnstsw ax */
        ax_sw = X86C_FNSTSW(t697, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463515 test ah, 0x41 */
        /* 463518 jnp 0x463630 */
        if (par8(((ax_sw >> 8) & 0x41u))) {
        goto L_463630;
        }
        goto L_46351e;
        L_4634ec: COVX(0x4634ec);
        /* 4634ec test ecx, ecx */
        const uint32_t t698 = (ecx & ecx);
        /* 4634ee jne 0x4635cf */
        if (t698 != 0) {
        fl_z = t698 == 0; fl_s = ((int32_t)t698 < 0);
        goto L_4635cf;
        }
        fl_z = t698 == 0; fl_s = ((int32_t)t698 < 0);
        goto L_4634f4;
        L_46351e: COVX(0x46351e);
        /* 46351e mov ecx, dword ptr [esp + 0x44] */
        ecx = rd32((gp(g, esp) + 0x44));
        /* 463522 fld dword ptr [ecx + 0x4] */
        const double t699 = (double)ldf((gp(g, ecx) + 0x4));
        /* 463525 fmul dword ptr [0x1de94a4] */
        const double t700 = R(t699 * (double)ldf(g + (uint32_t)(0x1de94a4u)));
        /* 46352b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t700);
        /* 46352f fld dword ptr [esp + 0xc] */
        const double t701 = (double)ldf((gp(g, esp) + 0xc));
        /* 463533 fld dword ptr [0x1de94a0] */
        const double t702 = (double)ldf(g + (uint32_t)(0x1de94a0u));
        /* 463539 fmul dword ptr [ecx] */
        const double t703 = R(t702 * (double)ldf(gp(g, ecx)));
        /* 46353b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t703);
        /* 46353f fadd dword ptr [esp + 0xc] */
        const double t704 = R(t701 + (double)ldf((gp(g, esp) + 0xc)));
        /* 463543 fld dword ptr [ecx + 0x8] */
        const double t705 = (double)ldf((gp(g, ecx) + 0x8));
        /* 463546 fmul dword ptr [0x1de94a8] */
        const double t706 = R(t705 * (double)ldf(g + (uint32_t)(0x1de94a8u)));
        /* 46354c fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t706);
        /* 463550 fadd dword ptr [esp + 0xc] */
        const double t707 = R(t704 + (double)ldf((gp(g, esp) + 0xc)));
        /* 463554 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t707);
        /* 463558 fld dword ptr [esp + 0xc] */
        const double t708 = (double)ldf((gp(g, esp) + 0xc));
        /* 46355c fcomp dword ptr [0x9064d0] */
        const unsigned t709 = cmpcc(t708, (double)ldf(g + (uint32_t)(0x9064d0u)));
        /* 463562 fnstsw ax */
        ax_sw = X86C_FNSTSW(t709, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463564 test ah, 0x5 */
        /* 463567 jnp 0x463630 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_463630;
        }
        goto L_46356d;
        L_4634f4: COVX(0x4634f4);
        /* 4634f4 fstp st(0) */
        goto L_4634f6;
        L_46356d: COVX(0x46356d);
        /* 46356d mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 463571 test dword ptr [edx], 0x100 */
        const uint32_t t710 = (rd32(gp(g, edx)) & 0x100u);
        /* 463577 jne 0x463630 */
        if (t710 != 0) {
        fl_z = t710 == 0; fl_s = ((int32_t)t710 < 0);
        goto L_463630;
        }
        fl_z = t710 == 0; fl_s = ((int32_t)t710 < 0);
        goto L_46357d;
        L_46357d: COVX(0x46357d);
        /* 46357d fld dword ptr [0x9064cc] */
        const double t711 = (double)ldf(g + (uint32_t)(0x9064ccu));
        /* 463583 fcomp dword ptr [esi + 0x64] */
        const unsigned t712 = cmpcc(t711, (double)ldf((gp(g, esi) + 0x64)));
        /* 463586 fnstsw ax */
        ax_sw = X86C_FNSTSW(t712, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463588 test ah, 0x41 */
        /* 46358b jnp 0x46359d */
        if (par8(((ax_sw >> 8) & 0x41u))) {
        goto L_46359d;
        }
        goto L_46358d;
        L_46359d: COVX(0x46359d);
        /* 46359d mov eax, ecx */
        eax = ecx;
        /* 46359f mov ecx, 0x1de94a0 */
        ecx = 0x1de94a0u;
        /* 4635a4 call 0x77fba0 */
        VCALL(sub_77fba0, 0x77fba0u, 0x4635a9u, 0, 1);
        /* 4635a9 fcomp dword ptr [0x9064d0] */
        const unsigned t713 = cmpcc(x[0], (double)ldf(g + (uint32_t)(0x9064d0u)));
        /* 4635af fnstsw ax */
        ax_sw = X86C_FNSTSW(t713, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4635b1 test ah, 0x5 */
        /* 4635b4 jp 0x463601 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_463601;
        }
        goto L_4635b6;
        L_46358d: COVX(0x46358d);
        /* 46358d fld dword ptr [0x9064c8] */
        const double t714 = (double)ldf(g + (uint32_t)(0x9064c8u));
        /* 463593 fcomp dword ptr [esi + 0x64] */
        const unsigned t715 = cmpcc(t714, (double)ldf((gp(g, esi) + 0x64)));
        /* 463596 fnstsw ax */
        ax_sw = X86C_FNSTSW(t715, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463598 test ah, 0x1 */
        /* 46359b jne 0x463601 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        goto L_463601;
        }
        goto L_46359d;
        L_463601: COVX(0x463601);
        /* 463601 xor ebx, ebx */
        ebx = 0u;
        /* 463603 mov ecx, esi */
        ecx = esi;
        /* 463605 call 0x464cc0 */
        VCALL(sub_464cc0, 0x464cc0u, 0x46360au, 0, 0);
        /* 46360a fld dword ptr [0x8af004] */
        const double t716 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 463610 mov ecx, dword ptr [ebp + 0x10] */
        ecx = rd32((gp(g, ebp) + 0x10));
        /* 463613 fcomp dword ptr [ecx + 0x64] */
        const unsigned t717 = cmpcc(t716, (double)ldf((gp(g, ecx) + 0x64)));
        /* 463616 fnstsw ax */
        ax_sw = X86C_FNSTSW(t717, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 463618 test ah, 0x5 */
        /* 46361b jp 0x463681 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_463681;
        }
        goto L_46361d;
        L_4635b6: COVX(0x4635b6);
        /* 4635b6 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 4635ba or word ptr [edi + 0x4], 0x1 */
        const uint32_t t718 = (uint32_t)(int32_t)(int16_t)(rd16z((gp(g, edi) + 0x4)) | 0x1u);
        wr16((gp(g, edi) + 0x4), t718);
        /* 4635bf mov ebx, dword ptr [eax] */
        ebx = rd32(gp(g, eax));
        /* 4635c1 mov ecx, esi */
        ecx = esi;
        /* 4635c3 call 0x464cc0 */
        VCALL(sub_464cc0, 0x464cc0u, 0x4635c8u, 0, 0);
        /* 4635c8 jmp 0x463681 */
        fl_z = t718 == 0; fl_s = ((int32_t)t718 < 0);
        goto L_463681;
        L_46361d: COVX(0x46361d);
        /* 46361d mov ecx, dword ptr [esp + 0x24] */
        ecx = rd32((gp(g, esp) + 0x24));
        /* 463621 mov edx, dword ptr [ebp + 0xc] */
        edx = rd32((gp(g, ebp) + 0xc));
        /* 463624 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 463627 call 0x464c70 */
        VCALL(sub_464c70, 0x464c70u, 0x46362cu, 0, 0);
        /* 46362c mov ebx, ecx */
        ebx = ecx;
        /* 46362e jmp 0x463685 */
        goto L_463685;
    
out:
    VX86C_EPILOGUE
}
#undef wr32
#undef wr16
#undef stf
#undef std_
static __attribute__((noinline)) void *vnh_461f10(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x461F10U; MARK(SELF);
    if (pc24(s)) vbody_461f10(s, g, SELF, 1); else vbody_461f10(s, g, SELF, 0);
    return memory;
}
void *sub_461f10(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_hunt;
    if (!m_ || !(sa2v_hunt_mask & 8)) return tsx_461f10(state, pc, memory);   /* key off: one load, a test, a tail branch */
    HU_ENT(3); HU_COUNT();
#if !defined(__arm__)
    if (m_ == 4) return hu_lock((u8 *)state, pc, (u8 *)memory, nh_461f10, tsx_461f10);
#endif
    if (m_ & 2) return hu_verify((u8 *)state, pc, (u8 *)memory, vnh_461f10, nh_461f10, hut_461f10);
    return nh_461f10(state, pc, memory);
}
