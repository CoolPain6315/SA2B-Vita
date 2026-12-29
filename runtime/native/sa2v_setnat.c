/* sa2v_setnat.c: native of the SET loader 0x487F60 (SetObject_Main) with an exact fast scan in its item sweep
 * (SET-loader FPS helper 2026-10-28; work/fps-helpers-20261028/setloader/RESULT.md).
 *
 * Why (VERIFIED on the Vita, PERFORMANCE.md 03:10, evidence/ab-objwrap/1): 0x487F60 costs 0.362 ms per tick (0.98
 * calls, 371 us per call). 0x487F60 itself is a 23-instruction dispatcher; in steady play (state byte 1, one player)
 * it calls the item sweep 0x488630 (already native: sa2v_native_ninja2.c), which walks the whole SET list: in City
 * Escape 1414 entries per tick (host count), ~1380 of them get the sphere test 0x488340 against the player (inlined
 * there), and ~99.99 % of those tests miss (host: 97 hits in 1.1 M tests; 94 % of the misses are more than 3000 units
 * beyond the radius, the player moves at most 8.4 units per tick).
 *
 * What this does (run.cfg set_nat=, host env SA2V_SET_NAT; default 0 = the translated 0x487F60 calling the native
 * 0x488630, unchanged): bit 1 = 0x487F60 natively for state byte 1 with one player ([0x1DEA6C4] == 0), every other
 * case goes to the translated body (tsx_487f60) unchanged. Its sweep is the native 0x488630 of sa2v_native_ninja2.c,
 * copied unchanged, with a fast scan in front (marked "skip"): it steps over the entries that are not eligible and
 * those whose sphere test misses, decided with the guest's own arithmetic (no margin, no approximation: the same
 * float / PC24 operations as sph_488340, without its frame stores), and stops at anything else (a hit, an untested
 * kind, an input near the frame), which the copied code then runs. A missed test only writes 0x488630's frame below
 * its ESP (the four pushed arguments, the return address, the copy of x and the test's intermediate values in its
 * argument slots), [E-14h] (the radius) and sets EAX = 0, ECX = the copy of x, EDX = the kind entry. The scan sets
 * those as the miss does and remembers the latest skipped test; its frame writes are made exactly (the real test on
 * the remembered inputs) before anything could see that frame: before each guest call (0x46F610, the allocator
 * check), before an entry whose inputs lie near the frame (never in practice), and at the end. Each test rewrites all
 * six frame dwords, so the frame then holds what the guest's last test left: the result is the guest's, byte for
 * byte, including the dead stack below ESP (difftest: strict compare). After a guest call the sweep runs the copied
 * code only (a precaution; nothing the scan relies on can change otherwise: only the frame is written).
 *
 * Not reproduced (dead after the return, as in the other natives): FOP/FIP, the tag word, the integer flags and the
 * translated code's preemption checks at loop back edges. */
#include <math.h>
#include <stdint.h>
#include "sa2v_wq.h"
#include <string.h>
#include <stdio.h>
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
#endif

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#pragma clang fp contract(off)
#endif   /* gcc (the Vita): -ffp-contract=off */

/* ---- helpers: the same definitions as sa2v_native_ninja2.c (so the copied sweep computes the same) ---- */
typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
typedef void *gfn(void *, uint32_t, void *);
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) { *(f32a *)p = v; }
static inline uint32_t rd16s(const u8 *p) { int16_t v; memcpy(&v, p, 2); return (uint32_t)(int32_t)v; }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
#include "sa2v_lean.h"   /* fastr24 (docs/LEAN_ROUND.md) */
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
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
static inline float mul24(float a, float b) {
    const double p = (double)a * b;
    const double m = p < 0 ? -p : p;
    return (m >= 0x1p-125 || m == 0) ? (float)p : (float)r24_wide(p);
}
static inline uint32_t x87_quiet(uint32_t b) {
    return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b;
}
typedef struct { uint32_t eax, ecx, edx, ebx, ebp, esi, edi; } regs;
static void get_regs(const u8 *s, regs *r) {
    r->eax = rd32(s + N_EAX); r->ecx = rd32(s + N_ECX); r->edx = rd32(s + N_EDX); r->ebx = rd32(s + N_EBX);
    r->ebp = rd32(s + N_EBP); r->esi = rd32(s + N_ESI); r->edi = rd32(s + N_EDI);
}
static void put_regs(u8 *s, const regs *r) {
    wr32(s + N_EAX, r->eax); wr32(s + N_ECX, r->ecx); wr32(s + N_EDX, r->edx); wr32(s + N_EBX, r->ebx);
    wr32(s + N_EBP, r->ebp); wr32(s + N_ESI, r->esi); wr32(s + N_EDI, r->edi);
}
static void gcall_f(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, gfn *f, uint32_t va, uint32_t self) {
    wr32(g + esp - 4, ret);
    put_regs(s, r);
    wr32(s + N_ESP, esp - 4);
    f(s, va, g);
    MARK(self);
    get_regs(s, r);
}
#define gcall(s, g, r, esp, ret, f, va) gcall_f(s, g, r, esp, ret, f, va, SELF)
void *__remill_function_call(void *, uint32_t, void *);
static uint32_t icall_f(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, uint32_t target, uint32_t self) {
    wr32(g + esp - 4, ret);
    put_regs(s, r);
    wr32(s + N_ESP, esp - 4);
    __remill_function_call(s, target, g);
    MARK(self);
    get_regs(s, r);
    return rd32(s + N_ESP);
}
#define icall(s, g, r, esp, ret, target) icall_f(s, g, r, esp, ret, target, SELF)

/* 0x488340's body, copied from sa2v_native_ninja2.c (sph_488340): E = ESP at its entry, P = ECX; returns EAX */
static inline __attribute__((always_inline)) uint32_t sph_488340(u8 *g, const uint32_t E, const uint32_t P, const int p24) {
    wr32(g + E - 4, x87_quiet(rd32(g + P)));
    uint32_t eax = 0;
    float d = ldf(g + E + 4) - ldf(g + E - 4);
    stf(g + E + 4, d);
    float q = p24 ? mul24(d, d) : d * d;
    stf(g + E + 4, q);
    const float sq = ldf(g + E + 4), r2 = ldf(g + E + 0x10);
    if (!(r2 < sq)) {
        d = ldf(g + E + 8) - ldf(g + P + 4);
        stf(g + E + 8, d);
        const float dd = ldf(g + E + 8);
        const float t = p24 ? (float)r24(r24((double)dd * dd) + sq) : (float)((double)dd * dd + sq);
        stf(g + E + 4, t);
        if (!(t > r2)) {
            d = ldf(g + E + 0x0C) - ldf(g + P + 8);
            stf(g + E + 0x0C, d);
            const float de = ldf(g + E + 0x0C);
            const float u = p24 ? (float)r24(r24((double)de * de) + t) : (float)((double)de * de + t);
            stf(g + E + 4, u);
            if (!(u > r2)) eax = 1;
        }
    }
    return eax;
}

/* lean form of sph_val (run.cfg fastr24=, sa2v_lean.h): the same operations as plain float arithmetic. Pure (reads the record,
 * writes nothing), so the exactness protocol is a plain redo: when the VFP's overflow / underflow flag is up after it, the exact
 * sph_val answers (a stale flag from earlier code only costs one exact call and is cleared here: no translated speculative window
 * is open around a native call, natives call no function). fl(dd*dd) + sq in float is the double sum rounded once: both are floats,
 * 53 >= 2 * 24 + 2 (innocuous double rounding), so (float)(r24(dd*dd) + sq) = fl(fl(dd*dd) + sq); in float's normal range r24 is the
 * float conversion; outside it the flag rises and the exact function runs. */
static inline __attribute__((always_inline)) uint32_t sph_val_lean(const u8 *g, const uint32_t P, const float fpx, const float fpy,
                                                       const float fpz, const float r2) {
    const uint32_t xb = x87_quiet(rd32(g + P)); float x; memcpy(&x, &xb, 4);
    const float d = fpx - x;
    const float sq = d * d;
    if (!(r2 < sq)) {
        const float dd = fpy - ldf(g + P + 4);
        const float t = dd * dd + sq;
        if (!(t > r2)) {
            const float de = fpz - ldf(g + P + 8);
            const float u = de * de + t;
            if (!(u > r2)) return 1;
        }
    }
    return 0;
}

/* the same test without its frame writes: the guest's values (a float store and load gives back the same bits), the
 * same operations in the same order as sph_488340, so the same EAX for every input (NaNs, infinities, tiny values).
 * fpx / fpy / fpz: the player copies (the pushed arguments), r2: the pushed radius. Apart (not inlined): the fast scan
 * calls it only when its own first test cannot decide. */
static __attribute__((noinline)) uint32_t sph_val(const u8 *g, const uint32_t P, const float fpx, const float fpy,
                                                              const float fpz, const float r2, const int p24) {
    const uint32_t xb = x87_quiet(rd32(g + P)); float x; memcpy(&x, &xb, 4);
    const float d = fpx - x;
    const float sq = p24 ? mul24(d, d) : d * d;
    if (!(r2 < sq)) {
        const float dd = fpy - ldf(g + P + 4);
        const float t = p24 ? (float)r24(r24((double)dd * dd) + sq) : (float)((double)dd * dd + sq);
        if (!(t > r2)) {
            const float de = fpz - ldf(g + P + 8);
            const float u = p24 ? (float)r24(r24((double)de * de) + t) : (float)((double)de * de + t);
            if (!(u > r2)) return 1;
        }
    }
    return 0;
}

static inline __attribute__((always_inline)) uint32_t sph_val_sel(const u8 *g, const uint32_t P, const float fpx, const float fpy,
                                                      const float fpz, const float r2, const int p24) {
    if (p24 && __builtin_expect(LEAN_ON(LEAN_G_SET), 0)) {
        const uint32_t r = sph_val_lean(g, P, fpx, fpy, fpz, r2);
        const uint32_t f = lean_csr();
        if (__builtin_expect(f & LEAN_FM, 0)) {   /* a rounding left float's normal range: the exact answer */
            lean_setcsr(f & ~LEAN_FM); sa2v_lean_redo[LEAN_GI(LEAN_G_SET)]++;
            return sph_val(g, P, fpx, fpy, fpz, r2, p24);
        }
        return r;
    }
    return sph_val(g, P, fpx, fpy, fpz, r2, p24);
}

