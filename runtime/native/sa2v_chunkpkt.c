/* sa2v_chunkpkt.c: the compact chunk-strip draw (Phase 2 stage 2c; helper H-D, 2026-10-28). Interface, rules and the
 * table V rows: sa2v_chunkpkt.h. This file is pure C over guest memory (reads only) plus the pending-draw hand-off to
 * the front end; the guest-side 0x42E1E0 hook is sa2v_chunkpkt_hook.c. Host-tested by runtime/tests/test_chunkpkt.c.
 *
 * sa2v_cpk_build replays the native 0x42E1E0 + 0x41BCF0 + memcpy (sa2v_native_ninja2.c) on INDICES instead of bytes:
 *   - first strip (F04 == 0 at 0x41BCF0): F14 = winding, F00 = F10 = 0, EFC = 98h, F08 = F0C, F04 += n;
 *   - later strips: when F04 - 2 > 0, one or two copies of the previous vertex (two when (F04 - 2) is odd and the new
 *     strip is not reversed, or even and reversed), each F04 += 1, F0C += 32; then the joint slot (F10 = F0C, F0C += 32),
 *     F14 = winding, F04 += 1 + n; after the strip, when F04 - 2 > 0 and F10 != 0, the joint slot receives a copy of
 *     the strip's first vertex (memcpy(base + F10, base + F10 + 32, 32));
 *   - each strip entry {int16 slot, u, v}: the slot's 6 dwords, then (float)u' * (1/255.f), (float)v' * (1/255.f) with
 *     u' = (int16)u >> 4 when uv16, else (int16)u.
 * A vertex is identified by its raw 6-byte entry (slot, u, v): identical entries give identical bytes, so the compact
 * form keeps one copy per distinct entry (first-appearance order) and an index per expanded vertex. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "sa2v_chunkpkt.h"
#if !defined(__arm__) && !defined(__vita__)
#include <time.h>
#endif
#include "sa2v_stripprof.h"

#if defined(__clang__)   /* only one float operation here ((float)int * K): nothing to contract; kept for symmetry */
#pragma STDC FP_CONTRACT OFF
#pragma clang fp contract(off)
#endif

int sa2v_chunkpkt_mode;
sa2v_cpk_stats sa2v_cpk_stats_g;
void (*sa2v_cpk_sync)(void);
volatile int sa2v_cpk_pending;

static inline uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline int32_t rd16s(const uint8_t *p) { int16_t v; memcpy(&v, p, 2); return v; }

#define G_DLFLAG 0x01A5570Au
#define G_F04    0x01933F04u

/* scratch: compact vertices + indices of the current draw (consumed before the next build, K5) */
static uint8_t  s_vtx[SA2V_CPK_MAXV * SA2V_CPK_STRIDE] __attribute__((aligned(16)));
static uint16_t s_idx[SA2V_CPK_MAXV] __attribute__((aligned(16)));
uint8_t *sa2v_cpk_scratch(void) { return s_vtx; }
/* entry (slot, u, v) -> compact index: a per-slot head (draw stamp + index; slots of one draw are a compact range, so
 * this stays in a few cache lines) and, for UV seams, a chain through the vertices of the same slot */
int sa2v_cpk_allow_small;
static uint32_t s_head[32768];             /* stamp << 16 | compact index of the slot's latest vertex */
static uint32_t s_uv[SA2V_CPK_MAXV];      /* raw u | v << 16 of each compact vertex */
static uint16_t s_next[SA2V_CPK_MAXV];    /* next compact vertex of the same slot, 0xFFFF = none */
static uint16_t s_slot[SA2V_CPK_MAXV];    /* the slot of each compact vertex */
static uint16_t s_uvoff[SA2V_CPK_MAXV];   /* Wave 20: byte offset from in->list to (u, v) of each compact vertex (no_dedup UV-tracked lists) */
static uint32_t s_stamp;

static inline uint32_t x87q(uint32_t b) {   /* fld/fstp of a float: a signalling NaN comes out quiet (0x42E750 moves the position that way) */
    return ((b << 1) > 0xFF000000u) ? (b | 0x00400000u) : b;
}
/* the bytes of one compact vertex from its slot (kind 1: position quieted, the dword at +18h) */
static inline void slot_bytes(uint8_t *o, const uint8_t *vs, uint32_t kind) {
    if (kind != 1) { memcpy(o, vs, 24); return; }   /* kinds 0, 2, 3: the slot's first 6 dwords as they are (mov copies) */
    uint32_t x, y, z, c; memcpy(&x, vs, 4); memcpy(&y, vs + 4, 4); memcpy(&z, vs + 8, 4); memcpy(&c, vs + 0x18, 4);
    x = x87q(x); y = x87q(y); z = x87q(z);
    memcpy(o, &x, 4); memcpy(o + 4, &y, 4); memcpy(o + 8, &z, 4); memcpy(o + 12, &c, 4);
}
#define KSTRIDE(k) ((k) ? 24u : SA2V_CPK_STRIDE)
#define KUV(k)     ((k) ? 16u : 24u)      /* offset of u, v inside a vertex (kinds 0 / 1) */
#define KHASUV(k)  ((k) < 2u)             /* kinds 2 / 3 (costfps: 0x42F2B0 / 0x42F0B0, the slot readers) have no u, v: 24 bytes = the slot's 6 dwords */
#define KES(k, sk) ((k) == 0u ? 6u : (k) == 2u ? 2u + 2u * (sk) : 6u + 2u * (sk))   /* entry stride: index (+ u, v) + 2 * skip words */
static int build_full(const uint8_t *g, const sa2v_cpk_in *in, sa2v_cpk_draw *out, sa2v_cpk_globals *gl, uint32_t *len, int defer, int no_dedup) {
    const uint32_t VS = KSTRIDE(in->kind), ES = KES(in->kind, in->skip);
    if (++s_stamp >= 0x10000u) { memset(s_head, 0, sizeof s_head); s_stamp = 1; }
    const uint32_t st = s_stamp;
    const float K = 1.0f / 255.0f;               /* the double at 0x9057C0 is (double)(1/255.f): exact products */
    uint32_t p = in->list, n04 = 0, off = in->off, nexp = 0, nvtx = 0;
    uint32_t f10 = 0, f14 = 0, f00 = rd32(g + 0x01933F00u), efc = rd32(g + 0x01933EFCu), f08 = rd32(g + 0x01933F08u);
    uint32_t last_sv = 0, last_slot = 0;
    for (uint32_t k = 0; k < in->nstrip; k++) {
        const int32_t c = rd16s(g + p); p += 2;
        if (c == 0 || c == -32768) return SA2V_CPK_R_NOSTRIP;  /* the guest would loop ~2^32 times / count garbage */
        const uint32_t rev = c <= 0, n = (uint32_t)(c < 0 ? -c : c);
        uint32_t jpos = UINT32_MAX;
        if (n04 == 0) {
            f14 = rev; f00 = 0; f10 = 0; n04 += n; efc = 0x98u; f08 = off;
        } else {
            const uint32_t a = n04 - 2u;
            if ((int32_t)a > 0) {
                const int two = (a & 1u) ? rev == 0 : rev != 0;
                if (nexp + 2u > SA2V_CPK_MAXV) return SA2V_CPK_R_BIG;
                s_idx[nexp] = s_idx[nexp - 1]; nexp++; n04++; off += VS;
                if (two) { s_idx[nexp] = s_idx[nexp - 1]; nexp++; n04++; off += VS; }
            }
            f10 = off; f14 = rev;
            if (nexp + 1u > SA2V_CPK_MAXV) return SA2V_CPK_R_BIG;
            jpos = nexp++; off += VS;                     /* the joint slot, filled after the strip */
            n04 += 1u + n;
        }
        if (nexp + n > SA2V_CPK_MAXV) return SA2V_CPK_R_BIG;
        for (uint32_t j = 0; j < n; j++, p += ES) {
            const uint8_t *e = g + p;
            const int32_t sl = rd16s(e);
            if (sl < 0) return SA2V_CPK_R_NEG;
            uint32_t uvraw = 0; if (KHASUV(in->kind)) memcpy(&uvraw, e + 2, 4);   /* kinds 2 / 3: one vertex per slot (the bytes do not depend on u, v) */
            uint32_t vi = 0xFFFFu;
            if (no_dedup) {
                if (nvtx >= SA2V_CPK_MAXV) return SA2V_CPK_R_BIG;
                vi = nvtx++;
                s_uv[vi] = uvraw;
                s_slot[vi] = (uint16_t)sl;
                s_uvoff[vi] = (uint16_t)(p - in->list + 2u);
            } else {
                const uint32_t hd = s_head[sl];
                if ((hd >> 16) == st) {
                    uint32_t q = hd & 0xFFFFu;
                    if (__builtin_expect(s_uv[q] == uvraw, 1)) vi = q;
                    else for (q = s_next[q]; q != 0xFFFFu; q = s_next[q]) if (s_uv[q] == uvraw) { vi = q; break; }
                }
                if (vi == 0xFFFFu) {                     /* a new vertex: bytes copied in the second pass below */
                    vi = nvtx++;
                    s_uv[vi] = uvraw;
                    s_next[vi] = (hd >> 16) == st ? (uint16_t)hd : (uint16_t)0xFFFFu;
                    s_head[sl] = st << 16 | vi;
                    s_slot[vi] = (uint16_t)sl;
                }
            }
            s_idx[nexp++] = (uint16_t)vi;
            off += VS;
        }
        if (KHASUV(in->kind)) { int32_t lv = rd16s(g + p - ES + 4u); if (in->uv16) lv >>= 4; last_sv = (uint32_t)lv; }
        last_slot = (uint32_t)rd16s(g + p - ES);
        if (jpos != UINT32_MAX) {
            const uint32_t a = n04 ? n04 - 2u : 0u;
            if ((int32_t)a > 0 && f10 != 0) s_idx[jpos] = s_idx[jpos + 1u];
            else return SA2V_CPK_R_STALE;
        }
    }
    if (nexp != n04) return SA2V_CPK_R_STALE;   /* cannot happen (each F04 step emits one vertex); kept as a guard */
    if (nexp <= 8u && !sa2v_cpk_allow_small) return SA2V_CPK_R_SMALL;
    /* second pass: the bytes of each distinct entry (the 6 dwords of its slot, then u, v as 0x42E1E0 computes them) */
    const uint8_t *va = g + in->varr;
    const int sh = in->uv16 ? 4 : 0;
    for (uint32_t i = 0; i < nvtx; i++) {
        uint8_t *o = s_vtx + i * VS;
        if (!defer) slot_bytes(o, va + ((uint32_t)s_slot[i] << 5), in->kind);   /* (deferred: the caller gathers, see sa2v_cpk_build2) */
        if (!KHASUV(in->kind)) continue;
        const uint32_t uvraw = s_uv[i];
        const float fu = (float)((int32_t)(int16_t)uvraw >> sh) * K, fv = (float)((int32_t)(int16_t)(uvraw >> 16) >> sh) * K;
        memcpy(o + KUV(in->kind), &fu, 4); memcpy(o + KUV(in->kind) + 4, &fv, 4);
    }
    out->guest_ptr = in->base + f08;
    out->prim_count = nexp - 2u;
    out->nexp = nexp; out->nvtx = nvtx; out->vtx = s_vtx; out->idx = s_idx;
    out->slot = NULL; out->uv = NULL; out->fill = NULL; out->stride = VS; out->gpu = 0; out->gbase = 0; out->gstart = 0;
    gl->f0c = off; gl->f04 = n04; gl->f08 = f08; gl->f10 = f10; gl->f14 = f14; gl->f00 = f00; gl->efc = efc;
    gl->last_sv = last_sv; gl->last_slot = last_slot;
    *len = p - in->list;
    return SA2V_CPK_R_OK;
}

