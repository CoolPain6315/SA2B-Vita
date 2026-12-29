/* sa2v_sortdisp.c: exact native of the sorted display 0x470D20 (sortdisp helper, 2026-10-30, branch sortdisp from rc24
 * 737c017; generator tools/sortdisp/gen.sh).
 *
 * Why (host, sa2v-dl2 tools/dlprobe, build/dl/logs/t2-18.log; PERFORMANCE.md 2026-10-30 12:00): on Dry Lagoon (stage 18)
 * 0x470D20 is called twice a frame from the list walk 0x470010 with ~120 entries each; its self time is 214 us per call
 * pair on the host (City Escape ~1 us: its list is empty there). It counts the list, allocates two arrays (keys, task
 * pointers) through the game's allocator [[0x1D19CAC]] (+ memset 0x7ACDE0), computes one key per entry with njCalcPoint
 * 0x426CC0, sorts with a cocktail sort (forward and backward passes, 4-entry unrolled, strict "less" swaps, float keys
 * through FLD / FCOMPP / FNSTSW, so a NaN never swaps and every key copy is an FLD / FSTP pair), then calls each task's
 * display callback [task + 20h] (0x471118) and 0x46FA10 for tasks with [task + 0Ch] != 0, and frees both arrays.
 *
 * What: the WHOLE function, every path, translated by x86c (tools/x87sem/x86c, unchanged) from the game executable with
 * X86C_FNSTSW_STATE=1, the x87 semantics of sa2v_collresp2.c / sa2v_collnat.c (FCOMPP + FNSTSW with the translated
 * code's status-word image, written to the state's C0 / C2 / C3 bytes), except float moves: every FLD m32 value here is
 * only compared or stored back by FSTP m32, and the translated code moves those 32 bits unchanged (LLVM folds its
 * fpext / fptrunc pair; host difftest with injected signalling-NaN keys: the translation does NOT quiet them, where
 * the x87 would), so gen.sh makes each such store a raw word copy of the loaded bits (no stf / ldf left). Every guest call (allocator, memset, njCalcPoint,
 * callbacks, 0x46FA10, free) is made through the state in the same order with the same registers and stack; memset
 * takes sa2v_collresp2.c's proven REP STOSD direct path when it applies. No skipped work, every guest store in order.
 * Not reproduced (dead after the return, as in the other x86c natives): FOP/FIP, the tag word, the integer flags, x87
 * register slots above TOP, the translated code's preemption checks (a scheduling point, not guest state).
 *
 * Key: run.cfg sort_disp= (host env SA2V_SORT_DISP), default 0 = the translated function (linked renamed tsx_470d20):
 * one load and a branch per call. 1 = the native. 2 = verify (hardware and host), per call:
 *   a. the native runs in a SANDBOX from the entry state: allocator calls return scratch arrays below the stack, free /
 *      callbacks / 0x46FA10 are not called (logged); memset and njCalcPoint (pure) are real; every call is logged
 *      (return address, target, hashes of the eight registers, of SW + the x87 flag bytes, of the stack window [ESP,
 *      entry ESP + 4) and, at the first callback and the frees, of both arrays; array pointers are compared relative
 *      to their array);
 *   b. the state block and the stack window are restored and the TRANSLATED function runs for real (the game continues
 *      with it, so a verify run is rc22 behaviour): a second copy of the translated object (vsx_470d20) whose outgoing
 *      calls go through logging shims (sdv_*), each compared with the sandbox's log entry;
 *   c. the final registers and frame are compared; SORTDISP line: calls, verified, mismatches (field mask, first
 *      entry), skipped (list > 512 entries, no stack room, or nested). Callers' scratch registers that a faked call
 *      would leave (ECX / EDX after the allocator, a callback, a free; SW after the first callback) are masked.
 * 3 = the stable merge sort in place of the cocktail (see "sort_disp=3" below; NaN keys: the exact sort). Verify (2) also
 * checks the merge path on every call: the cocktail's final order vs the merge sort of the same arrays (field 17).
 * Live A/B (ab_live): sort_disp 0/1/3. */
#include "sa2v_relax.h"
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
extern int sa2v_obj_world __attribute__((weak));
extern uint8_t sa2v_ow_p3_pend __attribute__((weak));
int sa2v_ow_pre(const uint8_t *g, uint32_t task, uint32_t tgt) __attribute__((weak));
void sa2v_ow_post(const uint8_t *g) __attribute__((weak));
void sa2v_ow_flush_mid(const uint8_t *g) __attribute__((weak));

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
static inline float f32_of(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static inline double ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }
static inline void std_(u8 *p, double v) { memcpy(p, &v, 8); }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }
/* parity of the low 8 bits (x86 PF after TEST AH, imm): 1 when the count of set bits is odd */
static inline int par8(uint32_t v) { v ^= v >> 4; return (int)((0x6996u >> (v & 0xFu)) & 1u); }
/* FCOM/FUCOM condition codes as FNSTSW leaves them in AX (C0 0100h, C2 0400h, C3 4000h) */
static inline unsigned cmpcc(double a, double b) {   /* (quiet compares only: one VCMP + VMRS on the Vita) */
    if (__builtin_isless(a, b)) return 0x0100u;
    if (__builtin_isgreater(a, b)) return 0u;
    return __builtin_isunordered(a, b) ? 0x4500u : 0x4000u;
}
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
/* (no x87 arithmetic in 0x470D20: R() is never used; kept so the generated wrapper has its usual shape) */
#define R(x) (x)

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
    uint32_t fcc_last = 0xFFFFFFFFu, sticky_ = X86C_STICKY(); (void)sticky_;
#define X86C_EPILOGUE \
    X86C_FLUSH_CC(); \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top_out << 11)); memcpy(s + N_SW, &sw_, 2); }
/* Remill state outside offsets_*.h (as sa2v_collresp2.c): the x87 status flags FCOM sets and FNSTSW copies
 * (FPUStatusFlags, bytes c0 1, c1 3, c2 5, c3 7, pe 9, ue 11, oe 13, ze 15, de 17, ie 19, 32 bytes before the FXSAVE area) */
#define N_SWF (N_CW - 32)
_Static_assert(N_SWF == (N_ST0 & ~15) + 256, "x87 status flags follow the x87 stack and MMX");
/* FCOM/FUCOM (condition codes fcc as cmpcc gives them) + FNSTSW: the image = B/ES/SF of the status word, the codes, the
 * flags (C1 and the exception flags as the state holds them), TOP; the image is also the new status word. Same result as
 * sa2v_collresp2.c's macro, but the state's C0 / C2 / C3 bytes are written back only before a call and at the return
 * (x87_flush), and the flag bytes are read once at entry and after each call (x87_sticky): nothing reads or writes them
 * in between (the sort makes no call), and the compiler could not keep them in registers across the guest stores. */
#define X86C_STICKY() ({ const u8 *f_ = s + N_SWF; \
        (uint32_t)((f_[3] & 1u) << 9 | (f_[9] & 1u) << 5 | (f_[11] & 1u) << 4 | (f_[13] & 1u) << 3 | (f_[15] & 1u) << 2 | \
                   (f_[17] & 1u) << 1 | (f_[19] & 1u)); })
#define X86C_FNSTSW(fcc, d) ({ \
        const unsigned c_ = (fcc); fcc_last = c_; \
        const uint32_t i_ = (swbase & 0x80C0u) | c_ | sticky_; \
        swbase = i_; i_ | (((top0 - (d)) & 7u) << 11); })
#define X86C_FLUSH_CC() do { if (fcc_last != 0xFFFFFFFFu) { u8 *f_ = s + N_SWF; \
        f_[1] = (u8)((fcc_last >> 8) & 1u); f_[5] = (u8)((fcc_last >> 10) & 1u); f_[7] = (u8)((fcc_last >> 14) & 1u); \
        fcc_last = 0xFFFFFFFFu; } } while (0)

/* memset 0x7ACDE0 without the guest call: sa2v_collresp2.c's mset_direct (difftested there against the translated CRT):
 * n % 4 == 0, n >= 4, dst % 4 == 0, not (value 0 and n >= 100h) (the SSE path): PUSH EDI ([A-8]), REP STOSD of the byte
 * times 01010101h, EAX = [ESP + 8] = dst, ECX = 0, EDX = n & 3 = 0. Anything else: the guest call. */
static inline int mset_direct(u8 *g, uint32_t a, uint32_t ret, uint32_t *eax, uint32_t *ecx, uint32_t *edx, uint32_t edi) {
    const uint32_t d = rd32(g + a), c = g[a + 4u], n = rd32(g + a + 8u);
    if (n < 4u || (n & 3u) || (d & 3u) || (c == 0 && n >= 0x100u)) return 0;
    wr32(g + a - 4u, ret); wr32(g + a - 8u, edi);
    memset(g + d, (int)c, n);
    *eax = d; *ecx = 0; *edx = 0;
    return 1;
}

int sa2v_sort_disp;   /* run.cfg sort_disp= (main.c) / host env SA2V_SORT_DISP: 1 = native, 2 = verify */
void *__remill_function_call(void *, uint32_t, void *);
#if defined(__has_include)
#  if __has_include("sa2v_glue.h")
#    include "sa2v_glue.h"
#    define SD_CALLI_DISPATCH(s, tgt, g) SA2V_CALLI_DM((s), (tgt), (g))
#  endif
#endif
#ifndef SD_CALLI_DISPATCH
#  define SD_CALLI_DISPATCH(s, tgt, g) __remill_function_call((s), (tgt), (g))
#endif
gfn tsx_470d20, vsx_470d20;   /* the translated function (renamed), and its logging copy (verify) */
extern int sa2v_objd, sa2v_objd_nowrap;   /* sa2v_objd.c (native object display, branch native-objdisp) */
int sa2v_objd_run(void *state, void *memory, uint32_t target, uint32_t E0);
extern int sa2v_bfly_nat; int sa2v_bfly_run(void *state, void *memory, uint32_t E0);   /* sa2v_bfly.c (branch ov26-bfly) */
extern unsigned sa2v_bfly_acc_nv __attribute__((weak)); extern int sa2v_bfly_defer_ok __attribute__((weak)); void sa2v_bfly_flush(void *state, void *memory) __attribute__((weak));
extern int sa2v_rv2i __attribute__((weak)), sa2v_rv2i_win __attribute__((weak)); void sa2v_rv2i_flush(void) __attribute__((weak));   /* sa2v_nce.c rv2i */
#define RV2I_ON() __builtin_expect(&sa2v_rv2i != NULL && sa2v_rv2i != 0, 0)
static volatile int sd_sb;    /* 1 while the native runs in the verify sandbox */
static int sd_sb_call(u8 *s, u8 *g, uint32_t va, int ind);
static void sd_sb_mergecheck(const u8 *g);

/* the state as a callee sees it: registers, SW (TOP at the call), ESP - 4 and the return address */
#define SD_SYNC(ret, d0) do { \
        X86C_FLUSH_CC(); \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
    } while (0)
#define SD_RELOAD(d1) do { \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
        sticky_ = X86C_STICKY(); \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
/* call fn (guest va) with d0 x87 values in ST0.. on the way in and d1 on the way out */
#define MTXD_NEED_R24
#include "sa2v_mtxdirect.h"   /* run.cfg mtx_direct= bit 4: 0x426CC0 at 0x470E11 as a direct call */
#define CALL(fn, va, ret, d0, d1) do { \
        if (__builtin_expect(sd_sb, 0)) { SD_SYNC(ret, d0); if (sd_sb_call(s, g, (va), 0)) { SD_RELOAD(d1); break; } } \
        MTXD_HOOK(4, va, ret, d0, d1, !sd_sb) \
        if ((va) == 0x7acde0u && (d0) == 0 && mset_direct(g, esp, (ret), &eax, &ecx, &edx, edi)) break;   /* memset */ \
        SD_SYNC(ret, d0); fn(s, (va), g); MARK(SELF); SD_RELOAD(d1); \
        MTXD_POST(4) \
    } while (0)
extern int sa2v_ne_prof; uint64_t sa2v_ne_prof_now(void); void sa2v_ne_prof_note(unsigned slot, uint32_t va, int native, uint64_t dt); uint32_t sa2v_ne_prof_d0(void); unsigned sa2v_ne_prof_cls(unsigned slot, uint32_t d0);   /* sa2v_ne.c (run.cfg ne_prof=1) */
/* indirect call (allocator, callbacks, free): through the runtime's dispatcher, as the translated code */
#define CALLI(tv, ret, d0, d1) do { \
        const uint32_t tgt_ = (tv); \
        if (__builtin_expect(sd_sb, 0)) { SD_SYNC(ret, d0); if (sd_sb_call(s, g, tgt_, 1)) { SD_RELOAD(d1); break; } } \
        if (__builtin_expect(sa2v_ne_prof, 0)) { const uint32_t pd0_ = sa2v_ne_prof_d0(); const uint64_t pt0_ = sa2v_ne_prof_now(); SD_SYNC(ret, d0); __remill_function_call(s, tgt_, g); { const uint64_t pdt_ = sa2v_ne_prof_now() - pt0_; sa2v_ne_prof_note(sa2v_ne_prof_cls(2, pd0_), tgt_, 0, pdt_); } MARK(SELF); SD_RELOAD(d1); break; }   /* pk3p: NEPROF "sort" rows */ \
        SD_SYNC(ret, d0); __remill_function_call(s, tgt_, g); MARK(SELF); SD_RELOAD(d1); \
    } while (0)

/* ---- verify (sort_disp=2) ---- */
enum { SD_MAXN = 512, SD_MAXR = 3 * SD_MAXN + 16, SD_SB = 4096, SD_WLO = 0x800, SD_WHI = 0x40,
       SD_SLOT = 4 * SD_MAXN + 64 };
