/* sa2v_sensorc.c: the pool-writer hooks of sensor_cache (sa2v_sensorc.h; branch sensor 2026-11-16).
 * Each function that writes the polygon pool marks the mirror dirty before and after it runs (the scan clears the mirror at
 * its next entry). 0x48BE80 is wrapped elsewhere (sa2v_cpu_sections.c on the Vita, tools/colljob/census.c on the host) and
 * calls sa2v_sc_48be80_pre / _post: it frees chains without an allocation only through the free-list head [0x1A5A3F8].
 * Vita: -Wl,--wrap=sub_X (poc/sa2v-vita/CMakeLists.txt); host harness: the translated bodies renamed scx_X (tools/colljob/build_host.sh).
 * The Egg Golem natives (sa2v_golemcoll.c, golem_coll=1) mark it in sub_48b9f0. */ extern volatile unsigned int sa2v_scg_g0, sa2v_scg_h0; void sa2v_scg_post(const void *memory);   /* hunt-scgen: declared here so no function moves (PGO) */
#include <stdint.h>
#include "sa2v_sensorc.h"
#if defined(__arm__)
#define SCW(va) void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { sa2v_sc_touch(); void *r = __real_sub_##va(s, pc, g); sa2v_sc_touch(); return r; }
#else
#define SCW(va) void *scx_##va(void *, uint32_t, void *); \
    void *sub_##va(void *s, uint32_t pc, void *g) { sa2v_sc_touch(); void *r = scx_##va(s, pc, g); sa2v_sc_touch(); return r; }
#endif
SCW(4974f0)   /* pop a record from the free list into a height bucket (words 0, 1) */
extern int sa2v_golem_coll __attribute__((weak));
extern void sa2v_native_497560(void *s, void *g) __attribute__((weak));
static uint32_t scg_untrk_streak, scg_latch_rem, scg_lastpop = 64u;
#if defined(__arm__)
void *__real_sub_497560(void *, uint32_t, void *);
void *__wrap_sub_497560(void *s, uint32_t pc, void *g) {
    sa2v_sc_touch();
    void *r;
    if (pc == 0x497560u && &sa2v_golem_coll && sa2v_golem_coll == 1 && &sa2v_native_497560) { sa2v_native_497560(s, g); r = g; }
    else r = __real_sub_497560(s, pc, g);
    sa2v_sc_touch();
    return r;
}
#else
void *scx_497560(void *, uint32_t, void *);
void *sub_497560(void *s, uint32_t pc, void *g) {
    sa2v_sc_touch();
    void *r;
    if (pc == 0x497560u && &sa2v_golem_coll && sa2v_golem_coll == 1 && &sa2v_native_497560) { sa2v_native_497560(s, g); r = g; }
    else r = scx_497560(s, pc, g);
    sa2v_sc_touch();
    return r;
}
#endif
SCW(48b610)   /* fill the records of a mesh (words 2..15) */
#if defined(__arm__)
void *__real_sub_48bdf0(void *, uint32_t, void *);
void *__wrap_sub_48bdf0(void *s, uint32_t pc, void *g) { sa2v_sc_touch(); scg_untrk_streak = 0u; scg_latch_rem = 0u; scg_lastpop = 64u; void *r = __real_sub_48bdf0(s, pc, g); sa2v_sc_touch(); return r; }
#else
void *scx_48bdf0(void *, uint32_t, void *);
void *sub_48bdf0(void *s, uint32_t pc, void *g) { sa2v_sc_touch(); scg_untrk_streak = 0u; scg_latch_rem = 0u; scg_lastpop = 64u; void *r = scx_48bdf0(s, pc, g); sa2v_sc_touch(); return r; }
#endif
/* 0x48BE80: the scan bypasses the mirror inside it; a changed free-list head after it = chains were freed */
uint32_t sa2v_sc_48be80_pre(const void *memory) { sa2v_scg_g0 = sa2v_sc_gen; sa2v_sc_depth++; return sa2v_scg_h0 = *(const uint32_t *)((const uint8_t *)memory + 0x1a5a3f8u); }
volatile uint32_t sa2v_be80_mut_gen;   /* Wave 40: monotonic generation incremented whenever 0x48BE80 mutates any pool/list (never rolled back by sc_gen) */
void sa2v_sc_48be80_post(const void *memory, uint32_t head0) {
#if !defined(__arm__)
    if (sa2v_sc_mut != 3)   /* host mutant 3: the free check ignored */
#endif
    if (*(const uint32_t *)((const uint8_t *)memory + 0x1a5a3f8u) != head0) sa2v_sc_touch();
    if (sa2v_sc_gen != sa2v_scg_g0) sa2v_be80_mut_gen++;
    sa2v_sc_depth--; sa2v_scg_post(memory);
}
/* ---------------------------------------------------------------------------------------------------------------------------------
 * sc_gen (branch hunt-scgen 2026-12-10, docs/HUNT_SCGEN_20261210.md): keep the sensor chain caches (sa2v_sensorc.h) across 0x48BE80.
 * At AM / DC the dynamic-collision refresh 0x48BE80 rewrites the pool once per tick (a moving collision object, flags 08000000h, is
 * always freed and rebuilt), every writer bumps sa2v_sc_gen and the next chain lookup throws away EVERY chain (flat arrays, grids,
 * bitmask indexes, fn290 memo) and rebuilds each on its first scan: Vita ab_live AM sensor_cache 1 = +11 ms/frame vs 0.
 * What (sc_gen=1), at the end of the outermost 0x48BE80 call (sa2v_sc_48be80_post; the cached scan is off inside it, depth > 0):
 * every chain valid at the generation of the call's start (g0) is compared word by word with guest memory (+00h link and
 * +18h..+38h, the only words a cache entry is built from); an identical chain is restamped to the current generation (and its
 * node index entries and fn290 memo entries with it), so it stays a hit. A chain that changed becomes a "no cache" entry
 * (lookup returns NULL = the uncached scan, exact) for a hold of 8..128 ticks (doubling while it keeps changing), then it may be
 * rebuilt once. Exact: a cache entry is a pure function of those words, every pool write outside 0x48BE80 still bumps the
 * generation as before (no restamp), and NULL is always the exact path. sensor_cache=2 verifies every cached scan.
 * Arena / grid / bitmask stacks: a changed chain on top of a stack gives its space back; with the arena past 7/8 the call does nothing
 * and the next lookup resets everything as before (grid / bitmask tables full = later chains built without them, still exact). Key: run.cfg sc_gen= (host env SA2V_SC_GEN): 0 off (default), 1 on. SCGEN line. */
