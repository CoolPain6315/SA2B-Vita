/* sa2v_landgrid.c: static XZ grid for the land-table sphere scan of 0x47D160 (Phase 5 collision helper, 2026-10-28,
 * branch p5-coll; docs/PHASE5_COLLISION_CENSUS.md section 5 part 2, work/phase5/RESULT.md).
 *
 * Why (VERIFIED census): every tick 0x47D160 (native, sa2v_native_ninja2.c) tests the player(s) against every COL
 * entry of the land table [0x19459DC] (536 in City Escape, all with flags & 2003h) by bounding sphere (six float
 * stores, a sum, _CIsqrt, a compare) to keep ~3-9 hits; Vita ~0.47 us per entry, 0.25 ms per tick.
 *
 * The guest loop (0x47D550 .. 0x47D6A2, one 20h-byte entry per iteration: centre +0, radius +0Ch, model +10h, flags
 * +1Ch; counter [ESP + 24h], entry pointer EBX), per entry with flags & 2003h, per player p (count [ESP + 20h],
 * positions at ESP + 40h + 0Ch p): reach = [0x171CAA4] for the first player, [0x16D4F38] after a missed one;
 * dx, dy, dz = fl(c - p); squares fl(); with flags & 2002h the y square is [0x8AF004]; d = fl(sqrt(max(0, sum)));
 * hit iff radius > fl(d - reach): the entry is copied to [0x1A5A2D4] and listed (caps 80h / 400h end the loop).
 *
 * Key: run.cfg coll_grid= (host env SA2V_COLL_GRID), default 0 = the full scan, unchanged (a load and a branch per
 * entry at the loop head). coll_grid=1: at the loop head the hook (LANDGRID_HOOK in sa2v_native_ninja2.c) moves EBX
 * and the counter over the entries this grid proves to miss for every player, so only these entries run the guest's
 * own code, in index order: the candidates of the player cells, the always-run entries (see below), the LAST tested
 * entry (the last one with flags & 2003h) and the last entry. Exact:
 *   - a skipped entry is a certain miss for every player: its horizontal distance to the player is larger than
 *     max(radius, 0) + max(reach, 0) + 1 + 1e-5 x (|coordinates| + radius + reach) (cell ranges are disjoint), which
 *     covers every float rounding of the guest's sum (the y term and the 2002h constant only add, [0x8AF004] >= 0 is
 *     checked) by far; so no hit, no list write and the order of the hits is the full scan's;
 *   - a skipped tested entry writes only what every later tested entry writes again (the stack temporaries ESP + 14h /
 *     18h / 1Ch / 28h, _CIsqrt's frame and the double at its ESP, the x87 condition codes and status word image, EAX /
 *     ECX / EDX / ESI / EDI; EDX's and ECX's values after _CIsqrt depend only on the call's own input, the control
 *     word and an idempotent function of the incoming EDX), and the last tested entry always runs, so everything ends
 *     as after the full scan; an untested entry (flags & 2003h == 0) does nothing;
 *   - the grid depends only on the entries' centres and radii and the table's geometry (table pointer, array pointer,
 *     count, first index); they are compared with the grid's copy at every 0x47D160 call (stage load, a reloaded or
 *     changed table, any writer: rebuild), flags are read live by the guest code, players / reaches / [0x8AF004] are
 *     read live per call;
 *   - entries are skipped only while _CIsqrt takes its direct path (round to nearest, precision exception masked, the
 *     state's PE flag clear; sa2v_native_sqrt.h): its guest path may call the CRT's error handler 0x82C1B7 ->
 *     0x82E49B (errno, _matherr, the FP status), which must not be skipped; the direct path does not change the PE
 *     flag, so once it applies in a call it applies to every later entry of that call;
 *   - entries with a non-finite or huge (> 1e12) centre or radius, or covering more than 256 cells, are always run;
 *     before one with a non-finite or huge value the last tested entry runs too (_CIsqrt of +inf takes the guest
 *     path, which passes EDX's upper half through: see lg_plan);
 *     a call with players outside that range, a non-finite reach, [0x8AF004] < 0 or NaN, or more than 4 players
 *     runs the full scan.
 * Memory: ~40 bytes per entry + 4 bytes per cell (<= 64 x 64), malloc'ed at the first build. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifndef NCOUNT
#if defined(__arm__) && !defined(SA2V_NATIVE_COUNTERS)
#define NCOUNT(c) ((void)0)
#else
#define NCOUNT(c) ((c)++)
#endif
#endif
#if defined(__arm__) && !defined(SA2V_NATIVE_COUNTERS)
#define NCOUNT_ADD(c, v) ((void)(v))
#else
#define NCOUNT_ADD(c, v) ((c) += (v))
#endif

typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline int32_t rd16s(const u8 *p) { int16_t v; memcpy(&v, p, 2); return v; }

int sa2v_coll_grid;   /* run.cfg coll_grid= (main.c) / host env SA2V_COLL_GRID: 1 = grid skips */
uint64_t lg_calls, lg_full, lg_rebuilds, lg_run, lg_skip, lg_nodirect;   /* host statistics (NCOUNT: compiled out on the Vita) */