int sa2v_set_nat;          /* run.cfg set_nat= (main.c) / host env SA2V_SET_NAT: bit 1 = this native, default 0 */
uint64_t sa2v_set_first, sa2v_set_second;   /* host census: scanned entries decided by the first test / needing the full test */
uint64_t sa2v_set_skips;   /* host statistics (the difftest and the identity runs print it); not counted on the Vita */
#if defined(__arm__)
#define SKIPCOUNT() ((void)0)
#else
#define SKIPCOUNT() (sa2v_set_skips++)
#endif

/* ---- bit 2 (set_nat=3): the spatial index of the SET list (Phase 3 helper, 2026-10-28; work/phase3/RESULT.md) ----
 * Why: with bit 1 the sweep still reads every eligible entry's record (kind word, position: ~45 KB of 0x20-byte records
 * per tick in City Escape) and its kind entry, ~55 ARM instructions per entry, to prove ~1400 misses per tick.
 * What: an index over the records' static data, built when the list is first swept after a SET load. Each entry whose
 * record gives a tested kind (not (kf & 3) == 2, not kf & 4), a radius^2 that is a normal float in [2^-100, inf) and
 * positions with |v| <= ~1e18 goes in a cell (an x/z grid cell; per cell the exact float bounding box in x, y, z and the
 * largest radius^2); the others are "live" (tested as before). Per sweep the cells near the player are marked (a 64 x 64
 * query grid gives the candidates, an exact double test decides). The scan then steps over an eligible entry WITHOUT
 * reading its record when (a) flags bit 1 is clear (bit 1: the position comes from the data block, dynamic), (b) its
 * record pointer [e+8] is the one indexed, (c) its cell is not near. Such an entry's test is a certain miss: the guest's
 * final sum u >= D^2 (1 - 2^-21) - 2^-140, D = the true distance from the player copy to the cell's box (every rounding in
 * sph_488340 is relative 2^-24 on non-negative terms, nothing overflows below 1e18), and a cell is far only when D^2 >
 * r2max (1 + 1e-4) (D^2 in double). Its effects are the scan's miss effects; only the latest skipped entry's matter
 * (EAX/ECX/EDX/[E-14h] and the frame flush), and those are read from its record when the scan ends (nothing is written
 * in between). Everything the scan reads live (flags, [e+8], the data block of bit-1 entries) may change at any time.
 * What it assumes (work/phase3/RESULT.md: the writers found): the records (kind word, position) and the kind table do not
 * change between two SET loads. Checked or handled: a SET load (0x487E40 LoadSetObject, wrapped below; its callers run
 * 0x488F60 LoadStageSETFile just before it) and every call of 0x487F60 in another state (the state-2 phases that reset,
 * compact or append the list) invalidate the index; the list count, [0x1DDE274] / [0x1DDE278] (the SET file), the
 * kind-table pointer and [0x1613D04] are compared per sweep (rebuild); the slice of the kind table in use is compared
 * per sweep (memcmp, rebuild); a rotating tripwire compares 16 indexed records per sweep with their copies (a mismatch
 * is counted in sa2v_set_idx_stale, then rebuild). The record and kind spans are checked once per sweep against the
 * sweep's frame window (else no index in that sweep). After a guest call the scan is re-armed with a fresh check (the
 * callee may have changed anything). */