typedef struct { uint32_t ret, va, cb, rh, xh, wh, bh; } sd_rec;   /* (hashes: 28 bytes an entry, ~43 KB of .bss) */
typedef struct { uint32_t a[2], sz[2]; unsigned nrec, ncb; } sd_side;
static sd_rec sd_log[SD_MAXR];
static sd_side sd_N, sd_V;          /* N = the native in the sandbox, V = the translated function (real run) */
static uint32_t sd_e0, sd_scr;      /* entry ESP; the sandbox's scratch arrays (guest, below the stack) */
static int sd_von;                  /* 1 while vsx_470d20 runs (its shims log) */
static uint32_t sd_vsize, sd_vret;  /* the allocator call in flight (shim) */
static unsigned sd_bad;             /* this call's mismatch fields */
static int sd_bad_rec;              /* this call's first mismatching log entry */
static uint32_t sd_calls, sd_ver, sd_mism, sd_skip, sd_mfield, sd_recs, sd_maxn, sd_first = 0xFFFFFFFFu, sd_first_rec;
static const unsigned sd_ro[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};

static inline uint32_t sd_fnv(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }
/* a value that points into (or one past) an array: its array and offset, so the sandbox's scratch arrays and the real
 * run's heap arrays compare equal */
static inline uint32_t sd_norm(const sd_side *d, uint32_t v) {
    for (unsigned k = 0; k < 2; k++)
        if (d->sz[k] && v - d->a[k] <= d->sz[k] + 4u) return 0xA5000000u + (k << 20) + (v - d->a[k]);
    if (d->sz[0] && d->sz[1]) {   /* the distance between the arrays (the sort's EDX / EBX: pointer array - key array) */
        if (v == d->a[1] - d->a[0]) return 0xA5F00001u;
        if (v == d->a[0] - d->a[1]) return 0xA5F00002u;
    }
    return v;
}
/* the arrays a log entry hashes: at the first callback (sorted), free 1 (both) and free 2 (the pointer array; the key
 * array is free there), the early free 0x470DE6 (the key array) */
static unsigned sd_bmask(uint32_t ret, unsigned ncb) {
    switch (ret) {
    case 0x47111Au: return ncb ? 0u : 3u;
    case 0x471159u: return 3u;
    case 0x471177u: return 2u;
    case 0x470DE6u: return 1u;
    default: return 0u;
    }
}
/* registers a faked call leaves undefined that the function never reads before writing (bits: 1 ECX, 2 EDX) */
static unsigned sd_rmask(uint32_t ret, unsigned ncb) {
    switch (ret) {
    case 0x470D86u: case 0x470DBCu: return 6u;   /* after the allocator */
    case 0x470DA6u: return 2u;                   /* ECX: memset's */
    case 0x47111Au: return ncb ? 6u : 4u;        /* after the previous callback / 0x46FA10; the first: EDX = the sort's
                                                    last array pointer (may lie outside both arrays) */
    case 0x47112Bu: return 6u;                   /* after the callback */
    case 0x471177u: return 4u;                   /* EDX: free 1's */
    default: return 0u;
    }
}
static void sd_take(sd_side *d, const u8 *s, const u8 *g, uint32_t va, sd_rec *c) {
    const uint32_t esp = rd32(s + N_ESP);
    c->ret = rd32(g + esp); c->va = va; c->cb = d->ncb ? 1u : 0u;
    const unsigned rm = sd_rmask(c->ret, d->ncb);
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < 8; i++) h = sd_fnv(h, (rm >> i & 1u) ? 0u : sd_norm(d, rd32(s + sd_ro[i])));
    c->rh = h;
    h = 2166136261u;
    if (!d->ncb && c->ret != 0x47112Bu) {   /* SW and the x87 flag bytes, until the first callback */
        h = sd_fnv(h, rd16z(s + N_SW));
        for (unsigned i = 0; i < 20; i++) h = sd_fnv(h, s[N_SWF + i]);
    }
    c->xh = h;
    h = 2166136261u;
    if (esp <= sd_e0 && sd_e0 - esp < 0x400u) for (uint32_t a = esp; a < sd_e0 + 4u; a += 4) h = sd_fnv(h, sd_norm(d, rd32(g + a)));
    else h = esp;
    c->wh = h;
    h = 2166136261u;
    const unsigned bm = sd_bmask(c->ret, d->ncb);
    for (unsigned k = 0; k < 2; k++)
        if ((bm >> k & 1u) && d->sz[k] && d->sz[k] <= SD_SLOT) for (uint32_t o = 0; o < d->sz[k]; o += 4) h = sd_fnv(h, rd32(g + d->a[k] + o));
    c->bh = h;
    if (c->ret == 0x47111Au) d->ncb++;
}
/* mismatch fields: 0 registers (masked as sd_rmask), 8 return address / target, 9 SW + x87 flag bytes, 11 stack window,
 * 12 arrays, 13 log length, 14 final registers, 15 final frame, 16 final x87 (no-call path) */
static unsigned sd_cmp(const sd_rec *a, const sd_rec *b) {
    unsigned bad = 0;
    if (a->rh != b->rh) bad |= 1u;
    if (a->ret != b->ret || a->va != b->va || a->cb != b->cb) bad |= 1u << 8;
    if (a->xh != b->xh) bad |= 1u << 9;
    if (a->wh != b->wh) bad |= 1u << 11;
    if (a->bh != b->bh) bad |= 1u << 12;
    return bad;
}
static void sd_note(int rec, unsigned bad) {
    if (!bad) return;
    if (!sd_bad) sd_bad_rec = rec;
    sd_bad |= bad;
}

/* the sandbox's calls (the native with sd_sb set; state as SD_SYNC left it): logged; memset and njCalcPoint are made
 * (return 0); the allocator returns a scratch array, free / callbacks / 0x46FA10 are skipped (return 1) */
static int sd_sb_call(u8 *s, u8 *g, uint32_t va, int ind) {
    sd_rec tmp, *c = sd_N.nrec < SD_MAXR ? &sd_log[sd_N.nrec] : &tmp;
    sd_take(&sd_N, s, g, va, c); sd_N.nrec++;
    if (c->ret == 0x47111Au && !c->cb) sd_sb_mergecheck(g);   /* the cocktail's result vs the merge path */
    if (!ind && va != 0x46FA10u) return 0;
    const uint32_t esp = rd32(s + N_ESP);
    if (c->ret == 0x470D70u || c->ret == 0x470DA6u) {
        const unsigned k = c->ret == 0x470DA6u;
        const uint32_t size = rd32(g + esp + 4u), a = sd_scr + k * SD_SLOT;
        sd_N.a[k] = a; sd_N.sz[k] = size <= SD_SLOT - 16u ? size : 0;
        wr32(s + N_EAX, size <= SD_SLOT - 16u ? a : 0u);
    }
    wr32(s + N_ESP, esp + 4u);   /* the callee's RET */
    return 1;
}
/* the logging copy's calls (vsx_470d20: its __remill_function_call, sub_46fa10, sub_7acde0, sub_426cc0 renamed to these) */
static void sd_vpre(void *s_, void *g_, uint32_t va) {
    const u8 *s = s_, *g = g_;
    if (!sd_von) return;
    sd_rec v; sd_take(&sd_V, s, g, va, &v);
    const unsigned i = sd_V.nrec++;
    if (i < sd_N.nrec && i < SD_MAXR) sd_note((int)i, sd_cmp(&sd_log[i], &v)); else sd_note((int)i, 1u << 13);
    sd_vret = v.ret; sd_vsize = rd32(g + rd32(s + N_ESP) + 4u);
}
static void sd_vpost(void *s_) {
    const u8 *s = s_;
    if (!sd_von || (sd_vret != 0x470D70u && sd_vret != 0x470DA6u)) return;
    const unsigned k = sd_vret == 0x470DA6u;
    sd_V.a[k] = rd32(s + N_EAX); sd_V.sz[k] = sd_vsize <= SD_SLOT - 16u ? sd_vsize : 0;
    sd_vret = 0;
}
void *sa2v_sd_function_call_(void *s, uint32_t pc, void *g) { sd_vpre(s, g, pc); void *r = __remill_function_call(s, pc, g); sd_vpost(s); return r; }
gfn sub_46fa10, sub_7acde0, sub_426cc0;
void *sdv_46fa10(void *s, uint32_t pc, void *g) { sd_vpre(s, g, 0x46FA10u); return sub_46fa10(s, pc, g); }
void *sdv_7acde0(void *s, uint32_t pc, void *g) { sd_vpre(s, g, 0x7ACDE0u); return sub_7acde0(s, pc, g); }
#if !defined(__arm__)
/* host capture (env SA2V_SORTDISP_CAP=file, with sort_disp=2): the list and the real keys of sampled calls, for the
 * replay difftest (tools/sortdisp/sd_diff.c): per call "SDC1", node count, per node {pointer, [+20h], [+0Ch], [+34h]},
 * key count, the keys (njCalcPoint's output word 2, [ESP + 34h] after the push, which the function stores) */
static FILE *sd_cap; static uint32_t sd_capn, sd_capk, sd_capkey[SD_MAXN];
#endif
void *sdv_426cc0(void *s, uint32_t pc, void *g) {
    sd_vpre(s, g, 0x426CC0u);
#if !defined(__arm__)
    const uint32_t out = rd32((u8 *)s + N_EDX);
#endif
    void *r = sub_426cc0(s, pc, g);
#if !defined(__arm__)
    if (sd_cap && sd_von && sd_capk < SD_MAXN) sd_capkey[sd_capk++] = rd32((u8 *)g + out + 8u);
#endif
    return r;
}

/* ---- sort_disp=3: the sort as a stable merge sort (Jast/lead ruling 2026-10-30: result-identical) ----
 * Strict-less adjacent swaps make the cocktail sort stable, so for keys without NaN (a total preorder; +0 == -0 and, under
 * the Vita's flush-to-zero, denormals == 0, as the cocktail's own VFP compares see them) its final permutation is the
 * stable sort's. Pre-scan: any NaN key -> the exact x86c sort runs (sort_disp=1 path). Guest-visible results identical: both
 * arrays (keys moved as raw words with their task pointers), every guest call and its arguments, callee-saved registers,
 * the return. Not reproduced (dead): the sort's leftovers in EAX / EDX / EBP, the C0-C3 codes / SW image of its last FCOMPP,
 * the frame slots [ESP + 10h / 18h / 1Ch] (below the returned ESP). Host scratch (the original has no guest scratch). */
enum { SD_FMAX = 2048 };
static uint32_t sd_fk[SD_FMAX], sd_fp[SD_FMAX], sd_tk[SD_FMAX], sd_tp[SD_FMAX];
static uint32_t sd_fast_n, sd_fast_nan, sd_mver, sd_mmism, sd_mnan;
/* ties in the final order (adjacent equal keys; +0 == -0): pairs, and calls with at least one (merge path and verify) */
static uint32_t sd_tie_pairs, sd_tie_calls;
static void sd_count_ties(const uint32_t *k, uint32_t n) {
    uint32_t t = 0;
    for (uint32_t i = 1; i < n; i++) t += f32_of(k[i - 1]) == f32_of(k[i]);
    sd_tie_pairs += t; sd_tie_calls += t != 0;
}
static inline int sd_isnan(uint32_t u) { return (u & 0x7FFFFFFFu) > 0x7F800000u; }
static inline int sd_lt(uint32_t a, uint32_t b) { return f32_of(a) < f32_of(b); }   /* (no NaN: a plain VFP compare) */
/* stable: insertion runs of 16 (shift while strictly less), then merges that take the right element only when strictly less */
static void sd_msort(uint32_t *k, uint32_t *p, uint32_t n) {
    for (uint32_t b = 0; b < n; b += 16) {
        const uint32_t e = b + 16 < n ? b + 16 : n;
        for (uint32_t i = b + 1; i < e; i++) {
            const uint32_t kk = k[i], pp = p[i]; uint32_t j = i;
            while (j > b && sd_lt(kk, k[j - 1])) { k[j] = k[j - 1]; p[j] = p[j - 1]; j--; }
            k[j] = kk; p[j] = pp;
        }
    }
    uint32_t *sk = k, *sp = p, *dk = sd_tk, *dp = sd_tp;
    for (uint32_t w = 16; w < n; w *= 2) {
        for (uint32_t lo = 0; lo < n; lo += 2 * w) {
            const uint32_t mid = lo + w < n ? lo + w : n, hi = lo + 2 * w < n ? lo + 2 * w : n;
            uint32_t i = lo, j = mid, o = lo;
            while (i < mid && j < hi) { if (sd_lt(sk[j], sk[i])) { dk[o] = sk[j]; dp[o++] = sp[j++]; } else { dk[o] = sk[i]; dp[o++] = sp[i++]; } }
            while (i < mid) { dk[o] = sk[i]; dp[o++] = sp[i++]; }
            while (j < hi) { dk[o] = sk[j]; dp[o++] = sp[j++]; }
        }
        uint32_t *t = sk; sk = dk; dk = t; t = sp; sp = dp; dp = t;
    }
    if (sk != k) { memcpy(k, sk, 4u * n); memcpy(p, sp, 4u * n); }
}
/* at 0x470E2B (keys at kb, task pointers at pb, n entries): 1 = sorted here (continue at 0x471106), 0 = run the cocktail */
static int sd_sort_fast(u8 *g, uint32_t kb, uint32_t pb, uint32_t n) {
    if (n < 2 || n > SD_FMAX) return 0;
    for (uint32_t i = 0; i < n; i++) { sd_fk[i] = rd32(g + kb + 4u * i); if (sd_isnan(sd_fk[i])) { sd_fast_nan++; return 0; } }
    for (uint32_t i = 0; i < n; i++) sd_fp[i] = rd32(g + pb + 4u * i);
    sd_msort(sd_fk, sd_fp, n); sd_count_ties(sd_fk, n);
    for (uint32_t i = 0; i < n; i++) { wr32(g + kb + 4u * i, sd_fk[i]); wr32(g + pb + 4u * i, sd_fp[i]); }
    sd_fast_n++;
    return 1;
}
/* verify (sort_disp=2) of the merge path: the sandbox's arrays before the cocktail (copied at 0x470E2B) are merge-sorted
 * on the host and compared with the cocktail's result at the first callback (field 17); NaN keys: counted, not compared */