enum { LG_MAXC = 64, LG_SPAN = 256, LG_MAXP = 4, LG_SORT = 48 };
#define LG_BIG 1e12
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
typedef struct {
    int valid;
    uint32_t tbl, arr, first, total, start, n;   /* the table's geometry as the guest loop sees it */
    uint32_t cap;           /* entries allocated in key / bits / always / run */
    uint32_t *key;          /* per entry: centre x, y, z, radius bits (4 words) */
    uint32_t *bits;         /* Wave 32: 32-bit bitset for ARM __builtin_ctz (replaces 64-bit ctzll) */
    uint16_t *always; uint32_t nalways;   /* entries run at every call */
    u8 *insane;             /* bit per entry: a huge or non-finite centre or radius (also in always) */
    uint16_t *run; uint32_t nrun, cur;    /* the current call's plan: entries to run, ascending, the last = n - 1 */
    int has_insane;
    int plan_ok, plan_a0, plan_a1, plan_b0, plan_b1;
    int32_t plan_last;
    double ox, oz, inv;     /* cell = floor((x - ox) * inv), clamped */
    int nx, nz;
    uint32_t cstart[LG_MAXC * LG_MAXC + 1], ccnt[LG_MAXC * LG_MAXC];   /* CSR cells */
    uint16_t *cidx; uint32_t capc;        /* entry indices, ascending per cell */
    int active; uint32_t next_ebx, next_left;   /* the loop position the plan expects at the next hook */
    uint32_t chk_pos, lv;                       /* Wave 15: rolling 1/16th lg_same slice + level epoch */
} lg_t;
static lg_t G;

static inline int sane(double v) { return v - v == 0 && v <= LG_BIG && v >= -LG_BIG; }
static inline int cellx(double x) { const double c = (x - G.ox) * G.inv; if (!(c >= 0)) return 0; if (c >= G.nx) return G.nx - 1; return (int)c; }
static inline int cellz(double z) { const double c = (z - G.oz) * G.inv; if (!(c >= 0)) return 0; if (c >= G.nz) return G.nz - 1; return (int)c; }
static inline double rpos(double r) { return r > 0 ? r : 0; }
static inline double absd(double v) { return v < 0 ? -v : v; }
/* an entry's registered half extent: max(r, 0) + 1 + 1e-5 (|cx| + |cz| + max(r, 0)) */
static inline double ehalf(double cx, double cz, double r) { return rpos(r) + 1.0 + 1e-5 * (absd(cx) + absd(cz) + rpos(r)); }
static inline int esane(const u8 *e) { return sane(ldf(e)) && sane(ldf(e + 4)) && sane(ldf(e + 8)) && sane(ldf(e + 0xC)); }

static int lg_alloc(uint32_t n) {
    if (n <= G.cap) return 1;
    uint32_t c = 256; while (c < n) c *= 2;
    uint32_t *k = realloc(G.key, (size_t)c * 16); if (!k) return 0; G.key = k;
    uint32_t *bt = realloc(G.bits, (size_t)((c + 31u) >> 5) * 4); if (!bt) return 0; G.bits = bt;
    uint16_t *al = realloc(G.always, (size_t)c * 2); if (!al) return 0; G.always = al;
    uint16_t *ru = realloc(G.run, (size_t)c * 2); if (!ru) return 0; G.run = ru;
    u8 *in = realloc(G.insane, (size_t)c / 8 + 1); if (!in) return 0; G.insane = in;
    G.cap = c; return 1;
}