uint64_t sa2v_wq_mir_checks, sa2v_wq_mir_mism, sa2v_wq_mir_lazy, sa2v_wq_mir_brk[8];   /* host census: why the mirror loop ended: 0 dynamic (bit 1) / past the index, 1 record or not mirrored, 2 guard, 3 hit; 4..7 build skips: untested kind, kf&4, radius, position */
#if !defined(__arm__)
#define MIRBRK(k) (sa2v_wq_mir_brk[k]++)
#else
#define MIRBRK(k) ((void)0)
#endif
#define SI_MAXE 0x600u        /* the list's cap (0x5FF + 1) */
#define SI_KMAX 256u          /* kinds indexed (a larger kind number: live) */
#define SI_Q 64               /* query grid side */
#define SI_QREF 32768u
#define SI_FG 64              /* fine grid side (cell grouping, build only) */
#define SI_LO 0x00010000u     /* indexed records and the kind table lie in [SI_LO, SI_HI) */
#define SI_HI 0x09F00000u
typedef struct { uint32_t rec, cell; } si_ent;
typedef struct { uint32_t rec, mk; float x, y, z, r2; } si_mir;   /* compact AoS for mir_lazy scalar tail */
typedef struct __attribute__((aligned(16))) {
    float x[4], y[4], z[4], r2[4];
    uint32_t rec[4], mk[4];
} si_mir4_t; /* Wave 34A: 96-byte AoSoA block for 1-stream NEON mir_lazy */
static struct {
    int valid, failed;   /* failed: the build gave up for this signature (no retry until it changes) */
    uint32_t n, b274, b278, kptr, kbase, defrad, kt_len, rmin, rend, gen, rot, ncell, live;
    float gx0, gz0, qinv; int gw, gh;
    uint32_t nearg[SI_MAXE + 1];
    float cb[SI_MAXE][7];             /* x0 x1 y0 y1 z0 z1 r2max */
    uint16_t qoff[SI_Q * SI_Q + 1];
    uint16_t qref[SI_QREF];
    si_ent ent[SI_MAXE];
    uint32_t chk[SI_MAXE][4];         /* tripwire copies: kind word, x, y, z */
    si_mir mir[SI_MAXE];              /* wq bit 4 mirror: rec, mk (0 none, 1 indexed, 2 kf&4), pos[3], r2 */
    si_mir4_t mir4[(SI_MAXE + 3u) / 4u] __attribute__((aligned(16)));
    uint8_t mk[SI_MAXE];
    uint8_t ksnap[SI_KMAX * 16];
} si;
#if !defined(__arm__)
void (*sa2v_watch_hook_set)(const char *, uint32_t, uint32_t, uint32_t);   /* host write watch (sa2v_watch_host.c sets it) */
#endif
uint32_t sa2v_set_idx_builds, sa2v_set_idx_stale, sa2v_set_idx_fail;   /* statistics (Vita too: a few adds per SET load) */
uint64_t sa2v_set_lazy;   /* host statistics: entries stepped over without reading their record */
#if defined(__arm__)
#define LAZYCOUNT() ((void)0)
#else
#define LAZYCOUNT() (sa2v_set_lazy++)
#endif
static uint32_t si_lz_n, si_lz_seen, si_gate_off, si_gate_cnt;   /* usefulness gate (below, si_prepare) */
static int si_used_last;     /* the previous sweep's initial prepare returned 1 */
static int si_sweep_off;     /* this sweep runs without the index (gate) */
void sa2v_setidx_reset(void) { si.valid = 0; si.failed = 0; si_gate_off = 0; si_gate_cnt = 0; si_used_last = 0; si_sweep_off = 0; }
#if !defined(__arm__)
static int si_log;   /* host: SA2V_SET_IDX_LOG=1 prints each build */
#endif
#if defined(__arm__)
#define SI_FAIL(why) do { sa2v_set_idx_fail++; si.failed = 1; return; } while (0)
#else
#define SI_FAIL(why) do { sa2v_set_idx_fail++; si.failed = 1; if (sa2v_set_idx_fail < 5) { printf("SETIDX build failed: %s (n %u)\n", why, n); fflush(stdout); } return; } while (0)
#endif
static inline int si_pos_ok(uint32_t b) { return (b & 0x7FFFFFFFu) <= 0x5D5E0B6Bu; }   /* |v| <= ~1e18 (and finite) */
static inline int si_floor(double v) { const int i = (int)v; return (double)i > v ? i - 1 : i; }
static double si_dist2(const float *c, double px, double py, double pz) {
    const double dx = px < c[0] ? c[0] - px : px > c[1] ? px - c[1] : 0.0;
    const double dy = py < c[2] ? c[2] - py : py > c[3] ? py - c[3] : 0.0;
    const double dz = pz < c[4] ? c[4] - pz : pz > c[5] ? pz - c[5] : 0.0;
    return dx * dx + dy * dy + dz * dz;
}
/* Wave 67B: forward-declare si_mir_only so si_build skips cell/query grid when mir_prepare (wq & 4 NEON AoSoA) is active */
static int si_mir_only;
static int si_has_grid;
/* build from the current memory (reads only); n = the list count, kbase = the kind table */
static __attribute__((noinline, cold)) void si_build(const u8 *g, uint32_t n, uint32_t kbase) {
    static uint16_t fmap[SI_FG * SI_FG], cnt[SI_Q * SI_Q];
    static uint8_t idx[SI_MAXE];
    si.valid = 0; si.failed = 0; sa2v_set_idx_builds++;
    si.n = n; si.b274 = rd32(g + 0x01DDE274u); si.b278 = rd32(g + 0x01DDE278u); si.kptr = rd32(g + 0x01DDE268u);
    si.kbase = kbase; si.defrad = rd32(g + 0x01613D04u); si.kt_len = 0;
    if (n == 0 || n > SI_MAXE || kbase < SI_LO || kbase >= SI_HI - SI_KMAX * 16u) SI_FAIL("count or kind table");
    float X0 = 3e38f, X1 = -3e38f, Z0 = 3e38f, Z1 = -3e38f;
    uint32_t kmax = 0, rmin = 0xFFFFFFFFu, rmax = 0, nidx = 0, nk4 = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t e = 0x01DDE280u + 16u * i, rec = rd32(g + e + 8);
        si.ent[i].rec = rec; si.ent[i].cell = 0xFFFFFFFFu; idx[i] = 0; si.mk[i] = 0;
        if (rec < SI_LO || rec >= SI_HI) continue;
        const uint32_t kw = rd16z(g + rec) & 0x7FFFu;
        if (kw >= SI_KMAX) continue;
        const uint32_t k = kbase + 16u * kw, kf = rd16s(g + k + 2);
        if ((kf & 3u) == 2u) { MIRBRK(4); continue; }   /* untested kinds (spawned without a test): live */
        const int k4 = (kf & 4u) != 0;   /* tested only while [1A5A33Ch] != 0: mirror only (never in the cells), see mir_lazy */
        const uint32_t rb = (kf & 1u) ? rd32(g + k + 4) : si.defrad;
        if (rb < 0x0D800000u || rb >= 0x7F800000u) { MIRBRK(6); continue; }   /* radius^2 positive, normal, >= 2^-100, finite */
        const uint32_t xb = rd32(g + rec + 8), yb = rd32(g + rec + 12), zb = rd32(g + rec + 16);
        if (!si_pos_ok(xb) || !si_pos_ok(yb) || !si_pos_ok(zb)) { MIRBRK(7); continue; }
        float x, z; memcpy(&x, &xb, 4); memcpy(&z, &zb, 4);
        if (!k4) {
            if (x < X0) X0 = x;
            if (x > X1) X1 = x;
            if (z < Z0) Z0 = z;
            if (z > Z1) Z1 = z;
        }
        if (kw > kmax) kmax = kw;
        if (rec < rmin) rmin = rec;
        if (rec > rmax) rmax = rec;
        si.chk[i][0] = rd16z(g + rec); si.chk[i][1] = xb; si.chk[i][2] = yb; si.chk[i][3] = zb;
        if (k4) { si.mk[i] = 2; nk4++; continue; }
        idx[i] = 1; nidx++; si.mk[i] = 1;
    }
    /* wq bit 4 mirror: the indexed entries' position and radius^2 (static data, like the index's own copies) */
    for (uint32_t i = 0; i < n; i++) {
        si_mir4_t *m4 = &si.mir4[i >> 2];
        const unsigned ln = i & 3u;
        si.mir[i].rec = si.ent[i].rec;
        si.mir[i].mk = si.mk[i];
        si.mir[i].r2 = 0.0f;
        m4->rec[ln] = si.ent[i].rec;
        m4->mk[ln] = si.mk[i];
        m4->x[ln] = 0.0f; m4->y[ln] = 0.0f; m4->z[ln] = 0.0f; m4->r2[ln] = 0.0f;
        if (!si.mk[i]) continue;
        const uint32_t k = kbase + 16u * (si.chk[i][0] & 0x7FFFu), kf = rd16s(g + k + 2);
        const uint32_t rb = (kf & 1u) ? rd32(g + k + 4) : si.defrad;
        memcpy(&si.mir[i].x, &si.chk[i][1], 4); memcpy(&si.mir[i].y, &si.chk[i][2], 4); memcpy(&si.mir[i].z, &si.chk[i][3], 4);
        memcpy(&si.mir[i].r2, &rb, 4);   /* radius^2 positive, normal, >= 2^-100 (the index's own condition above) */
        m4->x[ln] = si.mir[i].x; m4->y[ln] = si.mir[i].y; m4->z[ln] = si.mir[i].z; m4->r2[ln] = si.mir[i].r2;
    }
    /* cells: a fine x/z grid (at most SI_FG x SI_FG, cells >= 256 units) — skipped when si_mir_only (wq & 4 NEON AoSoA) */
    uint32_t nc = 0;
    si_has_grid = !si_mir_only;
    if (nidx && !si_mir_only) {
        double fs = ((double)X1 - X0 > (double)Z1 - Z0 ? (double)X1 - X0 : (double)Z1 - Z0) / (SI_FG - 1);
        if (fs < 256.0) fs = 256.0;
        for (int q = 0; q < SI_FG * SI_FG; q++) fmap[q] = 0xFFFFu;
        for (uint32_t i = 0; i < n; i++) {
            if (!idx[i]) continue;
            float x, y, z, r2; memcpy(&x, &si.chk[i][1], 4); memcpy(&y, &si.chk[i][2], 4); memcpy(&z, &si.chk[i][3], 4);
            const uint32_t k = kbase + 16u * (si.chk[i][0] & 0x7FFFu), kf = rd16s(g + k + 2);
            const uint32_t rb = (kf & 1u) ? rd32(g + k + 4) : si.defrad; memcpy(&r2, &rb, 4);
            int cx = (int)(((double)x - X0) / fs), cz = (int)(((double)z - Z0) / fs);
            if (cx > SI_FG - 1) cx = SI_FG - 1;
            if (cz > SI_FG - 1) cz = SI_FG - 1;
            uint16_t *m = &fmap[cz * SI_FG + cx];
            if (*m == 0xFFFFu) { *m = (uint16_t)nc; float *c = si.cb[nc]; c[0] = c[1] = x; c[2] = c[3] = y; c[4] = c[5] = z; c[6] = r2; nc++; }
            float *c = si.cb[*m];
            if (x < c[0]) c[0] = x;
            if (x > c[1]) c[1] = x;
            if (y < c[2]) c[2] = y;
            if (y > c[3]) c[3] = y;
            if (z < c[4]) c[4] = z;
            if (z > c[5]) c[5] = z;
            if (r2 > c[6]) c[6] = r2;
            si.ent[i].cell = *m;
        }
    }
    si.ncell = nc; si.live = nc;
    for (uint32_t i = 0; i < n; i++) if (si.ent[i].cell == 0xFFFFFFFFu) si.ent[i].cell = si.live;
    for (uint32_t c = 0; c <= nc; c++) si.nearg[c] = 0;
    si.gen = 1;
    /* the query grid: cell c is a candidate in every query square that its box grown by R = sqrt(r2max) (1 + 1e-3) + 1
     * meets (a player whose square does not list c is > R from c's box in x or z, so D^2 > r2max (1 + 1e-4): far); a
     * player outside the grid (one square of padding around every grown box) is far from every cell. The square size
     * starts at 1/60 of the extent (>= 256) and doubles until the references fit. */
    si.gw = si.gh = 0;
    if (nc) {
        double ex0 = 1e300, ex1 = -1e300, ez0 = 1e300, ez1 = -1e300;
        for (uint32_t c = 0; c < nc; c++) {
            const float *b = si.cb[c]; const double R = sqrt((double)b[6]) * 1.001 + 1.0;
            if (b[0] - R < ex0) ex0 = b[0] - R;
            if (b[1] + R > ex1) ex1 = b[1] + R;
            if (b[4] - R < ez0) ez0 = b[4] - R;
            if (b[5] + R > ez1) ez1 = b[5] + R;
        }
        double qs = (ex1 - ex0 > ez1 - ez0 ? ex1 - ex0 : ez1 - ez0) / (SI_Q - 4);
        if (qs < 256.0) qs = 256.0;
        for (int tries = 0;; tries++, qs *= 2) {
            if (tries == 8) SI_FAIL("query grid references");
            si.gx0 = (float)(ex0 - qs); si.gz0 = (float)(ez0 - qs);   /* one square of padding */
            si.qinv = (float)(1.0 / qs);
            const double gx0 = si.gx0, gz0 = si.gz0, qinv = si.qinv;   /* the stored (float) values are the ones used per sweep */
            const int gw = si_floor((ex1 - gx0) * qinv) + 2, gh = si_floor((ez1 - gz0) * qinv) + 2;
            if (gw > SI_Q || gh > SI_Q || gw < 1 || gh < 1) SI_FAIL("query grid size");
            uint32_t t = 0;
            for (int pass = 0; pass < 2; pass++) {
                for (int q = 0; q < SI_Q * SI_Q; q++) cnt[q] = 0;
                for (uint32_t c = 0; c < nc; c++) {
                    const float *b = si.cb[c]; const double R = sqrt((double)b[6]) * 1.001 + 1.0;
                    int a0 = si_floor((b[0] - R - gx0) * qinv), a1 = si_floor((b[1] + R - gx0) * qinv);
                    int c0 = si_floor((b[4] - R - gz0) * qinv), c1 = si_floor((b[5] + R - gz0) * qinv);
                    if (a0 < 0) a0 = 0;
                    if (c0 < 0) c0 = 0;
                    if (a1 > gw - 1) a1 = gw - 1;
                    if (c1 > gh - 1) c1 = gh - 1;
                    for (int qz = c0; qz <= c1; qz++) for (int qx = a0; qx <= a1; qx++) {
                        const int q = qz * SI_Q + qx;
                        if (pass) si.qref[si.qoff[q] + cnt[q]] = (uint16_t)c;
                        cnt[q]++;
                    }
                }
                if (!pass) {
                    t = 0;
                    for (int q = 0; q < SI_Q * SI_Q; q++) { si.qoff[q] = (uint16_t)(t > 0xFFFFu ? 0xFFFFu : t); t += cnt[q]; }
                    si.qoff[SI_Q * SI_Q] = (uint16_t)(t > 0xFFFFu ? 0xFFFFu : t);
                    if (t > SI_QREF) break;   /* too many: a larger square */
                }
            }
            if (t > SI_QREF) continue;
#if !defined(__arm__)
            if (si_log) { double rmx = 0; unsigned h[6] = {0}, mx = 0; for (int q = 0; q < SI_Q * SI_Q; q++) if (cnt[q] > mx) mx = cnt[q];
              for (uint32_t c2 = 0; c2 < nc; c2++) { const double r = sqrt((double)si.cb[c2][6]); if (r > rmx) rmx = r; h[r < 100 ? 0 : r < 300 ? 1 : r < 1000 ? 2 : r < 3000 ? 3 : r < 10000 ? 4 : 5]++; }
              printf("SETIDX build: n %u indexed %u cells %u x %.0f..%.0f z %.0f..%.0f grid %dx%d square %.0f refs %u (max %u per square) max_r %.0f cells by r <100 %u <300 %u <1k %u <3k %u <10k %u more %u\n",
                     n, nidx, nc, X0, X1, Z0, Z1, gw, gh, 1.0 / qinv, t, mx, rmx, h[0], h[1], h[2], h[3], h[4], h[5]); fflush(stdout); }
#endif
            si.gw = gw; si.gh = gh;
            break;
        }
    }
    si.kt_len = (nidx | nk4) ? 16u * (kmax + 1u) : 0;
    memcpy(si.ksnap, g + kbase, si.kt_len);
    si.rmin = (nidx | nk4) ? rmin : 0; si.rend = (nidx | nk4) ? rmax + 0x20u : 0;
    si.rot = 0;
    si.valid = 1;
