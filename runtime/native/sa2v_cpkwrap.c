/* sa2v_cpkwrap.c: the in-place strip-list writers for cpk_cache (branch cpkcache, 2026-11-15; sa2v_chunkpkt.c "sealed entries").
 * The write-trap census (tools/cpkcache/census.c, SA2V_CPC_TRAP=1: every sealed list read-only, DL / AM / SH standing and moving, 1,500 frames)
 * found exactly two guest functions that write strip-list bytes during play, both translated code, both on the main thread in the display pass:
 *   0x795D60  UV scroll (DL water, SH, objects): EAX = descriptor D, [esp+4] = target T. Table W = [D+10h]: int16 groups n, int16 K, then per group
 *             int16 a, int16 c and 2*c*K words; it stores u' = u0 + du, v' = v0 + dv over c six-byte strip entries at [T+4] + 2 + 2a, i.e. the
 *             bytes [[T+4] + 4 + 2a, [T+4] + 2 + 2a + 6c). No draw inside. -> after it returns: sa2v_cpk_wr_check over the union of those ranges
 *             (an entry dies only if its bytes changed: most calls rewrite the same values).
 *   0x4D5A00  AM procedural model (ECX = 0 path): the strip-count word [P + 0Ah] and the u / v words of fixed entries from P + 16h on, P = [[0x162E040] + 4]
 *             (the polygon chunk stream of the model at [0x162E040]); it draws that model itself at its end (0x42E6C0). -> before it runs:
 *             sa2v_cpk_wr_range over the whole stream P .. P + extent (walked like 0x42CAD0), so the draw inside rebuilds from the new bytes.
 * Every other change of a sealed list comes through a reported source (heap free / realloc move, ReadFile) or a GameMode / GameState change
 * (sa2v_chunkpkt.c). cpk_cache=2 (verify) is the backstop that would count any writer this list misses (stale > 0).
 * Vita: -Wl,--wrap=sub_795d60 -Wl,--wrap=sub_4d5a00 (CMakeLists.txt). Host harness: the lifted objects renamed cpw_* (tools/cpkcache/build_host.sh). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "sa2v_guestcall.h"
#include "sa2v_chunkpkt.h"

#if defined(__vita__) || defined(__arm__)
#  define WRAPPED(va) __wrap_sub_##va
#  define REAL(va) __real_sub_##va
#else
#  define WRAPPED(va) sub_##va
#  define REAL(va) cpw_##va
#endif
void *REAL(795d60)(void *, uint32_t, void *);
void *REAL(4d5a00)(void *, uint32_t, void *);
void *REAL(4d60f0)(void *, uint32_t, void *);
static inline int32_t rd16s(const uint8_t *g, uint32_t a) { int16_t v; __builtin_memcpy(&v, g + a, 2); return v; }

/* uvs_fast (branch ce60-mhfr, 2026-12-05; run.cfg uvs_fast=, host SA2V_UVS_FAST; default 0): the UV-scroll store loop of 0x795D60 (0x795DC0..0x795E1F) as
 * a plain C loop instead of translated code. Final Rush calls it 49 times a tick (0x4ACDB0), Final Chase / DL / SH use it too. Exact by construction: the
 * loop is 16-bit integer adds (u' = u0 + du, v' = v0 + dv, wrap-around), stored in the stock order. The rest of the function (the 0x421320 map insert of the
 * target and the register / stack epilogue) still runs as the stock code: the table's group count word is 0 for the duration of the REAL call, so the stock
 * loop is skipped and nothing else changes (0x421320 does not read the table; the dead "same offsets" test at 0x795D91 never fires: SETE gives 0 / 1, TEST 8).
 * Stock path instead when the table is outside the bounds below or the source table and a destination range overlap (the loop order would matter).
 * 1 = on; 2 = verify (native stores, snapshot, then the full stock function over the same bytes, compare: UVSFAST line ok / bad); 3 = verify with a mutant
 * (v' + 1 on the last entry of each group: must be caught). Counters: calls, native, stock (refused), verify ok, verify bad, entries. */