int sa2v_sc_genmode = 1;   /* default 1 since 2026-12-11 (Vita 2 verify bad 0 / TRACKMISS 0 at CE LC EE AM DC MH SH DL) */
volatile uint32_t sa2v_scg_g0, sa2v_scg_h0;
uint32_t sa2v_scg_st[16];   /* posts, unchanged gen, cache stale, over threshold, checked, kept, changed, held, nodes read, compared chains, reclaimed, processed, untracked posts, pop walk misses, memo, track misses */
static uint32_t scg_hhead[SCC_CHAINS]; static uint8_t scg_hold[SCC_CHAINS], scg_back[SCC_CHAINS];
/* scg_vmark[record] == g1: the record is a node of a chain already found identical in this post. The walk from such a node is the
 * same in memory now as when both chains were built (both caches = the walk from it at g0, and the validated one = memory now),
 * so a chain reaching it (checked link) is identical from there on: shared tails (sub-chain heads) are read once. */
static uint32_t scg_vmark[8192];
static inline uint32_t scg_ri(uint32_t t) { const uint32_t rel = t - SC_BASE; return (rel & 63u) || rel >= 8192u * 64u ? 0xFFFFFFFFu : rel >> 6; }
static int scg_same(const uint8_t *g, const sa2v_sc_chain *c, uint32_t g1) {
    const uint32_t off = c->off, nn = c->nn;
    if (sa2v_scc_addr[off] != c->head) return 0;
    uint32_t i = 0;
    for (; i < nn; i++) {
        const uint32_t k = off + i, t = sa2v_scc_addr[k], ri = scg_ri(t);
        if (ri != 0xFFFFFFFFu && scg_vmark[ri] == g1) break;   /* identical from here on */
        const uint8_t *nd = g + t;
        const uint32_t nx = i + 1u < nn ? sa2v_scc_addr[k + 1u] : 0u;
        sa2v_scg_st[8]++;
        if (scc_rd32(nd) != nx || memcmp(nd + 0x18, &sa2v_scc_tris[k], 36) != 0) return 0;   /* tris[k] starts with v0, v1, v2 = words 6..14 */
    }
    for (uint32_t m = 0; m < i; m++) { const uint32_t ri = scg_ri(sa2v_scc_addr[off + m]); if (ri != 0xFFFFFFFFu) scg_vmark[ri] = g1; }
    return 1;
}
/* Write tracking (keeps the post check off guest memory): inside 0x48BE80 the pool is written only by (trap census, sa2v_sensorc.h)
 * the free-list splice of freed chains (0x48BE80, word 0 of a freed chain's tail), the pops of 0x4974F0 (records taken from the
 * free-list head [0x1A5A3F8], words 0-1, and the bucket record it links in front of: popped in the same rebuild), the fills of
 * 0x48B610 (the popped records) and the bucket drain 0x497560 (popped records): every written record is a record freed or
 * popped during the call. Frees push onto the head, pops take from it, so: at each 0x48B9F0 entry (the rebuild walk that does all
 * pops) the records between the head and the last checkpoint are the ones freed since (walked and marked); the free list is
 * walked ahead and, after the call, the records between the old and the new head are the popped ones (marked); at the end of
 * 0x48BE80 the frees after the last rebuild are walked the same way. Anything that does not fit (a walk that does not reach the
 * checkpoint, too long, a record off the pool) turns tracking off for the call = every chain is compared with memory as before.
 * A chain with no marked record is restamped without reading guest memory; a chain with one is compared word by word.
 * sc_gen=2 compares the unmarked chains too and counts "track misses" (must stay 0). */
