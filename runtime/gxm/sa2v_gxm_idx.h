/* sa2v_gxm_idx.h: idx_draw, vertex reuse for non-indexed vertex-buffer draws (branch gpu-indexed, 2026-12-04; run.cfg idx_draw=0|1,
 * default 0; live A/B key idx_draw). Portable C (no GXM): the backend (sa2v_gfx_gxm.c) owns the memory, runtime/tests/test_gxm_idx.c
 * replays recorded D3D9 streams through the same code.
 *
 * What it does. A non-indexed DrawPrimitive from a vertex buffer is drawn by GXM over the sequential index list 0..n-1, so every vertex is
 * shaded once even when the buffer repeats a vertex byte for byte (the converted GC display lists and the baked land repeat ~30 % of
 * their vertices: City Escape host stream, tools/gpu/idx_dup.py). idx_draw gives such a draw an index list in which every vertex points to
 * the FIRST vertex of the draw with the same bytes: out[i] = min{ j : bytes(v[j]) == bytes(v[i]) }. Same primitive type, same count, same
 * vertex stream pointer; the GPU's vertex reuse then shades each distinct vertex once per batch instead of once per occurrence.
 *
 * Why it is exact. Corner i of every triangle reads the vertex at out[i], whose stride bytes equal those at i (all attributes, padding
 * included, so whatever the layout reads is the same). A vertex program is a pure function of its attributes and the draw's constants
 * (no vertex id in SM3; the zero stream is the same for every index), so each corner gets bit-identical outputs, the triangles are the same
 * in the same order (strip / fan winding follows the index ORDER, which is unchanged), and the rasteriser sees identical input.
 *
 * The cache. Index lists are built once per (buffer generation, byte offset, stride, count) and kept: the vertex buffers this targets are
 * static (converted display lists, baked land). A buffer's generation `igen` is a process-wide serial taken at create and at every update
 * that could change bytes a built list depends on: any ordinary update; a NOOVERWRITE append (land_bake pool VB) only when it starts below
 * the highest byte a built list covers (`ihi`). Entries of older generations are never matched again (the serial is unique) and go at the
 * next flush. A buffer updated more than SA2V_IDX_DYN_UPDATES times is "dynamic" and never indexed (no per-frame rebuilds). Builds are
 * budgeted per frame (vertices); over the budget a draw stays sequential this frame. Arena chunks are retired through the backend's
 * deferred free (the GPU may still read them); a flush (table half full or arena cap) retires all of them and starts again. */
#ifndef SA2V_GXM_IDX_H
#define SA2V_GXM_IDX_H
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#define SA2V_IDX_MINV        6u        /* smaller draws stay sequential */
#define SA2V_IDX_MAXV        8192u     /* larger draws stay sequential (scratch bound) */
#define SA2V_IDX_MAXSTRIDE   128u
#define SA2V_IDX_TAB         16384u    /* cache entries (power of two); flush at half */
#define SA2V_IDX_CHUNK       (256u << 10)
#define SA2V_IDX_MAXCH       8u        /* arena cap: 2 MB of 16-bit indices */
#define SA2V_IDX_DYN_UPDATES 3u

typedef struct { uint32_t igen, off, sc, nu; const uint16_t *ix; } sa2v_idx_ent;   /* igen 0 = empty; ix NULL = no gain (sequential) */
typedef struct {
    uint32_t lookups, hits, builds, built_verts, nogain, budget_skip, flushes, alloc_fail, verts, verts_uniq;
} sa2v_idx_stats;
typedef struct {
    sa2v_idx_ent *tab; uint32_t used;
    uint8_t *ch[SA2V_IDX_MAXCH]; uint32_t nch, ch_used;                /* arena: chunks of SA2V_IDX_CHUNK bytes, bump allocation in the last */
    void *(*alloc)(void *u, uint32_t bytes);                         /* GPU-readable memory, NULL = none */
    void (*retire)(void *u, void *p, uint32_t bytes);                /* free once the GPU is done with it */
    void *u;
    uint32_t *ht; uint8_t *vcopy; uint16_t *tmp;                     /* build scratch */
    uint32_t budget;                                                 /* vertices that may still be built this frame */
    int broken;
    sa2v_idx_stats st;
} sa2v_idx_cache;

/* out[i] = first j <= i whose stride bytes equal vertex i's; returns the number of distinct vertices. stride % 4 == 0, n <= SA2V_IDX_MAXV,
 * ht has 2 * SA2V_IDX_MAXV words (open addressing, stores j + 1). */