/* ---------------------------------------------------------------------------------------------- topology cache
 * The strip topology (index list, slot of each distinct entry, its u, v floats) depends only on the strip-list bytes,
 * the UV mode and the vertex array base. An entry is reused only while those match and the strip-list bytes are
 * byte-identical to the copy saved at build time (one memcmp per use: any write to the list rebuilds). Entries live
 * in an arena; when it is full everything is dropped (epoch). Slot contents are never cached: every use copies the
 * live 6 dwords (pass 2). Nothing here names a GPU resource. */
#ifndef CPK_CACHE_N
#define CPK_CACHE_N  1024u   /* default entry count (a power of two: 2-way sets); run.cfg cpk_cache_n= */
#endif
#ifndef CPK_ARENA_KB
#define CPK_ARENA_KB 512u    /* default arena KB; run.cfg cpk_cache_kb= (512 KB avoids Metal Knuckles + stage arena thrash) */
#endif
#define CPK_ARENA    s_asz   /* City Escape uses 116 KB (68 strip lists) */
typedef struct {
    uint32_t list, nstrip, uv16, varr, len, epoch, nexp, nvtx, f10_rel, f14, last_sv, a_off, last_slot, use;
    uint32_t uv_ticket;
    uint8_t kind, skip, sealed, nocopy, uv_track, uv_dirty, uv_has_ticket, _pad;
} centry;
/* costfps: an entry of kind 2 / 3 made under cpk_cache=1 keeps no copy of its list bytes (sealed: reused on its key alone, never compared) and no u, v floats, so a large
 * costume model fits the arena (Metal Knuckles: ~230 KB of topology without the copies); it is a miss for any compare (cpk_cache 0 / 2, the writer check kills it). */
int sa2v_cpk_nocopy = 1;   /* run.cfg cpk_nocopy= (costfps): 0 every entry keeps its list copy (as before), 1 kinds 2 / 3 only (default), 2 every kind (lists never rewritten in place) */
int sa2v_cpk_uvref = 1;    /* Wave 20 (run.cfg cpk_uvref=1): in-place UV refresh for 0x795D60 UV-scrolled strip lists */
static inline uint32_t e_doff(const centry *e) { return e->a_off + (e->nocopy ? 0u : (e->len + 3u) & ~3u); }
/* (kinds 0 / 1 too, unless the list was ever rewritten in place: a list the writer check found is remembered here so UV-scrolled lists promote to uv_track) */
static uint32_t s_wrl[256], s_wrl_n;
static int wrl_has(uint32_t list) { for (uint32_t i = 0; i < s_wrl_n && i < 256u; i++) if (s_wrl[i] == list) return 1; return 0; }
static void wrl_add(uint32_t list) { if (!wrl_has(list)) s_wrl[s_wrl_n++ & 255u] = list; }
/* Boot-time shape (allocated once, on the first cache use; run.cfg cpk_cache_kb= / cpk_cache_n= must come before it; host: SA2V_CPK_CACHE_KB / _N). */
static centry *s_cache; static uint8_t *s_arena;
static uint32_t s_cn = CPK_CACHE_N, s_asz = CPK_ARENA_KB * 1024u;
static uint32_t s_apos, s_epoch = 1;
void sa2v_cpk_cache_shape(uint32_t kb, uint32_t n) {   /* ignored once allocated */
    if (s_cache) return;
    if (kb >= 16u && kb <= 4096u) s_asz = kb * 1024u;
    if (n >= 16u && n <= 8192u && !(n & (n - 1u))) s_cn = n;
}
static void cpk_alloc(void) {
#if !defined(__arm__) && !defined(__vita__)
    if (getenv("SA2V_CPK_NOCOPY")) sa2v_cpk_nocopy = atoi(getenv("SA2V_CPK_NOCOPY"));
    { extern int sa2v_cpk_idx; if (getenv("SA2V_CPK_IDX")) sa2v_cpk_idx = atoi(getenv("SA2V_CPK_IDX")); }
    if (getenv("SA2V_CPK_CACHE_KB") || getenv("SA2V_CPK_CACHE_N")) sa2v_cpk_cache_shape(getenv("SA2V_CPK_CACHE_KB") ? (uint32_t)atoi(getenv("SA2V_CPK_CACHE_KB")) : 0, getenv("SA2V_CPK_CACHE_N") ? (uint32_t)atoi(getenv("SA2V_CPK_CACHE_N")) : 0);
#endif
    s_cache = (centry *)calloc(s_cn, sizeof(centry));
    s_arena = (uint8_t *)malloc(s_asz);   /* malloc is 8-aligned on newlib; the arena data is read as bytes / 4-byte words, so that is enough */
    if (!s_cache || !s_arena) { free(s_cache); free(s_arena); s_cn = 0; s_cache = (centry *)calloc(1, sizeof(centry)); s_arena = NULL; s_asz = 0; sa2v_cpk_nocache = 1; }
}
int sa2v_cpk_nocache;
#define A4(x) (((x) + 3u) & ~3u)

/* ---- cpk_cache (branch cpkcache, 2026-11-15; run.cfg cpk_cache=0/1/2, sa2v_chunkpkt.h "sealed entries"): the guard above compares the whole
 * strip list (len bytes, two cold streams) on every use. With cpk_cache=1 an entry is SEALED at insert: its list bytes are marked in a granule
 * bitmap (256-byte granules over the 256 MB guest window), and every source that can change guest bytes behind the cache's back reports the
 * range first (sa2v_cpk_wr_range): a guest heap free / realloc move (sa2v_heap.c, the freed user area), a ReadFile into guest memory
 * (sa2v_files.c, before and after the read), the in-place writers the census found (tools/cpkcache/census.c; none in DL/AM/SH, see the doc).
 * A reported range that touches a marked granule kills exactly the entries whose list overlaps it (a scan of the 256 entries; granule bits are
 * only cleared with the arena). A sealed entry is then reused on the key alone: no list byte is read.
 * cpk_cache=2 (verify): every use that cpk_cache=1 would take from the cache also rebuilds the topology from the live list (build_full) and
 * compares it byte for byte with the cached one (index list, slots, u/v floats, list length, final globals); counted ok / bad; the draw itself
 * is exactly cpk_cache=0's. Mutants (cpk_cache_mut, verify must count bad > 0): 1 one cached index flipped at insert, 2 one cached u float
 * flipped at insert, 3 the range reports ignored (with the host poke SA2V_CPC_POKE: an unreported write into a sealed list). */