/* (re)build from the live table (G.start / G.n set): 0 when it cannot be gridded (the calls then run the full scan) */
static int lg_build(const u8 *g) {
    NCOUNT(lg_rebuilds);
    G.valid = 0; G.plan_ok = 0; G.has_insane = 0;
    const uint32_t n = G.n;
    if (!lg_alloc(n)) return 0;
    memset(G.bits, 0, ((size_t)(n + 31u) >> 5) * 4);
    memset(G.insane, 0, n / 8 + 1);
    double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
    for (uint32_t i = 0; i < n; i++) {
        const u8 *e = g + G.start + 0x20u * i;
        for (int k = 0; k < 4; k++) G.key[4 * i + k] = rd32(e + 4 * k);
        if (!esane(e)) { G.insane[i >> 3] |= (u8)(1u << (i & 7)); G.has_insane = 1; continue; }
        const double cx = ldf(e), cz = ldf(e + 8), h = ehalf(cx, cz, ldf(e + 0xC));
        if (cx - h < x0) x0 = cx - h;
        if (cx + h > x1) x1 = cx + h;
        if (cz - h < z0) z0 = cz - h;
        if (cz + h > z1) z1 = cz + h;
    }
    if (x0 > x1) { x0 = z0 = 0; x1 = z1 = 1; }
    const double ex = x1 - x0, ez = z1 - z0, ext = ex > ez ? ex : ez;
    double cs = ext / LG_MAXC; if (!(cs >= 1.0)) cs = 1.0;
    G.ox = x0; G.oz = z0; G.inv = 1.0 / cs;
    G.nx = (int)(ex * G.inv) + 1; if (G.nx > LG_MAXC) G.nx = LG_MAXC;
    G.nz = (int)(ez * G.inv) + 1; if (G.nz > LG_MAXC) G.nz = LG_MAXC;
    const uint32_t nc = (uint32_t)(G.nx * G.nz);
    memset(G.ccnt, 0, nc * sizeof(uint32_t));
    G.nalways = 0;
    for (int pass = 0; pass < 2; pass++) {   /* 0: counts per cell and the always-run entries; 1: the cell lists */
        for (uint32_t i = 0; i < n; i++) {
            const u8 *e = g + G.start + 0x20u * i;
            int a0 = 0, a1 = -1, b0 = 0, b1 = -1;
            if (esane(e)) {
                const double cx = ldf(e), cz = ldf(e + 8), h = ehalf(cx, cz, ldf(e + 0xC));
                a0 = cellx(cx - h); a1 = cellx(cx + h); b0 = cellz(cz - h); b1 = cellz(cz + h);
            }
            if (a1 < a0 || (uint32_t)(a1 - a0 + 1) * (uint32_t)(b1 - b0 + 1) > LG_SPAN) {
                if (pass == 0) G.always[G.nalways++] = (uint16_t)i;
                continue;
            }
            for (int b = b0; b <= b1; b++) for (int a = a0; a <= a1; a++) {
                const uint32_t c = (uint32_t)(b * G.nx + a);
                if (pass == 0) G.ccnt[c]++; else G.cidx[G.cstart[c] + G.ccnt[c]++] = (uint16_t)i;
            }
        }
        if (pass == 0) {
            uint32_t sum = 0;
            for (uint32_t c = 0; c < nc; c++) { G.cstart[c] = sum; sum += G.ccnt[c]; G.ccnt[c] = 0; }
            G.cstart[nc] = sum;
            if (sum + 1 > G.capc) {
                uint32_t c = 1024; while (c < sum + 1) c *= 2;
                uint16_t *q = realloc(G.cidx, (size_t)c * 2); if (!q) return 0; G.cidx = q; G.capc = c;
            }
        }
    }
    G.valid = 1;
    return 1;
}

