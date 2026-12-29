/* D2 instance items (docs/NATIVE_S2.md s.15): the hand-off protocol on the real submission thread.
 * One random stream (state writes incl. the 12 dl_obj matrix registers, deferred matrix uploads, replay strip draws, stock draws, clears, presents) is issued
 * twice through sa2v_gfx_thread: REF = every replay strip inline (flush the pending upload into the state, bind, draw, unbind: nce_draw_static), D2 = the
 * strip as an item (the rules of d2_draw in sa2v_d3d9.c: delta without the 12 registers, upload stays pending, the 12 marked dirty afterwards).
 * Checked at the inner backend: (1) the digest of every draw's descriptor + state VALUES is identical; (2) the dirty masks of an ITEM draw are a superset of the reference's only in the 12
 * matrix registers (reported, not required equal: the worker marks all 12, the flush marks the changed ones); (3) soundness in both arms: a value that differs from the previous draw's has its dirty bit set; (4) d2=2 style verify items: all equal.
 * Mutants (argv[2]): 1 worker skips PS c100-103, 2 worker does not bind indices, 3 producer does not mark the 12 registers, 6 producer leaves stream 0
 * clean, 7 wrong descriptor in a verify item, 9 the item's delta keeps the lagging registers AND the item carries no matrix when one was sent before.
 * Build: tests/build_gfx_inst.sh [tsan]. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_gfx_thread.h"

static uint64_t rs_; static uint32_t rnd(void) { rs_ ^= rs_ << 13; rs_ ^= rs_ >> 7; rs_ ^= rs_ << 17; return (uint32_t)(rs_ >> 16); }
static uint64_t fnv(uint64_t h, const void *p, size_t n) { const uint8_t *b = p; for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ull; return h; }

/* ---- inner backend: digests + soundness */
static uint32_t dbg_at;
typedef struct { uint64_t val, itemmask; uint32_t draws, items, unsound, cats; sa2v_gfx_state prev; int have; } inner_t;
static uint64_t st_vals(uint64_t h, const sa2v_gfx_state *s) {
    h = fnv(h, s->rs, sizeof s->rs); h = fnv(h, s->ss, sizeof s->ss); h = fnv(h, s->tex, sizeof s->tex); h = fnv(h, s->stream, sizeof s->stream);
    h = fnv(h, &s->indices, 20); h = fnv(h, s->vsf, sizeof s->vsf); h = fnv(h, s->psf, sizeof s->psf);
    return h;
}
static void i_sound(inner_t *I, const sa2v_gfx_state *s) {
    const sa2v_gfx_state *p = &I->prev; uint32_t bad = 0;
    if (I->have) {
        for (unsigned i = 0; i < SA2V_GFX_RS; i++) if (s->rs[i] != p->rs[i] && !((s->dirty & SA2V_DIRTY_RS) && (s->rs_dirty[i >> 5] >> (i & 31) & 1u))) bad |= 1;
        for (unsigned i = 0; i < SA2V_GFX_STREAMS; i++) if (memcmp(&s->stream[i], &p->stream[i], sizeof s->stream[i]) && !((s->dirty & SA2V_DIRTY_STREAMS) && (s->stream_dirty >> i & 1u))) bad |= 8;
        if (s->indices != p->indices && !(s->dirty & SA2V_DIRTY_INDICES)) bad |= 16;
        for (unsigned i = 0; i < SA2V_GFX_VS_F; i++) if (memcmp(s->vsf[i], p->vsf[i], 16) && !((s->dirty & SA2V_DIRTY_VSF) && (s->vsf_dirty[i >> 5] >> (i & 31) & 1u))) bad |= 64;
        for (unsigned i = 0; i < SA2V_GFX_PS_F; i++) if (memcmp(s->psf[i], p->psf[i], 16) && !((s->dirty & SA2V_DIRTY_PSF) && (s->psf_dirty[i >> 5] >> (i & 31) & 1u))) bad |= 128;
    }
    if (bad && getenv("TGI_DBG") && I->unsound < 3) { for (unsigned i = 0; i < SA2V_GFX_VS_F; i++) if (memcmp(s->vsf[i], p->vsf[i], 16)) fprintf(stderr, "unsound: draw %u vs c%u dirty %d cat %x prev %08x now %08x\n", I->draws, i, (int)(s->vsf_dirty[i >> 5] >> (i & 31) & 1u), s->dirty, *(const uint32_t *)p->vsf[i], *(const uint32_t *)s->vsf[i]); }
    if (bad && dbg_at == ~0u) dbg_at = I->draws;
    if (bad) { I->unsound++; I->cats |= bad; }
    I->prev = *s; I->have = 1;
}
static void i_draw(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d) {
    inner_t *I = c; I->draws++;
    I->val = fnv(I->val, d, sizeof *d); I->val = st_vals(I->val, s);
    if (d->base_vertex >= 0x100000u) {   /* a replay strip (marker): its dirty masks too */
        I->items++;
        I->itemmask = fnv(I->itemmask, &s->dirty, 4); I->itemmask = fnv(I->itemmask, s->rs_dirty, sizeof s->rs_dirty); I->itemmask = fnv(I->itemmask, &s->stream_dirty, 2);
        I->itemmask = fnv(I->itemmask, s->vsf_dirty, sizeof s->vsf_dirty); I->itemmask = fnv(I->itemmask, s->psf_dirty, sizeof s->psf_dirty);
    }
    i_sound(I, s);
}
static uint32_t dbg_at = ~0u;
static void i_clear(void *c, const sa2v_gfx_state *s, const sa2v_gfx_clear *k) { inner_t *I = c; I->val = fnv(I->val, &k->color, 4); i_sound(I, s); }   /* (a clear consumes the dirty masks too) */
static void i_present(void *c, const sa2v_gfx_state *s) { inner_t *I = c; I->val = fnv(I->val, "P", 1); (void)s; }   /* (the front end keeps its dirty masks across a Present) */
static void i_dev(void *c, const sa2v_gfx_device_desc *d) { (void)c; (void)d; }

