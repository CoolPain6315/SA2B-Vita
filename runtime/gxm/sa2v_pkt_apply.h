/* sa2v_pkt_apply.h: the backend side of a Stage 2a packet draw (sa2v_gfx_backend.draw_packet, runtime/native/sa2v_packet.h),
 * shared by the GXM submission thread (sa2v_gfx_thread.c), the GXM backend (sa2v_gfx_gxm.c) and the host tests
 * (tests/test_gfx_thread.c), so the code the Vita runs is the code the host tests exercise. H-B, 2026-10-28.
 *
 * Delta lanes: r->ndelta_vs + r->ndelta_ps runs, VS runs first, each { uint16_t reg, count; float v[count][4]; } (4 + 16 *
 * count bytes, 4-byte aligned, count >= 1, reg + count <= 256, no register twice in the VS runs or twice in the PS runs).
 * Every helper here is bounds-safe: a malformed run stops the walk (sa2v_pkt_delta_check says whether the whole blob is
 * well formed, overlaps included).
 * Header only (static inline): no link dependency for builds that do not link the submission thread (poc/runtime-smoke). */
#ifndef SA2V_PKT_APPLY_H
#define SA2V_PKT_APPLY_H
#include "sa2v_d3d9.h"
#include <string.h>

/* bytes of one run of `count` registers */
static inline uint32_t sa2v_pkt_run_bytes(uint32_t count) { return 4u + 16u * count; }

/* producer helper: appends one run at `out`; returns the bytes written (0 = invalid run, nothing written) */
static inline uint32_t sa2v_pkt_delta_put(void *out, uint32_t reg, uint32_t count, const float (*v)[4]) {
    if (!count || reg >= 256u || count > 256u - reg) return 0;
    const uint16_t h[2] = { (uint16_t)reg, (uint16_t)count };
    memcpy(out, h, 4); memcpy((uint8_t *)out + 4, v, 16u * count);
    return sa2v_pkt_run_bytes(count);
}

/* walks the runs; calls nothing; returns the bytes the well-formed prefix covers and sets *ok (1 = the whole blob) */
static inline uint32_t sa2v_pkt__walk(const sa2v_pkt_record *r, const void *delta, uint32_t bytes, int *ok,
                                     sa2v_gfx_state *apply, uint32_t *vm, uint32_t *pm, const sa2v_gfx_state *cmp, int *same) {
    const uint8_t *p = (const uint8_t *)delta;
    const uint32_t nvs = r->ndelta_vs, n = nvs + r->ndelta_ps;
    uint32_t off = 0;
    *ok = 0;
    if (n && !p) return 0;
    for (uint32_t i = 0; i < n; i++) {
        if (bytes - off < 4u) return off;
        uint16_t h[2]; memcpy(h, p + off, 4);
        const uint32_t reg = h[0], cnt = h[1], rb = sa2v_pkt_run_bytes(cnt);
        if (!cnt || reg + cnt > 256u || bytes - off < rb) return off;
        const int ps = i >= nvs;
        if (apply) memcpy(ps ? apply->psf[reg] : apply->vsf[reg], p + off + 4, 16u * cnt);
        if (cmp && *same && memcmp(ps ? cmp->psf[reg] : cmp->vsf[reg], p + off + 4, 16u * cnt)) *same = 0;
        uint32_t *m = ps ? pm : vm;
        if (m) for (uint32_t k = reg; k < reg + cnt; k++) m[k >> 5] |= 1u << (k & 31u);
        off += rb;
    }
    *ok = off == bytes;
    return off;
}

/* 0 = well formed (exactly `bytes` long, no register named twice per shader kind), -1 = not */
static inline int sa2v_pkt_delta_check(const sa2v_pkt_record *r, const void *delta, uint32_t bytes) {
    int ok; sa2v_pkt__walk(r, delta, bytes, &ok, NULL, NULL, NULL, NULL, NULL);
    if (!ok) return -1;
    const uint8_t *p = (const uint8_t *)delta;
    uint32_t m[2][8] = {{0}}, off = 0;
    for (uint32_t i = 0; i < (uint32_t)r->ndelta_vs + r->ndelta_ps; i++) {
        uint16_t h[2]; memcpy(h, p + off, 4);
        uint32_t *w = m[i >= r->ndelta_vs];
        for (uint32_t k = h[0]; k < (uint32_t)h[0] + h[1]; k++) { if (w[k >> 5] & (1u << (k & 31u))) return -1; w[k >> 5] |= 1u << (k & 31u); }
        off += sa2v_pkt_run_bytes(h[1]);
    }
    return 0;
}