/* the live table equals the grid's copy (Wave 15: rolling 1/16th slice per tick when level unchanged; full scan on level/table change) */
static int lg_same(const u8 *g) {
    const uint32_t n = G.n;
    if (!n) return 1;
    const uint32_t cur_lv = (uint32_t)rd16s(g + 0x01934B70u);
    uint32_t i0 = 0, i1 = n;
    if (cur_lv == G.lv && n > 64u) {
        const uint32_t step = (n + 15u) >> 4;
        i0 = G.chk_pos;
        if (i0 >= n) i0 = 0;
        i1 = i0 + step;
        if (i1 > n) i1 = n;
        G.chk_pos = (i1 >= n) ? 0u : i1;
    } else {
        G.lv = cur_lv; G.chk_pos = 0u;
    }
    const u8 *e = g + G.start + (i0 << 5); const uint32_t *k = G.key + (i0 << 2);
    const uint32_t cnt = i1 - i0;
#if defined(__ARM_NEON)
    uint32x4_t acc = vdupq_n_u32(0u);
    uint32_t i = 0;
    for (; i + 2u <= cnt; i += 2u, e += 0x40, k += 8) {
        if (i + 8u < cnt) __builtin_prefetch(e + 0x100, 0, 1);
        acc = vorrq_u32(acc, veorq_u32(vld1q_u32((const uint32_t *)e), vld1q_u32(k)));
        acc = vorrq_u32(acc, veorq_u32(vld1q_u32((const uint32_t *)(e + 0x20)), vld1q_u32(k + 4)));
    }
    for (; i < cnt; i++, e += 0x20, k += 4)
        acc = vorrq_u32(acc, veorq_u32(vld1q_u32((const uint32_t *)e), vld1q_u32(k)));
    const uint32x2_t r = vorr_u32(vget_low_u32(acc), vget_high_u32(acc));
    return (vget_lane_u32(r, 0) | vget_lane_u32(r, 1)) == 0u;
#else
    uint32_t d = 0;
    for (uint32_t i = 0; i < cnt; i++, e += 0x20, k += 4)
        d |= (rd32(e) ^ k[0]) | (rd32(e + 4) ^ k[1]) | (rd32(e + 8) ^ k[2]) | (rd32(e + 0xC) ^ k[3]);
    return d == 0;
#endif
}

static inline void lg_set(uint32_t i) { G.bits[i >> 5] |= 1u << (i & 31u); }

/* the plan of one 0x47D160 call (geometry already in G): 1 = skipping active, 0 = this call runs the full scan */
static __attribute__((hot)) int lg_plan(const u8 *g, uint32_t esp) {
    NCOUNT(lg_calls);
    const int32_t np = (int32_t)rd32(g + esp + 0x20u);
    if (np < 1 || np > LG_MAXP) return 0;
    const double r1 = ldf(g + 0x0171CAA4u), r2 = ldf(g + 0x016D4F38u), c0 = ldf(g + 0x008AF004u);
    if (!(sane(r1) && sane(r2) && c0 >= 0 && c0 <= LG_BIG)) return 0;
    double rm = r1 > r2 ? r1 : r2; if (rm < 0) rm = 0;
    int p0_a0 = 0, p0_a1 = 0, p0_b0 = 0, p0_b1 = 0;
    if (np == 1) {
        const u8 *pp = g + esp + 0x40u;
        const double px = ldf(pp), py = ldf(pp + 4), pz = ldf(pp + 8);
        if (!(sane(px) && sane(py) && sane(pz))) return 0;
        const double q = rm + 1.0 + 1e-5 * (absd(px) + absd(pz) + rm);
        p0_a0 = cellx(px - q); p0_a1 = cellx(px + q); p0_b0 = cellz(pz - q); p0_b1 = cellz(pz + q);
        if (G.plan_ok && !G.has_insane &&
            p0_a0 == G.plan_a0 && p0_a1 == G.plan_a1 && p0_b0 == G.plan_b0 && p0_b1 == G.plan_b1) {
            /* Verify cached last-tested entry is still the last entry with flags & 0x2003u */
            int last_ok = 1;
            if (G.plan_last >= 0 && !(rd32(g + G.start + 0x20u * (uint32_t)G.plan_last + 0x1Cu) & 0x2003u)) last_ok = 0;
            else {
                for (int32_t j = (int32_t)G.n - 1; j > G.plan_last; j--) {
                    if (rd32(g + G.start + 0x20u * (uint32_t)j + 0x1Cu) & 0x2003u) { last_ok = 0; break; }
                }
            }
            if (last_ok) { G.cur = 0; return 1; }
        }
    }
    const uint32_t nw = (G.n + 31u) >> 5;
    memset(G.bits, 0, (size_t)nw * 4u);
    if (np == 1) {
        for (int b = p0_b0; b <= p0_b1; b++) {
            const uint32_t c_lo = (uint32_t)(b * G.nx + p0_a0), c_hi = (uint32_t)(b * G.nx + p0_a1);
            const uint32_t k0 = G.cstart[c_lo], k1 = G.cstart[c_hi + 1u];
            for (uint32_t k = k0; k < k1; k++) lg_set(G.cidx[k]);
        }
    } else {
        for (int32_t p = 0; p < np; p++) {
            const u8 *pp = g + esp + 0x40u + 0xCu * (uint32_t)p;
            const double px = ldf(pp), py = ldf(pp + 4), pz = ldf(pp + 8);
            if (!(sane(px) && sane(py) && sane(pz))) return 0;
            const double q = rm + 1.0 + 1e-5 * (absd(px) + absd(pz) + rm);
            const int a0 = cellx(px - q), a1 = cellx(px + q), b0 = cellz(pz - q), b1 = cellz(pz + q);
            for (int b = b0; b <= b1; b++) {
                const uint32_t c_lo = (uint32_t)(b * G.nx + a0), c_hi = (uint32_t)(b * G.nx + a1);
                const uint32_t k0 = G.cstart[c_lo], k1 = G.cstart[c_hi + 1u];
                for (uint32_t k = k0; k < k1; k++) lg_set(G.cidx[k]);
            }
        }
    }
    for (uint32_t k = 0; k < G.nalways; k++) {
        const uint32_t i = G.always[k];
        lg_set(i);
        if (G.insane[i >> 3] & (1u << (i & 7))) {
            int32_t j = (int32_t)i - 1;
            while (j >= 0 && !(rd32(g + G.start + 0x20u * (uint32_t)j + 0x1Cu) & 0x2003u)) j--;
            if (j >= 0) lg_set((uint32_t)j);
        }
    }
    /* the last tested entry (flags & 2003h, read live) and the last entry */
    int32_t last = (int32_t)G.n - 1;
    while (last >= 0 && !(rd32(g + G.start + 0x20u * (uint32_t)last + 0x1Cu) & 0x2003u)) last--;
    if (last >= 0) lg_set((uint32_t)last);
    lg_set(G.n - 1);
    uint32_t m = 0;
    for (uint32_t w = 0; w < nw; w++) {
        uint32_t b = G.bits[w];
        const uint32_t base = w << 5;
        while (b) {
            G.run[m++] = (uint16_t)(base + (uint32_t)__builtin_ctz(b));
            b &= b - 1u;
        }
    }
    G.nrun = m; G.cur = 0;
    if (np == 1 && !G.has_insane) {
        G.plan_ok = 1; G.plan_a0 = p0_a0; G.plan_a1 = p0_a1; G.plan_b0 = p0_b0; G.plan_b1 = p0_b1; G.plan_last = last;
    } else {
        G.plan_ok = 0;
    }
    return 1;
}

