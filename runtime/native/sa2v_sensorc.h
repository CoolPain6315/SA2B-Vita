/* sa2v_sensorc.h: sensor_cache, a compact mirror of the land-collision polygon pool for 0x48C290's fastnat scan
 * (branch sensor, 2026-11-16; PERFORMANCE.md "sensor").
 *
 * Why (VERIFIED, Vita pt5 PC samples pf5-sh; host census SA2V_FN_CHAIN / SA2V_SC_CENSUS in sa2v_fastnat.h): the treasure
 * hunters' sensor queries (0x494DF0 -> 0x48C290, once per sensor probe and collision object) walk polygon chains in the pool of
 * 8192 64-byte records at 0x194F330 (set up by 0x48BDF0). Per tick ~1,880 node visits of ~915 distinct nodes; the scan reads
 * per node only the next pointer (+00h) and v0 (+18h..+20h), i.e. two 32-byte lines (records sit at 30h mod 40h) of which it
 * uses 16 bytes, and checks the three floats' ranges (18 ARM instructions) every time. The nodes are not written while they
 * are in use: SA2V_SC_CENSUS (SH/AM/DL, standing + moving, 1,500 frames): 0 changed on ~2.6 M same-tick revisits, a few
 * hundred changed across ticks (objects rebuilt). Writers of the pool (page trap SA2V_SC_TRAP, all threads): 0x48B610 (fill),
 * 0x4974F0 (pop from the free list [0x1A5A3F8] into a height bucket), 0x497560 (bucket drain, links), 0x48BE80 (frees a
 * chain: splices it onto the free list, 0x48BFBE / 0x48BFEF) and the pool reset 0x48BDF0; nothing else.
 *
 * What: a mirror of the 16 used bytes per record, {next | 1 | 2 * not-in-range, v0 x, v0 y, v0 z}, indexed by record number
 * (first SC_N records, 48 KB; the pool is filled from its start: highest record seen ~2,100 of 8,192), filled on the first
 * visit. Every writer marks the mirror dirty (sa2v_sc_dirty = 1, in its wrapper: sa2v_sensorc.c); 0x48BE80 marks it when the
 * free-list head changed across the call (a free; every allocation also passes 0x4974F0's wrapper) and the scan does not use
 * the mirror inside 0x48BE80's extent. The next scan clears the filled part when dirty. The scan then computes exactly what
 * it computed from guest memory (same values, same order, same arithmetic); polygons that pass the distance tests read the
 * edge vertices from guest memory as before. Only the thread that filled it first (the game thread) uses the mirror.
 *
 * Keys: run.cfg sensor_cache= (host env SA2V_SENSOR_CACHE): 0 off (default), 1 on, 2 verify (the scan runs both ways and the
 * direct result is used; SENSORC line: ok / bad results, stale mirror words). ab_live sensor_cache. Host mutants (compiled
 * out on ARM) SA2V_SC_MUT=1: dirty marks ignored (stale mirror), 2: v0 x of mirrored nodes sign-flipped, 3: 0x48BE80's free check ignored. */
#ifndef SA2V_SENSORC_H
#define SA2V_SENSORC_H
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#define SC_BASE 0x194F330u
#define SC_N 3072u
__attribute__((weak)) int sa2v_sensor_cache = 1;   /* default on 2026-11-16: pt21 A/B AM +2.6 % fps (sig), SH/DL neutral; mode 2 verify 341112 scans 0 bad. run.cfg sensor_cache=0 = rollback */
__attribute__((weak)) volatile int sa2v_sc_dirty = 1;
__attribute__((weak)) volatile uint32_t sa2v_sc_gen = 1u;   /* neon5: monotonic generation bumped on every pool write for O(1) chain cache & F48MEMO */
__attribute__((weak)) int sa2v_sc_depth;          /* inside 0x48BE80 (game thread) */
__attribute__((weak)) int sa2v_sc_mut;
__attribute__((weak)) uintptr_t sa2v_sc_owner;
__attribute__((weak)) uint32_t sa2v_sc_hi;        /* records [0, hi) may be filled */
__attribute__((weak)) uint32_t sa2v_sc_rec[SC_N][4] __attribute__((aligned(32)));
/* scans with the mirror, mirror hits, fills, clears, verify ok, verify bad, stale words (verify), other-thread scans, misses (outside) */
__attribute__((weak)) uint32_t sa2v_sc_stat[10];
static inline void sa2v_sc_touch(void) { sa2v_sc_dirty = 1; sa2v_sc_gen++; }

/* neon5: unified static polygon chain cache for 0x48C290 (fn290_scan) and 0x48C5E0 (F48MEMO + f48_run).
 * Every pool writer calls sa2v_sc_touch() -> sa2v_sc_gen++. Between clears (only ~2 per 120 s in Chao Garden),
 * each chain head inside [SC_BASE, SC_BASE + SCC_POOL_BYTES) has constant links and vertex coords:
 * we cache its exact F48MEMO digest (nn, d0, d1), AABB of v0, pre-checked fn_ok/f48_ok flags, and a flat
 * contiguous {v0x, v0y, v0z, addr} array for L1D-friendly scanning with zero linked-list pointer chasing. */