#if !defined(__arm__)
    if (sa2v_watch_hook_set && si.rend) sa2v_watch_hook_set("setrecords", si.rmin, si.rend, 0x20);   /* host write watch */
#endif
}
#if !defined(__arm__)
/* host tests only (work/phase3/setidx_diff.sh): build the index from the current memory, as the next sweep would */
void sa2v_setidx_prebuild(const uint8_t *g) {
    sa2v_setidx_reset();
    si_build(g, (uint32_t)(int32_t)(int16_t)rd16z(g + 0x01DDE270u), rd32(g + rd32(g + 0x01DDE268u) + 4u));
}
#endif
/* Usefulness gate (obj-cpu, 2026-11-04): the index only pays when many eligible entries lie in far cells (City Escape ~1340 of
 * 1414 entries per sweep, Green Forest ~1450, White Jungle ~1620). On the small hunting stages (Security Hall, Aquatic Mine: all cells
 * near; Dry Lagoon ~475) its per-entry loads cost more than they save (host 14-16 us -> 16-20 us per sweep, VERIFIED
 * work/oc/rp*.log). So: an initial sweep decides: lazy steps of the last indexed sweep < SI_MINLZ -> the index is switched off
 * (a plain fast scan, results identical) and re-probed once every SI_REPROBE sweeps. Only the choice of scan changes. */
#define SI_MINLZ 800u
#define SI_REPROBE 256u
/* per scan (armed): 1 = the index may be used now (fx/fy/fz: the player copies; [W0, W0 + WN): the frame window) */
static __attribute__((noinline)) int si_prepare_core(const u8 *g, uint32_t n, uint32_t kbase, float fx, float fy, float fz, uint32_t W0, uint32_t WN);
static __attribute__((noinline)) int mir_prepare(const u8 *g, uint32_t n, uint32_t kbase, float fx, float fy, float fz, uint32_t W0, uint32_t WN) {
    si_mir_only = 1; const int r = si_prepare_core(g, n, kbase, fx, fy, fz, W0, WN); si_mir_only = 0; return r;
}
static __attribute__((noinline)) int si_prepare(const u8 *g, uint32_t n, uint32_t kbase, float fx, float fy, float fz, uint32_t W0, uint32_t WN, int first) {
    if (first) {   /* a sweep's initial prepare: judge the previous sweep (re-armed prepares after guest calls skip this) */
        if (si_used_last) {
            const uint32_t d = si_lz_n - si_lz_seen;
            si_gate_off = d < SI_MINLZ; si_gate_cnt = 0;
        }
        si_lz_seen = si_lz_n; si_used_last = 0;
        if (si_gate_off && ++si_gate_cnt < SI_REPROBE) { si_sweep_off = 1; return 0; }   /* off: the plain scan, also after guest calls */
        si_sweep_off = 0;
        const int r = si_prepare_core(g, n, kbase, fx, fy, fz, W0, WN);
        si_used_last = r;
        return r;
    }
    if (si_sweep_off) return 0;
    return si_prepare_core(g, n, kbase, fx, fy, fz, W0, WN);
}
static __attribute__((noinline)) int si_prepare_core(const u8 *g, uint32_t n, uint32_t kbase, float fx, float fy, float fz, uint32_t W0, uint32_t WN) {
    const int same = si.n == n && si.kbase == kbase && si.kptr == rd32(g + 0x01DDE268u) && si.b274 == rd32(g + 0x01DDE274u) &&
                     si.b278 == rd32(g + 0x01DDE278u) && si.defrad == rd32(g + 0x01613D04u);
    if (!si.valid && si.failed && same) return 0;
    if (!si.valid || !same || (!si_mir_only && !si_has_grid)) {
        si_build(g, n, kbase);
    } else if (si.kt_len) {
        /* Wave 32: rotating 256-byte slice check per tick (full 4 KB every 16 ticks, matching record tripwire below) */
        static uint32_t kt_rot;
        const uint32_t off = (kt_rot < si.kt_len) ? kt_rot : 0u;
        const uint32_t len = (si.kt_len - off > 256u) ? 256u : (si.kt_len - off);
        kt_rot = (off + len >= si.kt_len) ? 0u : (off + len);
        if (__builtin_expect(memcmp(si.ksnap + off, g + kbase + off, len) != 0, 0)) si_build(g, n, kbase);
    }
    if (!si.valid) return 0;
    /* the tripwire: 4 indexed records per scan against their copies (Wave 34A: 16->4 saves 12 cold DRAM misses/tick) */
    for (int t = 0; t < 4; t++) {
        const uint32_t i = si.rot; si.rot = i + 1 >= si.n ? 0 : i + 1;
        if (!si.mk[i]) continue;
        const uint32_t rec = si.ent[i].rec;
        if (rd16z(g + rec) != si.chk[i][0] || rd32(g + rec + 8) != si.chk[i][1] || rd32(g + rec + 12) != si.chk[i][2] || rd32(g + rec + 16) != si.chk[i][3]) {
            sa2v_set_idx_stale++;
#if !defined(__arm__)
            printf("SETIDX tripwire: record %u at %08x changed (kind %04x -> %04x)\n", i, rec, si.chk[i][0], rd16z(g + rec)); fflush(stdout);
#endif
            si_build(g, n, kbase);
            if (!si.valid) return 0;
            break;
        }
    }
    /* the spans a stepped-over entry would read, against the frame window (the scan's per-entry checks, done once) */
    if (si.rend && !(si.rend + 0x20u <= W0 || W0 + WN + 0x20u <= si.rmin)) return 0;
    if (si.kt_len && !(kbase + si.kt_len + 0x20u <= W0 || W0 + WN + 0x20u <= kbase)) return 0;
    uint32_t pb[3]; memcpy(&pb[0], &fx, 4); memcpy(&pb[1], &fy, 4); memcpy(&pb[2], &fz, 4);
    if (!si_pos_ok(pb[0]) || !si_pos_ok(pb[1]) || !si_pos_ok(pb[2])) return 0;   /* a NaN / huge player: every test live */
    if (si_mir_only) return 1;   /* wq bit 4: the mirror needs no near-cell marks */
    const uint32_t gen = ++si.gen;
    if (gen == 0) { for (uint32_t c = 0; c <= si.ncell; c++) si.nearg[c] = 0; si.gen = 1; return 0; }   /* wrapped */
    si.nearg[si.live] = gen;
    if (si.gw) {
        const double px = fx, py = fy, pz = fz;
        const double ax = (px - (double)si.gx0) * (double)si.qinv, az = (pz - (double)si.gz0) * (double)si.qinv;
        if (ax >= 0 && az >= 0 && ax < si.gw && az < si.gh) {
            const int q = (int)az * SI_Q + (int)ax;
            for (uint32_t j = si.qoff[q]; j < si.qoff[q + 1]; j++) {
                const uint32_t c = si.qref[j];
                if (!(si_dist2(si.cb[c], px, py, pz) > (double)si.cb[c][6] * 1.0001)) si.nearg[c] = gen;
            }
        }
    }
    return 1;
}

/* the frame writes of a skipped first test, made exactly (the real sphere test on the same inputs) */
static __attribute__((noinline)) void set_flush(u8 *g, uint32_t T, uint32_t rad, uint32_t px, uint32_t py, uint32_t pz, uint32_t P, int p24) {
    wr32(g + T - 4, rad); wr32(g + T - 8, pz); wr32(g + T - 0x0C, py); wr32(g + T - 0x10, px);
    wr32(g + T - 0x14, 0x0048871Cu); (void)sph_488340(g, T - 0x14, P, p24);
}

/* the index's inner loop: from entry e (number i, c entries after it) it steps over the entries that are not eligible
 * and the eligible ones the index proves to miss (bit 1 clear, record pointer as indexed, cell far); it stops at the
 * first other entry. lz: the latest such eligible entry (0: none). Returns 1 when the list is done (c < 0). Apart and
 * small, so its few values stay in registers. */
static __attribute__((noinline)) int si_lazy(const u8 *g, uint32_t *pe, int32_t *pc, uint32_t *pi, uint32_t *plz) {
    uint32_t e = *pe, i = *pi, lz = *plz; int32_t c = *pc;
    const uint32_t gen = si.gen, sn = si.n; const uint32_t *const ng = si.nearg; const si_ent *const se = si.ent;
    int done = 0;
    for (;;) {
        __builtin_prefetch(g + e + 0x100);
        const uint32_t f = rd16z(g + e + 2);
        if ((f & 0x8001u) == 0x8000u) {   /* eligible: bit 15 set, bit 0 clear */
            if ((f & 2u) || i >= sn) break;
            const uint32_t rec = rd32(g + e + 8);
            if (rec != se[i].rec || ng[se[i].cell] == gen) break;
            lz = e; LAZYCOUNT(); si_lz_n++;
        }
        e += 0x10; i++;
        if (--c < 0) { done = 1; break; }
    }
    *pe = e; *pi = i; *pc = c; *plz = lz;
    return done;
}

/* ---- wq bit 4: the SET sweep mirror (world-query service, docs/WORLD_QUERY.md) ----
 * Same job as si_lazy, but decided per entry from the mirrored position / radius^2 (one sequential array instead of the record + kind-table pointer
 * chase of the plain scan, ~3 cache lines per entry): an eligible entry (flags bit 15 set, bit 0 clear, bit 1 clear = static position, its record
 * pointer the indexed one, a mirrored entry) whose sphere test provably misses is stepped over without reading its record; the first entry it
 * cannot prove (a hit, a guard failure, a dynamic or unindexed entry) ends the loop and goes through the code below as before. The test is
 * 0x488340's own arithmetic in plain float: with the differences zero or in [2^-60, 2^60) every square and sum lies in float's normal range, where
 * the x87's PC24 sequence and single-precision float arithmetic are the same numbers (each op one correctly rounded + - * of float operands,
 * double rounding through the PC24 helper being innocuous); guards fail -> the entry is left to the exact code. Requires PC24 (the caller). */