static inline uint32_t sa2v_idx_dedup(const uint8_t *v, uint32_t stride, uint32_t n, uint16_t *out, uint32_t *ht) {
    uint32_t hs = 16u; while (hs < 2u * n) hs <<= 1;
    const uint32_t mask = hs - 1u, nw = stride / 4u;
    memset(ht, 0, hs * sizeof *ht);
    uint32_t nu = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *p = v + (size_t)i * stride;
        uint32_t h = 2166136261u;
        for (uint32_t w = 0; w < nw; w++) { uint32_t x; memcpy(&x, p + 4u * w, 4); h = (h ^ x) * 16777619u; h ^= h >> 15; }
        uint32_t k = h & mask;
        for (;;) {
            const uint32_t e = ht[k];
            if (!e) { ht[k] = i + 1u; out[i] = (uint16_t)i; nu++; break; }
            if (!memcmp(v + (size_t)(e - 1u) * stride, p, stride)) { out[i] = (uint16_t)(e - 1u); break; }
            k = (k + 1u) & mask;
        }
    }
    return nu;
}

/* Per vertex buffer (kept in the backend's resource): generation, highest byte a built list of this generation covers, update count. */
typedef struct { uint32_t igen, ihi, nupd; } sa2v_idx_buf;
extern uint32_t sa2v_idx_serial;                                     /* process-wide generation serial (defined once by the user of this header) */
static inline void sa2v_idx_buf_create(sa2v_idx_buf *b) { if (!++sa2v_idx_serial) ++sa2v_idx_serial; b->igen = sa2v_idx_serial; b->ihi = 0; b->nupd = 0; }
/* an update of bytes from x on; append = the backend's NOOVERWRITE append into the untouched tail (u->y == 1) */
static inline void sa2v_idx_buf_update(sa2v_idx_buf *b, uint32_t x, int append) {
    if (append && x >= b->ihi) return;                               /* no built list of this generation reads those bytes */
    const uint32_t nupd = b->nupd + (b->ihi && b->nupd < 0xFFFFu);   /* counted only once lists were built: the initial fill is free */
    sa2v_idx_buf_create(b);
    b->nupd = nupd;
}
static inline void sa2v_idx_flush(sa2v_idx_cache *c) {
    for (uint32_t i = 0; i < c->nch; i++) if (c->retire) c->retire(c->u, c->ch[i], SA2V_IDX_CHUNK);
    c->nch = 0; c->ch_used = 0;
    if (c->tab) memset(c->tab, 0, SA2V_IDX_TAB * sizeof *c->tab);
    c->used = 0;
    c->st.flushes++;
}
static inline void sa2v_idx_free(sa2v_idx_cache *c) {   /* host tests / shutdown: retire the arena, free the CPU side */
    sa2v_idx_flush(c);
    free(c->tab); free(c->ht); free(c->vcopy); free(c->tmp);
    c->tab = NULL; c->ht = NULL; c->vcopy = NULL; c->tmp = NULL;
}
static inline int sa2v_idx_init(sa2v_idx_cache *c) {
    if (c->tab) return 0;
    if (c->broken) return -1;
    c->tab = (sa2v_idx_ent *)calloc(SA2V_IDX_TAB, sizeof *c->tab);
    c->ht = (uint32_t *)malloc(2u * SA2V_IDX_MAXV * sizeof *c->ht);
    c->vcopy = (uint8_t *)malloc((size_t)SA2V_IDX_MAXV * SA2V_IDX_MAXSTRIDE);
    c->tmp = (uint16_t *)malloc(SA2V_IDX_MAXV * sizeof *c->tmp);
    if (!c->tab || !c->ht || !c->vcopy || !c->tmp) {
        free(c->tab); free(c->ht); free(c->vcopy); free(c->tmp);
        c->tab = NULL; c->ht = NULL; c->vcopy = NULL; c->tmp = NULL; c->broken = 1;
        return -1;
    }
    return 0;
}
static inline uint32_t sa2v_idx_slot(uint32_t igen, uint32_t off, uint32_t sc) {
    uint32_t h = igen * 0x9E3779B1u ^ off * 0x85EBCA77u ^ sc * 0xC2B2AE3Du;
    h ^= h >> 16;
    return h & (SA2V_IDX_TAB - 1u);
}
static inline uint16_t *sa2v_idx_arena(sa2v_idx_cache *c, uint32_t bytes) {
    bytes = (bytes + 15u) & ~15u;
    if (bytes > SA2V_IDX_CHUNK) return NULL;
    if (!c->nch || c->ch_used + bytes > SA2V_IDX_CHUNK) {
        if (c->nch == SA2V_IDX_MAXCH) return NULL;                   /* the caller flushes */
        uint8_t *p = c->alloc ? (uint8_t *)c->alloc(c->u, SA2V_IDX_CHUNK) : NULL;
        if (!p) { c->st.alloc_fail++; return NULL; }
        c->ch[c->nch++] = p; c->ch_used = 0;
    }
    uint16_t *r = (uint16_t *)(void *)(c->ch[c->nch - 1u] + c->ch_used);
    c->ch_used += bytes;
    return r;
}