/* ---- the dl_obj function (a stand-in with the same shape: 12 registers from (matrix, p24, fallback)) */
static void t_mtx(const uint32_t *m, int p24, const uint32_t *fb, uint32_t *t1, uint32_t *t2) {
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) t1[4 * i + j] = m[4 * j + i];
    for (int i = 0; i < 16; i++) t2[i] = (m[0] & 7u) == 7u ? fb[i] : (m[15 - i] * 3u + (uint32_t)p24);
}

/* ---- producer model of the front end */
typedef struct { sa2v_gfx_state st; int pend, p24, taken, lp; uint32_t m[16], fb[16], fb_sent[16]; int fb_have; uint32_t cgen; sa2v_gfx_backend be; int d2, mut; uint32_t n_item, n_late, n_fb; } fe_t;
static void clear_dirty(sa2v_gfx_state *s) {
    s->dirty = 0; memset(s->rs_dirty, 0, sizeof s->rs_dirty); memset(s->ss_dirty, 0, sizeof s->ss_dirty); s->tex_dirty = 0; s->stream_dirty = 0;
    memset(s->vsf_dirty, 0, sizeof s->vsf_dirty); memset(s->psf_dirty, 0, sizeof s->psf_dirty);
}
static void set_reg(sa2v_gfx_state *s, int ps, uint32_t r, const uint32_t *v) {
    float (*regs)[4] = ps ? s->psf : s->vsf; uint32_t *dm = ps ? s->psf_dirty : s->vsf_dirty;
    if (memcmp(regs[r], v, 16)) { memcpy(regs[r], v, 16); dm[r >> 5] |= 1u << (r & 31u); s->dirty |= ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF; }
}
static void flush(fe_t *F) {   /* dlo_flush */
    if (!F->pend) return;
    F->pend = 0; uint32_t t1[16], t2[16]; t_mtx(F->m, F->p24, F->taken ? F->fb_sent : F->fb, t1, t2);   /* (a taken upload: the fallback matrix as of its take, sa2v_dlobj.c) */
    for (uint32_t i = 0; i < 4; i++) set_reg(&F->st, 0, i, t1 + 4 * i);
    for (uint32_t i = 0; i < 4; i++) set_reg(&F->st, 1, 100 + i, t1 + 4 * i);
    for (uint32_t i = 0; i < 4; i++) set_reg(&F->st, 0, 12 + i, t2 + 4 * i);
}
static void strip_inline(fe_t *F, uint32_t vb, uint32_t ib, const sa2v_gfx_draw *g) {   /* nce_draw_static */
    sa2v_gfx_state *s = &F->st; const uint32_t old_ib = s->indices;
    flush(F);
    if (s->stream[0].vb != vb || s->stream[0].offset || s->stream[0].stride != 24u) { s->stream[0].vb = vb; s->stream[0].offset = 0; s->stream[0].stride = 24u; s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS; }
    if (old_ib != ib) { s->indices = ib; s->dirty |= SA2V_DIRTY_INDICES; }
    F->be.draw(F->be.ctx, s, g); clear_dirty(s);
    s->stream[0].vb = 0; s->stream[0].offset = 0; s->stream[0].stride = 0; s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS;
    if (old_ib != ib) { s->indices = old_ib; s->dirty |= SA2V_DIRTY_INDICES; }
}
static int strip_item(fe_t *F, uint32_t vb, uint32_t ib, const sa2v_gfx_draw *g, int verify) {   /* d2_draw + sa2v_dlo_take */
    sa2v_gfx_state *s = &F->st; sa2v_gfx_inst it; memset(&it, 0, sizeof it);
    if (!F->be.draw_inst(F->be.ctx, NULL, NULL)) return 0;
    const int tk = F->pend;
    if (tk && !F->taken && (!F->fb_have || memcmp(F->fb_sent, F->fb, 64))) { sa2v_gfx_inst f; memset(&f, 0, sizeof f); f.flags = SA2V_INST_FB; memcpy(f.m, F->fb, 64); memcpy(F->fb_sent, F->fb, 64); F->fb_have = 1; F->be.draw_inst(F->be.ctx, NULL, &f); F->n_fb++; }
    it.flags = (tk ? SA2V_INST_MTX : 0u) | (tk && F->p24 ? SA2V_INST_P24 : 0u) | (verify ? SA2V_INST_VERIFY : 0u);
    if (tk) memcpy(it.m, F->m, 64);
    it.vb = vb; it.ib = ib; it.stride = 24u; it.base_vertex = g->base_vertex; it.vertices = g->vertices; it.start_index = g->start_index; it.prim_count = g->prim_count;
    if (verify) { if (F->mut == 7 && (it.start_index & 7u) == 0) it.start_index++; F->be.draw_inst(F->be.ctx, NULL, &it); return 0; }
    if (tk) F->taken = 1;
    if (F->mut == 9 && tk && (it.start_index & 3u) == 0) { it.flags &= ~(SA2V_INST_MTX | SA2V_INST_P24); }
    else if (tk) { s->vsf_dirty[0] &= ~0xF00Fu; s->psf_dirty[3] &= ~0xF0u; }
    F->be.draw_inst(F->be.ctx, s, &it); F->n_item++;
    clear_dirty(s);
    s->stream[0].vb = 0; s->stream[0].offset = 0; s->stream[0].stride = 0;
    if (F->mut != 6) { s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS; }
    if (s->indices != ib) s->dirty |= SA2V_DIRTY_INDICES;
    if (tk) { if (F->mut != 3) { s->vsf_dirty[0] |= 0xF00Fu; s->psf_dirty[3] |= 0xF0u; s->dirty |= SA2V_DIRTY_VSF | SA2V_DIRTY_PSF; } F->cgen++; }
    return 1;
}