int sa2v_cpk_cache = 1;   /* default on 2026-11-16 (Vita DL +2.5-2.7 % in two A/Bs, verify 416k ok 0 bad); run.cfg cpk_cache=0 turns it off */
int sa2v_cpk_cache_mut;
sa2v_cpk_cache_stats sa2v_cpk_cache_st;
#if !defined(__arm__) && !defined(__vita__)
void (*sa2v_cpk_seal_note)(uint32_t list, uint32_t len), (*sa2v_cpk_kill_note)(uint32_t list, uint32_t len), (*sa2v_cpk_wr_note)(uint32_t lo, uint32_t hi), (*sa2v_cpk_use_note)(uint32_t list);
#endif
#define CPK_GRAN_SH 8u
static uint32_t s_gran[(0x10000000u >> CPK_GRAN_SH) / 32u];   /* 1 bit per 256-byte granule: some sealed list touches it (128 KB) */
static uint32_t s_gran_lo = 0xFFFFFFFFu, s_gran_hi;           /* bounding range of the marked granules (quick reject) */
static uint32_t s_scene;                                       /* GameMode ^ GameState << 16 at the last cpk_cache use */
static void seal_mark(uint32_t lo, uint32_t hi) {
    if (hi <= lo || hi > 0x10000000u) return;
    for (uint32_t k = lo >> CPK_GRAN_SH; k <= (hi - 1u) >> CPK_GRAN_SH; k++) s_gran[k >> 5] |= 1u << (k & 31u);
    if (lo < s_gran_lo) s_gran_lo = lo;
    if (hi > s_gran_hi) s_gran_hi = hi;
}
static void seal_clear(void) {
    if (s_gran_hi) memset(s_gran, 0, sizeof s_gran);
    s_gran_lo = 0xFFFFFFFFu; s_gran_hi = 0;
#if !defined(__arm__) && !defined(__vita__)
    if (sa2v_cpk_kill_note) sa2v_cpk_kill_note(0, 0);   /* host census: every entry dropped */
#endif
}
static void vr_kill(uint32_t lo, uint32_t hi);
/* cpk_idx (branch ce60-mhfr, 2026-12-05; run.cfg cpk_idx=, host SA2V_CPK_IDX; default 0): an address index for sa2v_cpk_wr_check. The check used to walk
 * EVERY cache entry (cpk_cache_n=2048 entries of 72 bytes = 147 KB) on each call of the UV-scroll writer 0x795D60, which Final Rush calls ~50 times a frame.
 * The index maps a 1 KB guest granule to the entry slots whose list bytes were stored overlapping it (nodes are only ever added, at the one place an
 * entry gets its list / len; a slot that was reused since is simply a stale candidate). A query collects the candidate slots of the granules of
 * [lo, hi), sorts them ascending and runs the UNCHANGED per-entry test and action on each, in the linear walk's order: every entry the linear walk would
 * act on overlaps [lo, hi), so it has a node in one of those granules. Falls back to the linear walk when the index is not usable (too many candidates,
 * the node pool refilled this epoch too often, an entry longer than 64 granules after the wide list is full).
 * 1 = on; 2 = verify (index query, then the linear walk does the work and every entry it finds in range must be a candidate: CPKIDX line ok / bad);
 * 3 = verify with a mutant (every 8th entry gets no nodes: must be caught). */
int sa2v_cpk_idx;
uint32_t sa2v_cpk_idx_st[8];   /* queries, by index, by linear walk (fallback), candidates, verify ok, verify bad, rebuilds, entries acted on */
#define CIX_SH 10u
#define CIX_HB 4096u
#define CIX_NODES 16384u
#define CIX_WIDE 64u
#define CIX_CAND 512u
static uint16_t s_ix_head[CIX_HB], s_ix_next[CIX_NODES], s_ix_slot[CIX_NODES], s_ix_wide[CIX_WIDE];
static uint32_t s_ix_n = 1, s_ix_nwide, s_ix_epoch, s_ix_broken, s_ix_ins;   /* node 0 = end of chain */
static inline uint32_t cix_h(uint32_t gran) { return (gran * 2654435761u) >> 20; }
/* cpk_idx=4 / 5 (branch ce60-frmh, 2026-12-05): as 1 / 2, plus a per-slot memo of the (list, len) whose nodes are already in the index this generation:
 * re-inserting the same list into the same slot (Final Rush: the UV-scroll lists are killed and rebuilt every tick, ~35 a frame, always into the same
 * slot) adds no new nodes. Without it every rebuild appended duplicate nodes, chains grew to hundreds of copies of one slot, the query collected up to
 * 512 candidates and insertion-sorted them (host: 3.8 us of the 3.9 us writer check) or overflowed into the linear walk. Exact: nodes are never removed
 * inside a generation (cix_clear starts a new one), so a memo hit means this slot's nodes for exactly these granules are present. */
#define CIX_MEMO 8192u
static uint32_t s_ix_gen = 1, s_ix_mg[CIX_MEMO], s_ix_ml[CIX_MEMO], s_ix_mz[CIX_MEMO];
static void cix_clear(void) { memset(s_ix_head, 0, sizeof s_ix_head); s_ix_n = 1; s_ix_nwide = 0; s_ix_broken = 0; s_ix_gen++; }
static void cix_add1(uint32_t slot, uint32_t list, uint32_t len) {
    const int memo = sa2v_cpk_idx >= 4 && slot < CIX_MEMO;
    if (memo && s_ix_mg[slot] == s_ix_gen && s_ix_ml[slot] == list && s_ix_mz[slot] == len) return;   /* nodes already present */
    const uint32_t g0 = list >> CIX_SH, g1 = (list + (len ? len - 1u : 0u)) >> CIX_SH;
    if (g1 - g0 >= 64u) { if (s_ix_nwide < CIX_WIDE) s_ix_wide[s_ix_nwide++] = (uint16_t)slot; else { s_ix_broken = 1; return; } }
    else {
        if (s_ix_n + (g1 - g0 + 1u) > CIX_NODES) { s_ix_broken = 1; return; }
        for (uint32_t k = g0; k <= g1; k++) { const uint32_t h = cix_h(k), nd = s_ix_n++; s_ix_slot[nd] = (uint16_t)slot; s_ix_next[nd] = s_ix_head[h]; s_ix_head[h] = (uint16_t)nd; }
    }
    if (memo) { s_ix_mg[slot] = s_ix_gen; s_ix_ml[slot] = list; s_ix_mz[slot] = len; }
}
static void cix_insert(uint32_t slot, uint32_t list, uint32_t len);
void sa2v_cpk_wr_range(uint32_t lo, uint32_t hi) {
    extern void sa2v_vj_wr_range(uint32_t, uint32_t) __attribute__((weak));
    if (&sa2v_vj_wr_range && sa2v_vj_wr_range) sa2v_vj_wr_range(lo, hi);   /* neon34: sync only if [lo, hi) overlaps in-flight zero-copy vertex ops */
#if !defined(__arm__) && !defined(__vita__)
    if (sa2v_cpk_wr_note) sa2v_cpk_wr_note(lo, hi);
#endif
    if (__builtin_expect(hi <= s_gran_lo || lo >= s_gran_hi, 1)) return;      /* (also: nothing sealed) */
    sa2v_cpk_cache_st.wr_near++;
    if (sa2v_cpk_cache_mut == 3) return;
    if (lo < s_gran_lo) lo = s_gran_lo;
    if (hi > s_gran_hi) hi = s_gran_hi;
    int any = 0;
    for (uint32_t k = lo >> CPK_GRAN_SH; k <= (hi - 1u) >> CPK_GRAN_SH; k++) if (s_gran[k >> 5] & (1u << (k & 31u))) { any = 1; break; }
    if (!any) return;
    sa2v_cpk_cache_st.wr_gran++;
    vr_kill(lo, hi);
    const int ix = sa2v_cpk_idx >= 4 ? sa2v_cpk_idx - 3 : sa2v_cpk_idx;
    if (ix == 1 && s_cache && s_cn && hi > lo && !s_ix_broken && hi - lo <= (64u << CIX_SH)) {
        if (s_ix_epoch != s_epoch) return;
        for (uint32_t i = 0; i < s_ix_nwide; i++) {
            centry *e = &s_cache[s_ix_wide[i]];
            if (e->epoch == s_epoch && e->list < hi && e->list + e->len > lo) {
                e->epoch = 0; sa2v_cpk_cache_st.killed++;
#if !defined(__arm__) && !defined(__vita__)
                if (sa2v_cpk_kill_note) sa2v_cpk_kill_note(e->list, e->len);
#endif
            }
        }
        for (uint32_t k = lo >> CIX_SH; k <= (hi - 1u) >> CIX_SH; k++) {
            for (uint32_t nd = s_ix_head[cix_h(k)]; nd; nd = s_ix_next[nd]) {
                centry *e = &s_cache[s_ix_slot[nd]];
                if (e->epoch == s_epoch && e->list < hi && e->list + e->len > lo) {
                    e->epoch = 0; sa2v_cpk_cache_st.killed++;
#if !defined(__arm__) && !defined(__vita__)
                    if (sa2v_cpk_kill_note) sa2v_cpk_kill_note(e->list, e->len);
#endif
                }
            }
        }
        return;
    }
    for (uint32_t i = 0; s_cache && i < s_cn; i++) {
        centry *e = &s_cache[i];
        if (e->epoch == s_epoch && e->list < hi && e->list + e->len > lo) {
            e->epoch = 0; sa2v_cpk_cache_st.killed++;
#if !defined(__arm__) && !defined(__vita__)
            if (sa2v_cpk_kill_note) sa2v_cpk_kill_note(e->list, e->len);
#endif
        }
    }
}

