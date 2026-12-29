/* sa2v_chaosmerge.h: strip merging for the Chao strip drawers (chao-dwalk, run.cfg chao_smerge=). Pure functions (host difftest: tools/difftest/chao_smerge).
 * A drawer call walks a list of triangle strips that share every device state except the cull mode (key 1 = normal, 2 = reversed winding, 0 = no cull;
 * D3D cull values NONE / CW / CCW = 1 / 2 / 3 through the guest tables 0x174BBD8 / 0x174C0A8: keys 1 and 2 are opposite modes).
 * Merging joins strips into ONE triangle strip with degenerate bridges, as particle_merge does (docs/PMERGE.md): the last vertex repeated, then the next
 * strip's first vertex once more, so every bridge triangle repeats a vertex (zero area) and every original triangle keeps its vertices and its order.
 * The parity of a triangle's index in a strip decides which two of its vertices swap in the drawn order, so a strip placed at an odd index draws every
 * triangle with the opposite winding: a strip whose cull key differs from the group's is placed at the opposite parity and then passes the group's (opposite)
 * cull mode exactly where it passed its own. The group's cull mode is the LAST strip's, so the device state after the call is the original's.
 * mode 1 = one group for the whole list (S2, needs the parity flip), mode 3 = maximal runs of equal key (S1, no flips: pure particle_merge bridges). */
#ifndef SA2V_CHAOSMERGE_H
#define SA2V_CHAOSMERGE_H
#include <stdint.h>
#include <string.h>
typedef struct { uint32_t n; uint32_t key; } sm_strip;
typedef struct { uint32_t first, count, gkey; } sm_group;