static uint32_t sd_vk[SD_FMAX], sd_vp[SD_FMAX], sd_vn, sd_vkb, sd_vpb; static int sd_vpre_ok;
static void sd_sb_presort(const u8 *g, uint32_t kb, uint32_t pb, uint32_t n) {
    sd_vpre_ok = n >= 2 && n <= SD_FMAX; sd_vn = n; sd_vkb = kb; sd_vpb = pb;
    if (!sd_vpre_ok) return;
    for (uint32_t i = 0; i < n; i++) { sd_vk[i] = rd32(g + kb + 4u * i); sd_vp[i] = rd32(g + pb + 4u * i); }
}
static void sd_sb_mergecheck(const u8 *g) {
    if (!sd_vpre_ok) return;
    sd_vpre_ok = 0;
    for (uint32_t i = 0; i < sd_vn; i++) if (sd_isnan(sd_vk[i])) { sd_mnan++; return; }
    sd_msort(sd_vk, sd_vp, sd_vn); sd_count_ties(sd_vk, sd_vn);
    sd_mver++;
    for (uint32_t i = 0; i < sd_vn; i++)
        if (sd_vk[i] != rd32(g + sd_vkb + 4u * i) || sd_vp[i] != rd32(g + sd_vpb + 4u * i)) { sd_mmism++; sd_note(-3, 1u << 17); return; }
}
#define SD_SORT_HOOK(fast) do { \
        if (fast) { if (sd_sort_fast(g, rd32(gp(g, esp) + 0x14), ebx, rd32(gp(g, esp) + 0x20))) goto L_471106; } \
        else if (__builtin_expect(sd_sb, 0)) sd_sb_presort(g, rd32(gp(g, esp) + 0x14), ebx, rd32(gp(g, esp) + 0x20)); \
    } while (0)

static void *nh_470d20(void *state, uint32_t pc, void *memory);
static void *nh3_470d20(void *state, uint32_t pc, void *memory);
static __attribute__((noinline)) void *sd_verify(u8 *s, uint32_t pc, u8 *g) {
    static u8 S0[SD_SB], SN[SD_SB], W0[SD_WLO + SD_WHI];
    static int busy;
    if (busy) { sd_skip++; return tsx_470d20(s, pc, g); }   /* nested (a callback reaching 0x470D20 again) */
    const uint32_t e0 = rd32(s + N_ESP), head = rd32(s + N_EAX);
    uint32_t p = head, n = 0, steps = 0;
    do { if (rd32(g + p + 0x20u) && rd32(g + p + 0x34u)) n++; p = rd32(g + p); } while (p != head && ++steps < 100000u);
    const uint32_t scr = (e0 - 0x1000u - 2u * SD_SLOT) & ~15u, lim = rd32(g + rd32(s + N_FSB) + 8u);   /* TEB StackLimit */
    if (p != head || n > SD_MAXN || scr < lim + 0x100u) { sd_skip++; return tsx_470d20(s, pc, g); }
    busy = 1;
    if (n > sd_maxn) sd_maxn = n;
    memcpy(S0, s, SD_SB); memcpy(W0, g + e0 - SD_WLO, SD_WLO + SD_WHI);
    memset(&sd_N, 0, sizeof sd_N); sd_e0 = e0; sd_scr = scr; sd_bad = 0; sd_bad_rec = -1; sd_vpre_ok = 0;
#if !defined(__arm__)
    const int cap = sd_cap && (sd_ver % 3u) == 0 && sd_capn < 3000u;   /* (every third: both calls of a frame) */
    if (cap) {   /* the list as the call sees it */
        fwrite("SDC1", 1, 4, sd_cap); uint32_t m = 0; p = head; do { m++; p = rd32(g + p); } while (p != head);
        fwrite(&m, 4, 1, sd_cap);
        p = head; do { const uint32_t w[4] = {p, rd32(g + p + 0x20u), rd32(g + p + 0x0Cu), rd32(g + p + 0x34u)}; fwrite(w, 4, 4, sd_cap); p = rd32(g + p); } while (p != head);
    }
    sd_capk = 0;
#endif
    sd_sb = 1; nh_470d20(s, pc, g); sd_sb = 0;
    memcpy(SN, s, SD_SB);
    uint32_t fn_ = 2166136261u, fv = 2166136261u;
    for (uint32_t a = e0 - 0x34u; a < e0 + 4u; a += 4) fn_ = sd_fnv(fn_, sd_norm(&sd_N, rd32(g + a)));
    memcpy(s, S0, SD_SB); memcpy(g + e0 - SD_WLO, W0, SD_WLO + SD_WHI);
    memset(&sd_V, 0, sizeof sd_V); sd_von = 1;
    void *r = vsx_470d20(s, pc, g);
    sd_von = 0;
    if (sd_V.nrec != sd_N.nrec) sd_note((int)sd_V.nrec, 1u << 13);
    const unsigned fm = sd_N.nrec ? 0x78u : 0xFFu;   /* EBX EBP ESI EDI (+ EAX ECX EDX without calls), ESP below */
    for (unsigned i = 0; i < 8; i++)
        if ((i == 7 || (fm >> i & 1u)) && sd_norm(&sd_N, rd32(SN + sd_ro[i])) != sd_norm(&sd_V, rd32(s + sd_ro[i]))) sd_note(-2, 1u << 14);
    for (uint32_t a = e0 - 0x34u; a < e0 + 4u; a += 4) fv = sd_fnv(fv, sd_norm(&sd_V, rd32(g + a)));
    if (fn_ != fv) sd_note(-2, 1u << 15);
    if (!sd_N.nrec && (memcmp(SN + N_SW, s + N_SW, 2) || memcmp(SN + N_SWF, s + N_SWF, 20))) sd_note(-2, 1u << 16);
    sd_ver++; sd_recs += sd_N.nrec; sd_mfield |= sd_bad; sd_mism += sd_bad != 0;
    if (sd_bad && sd_first == 0xFFFFFFFFu) { sd_first = sd_bad; sd_first_rec = (uint32_t)sd_bad_rec; }
#if !defined(__arm__)
    static int shown;
    if (sd_bad && shown++ < 8) { printf("SDVERIFY FAIL fields 0x%x entry %d of %u/%u n %u\n", sd_bad, sd_bad_rec, sd_N.nrec, sd_V.nrec, n); fflush(stdout); }
    if (cap) { fwrite(&sd_capk, 4, 1, sd_cap); fwrite(sd_capkey, 4, sd_capk, sd_cap); sd_capn++; if (sd_capn % 64u == 0) fflush(sd_cap); }
#endif
    busy = 0;
    return r;
}
void sa2v_sortdisp_dump(void (*out)(const char *)) {
    if (!sa2v_sort_disp && !sd_ver) return;
    char b[320];
    snprintf(b, sizeof b, "SORTDISP mode %d calls %u verify %u mism %u fields 0x%x first 0x%x@%d skipped %u entries %u maxn %u"
             " merge verify %u mism %u nan %u fast %u fastnan %u ties %u tiecalls %u",
             sa2v_sort_disp, (unsigned)sd_calls, (unsigned)sd_ver, (unsigned)sd_mism, (unsigned)sd_mfield,
             sd_first == 0xFFFFFFFFu ? 0u : (unsigned)sd_first, sd_first == 0xFFFFFFFFu ? -1 : (int)sd_first_rec,
             (unsigned)sd_skip, (unsigned)sd_recs, (unsigned)sd_maxn, (unsigned)sd_mver, (unsigned)sd_mmism, (unsigned)sd_mnan,
             (unsigned)sd_fast_n, (unsigned)sd_fast_nan, (unsigned)sd_tie_pairs, (unsigned)sd_tie_calls);
    out(b);
}
#if !defined(__arm__)
static void sd_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void sortdisp_env(void) {
    const char *e = getenv("SA2V_SORT_DISP"); if (e) sa2v_sort_disp = atoi(e);
    const char *c = getenv("SA2V_SORTDISP_CAP"); if (c && *c) sd_cap = fopen(c, "wb");
}
__attribute__((destructor)) static void sortdisp_stats(void) { sa2v_sortdisp_dump(sd_out); if (sd_cap) fflush(sd_cap); }
/* the host harness ends with _exit (no destructors): a SORTDISP line every 2048 calls there */
#define SD_COUNT() do { if (++sd_calls % 2048u == 0) { sa2v_sortdisp_dump(sd_out); if (sd_cap) fflush(sd_cap); } } while (0)
#else
#define SD_COUNT() (sd_calls++)
#endif

/* ==== generated by tools/sortdisp/gen.sh (do not edit below; regenerate) ==== */