#define SCG_WALK 2048u
static uint32_t scg_wbm[4];   /* blocks written in this call */
static uint32_t scg_ser = 1u, scg_wmark[8192], scg_ck, scg_sv[SCG_WALK];
static int scg_trk = 1, scg_ck_set, scg_wdepth;
static inline void scg_mark(uint32_t t) { const uint32_t ri = scg_ri(t); if (ri == 0xFFFFFFFFu) scg_trk = 0; else { scg_wmark[ri] = scg_ser; scg_wbm[ri >> 11] |= 1u << ((ri >> 6) & 31u); } }
static int scg_walk_mark(const uint8_t *g, uint32_t t, uint32_t stop) {   /* mark [t .. stop], stop included (its link may be what changed) */
    for (uint32_t n = 0; t != stop; n++) {
        if (!t || n >= SCG_WALK || scg_ri(t) == 0xFFFFFFFFu) return 0;
        scg_mark(t); t = scc_rd32(g + t);
    }
    if (stop) scg_mark(stop);
    return 1;
}
static void *scg_rebuild(void *s, uint32_t pc, void *gm, void *(*real)(void *, uint32_t, void *)) {
    if (!sa2v_sc_genmode || !sa2v_sc_depth || scg_wdepth || !scg_trk) { scg_wdepth++; void *r = real(s, pc, gm); scg_wdepth--; return r; }
    const uint8_t *g = (const uint8_t *)gm;
    const uint32_t hb = scc_rd32(g + 0x1a5a3f8u);
    if (!scg_ck_set) { scg_ck = sa2v_scg_h0; scg_ck_set = 1; }
    if (!scg_walk_mark(g, hb, scg_ck)) { scg_trk = 0; scg_wdepth = 1; void *r = real(s, pc, gm); scg_wdepth = 0; return r; }
    uint32_t n = 0, t = hb, lim = scg_lastpop * 2u + 32u; if (lim > SCG_WALK) lim = SCG_WALK;
    while (t && n < lim && scg_ri(t) != 0xFFFFFFFFu) { scg_sv[n++] = t; t = scc_rd32(g + t); }
    scg_wdepth = 1; void *r = real(s, pc, gm); scg_wdepth = 0;
    const uint32_t ha = scc_rd32(g + 0x1a5a3f8u);
    uint32_t k = 0; while (k < n && scg_sv[k] != ha) k++;
    if (k == n && ha != t) { scg_trk = 0; scg_lastpop = SCG_WALK; sa2v_scg_st[13]++; }   /* the new head is neither in the walked prefix nor right after it */
    else { for (uint32_t j = 0; j < k; j++) scg_mark(scg_sv[j]); scg_lastpop = k; }
    scg_ck = ha;
    return r;
}
#if defined(__arm__)
void *__real_sub_48b9f0(void *, uint32_t, void *);
void *__wrap_sub_48b9f0(void *s, uint32_t pc, void *g) { return scg_rebuild(s, pc, g, __real_sub_48b9f0); }   /* -Wl,--wrap=sub_48b9f0 (CMakeLists) */
#elif defined(SA2V_SCG_HOSTWRAP)   /* host harness (tools/objwj/build_host.sh): golemcoll's sub_48b9f0 compiled as rsc_48b9f0 */
#undef sub_48b9f0
void *rsc_48b9f0(void *, uint32_t, void *);
void *sub_48b9f0(void *s, uint32_t pc, void *g) { return scg_rebuild(s, pc, g, rsc_48b9f0); }
#endif
/* 128 blocks of 64 records: the blocks a chain uses (cached per slot while the slot is restamped post after post: a restamped slot
 * cannot be rebuilt before the generation moves on) against the blocks written in this call: O(1) per untouched chain. */