extern int sa2v_wq __attribute__((weak));

static inline int mir_dok(float d) { uint32_t b; memcpy(&b, &d, 4); b &= 0x7FFFFFFFu; return b == 0 || b - 0x21800000u < 0x3C000000u; }
static __attribute__((noinline)) int mir_lazy(const u8 *g, uint32_t *pe, int32_t *pc, uint32_t *pi, uint32_t *plz, const float fx, const float fy, const float fz) {
    uint32_t e = *pe, i = *pi, lz = *plz; int32_t c = *pc;
    const uint32_t sn = si.n; const si_mir *const sm = si.mir;
    const int f33c = rd32(g + 0x01A5A33Cu) != 0;   /* kind flag 4 entries are tested only while this is non-zero (else the guest spawns them untested) */
    int done = 0;
#if defined(__ARM_NEON)
    /* Wave 34A: align i up to 4-entry mir4 boundary (0..3 scalar steps) so mid-list resumes still enter NEON */
    while ((i & 3u) != 0u && c >= 0 && i < sn) {
        const uint32_t f = rd16z(g + e + 2);
        if ((f & 0x8001u) == 0x8000u) {
            if ((f & 2u)) { *pe = e; *pi = i; *pc = c; *plz = lz; return 0; }
            const si_mir *m = &sm[i];
            if (rd32(g + e + 8) != m->rec || !m->mk || (m->mk == 2u && !f33c)) { *pe = e; *pi = i; *pc = c; *plz = lz; return 0; }
            const float r2 = m->r2;
            const float d0 = fx - m->x;
            if (!mir_dok(d0)) { *pe = e; *pi = i; *pc = c; *plz = lz; return 0; }
            const float s0 = d0 * d0;
            if (!(s0 > r2)) {
                const float d1 = fy - m->y;
                if (!mir_dok(d1)) { *pe = e; *pi = i; *pc = c; *plz = lz; return 0; }
                const float t1 = d1 * d1 + s0;
                if (!(t1 > r2)) {
                    const float d2 = fz - m->z;
                    if (!mir_dok(d2) || !(d2 * d2 + t1 > r2)) { *pe = e; *pi = i; *pc = c; *plz = lz; return 0; }
                }
            }
            lz = e;
        }
        e += 0x10; i++;
        if (--c < 0) { *pe = e; *pi = i; *pc = c; *plz = lz; return 1; }
    }
    if ((i & 3u) == 0u) {
        const float32x4_t vfx = vdupq_n_f32(fx), vfy = vdupq_n_f32(fy), vfz = vdupq_n_f32(fz);
        const uint32x4_t vm_8001 = vdupq_n_u32(0x8001u), vm_8000 = vdupq_n_u32(0x8000u);
        const uint32x4_t vm_lo = vdupq_n_u32(0x21800000u), vm_rng = vdupq_n_u32(0x3C000000u);
        const uint32x4_t vlane = { 1u, 2u, 4u, 8u };
        const uint32_t mk_max = f33c ? 1u : 0u;
        const si_mir4_t *mp = &si.mir4[i >> 2];
        while (c >= 3 && i + 4u <= sn) {
            __builtin_prefetch(g + e + 0x100);
            __builtin_prefetch(mp + 3);
            const uint32x4x4_t raw = vld4q_u32((const uint32_t *)(const void *)(g + e));
            const uint32x4_t fl = vshrq_n_u32(raw.val[0], 16);
            const uint32x4_t elig = vceqq_u32(vandq_u32(fl, vm_8001), vm_8000);

            /* Wave 34A: AoSoA 1-stream + zero-spill NEON (vabsq_f32, imm #0/#1/#2, 1-cmp mk_ok) */
            const uint32x4_t is_dyn = vtstq_u32(fl, vdupq_n_u32(2u));
            const uint32x4_t rec_ok = vceqq_u32(raw.val[2], vld1q_u32(mp->rec));
            const uint32x4_t vmk = vld1q_u32(mp->mk);
            const uint32x4_t mk_ok = vcleq_u32(vsubq_u32(vmk, vdupq_n_u32(1u)), vdupq_n_u32(mk_max));
            const float32x4_t vr2 = vld1q_f32(mp->r2);

            const float32x4_t vdx = vsubq_f32(vfx, vld1q_f32(mp->x));
            const uint32x4_t adx = vreinterpretq_u32_f32(vabsq_f32(vdx));
            const uint32x4_t dokx = vorrq_u32(vceqq_u32(adx, vdupq_n_u32(0u)), vcltq_u32(vsubq_u32(adx, vm_lo), vm_rng));
            const float32x4_t sqx = vmulq_f32(vdx, vdx);
            uint32x4_t miss = vandq_u32(dokx, sa2v_vcgt_f32(sqx, vr2));

            const float32x4_t vdy = vsubq_f32(vfy, vld1q_f32(mp->y));
            const uint32x4_t ady = vreinterpretq_u32_f32(vabsq_f32(vdy));
            const uint32x4_t doky = vandq_u32(dokx, vorrq_u32(vceqq_u32(ady, vdupq_n_u32(0u)), vcltq_u32(vsubq_u32(ady, vm_lo), vm_rng)));
            const float32x4_t txy = vaddq_f32(vmulq_f32(vdy, vdy), sqx);
            miss = vorrq_u32(miss, vandq_u32(doky, sa2v_vcgt_f32(txy, vr2)));

            const float32x4_t vdz = vsubq_f32(vfz, vld1q_f32(mp->z));
            const uint32x4_t adz = vreinterpretq_u32_f32(vabsq_f32(vdz));
            const uint32x4_t dokz = vandq_u32(doky, vorrq_u32(vceqq_u32(adz, vdupq_n_u32(0u)), vcltq_u32(vsubq_u32(adz, vm_lo), vm_rng)));
            const float32x4_t uxyz = vaddq_f32(vmulq_f32(vdz, vdz), txy);
            miss = vorrq_u32(miss, vandq_u32(dokz, sa2v_vcgt_f32(uxyz, vr2)));

            const uint32x4_t ok4 = vbicq_u32(vandq_u32(rec_ok, vandq_u32(mk_ok, miss)), is_dyn);
            const uint32x4_t need = vbicq_u32(elig, ok4);
            const uint32x4_t ebits = vandq_u32(elig, vlane);
            const uint32x2_t ns2 = vorr_u32(vget_low_u32(need), vget_high_u32(need));
            const uint32x2_t es2 = vorr_u32(vget_low_u32(ebits), vget_high_u32(ebits));
            const uint32x2_t fused = vorr_u32(vtrn_u32(ns2, es2).val[0], vtrn_u32(ns2, es2).val[1]);
            const uint64_t f64 = vget_lane_u64(vreinterpret_u64_u32(fused), 0);
            if (__builtin_expect((uint32_t)f64 == 0u, 1)) {
                const uint32_t emask = (uint32_t)(f64 >> 32);
                if (emask) lz = e + 16u * (31u - (uint32_t)__builtin_clz(emask));
                e += 64u; i += 4u; c -= 4; mp++;
                continue;
            }
            break;
        }
        if (c < 0) { *pe = e; *pi = i; *pc = c; *plz = lz; return 1; }
    }
#endif
    for (;;) {
        __builtin_prefetch(g + e + 0x100);
        __builtin_prefetch(&sm[i + 6u]);
        const uint32_t f = rd16z(g + e + 2);
        if ((f & 0x8001u) == 0x8000u) {   /* eligible: bit 15 set, bit 0 clear */
            if ((f & 2u) || i >= sn) { MIRBRK(0); break; }
            const si_mir *m = &sm[i];
            if (rd32(g + e + 8) != m->rec || !m->mk || (m->mk == 2u && !f33c)) { MIRBRK(1); break; }
            const float r2 = m->r2;
            const float d = fx - m->x;
            if (!mir_dok(d)) { MIRBRK(2); break; }
            const float sq = d * d;
            if (!(r2 < sq)) {
                const float dd = fy - m->y;
                if (!mir_dok(dd)) { MIRBRK(2); break; }
                const float t = dd * dd + sq;
                if (!(t > r2)) {
                    const float de = fz - m->z;
                    if (!mir_dok(de)) { MIRBRK(2); break; }
                    const float u = de * de + t;
                    if (!(u > r2)) { MIRBRK(3); break; }   /* a hit: the exact code spawns */
                }
            }
            lz = e;
#if !defined(__arm__)
            sa2v_wq_mir_lazy++;
#endif
        }
        e += 0x10; i++;
        if (--c < 0) { done = 1; break; }
    }
    *pe = e; *pi = i; *pc = c; *plz = lz;
    return done;
}

/* the fast scan (bit 1), with the index (bit 2: ix): from entry o->e with o->c entries after it, it steps over the
 * entries that are not eligible (nothing changes) and the eligible ones whose sphere test misses (sph_val: the guest's
 * arithmetic without its frame writes; with ix, those of far cells without reading them). It stops at anything else.
 * Reads only. Out: o->e / o->c the stop entry (c < 0: the list is done), o->any (a test was skipped), the latest skipped
 * test's rad / xb (the copy of x) / kp (kind entry) / pend_p (its position). */