/* The index list for a non-indexed draw of n vertices of `stride` bytes at byte `off` of a buffer of generation igen (vsrc = its bytes),
 * or NULL = draw it sequentially. *built_hi (if not NULL) receives off + n * stride when a list was built (the caller keeps the buffer's ihi). */
static inline const uint16_t *sa2v_idx_get(sa2v_idx_cache *c, uint32_t igen, uint32_t off, uint32_t stride, uint32_t n, const uint8_t *vsrc,
                                           uint32_t *built_hi) {
    if (!igen || n < SA2V_IDX_MINV || n > SA2V_IDX_MAXV || stride < 4u || stride > SA2V_IDX_MAXSTRIDE || (stride & 3u)) return NULL;
    if (sa2v_idx_init(c)) return NULL;
    c->st.lookups++;
    const uint32_t sc = stride << 16 | n;
    uint32_t k = sa2v_idx_slot(igen, off, sc);
    for (;;) {
        sa2v_idx_ent *e = &c->tab[k];
        if (!e->igen) break;
        if (e->igen == igen && e->off == off && e->sc == sc) {
            c->st.hits++;
            if (e->ix) { c->st.verts += n; c->st.verts_uniq += e->nu; }
            return e->ix;
        }
        k = (k + 1u) & (SA2V_IDX_TAB - 1u);
    }
    if (c->budget < n) { c->st.budget_skip++; return NULL; }
    c->budget -= n;
    if (c->used + 1u >= SA2V_IDX_TAB / 2u) { sa2v_idx_flush(c); k = sa2v_idx_slot(igen, off, sc); }   /* table half full (dead generations) */
    memcpy(c->vcopy, vsrc, (size_t)n * stride);                     /* one bulk read (the buffer may be uncached GPU memory) */
    const uint32_t nu = sa2v_idx_dedup(c->vcopy, stride, n, c->tmp, c->ht);
    c->st.builds++; c->st.built_verts += n;
    uint16_t *ix = NULL;
    if (nu + 2u <= n) {
        ix = sa2v_idx_arena(c, n * 2u);
        if (!ix && c->nch == SA2V_IDX_MAXCH) { sa2v_idx_flush(c); k = sa2v_idx_slot(igen, off, sc); ix = sa2v_idx_arena(c, n * 2u); }   /* arena cap */
        if (!ix) return NULL;                                        /* no memory: sequential, not remembered (retried next time) */
        memcpy(ix, c->tmp, n * 2u);
    } else c->st.nogain++;
    sa2v_idx_ent *e = &c->tab[k];
    e->igen = igen; e->off = off; e->sc = sc; e->nu = nu; e->ix = ix;
    c->used++;
    if (built_hi) *built_hi = off + n * stride;
    if (ix) { c->st.verts += n; c->st.verts_uniq += nu; }
    return ix;
}
/* sa2v_idx_get for a buffer: dynamic buffers (rewritten after lists were built, SA2V_IDX_DYN_UPDATES times) stay sequential */
static inline const uint16_t *sa2v_idx_get_buf(sa2v_idx_cache *c, sa2v_idx_buf *b, uint32_t off, uint32_t stride, uint32_t n, const uint8_t *vsrc) {
    if (b->nupd >= SA2V_IDX_DYN_UPDATES) return NULL;
    uint32_t hi = 0;
    const uint16_t *ix = sa2v_idx_get(c, b->igen, off, stride, n, vsrc, &hi);
    if (hi > b->ihi) b->ihi = hi;
    return ix;
}
#endif