static uint32_t scg_cbm[SCC_CHAINS][4], scg_cbmgen[SCC_CHAINS], scg_cbmkey[SCC_CHAINS][2];   /* key: head + arena offset (a slot rebuilt in the same generation for another head gets a new offset) */
static int scg_marked(const sa2v_sc_chain *c) {
    for (uint32_t i = 0; i < c->nn; i++) { const uint32_t ri = scg_ri(sa2v_scc_addr[c->off + i]); if (ri == 0xFFFFFFFFu || scg_wmark[ri] == scg_ser) return 1; }
    return 0;
}
/* Generation roll-back (12-10 v3): when the cache was current at entry (sa2v_scc_gen == g0) and every cached chain is either found
 * identical (words 0 and 6..14 of every node) or dropped, sa2v_sc_gen is set back to g0: every structure stamped g0 (chain
 * entries, grids, bitmasks, node index, fn290 memo) stays valid with no restamp, so a post costs O(slots + changed nodes).
 * Nothing can carry a stamp above g0 then (lookups do nothing while sa2v_sc_depth > 0, checked by scc_gen == g0), so the
 * numbers g0+1.. are free for the next writers. A changed chain: its node-index entries and fn290 memo entries are cleared,
 * its stack-top space is given back, and the slot holds "no cache" (nn = 0, a NULL lookup = the exact path) for 8..128 posts,
 * then goes stale (gen 0) and is rebuilt from memory. An uncacheable entry (nn = 0, not held) goes stale as before (retried). */