typedef struct { uint64_t val, itemmask; uint32_t draws, items, unsound, cats, n_item, n_late, n_fb, ver[4]; } res_t;
static res_t run(uint64_t seed, int ops, int d2, int mut, int small_ring) {
    dbg_at = ~0u; static inner_t I; memset(&I, 0, sizeof I); I.val = I.itemmask = 1469598103934665603ull;
    sa2v_gfx_backend inner; memset(&inner, 0, sizeof inner);
    inner.name = "digest"; inner.ctx = &I; inner.draw = i_draw; inner.clear = i_clear; inner.present = i_present; inner.device_create = i_dev; inner.device_reset = i_dev;
    sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.delta_v2 = 1; cfg.core = -1;
    if (small_ring) { cfg.ring_kb = 64; cfg.batch = 1; cfg.spin = 0; }
    sa2v_gfx_thread *t = NULL;
    static fe_t F; memset(&F, 0, sizeof F); F.d2 = d2; F.mut = mut;
    F.be = sa2v_gfx_thread_backend(&inner, &cfg, &t);
    if (!t || !F.be.draw_inst) { fprintf(stderr, "no submission thread\n"); exit(2); }
    memset(sa2v_gfx_inst_n, 0, sizeof sa2v_gfx_inst_n);
    sa2v_gfx_inst_mtx = t_mtx; sa2v_gfx_inst_mut = (mut == 1 || mut == 2) ? mut : 0;
    rs_ = seed * 0x9E3779B97F4A7C15ull + 1u;
    for (int i = 0; i < 16; i++) F.fb[i] = rnd();
    sa2v_gfx_state *s = &F.st;
    static struct { uint8_t k, pend, taken; uint32_t pd, m0; } *lg; if (!lg) lg = calloc((size_t)ops, sizeof *lg); uint32_t pd = 0;
    for (int op = 0; op < ops; op++) {
        const uint32_t k = rnd() % 100u;
        lg[op].k = (uint8_t)k; lg[op].pend = (uint8_t)F.pend; lg[op].taken = (uint8_t)F.taken; lg[op].pd = pd; lg[op].m0 = F.m[0];
        if ((k >= 22 && k < 52) || (k >= 72 && k < 90)) pd++;
        if (k < 22) {                                   /* deferred matrix upload (0x424350): replaces a pending one */
            { uint32_t nf[16]; const uint32_t ch = rnd() & 31u; for (int i = 0; i < 16; i++) nf[i] = rnd(); if (!ch) memcpy(F.fb, nf, 64); }   /* the guest's fallback matrix moves, also while a taken upload is still pending */
            for (int i = 0; i < 16; i++) F.m[i] = rnd() & ((rnd() & 3u) ? 0xFFu : 0x7u);        /* small alphabets: registers often keep their value */
            F.p24 = (int)(rnd() & 1u); F.pend = 1; F.taken = 0;
        } else if (k < 52) {                            /* replay strip(s) of one instance */
            const uint32_t n = 1u + (rnd() % 3u == 0), vb = 10u + rnd() % 3u, ib = 20u + rnd() % 2u;
            for (uint32_t q = 0; q < n; q++) {
                if (q) { const uint32_t r = 30u + rnd() % 4u, v = rnd() & 3u; if (s->rs[r] != v) { s->rs[r] = v; s->rs_dirty[r >> 5] |= 1u << (r & 31u); s->dirty |= SA2V_DIRTY_RS; } }   /* the next strip's put */
                sa2v_gfx_draw g; memset(&g, 0, sizeof g); g.prim = 5; g.indexed = 1; g.base_vertex = 0x100000u + rnd() % 64u; g.vertices = 3u + rnd() % 60u; g.start_index = rnd() % 999u; g.prim_count = 1u + rnd() % 40u;
                if (d2 == 1) { if (!strip_item(&F, vb, ib, &g, 0)) strip_inline(&F, vb, ib, &g); }
                else { if (d2 == 2) strip_item(&F, vb, ib, &g, 1); strip_inline(&F, vb, ib, &g); }
            }
        } else if (k < 66) {                            /* a material write */
            const uint32_t r = 30u + rnd() % 8u, v = rnd() & 3u; if (s->rs[r] != v) { s->rs[r] = v; s->rs_dirty[r >> 5] |= 1u << (r & 31u); s->dirty |= SA2V_DIRTY_RS; }
            if (rnd() & 1u) { uint32_t c[4] = {rnd() & 3u, 0, 0, 0}; set_reg(s, 0, 40u + rnd() % 4u, c); }
        } else if (k < 72) {                            /* an overlapping writer of the matrix registers: the pending upload first (SA2V_DLO_FLUSH_OV) */
            if (F.pend) { flush(&F); F.n_late++; }
            uint32_t c[4] = {rnd() & 3u, rnd() & 1u, 0, 0}; const uint32_t w = rnd() % 3u; set_reg(s, w == 1, w == 0 ? rnd() % 4u : w == 1 ? 100u + rnd() % 4u : 12u + rnd() % 4u, c);
        } else if (k < 90) {                            /* a stock draw: flushes the pending upload at entry */
            if (F.pend) { flush(&F); F.n_late++; }
            sa2v_gfx_draw g; memset(&g, 0, sizeof g); g.prim = 4; g.prim_count = 1u + rnd() % 9u; g.vertices = 3u * g.prim_count; g.start_vertex = rnd() % 100u;
            if (rnd() & 1u) { const uint32_t vb = 50u + rnd() % 3u; if (s->stream[0].vb != vb) { s->stream[0].vb = vb; s->stream[0].stride = 16u; s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS; } }
            F.be.draw(F.be.ctx, s, &g); clear_dirty(s);
        } else if (k < 96) {                            /* a clear: consumes the dirty masks WITHOUT flushing the pending upload */
            sa2v_gfx_clear c; memset(&c, 0, sizeof c); c.flags = 1; c.color = rnd(); F.be.clear(F.be.ctx, s, &c); clear_dirty(s);
        } else { F.be.present(F.be.ctx, s); }
    }
    sa2v_gfx_thread_fence(t);
    if (getenv("TGI_DBG") && d2 == 1 && dbg_at != ~0u) { for (int op = 0; op < ops; op++) if (lg[op].pd + 6u >= dbg_at && lg[op].pd <= dbg_at + 1u) fprintf(stderr, "op %d k %u pend %u taken %u pd %u m0&7 %u\n", op, lg[op].k, lg[op].pend, lg[op].taken, lg[op].pd, lg[op].m0 & 7u); dbg_at = ~0u - 1u; }
    res_t R; memset(&R, 0, sizeof R);
    R.val = I.val; R.itemmask = I.itemmask; R.draws = I.draws; R.items = I.items; R.unsound = I.unsound; R.cats = I.cats; R.n_item = F.n_item; R.n_late = F.n_late; R.n_fb = F.n_fb;
    R.ver[0] = sa2v_gfx_inst_n[3]; R.ver[1] = sa2v_gfx_inst_n[4]; R.ver[2] = sa2v_gfx_inst_n[5]; R.ver[3] = sa2v_gfx_inst_n[7];
    sa2v_gfx_thread_shutdown(t);
    return R;
}