/* ---- fps-char cpk_fast: the cache guard's byte compare. newlib's memcmp (Vita) is a byte loop unless BOTH pointers are 4-aligned, and the strip lists are
 * only 2-aligned in guest memory (STRIPPROF: 25.6 us per lookup, 0.44 ms/frame). cpk_eq compares 32 bytes per step with unaligned word loads and a prefetch ahead;
 * the result (equal / not equal) is memcmp(...) == 0 exactly. run.cfg cpk_fast=0 (memcmp) | 1 (cpk_eq) | 2 (both, mismatches counted, memcmp's answer used). */
int sa2v_cpk_fast;
unsigned sa2v_cpk_fast_cnt[4];   /* fast lookups, verify runs, verify mismatches */
static inline uint32_t ld32u(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static int cpk_eq(const uint8_t *a, const uint8_t *b, uint32_t n) {
    uint32_t i = 0;
    for (; i + 32u <= n; i += 32u) {
        __builtin_prefetch(a + i + 96u); __builtin_prefetch(b + i + 96u);
        const uint32_t d = (ld32u(a + i) ^ ld32u(b + i)) | (ld32u(a + i + 4) ^ ld32u(b + i + 4)) | (ld32u(a + i + 8) ^ ld32u(b + i + 8)) | (ld32u(a + i + 12) ^ ld32u(b + i + 12)) |
                           (ld32u(a + i + 16) ^ ld32u(b + i + 16)) | (ld32u(a + i + 20) ^ ld32u(b + i + 20)) | (ld32u(a + i + 24) ^ ld32u(b + i + 24)) | (ld32u(a + i + 28) ^ ld32u(b + i + 28));
        if (d) return 0;
    }
    for (; i + 4u <= n; i += 4u) if (ld32u(a + i) != ld32u(b + i)) return 0;
    for (; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}
static inline int cpk_same(const uint8_t *a, const uint8_t *b, uint32_t n) {
    if (sa2v_cpk_fast == 0) return memcmp(a, b, n) == 0;
    if (sa2v_cpk_fast == 1) { sa2v_cpk_fast_cnt[0]++; return cpk_eq(a, b, n); }
    const int m = memcmp(a, b, n) == 0, f = cpk_eq(a, b, n);
    sa2v_cpk_fast_cnt[1]++; if (m != f) sa2v_cpk_fast_cnt[2]++;
    return m;
}

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
void sa2v_cpk_gather_to(uint8_t *dst, const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot, const float *uv, uint32_t kind) {
    const uint8_t *va = g + varr;
    if (kind == 0u) {
        uint8_t *o = dst;
#if defined(__ARM_NEON)
        for (uint32_t i = 0; i < nvtx; i++, o += 32u) {
            if (i + 4u < nvtx) __builtin_prefetch(va + ((uint32_t)slot[i + 4u] << 5), 0, 1);
            const uint8_t *vs = va + ((uint32_t)slot[i] << 5);
            vst1q_u32((uint32_t *)o, vld1q_u32((const uint32_t *)vs));
            vst1q_u32((uint32_t *)(o + 16), vcombine_u32(vld1_u32((const uint32_t *)(vs + 16)), vld1_u32((const uint32_t *)(uv + 2u * i))));
        }
#else
        for (uint32_t i = 0; i < nvtx; i++, o += 32u) {
            if (i + 2u < nvtx) __builtin_prefetch(va + ((uint32_t)slot[i + 2u] << 5), 0, 1);
            memcpy(o, va + ((uint32_t)slot[i] << 5), 24);
            memcpy(o + 24, uv + 2u * i, 8);
        }
#endif
        return;
    }
    if (kind == 1u) {
        uint8_t *o = dst;
#if defined(__ARM_NEON)
        const uint32x4_t vff = vdupq_n_u32(0xFF000000u), vq = vdupq_n_u32(0x00400000u);
        for (uint32_t i = 0; i < nvtx; i++, o += 24u) {
            if (i + 4u < nvtx) __builtin_prefetch(va + ((uint32_t)slot[i + 4u] << 5), 0, 1);
            const uint8_t *vs = va + ((uint32_t)slot[i] << 5);
            uint32x4_t v = vld1q_u32((const uint32_t *)vs);
            v = vorrq_u32(v, vandq_u32(vcgtq_u32(vshlq_n_u32(v, 1), vff), vq));
            uint32_t c; memcpy(&c, vs + 0x18, 4);
            v = vsetq_lane_u32(c, v, 3);
            vst1q_u32((uint32_t *)o, v);
            vst1_u32((uint32_t *)(o + 16), vld1_u32((const uint32_t *)(uv + 2u * i)));
        }
#else
        for (uint32_t i = 0; i < nvtx; i++, o += 24u) {
            if (i + 2u < nvtx) __builtin_prefetch(va + ((uint32_t)slot[i + 2u] << 5), 0, 1);
            const uint8_t *vs = va + ((uint32_t)slot[i] << 5);
            uint32_t x, y, z, c;
            memcpy(&x, vs, 4); memcpy(&y, vs + 4, 4); memcpy(&z, vs + 8, 4); memcpy(&c, vs + 0x18, 4);
            x = x87q(x); y = x87q(y); z = x87q(z);
            memcpy(o, &x, 4); memcpy(o + 4, &y, 4); memcpy(o + 8, &z, 4); memcpy(o + 12, &c, 4);
            memcpy(o + 16, uv + 2u * i, 8);
        }
#endif
        return;
    }
    uint8_t *o = dst;
#if defined(__ARM_NEON)
    for (uint32_t i = 0; i < nvtx; i++, o += 24u) {
        if (i + 4u < nvtx) __builtin_prefetch(va + ((uint32_t)slot[i + 4u] << 5), 0, 1);
        const uint8_t *vs = va + ((uint32_t)slot[i] << 5);
        vst1q_u32((uint32_t *)o, vld1q_u32((const uint32_t *)vs));
        vst1_u32((uint32_t *)(o + 16), vld1_u32((const uint32_t *)(vs + 16)));
    }
#else
    for (uint32_t i = 0; i < nvtx; i++, o += 24u) {
        if (i + 2u < nvtx) __builtin_prefetch(va + ((uint32_t)slot[i + 2u] << 5), 0, 1);
        memcpy(o, va + ((uint32_t)slot[i] << 5), 24);
    }
#endif
}
static inline void gather(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot, const float *uv, uint32_t kind) {
    sa2v_cpk_gather_to(s_vtx, g, varr, nvtx, slot, uv, kind);
}

#if !defined(__arm__) && !defined(__vita__)
uint64_t (*sa2v_cpk_clock)(void);                  /* host census: ns clock for the section times below (NULL: not timed) */
uint64_t sa2v_cpk_hostt[8];                         /* ns: 0 key+guard, 1 hit gather, 2 build_full + insert (misses), 3 verify; 4 guard bytes, 5 guards */
#define HT_NOW() (sa2v_cpk_clock ? sa2v_cpk_clock() : 0u)
#define HT_ADD(i, v) (sa2v_cpk_hostt[i] += (v))
#else
#define HT_NOW() 0u
#define HT_ADD(i, v) ((void)0)
#endif
extern uint32_t sa2v_vj_next_ticket(void) __attribute__((weak));
extern int sa2v_vj_done_ge(uint32_t t) __attribute__((weak));
extern int sa2v_vj_has_pending(void) __attribute__((weak));
static void cpk_uv_refresh(const uint8_t *g, centry *e) {
    if (e->uv_has_ticket && &sa2v_vj_has_pending && sa2v_vj_has_pending() &&
        &sa2v_vj_done_ge && !sa2v_vj_done_ge(e->uv_ticket)) {
        if (sa2v_cpk_sync) sa2v_cpk_sync();
    }
    uint8_t *a = s_arena + e_doff(e);
    const uint32_t uv_off = A4(e->nexp * 2u) + A4(e->nvtx * 2u);
    float *uv = (float *)(void *)(a + uv_off);
    const uint16_t *uoff = (const uint16_t *)(const void *)(a + uv_off + e->nvtx * 8u);
    const uint8_t *base = g + e->list;
    const float K = 1.0f / 255.0f;
    const int sh = e->uv16 ? 4 : 0;
    const uint32_t nv = e->nvtx;
    for (uint32_t i = 0; i < nv; i++) {
        const uint8_t *p = base + uoff[i];
        uv[2u * i]      = (float)((int32_t)rd16s(p) >> sh) * K;
        uv[2u * i + 1u] = (float)((int32_t)rd16s(p + 2u) >> sh) * K;
    }
    if (nv) e->last_sv = (uint32_t)((int32_t)rd16s(base + uoff[nv - 1u] + 2u) >> sh);
    e->uv_dirty = 0u;
    e->uv_has_ticket = 0u;
    sa2v_cpk_cache_st.uv_refreshed++;
}
/* cpk_cache=2: the entry cpk_cache=1 would reuse vs a fresh build from the live list (same = the guard's own answer, for the stale count) */
static void cache_verify(const uint8_t *g, const sa2v_cpk_in *in, const centry *e, int same) {
    sa2v_cpk_draw d = {0}; sa2v_cpk_globals gf = {0}; uint32_t len = 0;
    const int why = build_full(g, in, &d, &gf, &len, 1, (int)e->uv_track);   /* defer = 1: the slot bytes are not read (only the topology is compared) */
    const uint8_t *a = s_arena + e_doff(e);
    const uint16_t *idx = (const uint16_t *)(const void *)a;
    const uint16_t *slot = (const uint16_t *)(const void *)(a + A4(e->nexp * 2u));
    const float *uv = (const float *)(const void *)(a + A4(e->nexp * 2u) + A4(e->nvtx * 2u));
    const uint32_t VS = KSTRIDE(in->kind);
    int ok = !why && len == e->len && d.nexp == e->nexp && d.nvtx == e->nvtx && !memcmp(s_idx, idx, e->nexp * 2u) && !memcmp(s_slot, slot, e->nvtx * 2u) &&
             gf.f10 == (e->f10_rel ? in->off + e->f10_rel : 0u) && gf.f14 == e->f14 && gf.f00 == 0u && gf.efc == 0x98u && gf.f08 == in->off &&
             gf.f0c == in->off + e->nexp * VS && gf.f04 == e->nexp && gf.last_sv == e->last_sv && gf.last_slot == e->last_slot;
    for (uint32_t i = 0; ok && KHASUV(in->kind) && i < e->nvtx; i++) if (memcmp(s_vtx + i * VS + KUV(in->kind), uv + 2u * i, 8)) ok = 0;
    if (ok) sa2v_cpk_cache_st.verify_ok++; else sa2v_cpk_cache_st.verify_bad++;
    if (!same) sa2v_cpk_cache_st.verify_stale++;   /* the list bytes changed under a sealed entry (bad unless the rebuild happens to match) */
}

int sa2v_cpk_build(const uint8_t *g, const sa2v_cpk_in *in, uint32_t vsize, sa2v_cpk_draw *out, sa2v_cpk_globals *gl) {
    return sa2v_cpk_build2(g, in, vsize, out, gl, 0);
}
/* the slot bytes of a deferred build that has no arena copy: read now, after the queue is idle */
static void late_slots(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot, uint32_t kind) {
    if (sa2v_cpk_sync) sa2v_cpk_sync();
    const uint8_t *va = g + varr;
    const uint32_t VS = KSTRIDE(kind);
    for (uint32_t i = 0; i < nvtx; i++) slot_bytes(s_vtx + i * VS, va + ((uint32_t)slot[i] << 5), kind);
}
int sa2v_cpk_build2(const uint8_t *g, const sa2v_cpk_in *in, uint32_t vsize, sa2v_cpk_draw *out, sa2v_cpk_globals *gl, int defer) {
    if (g[G_DLFLAG]) return SA2V_CPK_R_DLFLAG;
    if (rd32(g + G_F04)) return SA2V_CPK_R_OPEN;
    if (vsize != KSTRIDE(in->kind)) return SA2V_CPK_R_VSIZE;
    if (!in->nstrip) return SA2V_CPK_R_NOSTRIP;
    if (__builtin_expect(!s_cache, 0)) cpk_alloc();
    if (__builtin_expect(!s_cn, 0)) return SA2V_CPK_R_NOSTRIP;
    /* Wave 23: 4-way set-associative on a multiplicative hash of the list address (kills Biolizard's 1,424 2-way conflict evictions, zero extra RAM) */
    static uint32_t s_use;
    centry *const w0 = &s_cache[4u * (((in->list * 2654435761u) >> 16) & (s_cn / 4u - 1u))];
    centry *e = NULL;
    for (unsigned wi = 0; wi < 4u; wi++) {
        if (w0[wi].epoch == s_epoch && w0[wi].list == in->list) { e = &w0[wi]; break; }
    }
    if (!e) {
        e = &w0[0];
        for (unsigned wi = 0; wi < 4u; wi++) {
            if (w0[wi].epoch != s_epoch) { e = &w0[wi]; break; }
            if (w0[wi].use < e->use) e = &w0[wi];
        }
    }
    e->use = ++s_use;
#ifdef SA2V_STRIPPROF
    const uint64_t sp0 = SPR_NOW();
#endif
    const uint64_t ht0 = HT_NOW();
    const int cc = sa2v_cpk_cache;
    if (cc) {   /* Wave 37: match NCE/NCX reload key — (GameMode, CurrentLevel) + gs<=4 reload transition, so in-stage respawns (gs 16->9->5->7->16) keep cpk_cache warm */
        static uint16_t s_prev_gs;
        const uint32_t gm = rd32(g + 0x0174B040u);
        const uint16_t gs = *(const uint16_t *)(const void *)(g + 0x01934BE0u);
        const uint32_t lv = rd32(g + 0x01934B70u) & 0xFFFFu;
        const uint32_t sc = (gm ^ (lv << 16)) ^ 0x5A000000u;
        const int gs_reload = (gs <= 4u && s_prev_gs > 4u);
        s_prev_gs = gs;
        if (sc != s_scene || gs_reload) {
            if (sa2v_cpk_sync) sa2v_cpk_sync();   /* deferred gathers may still read the old entries' slot / UV copies */
            s_scene = sc; s_apos = 0; s_epoch++; seal_clear(); sa2v_cpk_cache_st.scene_drops++;
        }
    }
    const int key_ = !sa2v_cpk_nocache && e->epoch == s_epoch && e->list == in->list && e->nstrip == in->nstrip && e->uv16 == in->uv16 &&
        e->varr == in->varr && e->kind == in->kind && (!in->kind || e->skip == in->skip);
    int hit_;
    if (cc == 1 && (!key_ || e->sealed)) { hit_ = key_; if (key_) sa2v_cpk_cache_st.sealed_hit++; }   /* sealed: the key alone (no list byte read) */
    else {
        if (key_ && e->uv_track && e->uv_dirty) { cpk_uv_refresh(g, e); hit_ = 1; }
        else hit_ = key_ && !e->nocopy && cpk_same(g + in->list, s_arena + e->a_off, e->len);
        if (key_) { HT_ADD(4, e->len); HT_ADD(5, 1); if (!hit_) sa2v_cpk_cache_st.guard_fail++; }
        if (cc == 2 && key_ && e->sealed) { const uint64_t hv = HT_NOW(); cache_verify(g, in, e, hit_); HT_ADD(3, HT_NOW() - hv); (void)hv; }
        else if (cc && hit_) {   /* made under cpk_cache=0 (ab_live): the compare just proved the bytes equal the copy, so it is sealed from here */
            e->sealed = 1; seal_mark(e->list, e->list + e->len); sa2v_cpk_cache_st.sealed++;
#if !defined(__arm__) && !defined(__vita__)
            if (sa2v_cpk_seal_note) sa2v_cpk_seal_note(e->list, e->len);
#endif
        }
    }
    const uint64_t ht1 = HT_NOW(); HT_ADD(0, ht1 - ht0); (void)ht0; (void)ht1;
#ifdef SA2V_STRIPPROF
    const uint64_t sp1 = SPR_NOW(); SPR_ADD(58, sp1 - sp0);
#endif
    if (hit_ && e->nexp <= 8u && !sa2v_cpk_allow_small) return SA2V_CPK_R_SMALL;   /* (entries of small strips exist only after an NCE build) */
    if (hit_) {
        if (__builtin_expect(e->uv_dirty != 0u, 0)) cpk_uv_refresh(g, e);
        const uint8_t *a = s_arena + e_doff(e);
        const uint16_t *idx = (const uint16_t *)(const void *)a;
        const uint16_t *slot = (const uint16_t *)(const void *)(a + A4(e->nexp * 2u));
        const float *uv = KHASUV(in->kind) ? (const float *)(const void *)(a + A4(e->nexp * 2u) + A4(e->nvtx * 2u)) : NULL;
        if (!defer) gather(g, in->varr, e->nvtx, slot, uv, in->kind);
        else if (e->uv_track && &sa2v_vj_next_ticket) { e->uv_ticket = sa2v_vj_next_ticket(); e->uv_has_ticket = 1u; }
        HT_ADD(1, HT_NOW() - ht1);
#ifdef SA2V_STRIPPROF
        SPR_ADD(59, SPR_NOW() - sp1);
#endif
        out->guest_ptr = in->base + in->off; out->prim_count = e->nexp - 2u;
        out->nexp = e->nexp; out->nvtx = e->nvtx; out->vtx = defer ? NULL : s_vtx; out->idx = idx;
        out->slot = slot; out->uv = uv; out->fill = NULL; out->stride = KSTRIDE(in->kind); out->gpu = 0; out->gbase = 0; out->gstart = 0;
        gl->f08 = in->off; gl->f0c = in->off + e->nexp * KSTRIDE(in->kind); gl->f04 = e->nexp;
        gl->f10 = e->f10_rel ? in->off + e->f10_rel : 0u; gl->f14 = e->f14; gl->f00 = 0; gl->efc = 0x98u; gl->last_sv = e->last_sv; gl->last_slot = e->last_slot;
        sa2v_cpk_stats_g.cache_hit++;
#if !defined(__arm__) && !defined(__vita__)
        if (sa2v_cpk_use_note) sa2v_cpk_use_note(in->list);   /* host census: poke target choice */
#endif
#ifdef SA2V_STRIPPROF
        SPR_ADD(60, SPR_NOW() - sp0);
#endif
        return SA2V_CPK_R_OK;
    }
    uint32_t len = 0;
#ifdef SA2V_STRIPPROF
    const uint64_t sp2 = SPR_NOW();
#endif
    const int want_uvt = (sa2v_cpk_uvref && cc != 0 && KHASUV(in->kind) && wrl_has(in->list));
    const int why = build_full(g, in, out, gl, &len, defer, want_uvt);
#ifdef SA2V_STRIPPROF
    const uint64_t sp3 = SPR_NOW(); SPR_ADD(61, sp3 - sp2);
#endif
    if (!why && out->nexp > sa2v_cpk_stats_g.max_exp) sa2v_cpk_stats_g.max_exp = out->nexp;
    if (why) return why;
    if (sa2v_cpk_nocache) { if (defer) late_slots(g, in->varr, out->nvtx, s_slot, in->kind); return why; }
    sa2v_cpk_stats_g.cache_miss++;
    const uint32_t VS_ = KSTRIDE(in->kind);
    const uint8_t uv_track = (uint8_t)(want_uvt && len <= 0xFFFCu);
    const uint32_t nocopy = (cc == 1 && uv_track) || (cc == 1 && sa2v_cpk_nocopy && (in->kind >= 2u || sa2v_cpk_nocopy == 2) && !wrl_has(in->list));
    const uint32_t lb = nocopy ? 0u : A4(len);
    const uint32_t need = lb + A4(out->nexp * 2u) + A4(out->nvtx * 2u) + (KHASUV(in->kind) ? out->nvtx * 8u : 0u) + (uv_track ? A4(out->nvtx * 2u) : 0u);
    if (need > CPK_ARENA) { if (defer) late_slots(g, in->varr, out->nvtx, s_slot, in->kind); return SA2V_CPK_R_OK; }
    if (s_apos + need > CPK_ARENA) {
        if (sa2v_cpk_sync) sa2v_cpk_sync();      /* deferred gathers may still read the old entries' slot / UV copies */
        s_apos = 0; s_epoch++; sa2v_cpk_stats_g.cache_flush++;
        seal_clear();
    }
#if !defined(__arm__) && !defined(__vita__)
    if (sa2v_cpk_kill_note && e->epoch == s_epoch) sa2v_cpk_kill_note(e->list, e->len);   /* host census: the evicted entry is no longer watched */
#endif
    if (e->epoch == s_epoch && e->list != in->list) sa2v_cpk_cache_st.evict++;
    uint8_t *a = s_arena + s_apos;
    if (!nocopy) memcpy(a, g + in->list, len);
    memcpy(a + lb, s_idx, out->nexp * 2u);
    memcpy(a + lb + A4(out->nexp * 2u), s_slot, out->nvtx * 2u);
    float *uv = KHASUV(in->kind) ? (float *)(void *)(a + lb + A4(out->nexp * 2u) + A4(out->nvtx * 2u)) : NULL;
    if (KHASUV(in->kind)) for (uint32_t i = 0; i < out->nvtx; i++) memcpy(uv + 2u * i, s_vtx + i * VS_ + KUV(in->kind), 8);
    if (uv_track) memcpy(a + lb + A4(out->nexp * 2u) + A4(out->nvtx * 2u) + out->nvtx * 8u, s_uvoff, out->nvtx * 2u);
    e->list = in->list; e->nstrip = in->nstrip; e->uv16 = in->uv16; e->varr = in->varr; e->len = len; e->epoch = s_epoch;
    cix_insert((uint32_t)(e - s_cache), in->list, len);
    e->nexp = out->nexp; e->nvtx = out->nvtx; e->f10_rel = gl->f10 ? gl->f10 - in->off : 0u; e->f14 = gl->f14;
    e->last_sv = gl->last_sv; e->a_off = s_apos; e->kind = (uint8_t)in->kind; e->skip = (uint8_t)in->skip; e->last_slot = gl->last_slot;
    e->nocopy = (uint8_t)nocopy; e->sealed = (uint8_t)(cc != 0);
    e->uv_track = uv_track; e->uv_dirty = 0u;
    if (defer && uv_track && &sa2v_vj_next_ticket) { e->uv_ticket = sa2v_vj_next_ticket(); e->uv_has_ticket = 1u; }
    else { e->uv_ticket = 0u; e->uv_has_ticket = 0u; }
#if !defined(__arm__) && !defined(__vita__)
    if (sa2v_cpk_seal_note) sa2v_cpk_seal_note(in->list, len);   /* host census: every insert (the trap watches the sealed ones) */
#endif
    if (cc) {
        seal_mark(in->list, in->list + len); sa2v_cpk_cache_st.sealed++;
        if (sa2v_cpk_cache_mut == 1 && out->nexp > 3u) { uint16_t *ix = (uint16_t *)(void *)(a + lb); if (out->nvtx > 1u) ix[1] = (uint16_t)(ix[1] == 0 ? 1 : 0); }
        if (sa2v_cpk_cache_mut == 2 && out->nvtx && uv) uv[0] += 1.0f;
    }
    out->slot = (const uint16_t *)(const void *)(a + lb + A4(out->nexp * 2u)); out->uv = uv;
    if (defer) out->vtx = NULL;
    s_apos += need;
    if (s_apos > sa2v_cpk_stats_g.arena_hiwater) sa2v_cpk_stats_g.arena_hiwater = s_apos;
    HT_ADD(2, HT_NOW() - ht1);
#ifdef SA2V_STRIPPROF
    SPR_ADD(62, SPR_NOW() - sp3);
#endif
    return SA2V_CPK_R_OK;
}

void sa2v_cpk_expand(const sa2v_cpk_draw *d, uint8_t *dst) {
    const uint32_t VS = d->stride ? d->stride : SA2V_CPK_STRIDE;
    for (uint32_t i = 0; i < d->nexp; i++) memcpy(dst + i * VS, d->vtx + (uint32_t)d->idx[i] * VS, VS);
}

/* ---------------------------------------------------------------------------------------------- pending hand-off */
static sa2v_cpk_draw s_pend;
static int s_taken;
void sa2v_chunkpkt_set_pending(const sa2v_cpk_draw *d) { s_pend = *d; s_taken = 0; sa2v_cpk_pending = 1; }
int sa2v_chunkpkt_take(uint32_t guest_ptr, uint32_t prim, uint32_t prim_count, uint32_t stride, sa2v_cpk_draw *out) {
    if (!sa2v_cpk_pending || s_taken || guest_ptr != s_pend.guest_ptr || prim != 5u || prim_count != s_pend.prim_count ||
        stride != (s_pend.stride ? s_pend.stride : SA2V_CPK_STRIDE)) return 0;
    s_taken = 1; *out = s_pend; sa2v_cpk_stats_g.taken++;
    return 1;
}
int sa2v_chunkpkt_clear_pending(void) {
    const int lost = sa2v_cpk_pending && !s_taken;
    sa2v_cpk_pending = 0; s_taken = 0;
    if (lost) sa2v_cpk_stats_g.lost++;
    return lost;
}

void sa2v_chunkpkt_check_take(const sa2v_cpk_draw *d, const uint8_t *v) {
    const uint32_t VS = d->stride ? d->stride : SA2V_CPK_STRIDE;
    for (uint32_t i = 0; i < d->nexp; i++)
        if (memcmp(v + i * VS, d->vtx + (uint32_t)d->idx[i] * VS, VS)) { sa2v_cpk_stats_g.take_bad++; return; }
    sa2v_cpk_stats_g.take_ok++;
}

/* ---- the chunk_fuse range scan cache (sa2v_native_ninja2.c cf_vsync, chunk_fuse >= 3): before a slot-reading strip drawer the interpreter walks the
 * strip list to find the slot range [lo, hi) to wait for. That range is a function of the list bytes [list, end), the count word and the vertex
 * array: the same sealed-entry rules as the topology (granule marks, reports, writer checks kill it, s_epoch drops it). */
#ifndef CPK_VR_N
#define CPK_VR_N 512u
#endif
typedef struct { uint32_t list, cw, vb, kind, end, epoch, lo, hi; } vrent;
static vrent s_vr[CPK_VR_N];
/* vr index (cpk_idx=4 / 5, branch ce60-frmh): the same 1 KB-granule node index as the entry index above, over the 512 range-cache slots, so the
 * writer check's vr_kill visits only range entries stored over the written granules instead of all 512 (host: 0.4 us of the remaining 0.63 us a check).
 * Maintained under every key (one memo test per range-cache seal); used only by cpk_idx >= 4. A live entry always has its nodes (nodes are only removed
 * by a clear, which comes with a new epoch or a rebuild that re-adds every live entry); a stale node only costs one rejected test. */
#define VX_HB 1024u
#define VX_NODES 4096u
static uint16_t s_vx_head[VX_HB], s_vx_next[VX_NODES], s_vx_slot[VX_NODES];
static uint32_t s_vx_n = 1, s_vx_epoch, s_vx_broken, s_vx_gen = 1, s_vx_mg[CPK_VR_N], s_vx_ml[CPK_VR_N], s_vx_me[CPK_VR_N];
static inline uint32_t vx_h(uint32_t gran) { return (gran * 2654435761u) >> 22; }
static void vx_clear(void) { memset(s_vx_head, 0, sizeof s_vx_head); s_vx_n = 1; s_vx_broken = 0; s_vx_gen++; }
static void vx_add1(uint32_t slot, uint32_t list, uint32_t end) {
    if (s_vx_mg[slot] == s_vx_gen && s_vx_ml[slot] == list && s_vx_me[slot] == end) return;
    const uint32_t g0 = list >> CIX_SH, g1 = (end - 1u) >> CIX_SH;
    if (end <= list || g1 - g0 >= 64u || s_vx_n + (g1 - g0 + 1u) > VX_NODES) { s_vx_broken = 1; return; }
    for (uint32_t k = g0; k <= g1; k++) { const uint32_t h = vx_h(k), nd = s_vx_n++; s_vx_slot[nd] = (uint16_t)slot; s_vx_next[nd] = s_vx_head[h]; s_vx_head[h] = (uint16_t)nd; }
    s_vx_mg[slot] = s_vx_gen; s_vx_ml[slot] = list; s_vx_me[slot] = end;
}
static void vx_insert(uint32_t slot, uint32_t list, uint32_t end) {
    if (s_vx_epoch != s_epoch) { vx_clear(); s_vx_epoch = s_epoch; }
    if (s_vx_broken) {   /* pool full / an odd entry: rebuild from the live range entries (stale nodes go); stays broken (linear kill) if that fails */
        vx_clear();
        for (uint32_t i = 0; i < CPK_VR_N && !s_vx_broken; i++) if (i != slot && s_vr[i].epoch == s_epoch) vx_add1(i, s_vr[i].list, s_vr[i].end);
        sa2v_cpk_idx_st[6]++;
    }
    if (!s_vx_broken) vx_add1(slot, list, end);
}
static inline void vr_kill1(vrent *v, uint32_t lo, uint32_t hi) {
    if (v->epoch == s_epoch && v->list < hi && v->end > lo) {
        v->epoch = 0; sa2v_cpk_cache_st.vr_killed++;
#if !defined(__arm__) && !defined(__vita__)
        if (sa2v_cpk_kill_note) sa2v_cpk_kill_note(v->list, v->end - v->list);
#endif
    }
}
static void vr_kill(uint32_t lo, uint32_t hi) {
    if (sa2v_cpk_idx >= 4 && hi > lo && hi - lo <= (64u << CIX_SH) && !s_vx_broken) {
        if (s_vx_epoch != s_epoch) return;   /* no range entry stored in this epoch: none is live */
        if (sa2v_cpk_idx == 4) {
            for (uint32_t k = lo >> CIX_SH; k <= (hi - 1u) >> CIX_SH; k++)
                for (uint32_t nd = s_vx_head[vx_h(k)]; nd; nd = s_vx_next[nd]) vr_kill1(&s_vr[s_vx_slot[nd]], lo, hi);
            return;
        }
        /* 5 = verify: every entry the linear walk below kills must have a node in one of the query granules */
        int bad = 0;
        for (uint32_t i = 0; i < CPK_VR_N; i++) {
            const vrent *v = &s_vr[i];
            if (v->epoch != s_epoch || v->list >= hi || v->end <= lo) continue;
            int f = 0;
            for (uint32_t k = lo >> CIX_SH; !f && k <= (hi - 1u) >> CIX_SH; k++)
                for (uint32_t nd = s_vx_head[vx_h(k)]; nd; nd = s_vx_next[nd]) if (s_vx_slot[nd] == i) { f = 1; break; }
            if (!f) bad = 1;
        }
        sa2v_cpk_idx_st[bad ? 5 : 4]++;
    }
    for (uint32_t i = 0; i < CPK_VR_N; i++) vr_kill1(&s_vr[i], lo, hi);
}
int sa2v_cpk_vrange(const uint8_t *g, int kind, uint32_t list, uint32_t cw, uint32_t vb, uint32_t *lo, uint32_t *hi, sa2v_vscan_fn scan) {
    const int cc = sa2v_cpk_cache;
    vrent *v = &s_vr[((list >> 1) ^ (uint32_t)kind) % CPK_VR_N];
    const int key = v->epoch == s_epoch && v->list == list && v->cw == cw && v->vb == vb && v->kind == (uint32_t)kind;
    if (cc == 1 && key) { *lo = v->lo; *hi = v->hi; sa2v_cpk_cache_st.vr_hit++; return 1; }
    uint32_t end = list;
    const int ok = scan(g, list, cw, vb, kind, lo, hi, &end);
    if (cc == 2 && key) { if (ok && *lo == v->lo && *hi == v->hi) sa2v_cpk_cache_st.vr_ok++; else sa2v_cpk_cache_st.vr_bad++; return ok; }
    if (ok && cc && end > list) {
#if !defined(__arm__) && !defined(__vita__)
        if (sa2v_cpk_kill_note && v->epoch == s_epoch) sa2v_cpk_kill_note(v->list, v->end - v->list);
#endif
        v->list = list; v->cw = cw; v->vb = vb; v->kind = (uint32_t)kind; v->end = end; v->epoch = s_epoch; v->lo = *lo; v->hi = *hi;
        if (!(sa2v_cpk_idx == 6 && !(++s_ix_ins & 7u))) vx_insert((uint32_t)(v - s_vr), list, end);   /* (6: mutant, every 8th seal gets no nodes) */
        if (sa2v_cpk_cache_mut == 4) v->hi -= 32u;
        seal_mark(list, end); sa2v_cpk_cache_st.vr_sealed++;
#if !defined(__arm__) && !defined(__vita__)
        if (sa2v_cpk_seal_note) sa2v_cpk_seal_note(list, end - list);
#endif
    }
    return ok;
}

/* the in-place writers (sa2v_cpkwrap.c): [lo, hi) may have changed; every live sealed entry overlapping it whose list bytes now differ from
 * its copy dies (an unchanged one stays: the writers rewrite the same values on most frames) */
static void cix_insert(uint32_t slot, uint32_t list, uint32_t len) {
    if (s_ix_epoch != s_epoch) { cix_clear(); s_ix_epoch = s_epoch; }   /* entries of an older epoch never match: the index starts empty */
    if (s_ix_broken && s_ix_n + 4096u > CIX_NODES && sa2v_cpk_idx) {    /* pool full: rebuild from the live entries (stale nodes go) */
        cix_clear(); sa2v_cpk_idx_st[6]++;
        for (uint32_t i = 0; i < s_cn; i++) if (i != slot && s_cache[i].epoch == s_epoch) cix_add1(i, s_cache[i].list, s_cache[i].len);
    }
    if ((sa2v_cpk_idx == 3 || sa2v_cpk_idx == 6) && !(++s_ix_ins & 7u)) return;   /* mutant (6: + the range-cache index mutant) */
    cix_add1(slot, list, len);
}
static inline void wr_check_entry(const uint8_t *g, centry *e, uint32_t lo, uint32_t hi) {
    if (e->epoch != s_epoch || !e->sealed || e->list >= hi || e->list + e->len <= lo) return;
    sa2v_cpk_idx_st[7]++;
    if (sa2v_cpk_cache_mut != 3 && (e->nocopy || !cpk_eq(g + e->list, s_arena + e->a_off, e->len))) {
        if (e->nocopy) wrl_add(e->list);
        e->epoch = 0; sa2v_cpk_cache_st.chk_killed++;
#if !defined(__arm__) && !defined(__vita__)
        if (sa2v_cpk_kill_note) sa2v_cpk_kill_note(e->list, e->len);
#endif
    }
}
/* candidate slots of [lo, hi), ascending and unique; -1 = index not usable for this query */
static int cix_query(uint32_t lo, uint32_t hi, uint16_t *cand) {
    if (s_ix_broken || hi - lo > (64u << CIX_SH)) return -1;
    if (s_ix_epoch != s_epoch) return 0;   /* no entry stored in this epoch yet */
    uint32_t n = 0;
    for (uint32_t i = 0; i < s_ix_nwide; i++) cand[n++] = s_ix_wide[i];
    for (uint32_t k = lo >> CIX_SH; k <= (hi - 1u) >> CIX_SH; k++)
        for (uint32_t nd = s_ix_head[cix_h(k)]; nd; nd = s_ix_next[nd]) { if (n >= CIX_CAND) return -1; cand[n++] = s_ix_slot[nd]; }
    for (uint32_t i = 1; i < n; i++) { const uint16_t v = cand[i]; uint32_t j = i; while (j && cand[j - 1u] > v) { cand[j] = cand[j - 1u]; j--; } cand[j] = v; }
    uint32_t m = 0;
    for (uint32_t i = 0; i < n; i++) if (!m || cand[m - 1u] != cand[i]) cand[m++] = cand[i];
    return (int)m;
}
void sa2v_cpk_wr_check(const uint8_t *g, uint32_t lo, uint32_t hi) {
    if (hi <= s_gran_lo || lo >= s_gran_hi) return;
    sa2v_cpk_cache_st.chk++;
#if !defined(__arm__) && !defined(__vita__)
    static uint64_t tv, tn; const uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if (sa2v_cpk_cache_mut != 3) vr_kill(lo, hi);
    tv += clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0;
    if (!(++tn & 0x3FFFu)) fprintf(stderr, "CPKHT vr_kill ns/call %.1f range %u\n", (double)tv / (double)tn, hi - lo);
#else
    if (sa2v_cpk_cache_mut != 3) vr_kill(lo, hi);   /* (no byte copy: a range entry there is rescanned) */
#endif
    const int ix = sa2v_cpk_idx >= 4 ? sa2v_cpk_idx - 3 : sa2v_cpk_idx;   /* 4 / 5 = 1 / 2 with the insert memo */
    if (ix && s_cache && s_cn && hi > lo) {
        uint16_t cand[CIX_CAND];
        const int n = cix_query(lo, hi, cand);
        sa2v_cpk_idx_st[0]++;
        if (n >= 0 && ix == 1) {
            sa2v_cpk_idx_st[1]++; sa2v_cpk_idx_st[3] += (uint32_t)n;
            for (int i = 0; i < n; i++) wr_check_entry(g, &s_cache[cand[i]], lo, hi);
            return;
        }
        if (n >= 0) {   /* verify: every entry the linear walk is about to act on must be a candidate */
            int bad = 0;
            for (uint32_t i = 0; i < s_cn; i++) {
                const centry *e = &s_cache[i];
                if (e->epoch != s_epoch || !e->sealed || e->list >= hi || e->list + e->len <= lo) continue;
                int f = 0;
                for (int j = 0; j < n; j++) if (cand[j] == i) { f = 1; break; }
                if (!f) bad = 1;
            }
            sa2v_cpk_idx_st[bad ? 5 : 4]++; sa2v_cpk_idx_st[3] += (uint32_t)n;
        }
        sa2v_cpk_idx_st[2]++;
    }
    for (uint32_t i = 0; s_cache && i < s_cn; i++) wr_check_entry(g, &s_cache[i], lo, hi);
}
/* Wave 20: O(log nvtx) UV-only write verification for 0x795D60. Proves every 4-byte write landed on (u,v) of uoff[idx..idx+c-1]
 * using the strictly-increasing >=6 stride invariant; marks uv_dirty=1 without killing or flushing the arena! */
static inline void wr_uv_entry(const uint8_t *g, centry *e, uint32_t base, uint32_t w, int32_t n, int32_t k, uint32_t lo, uint32_t hi) {
    if (e->epoch != s_epoch || !e->sealed || e->list >= hi || e->list + e->len <= lo) return;
    sa2v_cpk_idx_st[7]++;
    if (sa2v_cpk_cache_mut == 3) return;
    if (!e->uv_track) {
        wrl_add(e->list);
        if (e->nocopy || !cpk_eq(g + e->list, s_arena + e->a_off, e->len)) {
            e->epoch = 0; sa2v_cpk_cache_st.chk_killed++;
#if !defined(__arm__) && !defined(__vita__)
            if (sa2v_cpk_kill_note) sa2v_cpk_kill_note(e->list, e->len);
#endif
        }
        return;
    }
    const uint8_t *a = s_arena + e_doff(e);
    const uint16_t *uoff = (const uint16_t *)(const void *)(a + A4(e->nexp * 2u) + A4(e->nvtx * 2u) + e->nvtx * 8u);
    const uint32_t nv = e->nvtx;
    int ok = (nv > 0u);
    uint32_t q = w + 4u;
    for (int32_t i = 0; ok && i < n; i++) {
        const int32_t ga = rd16s(g + q), gc = rd16s(g + q + 2u);
        q += 4u;
        if (gc > 0) {
            const uint32_t glo = base + 4u + 2u * (uint32_t)ga;
            const uint32_t ghi = base + 2u + 2u * (uint32_t)ga + 6u * (uint32_t)gc;
            if (ghi > e->list && glo < e->list + e->len) {
                if (glo < e->list || ghi > e->list + e->len) { ok = 0; break; }
                const uint32_t off0 = glo - e->list;
                uint32_t l = 0u, r = nv;
                while (l < r) {
                    const uint32_t m = (l + r) >> 1;
                    if (uoff[m] < off0) l = m + 1u; else r = m;
                }
                if (l >= nv || uoff[l] != off0 || l + (uint32_t)gc > nv ||
                    uoff[l + (uint32_t)gc - 1u] != off0 + 6u * (uint32_t)(gc - 1)) { ok = 0; break; }
            }
        }
        q += 4u * (uint32_t)gc * (uint32_t)k;
    }
    if (ok) {
        e->uv_dirty = 1u;
        sa2v_cpk_cache_st.uv_marked++;
    } else {
        e->epoch = 0; sa2v_cpk_cache_st.chk_killed++;
#if !defined(__arm__) && !defined(__vita__)
        if (sa2v_cpk_kill_note) sa2v_cpk_kill_note(e->list, e->len);
#endif
    }
}
void sa2v_cpk_wr_uv(const uint8_t *g, uint32_t base, uint32_t w, int32_t n, int32_t k, uint32_t lo, uint32_t hi) {
    if (!sa2v_cpk_uvref) { sa2v_cpk_wr_check(g, lo, hi); return; }
    if (hi <= s_gran_lo || lo >= s_gran_hi) return;
    sa2v_cpk_cache_st.chk++;
    if (sa2v_cpk_cache_mut != 3) vr_kill(lo, hi);
    const int ix = sa2v_cpk_idx >= 4 ? sa2v_cpk_idx - 3 : sa2v_cpk_idx;
    if (ix && s_cache && s_cn && hi > lo) {
        uint16_t cand[CIX_CAND];
        const int nc = cix_query(lo, hi, cand);
        sa2v_cpk_idx_st[0]++;
        if (nc >= 0 && ix == 1) {
            sa2v_cpk_idx_st[1]++; sa2v_cpk_idx_st[3] += (uint32_t)nc;
            for (int i = 0; i < nc; i++) wr_uv_entry(g, &s_cache[cand[i]], base, w, n, k, lo, hi);
            return;
        }
        sa2v_cpk_idx_st[2]++;
    }
    for (uint32_t i = 0; s_cache && i < s_cn; i++) wr_uv_entry(g, &s_cache[i], base, w, n, k, lo, hi);
}
void sa2v_cpk_idx_dump(void (*sink)(const char *)) {
    char line[240];
    const uint32_t *c = sa2v_cpk_idx_st;
    if (!c[0]) return;
    snprintf(line, sizeof line, "CPKIDX key %d: writer-check queries %u by index %u by linear walk %u | candidates %u entries in range %u | verify ok %u bad %u | rebuilds %u nodes %u wide %u",
             sa2v_cpk_idx, c[0], c[1], c[2], c[3], c[7], c[4], c[5], c[6], s_ix_n, s_ix_nwide);
    sink(line);
}
/* the byte extent of a polygon chunk stream as the interpreter 0x42CAD0 walks it (types < 8: the word; 8..0Fh: + 1 word; 10h and up: + the size
 * word + 2 * size), up to the end chunk FFh or a cache-list end (4); at most `cap` bytes */
uint32_t sa2v_cpk_poly_extent(const uint8_t *g, uint32_t p, uint32_t cap) {
    const uint32_t p0 = p;
    while (p - p0 < cap) {
        const uint32_t t = g[p] ;
        if (t == 0xFFu) return p + 2u - p0;
        p += 2u;
        if (t == 4u) return p - p0;
        if (t < 8u) continue;
        if (t < 0x10u) { p += 2u; continue; }
        uint16_t sz; memcpy(&sz, g + p, 2);
        p += 2u + 2u * sz;
    }
    return cap;
}

/* ---------------------------------------------------------------------------------------------- cpk_cache: switch + line */
/* main thread, between frames (run.cfg at boot, ab_live at a frame boundary). The CALLER installs the reports for v != 0 and removes them for 0:
 * sa2v_heap_cpk_hook (crt/sa2v_heap.c) and sa2v_files_cpk_hook (files/sa2v_files.c) = sa2v_cpk_wr_range (main.c; tools/cpkcache/census.c).
 * Entering 1 / 2 from 0: entries made under 0 are compared as before, and sealed once a compare proves them; leaving to 0: the guard runs on every use. */
void sa2v_cpk_cache_set(int v) {
    sa2v_cpk_cache = v;
    if (!v) for (uint32_t i = 0; s_cache && i < s_cn; i++) s_cache[i].sealed = 0;   /* a later 1 must not trust entries sealed before reports stopped */
}
void sa2v_cpk_cache_dump(void (*sink)(const char *)) {
    char line[400];
    const sa2v_cpk_cache_stats *c = &sa2v_cpk_cache_st;
    snprintf(line, sizeof line, "CPKCACHE key %d mut %d: sealed %u sealed hits %u | guard fails %u evictions %u | writer checks %u killed %u uv_m %u uv_r %u | range cache sealed %u hits %u killed %u verify ok %u bad %u | reports near %u granule %u killed %u scene drops %u | verify ok %u bad %u stale %u | cache hit %u miss %u flush %u",
             sa2v_cpk_cache, sa2v_cpk_cache_mut, c->sealed, c->sealed_hit, c->guard_fail, c->evict, c->chk, c->chk_killed, c->uv_marked, c->uv_refreshed, c->vr_sealed, c->vr_hit, c->vr_killed, c->vr_ok, c->vr_bad, c->wr_near, c->wr_gran, c->killed, c->scene_drops, c->verify_ok, c->verify_bad, c->verify_stale,
             sa2v_cpk_stats_g.cache_hit, sa2v_cpk_stats_g.cache_miss, sa2v_cpk_stats_g.cache_flush);
    if (sink) sink(line);
#if !defined(__arm__) && !defined(__vita__)
    else fprintf(stderr, "%s\n", line);
#endif
}