/* LANDGRID_HOOK (sa2v_native_ninja2.c, the head of 0x47D160's land loop, 0x47D550): EBX = this entry, [ESP + 24h] =
 * the entries left (this one included). Returns how many entries the loop moves over (0: this one runs). */
uint32_t sa2v_landgrid_skip(const u8 *g, uint32_t ebx, uint32_t esp, int direct) {
    const uint32_t left = rd32(g + esp + 0x24u);
    const uint32_t tbl = rd32(g + 0x019459DCu), arr = rd32(g + tbl + 0x10u);
    const int32_t first = rd16s(g + tbl + 2u), total = rd16s(g + tbl);
    const uint32_t start = first >= 0 ? arr + 0x20u * (uint32_t)first : arr;
    const int32_t n = first >= 0 ? total - first : total;
    const int same_geo = G.valid && tbl == G.tbl && arr == G.arr && (uint32_t)first == G.first && (uint32_t)total == G.total;
    if (!(G.active && same_geo && ebx == G.next_ebx && left == G.next_left)) {   /* not the plan's next entry */
        G.active = 0;
        if (ebx != start || (int32_t)left != n || n <= 0 || n > 0xFFF0) return 0;   /* not a call's first entry */
        if (!same_geo || !lg_same(g)) {
            G.tbl = tbl; G.arr = arr; G.first = (uint32_t)first; G.total = (uint32_t)total; G.start = start; G.n = (uint32_t)n;
            if (!lg_build(g)) { G.valid = 0; NCOUNT(lg_full); return 0; }
        }
        if (!lg_plan(g, esp)) { NCOUNT(lg_full); return 0; }
        G.active = 1;
    }
    const uint32_t idx = (ebx - G.start) >> 5;
    while (G.cur < G.nrun && G.run[G.cur] < idx) G.cur++;
    if (G.cur >= G.nrun) { G.active = 0; return 0; }   /* (not reached: the last entry is in the plan) */
    /* _CIsqrt's guest path (PE flag set, or another control word) may call the CRT's error handler (0x82C2C9 ->
     * 0x82C1B7 -> 0x82E49B: errno, _matherr, the FP status): entries are skipped only while the direct path applies,
     * which writes nothing but the stack, EAX / ECX / EDX and the status word, and does not change the PE flag */
    const uint32_t k = direct ? G.run[G.cur] - idx : 0;
    if (!direct) NCOUNT(lg_nodirect);
    G.next_ebx = ebx + 0x20u * (k + 1); G.next_left = left - k - 1;
    NCOUNT(lg_run); NCOUNT_ADD(lg_skip, k);
    return k;
}