typedef struct { uint32_t e; int32_t c; int any; uint32_t rad, xb, kp, pend_p; } scan_res;
static inline __attribute__((always_inline)) void scan_run(const u8 *g, scan_res *o, const int ix, const uint32_t kbase,
    const uint32_t W0, const uint32_t WN, const float fx, const float fy, const float fz, const int p24) {
    uint32_t e = o->e, rad = 0, xb = 0, kp = 0, lz = 0, pend_p = o->pend_p; int32_t c = o->c; int any = 0;
    uint32_t i = (e - 0x01DDE280u) >> 4;   /* index (ix): the entry number, run with e */
    for (;;) {
        if (ix) {   /* index: the inner loop first; the entry it stops at goes through the code below */
            const uint32_t lz0 = lz;
            const int done = ix == 2 ? mir_lazy(g, &e, &c, &i, &lz, fx, fy, fz) : si_lazy(g, &e, &c, &i, &lz);
            if (lz != lz0) any = 1;
            if (done) break;
        }
        if (!ix) {   /* prefetch (no effect on results): the record 8 entries ahead and the entries */
            const uint32_t pe = rd32(g + e + 0x88);
            __builtin_prefetch(g + pe); __builtin_prefetch(g + pe + 0x14); __builtin_prefetch(g + e + 0x100);
        } else __builtin_prefetch(g + e + 0x100);
        const uint32_t f = rd16s(g + e + 2);
        if ((int32_t)f < 0 && !(f & 1)) {
            const uint32_t rec = rd32(g + e + 8);
            if (rec - W0 < WN + 0x14u) goto out;
            const uint32_t k = ((rd16z(g + rec) & 0x7FFFu) << 4) + kbase;
            if (k - W0 < WN + 8u) goto out;
            const uint32_t kf = rd16s(g + k + 2);
            if ((kf & 3u) == 2u || ((kf & 4u) && rd32(g + 0x01A5A33Cu) == 0)) goto out;   /* an untested kind: spawn */
            const uint32_t rb = x87_quiet(rd32(g + ((kf & 1u) ? k + 4u : 0x01613D04u)));
            const uint32_t P = (f & 2u) ? rd32(g + e + 0x0C) + 0x0Cu : rec + 8u;
            if (P - W0 < WN + 0x0Cu) goto out;
            float r2; memcpy(&r2, &rb, 4);
            /* the first test inline: with r2 a positive float >= 2^-124 (the integer test on its bits),
             * r2 < fl(dx * dx) puts the product in float's normal range, where PC24's 24-bit product
             * (mul24) and the plain float product are the same number, so this is 0x488340's own miss at
             * its first test; anything else goes through the whole test (sph_val) */
            const float d = fx - ldf(g + P);
#if !defined(__arm__)
            if (rb - 0x01800000u < 0x7E000000u && r2 < d * d) sa2v_set_first++; else sa2v_set_second++;   /* host census (docs/WORLD_QUERY.md): first-test misses vs entries needing the full test */
#endif
            if (!(rb - 0x01800000u < 0x7E000000u && r2 < d * d) && sph_val_sel(g, P, fx, fy, fz, r2, p24)) goto out;   /* a hit */
            rad = rb; xb = x87_quiet(rd32(g + P)); kp = k; any = 1; pend_p = P; lz = 0; SKIPCOUNT();
        }
        e += 0x10; i++;
        if (--c < 0) break;
    }
out:
    if (lz) {   /* index: the latest stepped-over entry was not read: its miss effects, from its record now */
        const uint32_t rec = rd32(g + lz + 8), k = ((rd16z(g + rec) & 0x7FFFu) << 4) + kbase, kf = rd16s(g + k + 2);
        rad = x87_quiet(rd32(g + ((kf & 1u) ? k + 4u : 0x01613D04u))); pend_p = rec + 8u; xb = x87_quiet(rd32(g + pend_p)); kp = k;
    }
    o->e = e; o->c = c; o->any = any; o->rad = rad; o->xb = xb; o->kp = kp; o->pend_p = pend_p;
}

#if !defined(__arm__)
static void st_spawn(uint32_t e, uint32_t obj);
static int si_check;
#else
#define si_check 0
#endif
static uint64_t si_checks, si_mism;   /* index verify (set_nat bit 4; host: also SA2V_SET_IDX_CHECK=1): checks and mismatches, Vita too */
static __attribute__((noinline)) void si_compare(const scan_res *a, const scan_res *b) {
    si_checks++;
    if (a->e != b->e || a->c != b->c || a->any != b->any || (a->any && (a->rad != b->rad || a->xb != b->xb || a->kp != b->kp)) || a->pend_p != b->pend_p) {
#if !defined(__arm__)
        if (si_mism < 10) { printf("SETIDX MISMATCH scan %llu: e %08x/%08x c %d/%d any %d/%d rad %08x/%08x xb %08x/%08x kp %08x/%08x P %08x/%08x\n", (unsigned long long)si_checks, a->e, b->e, a->c, b->c, a->any, b->any, a->rad, b->rad, a->xb, b->xb, a->kp, b->kp, a->pend_p, b->pend_p); fflush(stdout); }
#endif
        si_mism++;
    }
}
static __attribute__((noinline)) void mir_compare(const scan_res *a, const scan_res *b) {   /* wq bit 16: the plain scan (a) against the mirror scan (b) */
    sa2v_wq_mir_checks++;
#if !defined(__arm__)
    if ((sa2v_wq_mir_checks & 0xFFu) == 0) { printf("SETMIR checks %llu mismatches %llu lazy_steps %llu breaks dyn/pastindex %llu rec/unmirrored %llu guard %llu hit %llu | build skips: untested %llu kf&4 %llu radius %llu pos %llu\n", (unsigned long long)sa2v_wq_mir_checks, (unsigned long long)sa2v_wq_mir_mism, (unsigned long long)sa2v_wq_mir_lazy, (unsigned long long)sa2v_wq_mir_brk[0], (unsigned long long)sa2v_wq_mir_brk[1], (unsigned long long)sa2v_wq_mir_brk[2], (unsigned long long)sa2v_wq_mir_brk[3], (unsigned long long)sa2v_wq_mir_brk[4], (unsigned long long)sa2v_wq_mir_brk[5], (unsigned long long)sa2v_wq_mir_brk[6], (unsigned long long)sa2v_wq_mir_brk[7]); fflush(stdout); }
#endif
    if (a->e != b->e || a->c != b->c || a->any != b->any || (a->any && (a->rad != b->rad || a->xb != b->xb || a->kp != b->kp)) || a->pend_p != b->pend_p) {
        sa2v_wq_mir_mism++;
#if !defined(__arm__)
        if (sa2v_wq_mir_mism < 10) { printf("SETMIR MISMATCH scan %llu: e %08x/%08x c %d/%d any %d/%d rad %08x/%08x xb %08x/%08x kp %08x/%08x P %08x/%08x\n", (unsigned long long)sa2v_wq_mir_checks, a->e, b->e, a->c, b->c, a->any, b->any, a->rad, b->rad, a->xb, b->xb, a->kp, b->kp, a->pend_p, b->pend_p); fflush(stdout); }
#endif
    }
}
/* shutdown line (main.c): SETIDX, nothing unless set_nat bit 2 is on */
int sa2v_setidx_line(char *b, int n) {
    if (!(sa2v_set_nat & 2)) return 0;
    return snprintf(b, (size_t)n, "SETIDX set_nat %d builds %u stale %u fail %u verify checks %llu mismatches %llu (bit 4 = verify) gate_off %u", sa2v_set_nat,
                    sa2v_set_idx_builds, sa2v_set_idx_stale, sa2v_set_idx_fail, (unsigned long long)si_checks, (unsigned long long)si_mism, si_gate_off);
}

/* 0x488630 (nearby-item sweep), copied from sa2v_native_ninja2.c sub_488630 (see the comment there for the guest code)
 * with the skips added (marked "skip"). Entry: ESP = E with the return address at [E]. */