static inline uint32_t sm_plan(const sm_strip *st, uint32_t cnt, int mode, sm_group *out, uint32_t cap) {
    uint32_t ng = 0;
    if (!cnt) return 0;
    if (mode == 1) { if (cap < 1u) return 0; out[0].first = 0; out[0].count = cnt; out[0].gkey = st[cnt - 1u].key; return 1u; }
    for (uint32_t i = 0; i < cnt;) {
        uint32_t j = i + 1u; while (j < cnt && st[j].key == st[i].key) j++;
        if (ng >= cap) return 0;
        out[ng].first = i; out[ng].count = j - i; out[ng].gkey = st[i].key; ng++; i = j;
    }
    return ng;
}
/* vertices (copies) put between a strip ending at stream length L and the next strip so that the next strip's first vertex lands on an index of parity pw */
#ifdef SM_MUT_BRIDGE
#define SM_BRIDGE(L, pw) (2u)
#else
#define SM_BRIDGE(L, pw) (((((L) + 2u) & 1u) == (pw)) ? 2u : 3u)
#endif
typedef void (*sm_wr)(void *ctx, uint32_t strip, uint8_t *dst);
/* builds one group's vertex stream at dst (stride bytes per vertex; wr writes strip i's n vertices at its argument); returns the vertex count */
static inline uint32_t sm_build(const sm_strip *st, const sm_group *gp, uint32_t stride, uint8_t *dst, sm_wr wr, void *ctx) {
    uint32_t L = 0;
    for (uint32_t k = 0; k < gp->count; k++) {
        const uint32_t i = gp->first + k;
#ifdef SM_MUT_NOFLIP
        const uint32_t pw = 0;
#else
        const uint32_t pw = st[i].key != gp->gkey ? 1u : 0u;
#endif
        if (k == 0) {
            if (pw) { wr(ctx, i, dst + stride); memcpy(dst, dst + stride, stride); L = 1u + st[i].n; }
            else { wr(ctx, i, dst); L = st[i].n; }
        } else {
            const uint32_t br = SM_BRIDGE(L, pw);
            wr(ctx, i, dst + (size_t)(L + br) * stride);
            const uint8_t *last = dst + (size_t)(L - 1u) * stride;
            for (uint32_t c = 0; c + 1u < br; c++) memcpy(dst + (size_t)(L + c) * stride, last, stride);
            memcpy(dst + (size_t)(L + br - 1u) * stride, dst + (size_t)(L + br) * stride, stride);
            L += br + st[i].n;
        }
    }
    return L;
}
/* neon16: exact merged vertex count + write-combining-safe forward-only builder (zero reads from uncached GPU UP ring dst) */
static inline uint32_t sm_count(const sm_strip *st, const sm_group *gp) {
    uint32_t L = 0;
    for (uint32_t k = 0; k < gp->count; k++) {
        const uint32_t i = gp->first + k;
#ifdef SM_MUT_NOFLIP
        const uint32_t pw = 0;
#else
        const uint32_t pw = st[i].key != gp->gkey ? 1u : 0u;
#endif
        if (k == 0) L = (pw ? 1u : 0u) + st[i].n;
        else L += SM_BRIDGE(L, pw) + st[i].n;
    }
    return L;
}
#if defined(__ARM_NEON)
#include <arm_neon.h>
static inline __attribute__((always_inline)) void sm_vcopy(uint8_t *dst, const uint8_t *src, uint32_t stride) {
    if (stride == 32u) {
        vst1q_u32((uint32_t *)dst, vld1q_u32((const uint32_t *)src));
        vst1q_u32((uint32_t *)(dst + 16), vld1q_u32((const uint32_t *)(src + 16)));
    } else if (stride == 24u) {
        vst1q_u32((uint32_t *)dst, vld1q_u32((const uint32_t *)src));
        vst1_u32((uint32_t *)(dst + 16), vld1_u32((const uint32_t *)(src + 16)));
    } else {
        memcpy(dst, src, stride);
    }
}
#else
static inline __attribute__((always_inline)) void sm_vcopy(uint8_t *dst, const uint8_t *src, uint32_t stride) { memcpy(dst, src, stride); }
#endif
typedef void (*sm_wr1)(void *ctx, uint32_t strip, uint32_t vi, uint8_t *dst);
static inline uint32_t sm_build_wc(const sm_strip *st, const sm_group *gp, uint32_t stride, uint8_t *dst, sm_wr wr, sm_wr1 wr1, void *ctx) {
    uint8_t prev[36] __attribute__((aligned(16)));
    uint32_t L = 0;
    for (uint32_t k = 0; k < gp->count; k++) {
        const uint32_t i = gp->first + k;
#ifdef SM_MUT_NOFLIP
        const uint32_t pw = 0;
#else
        const uint32_t pw = st[i].key != gp->gkey ? 1u : 0u;
#endif
        if (k == 0) {
            if (pw) {
                wr1(ctx, i, 0u, dst);
                wr(ctx, i, dst + stride);
                L = 1u + st[i].n;
            } else {
                wr(ctx, i, dst);
                L = st[i].n;
            }
        } else {
            const uint32_t br = SM_BRIDGE(L, pw);
            uint8_t *p = dst + (size_t)L * stride;
            for (uint32_t c = 0; c + 1u < br; c++, p += stride) sm_vcopy(p, prev, stride);
            wr1(ctx, i, 0u, p);
            wr(ctx, i, p + stride);
            L += br + st[i].n;
        }
        if (k + 1u < gp->count) wr1(ctx, i, st[i].n - 1u, prev);
    }
    return L;
}
/* the triangles a strip draws that survive its cull mode, in a canonical vertex order: drawn order (odd triangles swap the first two vertices), reversed
 * when the mode is CCW (3), so strips with opposite modes and opposite winding give the same triple. Zero-area triangles (a repeated vertex) are skipped. */
typedef void (*sm_tri)(void *ctx, const uint8_t *a, const uint8_t *b, const uint8_t *c);
static inline void sm_expand(const uint8_t *vb, uint32_t nv, uint32_t stride, uint32_t dcull, int strict, sm_tri cb, void *ctx) {
    for (uint32_t t = 0; t + 2u < nv; t++) {
        const uint8_t *p0 = vb + (size_t)t * stride, *p1 = p0 + stride, *p2 = p1 + stride;
        const uint8_t *a = (t & 1u) ? p1 : p0, *b = (t & 1u) ? p0 : p1, *c = p2;
        if (!memcmp(a, b, stride) || !memcmp(b, c, stride) || !memcmp(a, c, stride)) continue;
        const uint8_t *x = a, *y = b, *z = c;
        if (dcull == 3u) { x = c; y = b; z = a; }
        /* strict: the vertex order the GPU sees. Loose (S2 flips): only the triangle and its surviving orientation; a flipped strip reaches the GPU as the mirror
         * order (b, a, c) under the opposite cull mode, which is the same triangle rotated, NOT the same vertex order (the pixel test decides whether that matters). */
        if (!strict) { const uint8_t *m = x; if (memcmp(y, m, stride) < 0) m = y; if (memcmp(z, m, stride) < 0) m = z;
            if (m == y) { y = z; z = x; x = m; } else if (m == z) { z = y; y = x; x = m; } }
        cb(ctx, x, y, z);
    }
}
#endif