/* guest 0x470D20 (x86c) */
static inline __attribute__((always_inline)) void body_470d20(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int fast) {
    X86C_PROLOGUE_N(0)
        L_470d20: COVX(0x470d20);
        /* 470d20 sub esp, 0x24 */
        const uint32_t t0 = (uint32_t)(esp - 0x24u);
        const uint32_t t1 = esp;
        esp = t0;
        /* 470d23 push esi */
        const uint32_t t2 = esi;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 470d24 mov esi, eax */
        esi = eax;
        /* 470d26 mov ecx, esi */
        ecx = esi;
        /* 470d28 xor eax, eax */
        eax = 0u;
        /* 470d2a mov dword ptr [esp + 0x10], ecx */
        wr32((gp(g, esp) + 0x10), ecx);
        /* 470d2e mov edi, edi */
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_470d30;
        L_470d30: COVX(0x470d30);
        /* 470d30 cmp dword ptr [esi + 0x20], 0x0 */
        const uint32_t t3 = rd32((gp(g, esi) + 0x20));
        const uint32_t t4 = 0x0u;
        /* 470d34 je 0x470d3d */
        if (t3 == t4) {
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_470d3d;
        }
        fl_z = (uint32_t)t3 == (uint32_t)t4; fl_s = ((int32_t)(uint32_t)(t3 - t4) < 0);
        goto L_470d36;
        L_470d3d: COVX(0x470d3d);
        /* 470d3d mov esi, dword ptr [esi] */
        esi = rd32(gp(g, esi));
        /* 470d3f cmp esi, ecx */
        const uint32_t t5 = esi;
        const uint32_t t6 = ecx;
        /* 470d41 jne 0x470d30 */
        if (t5 != t6) {
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_470d30;
        }
        fl_z = (uint32_t)t5 == (uint32_t)t6; fl_s = ((int32_t)(uint32_t)(t5 - t6) < 0);
        goto L_470d43;
        L_470d36: COVX(0x470d36);
        /* 470d36 cmp dword ptr [esi + 0x34], 0x0 */
        const uint32_t t7 = rd32((gp(g, esi) + 0x34));
        const uint32_t t8 = 0x0u;
        /* 470d3a je 0x470d3d */
        if (t7 == t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_470d3d;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_470d3c;
        L_470d43: COVX(0x470d43);
        /* 470d43 mov dword ptr [esp + 0x14], eax */
        wr32((gp(g, esp) + 0x14), eax);
        /* 470d47 test eax, eax */
        const uint32_t t9 = (eax & eax);
        /* 470d49 je 0x47117d */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_47117d;
        }
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_470d4f;
        L_470d3c: COVX(0x470d3c);
        /* 470d3c inc eax */
        const uint32_t t10 = (uint32_t)(eax + 1u);
        eax = t10;
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_470d3d;
        L_47117d: COVX(0x47117d);
        /* 47117d pop esi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        esi = t11;
        /* 47117e add esp, 0x24 */
        const uint32_t t12 = (uint32_t)(esp + 0x24u);
        esp = t12;
        /* 471181 ret  */
        esp += 4;
        goto out;
        L_470d4f: COVX(0x470d4f);
        /* 470d4f push ebx */
        const uint32_t t13 = ebx;
        esp -= 4; wr32(gp(g, esp), t13);
        /* 470d50 push ebp */
        const uint32_t t14 = ebp;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 470d51 push edi */
        const uint32_t t15 = edi;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 470d52 lea edi, [4*eax] */
        edi = (uint32_t)(4*eax);
        /* 470d59 mov eax, dword ptr [0x1d19cac] */
        eax = rd32(g + (uint32_t)(0x1d19cacu));
        /* 470d5e mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 470d60 push 0x787 */
        const uint32_t t16 = 0x787u;
        esp -= 4; wr32(gp(g, esp), t16);
        /* 470d65 lea ebx, [edi + 0x4] */
        ebx = (uint32_t)(edi + 0x4u);
        /* 470d68 push 0x8b9528 */
        const uint32_t t17 = 0x8b9528u;
        esp -= 4; wr32(gp(g, esp), t17);
        /* 470d6d push ebx */
        const uint32_t t18 = ebx;
        esp -= 4; wr32(gp(g, esp), t18);
        /* 470d6e call ecx */
        const uint32_t t19 = ecx;
        CALLI(t19, 0x470d70u, 0, 0);
        /* 470d70 push edi */
        const uint32_t t20 = edi;
        esp -= 4; wr32(gp(g, esp), t20);
        /* 470d71 lea ebp, [eax + 0x4] */
        ebp = (uint32_t)(eax + 0x4u);
        /* 470d74 push 0x0 */
        const uint32_t t21 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 470d76 push ebp */
        const uint32_t t22 = ebp;
        esp -= 4; wr32(gp(g, esp), t22);
        /* 470d77 mov dword ptr [eax], 0x12345678 */
        wr32(gp(g, eax), 0x12345678u);
        /* 470d7d mov dword ptr [esp + 0x2c], ebp */
        wr32((gp(g, esp) + 0x2c), ebp);
        /* 470d81 call 0x7acde0 */
        CALL(sub_7acde0, 0x7acde0u, 0x470d86u, 0, 0);
        /* 470d86 add esp, 0x18 */
        const uint32_t t23 = (uint32_t)(esp + 0x18u);
        esp = t23;
        /* 470d89 test ebp, ebp */
        const uint32_t t24 = (ebp & ebp);
        /* 470d8b je 0x47117a */
        if (t24 == 0) {
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_47117a;
        }
        fl_z = t24 == 0; fl_s = ((int32_t)t24 < 0);
        goto L_470d91;
        L_47117a: COVX(0x47117a);
        /* 47117a pop edi */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        edi = t25;
        /* 47117b pop ebp */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        ebp = t26;
        /* 47117c pop ebx */
        const uint32_t t27 = rd32(gp(g, esp));
        esp += 4;
        ebx = t27;
        goto L_47117d;
        L_470d91: COVX(0x470d91);
        /* 470d91 mov edx, dword ptr [0x1d19cac] */
        edx = rd32(g + (uint32_t)(0x1d19cacu));
        /* 470d97 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 470d99 push 0x78a */
        const uint32_t t28 = 0x78au;
        esp -= 4; wr32(gp(g, esp), t28);
        /* 470d9e push 0x8b9528 */
        const uint32_t t29 = 0x8b9528u;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 470da3 push ebx */
        const uint32_t t30 = ebx;
        esp -= 4; wr32(gp(g, esp), t30);
        /* 470da4 call eax */
        const uint32_t t31 = eax;
        CALLI(t31, 0x470da6u, 0, 0);
        /* 470da6 push edi */
        const uint32_t t32 = edi;
        esp -= 4; wr32(gp(g, esp), t32);
        /* 470da7 lea ebx, [eax + 0x4] */
        ebx = (uint32_t)(eax + 0x4u);
        /* 470daa push 0x0 */
        const uint32_t t33 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 470dac push ebx */
        const uint32_t t34 = ebx;
        esp -= 4; wr32(gp(g, esp), t34);
        /* 470dad mov dword ptr [eax], 0x12345678 */
        wr32(gp(g, eax), 0x12345678u);
        /* 470db3 mov dword ptr [esp + 0x3c], ebx */
        wr32((gp(g, esp) + 0x3c), ebx);
        /* 470db7 call 0x7acde0 */
        CALL(sub_7acde0, 0x7acde0u, 0x470dbcu, 0, 0);
        /* 470dbc add esp, 0x18 */
        const uint32_t t35 = (uint32_t)(esp + 0x18u);
        esp = t35;
        /* 470dbf mov edi, ebx */
        edi = ebx;
        /* 470dc1 test ebx, ebx */
        const uint32_t t36 = (ebx & ebx);
        /* 470dc3 jne 0x470df1 */
        if (t36 != 0) {
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_470df1;
        }
        fl_z = t36 == 0; fl_s = ((int32_t)t36 < 0);
        goto L_470dc5;
        L_470df1: COVX(0x470df1);
        /* 470df1 cmp dword ptr [esi + 0x20], 0x0 */
        const uint32_t t37 = rd32((gp(g, esi) + 0x20));
        const uint32_t t38 = 0x0u;
        /* 470df5 je 0x470e23 */
        if (t37 == t38) {
        fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
        goto L_470e23;
        }
        fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
        goto L_470df7;
        L_470dc5: COVX(0x470dc5);
        /* 470dc5 mov ecx, dword ptr [0x1d19cac] */
        ecx = rd32(g + (uint32_t)(0x1d19cacu));
        /* 470dcb mov eax, ebp */
        eax = ebp;
        /* 470dcd add eax, -0x4 */
        const uint32_t t39 = (uint32_t)(eax + 0xfffffffcu);
        eax = t39;
        /* 470dd0 push 0x78c */
        const uint32_t t40 = 0x78cu;
        esp -= 4; wr32(gp(g, esp), t40);
        /* 470dd5 mov dword ptr [eax], 0x89abcdef */
        wr32(gp(g, eax), 0x89abcdefu);
        /* 470ddb mov edx, dword ptr [ecx + 0x4] */
        edx = rd32((gp(g, ecx) + 0x4));
        /* 470dde push 0x8b9528 */
        const uint32_t t41 = 0x8b9528u;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 470de3 push eax */
        const uint32_t t42 = eax;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 470de4 call edx */
        const uint32_t t43 = edx;
        CALLI(t43, 0x470de6u, 0, 0);
        /* 470de6 add esp, 0xc */
        const uint32_t t44 = (uint32_t)(esp + 0xcu);
        esp = t44;
        /* 470de9 pop edi */
        const uint32_t t45 = rd32(gp(g, esp));
        esp += 4;
        edi = t45;
        /* 470dea pop ebp */
        const uint32_t t46 = rd32(gp(g, esp));
        esp += 4;
        ebp = t46;
        /* 470deb pop ebx */
        const uint32_t t47 = rd32(gp(g, esp));
        esp += 4;
        ebx = t47;
        /* 470dec pop esi */
        const uint32_t t48 = rd32(gp(g, esp));
        esp += 4;
        esi = t48;
        /* 470ded add esp, 0x24 */
        const uint32_t t49 = (uint32_t)(esp + 0x24u);
        esp = t49;
        /* 470df0 ret  */
        esp += 4;
        goto out;
        L_470e23: COVX(0x470e23);
        /* 470e23 mov esi, dword ptr [esi] */
        esi = rd32(gp(g, esi));
        /* 470e25 cmp esi, dword ptr [esp + 0x1c] */
        const uint32_t t50 = esi;
        const uint32_t t51 = rd32((gp(g, esp) + 0x1c));
        /* 470e29 jne 0x470df1 */
        if (t50 != t51) {
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_470df1;
        }
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_470e2b;
        L_470df7: COVX(0x470df7);
        /* 470df7 mov ecx, dword ptr [esi + 0x34] */
        ecx = rd32((gp(g, esi) + 0x34));
        /* 470dfa test ecx, ecx */
        const uint32_t t52 = (ecx & ecx);
        /* 470dfc je 0x470e23 */
        if (t52 == 0) {
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_470e23;
        }
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_470dfe;
        L_470e2b: COVX(0x470e2b);
    SD_SORT_HOOK(fast);   /* sort_disp=3 / verify (head) */
        /* 470e2b mov ecx, dword ptr [esp + 0x20] */
        ecx = rd32((gp(g, esp) + 0x20));
        /* 470e2f lea ebp, [ecx - 0x1] */
        ebp = (uint32_t)(ecx + 0xffffffffu);
        /* 470e32 xor eax, eax */
        eax = 0u;
        /* 470e34 xor edi, edi */
        edi = 0u;
        /* 470e36 mov dword ptr [esp + 0x18], eax */
        wr32((gp(g, esp) + 0x18), eax);
        /* 470e3a mov dword ptr [esp + 0x1c], ebp */
        wr32((gp(g, esp) + 0x1c), ebp);
        /* 470e3e test ebp, ebp */
        const uint32_t t53 = (ebp & ebp);
        /* 470e40 jle 0x47110a */
        if ((int32_t)t53 <= 0) {
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_47110a;
        }
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_470e46;
        L_470dfe: COVX(0x470dfe);
        /* 470dfe mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 470e03 push 0x0 */
        const uint32_t t54 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t54);
        /* 470e05 add ecx, 0x14 */
        const uint32_t t55 = (uint32_t)(ecx + 0x14u);
        ecx = t55;
        /* 470e08 lea edx, [esp + 0x2c] */
        edx = (uint32_t)(esp + 0x2cu);
        /* 470e0c call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x470e11u, 0, 0);
        /* 470e11 fld dword ptr [esp + 0x34] */
        const uint32_t t56_b = rd32((gp(g, esp) + 0x34)); const double t56 = (double)f32_of(t56_b);
        /* 470e15 fstp dword ptr [ebp] */
        wr32(gp(g, ebp), t56_b);
        /* 470e18 add esp, 0x4 */
        const uint32_t t57 = (uint32_t)(esp + 0x4u);
        esp = t57;
        /* 470e1b add ebp, 0x4 */
        const uint32_t t58 = (uint32_t)(ebp + 0x4u);
        ebp = t58;
        /* 470e1e mov dword ptr [edi], esi */
        wr32(gp(g, edi), esi);
        /* 470e20 add edi, 0x4 */
        const uint32_t t59 = (uint32_t)(edi + 0x4u);
        edi = t59;
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_470e23;
        L_47110a: COVX(0x47110a);
        /* 47110a mov esi, ebx */
        esi = ebx;
        /* 47110c test ecx, ecx */
        const uint32_t t60 = (ecx & ecx);
        /* 47110e jle 0x471136 */
        if ((int32_t)t60 <= 0) {
        fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
        goto L_471136;
        }
        fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
        goto L_471110;
        L_470e46: COVX(0x470e46);
        /* 470e46 jmp 0x470e58 */
        goto L_470e58;
        L_471136: COVX(0x471136);
        /* 471136 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 47113a mov ecx, dword ptr [0x1d19cac] */
        ecx = rd32(g + (uint32_t)(0x1d19cacu));
        /* 471140 add eax, -0x4 */
        const uint32_t t61 = (uint32_t)(eax + 0xfffffffcu);
        eax = t61;
        /* 471143 push 0x7ce */
        const uint32_t t62 = 0x7ceu;
        esp -= 4; wr32(gp(g, esp), t62);
        /* 471148 mov dword ptr [eax], 0x89abcdef */
        wr32(gp(g, eax), 0x89abcdefu);
        /* 47114e mov edx, dword ptr [ecx + 0x4] */
        edx = rd32((gp(g, ecx) + 0x4));
        /* 471151 push 0x8b9528 */
        const uint32_t t63 = 0x8b9528u;
        esp -= 4; wr32(gp(g, esp), t63);
        /* 471156 push eax */
        const uint32_t t64 = eax;
        esp -= 4; wr32(gp(g, esp), t64);
        /* 471157 call edx */
        const uint32_t t65 = edx;
        CALLI(t65, 0x471159u, 0, 0);
        /* 471159 push 0x7cf */
        const uint32_t t66 = 0x7cfu;
        esp -= 4; wr32(gp(g, esp), t66);
        /* 47115e lea eax, [ebx - 0x4] */
        eax = (uint32_t)(ebx + 0xfffffffcu);
        /* 471161 mov dword ptr [eax], 0x89abcdef */
        wr32(gp(g, eax), 0x89abcdefu);
        /* 471167 push 0x8b9528 */
        const uint32_t t67 = 0x8b9528u;
        esp -= 4; wr32(gp(g, esp), t67);
        /* 47116c push eax */
        const uint32_t t68 = eax;
        esp -= 4; wr32(gp(g, esp), t68);
        /* 47116d mov eax, dword ptr [0x1d19cac] */
        eax = rd32(g + (uint32_t)(0x1d19cacu));
        /* 471172 mov ecx, dword ptr [eax + 0x4] */
        ecx = rd32((gp(g, eax) + 0x4));
        /* 471175 call ecx */
        const uint32_t t69 = ecx;
        CALLI(t69, 0x471177u, 0, 0);
        /* 471177 add esp, 0x18 */
        const uint32_t t70 = (uint32_t)(esp + 0x18u);
        esp = t70;
        fl_z = t70 == 0; fl_s = ((int32_t)t70 < 0);
        goto L_47117a;
        L_471110: COVX(0x471110);
        /* 471110 mov edi, ecx */
        edi = ecx;
        goto L_471112;
        L_470e58: COVX(0x470e58);
        /* 470e58 cmp eax, ebp */
        const uint32_t t71 = eax;
        const uint32_t t72 = ebp;
        /* 470e5a mov esi, eax */
        esi = eax;
        /* 470e5c jge 0x470faa */
        if ((int32_t)t71 >= (int32_t)t72) {
        fl_z = (uint32_t)t71 == (uint32_t)t72; fl_s = ((int32_t)(uint32_t)(t71 - t72) < 0);
        goto L_470faa;
        }
        fl_z = (uint32_t)t71 == (uint32_t)t72; fl_s = ((int32_t)(uint32_t)(t71 - t72) < 0);
        goto L_470e62;
        L_471112: COVX(0x471112);
        /* 471112 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 471114 push eax */
        const uint32_t t73 = eax;
        esp -= 4; wr32(gp(g, esp), t73);
        /* 471115 mov eax, dword ptr [eax + 0x20] */
        eax = rd32((gp(g, eax) + 0x20));
        /* 471118 call eax */
        const uint32_t t74 = eax;
        int owr_ = 0;
        if (__builtin_expect(!sd_sb && &sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) {
            extern int sa2v_ow_try_skip(const uint8_t *g, uint32_t task, uint32_t target) __attribute__((weak));
            if (&sa2v_ow_try_skip != NULL) owr_ = sa2v_ow_try_skip(g, t73, t74);
        }
        if (owr_ != 1) {
            extern int sa2v_sh_pre __attribute__((weak));
            extern int sa2v_shpre_try(uint8_t *g, uint32_t target, uint32_t task) __attribute__((weak));
            if (__builtin_expect(!sd_sb && owr_ == 0 && &sa2v_sh_pre != NULL && sa2v_sh_pre == 1 && &sa2v_shpre_try != NULL, 0) &&
                sa2v_shpre_try(g, t74, t73)) {
                owr_ = 1;
            }
        }
        if (owr_ != 1) {
        if (__builtin_expect(&sa2v_bfly_acc_nv != NULL && sa2v_bfly_acc_nv != 0u, 0) && (t74 != 0x647B30u || sd_sb)) {
            const uint32_t esp_sv_ = esp;
            SD_SYNC(0x47111au, 0); sa2v_bfly_flush(s, g); MARK(SELF); SD_RELOAD(0);
            esp = esp_sv_;
        }
        if (__builtin_expect(!sd_sb && &sa2v_obj_world != NULL && sa2v_obj_world != 0, 0))
            owr_ = sa2v_ow_pre(g, t73, t74);
        }
        if (owr_ != 1) {
        if (RV2I_ON()) sa2v_rv2i_win = !sd_sb && (t74 == 0x6475A0u || t74 == 0x6458A0u || (sa2v_rv2i == 2 && t74 == 0x647B30u));   /* rv2i: LEAF / FLOWER (/ butterflies) */
        if (__builtin_expect(sa2v_bfly_nat != 0, 0) && t74 == 0x647B30u && !sd_sb && !SA2V_RELAX_SKIP_CB(g, rd32(gp(g, esp)), t74)) {   /* native DL butterflies display (sa2v_bfly.c, bfly_nat=) */
            SD_SYNC(0x47111au, 0);
            const uint32_t pd0_ = __builtin_expect(sa2v_ne_prof, 0) ? sa2v_ne_prof_d0() : 0; const uint64_t pt0_ = __builtin_expect(sa2v_ne_prof, 0) ? sa2v_ne_prof_now() : 0; int pn_ = 1;
            if (&sa2v_bfly_defer_ok) sa2v_bfly_defer_ok = 1;
            if (!sa2v_bfly_run(s, g, (uint32_t)(esp - 4))) { pn_ = 0; if (&sa2v_bfly_defer_ok) sa2v_bfly_defer_ok = 0; __remill_function_call(s, t74, g); }
            if (&sa2v_bfly_defer_ok) sa2v_bfly_defer_ok = 0;
            if (__builtin_expect(sa2v_ne_prof, 0)) { const uint64_t pdt_ = sa2v_ne_prof_now() - pt0_; sa2v_ne_prof_note(sa2v_ne_prof_cls(2, pd0_), t74, pn_, pdt_); }
            MARK(SELF); SD_RELOAD(0);
        } else
        if (__builtin_expect(sa2v_objd != 0, 0) && !sd_sb && !SA2V_RELAX_SKIP_CB(g, rd32(gp(g, esp)), t74)) {   /* native object display (sa2v_objd.c, objd=) */
            SD_SYNC(0x47111au, 0);
            const uint32_t pd0_ = __builtin_expect(sa2v_ne_prof, 0) ? sa2v_ne_prof_d0() : 0; const uint64_t pt0_ = __builtin_expect(sa2v_ne_prof, 0) ? sa2v_ne_prof_now() : 0; int pn_ = 1;
            if (!sa2v_objd_run(s, g, t74, (uint32_t)(esp - 4))) { pn_ = 0; sa2v_objd_nowrap = 1; __remill_function_call(s, t74, g); sa2v_objd_nowrap = 0; }
            if (__builtin_expect(sa2v_ne_prof, 0)) { const uint64_t pdt_ = sa2v_ne_prof_now() - pt0_; sa2v_ne_prof_note(sa2v_ne_prof_cls(2, pd0_), t74, pn_, pdt_); }   /* pk3p: NEPROF "sort" rows */
            MARK(SELF); SD_RELOAD(0);
        } else if (!(!sd_sb && SA2V_RELAX_SKIP_CB(g, rd32(gp(g, esp)), t74))) CALLI(t74, 0x47111au, 0, 0);   /* relax_cull (default off) */
        if (RV2I_ON()) sa2v_rv2i_win = 0;
        if (owr_ == 2) sa2v_ow_post(g);
        }
        /* 47111a mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 47111c add esp, 0x4 */
        const uint32_t t75 = (uint32_t)(esp + 0x4u);
        esp = t75;
        /* 47111f cmp dword ptr [eax + 0xc], 0x0 */
        const uint32_t t76 = rd32((gp(g, eax) + 0xc));
        const uint32_t t77 = 0x0u;
        /* 471123 je 0x47112e */
        if (t76 == t77) {
        fl_z = (uint32_t)t76 == (uint32_t)t77; fl_s = ((int32_t)(uint32_t)(t76 - t77) < 0);
        goto L_47112e;
        }
        fl_z = (uint32_t)t76 == (uint32_t)t77; fl_s = ((int32_t)(uint32_t)(t76 - t77) < 0);
        goto L_471125;
        L_470faa: COVX(0x470faa);
        /* 470faa cmp edi, eax */
        const uint32_t t78 = edi;
        const uint32_t t79 = eax;
        /* 470fac mov dword ptr [esp + 0x1c], edi */
        wr32((gp(g, esp) + 0x1c), edi);
        /* 470fb0 mov esi, edi */
        esi = edi;
        /* 470fb2 jle 0x4710f8 */
        if ((int32_t)t78 <= (int32_t)t79) {
        fl_z = (uint32_t)t78 == (uint32_t)t79; fl_s = ((int32_t)(uint32_t)(t78 - t79) < 0);
        goto L_4710f8;
        }
        fl_z = (uint32_t)t78 == (uint32_t)t79; fl_s = ((int32_t)(uint32_t)(t78 - t79) < 0);
        goto L_470fb8;
        L_470e62: COVX(0x470e62);
        /* 470e62 mov ecx, ebp */
        ecx = ebp;
        /* 470e64 sub ecx, eax */
        const uint32_t t80 = (uint32_t)(ecx - eax);
        const uint32_t t81 = ecx;
        ecx = t80;
        /* 470e66 cmp ecx, 0x4 */
        const uint32_t t82 = ecx;
        const uint32_t t83 = 0x4u;
        /* 470e69 jl 0x470f5c */
        if ((int32_t)t82 < (int32_t)t83) {
        fl_z = (uint32_t)t82 == (uint32_t)t83; fl_s = ((int32_t)(uint32_t)(t82 - t83) < 0);
        goto L_470f5c;
        }
        fl_z = (uint32_t)t82 == (uint32_t)t83; fl_s = ((int32_t)(uint32_t)(t82 - t83) < 0);
        goto L_470e6f;
        L_47112e: COVX(0x47112e);
        /* 47112e add esi, 0x4 */
        const uint32_t t84 = (uint32_t)(esi + 0x4u);
        esi = t84;
        /* 471131 sub edi, 0x1 */
        const uint32_t t85 = (uint32_t)(edi - 0x1u);
        const uint32_t t86 = edi;
        edi = t85;
        /* 471134 jne 0x471112 */
        if (t85 != 0) {
        fl_z = t85 == 0; fl_s = ((int32_t)t85 < 0);
        goto L_471112;
        }
        fl_z = t85 == 0; fl_s = ((int32_t)t85 < 0);
        if (__builtin_expect(&sa2v_bfly_acc_nv != NULL && sa2v_bfly_acc_nv != 0u, 0)) {
            const uint32_t esp_sv_ = esp;
            SD_SYNC(0x471136u, 0); sa2v_bfly_flush(s, g); MARK(SELF); SD_RELOAD(0);
            esp = esp_sv_;
        }
        goto L_471136;
        L_471125: COVX(0x471125);
        if (__builtin_expect(&sa2v_bfly_acc_nv != NULL && sa2v_bfly_acc_nv != 0u, 0)) {
            const uint32_t esp_sv_ = esp;
            SD_SYNC(0x47112bu, 0); sa2v_bfly_flush(s, g); MARK(SELF); SD_RELOAD(0);
            esp = esp_sv_;
        }
        /* 471125 push eax */
        const uint32_t t87 = eax;
        esp -= 4; wr32(gp(g, esp), t87);
        /* 471126 call 0x46fa10 */
        CALL(sub_46fa10, 0x46fa10u, 0x47112bu, 0, 0);
        /* 47112b add esp, 0x4 */
        const uint32_t t88 = (uint32_t)(esp + 0x4u);
        esp = t88;
        fl_z = t88 == 0; fl_s = ((int32_t)t88 < 0);
        goto L_47112e;
        L_4710f8: COVX(0x4710f8);
        /* 4710f8 cmp edi, dword ptr [esp + 0x1c] */
        const uint32_t t89 = edi;
        const uint32_t t90 = rd32((gp(g, esp) + 0x1c));
        /* 4710fc mov dword ptr [esp + 0x18], edi */
        wr32((gp(g, esp) + 0x18), edi);
        /* 471100 jl 0x470e50 */
        if ((int32_t)t89 < (int32_t)t90) {
        fl_z = (uint32_t)t89 == (uint32_t)t90; fl_s = ((int32_t)(uint32_t)(t89 - t90) < 0);
        goto L_470e50;
        }
        fl_z = (uint32_t)t89 == (uint32_t)t90; fl_s = ((int32_t)(uint32_t)(t89 - t90) < 0);
        goto L_471106;
        L_470fb8: COVX(0x470fb8);
        /* 470fb8 mov edx, edi */
        edx = edi;
        /* 470fba sub edx, eax */
        const uint32_t t91 = (uint32_t)(edx - eax);
        const uint32_t t92 = edx;
        edx = t91;
        /* 470fbc cmp edx, 0x4 */
        const uint32_t t93 = edx;
        const uint32_t t94 = 0x4u;
        /* 470fbf jl 0x4710ac */
        if ((int32_t)t93 < (int32_t)t94) {
        fl_z = (uint32_t)t93 == (uint32_t)t94; fl_s = ((int32_t)(uint32_t)(t93 - t94) < 0);
        goto L_4710ac;
        }
        fl_z = (uint32_t)t93 == (uint32_t)t94; fl_s = ((int32_t)(uint32_t)(t93 - t94) < 0);
        goto L_470fc5;
        L_470f5c: COVX(0x470f5c);
        /* 470f5c cmp esi, ebp */
        const uint32_t t95 = esi;
        const uint32_t t96 = ebp;
        /* 470f5e jge 0x470faa */
        if ((int32_t)t95 >= (int32_t)t96) {
        fl_z = (uint32_t)t95 == (uint32_t)t96; fl_s = ((int32_t)(uint32_t)(t95 - t96) < 0);
        goto L_470faa;
        }
        fl_z = (uint32_t)t95 == (uint32_t)t96; fl_s = ((int32_t)(uint32_t)(t95 - t96) < 0);
        goto L_470f60;
        L_470e6f: COVX(0x470e6f);
        /* 470e6f mov ecx, dword ptr [esp + 0x14] */
        ecx = rd32((gp(g, esp) + 0x14));
        /* 470e73 add ebp, -0x3 */
        const uint32_t t97 = (uint32_t)(ebp + 0xfffffffdu);
        ebp = t97;
        /* 470e76 lea edx, [ebx + 4*eax + 0xc] */
        edx = (uint32_t)(ebx + 4*eax + 0xcu);
        /* 470e7a sub ebx, dword ptr [esp + 0x14] */
        const uint32_t t98 = (uint32_t)(ebx - rd32((gp(g, esp) + 0x14)));
        const uint32_t t99 = ebx;
        ebx = t98;
        /* 470e7e lea ecx, [ecx + 4*eax + 0x4] */
        ecx = (uint32_t)(ecx + 4*eax + 0x4u);
        fl_z = t98 == 0; fl_s = ((int32_t)t98 < 0);
        goto L_470e82;
        L_470e50: COVX(0x470e50);
        /* 470e50 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 470e54 mov ebp, dword ptr [esp + 0x1c] */
        ebp = rd32((gp(g, esp) + 0x1c));
        goto L_470e58;
        L_471106: COVX(0x471106);
        /* 471106 mov ecx, dword ptr [esp + 0x20] */
        ecx = rd32((gp(g, esp) + 0x20));
        goto L_47110a;
        L_4710ac: COVX(0x4710ac);
        /* 4710ac cmp esi, eax */
        const uint32_t t100 = esi;
        const uint32_t t101 = eax;
        /* 4710ae jle 0x4710f8 */
        if ((int32_t)t100 <= (int32_t)t101) {
        fl_z = (uint32_t)t100 == (uint32_t)t101; fl_s = ((int32_t)(uint32_t)(t100 - t101) < 0);
        goto L_4710f8;
        }
        fl_z = (uint32_t)t100 == (uint32_t)t101; fl_s = ((int32_t)(uint32_t)(t100 - t101) < 0);
        goto L_4710b0;
        L_470fc5: COVX(0x470fc5);
        /* 470fc5 lea ebp, [eax + 0x3] */
        ebp = (uint32_t)(eax + 0x3u);
        /* 470fc8 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 470fcc lea edx, [ebx + 4*edi - 0xc] */
        edx = (uint32_t)(ebx + 4*edi + 0xfffffff4u);
        /* 470fd0 lea ecx, [eax + 4*edi - 0x4] */
        ecx = (uint32_t)(eax + 4*edi + 0xfffffffcu);
        /* 470fd4 sub ebx, eax */
        const uint32_t t102 = (uint32_t)(ebx - eax);
        const uint32_t t103 = ebx;
        ebx = t102;
        fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
        goto L_470fd6;
        L_470f60: COVX(0x470f60);
        /* 470f60 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 470f64 mov edx, ebx */
        edx = ebx;
        /* 470f66 lea ecx, [eax + 4*esi + 0x4] */
        ecx = (uint32_t)(eax + 4*esi + 0x4u);
        /* 470f6a sub edx, eax */
        const uint32_t t104 = (uint32_t)(edx - eax);
        const uint32_t t105 = edx;
        edx = t104;
        /* 470f6c lea esp, [esp] */
        esp = (uint32_t)(esp);
        fl_z = t104 == 0; fl_s = ((int32_t)t104 < 0);
        goto L_470f70;
        L_470e82: COVX(0x470e82);
        /* 470e82 fld dword ptr [ecx - 0x4] */
        const uint32_t t106_b = rd32((gp(g, ecx) - 0x4)); const double t106 = (double)f32_of(t106_b);
        /* 470e85 fld dword ptr [ecx] */
        const uint32_t t107_b = rd32(gp(g, ecx)); const double t107 = (double)f32_of(t107_b);
        /* 470e87 fcompp  */
        const unsigned t108 = cmpcc(t107, t106);
        /* 470e89 fnstsw ax */
        ax_sw = X86C_FNSTSW(t108, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 470e8b test ah, 0x5 */
        /* 470e8e jp 0x470eb0 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_470eb0;
        }
        goto L_470e90;
        L_4710b0: COVX(0x4710b0);
        /* 4710b0 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 4710b4 mov edx, ebx */
        edx = ebx;
        /* 4710b6 lea ecx, [eax + 4*esi - 0x4] */
        ecx = (uint32_t)(eax + 4*esi + 0xfffffffcu);
        /* 4710ba sub edx, eax */
        const uint32_t t109 = (uint32_t)(edx - eax);
        const uint32_t t110 = edx;
        edx = t109;
        /* 4710bc lea esp, [esp] */
        esp = (uint32_t)(esp);
        fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
        goto L_4710c0;
        L_470fd6: COVX(0x470fd6);
        /* 470fd6 fld dword ptr [ecx + 0x4] */
        const uint32_t t111_b = rd32((gp(g, ecx) + 0x4)); const double t111 = (double)f32_of(t111_b);
        /* 470fd9 fld dword ptr [ecx] */
        const uint32_t t112_b = rd32(gp(g, ecx)); const double t112 = (double)f32_of(t112_b);
        /* 470fdb fcompp  */
        const unsigned t113 = cmpcc(t112, t111);
        /* 470fdd fnstsw ax */
        ax_sw = X86C_FNSTSW(t113, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 470fdf test ah, 0x41 */
        /* 470fe2 jne 0x471004 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_471004;
        }
        goto L_470fe4;
        L_470f70: COVX(0x470f70);
        /* 470f70 fld dword ptr [ecx - 0x4] */
        const uint32_t t114_b = rd32((gp(g, ecx) - 0x4)); const double t114 = (double)f32_of(t114_b);
        /* 470f73 fld dword ptr [ecx] */
        const uint32_t t115_b = rd32(gp(g, ecx)); const double t115 = (double)f32_of(t115_b);
        /* 470f75 fcompp  */
        const unsigned t116 = cmpcc(t115, t114);
        /* 470f77 fnstsw ax */
        ax_sw = X86C_FNSTSW(t116, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 470f79 test ah, 0x5 */
        /* 470f7c jp 0x470f9e */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_470f9e;
        }
        goto L_470f7e;
        L_470eb0: COVX(0x470eb0);
        /* 470eb0 fld dword ptr [ecx] */
        const uint32_t t117_b = rd32(gp(g, ecx)); const double t117 = (double)f32_of(t117_b);
        /* 470eb2 fld dword ptr [ecx + 0x4] */
        const uint32_t t118_b = rd32((gp(g, ecx) + 0x4)); const double t118 = (double)f32_of(t118_b);
        /* 470eb5 fcompp  */
        const unsigned t119 = cmpcc(t118, t117);
        /* 470eb7 fnstsw ax */
        ax_sw = X86C_FNSTSW(t119, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 470eb9 test ah, 0x5 */
        /* 470ebc jp 0x470edf */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_470edf;
        }
        goto L_470ebe;
        L_470e90: COVX(0x470e90);
        /* 470e90 fld dword ptr [ecx - 0x4] */
        const uint32_t t120_b = rd32((gp(g, ecx) - 0x4)); const double t120 = (double)f32_of(t120_b);
        /* 470e93 mov edi, dword ptr [ecx + ebx] */
        edi = rd32(g + (uint32_t)(ecx + ebx));
        /* 470e96 mov eax, dword ptr [edx - 0xc] */
        eax = rd32((gp(g, edx) - 0xc));
        /* 470e99 fstp dword ptr [esp + 0x10] */
        wr32((gp(g, esp) + 0x10), t120_b);
        /* 470e9d fld dword ptr [ecx] */
        const uint32_t t121_b = rd32(gp(g, ecx)); const double t121 = (double)f32_of(t121_b);
        /* 470e9f mov dword ptr [edx - 0xc], edi */
        wr32((gp(g, edx) - 0xc), edi);
        /* 470ea2 fstp dword ptr [ecx - 0x4] */
        wr32((gp(g, ecx) - 0x4), t121_b);
        /* 470ea5 mov dword ptr [ecx + ebx], eax */
        wr32(g + (uint32_t)(ecx + ebx), eax);
        /* 470ea8 fld dword ptr [esp + 0x10] */
        const uint32_t t122_b = rd32((gp(g, esp) + 0x10)); const double t122 = (double)f32_of(t122_b);
        /* 470eac mov edi, esi */
        edi = esi;
        /* 470eae fstp dword ptr [ecx] */
        wr32(gp(g, ecx), t122_b);
        goto L_470eb0;
        L_4710c0: COVX(0x4710c0);
        /* 4710c0 fld dword ptr [ecx + 0x4] */
        const uint32_t t123_b = rd32((gp(g, ecx) + 0x4)); const double t123 = (double)f32_of(t123_b);
        /* 4710c3 fld dword ptr [ecx] */
        const uint32_t t124_b = rd32(gp(g, ecx)); const double t124 = (double)f32_of(t124_b);
        /* 4710c5 fcompp  */
        const unsigned t125 = cmpcc(t124, t123);
        /* 4710c7 fnstsw ax */
        ax_sw = X86C_FNSTSW(t125, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4710c9 test ah, 0x41 */
        /* 4710cc jne 0x4710ee */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_4710ee;
        }
        goto L_4710ce;
        L_471004: COVX(0x471004);
        /* 471004 fld dword ptr [ecx] */
        const uint32_t t126_b = rd32(gp(g, ecx)); const double t126 = (double)f32_of(t126_b);
        /* 471006 fld dword ptr [ecx - 0x4] */
        const uint32_t t127_b = rd32((gp(g, ecx) - 0x4)); const double t127 = (double)f32_of(t127_b);
        /* 471009 fcompp  */
        const unsigned t128 = cmpcc(t127, t126);
        /* 47100b fnstsw ax */
        ax_sw = X86C_FNSTSW(t128, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47100d test ah, 0x41 */
        /* 471010 jne 0x471033 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_471033;
        }
        goto L_471012;
        L_470fe4: COVX(0x470fe4);
        /* 470fe4 fld dword ptr [ecx + 0x4] */
        const uint32_t t129_b = rd32((gp(g, ecx) + 0x4)); const double t129 = (double)f32_of(t129_b);
        /* 470fe7 mov edi, dword ptr [ebx + ecx] */
        edi = rd32(g + (uint32_t)(ebx + ecx));
        /* 470fea mov eax, dword ptr [edx + 0xc] */
        eax = rd32((gp(g, edx) + 0xc));
        /* 470fed fstp dword ptr [esp + 0x10] */
        wr32((gp(g, esp) + 0x10), t129_b);
        /* 470ff1 fld dword ptr [ecx] */
        const uint32_t t130_b = rd32(gp(g, ecx)); const double t130 = (double)f32_of(t130_b);
        /* 470ff3 mov dword ptr [edx + 0xc], edi */
        wr32((gp(g, edx) + 0xc), edi);
        /* 470ff6 fstp dword ptr [ecx + 0x4] */
        wr32((gp(g, ecx) + 0x4), t130_b);
        /* 470ff9 mov dword ptr [ebx + ecx], eax */
        wr32(g + (uint32_t)(ebx + ecx), eax);
        /* 470ffc fld dword ptr [esp + 0x10] */
        const uint32_t t131_b = rd32((gp(g, esp) + 0x10)); const double t131 = (double)f32_of(t131_b);
        /* 471000 mov edi, esi */
        edi = esi;
        /* 471002 fstp dword ptr [ecx] */
        wr32(gp(g, ecx), t131_b);
        goto L_471004;
        L_470f9e: COVX(0x470f9e);
        /* 470f9e inc esi */
        const uint32_t t132 = (uint32_t)(esi + 1u);
        esi = t132;
        /* 470f9f add ecx, 0x4 */
        const uint32_t t133 = (uint32_t)(ecx + 0x4u);
        ecx = t133;
        /* 470fa2 cmp esi, ebp */
        const uint32_t t134 = esi;
        const uint32_t t135 = ebp;
        /* 470fa4 jl 0x470f70 */
        if ((int32_t)t134 < (int32_t)t135) {
        fl_z = (uint32_t)t134 == (uint32_t)t135; fl_s = ((int32_t)(uint32_t)(t134 - t135) < 0);
        goto L_470f70;
        }
        fl_z = (uint32_t)t134 == (uint32_t)t135; fl_s = ((int32_t)(uint32_t)(t134 - t135) < 0);
        goto L_470fa6;
        L_470f7e: COVX(0x470f7e);
        /* 470f7e fld dword ptr [ecx - 0x4] */
        const uint32_t t136_b = rd32((gp(g, ecx) - 0x4)); const double t136 = (double)f32_of(t136_b);
        /* 470f81 mov edi, dword ptr [ecx + edx] */
        edi = rd32(g + (uint32_t)(ecx + edx));
        /* 470f84 mov eax, dword ptr [ebx + 4*esi] */
        eax = rd32(g + (uint32_t)(ebx + 4*esi));
        /* 470f87 fstp dword ptr [esp + 0x10] */
        wr32((gp(g, esp) + 0x10), t136_b);
        /* 470f8b fld dword ptr [ecx] */
        const uint32_t t137_b = rd32(gp(g, ecx)); const double t137 = (double)f32_of(t137_b);
        /* 470f8d mov dword ptr [ebx + 4*esi], edi */
        wr32(g + (uint32_t)(ebx + 4*esi), edi);
        /* 470f90 fstp dword ptr [ecx - 0x4] */
        wr32((gp(g, ecx) - 0x4), t137_b);
        /* 470f93 mov dword ptr [ecx + edx], eax */
        wr32(g + (uint32_t)(ecx + edx), eax);
        /* 470f96 fld dword ptr [esp + 0x10] */
        const uint32_t t138_b = rd32((gp(g, esp) + 0x10)); const double t138 = (double)f32_of(t138_b);
        /* 470f9a mov edi, esi */
        edi = esi;
        /* 470f9c fstp dword ptr [ecx] */
        wr32(gp(g, ecx), t138_b);
        goto L_470f9e;
        L_470edf: COVX(0x470edf);
        /* 470edf fld dword ptr [ecx + 0x4] */
        const uint32_t t139_b = rd32((gp(g, ecx) + 0x4)); const double t139 = (double)f32_of(t139_b);
        /* 470ee2 fld dword ptr [ecx + 0x8] */
        const uint32_t t140_b = rd32((gp(g, ecx) + 0x8)); const double t140 = (double)f32_of(t140_b);
        /* 470ee5 fcompp  */
        const unsigned t141 = cmpcc(t140, t139);
        /* 470ee7 fnstsw ax */
        ax_sw = X86C_FNSTSW(t141, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 470ee9 test ah, 0x5 */
        /* 470eec jp 0x470f0f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_470f0f;
        }
        goto L_470eee;
        L_470ebe: COVX(0x470ebe);
        /* 470ebe fld dword ptr [ecx] */
        const uint32_t t142_b = rd32(gp(g, ecx)); const double t142 = (double)f32_of(t142_b);
        /* 470ec0 mov edi, dword ptr [edx - 0x4] */
        edi = rd32((gp(g, edx) - 0x4));
        /* 470ec3 mov eax, dword ptr [ecx + ebx] */
        eax = rd32(g + (uint32_t)(ecx + ebx));
        /* 470ec6 fstp dword ptr [esp + 0x10] */
        wr32((gp(g, esp) + 0x10), t142_b);
        /* 470eca fld dword ptr [ecx + 0x4] */
        const uint32_t t143_b = rd32((gp(g, ecx) + 0x4)); const double t143 = (double)f32_of(t143_b);
        /* 470ecd mov dword ptr [ecx + ebx], edi */
        wr32(g + (uint32_t)(ecx + ebx), edi);
        /* 470ed0 fstp dword ptr [ecx] */
        wr32(gp(g, ecx), t143_b);
        /* 470ed2 mov dword ptr [edx - 0x4], eax */
        wr32((gp(g, edx) - 0x4), eax);
        /* 470ed5 fld dword ptr [esp + 0x10] */
        const uint32_t t144_b = rd32((gp(g, esp) + 0x10)); const double t144 = (double)f32_of(t144_b);
        /* 470ed9 lea edi, [esi + 0x1] */
        edi = (uint32_t)(esi + 0x1u);
        /* 470edc fstp dword ptr [ecx + 0x4] */
        wr32((gp(g, ecx) + 0x4), t144_b);
        goto L_470edf;
        L_4710ee: COVX(0x4710ee);
        /* 4710ee dec esi */
        const uint32_t t145 = (uint32_t)(esi - 1u);
        esi = t145;
        /* 4710ef sub ecx, 0x4 */
        const uint32_t t146 = (uint32_t)(ecx - 0x4u);
        const uint32_t t147 = ecx;
        ecx = t146;
        /* 4710f2 cmp esi, dword ptr [esp + 0x18] */
        const uint32_t t148 = esi;
        const uint32_t t149 = rd32((gp(g, esp) + 0x18));
        /* 4710f6 jg 0x4710c0 */
        if ((int32_t)t148 > (int32_t)t149) {
        fl_z = (uint32_t)t148 == (uint32_t)t149; fl_s = ((int32_t)(uint32_t)(t148 - t149) < 0);
        goto L_4710c0;
        }
        fl_z = (uint32_t)t148 == (uint32_t)t149; fl_s = ((int32_t)(uint32_t)(t148 - t149) < 0);
        goto L_4710f8;
        L_4710ce: COVX(0x4710ce);
        /* 4710ce fld dword ptr [ecx + 0x4] */
        const uint32_t t150_b = rd32((gp(g, ecx) + 0x4)); const double t150 = (double)f32_of(t150_b);
        /* 4710d1 mov edi, dword ptr [ecx + edx] */
        edi = rd32(g + (uint32_t)(ecx + edx));
        /* 4710d4 mov eax, dword ptr [ebx + 4*esi] */
        eax = rd32(g + (uint32_t)(ebx + 4*esi));
        /* 4710d7 fstp dword ptr [esp + 0x10] */
        wr32((gp(g, esp) + 0x10), t150_b);
        /* 4710db fld dword ptr [ecx] */
        const uint32_t t151_b = rd32(gp(g, ecx)); const double t151 = (double)f32_of(t151_b);
        /* 4710dd mov dword ptr [ebx + 4*esi], edi */
        wr32(g + (uint32_t)(ebx + 4*esi), edi);
        /* 4710e0 fstp dword ptr [ecx + 0x4] */
        wr32((gp(g, ecx) + 0x4), t151_b);
        /* 4710e3 mov dword ptr [ecx + edx], eax */
        wr32(g + (uint32_t)(ecx + edx), eax);
        /* 4710e6 fld dword ptr [esp + 0x10] */
        const uint32_t t152_b = rd32((gp(g, esp) + 0x10)); const double t152 = (double)f32_of(t152_b);
        /* 4710ea mov edi, esi */
        edi = esi;
        /* 4710ec fstp dword ptr [ecx] */
        wr32(gp(g, ecx), t152_b);
        goto L_4710ee;
        L_471033: COVX(0x471033);
        /* 471033 fld dword ptr [ecx - 0x4] */
        const uint32_t t153_b = rd32((gp(g, ecx) - 0x4)); const double t153 = (double)f32_of(t153_b);
        /* 471036 fld dword ptr [ecx - 0x8] */
        const uint32_t t154_b = rd32((gp(g, ecx) - 0x8)); const double t154 = (double)f32_of(t154_b);
        /* 471039 fcompp  */
        const unsigned t155 = cmpcc(t154, t153);
        /* 47103b fnstsw ax */
        ax_sw = X86C_FNSTSW(t155, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47103d test ah, 0x41 */
        /* 471040 jne 0x471063 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_471063;
        }
        goto L_471042;
        L_471012: COVX(0x471012);
        /* 471012 fld dword ptr [ecx] */
        const uint32_t t156_b = rd32(gp(g, ecx)); const double t156 = (double)f32_of(t156_b);
        /* 471014 mov edi, dword ptr [edx + 0x4] */
        edi = rd32((gp(g, edx) + 0x4));
        /* 471017 mov eax, dword ptr [ebx + ecx] */
        eax = rd32(g + (uint32_t)(ebx + ecx));
        /* 47101a fstp dword ptr [esp + 0x10] */
        wr32((gp(g, esp) + 0x10), t156_b);
        /* 47101e fld dword ptr [ecx - 0x4] */
        const uint32_t t157_b = rd32((gp(g, ecx) - 0x4)); const double t157 = (double)f32_of(t157_b);
        /* 471021 mov dword ptr [ebx + ecx], edi */
        wr32(g + (uint32_t)(ebx + ecx), edi);
        /* 471024 fstp dword ptr [ecx] */
        wr32(gp(g, ecx), t157_b);
        /* 471026 mov dword ptr [edx + 0x4], eax */
        wr32((gp(g, edx) + 0x4), eax);
        /* 471029 fld dword ptr [esp + 0x10] */
        const uint32_t t158_b = rd32((gp(g, esp) + 0x10)); const double t158 = (double)f32_of(t158_b);
        /* 47102d lea edi, [esi - 0x1] */
        edi = (uint32_t)(esi + 0xffffffffu);
        /* 471030 fstp dword ptr [ecx - 0x4] */
        wr32((gp(g, ecx) - 0x4), t158_b);
        goto L_471033;
        L_470fa6: COVX(0x470fa6);
        /* 470fa6 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        goto L_470faa;
        L_470f0f: COVX(0x470f0f);
        /* 470f0f fld dword ptr [ecx + 0x8] */
        const uint32_t t159_b = rd32((gp(g, ecx) + 0x8)); const double t159 = (double)f32_of(t159_b);
        /* 470f12 fld dword ptr [ecx + 0xc] */
        const uint32_t t160_b = rd32((gp(g, ecx) + 0xc)); const double t160 = (double)f32_of(t160_b);
        /* 470f15 fcompp  */
        const unsigned t161 = cmpcc(t160, t159);
        /* 470f17 fnstsw ax */
        ax_sw = X86C_FNSTSW(t161, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 470f19 test ah, 0x5 */
        /* 470f1c jp 0x470f3f */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_470f3f;
        }
        goto L_470f1e;
        L_470eee: COVX(0x470eee);
        /* 470eee fld dword ptr [ecx + 0x4] */
        const uint32_t t162_b = rd32((gp(g, ecx) + 0x4)); const double t162 = (double)f32_of(t162_b);
        /* 470ef1 mov edi, dword ptr [edx] */
        edi = rd32(gp(g, edx));
        /* 470ef3 mov eax, dword ptr [edx - 0x4] */
        eax = rd32((gp(g, edx) - 0x4));
        /* 470ef6 fstp dword ptr [esp + 0x10] */
        wr32((gp(g, esp) + 0x10), t162_b);
        /* 470efa fld dword ptr [ecx + 0x8] */
        const uint32_t t163_b = rd32((gp(g, ecx) + 0x8)); const double t163 = (double)f32_of(t163_b);
        /* 470efd mov dword ptr [edx - 0x4], edi */
        wr32((gp(g, edx) - 0x4), edi);
        /* 470f00 fstp dword ptr [ecx + 0x4] */
        wr32((gp(g, ecx) + 0x4), t163_b);
        /* 470f03 mov dword ptr [edx], eax */
        wr32(gp(g, edx), eax);
        /* 470f05 fld dword ptr [esp + 0x10] */
        const uint32_t t164_b = rd32((gp(g, esp) + 0x10)); const double t164 = (double)f32_of(t164_b);
        /* 470f09 lea edi, [esi + 0x2] */
        edi = (uint32_t)(esi + 0x2u);
        /* 470f0c fstp dword ptr [ecx + 0x8] */
        wr32((gp(g, ecx) + 0x8), t164_b);
        goto L_470f0f;
        L_471063: COVX(0x471063);
        /* 471063 fld dword ptr [ecx - 0x8] */
        const uint32_t t165_b = rd32((gp(g, ecx) - 0x8)); const double t165 = (double)f32_of(t165_b);
        /* 471066 fld dword ptr [ecx - 0xc] */
        const uint32_t t166_b = rd32((gp(g, ecx) - 0xc)); const double t166 = (double)f32_of(t166_b);
        /* 471069 fcompp  */
        const unsigned t167 = cmpcc(t166, t165);
        /* 47106b fnstsw ax */
        ax_sw = X86C_FNSTSW(t167, 0u);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47106d test ah, 0x41 */
        /* 471070 jne 0x471093 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_471093;
        }
        goto L_471072;
        L_471042: COVX(0x471042);
        /* 471042 fld dword ptr [ecx - 0x4] */
        const uint32_t t168_b = rd32((gp(g, ecx) - 0x4)); const double t168 = (double)f32_of(t168_b);
        /* 471045 mov edi, dword ptr [edx] */
        edi = rd32(gp(g, edx));
        /* 471047 mov eax, dword ptr [edx + 0x4] */
        eax = rd32((gp(g, edx) + 0x4));
        /* 47104a fstp dword ptr [esp + 0x10] */
        wr32((gp(g, esp) + 0x10), t168_b);
        /* 47104e fld dword ptr [ecx - 0x8] */
        const uint32_t t169_b = rd32((gp(g, ecx) - 0x8)); const double t169 = (double)f32_of(t169_b);
        /* 471051 mov dword ptr [edx + 0x4], edi */
        wr32((gp(g, edx) + 0x4), edi);
        /* 471054 fstp dword ptr [ecx - 0x4] */
        wr32((gp(g, ecx) - 0x4), t169_b);
        /* 471057 mov dword ptr [edx], eax */
        wr32(gp(g, edx), eax);
        /* 471059 fld dword ptr [esp + 0x10] */
        const uint32_t t170_b = rd32((gp(g, esp) + 0x10)); const double t170 = (double)f32_of(t170_b);
        /* 47105d lea edi, [esi - 0x2] */
        edi = (uint32_t)(esi + 0xfffffffeu);
        /* 471060 fstp dword ptr [ecx - 0x8] */
        wr32((gp(g, ecx) - 0x8), t170_b);
        goto L_471063;
        L_470f3f: COVX(0x470f3f);
        /* 470f3f add esi, 0x4 */
        const uint32_t t171 = (uint32_t)(esi + 0x4u);
        esi = t171;
        /* 470f42 add ecx, 0x10 */
        const uint32_t t172 = (uint32_t)(ecx + 0x10u);
        ecx = t172;
        /* 470f45 add edx, 0x10 */
        const uint32_t t173 = (uint32_t)(edx + 0x10u);
        edx = t173;
        /* 470f48 cmp esi, ebp */
        const uint32_t t174 = esi;
        const uint32_t t175 = ebp;
        /* 470f4a jl 0x470e82 */
        if ((int32_t)t174 < (int32_t)t175) {
        fl_z = (uint32_t)t174 == (uint32_t)t175; fl_s = ((int32_t)(uint32_t)(t174 - t175) < 0);
        goto L_470e82;
        }
        fl_z = (uint32_t)t174 == (uint32_t)t175; fl_s = ((int32_t)(uint32_t)(t174 - t175) < 0);
        goto L_470f50;
        L_470f1e: COVX(0x470f1e);
        /* 470f1e fld dword ptr [ecx + 0x8] */
        const uint32_t t176_b = rd32((gp(g, ecx) + 0x8)); const double t176 = (double)f32_of(t176_b);
        /* 470f21 mov edi, dword ptr [edx + 0x4] */
        edi = rd32((gp(g, edx) + 0x4));
        /* 470f24 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 470f26 fstp dword ptr [esp + 0x10] */
        wr32((gp(g, esp) + 0x10), t176_b);
        /* 470f2a fld dword ptr [ecx + 0xc] */
        const uint32_t t177_b = rd32((gp(g, ecx) + 0xc)); const double t177 = (double)f32_of(t177_b);
        /* 470f2d mov dword ptr [edx], edi */
        wr32(gp(g, edx), edi);
        /* 470f2f fstp dword ptr [ecx + 0x8] */
        wr32((gp(g, ecx) + 0x8), t177_b);
        /* 470f32 mov dword ptr [edx + 0x4], eax */
        wr32((gp(g, edx) + 0x4), eax);
        /* 470f35 fld dword ptr [esp + 0x10] */
        const uint32_t t178_b = rd32((gp(g, esp) + 0x10)); const double t178 = (double)f32_of(t178_b);
        /* 470f39 lea edi, [esi + 0x3] */
        edi = (uint32_t)(esi + 0x3u);
        /* 470f3c fstp dword ptr [ecx + 0xc] */
        wr32((gp(g, ecx) + 0xc), t178_b);
        goto L_470f3f;
        L_471093: COVX(0x471093);
        /* 471093 sub esi, 0x4 */
        const uint32_t t179 = (uint32_t)(esi - 0x4u);
        const uint32_t t180 = esi;
        esi = t179;
        /* 471096 sub ecx, 0x10 */
        const uint32_t t181 = (uint32_t)(ecx - 0x10u);
        const uint32_t t182 = ecx;
        ecx = t181;
        /* 471099 sub edx, 0x10 */
        const uint32_t t183 = (uint32_t)(edx - 0x10u);
        const uint32_t t184 = edx;
        edx = t183;
        /* 47109c cmp esi, ebp */
        const uint32_t t185 = esi;
        const uint32_t t186 = ebp;
        /* 47109e jg 0x470fd6 */
        if ((int32_t)t185 > (int32_t)t186) {
        fl_z = (uint32_t)t185 == (uint32_t)t186; fl_s = ((int32_t)(uint32_t)(t185 - t186) < 0);
        goto L_470fd6;
        }
        fl_z = (uint32_t)t185 == (uint32_t)t186; fl_s = ((int32_t)(uint32_t)(t185 - t186) < 0);
        goto L_4710a4;
        L_471072: COVX(0x471072);
        /* 471072 fld dword ptr [ecx - 0x8] */
        const uint32_t t187_b = rd32((gp(g, ecx) - 0x8)); const double t187 = (double)f32_of(t187_b);
        /* 471075 mov edi, dword ptr [edx - 0x4] */
        edi = rd32((gp(g, edx) - 0x4));
        /* 471078 mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 47107a fstp dword ptr [esp + 0x10] */
        wr32((gp(g, esp) + 0x10), t187_b);
        /* 47107e fld dword ptr [ecx - 0xc] */
        const uint32_t t188_b = rd32((gp(g, ecx) - 0xc)); const double t188 = (double)f32_of(t188_b);
        /* 471081 mov dword ptr [edx], edi */
        wr32(gp(g, edx), edi);
        /* 471083 fstp dword ptr [ecx - 0x8] */
        wr32((gp(g, ecx) - 0x8), t188_b);
        /* 471086 mov dword ptr [edx - 0x4], eax */
        wr32((gp(g, edx) - 0x4), eax);
        /* 471089 fld dword ptr [esp + 0x10] */
        const uint32_t t189_b = rd32((gp(g, esp) + 0x10)); const double t189 = (double)f32_of(t189_b);
        /* 47108d lea edi, [esi - 0x3] */
        edi = (uint32_t)(esi + 0xfffffffdu);
        /* 471090 fstp dword ptr [ecx - 0xc] */
        wr32((gp(g, ecx) - 0xc), t189_b);
        goto L_471093;
        L_470f50: COVX(0x470f50);
        /* 470f50 mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        /* 470f54 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        /* 470f58 mov ebp, dword ptr [esp + 0x1c] */
        ebp = rd32((gp(g, esp) + 0x1c));
        goto L_470f5c;
        L_4710a4: COVX(0x4710a4);
        /* 4710a4 mov ebx, dword ptr [esp + 0x24] */
        ebx = rd32((gp(g, esp) + 0x24));
        /* 4710a8 mov eax, dword ptr [esp + 0x18] */
        eax = rd32((gp(g, esp) + 0x18));
        goto L_4710ac;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline)) void *nh_470d20(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x470D20U; MARK(SELF);
    body_470d20(s, g, SELF, 0, 0);   /* (no rounding x87 operation: one instance for every control word) */
    return memory;
}
static int sd_fast_in;
static __attribute__((noinline, cold)) void *nh3_470d20_fb(u8 *s, u8 *g, uint32_t SELF) {
    body_470d20(s, g, SELF, 0, 1);
    return g;
}
static __attribute__((noinline, hot)) void *nh3_470d20(void *state, uint32_t pc, void *memory) {   /* sort_disp=3: fast host-stack collect + pre-skip + inline Z-dot + merge sort */
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x470D20U; MARK(SELF);
    if (__builtin_expect(!sd_sb && !sd_fast_in && pc24(s), 1)) {
        const uint32_t head = rd32(s + N_EAX);
        const uint32_t M = rd32(g + 0x01A557FCu);
        if (head && M) {
            extern int sa2v_ow_try_skip(const uint8_t *g, uint32_t task, uint32_t target) __attribute__((weak));
            extern int sa2v_sh_pre __attribute__((weak));
            extern int sa2v_shpre_try(uint8_t *g, uint32_t target, uint32_t task) __attribute__((weak));
            extern uint8_t sa2v_shpre_clean __attribute__((weak));
            const int ow_on = (&sa2v_obj_world != NULL && sa2v_obj_world != 0 && &sa2v_ow_try_skip != NULL);
            const int sh_on = (&sa2v_sh_pre != NULL && sa2v_sh_pre == 1 && &sa2v_shpre_try != NULL);
            const int relax_on = (sa2v_relax_cull > 0) | (sa2v_relax_folia > 1) | (sa2v_diag_skipcb != 0);
            if (&sa2v_shpre_clean != NULL) sa2v_shpre_clean = 0u;
            const float m8 = ldf(g + M + 0x20u), m9 = ldf(g + M + 0x24u), m10 = ldf(g + M + 0x28u), m11 = ldf(g + M + 0x2Cu);
            uint32_t n = 0; int overflow = 0, has_nan = 0;
            uint32_t t = head;
            do {
                const uint32_t next_t = rd32(g + t);
                if (next_t != head) {
                    __builtin_prefetch(g + next_t, 0, 0);
                    __builtin_prefetch(g + next_t + 0x20u, 0, 0);
                }
                const uint32_t cb = rd32(g + t + 0x20u);
                if (cb) {
                    const uint32_t twp = rd32(g + t + 0x34u);
                    if (twp) {
                        const uint32_t ch = rd32(g + t + 0x0Cu);
                        uint32_t tag = 0u; /* 0 = stock, 1 = needs OW sample, 2 = cb already skipped (ch != 0) */
                        if (__builtin_expect(!(t & 3u), 1)) {
                            int owr = 0;
                            if (ow_on) owr = sa2v_ow_try_skip(g, t, cb);
                            if (owr == 1) {
                                if (!ch) goto sd_next;
                                tag = 2u;
                            } else if (sh_on && (uint32_t)(cb - 0x48A390u) <= (0x6E7340u - 0x48A390u) &&
                                       ((0x675BAE73u >> ((cb >> 4) & 31u)) & 1u) && sa2v_shpre_try(g, cb, t)) {
                                if (!ch) goto sd_next;
                                tag = 2u;
                            } else if (__builtin_expect(relax_on, 0) && sa2v_relax_cb_slow(g, t, cb, 0)) {
                                if (!ch) goto sd_next;
                                tag = 2u;
                            } else if (owr < 0) {
                                tag = 1u;
                            }
                        } else if (!ch) {
                            if (ow_on && sa2v_ow_try_skip(g, t, cb) == 1) goto sd_next;
                            if (sh_on && (uint32_t)(cb - 0x48A390u) <= (0x6E7340u - 0x48A390u) &&
                                ((0x675BAE73u >> ((cb >> 4) & 31u)) & 1u) && sa2v_shpre_try(g, cb, t)) goto sd_next;
                            if (__builtin_expect(relax_on, 0) && sa2v_relax_cb_slow(g, t, cb, 0)) goto sd_next;
                        }
                        if (n >= SD_FMAX) { overflow = 1; break; }
                        const float x = ldf(g + twp + 0x14u), y = ldf(g + twp + 0x18u), z = ldf(g + twp + 0x1Cu);
                        const float kz = ((m8 * x + m9 * y) + m10 * z) + m11;
                        uint32_t kb; memcpy(&kb, &kz, 4);
                        if (sd_isnan(kb)) { has_nan = 1; break; }
                        sd_fk[n] = kb; sd_fp[n] = t | tag; n++;
                    }
                }
            sd_next:
                t = next_t;
            } while (t != head);
            if (&sa2v_shpre_clean != NULL) sa2v_shpre_clean = 0u;
            if (!overflow && !has_nan) {
                const uint32_t esp0 = rd32(s + N_ESP);
                if (n == 0u) {
                    wr32(s + N_ESP, esp0 + 4u);
                    return memory;
                }
                sd_fast_in = 1;
                if (n > 1u) { sd_msort(sd_fk, sd_fp, n); sd_fast_n++; }
                const uint32_t sv_ebx = rd32(s + N_EBX), sv_ebp = rd32(s + N_EBP), sv_esi = rd32(s + N_ESI), sv_edi = rd32(s + N_EDI);
                const uint8_t *const ow_p3p = &sa2v_ow_p3_pend;
                for (uint32_t i = 0; i < n; i++) {
                    const uint32_t raw = sd_fp[i];
                    const uint32_t tsk = raw & ~3u;
                    const uint32_t tag = raw & 3u;
                    const uint32_t cb = rd32(g + tsk + 0x20u);
                    if (__builtin_expect(tag != 2u, 1)) {
                        if (__builtin_expect(&sa2v_bfly_acc_nv != NULL && sa2v_bfly_acc_nv != 0u, 0) && cb != 0x647B30u) {
                            sa2v_bfly_flush(s, g); MARK(SELF);
                        }
                        int owr_ = 0;
                        if (__builtin_expect(tag == 1u, 0)) owr_ = sa2v_ow_pre(g, tsk, cb);
                        if (owr_ != 1) {
                            if (__builtin_expect(ow_p3p != NULL && *ow_p3p != 0u, 0)) sa2v_ow_flush_mid(g);
                            if (RV2I_ON()) sa2v_rv2i_win = (cb == 0x6475A0u || cb == 0x6458A0u || (sa2v_rv2i == 2 && cb == 0x647B30u));
                            const uint32_t call_esp = esp0 - 8u;
                            wr32(g + esp0 - 4u, tsk);
                            wr32(g + call_esp, 0x47111Au);
                            wr32(s + N_ESP, call_esp);
                            wr32(s + N_EAX, cb);
                            if (__builtin_expect(sa2v_bfly_nat != 0, 0) && cb == 0x647B30u) {
                                const uint32_t pd0_ = __builtin_expect(sa2v_ne_prof, 0) ? sa2v_ne_prof_d0() : 0;
                                const uint64_t pt0_ = __builtin_expect(sa2v_ne_prof, 0) ? sa2v_ne_prof_now() : 0;
                                int pn_ = 1;
                                if (&sa2v_bfly_defer_ok) sa2v_bfly_defer_ok = 1;
                                if (!sa2v_bfly_run(s, g, call_esp)) { pn_ = 0; if (&sa2v_bfly_defer_ok) sa2v_bfly_defer_ok = 0; SD_CALLI_DISPATCH(s, cb, g); }
                                if (&sa2v_bfly_defer_ok) sa2v_bfly_defer_ok = 0;
                                if (__builtin_expect(sa2v_ne_prof, 0)) { const uint64_t pdt_ = sa2v_ne_prof_now() - pt0_; sa2v_ne_prof_note(sa2v_ne_prof_cls(2, pd0_), cb, pn_, pdt_); }
                                MARK(SELF);
                            } else if (__builtin_expect(sa2v_objd != 0, 0)) {
                                const uint32_t pd0_ = __builtin_expect(sa2v_ne_prof, 0) ? sa2v_ne_prof_d0() : 0;
                                const uint64_t pt0_ = __builtin_expect(sa2v_ne_prof, 0) ? sa2v_ne_prof_now() : 0;
                                int pn_ = 1;
                                if (!sa2v_objd_run(s, g, cb, call_esp)) { pn_ = 0; sa2v_objd_nowrap = 1; SD_CALLI_DISPATCH(s, cb, g); sa2v_objd_nowrap = 0; }
                                if (__builtin_expect(sa2v_ne_prof, 0)) { const uint64_t pdt_ = sa2v_ne_prof_now() - pt0_; sa2v_ne_prof_note(sa2v_ne_prof_cls(2, pd0_), cb, pn_, pdt_); }
                                MARK(SELF);
                            } else {
                                if (__builtin_expect(sa2v_ne_prof, 0)) {
                                    const uint32_t pd0_ = sa2v_ne_prof_d0();
                                    const uint64_t pt0_ = sa2v_ne_prof_now();
                                    SD_CALLI_DISPATCH(s, cb, g);
                                    sa2v_ne_prof_note(sa2v_ne_prof_cls(2, pd0_), cb, 0, sa2v_ne_prof_now() - pt0_);
                                } else {
                                    SD_CALLI_DISPATCH(s, cb, g);
                                }
                                MARK(SELF);
                            }
                            if (RV2I_ON()) sa2v_rv2i_win = 0;
                            if (owr_ == 2) sa2v_ow_post(g);
                        }
                    }
                    if (rd32(g + tsk + 0x0Cu) != 0u) {
                        if (__builtin_expect(ow_p3p != NULL && *ow_p3p != 0u, 0)) sa2v_ow_flush_mid(g);
                        if (__builtin_expect(&sa2v_bfly_acc_nv != NULL && sa2v_bfly_acc_nv != 0u, 0)) {
                            sa2v_bfly_flush(s, g); MARK(SELF);
                        }
                        const uint32_t call_esp = esp0 - 8u;
                        wr32(g + esp0 - 4u, tsk);
                        wr32(g + call_esp, 0x47112Bu);
                        wr32(s + N_ESP, call_esp);
                        wr32(s + N_EAX, tsk);
                        sub_46fa10(s, 0x46FA10u, g);
                        MARK(SELF);
                    }
                }
                if (__builtin_expect(&sa2v_bfly_acc_nv != NULL && sa2v_bfly_acc_nv != 0u, 0)) {
                    sa2v_bfly_flush(s, g); MARK(SELF);
                }
                wr32(s + N_EBX, sv_ebx); wr32(s + N_EBP, sv_ebp); wr32(s + N_ESI, sv_esi); wr32(s + N_EDI, sv_edi);
                wr32(s + N_ESP, esp0 + 4u);
                sd_fast_in = 0;
                return memory;
            }
        }
    }
    return nh3_470d20_fb(s, g, SELF);
}
void *sub_470d20(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_sort_disp;
    if (!m_) return tsx_470d20(state, pc, memory);   /* key off: one load, a test, a tail branch */
    SD_COUNT();
    if (m_ == 3) { void *r = nh3_470d20(state, pc, memory); if (&sa2v_bfly_acc_nv != NULL && sa2v_bfly_acc_nv != 0u) sa2v_bfly_flush(state, memory); if (&sa2v_rv2i != NULL) { sa2v_rv2i_win = 0; sa2v_rv2i_flush(); } return r; }   /* rv2i: the deferred foliage groups at the end of the pass */
    if (m_ & 2) return sd_verify((u8 *)state, pc, (u8 *)memory);
    { void *r = nh_470d20(state, pc, memory); if (&sa2v_bfly_acc_nv != NULL && sa2v_bfly_acc_nv != 0u) sa2v_bfly_flush(state, memory); if (&sa2v_rv2i != NULL) { sa2v_rv2i_win = 0; sa2v_rv2i_flush(); } return r; }
}