#define SCC_POOL_BYTES (8192u * 64u)
#define SCC_CHAINS 256u
#define SCC_ARENA  16384u
#define SCC_GRID_DIM 16u
#define SCC_GRID_CELLS (SCC_GRID_DIM * SCC_GRID_DIM)
#define SCC_MAX_GRIDS 64u
/* neon15/16: 3-axis 1D bitmask spatial index (32 X/Z bins, 64 Y bins, tight bounds + O(1) parent sub-chain lookup) */
#define SCC_BM_XZBINS 32u
#define SCC_BM_YBINS  64u
#define SCC_BM_MAXW   32u
#define SCC_BM_MAXC   128u
typedef struct {
    uint32_t head, gen, nn, d0, d1, last_addr;
    uint32_t ok_fn, ok_f48, ok_v12_fn, ok_v12_f48, ok_finite, off;
    int32_t grid;   /* -1 = none, else index into sa2v_scc_grids[] */
    int32_t bmask;  /* -1 = none, else index into sa2v_scc_bmasks[] */
    float min_x, max_x, min_y, max_y, min_z, max_z;
    float last_x, last_y, last_z;
} sa2v_sc_chain;
typedef struct {
    float min_x, min_z, inv_dx, inv_dz;
    uint32_t base;   /* offset into sa2v_scc_gidx / sa2v_scc_xidx */
    uint16_t cell_off[SCC_GRID_CELLS + 1u];
    uint16_t x_off[SCC_GRID_DIM + 1u];
    float cell_miny[SCC_GRID_CELLS];
    float cell_maxy[SCC_GRID_CELLS];
} sa2v_sc_grid;
typedef struct {
    float mn_x, mx_x, inv_x;
    float mn_y, mx_y, inv_y;
    float mn_z, mx_z, inv_z;
    uint32_t nw;
    uint32_t bx[SCC_BM_XZBINS + 1u][SCC_BM_MAXW];
    uint32_t by[SCC_BM_YBINS + 1u][SCC_BM_MAXW];
    uint32_t bz[SCC_BM_XZBINS + 1u][SCC_BM_MAXW];
    uint32_t m_not_xy[SCC_BM_MAXW];
    uint32_t m_not_yz[SCC_BM_MAXW];
    uint32_t m_not_zx[SCC_BM_MAXW];
    uint32_t m_not_xz[SCC_BM_MAXW]; /* Wave 20: 0x48C290 XZ-degenerate or unbinned triangles (must always test) */
    uint32_t m_wall[SCC_BM_MAXW];   /* Wave 20: 0x48C290 provably vertical walls (ny_unit^2 < 8.5e-5, rejected at 0x48C429) */
    uint32_t any_not_xz;            /* Wave 34A: 1 if any bit in m_not_xz[] is set */
} sa2v_sc_bmask;
__attribute__((weak)) uint32_t sa2v_scc_gen;
__attribute__((weak)) uint32_t sa2v_scc_used;
__attribute__((weak)) uint32_t sa2v_scc_ngrids;
__attribute__((weak)) uint32_t sa2v_scc_gused;
__attribute__((weak)) uint32_t sa2v_scc_nbmasks;
__attribute__((weak)) sa2v_sc_chain sa2v_scc_tab[SCC_CHAINS];
__attribute__((weak)) sa2v_sc_grid sa2v_scc_grids[SCC_MAX_GRIDS];
__attribute__((weak)) sa2v_sc_bmask sa2v_scc_bmasks[SCC_BM_MAXC];
__attribute__((weak)) uint32_t sa2v_scc_node_gen[8192u];
__attribute__((weak)) uint16_t sa2v_scc_node_ch[8192u];
__attribute__((weak)) uint16_t sa2v_scc_node_idx[8192u];
__attribute__((weak)) uint16_t sa2v_scc_gidx[SCC_ARENA];
__attribute__((weak)) uint16_t sa2v_scc_xidx[SCC_ARENA];
/* neon9: 16-byte-aligned SoA arrays + per-8-polygon block X/Z AABBs (32 KB) for 32-poly NEON AABB + 2-stage 8-poly NEON mask */
#define SCC_BLOCKS (SCC_ARENA / 8u)
__attribute__((weak)) float sa2v_scc_x[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_y[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_z[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) uint32_t sa2v_scc_addr[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_bminx[SCC_BLOCKS] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_bmaxx[SCC_BLOCKS] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_bminy[SCC_BLOCKS] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_bmaxy[SCC_BLOCKS] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_bminz[SCC_BLOCKS] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_bmaxz[SCC_BLOCKS] __attribute__((aligned(32)));
/* neon11/13: flat SoA v1/v2 XYZ for 4-wide NEON fn290_scan & f48_run 3-plane projection + tight padded 3D triangle AABBs & degeneracy mask */
__attribute__((weak)) float sa2v_scc_b0[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_b1[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_b2[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_c0[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_c1[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_c2[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_tmnx[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_tmxx[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_tmny[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_tmxy[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_tmnz[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) float sa2v_scc_tmxz[SCC_ARENA] __attribute__((aligned(32)));
__attribute__((weak)) uint32_t sa2v_scc_tmask[SCC_ARENA] __attribute__((aligned(32)));
/* neon23: 64-byte single-cache-line AoS triangle for sparse f48_run bitmask candidates (replaces 15 stack-spilled SoA pointers + 15 cache lines with 1 pointer + 1 cache line!) */
typedef struct __attribute__((aligned(64))) {
    float v0x, v0y, v0z;
    float v1x, v1y, v1z;
    float v2x, v2y, v2z;
    float tmnx, tmxx, tmny, tmxy, tmnz, tmxz;
    uint32_t tmask;
} sa2v_scc_tri;
_Static_assert(sizeof(sa2v_scc_tri) == 64, "sa2v_scc_tri must fit in one 64-byte cache line");
__attribute__((weak)) sa2v_scc_tri sa2v_scc_tris[SCC_ARENA] __attribute__((aligned(64)));
__attribute__((weak)) uint64_t sa2v_scc_stat[4];   /* 0 hits, 1 builds, 2 aabb_rejects, 3 resets */

static inline __attribute__((always_inline)) uint32_t scc_grid_cell(float v, float mn, float inv) {
    float t = (v - mn) * inv;
    if (t <= 0.0f) return 0u;
    if (t >= (float)(SCC_GRID_DIM - 1u)) return SCC_GRID_DIM - 1u;
    return (uint32_t)(int)t;
}
static inline __attribute__((always_inline)) uint32_t scc_bm_bin_n(float p, float mn, float mx, float inv, uint32_t nbins) {
    if (p < mn || p > mx) return nbins;
    if (inv == 0.0f) return 0u;
    int b = (int)((p - mn) * inv);
    if (b < 0) return 0u;
    if (b >= (int)nbins) return nbins - 1u;
    return (uint32_t)b;
}

#if defined(__ARM_NEON)
#include <arm_neon.h>
/* neon12: single-instruction NEON float compares (defeats GCC 15 -ftrapping-math 55-insn vcmpe.f32 scalarization!) */
static inline __attribute__((always_inline)) uint32x4_t scc_vcge_f32(float32x4_t a, float32x4_t b) {
    uint32x4_t r; __asm__("vcge.f32 %q0, %q1, %q2" : "=w"(r) : "w"(a), "w"(b)); return r;
}
static inline __attribute__((always_inline)) uint32x4_t scc_vcle_f32(float32x4_t a, float32x4_t b) {
    uint32x4_t r; __asm__("vcge.f32 %q0, %q2, %q1" : "=w"(r) : "w"(a), "w"(b)); return r;
}
static inline __attribute__((always_inline)) uint32x4_t scc_vcgt_f32(float32x4_t a, float32x4_t b) {
    uint32x4_t r; __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(r) : "w"(a), "w"(b)); return r;
}
static inline __attribute__((always_inline)) uint32x4_t scc_vclt_f32(float32x4_t a, float32x4_t b) {
    uint32x4_t r; __asm__("vcgt.f32 %q0, %q2, %q1" : "=w"(r) : "w"(a), "w"(b)); return r;
}
static inline __attribute__((always_inline)) uint32_t scc_neon_mask8(uint32x4_t m0, uint32x4_t m1, uint32x4_t vb0, uint32x4_t vb1) {
    const uint32x4_t b = vorrq_u32(vandq_u32(m0, vb0), vandq_u32(m1, vb1));
    const uint32x2_t r = vorr_u32(vget_low_u32(b), vget_high_u32(b));
    return vget_lane_u32(r, 0) | vget_lane_u32(r, 1);
}
#endif

static inline uint32_t scc_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint32_t scc_rotl(uint32_t v, int r) { return (v << r) | (v >> (32 - r)); }
static inline uint32_t scc_fn_ok(uint32_t b) { b &= 0x7fffffffu; return (b == 0) | (b - 0x30800000u < 0x1E000000u); }
static inline uint32_t scc_f48_ok(uint32_t b) { const uint32_t m = b << 1; return (m == 0) | (m - (87u << 24) < (102u << 24)); }
static inline uint32_t scc_fin30_ok(uint32_t b) { return (b & 0x7fffffffu) < 0x4E800000u; }
static inline int scc_is_owner(void) {
#if defined(__arm__)
    uintptr_t tp; __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(tp));
#else
    extern uintptr_t sa2v_sc_self(void) __attribute__((weak)); uintptr_t tp = sa2v_sc_self ? sa2v_sc_self() : 1u;   /* hunt-scgen: = sc_begin's pthread_self (was 1: the host never used the chain cache) */
#endif
    if (__builtin_expect(sa2v_sc_owner != tp, 0)) { if (sa2v_sc_owner) return 0; sa2v_sc_owner = tp; }
    return 1;
}
static __attribute__((noinline, cold)) const sa2v_sc_chain *sa2v_sc_chain_build(const uint8_t *g, uint32_t head, uint32_t gen, sa2v_sc_chain *c, unsigned h) {
            /* Build flat chain + exact F48MEMO digest + v0 AABB once per generation */
            uint32_t a = 0x811C9DC5u, b = 0x9E3779B9u, nn = 0, t = head, last = head;
            uint32_t ok_fn = 1u, ok_f48 = 1u, ok_v12_fn = 1u, ok_v12_f48 = 1u, ok_finite = 1u;
            const uint32_t off = sa2v_scc_used;
            float mnx = 0.0f, mxx = 0.0f, mny = 0.0f, mxy = 0.0f, mnz = 0.0f, mxz = 0.0f;
            uint8_t fn_f[SCC_BM_MAXW * 32u];
            int fail = 0;
            do {
                if (nn >= 2048u || off + nn >= SCC_ARENA || (uint32_t)(t - SC_BASE) > SCC_POOL_BYTES - 0x40u) { fail = 1; break; }
                const uint8_t *nd = g + t;
                const uint32_t w0 = scc_rd32(nd), w6 = scc_rd32(nd + 0x18), w7 = scc_rd32(nd + 0x1c), w8 = scc_rd32(nd + 0x20),
                               w9 = scc_rd32(nd + 0x24), w10 = scc_rd32(nd + 0x28), w11 = scc_rd32(nd + 0x2c),
                               w12 = scc_rd32(nd + 0x30), w13 = scc_rd32(nd + 0x34), w14 = scc_rd32(nd + 0x38);
                a = (scc_rotl(a, 5) ^ w0) * 0x01000193u; b = (scc_rotl(b, 7) ^ w6) * 0x85EBCA6Bu;
                a = (scc_rotl(a, 5) ^ w7) * 0x01000193u; b = (scc_rotl(b, 7) ^ w8) * 0x85EBCA6Bu;
                a = (scc_rotl(a, 5) ^ w9) * 0x01000193u; b = (scc_rotl(b, 7) ^ w10) * 0x85EBCA6Bu;
                a = (scc_rotl(a, 5) ^ w11) * 0x01000193u; b = (scc_rotl(b, 7) ^ w12) * 0x85EBCA6Bu;
                a = (scc_rotl(a, 5) ^ w13) * 0x01000193u; b = (scc_rotl(b, 7) ^ w14) * 0x85EBCA6Bu;
                ok_fn &= scc_fn_ok(w6) & scc_fn_ok(w7) & scc_fn_ok(w8);
                ok_f48 &= scc_f48_ok(w6) & scc_f48_ok(w7) & scc_f48_ok(w8);
                const uint32_t v12_fn = scc_fn_ok(w9) & scc_fn_ok(w11) & scc_fn_ok(w12) & scc_fn_ok(w14);
                const uint32_t v12_f48 = scc_f48_ok(w9) & scc_f48_ok(w10) & scc_f48_ok(w11) & scc_f48_ok(w12) & scc_f48_ok(w13) & scc_f48_ok(w14);
                ok_v12_fn &= v12_fn;
                ok_v12_f48 &= v12_f48;
                ok_finite &= scc_fin30_ok(w6) & scc_fin30_ok(w7) & scc_fin30_ok(w8) & scc_fin30_ok(w9) & scc_fin30_ok(w10) & scc_fin30_ok(w11) & scc_fin30_ok(w12) & scc_fin30_ok(w13) & scc_fin30_ok(w14);
                float fx, fy, fz, b0, b1, b2, c0, c1, c2;
                memcpy(&fx, &w6, 4); memcpy(&fy, &w7, 4); memcpy(&fz, &w8, 4);
                memcpy(&b0, &w9, 4); memcpy(&b1, &w10, 4); memcpy(&b2, &w11, 4);
                memcpy(&c0, &w12, 4); memcpy(&c1, &w13, 4); memcpy(&c2, &w14, 4);
                const uint32_t idx = off + nn;
                sa2v_scc_x[idx] = fx; sa2v_scc_y[idx] = fy;
                sa2v_scc_z[idx] = fz; sa2v_scc_addr[idx] = t;
                sa2v_scc_b0[idx] = b0; sa2v_scc_b1[idx] = b1; sa2v_scc_b2[idx] = b2;
                sa2v_scc_c0[idx] = c0; sa2v_scc_c1[idx] = c1; sa2v_scc_c2[idx] = c2;
                if (v12_f48 && scc_f48_ok(w6) && scc_f48_ok(w7) && scc_f48_ok(w8)) {
                    float t0x = fx < b0 ? (fx < c0 ? fx : c0) : (b0 < c0 ? b0 : c0);
                    float t1x = fx > b0 ? (fx > c0 ? fx : c0) : (b0 > c0 ? b0 : c0);
                    float t0y = fy < b1 ? (fy < c1 ? fy : c1) : (b1 < c1 ? b1 : c1);
                    float t1y = fy > b1 ? (fy > c1 ? fy : c1) : (b1 > c1 ? b1 : c1);
                    float t0z = fz < b2 ? (fz < c2 ? fz : c2) : (b2 < c2 ? b2 : c2);
                    float t1z = fz > b2 ? (fz > c2 ? fz : c2) : (b2 > c2 ? b2 : c2);
                    const float ax = (t0x < 0 ? -t0x : t0x) > (t1x < 0 ? -t1x : t1x) ? (t0x < 0 ? -t0x : t0x) : (t1x < 0 ? -t1x : t1x);
                    const float ay = (t0y < 0 ? -t0y : t0y) > (t1y < 0 ? -t1y : t1y) ? (t0y < 0 ? -t0y : t0y) : (t1y < 0 ? -t1y : t1y);
                    const float az = (t0z < 0 ? -t0z : t0z) > (t1z < 0 ? -t1z : t1z) ? (t0z < 0 ? -t0z : t0z) : (t1z < 0 ? -t1z : t1z);
                    const float px_ = (ax + 1.0f) * 1e-4f + 1e-3f;
                    const float py_ = (ay + 1.0f) * 1e-4f + 1e-3f;
                    const float pz_ = (az + 1.0f) * 1e-4f + 1e-3f;
                    sa2v_scc_tmnx[idx] = t0x - px_; sa2v_scc_tmxx[idx] = t1x + px_;
                    sa2v_scc_tmny[idx] = t0y - py_; sa2v_scc_tmxy[idx] = t1y + py_;
                    sa2v_scc_tmnz[idx] = t0z - pz_; sa2v_scc_tmxz[idx] = t1z + pz_;
                    const float max_v = ax > ay ? (ax > az ? ax : az) : (ay > az ? ay : az);
                    double axy, ayz, azx;
                    if (__builtin_expect(max_v < 1e4f, 1)) {
                        const float e1x = b0 - fx, e1y = b1 - fy, e1z = b2 - fz;
                        const float e2x = c0 - fx, e2y = c1 - fy, e2z = c2 - fz;
                        axy = (double)(e1x * e2y - e1y * e2x);
                        ayz = (double)(e1y * e2z - e1z * e2y);
                        azx = (double)(e1z * e2x - e1x * e2z);
                    } else {
                        axy = (double)(b0 - fx) * (double)(c1 - fy) - (double)(b1 - fy) * (double)(c0 - fx);
                        ayz = (double)(b1 - fy) * (double)(c2 - fz) - (double)(b2 - fz) * (double)(c1 - fy);
                        azx = (double)(b2 - fz) * (double)(c0 - fx) - (double)(b0 - fx) * (double)(c2 - fz);
                    }
                    const double gxy = axy < 0 ? -axy : axy, gyz = ayz < 0 ? -ayz : ayz, gzx = azx < 0 ? -azx : azx;
                    const double eps_a = ((double)(t1x - t0x) + (double)(t1y - t0y) + (double)(t1z - t0z)) * 1e-3 + 1e-2;
                    const int xy_x = (gxy > eps_a) || (t0x == t1x && (t1y - t0y) > 1e-2f);
                    const int xy_y = (gxy > eps_a) || (t0y == t1y && (t1x - t0x) > 1e-2f);
                    const int yz_y = (gyz > eps_a) || (t0y == t1y && (t1z - t0z) > 1e-2f);
                    const int yz_z = (gyz > eps_a) || (t0z == t1z && (t1y - t0y) > 1e-2f);
                    const int zx_z = (gzx > eps_a) || (t0z == t1z && (t1x - t0x) > 1e-2f);
                    const int zx_x = (gzx > eps_a) || (t0x == t1x && (t1z - t0z) > 1e-2f);
                    uint32_t tm = 0u;
                    if ((xy_x || xy_y) && yz_y && zx_x) tm |= 1u;
                    if (xy_y && (yz_y || yz_z) && zx_z) tm |= 2u;
                    if (xy_x && yz_z && (zx_z || zx_x)) tm |= 4u;
                    sa2v_scc_tmask[idx] = tm;
                    if (nn < SCC_BM_MAXW * 32u) {
                        const uint32_t fn_v0_ok = scc_fn_ok(w6) & scc_fn_ok(w7) & scc_fn_ok(w8);
                        uint8_t ff = 0u;
                        if (tm != 0u && v12_fn && fn_v0_ok && gzx > eps_a) ff |= 1u;
                        if (v12_fn && fn_v0_ok && (azx * azx) < 8.5e-5) ff |= 2u;
                        fn_f[nn] = ff;
                    }
                } else {
                    sa2v_scc_tmnx[idx] = 0.0f; sa2v_scc_tmxx[idx] = 0.0f;
                    sa2v_scc_tmny[idx] = 0.0f; sa2v_scc_tmxy[idx] = 0.0f;
                    sa2v_scc_tmnz[idx] = 0.0f; sa2v_scc_tmxz[idx] = 0.0f;
                    sa2v_scc_tmask[idx] = 0u;
                    if (nn < SCC_BM_MAXW * 32u) fn_f[nn] = 0u;
                }
                {
                    sa2v_scc_tri *tr = &sa2v_scc_tris[idx];
                    tr->v0x = fx; tr->v0y = fy; tr->v0z = fz;
                    tr->v1x = sa2v_scc_b0[idx]; tr->v1y = sa2v_scc_b1[idx]; tr->v1z = sa2v_scc_b2[idx];
                    tr->v2x = sa2v_scc_c0[idx]; tr->v2y = sa2v_scc_c1[idx]; tr->v2z = sa2v_scc_c2[idx];
                    tr->tmnx = sa2v_scc_tmnx[idx]; tr->tmxx = sa2v_scc_tmxx[idx];
                    tr->tmny = sa2v_scc_tmny[idx]; tr->tmxy = sa2v_scc_tmxy[idx];
                    tr->tmnz = sa2v_scc_tmnz[idx]; tr->tmxz = sa2v_scc_tmxz[idx];
                    tr->tmask = sa2v_scc_tmask[idx];
                }
                if (nn == 0) { mnx = mxx = fx; mny = mxy = fy; mnz = mxz = fz; }
                else {
                    if (fx < mnx) mnx = fx; if (fx > mxx) mxx = fx;
                    if (fy < mny) mny = fy; if (fy > mxy) mxy = fy;
                    if (fz < mnz) mnz = fz; if (fz > mxz) mxz = fz;
                }
                last = t; nn++; t = w0;
            } while (t);
            c->head = head; c->gen = gen;
            if (fail) { c->nn = 0; return NULL; }
            c->ok_v12_fn = ok_v12_fn; c->ok_v12_f48 = ok_v12_f48;
            c->last_x = sa2v_scc_x[off + nn - 1u];
            c->last_y = sa2v_scc_y[off + nn - 1u];
            c->last_z = sa2v_scc_z[off + nn - 1u];
            {
                const uint32_t nb = nn >> 3, boff = off >> 3;
                for (uint32_t bi = 0; bi < nb; bi++) {
                    const uint32_t k0 = off + (bi << 3);
                    float bx0 = sa2v_scc_x[k0], bx1 = bx0, by0 = sa2v_scc_y[k0], by1 = by0, bz0 = sa2v_scc_z[k0], bz1 = bz0;
                    for (uint32_t j = 1u; j < 8u; j++) {
                        const float fx = sa2v_scc_x[k0 + j], fy = sa2v_scc_y[k0 + j], fz = sa2v_scc_z[k0 + j];
                        if (fx < bx0) bx0 = fx; if (fx > bx1) bx1 = fx;
                        if (fy < by0) by0 = fy; if (fy > by1) by1 = fy;
                        if (fz < bz0) bz0 = fz; if (fz > bz1) bz1 = fz;
                    }
                    sa2v_scc_bminx[boff + bi] = bx0; sa2v_scc_bmaxx[boff + bi] = bx1;
                    sa2v_scc_bminy[boff + bi] = by0; sa2v_scc_bmaxy[boff + bi] = by1;
                    sa2v_scc_bminz[boff + bi] = bz0; sa2v_scc_bmaxz[boff + bi] = bz1;
                }
            }
            sa2v_scc_used = (off + nn + 7u) & ~7u;
            c->nn = nn; c->d0 = a; c->d1 = b; c->last_addr = last;
            c->ok_fn = ok_fn; c->ok_f48 = ok_f48; c->ok_finite = ok_finite; c->off = off;
            c->min_x = mnx; c->max_x = mxx; c->min_y = mny; c->max_y = mxy; c->min_z = mnz; c->max_z = mxz;
            c->grid = -1;
            c->bmask = -1;
            if (nn >= 16u && nn <= SCC_BM_MAXW * 32u && ok_f48 && sa2v_scc_nbmasks < SCC_BM_MAXC) {
                float gx0 = 0.0f, gx1 = 0.0f, gy0 = 0.0f, gy1 = 0.0f, gz0 = 0.0f, gz1 = 0.0f;
                int have_bb = 0;
                for (uint32_t i = 0; i < nn; i++) {
                    if (!sa2v_scc_tmask[off + i]) continue;
                    const float x0 = sa2v_scc_tmnx[off + i], x1 = sa2v_scc_tmxx[off + i];
                    const float y0 = sa2v_scc_tmny[off + i], y1 = sa2v_scc_tmxy[off + i];
                    const float z0 = sa2v_scc_tmnz[off + i], z1 = sa2v_scc_tmxz[off + i];
                    if (!have_bb) { gx0 = x0; gx1 = x1; gy0 = y0; gy1 = y1; gz0 = z0; gz1 = z1; have_bb = 1; }
                    else {
                        if (x0 < gx0) gx0 = x0; if (x1 > gx1) gx1 = x1;
                        if (y0 < gy0) gy0 = y0; if (y1 > gy1) gy1 = y1;
                        if (z0 < gz0) gz0 = z0; if (z1 > gz1) gz1 = z1;
                    }
                }
                if (have_bb) {
                    const uint32_t bi = sa2v_scc_nbmasks++;
                    sa2v_sc_bmask *bm = &sa2v_scc_bmasks[bi];
                    memset(bm, 0, sizeof *bm);
                    bm->mn_x = gx0; bm->mx_x = gx1; bm->inv_x = (gx1 - gx0 > 1e-3f && gx1 - gx0 < 1e7f) ? (((float)SCC_BM_XZBINS - 1e-3f) / (gx1 - gx0)) : 0.0f;
                    bm->mn_y = gy0; bm->mx_y = gy1; bm->inv_y = (gy1 - gy0 > 1e-3f && gy1 - gy0 < 1e7f) ? (((float)SCC_BM_YBINS - 1e-3f) / (gy1 - gy0)) : 0.0f;
                    bm->mn_z = gz0; bm->mx_z = gz1; bm->inv_z = (gz1 - gz0 > 1e-3f && gz1 - gz0 < 1e7f) ? (((float)SCC_BM_XZBINS - 1e-3f) / (gz1 - gz0)) : 0.0f;
                    bm->nw = (nn + 31u) >> 5;
                    for (uint32_t i = 0; i < nn; i++) {
                        const uint32_t w = i >> 5, bit = 1u << (i & 31u);
                        const uint32_t tm = sa2v_scc_tmask[off + i];
                        if (!(tm & 1u)) bm->m_not_xy[w] |= bit;
                        if (!(tm & 2u)) bm->m_not_yz[w] |= bit;
                        if (!(tm & 4u)) bm->m_not_zx[w] |= bit;
                        if (!(fn_f[i] & 1u)) { bm->m_not_xz[w] |= bit; bm->any_not_xz = 1u; }
                        if (fn_f[i] & 2u)    bm->m_wall[w]   |= bit;
                        if (!tm) continue;
                        if (bm->inv_x == 0.0f) bm->bx[0][w] |= bit;
                        else {
                            const float f0 = (sa2v_scc_tmnx[off + i] - gx0) * bm->inv_x - 1e-3f;
                            const float f1 = (sa2v_scc_tmxx[off + i] - gx0) * bm->inv_x + 1e-3f;
                            int b0 = f0 <= 0.0f ? 0 : (int)f0;
                            int b1 = f1 >= (float)(SCC_BM_XZBINS - 1u) ? (int)(SCC_BM_XZBINS - 1u) : (int)f1;
                            if (b0 > b1) b0 = b1;
                            for (int b = b0; b <= b1; b++) bm->bx[b][w] |= bit;
                        }
                        if (bm->inv_y == 0.0f) bm->by[0][w] |= bit;
                        else {
                            const float f0 = (sa2v_scc_tmny[off + i] - gy0) * bm->inv_y - 1e-3f;
                            const float f1 = (sa2v_scc_tmxy[off + i] - gy0) * bm->inv_y + 1e-3f;
                            int b0 = f0 <= 0.0f ? 0 : (int)f0;
                            int b1 = f1 >= (float)(SCC_BM_YBINS - 1u) ? (int)(SCC_BM_YBINS - 1u) : (int)f1;
                            if (b0 > b1) b0 = b1;
                            for (int b = b0; b <= b1; b++) bm->by[b][w] |= bit;
                        }
                        if (bm->inv_z == 0.0f) bm->bz[0][w] |= bit;
                        else {
                            const float f0 = (sa2v_scc_tmnz[off + i] - gz0) * bm->inv_z - 1e-3f;
                            const float f1 = (sa2v_scc_tmxz[off + i] - gz0) * bm->inv_z + 1e-3f;
                            int b0 = f0 <= 0.0f ? 0 : (int)f0;
                            int b1 = f1 >= (float)(SCC_BM_XZBINS - 1u) ? (int)(SCC_BM_XZBINS - 1u) : (int)f1;
                            if (b0 > b1) b0 = b1;
                            for (int b = b0; b <= b1; b++) bm->bz[b][w] |= bit;
                        }
                    }
                    c->bmask = (int32_t)bi;
                }
            }
            /* neon16: record parent chain + index for every pool node in this chain so sub-chain calls reuse bmask in O(1) */
            for (uint32_t i = 0; i < nn; i++) {
                const uint32_t rel = sa2v_scc_addr[off + i] - SC_BASE;
                if ((rel & 63u) == 0u) {
                    const uint32_t ri = rel >> 6;
                    if (ri < 8192u && sa2v_scc_node_gen[ri] != gen) {
                        sa2v_scc_node_gen[ri] = gen;
                        sa2v_scc_node_ch[ri] = (uint16_t)h;
                        sa2v_scc_node_idx[ri] = (uint16_t)i;
                    }
                }
            }
            if (nn >= 32u && (ok_fn || ok_f48) && sa2v_scc_ngrids < SCC_MAX_GRIDS && sa2v_scc_gused + nn <= SCC_ARENA) {
                const float span_x = mxx - mnx, span_z = mxz - mnz;
                if (span_x > 1.0f && span_x < 1e7f && span_z > 1.0f && span_z < 1e7f) {
                    const uint32_t gi = sa2v_scc_ngrids++;
                    sa2v_sc_grid *gr = &sa2v_scc_grids[gi];
                    const uint32_t gbase = sa2v_scc_gused;
                    sa2v_scc_gused += nn;
                    gr->min_x = mnx; gr->min_z = mnz;
                    gr->inv_dx = 15.999f / span_x;
                    gr->inv_dz = 15.999f / span_z;
                    gr->base = gbase;
                    uint16_t cnt2[SCC_GRID_CELLS]; memset(cnt2, 0, sizeof cnt2);
                    uint16_t cntx[SCC_GRID_DIM]; memset(cntx, 0, sizeof cntx);
                    for (uint32_t ci = 0; ci < SCC_GRID_CELLS; ci++) { gr->cell_miny[ci] = 1e30f; gr->cell_maxy[ci] = -1e30f; }
                    for (uint32_t i = 0; i < nn; i++) {
                        const uint32_t cx = scc_grid_cell(sa2v_scc_x[off + i], mnx, gr->inv_dx);
                        const uint32_t cz = scc_grid_cell(sa2v_scc_z[off + i], mnz, gr->inv_dz);
                        const uint32_t ci = (cz << 4) | cx;
                        const float fy = sa2v_scc_y[off + i];
                        if (fy < gr->cell_miny[ci]) gr->cell_miny[ci] = fy;
                        if (fy > gr->cell_maxy[ci]) gr->cell_maxy[ci] = fy;
                        cnt2[ci]++;
                        cntx[cx]++;
                    }
                    uint16_t acc = 0;
                    for (uint32_t ci = 0; ci < SCC_GRID_CELLS; ci++) { gr->cell_off[ci] = acc; acc = (uint16_t)(acc + cnt2[ci]); cnt2[ci] = gr->cell_off[ci]; }
                    gr->cell_off[SCC_GRID_CELLS] = acc;
                    acc = 0;
                    for (uint32_t cx = 0; cx < SCC_GRID_DIM; cx++) { gr->x_off[cx] = acc; acc = (uint16_t)(acc + cntx[cx]); cntx[cx] = gr->x_off[cx]; }
                    gr->x_off[SCC_GRID_DIM] = acc;
                    uint16_t *gidx = &sa2v_scc_gidx[gbase], *xidx = &sa2v_scc_xidx[gbase];
                    for (uint32_t i = 0; i < nn; i++) {
                        const uint32_t cx = scc_grid_cell(sa2v_scc_x[off + i], mnx, gr->inv_dx);
                        const uint32_t cz = scc_grid_cell(sa2v_scc_z[off + i], mnz, gr->inv_dz);
                        gidx[cnt2[(cz << 4) | cx]++] = (uint16_t)i;
                        xidx[cntx[cx]++] = (uint16_t)i;
                    }
                    c->grid = (int32_t)gi;
                }
            }
            sa2v_scc_stat[1]++;
            return c;
}
static inline const sa2v_sc_chain *sa2v_sc_chain_get(const uint8_t *g, uint32_t head) {
    if (!head || !sa2v_sensor_cache || sa2v_sc_depth || !scc_is_owner()) return NULL;
    if ((uint32_t)(head - SC_BASE) > SCC_POOL_BYTES - 0x40u) return NULL;
    const uint32_t gen = sa2v_sc_gen;
    if (__builtin_expect(sa2v_scc_gen != gen, 0)) {
        for (unsigned i = 0; i < SCC_CHAINS; i++) sa2v_scc_tab[i].head = 0;
        sa2v_scc_used = 0; sa2v_scc_ngrids = 0; sa2v_scc_gused = 0; sa2v_scc_nbmasks = 0; sa2v_scc_gen = gen; sa2v_scc_stat[3]++;
    }
    unsigned h = ((head >> 6) * 2654435761u) & (SCC_CHAINS - 1u);
    for (unsigned p = 0; p < 8u; p++, h = (h + 1u) & (SCC_CHAINS - 1u)) {
        sa2v_sc_chain *c = &sa2v_scc_tab[h];
        if (c->head == head && c->gen == gen) { sa2v_scc_stat[0]++; return c->nn ? c : NULL; }
        if (!c->head || c->gen != gen) return sa2v_sc_chain_build(g, head, gen, c, h);
    }
    return NULL;
}
/* neon16: O(1) parent-chain lookup for sub-chain f48_run queries (avoids rebuilding chains/bmasks after a mid-chain hit) */
static inline const sa2v_sc_chain *sa2v_sc_chain_get_sub(const uint8_t *g, uint32_t head, uint32_t *start_idx) {
    *start_idx = 0u;
    if (!head || !sa2v_sensor_cache || sa2v_sc_depth || !scc_is_owner()) return NULL;
    const uint32_t rel = head - SC_BASE;
    if (rel > SCC_POOL_BYTES - 0x40u) return NULL;
    const uint32_t gen = sa2v_sc_gen;
    if (__builtin_expect(sa2v_scc_gen == gen && (rel & 63u) == 0u, 1)) {
        const uint32_t ri = rel >> 6;
        if (ri < 8192u && sa2v_scc_node_gen[ri] == gen) {
            const sa2v_sc_chain *c = &sa2v_scc_tab[sa2v_scc_node_ch[ri]];
            if (c->gen == gen && c->nn) {
                *start_idx = sa2v_scc_node_idx[ri];
                sa2v_scc_stat[0]++;
                return c;
            }
        }
    }
    return sa2v_sc_chain_get(g, head);
}
__attribute__((weak)) void sa2v_sensorc_dump(void (*out)(const char *)) {
    if (!sa2v_sensor_cache && !sa2v_sc_stat[0]) return;
    char b[260]; const uint32_t *t = sa2v_sc_stat;
    snprintf(b, sizeof b, "SENSORC mode %d mut %d | scans %u nodes %u fills %u clears %u hi %u | verify ok %u bad %u stale words %u | other-thread %u outside %u",
             sa2v_sensor_cache, sa2v_sc_mut, (unsigned)t[0], (unsigned)t[1], (unsigned)t[2], (unsigned)t[3], (unsigned)sa2v_sc_hi,
             (unsigned)t[4], (unsigned)t[5], (unsigned)t[6], (unsigned)t[7], (unsigned)t[8]);
    out(b);
}
#endif