#if !defined(__arm__)
#include <stdio.h>
static int lg_von; uint64_t lg_vchecked, lg_vfail, lg_vhits;
#if defined(SA2V_LANDGRID_WRAP)
/* Host-only check on real game data (tools/coll5/build_host.sh: sa2v_native_ninja2.c built with
 * -Dsub_47d160=nj2_47d160, this file with -DSA2V_LANDGRID_WRAP; env SA2V_COLL_VERIFY=1 and SA2V_COLL_GRID=1): every
 * 0x47D160 call runs twice from the same inputs, first with the grid, then with the full scan (the game goes on with
 * the full scan's results), and everything it writes must be equal: the guest stack below ESP (2 KB), the three
 * output lists (the hit lists, in order), their counters, the matrix stack, the registers, the status word, the x87
 * flag bytes and registers. */
#include "offsets_host.h"
typedef void *gfn(void *, uint32_t, void *);
gfn nj2_47d160;
typedef struct { uint32_t a, n; } lg_rg;
static uint8_t *lg_snap(uint8_t *g, const lg_rg *r, int nr, uint8_t *buf) { for (int i = 0; i < nr; i++) { memcpy(buf, g + r[i].a, r[i].n); buf += r[i].n; } return buf; }
static void lg_rest(uint8_t *g, const lg_rg *r, int nr, const uint8_t *buf) { for (int i = 0; i < nr; i++) { memcpy(g + r[i].a, buf, r[i].n); buf += r[i].n; } }
#include <time.h>
static int lg_ton; static uint64_t lg_tns, lg_tn;   /* SA2V_COLL_TRACE: host time per 0x47D160 call */
void *sub_47d160(void *state, uint32_t pc, void *memory) {
    if (lg_ton && !lg_von) {
        struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
        nj2_47d160(state, pc, memory);
        clock_gettime(CLOCK_MONOTONIC, &t1); lg_tns += (uint64_t)((t1.tv_sec - t0.tv_sec) * 1000000000LL + (t1.tv_nsec - t0.tv_nsec)); lg_tn++;
        if (lg_tn % 1024 == 0) { printf("LANDGRID host us per 0x47D160 call %.2f (%llu calls, coll_grid=%d; grid runs %llu, skips %llu, full scans %llu, no direct %llu, rebuilds %llu)\n", lg_tns / 1e3 / lg_tn,
                                        (unsigned long long)lg_tn, sa2v_coll_grid, (unsigned long long)lg_run, (unsigned long long)lg_skip, (unsigned long long)lg_full,
                                        (unsigned long long)lg_nodirect, (unsigned long long)lg_rebuilds); fflush(stdout); }
        return memory;
    }
    if (!lg_von || !sa2v_coll_grid) return nj2_47d160(state, pc, memory);
    uint8_t *s = state, *g = memory;
    const uint32_t esp = rd32(s + HOST_ESP);
    const uint32_t mlo = rd32(g + 0x0267053Cu), mhi = rd32(g + 0x02670588u) + 0x30u;
    lg_rg r[8]; int nr = 0;
    r[nr++] = (lg_rg){esp - 0x800u, 0x810u};
    r[nr++] = (lg_rg){rd32(g + 0x01A5A2D0u), 0x600u}; r[nr++] = (lg_rg){rd32(g + 0x01A5A2D4u), 0x1000u}; r[nr++] = (lg_rg){rd32(g + 0x01A5A2DCu), 0x3000u};
    r[nr++] = (lg_rg){0x01A5A2C8u, 8u}; r[nr++] = (lg_rg){0x01DE9484u, 4u}; r[nr++] = (lg_rg){0x01A557FCu, 4u};
    if (mhi > mlo && mhi - mlo <= 0x10000u) r[nr++] = (lg_rg){mlo, mhi - mlo};
    static uint8_t in[0x20000], outg[0x20000]; uint8_t sin[1024], sout[1024];
    const unsigned so[] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
    #define LG_SST(dst) do { uint8_t *d_ = (dst); for (int i_ = 0; i_ < 8; i_++) { memcpy(d_, s + so[i_], 4); d_ += 4; } \
        memcpy(d_, s + HOST_FPU_SW, 2); d_ += 2; memcpy(d_, s + HOST_FPU_CW - 32, 20); d_ += 20; memcpy(d_, s + HOST_ST0, 128); d_ += 128; } while (0)
    #define LG_SLD(src) do { const uint8_t *d_ = (src); for (int i_ = 0; i_ < 8; i_++) { memcpy(s + so[i_], d_, 4); d_ += 4; } \
        memcpy(s + HOST_FPU_SW, d_, 2); d_ += 2; memcpy(s + HOST_FPU_CW - 32, d_, 20); d_ += 20; memcpy(s + HOST_ST0, d_, 128); d_ += 128; } while (0)
    lg_snap(g, r, nr, in); LG_SST(sin);
    const uint32_t h0 = rd32(g + 0x01A5A2CCu);
    nj2_47d160(state, pc, memory);                       /* with the grid */
    const size_t n = (size_t)(lg_snap(g, r, nr, outg) - outg); LG_SST(sout);
    lg_rest(g, r, nr, in); LG_SLD(sin);
    sa2v_coll_grid = 0; nj2_47d160(state, pc, memory); sa2v_coll_grid = 1;   /* the full scan: the game's result */
    static uint8_t ref[0x20000]; uint8_t sref[1024];
    lg_snap(g, r, nr, ref); LG_SST(sref);
    lg_vchecked++; lg_vhits += rd32(g + 0x01A5A2CCu); (void)h0;
    if (memcmp(ref, outg, n) || memcmp(sref, sout, 4 * 8 + 2 + 20 + 128)) {
        if (lg_vfail++ < 20) {
            size_t o = 0; while (o < n && ref[o] == outg[o]) o++;
            int ri = 0; size_t base = 0; while (ri < nr && o >= base + r[ri].n) { base += r[ri].n; ri++; }
            printf("LGVERIFY FAIL call %llu: region %d (%08x) +%zx full %02x grid %02x; state %s\n", (unsigned long long)lg_vchecked, ri, ri < nr ? r[ri].a : 0,
                   o - base, o < n ? ref[o] : 0, o < n ? outg[o] : 0, memcmp(sref, sout, 4 * 8 + 2 + 20 + 128) ? "differs" : "equal");
            fflush(stdout);
        }
    }
    if (lg_vchecked % 1024 == 0) { printf("LGVERIFY checked %llu calls, %llu failed, hits %llu (grid: runs %llu, skips %llu, full scans %llu)\n", (unsigned long long)lg_vchecked,
                                          (unsigned long long)lg_vfail, (unsigned long long)lg_vhits, (unsigned long long)lg_run, (unsigned long long)lg_skip, (unsigned long long)lg_full); fflush(stdout); }
    return memory;
}
#endif
__attribute__((constructor)) static void landgrid_env(void) {
    const char *e = getenv("SA2V_COLL_GRID"); if (e) sa2v_coll_grid = atoi(e);
    lg_von = getenv("SA2V_COLL_VERIFY") != NULL;
#if defined(SA2V_LANDGRID_WRAP)
    lg_ton = getenv("SA2V_COLL_TRACE") != NULL;
#endif
}
__attribute__((destructor)) static void landgrid_stats(void) {
#if defined(SA2V_LANDGRID_WRAP)
    if (lg_tn) printf("LANDGRID host time per 0x47D160 call %.2f us (%llu calls, coll_grid=%d)\n", lg_tns / 1e3 / lg_tn, (unsigned long long)lg_tn, sa2v_coll_grid);
#endif
    if (lg_calls) printf("LANDGRID calls %llu, full scans %llu, rebuilds %llu, entries run %llu, skipped %llu, run without the sqrt direct path %llu, cells %dx%d, always %u, table %u entries\n",
                         (unsigned long long)lg_calls, (unsigned long long)lg_full, (unsigned long long)lg_rebuilds, (unsigned long long)lg_run,
                         (unsigned long long)lg_skip, (unsigned long long)lg_nodirect, G.nx, G.nz, G.nalways, G.n);
}
#endif