int sa2v_uvs_fast;
uint32_t sa2v_uvs_stat[6];
void sa2v_uvs_fast_dump(void (*emit)(const char *)) {
    char line[200];
    if (!sa2v_uvs_stat[0]) return;
    snprintf(line, sizeof line, "UVSFAST key %d: calls %u native %u stock %u | verify ok %u bad %u | entries %u", sa2v_uvs_fast, sa2v_uvs_stat[0], sa2v_uvs_stat[1],
             sa2v_uvs_stat[2], sa2v_uvs_stat[3], sa2v_uvs_stat[4], sa2v_uvs_stat[5]);
    emit(line);
}
#if !defined(__vita__) && !defined(__arm__)
#include <time.h>
static int uvs_time; static uint64_t uvs_real_ns;
#define UVS_T0() const uint64_t tr0 = uvs_time ? clock_gettime_nsec_np(CLOCK_UPTIME_RAW) : 0
#define UVS_T1() do { if (uvs_time) uvs_real_ns += clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - tr0; } while (0)
static void uvs_host_emit(const char *l) { fprintf(stderr, "%s\n", l); }
__attribute__((constructor)) static void uvs_host_init(void) { const char *e = getenv("SA2V_UVS_FAST"); if (e) sa2v_uvs_fast = atoi(e); uvs_time = getenv("SA2V_UVS_TIME") != 0; }
void sa2v_cpk_idx_dump(void (*)(const char *));
static uint32_t uvs_hn;
#  define UVS_HOST_TICK() do { if (!(++uvs_hn & 0x3FFu)) { sa2v_uvs_fast_dump(uvs_host_emit); sa2v_cpk_idx_dump(uvs_host_emit); } } while (0)   /* (the harness leaves through _exit: cumulative lines, the last one counts) */
#else
#  define UVS_HOST_TICK() do { } while (0)
#  define UVS_T0() do { } while (0)
#  define UVS_T1() do { } while (0)
#endif
#define UVS_SNAP 16384u

static void *uvs_795d60(void *state, uint32_t pc, void *memory);
void *WRAPPED(795d60)(void *state, uint32_t pc, void *memory) {
#if !defined(__vita__) && !defined(__arm__)
    if (uvs_time) {   /* host: SA2V_UVS_TIME=1, wall time of the whole call (UVSTIME line) */
        static uint64_t ns, nc; const uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        void *r = uvs_795d60(state, pc, memory);
        ns += clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0;
        if (!(++nc & 0x3FFu)) fprintf(stderr, "UVSTIME key %d calls %llu ns/call %.1f of it writer check %.1f\n", sa2v_uvs_fast, (unsigned long long)nc, (double)ns / (double)nc, (double)uvs_real_ns / (double)nc);
        return r;
    }
#endif
    return uvs_795d60(state, pc, memory);
}
static void *uvs_795d60(void *state, uint32_t pc, void *memory) {
    const int fast = sa2v_uvs_fast;
    if (__builtin_expect(!sa2v_cpk_cache && !fast, 1)) { UVS_T0(); void *r0 = REAL(795d60)(state, pc, memory); UVS_T1(); return r0; }
    uint8_t *g = (uint8_t *)memory;
    const uint32_t d = gc_rd32((const uint8_t *)state + GC_EAX), esp = gc_rd32((const uint8_t *)state + GC_ESP);
    const uint32_t w = gc_rd32(g + d + 0x10u), base = gc_rd32(g + gc_rd32(g + esp + 4u) + 4u);
    const int32_t n = rd16s(g, w), k = rd16s(g, w + 2u);
    uint32_t lo = 0xFFFFFFFFu, hi = 0, p = w + 4u;
    int whole = n > 4096 || k < 0 || k > 4096, neg = 0;
    for (int32_t i = 0; !whole && i < n; i++) {   /* the function's own walk (0x795DC0 loop), reads only */
        const int32_t a = rd16s(g, p), c = rd16s(g, p + 2u);
        p += 4u;
        if (c > 0) {
            if (c > 0x4000) { whole = 1; break; }
            const uint32_t l = base + 4u + 2u * (uint32_t)a, h = base + 2u + 2u * (uint32_t)a + 6u * (uint32_t)c;
            if (l < lo) lo = l;
            if (h > hi) hi = h;
        }
        else if (c < 0) neg = 1;   /* a negative count walks the table backwards: stock code only */
        p += 4u * (uint32_t)c * (uint32_t)k;
    }
    void *r;
    /* native loop only for a sane table: 1 <= K (K = 0 would re-read the same words: left to the stock code), every group's source words inside [w, p),
     * and no overlap between [w, p) and the destination bytes [lo, hi) */
    const int sane = !whole && !neg && n > 0 && k >= 1 && hi > lo && (hi <= w || lo >= p) && p > w && p - w < 0x100000u && hi - lo < 0x100000u;
    if (fast && sane) {
        const uint16_t du = gc_rd16(g + esp + 8u), dv = gc_rd16(g + esp + 12u);
        uint32_t q = w + 4u, ne = 0;
        for (int32_t i = 0; i < n; i++) {
            const int32_t a = rd16s(g, q), c = rd16s(g, q + 2u);
            q += 4u;
            if (c > 0) {
                const uint8_t *s = g + q; uint8_t *t = g + base + 4u + 2u * (uint32_t)a;
                for (int32_t j = 0; j < c; j++, s += 4, t += 6) { gc_wr16(t, (uint16_t)(gc_rd16(s) + du)); gc_wr16(t + 2, (uint16_t)(gc_rd16(s + 2) + dv)); }
                if (fast == 3) gc_wr16(t - 4, (uint16_t)(gc_rd16(t - 4) + 1u));
                ne += (uint32_t)c;
            }
            q += 4u * (uint32_t)c * (uint32_t)k;
        }
        sa2v_uvs_stat[0]++; sa2v_uvs_stat[1]++; sa2v_uvs_stat[5] += ne;
        if (fast >= 2 && hi - lo <= UVS_SNAP) {
            static uint8_t snap[UVS_SNAP];
            __builtin_memcpy(snap, g + lo, hi - lo);
            r = REAL(795d60)(state, pc, memory);   /* the whole stock function over the same bytes */
            sa2v_uvs_stat[__builtin_memcmp(snap, g + lo, hi - lo) ? 4 : 3]++;
        } else {
            const uint16_t n16 = gc_rd16(g + w);
            gc_wr16(g + w, 0);                     /* stock loop skipped; the map insert + epilogue run as stock */
            r = REAL(795d60)(state, pc, memory);
            gc_wr16(g + w, n16);
            gc_wr32(g + esp - 0x14u, 0);           /* the loop counter local [frame + 14h] as the stock loop leaves it (dead stack, kept identical) */
        }
    } else {
        if (fast) { sa2v_uvs_stat[0]++; sa2v_uvs_stat[2]++; }
        r = REAL(795d60)(state, pc, memory);
    }
    UVS_HOST_TICK();
    if (!sa2v_cpk_cache) return r;
    if (whole) sa2v_cpk_wr_range(0, 0x10000000u);   /* (never seen: a table outside the bounds the walk checks; everything dies) */
    else if (sane) { UVS_T0(); sa2v_cpk_wr_uv(g, base, w, n, k, lo, hi); UVS_T1(); }
    else if (hi > lo) { UVS_T0(); sa2v_cpk_wr_check(g, lo, hi); UVS_T1(); }
    return r;
}