extern void sa2v_fn290_memo_drop(uint32_t gen, const uint32_t *heads, unsigned n) __attribute__((weak));
static uint32_t scg_pser = 1u;
static void scg_post_body(const void *memory) {
    sa2v_scg_st[0]++;
    if (!sa2v_sc_genmode || sa2v_sc_depth) return;
    const uint32_t g0 = sa2v_scg_g0, g1 = sa2v_sc_gen;
    if (g1 == g0) { sa2v_scg_st[1]++; return; }
    if (sa2v_scc_gen != g0) { sa2v_scg_st[2]++; return; }
    if (sa2v_scc_used > SCC_ARENA * 7u / 8u || sa2v_scc_gused > SCC_ARENA * 7u / 8u) { sa2v_scg_st[3]++; return; }   /* arena nearly full: reset as before */
    const uint8_t *g = (const uint8_t *)memory;
    uint16_t chg[SCC_CHAINS]; uint32_t chh[SCC_CHAINS]; unsigned nk = 0, nc = 0;
    uint32_t vs = ++scg_pser;
    if (!vs) { memset(scg_vmark, 0, sizeof scg_vmark); vs = scg_pser = 1u; }
    sa2v_scg_st[11]++;
    if (scg_trk && !scg_walk_mark(g, scc_rd32(g + 0x1a5a3f8u), scg_ck_set ? scg_ck : sa2v_scg_h0)) scg_trk = 0;
    const int trk = scg_trk; if (!trk) sa2v_scg_st[12]++;
    if (sa2v_sc_genmode == 1) {
        if (scg_latch_rem) scg_latch_rem--;
        else if (!trk) { if (++scg_untrk_streak >= 2u) { scg_latch_rem = 60u; scg_untrk_streak = 0u; } }
        else scg_untrk_streak = 0u;
    } else { scg_untrk_streak = 0u; scg_latch_rem = 0u; }
    for (unsigned h = 0; h < SCC_CHAINS; h++) {
        sa2v_sc_chain *c = &sa2v_scc_tab[h];
        if (!c->head || c->gen != g0) continue;
        if (!c->nn) {   /* held "no cache": count down, then stale; an uncacheable entry goes stale (retried as before) */
            if (scg_hold[h] && scg_hhead[h] == c->head) { if (!--scg_hold[h]) c->gen = 0u; sa2v_scg_st[7]++; }
            else c->gen = 0u;
            continue;
        }
        sa2v_scg_st[4]++;
        if (scg_cbmgen[h] != g0 || scg_cbmkey[h][0] != c->head || scg_cbmkey[h][1] != c->off) {   /* (re)compute the slot's block mask */
            uint32_t *m = scg_cbm[h]; m[0] = m[1] = m[2] = m[3] = 0u; scg_cbmkey[h][0] = c->head; scg_cbmkey[h][1] = c->off; scg_cbmgen[h] = g0;
            for (uint32_t i = 0; i < c->nn; i++) { const uint32_t ri = scg_ri(sa2v_scc_addr[c->off + i]); if (ri == 0xFFFFFFFFu) { m[0] = m[1] = m[2] = m[3] = ~0u; break; } m[ri >> 11] |= 1u << ((ri >> 6) & 31u); }
        }
        const uint32_t *cm = scg_cbm[h];
        const int touched = ((cm[0] & scg_wbm[0]) | (cm[1] & scg_wbm[1]) | (cm[2] & scg_wbm[2]) | (cm[3] & scg_wbm[3])) != 0u;
        int same;
        if (trk && (!touched || !scg_marked(c))) { same = 1; if (sa2v_sc_genmode == 2 && !scg_same(g, c, vs)) sa2v_scg_st[15]++; }   /* untouched: no memory read */
        else { sa2v_scg_st[9]++; same = scg_same(g, c, vs); }
        if (same) nk++;
        else { chh[nc] = c->head; chg[nc++] = (uint16_t)h; }
    }
    /* changed chains: give back stack-top space (arena, grid, bitmask), then hold them as "no cache" entries */
    for (int again = 1; again; ) {
        again = 0;
        for (unsigned j = 0; j < nc; j++) {
            sa2v_sc_chain *c = &sa2v_scc_tab[chg[j]];
            if (c->off != 0xFFFFFFFFu && c->off + ((c->nn + 7u) & ~7u) == sa2v_scc_used) { sa2v_scc_used = c->off; c->off = 0xFFFFFFFFu; again = 1; sa2v_scg_st[10]++; }
            if (c->grid >= 0 && (uint32_t)c->grid + 1u == sa2v_scc_ngrids && sa2v_scc_grids[c->grid].base + c->nn == sa2v_scc_gused) {
                sa2v_scc_gused = sa2v_scc_grids[c->grid].base; sa2v_scc_ngrids--; c->grid = -1; again = 1; }
            if (c->bmask >= 0 && (uint32_t)c->bmask + 1u == sa2v_scc_nbmasks) { sa2v_scc_nbmasks--; c->bmask = -1; again = 1; }
        }
    }
    for (unsigned j = 0; j < nc; j++) {
        const unsigned h = chg[j]; sa2v_sc_chain *c = &sa2v_scc_tab[h];
        /* node index: entries owned by this slot are dropped (the arena copy is still intact even when given back above) */
        for (uint32_t i = 0; i < c->nn; i++) {
            const uint32_t ri = scg_ri(sa2v_scc_addr[(c->off == 0xFFFFFFFFu ? scg_cbmkey[h][1] : c->off) + i]);
            if (ri != 0xFFFFFFFFu && sa2v_scc_node_gen[ri] == g0 && sa2v_scc_node_ch[ri] == h) sa2v_scc_node_gen[ri] = 0u;
        }
        if (scg_hhead[h] != c->head) { scg_hhead[h] = c->head; scg_back[h] = 8u; }
        else if (scg_back[h] < 128u) scg_back[h] = (uint8_t)(scg_back[h] * 2u);
        scg_hold[h] = scg_back[h];
        c->nn = 0; c->grid = -1; c->bmask = -1; scg_cbmgen[h] = 0u;
    }
    if (nc && sa2v_fn290_memo_drop) sa2v_fn290_memo_drop(g0, chh, nc);
    { extern void sa2v_baf0_on_pool_write(const uint32_t wbm[4], int trk) __attribute__((weak));
      if (&sa2v_baf0_on_pool_write) sa2v_baf0_on_pool_write(scg_wbm, trk); }
    sa2v_scg_st[5] += nk; sa2v_scg_st[6] += nc;
    if (trk) {
        const uint32_t hi = sa2v_sc_hi < SC_N ? sa2v_sc_hi : SC_N;
        for (unsigned w = 0; w < 4u; w++) {
            uint32_t bm = scg_wbm[w];
            while (bm) {
                const unsigned b = (unsigned)__builtin_ctz(bm);
                bm &= bm - 1u;
                const uint32_t lo = (w << 11) | (b << 6);
                if (lo >= hi) break;
                const uint32_t end = lo + 64u < hi ? lo + 64u : hi;
                for (uint32_t ri = lo; ri < end; ri++) {
                    if (scg_wmark[ri] == scg_ser) {
                        sa2v_sc_rec[ri][0] = 0; sa2v_sc_rec[ri][1] = 0;
                        sa2v_sc_rec[ri][2] = 0; sa2v_sc_rec[ri][3] = 0;
                    }
                }
            }
        }
        sa2v_sc_dirty = 0;
    }
    sa2v_sc_gen = g0;   /* roll back: g0 stamps stay valid */
}
static void scg_trk_reset(void) { scg_ser++; scg_trk = (scg_latch_rem == 0u); scg_ck_set = 0; scg_wbm[0] = scg_wbm[1] = scg_wbm[2] = scg_wbm[3] = 0u; }
#if !defined(__arm__)
#include <x86intrin.h>
static uint64_t scg_tsc;   /* host: tsc spent in the post check (SCGEN line) */
void sa2v_scg_post(const void *memory) { const uint64_t t0 = __rdtsc(); scg_post_body(memory); if (!sa2v_sc_depth) scg_trk_reset(); scg_tsc += __rdtsc() - t0; }
#else
void sa2v_scg_post(const void *memory) { scg_post_body(memory); if (!sa2v_sc_depth) scg_trk_reset(); }
#endif
void sa2v_scgen_dump(void (*out)(const char *)) {
    if (!sa2v_sc_genmode && !sa2v_scg_st[11]) return;
    char b[300]; const uint32_t *t = sa2v_scg_st;
    snprintf(b, sizeof b, "SCGEN mode %d | posts %u same %u stale %u full %u done %u | chains checked %u kept %u changed %u held %u nodes %u memo %u reclaim %u | untracked %u popmiss %u compared %u TRACKMISS %u | scc hits %llu builds %llu rejects %llu resets %llu used %u grids %u bm %u",
             sa2v_sc_genmode, t[0], t[1], t[2], t[3], t[11], t[4], t[5], t[6], t[7], t[8], t[14], t[10], t[12], t[13], t[9], t[15],
             (unsigned long long)sa2v_scc_stat[0], (unsigned long long)sa2v_scc_stat[1], (unsigned long long)sa2v_scc_stat[2], (unsigned long long)sa2v_scc_stat[3],
             (unsigned)sa2v_scc_used, (unsigned)sa2v_scc_ngrids, (unsigned)sa2v_scc_nbmasks);
    out(b);
#if !defined(__arm__)
    snprintf(b, sizeof b, "SCGEN host post tsc %llu per done post %.1f", (unsigned long long)scg_tsc, t[11] ? (double)scg_tsc / t[11] : 0.0); out(b);
#endif
}
#if !defined(__arm__)
#include <stdlib.h>
#include <pthread.h>
uintptr_t sa2v_sc_self(void) { return (uintptr_t)pthread_self(); }   /* host thread id for scc_is_owner (sa2v_sensorc.h) */
static void scg_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void scg_env(void) { const char *e = getenv("SA2V_SC_GEN"); if (e) sa2v_sc_genmode = atoi(e); }
__attribute__((destructor)) static void scg_fin(void) { sa2v_scgen_dump(scg_out); }
/* host harness: the translated 0x48BE80 linked renamed scx_48be80 (tools/objwj/build_host.sh) behind the hooks the Vita's
 * sa2v_cpu_sections.c wrapper calls, so the host runs the same sensor_cache protocol as the Vita (weak: tools/colljob/census.c has its own) */
void *scx_48be80(void *, uint32_t, void *);
__attribute__((weak)) void *sub_48be80(void *s, uint32_t pc, void *g) { const uint32_t h0 = sa2v_sc_48be80_pre(g); void *r = scx_48be80(s, pc, g); sa2v_sc_48be80_post(g, h0); return r; }
#endif