int main(int argc, char **argv) {
    const int ops = argc > 1 ? atoi(argv[1]) : 60000, mut = argc > 2 ? atoi(argv[2]) : 0;
    int fail = 0, checks = 0;
    for (uint64_t seed = 1; seed <= 4; seed++) for (int ring = 0; ring < 2; ring++) {
        const res_t a = run(seed, ops, 0, 0, ring), b = run(seed, ops, 1, mut, ring), v = run(seed, ops, 2, mut, ring);
        const int same = a.val == b.val && a.draws == b.draws, msame = a.itemmask == b.itemmask, vsame = a.val == v.val;
        const int vok = v.ver[0] == a.items && v.ver[1] == v.ver[0] && !v.ver[2] && !v.ver[3];
        printf("seed %llu %s: draws %u strips %u | items %u (late flushes %u, fb records %u) | values %s | item masks %s | unsound ref %u d2 %u (cats %x) | verify run values %s, sent %u ok %u bad %u unmatched %u\n",
               (unsigned long long)seed, ring ? "64 KB ring" : "1 MB ring ", a.draws, a.items, b.n_item, b.n_late, b.n_fb, same ? "IDENTICAL" : "DIFFERENT", msame ? "IDENTICAL" : "DIFFERENT",
               a.unsound, b.unsound, b.cats, vsame ? "IDENTICAL" : "DIFFERENT", v.ver[0], v.ver[1], v.ver[2], v.ver[3]);
        checks += 5; fail += !same + (a.unsound != 0) + (b.unsound != 0) + !vsame + !vok; (void)msame;
        if (b.n_item != a.items) { fail++; printf("  items %u != strips %u\n", b.n_item, a.items); }
    }
    printf("%s %d checks, %d failed (mutant %d)\n", fail ? "FAIL" : "PASS", checks, fail, mut);
    return fail != 0;
}