gfn sub_46f610;
static __attribute__((noinline)) void sweep_488630(u8 *s, u8 *g) {
    const uint32_t SELF = 0x488630U; MARK(SELF);
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    r.eax = rd32(g + 0x01DEA6C0u);
    if (!r.eax) r.eax = rd32(g + 0x01A5A784u);
    if (r.eax) {
        wr32(g + E - 0x18, r.esi);
        wr32(g + E - 0x0C, x87_quiet(rd32(g + r.eax + 0x14)));
        r.esi = 0x01DDE280u;
        wr32(g + E - 0x10, x87_quiet(rd32(g + r.eax + 0x18)));
        const uint32_t pzb = x87_quiet(rd32(g + r.eax + 0x1C));
        r.eax = rd16s(g + 0x01DDE270u) - 1;
        wr32(g + E - 8, pzb);
        wr32(g + E - 4, r.eax);
        if ((int32_t)r.eax >= 0) {
            const uint32_t T = E - 0x24;
            wr32(g + E - 0x1C, r.ebx); wr32(g + E - 0x20, r.ebp); wr32(g + E - 0x24, r.edi);
            uint32_t pz = rd32(g + E - 8), py = rd32(g + E - 0x10), px = rd32(g + E - 0x0C);
            int32_t cnt = (int32_t)r.eax;
            const int p24 = pc24(s);
            /* skip: the frame the tests write is [T - 0x18, T); the inputs any entry reads must lie outside [E - 0x80,
             * E + 0x20) (an input there would see the frame; never in practice: then one exact test first). The fixed
             * inputs (the list, its count, the kind-table pointer, the globals) are checked once here. */
            const uint32_t W0 = E - 0x80u, WN = 0xA0u;
            const uint32_t kbs = rd32(g + 0x01DDE268u) + 4u;   /* the kind-table slot */
            const int fixed_ok = (0x01DDE280u + 16u * (uint32_t)cnt + 16u <= W0 || E + 0x20u <= 0x01DDE268u) &&
                        (0x01A5A33Cu - W0 >= WN) && (0x01613D04u - W0 >= WN) && (0x0165E098u - W0 >= WN);
            int sk_on = fixed_ok && (kbs - W0 >= WN);
            /* while sk_on (no guest call yet) nothing but the frame is written, so the kind table's address stays */
            uint32_t kbase = rd32(g + kbs);
            uint32_t pend = 0, pend_p = 0, pend_r = 0;   /* the latest skipped test (pend: its frame is not written) */
            float fx, fy, fz; memcpy(&fx, &px, 4); memcpy(&fy, &py, 4); memcpy(&fz, &pz, 4);
            const uint32_t n_list = (uint32_t)cnt + 1u;   /* index (bit 2): the list count the guest loops over */
            const int mir_on = (&sa2v_wq != NULL) && (sa2v_wq & 4) && p24;   /* Wave 34A: prefer AoSoA NEON mir_lazy over scalar si_lazy */
            int mir = sk_on && mir_on && mir_prepare(g, n_list, kbase, fx, fy, fz, W0, WN);
            int ix  = !mir && sk_on && (sa2v_set_nat & 2) && si_prepare(g, n_list, kbase, fx, fy, fz, W0, WN, 1);
#define SET_FLUSH() do { if (pend) { set_flush(g, T, pend_r, px, py, pz, pend_p, p24); pend = 0; } } while (0)
            do {
                if (sk_on) {
                    /* skip: the fast scan. It steps over the entries that are not eligible (nothing changes) and the
                     * eligible ones whose sphere test misses (sph_val: the guest's arithmetic without its frame
                     * writes). Such an entry's only effects: [E-14h] = its radius, EAX = 0, ECX = the copy of x, EDX =
                     * its kind entry, EBX / EBP (restored at the end) and the test's frame (pend: made exactly before
                     * anything can see it). Any other entry (a hit, an untested kind, an input near the frame) ends the
                     * scan; the copied code below then handles it as the guest does. */
                    scan_res o = {r.esi, cnt, 0, 0, 0, 0, pend_p};
                    if (ix && ((sa2v_set_nat & 4) || si_check)) {   /* verify (set_nat bit 4; host: SA2V_SET_IDX_CHECK=1): the same scan without the index first */
                        scan_res q = o; scan_run(g, &q, 0, kbase, W0, WN, fx, fy, fz, p24);
                        scan_run(g, &o, 1, kbase, W0, WN, fx, fy, fz, p24);
                        si_compare(&q, &o);
                    } else
                    if (ix) scan_run(g, &o, 1, kbase, W0, WN, fx, fy, fz, p24);
                    else if (mir) {
                        if (sa2v_wq & 16) {   /* verify (wq bit 16): the plain scan first, then the mirror scan, compared */
                            scan_res q = o; scan_run(g, &q, 0, kbase, W0, WN, fx, fy, fz, p24);
                            scan_run(g, &o, 2, kbase, W0, WN, fx, fy, fz, p24);
                            mir_compare(&q, &o);
                        } else scan_run(g, &o, 2, kbase, W0, WN, fx, fy, fz, p24);
                    }
                    else scan_run(g, &o, 0, kbase, W0, WN, fx, fy, fz, p24);
                    const uint32_t e = o.e, rad = o.rad, xb = o.xb, kp = o.kp; const int32_t c = o.c; const int any = o.any; pend_p = o.pend_p;
                    if (any) { pend = 1; pend_r = rad; r.eax = 0; r.ecx = xb; r.edx = kp; wr32(g + E - 0x14, rad); }
                    r.esi = e; cnt = c;
                    if (c < 0) break;   /* the list is done */
                }
                {   /* prefetch (no effect on results): the entity of the entry 4 ahead (kind word, position) and the entries */
                    const uint32_t pe = rd32(g + r.esi + 0x48);
                    __builtin_prefetch(g + pe); __builtin_prefetch(g + pe + 0x14); __builtin_prefetch(g + r.esi + 0x80);
                }
                r.ebx = rd16s(g + r.esi + 2);
                if ((int32_t)r.ebx >= 0 || (r.ebx & 1)) { r.esi += 0x10; goto next; }
                r.ebp = rd32(g + r.esi + 8);
                if (sk_on) {   /* skip: the record and the kind entry are inputs (near the frame: write it first) */
                    if (pend && r.ebp - W0 < WN + 0x14u) SET_FLUSH();
                    r.edx = ((rd16z(g + r.ebp) & 0x7FFFu) << 4) + kbase;
                    if (pend && r.edx - W0 < WN + 8u) SET_FLUSH();
                } else
                r.edx = ((rd16z(g + r.ebp) & 0x7FFFu) << 4) + rd32(g + rd32(g + 0x01DDE268u) + 4);
                r.eax = rd16s(g + r.edx + 2);
                int test = 1;
                uint32_t rad;
                if (r.eax & 1) rad = x87_quiet(rd32(g + r.edx + 4));
                else if (r.eax & 2) { rad = x87_quiet(rd32(g + 0x0165E098u)); test = 0; }
                else rad = x87_quiet(rd32(g + 0x01613D04u));
                wr32(g + E - 0x14, rad);
                if (test && (r.eax & 4) && rd32(g + 0x01A5A33Cu) == 0) test = 0;
                if (test) {
                    r.ecx = (r.ebx & 2) ? rd32(g + r.esi + 0x0C) + 0x0C : r.ebp + 8;
                    if (pend && r.ecx - W0 < WN + 0x0Cu) SET_FLUSH();   /* skip: an input near the frame */
                    pend = 0;   /* skip: the test below rewrites the whole frame */
                    wr32(g + T - 4, rad);
                    wr32(g + T - 8, pz); wr32(g + T - 0x0C, py); wr32(g + T - 0x10, px);
                    /* call 0x488340, inlined: its return address, its frame writes, EAX, and ECX = its `pop ecx` */
                    wr32(g + T - 0x14, 0x0048871Cu);
                    r.eax = sph_488340(g, T - 0x14, r.ecx, p24);
                    r.ecx = rd32(g + T - 0x18);
                    if (r.eax == 0) { r.esi += 0x10; goto next; }   /* nothing called: the frame copies are unchanged */
                }
                SET_FLUSH();   /* skip: the callee's frame lies over the tests' frame */
                wr32(g + E - 4, (uint32_t)cnt);
                r.eax = (r.eax & 0xFFFF0000u) | g[r.edx];
                r.ecx = g[r.edx + 1];
                r.edi = rd32(g + r.edx + 8);
                r.eax &= 0xFFFFu;
                wr32(g + T - 4, r.eax);
                r.eax = rd32(g + r.edx + 0x0C);
                gcall(s, g, &r, T - 4, 0x00488746u, sub_46f610, 0x0046F610u);
#if !defined(__arm__)
                st_spawn(r.esi, r.eax);   /* host trace: the spawn order (entry, object) */
#endif
                r.edi = r.eax;
                if (r.edi == 0) goto reload;
                g[r.esi] = (u8)(g[r.esi] + 1);
                { const uint16_t w = (uint16_t)(rd16z(g + r.esi + 2) | 1); memcpy(g + r.esi + 2, &w, 2); }
                r.ecx = rd32(g + r.edi + 0x34);
                wr32(g + r.edi + 0x30, r.esi);
                if (r.ecx) {
                    if (r.ebx & 2) {
                        r.eax = rd32(g + r.esi + 0x0C);
                        r.edx = rd32(g + r.eax + 0x0C); wr32(g + r.ecx + 0x14, r.edx);
                        r.edx = rd32(g + r.eax + 0x10); r.eax += 0x0C; wr32(g + r.ecx + 0x18, r.edx);
                        r.eax = rd32(g + r.eax + 8); wr32(g + r.ecx + 0x1C, r.eax);
                        r.eax = rd32(g + r.esi + 0x0C);
                        r.edx = rd32(g + r.eax); wr32(g + r.ecx + 8, r.edx);
                        r.edx = rd32(g + r.eax + 4); wr32(g + r.ecx + 0x0C, r.edx);
                        r.eax = rd32(g + r.eax + 8); wr32(g + r.ecx + 0x10, r.eax);
                        r.eax = rd32(g + r.esi + 0x0C);
                        r.edx = rd32(g + r.eax + 0x18); r.eax += 0x18; wr32(g + r.ecx + 0x20, r.edx);
                        r.edx = rd32(g + r.eax + 4); r.ecx += 0x20; wr32(g + r.ecx + 4, r.edx);
                        r.eax = rd32(g + r.eax + 8); wr32(g + r.ecx + 8, r.eax);
                        r.eax = rd32(g + r.esi + 0x0C);
                        r.ecx = rd32(g + 0x01D19CACu);
                        r.eax -= 4;
                        wr32(g + T - 4, 0x286);
                        wr32(g + r.eax, 0x89ABCDEFu);
                        r.edx = rd32(g + r.ecx + 4);
                        wr32(g + T - 8, 0x008B9774u); wr32(g + T - 0x0C, r.eax);
                        icall(s, g, &r, T - 0x0C, 0x004887D6u, r.edx);
                        { const uint16_t w = (uint16_t)(rd16z(g + r.esi + 2) & 0xFFFDu); memcpy(g + r.esi + 2, &w, 2); }
                    } else {
                        r.eax = rd32(g + r.ebp + 8); wr32(g + r.ecx + 0x14, r.eax);
                        r.edx = rd32(g + r.ebp + 0x0C); wr32(g + r.ecx + 0x18, r.edx);
                        r.eax = rd32(g + r.ebp + 0x10); wr32(g + r.ecx + 0x1C, r.eax);
                        r.edx = rd16s(g + r.ebp + 2); wr32(g + r.ecx + 8, r.edx);
                        r.eax = rd16s(g + r.ebp + 4); wr32(g + r.ecx + 0x0C, r.eax);
                        r.edx = rd16s(g + r.ebp + 6);
                        r.eax = r.ebp + 0x14;
                        wr32(g + r.ecx + 0x10, r.edx);
                        r.edx = rd32(g + r.eax); r.ecx += 0x20; wr32(g + r.ecx, r.edx);
                        r.edx = rd32(g + r.eax + 4); wr32(g + r.ecx + 4, r.edx);
                        r.eax = rd32(g + r.eax + 8); wr32(g + r.ecx + 8, r.eax);
                    }
                }
                wr32(g + r.esi + 4, r.edi);
                stf(g + r.esi + 0x0C, ldf(g + E - 0x14) + 100.0f);   /* + the double 100.0 at 0x904E30: exact either way */
reload:
                py = x87_quiet(rd32(g + E - 0x10)); r.esi += 0x10; px = x87_quiet(rd32(g + E - 0x0C)); pz = x87_quiet(rd32(g + E - 8));
                cnt = (int32_t)rd32(g + E - 4);
                memcpy(&fx, &px, 4); memcpy(&fy, &py, 4); memcpy(&fz, &pz, 4);
                sk_on = 0;   /* skip: after a guest call, no more skipping in this sweep (whatever the callee changed) */
                ix = 0; mir = 0;
                if ((sa2v_set_nat & 2) || mir_on) {   /* index (bit 2) / mirror (wq bit 4): re-armed after the call, everything checked again (kbase too) */
                    const uint32_t kbs2 = rd32(g + 0x01DDE268u) + 4u;
                    sk_on = fixed_ok && (kbs2 - W0 >= WN) && (uint32_t)cnt <= 0x5FFu &&
                            (r.esi + 16u * (uint32_t)cnt + 16u <= W0 || E + 0x20u <= r.esi);   /* the rest of the list */
                    if (sk_on) {
                        kbase = rd32(g + kbs2);
                        /* Wave 69A: prefer NEON mirror before si_prepare on post-spawn re-arm (avoids mid-gameplay 64x64 grid rebuild spike). */
                        if (mir_on) mir = mir_prepare(g, n_list, kbase, fx, fy, fz, W0, WN);
                        else if (sa2v_set_nat & 2) ix = si_prepare(g, n_list, kbase, fx, fy, fz, W0, WN, 0);
                    }
                }
next:
                cnt--;
            } while (cnt >= 0);
            SET_FLUSH();
#undef SET_FLUSH
            wr32(g + E - 4, (uint32_t)cnt);
            r.edi = rd32(g + E - 0x24); r.ebp = rd32(g + E - 0x20); r.ebx = rd32(g + E - 0x1C);
        }
        r.esi = rd32(g + E - 0x18);
    }
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
}