void *WRAPPED(4d5a00)(void *state, uint32_t pc, void *memory) {
    /* Wave 20: [0x162e040] is a single ephemeral procedural water mesh written every call (~6.3/f in AM).
     * Never seal it in cpk_cache (kills 7,972 -> 0, misses 8,125 -> ~153!); flush once on first seen pointer. */
    if (__builtin_expect(!sa2v_cpk_cache, 0)) return REAL(4d5a00)(state, pc, memory);
    const uint8_t *g = (const uint8_t *)memory;
    const uint32_t m = gc_rd32(g + 0x0162E040u);
    if (m) {
        static uint32_t s_seen_p;
        const uint32_t p = gc_rd32(g + m + 4u);
        if (p && p != s_seen_p) { s_seen_p = p; sa2v_cpk_wr_range(p, p + sa2v_cpk_poly_extent(g, p, 0x10000u)); }
    }
    sa2v_cpk_nocache++;
    void *r = REAL(4d5a00)(state, pc, memory);
    sa2v_cpk_nocache--;
    return r;
}

void *WRAPPED(4d60f0)(void *state, uint32_t pc, void *memory) {
    /* Wave 23: [0x162e0e8] is the second AM procedural water mesh (typ==1, entries 10-11), rewritten in-place every call just like 0x4D5A00. */
    if (__builtin_expect(!sa2v_cpk_cache, 0)) return REAL(4d60f0)(state, pc, memory);
    const uint8_t *g = (const uint8_t *)memory;
    const uint32_t m = gc_rd32(g + 0x0162E0E8u);
    if (m) {
        static uint32_t s_seen_p2;
        const uint32_t p = gc_rd32(g + m + 4u);
        if (p && p != s_seen_p2) { s_seen_p2 = p; sa2v_cpk_wr_range(p, p + sa2v_cpk_poly_extent(g, p, 0x10000u)); }
    }
    sa2v_cpk_nocache++;
    void *r = REAL(4d60f0)(state, pc, memory);
    sa2v_cpk_nocache--;
    return r;
}