/* OR the registers the runs name into vm / pm (8 words each = 256 registers) */
static inline void sa2v_pkt_delta_masks(const sa2v_pkt_record *r, const void *delta, uint32_t bytes, uint32_t *vm, uint32_t *pm) {
    int ok; sa2v_pkt__walk(r, delta, bytes, &ok, NULL, vm, pm, NULL, NULL);
}

/* Write what the record names into a state copy (the submission thread's worker copy, a verify mirror): shaders, declaration,
 * stream 0 (vb, offset, stride; freq untouched), the texture of each named stage and the delta register values. No dirty bit
 * is touched: the dirty masks stay exactly as the front end passed them. */
static inline void sa2v_pkt_apply_state(sa2v_gfx_state *s, const sa2v_pkt_record *r, const void *delta, uint32_t bytes) {
    s->vs = r->vs_id; s->ps = r->ps_id; s->decl = r->decl_id;
    s->stream[0].vb = r->vb_id; s->stream[0].offset = r->vb_offset; s->stream[0].stride = r->vb_stride;
    const uint32_t nt = r->ntex < SA2V_PKT_TEX ? r->ntex : SA2V_PKT_TEX;
    for (uint32_t i = 0; i < nt; i++) if (r->tex[i].stage < SA2V_GFX_SAMPLERS) s->tex[r->tex[i].stage] = r->tex[i].tex_id;
    int ok; sa2v_pkt__walk(r, delta, bytes, &ok, s, NULL, NULL, NULL, NULL);
}

/* C1 check for the fields the record names: 1 = `s` already holds every one of them (ids, stream 0, stage textures, delta
 * register values), 0 = the front end's state and the packet disagree */
static inline int sa2v_pkt_state_matches(const sa2v_gfx_state *s, const sa2v_pkt_record *r, const void *delta, uint32_t bytes) {
    if (s->vs != r->vs_id || s->ps != r->ps_id || s->decl != r->decl_id || s->stream[0].vb != r->vb_id ||
        s->stream[0].offset != r->vb_offset || s->stream[0].stride != r->vb_stride) return 0;
    const uint32_t nt = r->ntex < SA2V_PKT_TEX ? r->ntex : SA2V_PKT_TEX;
    for (uint32_t i = 0; i < nt; i++) if (r->tex[i].stage < SA2V_GFX_SAMPLERS && s->tex[r->tex[i].stage] != r->tex[i].tex_id) return 0;
    int ok, same = 1; sa2v_pkt__walk(r, delta, bytes, &ok, NULL, NULL, NULL, s, &same);
    return same;
}

/* The pipeline-cache key of a packet draw in the GXM backend: every state word its phases 1-3 (shaders, fixed render state,
 * target, layout, vertex / fragment program) read, plus the packet's own pipe_key. Shader VARIANT selection (constant lanes)
 * is not in it: the backend re-checks the selector lanes on every use. Textures are checked per live sampler. */
#define SA2V_PKT_PIPE_KEYW 24u
static inline void sa2v_pkt_pipe_key(const sa2v_gfx_state *s, const sa2v_pkt_record *r, int with_prim, uint32_t *k) {
    static const uint16_t rs_read[15] = { 7, 8, 14, 15, 19, 20, 22, 23, 24, 25, 27, 52, 168, 171, 206 };  /* ZENABLE FILLMODE ZWRITE
                       ALPHATEST SRCBLEND DESTBLEND CULL ZFUNC ALPHAREF ALPHAFUNC ALPHABLEND STENCIL COLORWRITE BLENDOP SEPALPHA */
    k[0] = s->vs; k[1] = s->ps; k[2] = s->decl; k[3] = s->decl ? 0u : s->fvf; k[4] = s->stream[0].stride;
    k[5] = with_prim ? r->prim : 0u; k[6] = s->rt[0]; k[7] = s->ds != 0; k[8] = r->pipe_key;
    for (int i = 0; i < 15; i++) k[9 + i] = s->rs[rs_read[i]];
}

#endif