gfn tsx_487f60;   /* the translated 0x487F60 (renamed) */
static __attribute__((noinline)) void *nat_487f60(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x487F60U;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    const uint32_t obj = rd32(g + rd32(g + E + 4) + 0x34);
    /* only state byte 1 with one player here (the other cases: the translated body, unchanged) */
    if ((int8_t)g[obj] != 1 || rd32(g + 0x01DEA6C4u) != 0) {   /* (the index is rebuilt after the other states) */
        sa2v_setidx_reset(); void *m = tsx_487f60(state, pc, memory); MARK(SELF); sa2v_setidx_reset(); return m;
    }
    MARK(SELF);
    /* mov eax, [esp+4]; push esi; mov esi, [eax+34h]; movsx eax, byte [esi]; sub eax, 1 (= 0); cmp [1DEA6C4h], 0;
     * call 0x488630 */
    wr32(g + E - 4, rd32(s + N_ESI));
    wr32(s + N_ESI, obj); wr32(s + N_EAX, 0);
    wr32(g + E - 8, 0x00487F91u); wr32(s + N_ESP, E - 8);
    sweep_488630(s, g);
    MARK(SELF);
    /* cmp [1A5A338h], 0; mov [1A5A33Ch], 1; je; mov byte [esi], 2; mov byte [esi+1], 0; mov [1A5A338h], 0; pop esi; ret */
    const uint32_t esi = rd32(s + N_ESI), f338 = rd32(g + 0x01A5A338u);
    wr32(g + 0x01A5A33Cu, 1);
    if (f338) { g[esi] = 2; g[esi + 1] = 0; wr32(g + 0x01A5A338u, 0); }
    wr32(s + N_ESI, rd32(g + E - 4));
    wr32(s + N_ESP, E + 4);
    return memory;
}

#if !defined(__arm__)
/* Host-only identity trace (SA2V_SET_TRACE=1; not compiled for the Vita): after each call, whichever path ran, an
 * FNV-1a hash of pointer-free results is chained and printed every 256 calls ("SETTRACE calls n hash h skips k"): the
 * SET list (1414 x 16 bytes: count byte, flags, and whether the object / data pointers are set, not their values), the
 * loader's state bytes, [0x1A5A338] / [0x1A5A33C]. */
#include <stdio.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#include "sa2v_neon_cmp.h"
#endif
#include <stdlib.h>
#include <time.h>
static int st_on; static uint64_t st_h = 1469598103934665603ull, st_n, st_ns, st_sp, st_dump_at; static const char *st_dump; static FILE *st_pos;
static void st_mix(const void *p, size_t n);
/* each spawn call of the native sweep, in order: the entry number and whether 0x46F610 gave an object (set_nat 1 vs 3) */
static void st_spawn(uint32_t e, uint32_t obj) { if (!st_on) return; const uint32_t v[2] = {(e - 0x01DDE280u) >> 4, obj != 0}; st_mix(v, 8); st_sp++; }   /* pointer-free */
static void st_mix(const void *p, size_t n) { const u8 *b = p; for (size_t i = 0; i < n; i++) st_h = (st_h ^ b[i]) * 1099511628211ull; }
static __attribute__((noinline)) void st_rec(const u8 *g, uint32_t obj) {
    const int n = (int16_t)rd16z(g + 0x01DDE270u);
    st_mix(&n, 4);
    for (int i = 0; i < n && i < 8192; i++) {
        const u8 *e = g + 0x01DDE280u + 16u * (uint32_t)i;
        const uint32_t v[3] = {(uint32_t)e[0] | rd16z(e + 2) << 8, rd32(e + 4) != 0, rd32(e + 12)};
        st_mix(v, 8); st_mix(&v[2], 4);   /* +0Ch: the float radius + 100 after a spawn, or the data pointer */
    }
    st_mix(g + obj, 2); st_mix(g + 0x01A5A338u, 4); st_mix(g + 0x01A5A33Cu, 4);
    { const uint32_t pp = rd32(g + 0x01DEA6C0u); if (pp >= 0x10000u && pp < 0x09F00000u) st_mix(g + pp + 0x14, 12); }   /* the player's position */
    if (st_dump) {   /* host bench input (SA2V_SET_DUMP=file): the list state at call SA2V_SET_DUMP_AT, the player per call */
        const uint32_t pp = rd32(g + 0x01DEA6C0u);
        if (pp >= 0x10000u && pp < 0x09F00000u) fwrite(g + pp + 0x14, 12, 1, st_pos);
        if (st_n + 1 == st_dump_at && si.valid) {
            FILE *f = fopen(st_dump, "wb");
            const uint32_t rg[][2] = {{0x01DDE260u, 0x6100u}, {si.rmin, si.rend - si.rmin}, {si.kbase, si.kt_len}, {0x01613D04u, 4},
                                      {0x0165E098u, 4}, {0x01A5A338u, 8}, {0x01DEA6C4u, 4}, {rd32(g + 0x01DDE268u), 8}};
            for (unsigned k = 0; k < sizeof rg / sizeof rg[0]; k++) { fwrite(rg[k], 8, 1, f); fwrite(g + rg[k][0], rg[k][1], 1, f); }
            for (uint32_t i = 0; i < si.n; i++) {   /* the data blocks of bit-1 entries */
                const uint32_t e = 0x01DDE280u + 16u * i, blk = rd32(g + e + 12);
                if ((rd16z(g + e + 2) & 2u) && blk >= 0x10000u && blk < 0x09F00000u) { const uint32_t r2[2] = {blk - 4u, 0x40u}; fwrite(r2, 8, 1, f); fwrite(g + blk - 4u, 0x40, 1, f); }
            }
            fclose(f); printf("SETIDX dumped the list state at call %llu to %s\n", (unsigned long long)st_n + 1, st_dump); fflush(stdout);
        }
    }
    if (++st_n % 256 == 0) {
        printf("SETTRACE calls %llu hash %016llx skips %llu host_ns_per_call %llu lazy %llu builds %u stale %u fail %u checks %llu mismatch %llu spawns %llu\n", (unsigned long long)st_n, (unsigned long long)st_h, (unsigned long long)sa2v_set_skips, (unsigned long long)(st_ns / st_n),
               (unsigned long long)sa2v_set_lazy, sa2v_set_idx_builds, sa2v_set_idx_stale, sa2v_set_idx_fail, (unsigned long long)si_checks, (unsigned long long)si_mism, (unsigned long long)st_sp);
        fflush(stdout);
    }
}
__attribute__((constructor)) static void setnat_env(void) {
    const char *e = getenv("SA2V_SET_NAT"); if (e) sa2v_set_nat = atoi(e);
    st_on = getenv("SA2V_SET_TRACE") != NULL;
    si_check = getenv("SA2V_SET_IDX_CHECK") != NULL;
    si_log = getenv("SA2V_SET_IDX_LOG") != NULL;
    st_dump = getenv("SA2V_SET_DUMP");
    if (st_dump) { char pn[1024]; snprintf(pn, sizeof pn, "%s.pos", st_dump); st_pos = fopen(pn, "wb"); st_dump_at = getenv("SA2V_SET_DUMP_AT") ? (uint64_t)atoll(getenv("SA2V_SET_DUMP_AT")) : 600; if (!st_pos) st_dump = NULL; }
}
#endif

#ifdef SA2V_WQ_CENSUS
#define sub_487f60 wq_real_487f60
#endif
void *sub_487f60(void *state, uint32_t pc, void *memory) {
#if !defined(__arm__)
    if (__builtin_expect(st_on, 0)) {
        const u8 *g = memory; const uint32_t obj = rd32(g + rd32(g + rd32((u8 *)state + N_ESP) + 4) + 0x34);
        struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
        void *r = (sa2v_set_nat & 1) ? nat_487f60(state, pc, memory) : tsx_487f60(state, pc, memory);
        clock_gettime(CLOCK_MONOTONIC, &t1); st_ns += (uint64_t)((t1.tv_sec - t0.tv_sec) * 1000000000ll + (t1.tv_nsec - t0.tv_nsec));
        st_rec(g, obj); return r;
    }
#endif
    if (!(sa2v_set_nat & 1)) return tsx_487f60(state, pc, memory);
    return nat_487f60(state, pc, memory);
}
#ifdef SA2V_WQ_CENSUS
#undef sub_487f60
WQ_WRAPPER(487f60, WQC_SETSWEEP)
#endif

/* 0x487E40 LoadSetObject (a new SET loader: the stage's SET file, loaded by 0x488F60 just before, byte-swapped here by
 * 0x487FC0): the index is invalid before and after it (the translated body, renamed tsx_487e40, does the work) */
gfn tsx_487e40;
void *sub_487e40(void *state, uint32_t pc, void *memory) {
    sa2v_setidx_reset();
    void *m = tsx_487e40(state, pc, memory);
    sa2v_setidx_reset();
    return m;
}
