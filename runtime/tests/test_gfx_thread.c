/* Host test of the GXM submission thread (runtime/gxm/sa2v_gfx_thread.c).
 * Proof method: an inner "digest" backend hashes every call it receives (kind, every argument, every payload byte, and the
 * WHOLE sa2v_gfx_state including the dirty masks). The same call stream is fed (a) straight into it and (b) through the thread
 * wrapper with several configurations; the per-call digest sequences must be identical.
 *   1. delta codec round trip on random front-end-like state changes;
 *   2. synthetic streams (random state changes that follow the front end's dirty-bit rules, UP draws, clears with rects,
 *      resource uploads incl. ones larger than half the ring, presents, device resets), stress configs: 64 KB ring,
 *      batch 1, no spinning, slow inner backend, frames_ahead 1/3, verify;
 *   3. negative control: a state write WITHOUT its dirty bit is caught by verify mode (and breaks the digest without it);
 *   4. a recorded backend trace of the real game (sa2v_gfx_tap.h), if given: argv[1] = file (.gz ok).
 * Build/run: make -C runtime test-gfx-thread (ASan/UBSan) | tsan-gfx-thread (ThreadSanitizer). */
#include "sa2v_gfx_thread.h"
#include "sa2v_pkt_apply.h"
#include "sa2v_gfx_tap.h"
#include "sa2v_gfx_gxm.h"
#include "sa2v_plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

static int g_checks, g_fail;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ----------------------------------------------------------------------------------------- digest backend */
typedef struct {
    uint64_t *d; size_t n, cap;
    uint8_t *k;                    /* kind of each call (K_PKT = draw_packet) */
    uint32_t packets;
    uint32_t by_kind[SA2V_TAP_KINDS];
    uint32_t slow;                 /* every `slow` calls: sleep 30 us (stress: ring full, producer waits) */
    uint32_t rng;
    uint8_t *ring;                 /* native-mt E: non-NULL = the backend offers a placeable UP ring (4 slices of DG_SLICE); placed draws digest as draw_up */
    uint32_t placed, off_slice;    /* placed draws seen; placed draws whose data was not in the current frame's slice (pushed as a marker) */
} digest;
#define DG_SLICE 262144u
static uint64_t fnv(uint64_t h, const void *p, size_t n) { const uint8_t *b = (const uint8_t *)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 0x100000001B3ull; } return h; }
static uint64_t h32(uint64_t h, uint32_t v) { return fnv(h, &v, 4); }
static void push(digest *g, uint32_t kind, uint64_t h) {
    if (g->n == g->cap) { g->cap = g->cap ? g->cap * 2 : 4096; g->d = (uint64_t *)realloc(g->d, g->cap * sizeof *g->d); g->k = (uint8_t *)realloc(g->k, g->cap); }
    g->k[g->n] = (uint8_t)kind;
    g->d[g->n++] = h32(h, kind);
    if (kind < SA2V_TAP_KINDS) g->by_kind[kind]++;
    if (g->slow && g->n % g->slow == 0) sa2v_plat_sleep_us(30);
}
#define G(c) ((digest *)(c))
static uint64_t hstate(uint64_t h, const sa2v_gfx_state *s) { return fnv(h, s, sizeof *s); }
static void d_dev_create(void *c, const sa2v_gfx_device_desc *d) { push(G(c), SA2V_TAP_DEV_CREATE, fnv(1469598103934665603ull, d, sizeof *d)); }
static void d_dev_reset(void *c, const sa2v_gfx_device_desc *d) { push(G(c), SA2V_TAP_DEV_RESET, fnv(1469598103934665603ull, d, sizeof *d)); }
static void d_dev_destroy(void *c) { push(G(c), SA2V_TAP_DEV_DESTROY, 7); }
static void d_begin(void *c) { push(G(c), SA2V_TAP_BEGIN, 1); }
static void d_end(void *c) { push(G(c), SA2V_TAP_END, 2); }
static void d_clear(void *c, const sa2v_gfx_state *s, const sa2v_gfx_clear *k) {
    sa2v_gfx_clear cc = *k; cc.rects = NULL;
    uint64_t h = fnv(1469598103934665603ull, &cc, sizeof cc);
    h = h32(h, k->rects != NULL); if (k->rects) h = fnv(h, k->rects, 16u * k->nrects);
    push(G(c), SA2V_TAP_CLEAR, hstate(h, s));
}
static void d_draw(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d) { push(G(c), SA2V_TAP_DRAW, hstate(fnv(1469598103934665603ull, d, sizeof *d), s)); }
static void d_draw_up(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    uint64_t h = fnv(1469598103934665603ull, d, sizeof *d);
    h = h32(h, vb); h = h32(h, ib); h = h32(h, v != NULL); h = h32(h, ix != NULL);
    if (v) h = fnv(h, v, vb);
    if (ix) h = fnv(h, ix, ib);
    push(G(c), SA2V_TAP_DRAW_UP, hstate(h, s));
}
static void d_present(void *c, const sa2v_gfx_state *s) { push(G(c), SA2V_TAP_PRESENT, hstate(99, s)); }
static uint64_t hres(const sa2v_gfx_resource *r) {
    sa2v_gfx_resource rr = *r; rr.code = NULL;
    uint64_t h = fnv(1469598103934665603ull, &rr, sizeof rr); h = h32(h, r->code != NULL);
    return r->code ? fnv(h, r->code, r->code_bytes) : h;
}
static void d_res_create(void *c, const sa2v_gfx_resource *r) { push(G(c), SA2V_TAP_RES_CREATE, hres(r)); }
static void d_res_destroy(void *c, const sa2v_gfx_resource *r) { push(G(c), SA2V_TAP_RES_DESTROY, hres(r)); }
static void d_res_update(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) {
    sa2v_gfx_update uu = *u; uu.data = NULL;
    uint64_t h = fnv(hres(r), &uu, sizeof uu); h = h32(h, u->data != NULL);
    if (u->data) h = fnv(h, u->data, u->bytes);
    push(G(c), SA2V_TAP_RES_UPDATE, h);
}
/* Stage 2a packet draw: the record (by value), the delta runs and the whole state the backend receives */
#define K_PKT 200u
static void d_draw_packet(void *c, const sa2v_gfx_state *s, const sa2v_pkt_record *r, const void *dl, uint32_t db) {
    uint64_t h = fnv(1469598103934665603ull, r, sizeof *r);
    h = h32(h, db); if (db) h = fnv(h, dl, db);
    G(c)->packets++;
    push(G(c), K_PKT, hstate(h, s));
}
static sa2v_gfx_backend digest_backend(digest *g) {
    sa2v_gfx_backend b; memset(&b, 0, sizeof b);
    b.name = "digest"; b.ctx = g;
    b.device_create = d_dev_create; b.device_reset = d_dev_reset; b.device_destroy = d_dev_destroy;
    b.begin_scene = d_begin; b.end_scene = d_end; b.clear = d_clear; b.draw = d_draw; b.draw_up = d_draw_up; b.present = d_present;
    b.resource_create = d_res_create; b.resource_update = d_res_update; b.resource_destroy = d_res_destroy;
    b.draw_packet = d_draw_packet;
    return b;
}
static int dg_ring(void *c, uint8_t **b, uint32_t *sl, uint32_t *ns) { *b = G(c)->ring; *sl = DG_SLICE; *ns = 4; return 1; }
static void dg_split(void *c, uint32_t sp) { (void)c; (void)sp; }
static void dg_placed(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d, uint32_t vo, uint32_t vb, uint32_t io, uint32_t ib, uint32_t mx) {
    digest *g = G(c); (void)mx;
    g->placed++;
    const uint32_t cur = g->by_kind[SA2V_TAP_PRESENT] % 4u;          /* the frame the worker is in = the frame that recorded the draw (as the GPU-lifetime rule needs) */
    if (vo / DG_SLICE != cur || (ib && io / DG_SLICE != cur) || vo + vb > 4u * DG_SLICE) { g->off_slice++; push(g, 250, h32(vo, cur)); return; }
    d_draw_up(c, s, d, g->ring + vo, vb, ib ? g->ring + io : NULL, ib);   /* as be_draw_up_placed: the same call the copy path makes */
}
static sa2v_gfx_backend digest_backend_up(digest *g, uint8_t *ring) {
    sa2v_gfx_backend b = digest_backend(g);
    g->ring = ring; b.up_ring = dg_ring; b.up_split = dg_split; b.draw_up_placed = dg_placed;
    return b;
}
static void digest_free(digest *g) { free(g->d); free(g->k); g->d = NULL; g->k = NULL; }
static int same_quiet(const digest *a, const digest *b) { return a->n == b->n && (!a->n || !memcmp(a->d, b->d, a->n * sizeof *a->d)); }
static int same(const digest *a, const digest *b, const char *what) {
    size_t n = a->n < b->n ? a->n : b->n, i = 0;
    while (i < n && a->d[i] == b->d[i]) i++;
    int ok = a->n == b->n && i == n;
    printf("  %-58s %s: %zu vs %zu calls%s", what, ok ? "IDENTICAL" : "DIFFERENT", a->n, b->n, ok ? "\n" : "");
    if (!ok) printf(", first difference at call %zu\n", i);
    return ok;
}

/* ----------------------------------------------------------------------------------------- mini front end (the dirty-bit rules of
 * runtime/d3d9/sa2v_d3d9.c: every writer sets the per-entry bit and the category; clear after draw/clear; not after present) */
typedef struct { sa2v_gfx_state s; uint32_t rng; uint8_t *buf; } fe;
static uint32_t rnd(fe *f) { uint32_t x = f->rng; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return f->rng = x; }
static void fe_clear_dirty(sa2v_gfx_state *s) {
    const uint32_t c = s->dirty; if (!c) return; s->dirty = 0;
    if (c & SA2V_DIRTY_RS) memset(s->rs_dirty, 0, sizeof s->rs_dirty);
    if (c & SA2V_DIRTY_SAMPLERS) memset(s->ss_dirty, 0, sizeof s->ss_dirty);
    if (c & SA2V_DIRTY_TEXTURES) s->tex_dirty = 0;
    if (c & SA2V_DIRTY_STREAMS) s->stream_dirty = 0;
    if (c & SA2V_DIRTY_VSF) memset(s->vsf_dirty, 0, sizeof s->vsf_dirty);
    if (c & SA2V_DIRTY_PSF) memset(s->psf_dirty, 0, sizeof s->psf_dirty);
    if (c & SA2V_DIRTY_INTBOOL) s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0;
}
static void fe_mark_all(sa2v_gfx_state *s) {
    s->dirty = 0x3FFFu;
    memset(s->rs_dirty, 0xFF, sizeof s->rs_dirty);
    for (unsigned i = 0; i < SA2V_GFX_SAMPLERS; i++) s->ss_dirty[i] = 0xFFFEu;
    s->tex_dirty = 0xFFFFu; s->stream_dirty = 0xFFFFu;
    memset(s->vsf_dirty, 0xFF, sizeof s->vsf_dirty); memset(s->psf_dirty, 0xFF, sizeof s->psf_dirty);
    s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0xFFFFu;
}
static void fe_mutate(fe *f) {          /* one random state setter, compare-and-set like the front end */
    sa2v_gfx_state *s = &f->s; uint32_t r = rnd(f), v = rnd(f) % 7u;
    switch (r % 14u) {
    case 0: { uint32_t i = rnd(f) % 256u; if (s->rs[i] != v) { s->rs[i] = v; s->rs_dirty[i >> 5] |= 1u << (i & 31u); s->dirty |= SA2V_DIRTY_RS; } break; }
    case 1: { uint32_t i = rnd(f) % 16u, k = 1u + rnd(f) % 13u; if (s->ss[i][k] != v) { s->ss[i][k] = v; s->ss_dirty[i] |= (uint16_t)(1u << k); s->dirty |= SA2V_DIRTY_SAMPLERS; } break; }
    case 2: { uint32_t i = rnd(f) % 16u; if (s->tex[i] != v) { s->tex[i] = v; s->tex_dirty |= (uint16_t)(1u << i); s->dirty |= SA2V_DIRTY_TEXTURES; } break; }
    case 3: { uint32_t i = rnd(f) % 4u; s->stream[i].vb = v; s->stream[i].offset = rnd(f) % 64u; s->stream[i].stride = 12u + 4u * (rnd(f) % 8u);
              s->stream_dirty |= (uint16_t)(1u << i); s->dirty |= SA2V_DIRTY_STREAMS; break; }
    case 4: case 5: { int ps = r % 14u == 5; float (*regs)[4] = ps ? s->psf : s->vsf; uint32_t *dm = ps ? s->psf_dirty : s->vsf_dirty;
              uint32_t start = rnd(f) % 220u, n = 1u + rnd(f) % 8u, ch = 0;
              for (uint32_t i = 0; i < n; i++) { float x[4] = { (float)(rnd(f) % 100u), 1.0f, 0.5f, (float)i };
                  if (memcmp(regs[start + i], x, 16)) { memcpy(regs[start + i], x, 16); dm[(start + i) >> 5] |= 1u << ((start + i) & 31u); ch = 1; } }
              if (ch) s->dirty |= ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF; break; }
    case 6: { uint32_t i = rnd(f) % 16u; int32_t x[4] = { (int32_t)v, 1, 2, 3 }; if (memcmp(s->vsi[i], x, 16)) { memcpy(s->vsi[i], x, 16); s->vsi_dirty |= (uint16_t)(1u << i); s->dirty |= SA2V_DIRTY_INTBOOL; }
              uint32_t j = rnd(f) % 16u; if (s->psb[j] != (v & 1u)) { s->psb[j] = v & 1u; s->psb_dirty |= (uint16_t)(1u << j); s->dirty |= SA2V_DIRTY_INTBOOL; } break; }
    case 7: s->vp.w = 100u + v; s->vp.minz = 0.0f; s->vp.maxz = (float)v; s->dirty |= SA2V_DIRTY_VIEWPORT; break;
    case 8: s->scissor.right = (int32_t)v; s->dirty |= SA2V_DIRTY_SCISSOR; break;
    case 9: s->rt[rnd(f) % 4u] = v; s->ds = rnd(f) % 3u; s->dirty |= SA2V_DIRTY_TARGETS; break;
    case 10: s->decl = v; s->dirty |= SA2V_DIRTY_DECL; break;
    case 11: s->vs = v; s->dirty |= SA2V_DIRTY_VS; break;
    case 12: s->ps = v; s->dirty |= SA2V_DIRTY_PS; break;
    default: s->indices = v; s->dirty |= SA2V_DIRTY_INDICES; break;
    }
}
static void fill(fe *f, uint8_t *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) p[i] = (uint8_t)rnd(f); }

/* `bad_write`: every 997th op writes a render state WITHOUT its dirty bit (front-end contract broken on purpose) */
static void synth(const sa2v_gfx_backend *be, uint32_t seed, uint32_t ops, uint32_t big, int bad_write) {
    static fe f; memset(&f, 0, sizeof f); f.rng = seed;
    if (!f.buf) f.buf = NULL;
    static uint8_t *buf; if (!buf) buf = (uint8_t *)malloc(4u << 20);
    void *c = be->ctx;
    sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd); dd.width = 640; dd.height = 480;
    be->device_create(c, &dd); fe_mark_all(&f.s);
    for (uint32_t op = 0; op < ops; op++) {
        uint32_t r = rnd(&f) % 100u;
        if (bad_write && op % 997u == 500u) f.s.rs[17] = op;              /* no dirty bit */
        if (r < 45) fe_mutate(&f);
        else if (r < 70) { sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = 1u + rnd(&f) % 6u; d.prim_count = 1u + rnd(&f) % 500u; d.indexed = rnd(&f) & 1u;
                           be->draw(c, &f.s, &d); fe_clear_dirty(&f.s); }
        else if (r < 82) { sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.up = 1; d.stride = 24; d.prim = 5;
                           uint32_t vb = (rnd(&f) % 50u == 0) ? big : 24u * (1u + rnd(&f) % 300u), ib = (rnd(&f) & 1u) ? 2u * (1u + rnd(&f) % 200u) : 0u;
                           fill(&f, buf, vb + ib);
                           be->draw_up(c, &f.s, &d, buf, vb, ib ? buf + vb : NULL, ib); fe_clear_dirty(&f.s);
                           /* the guest reuses its buffer at once: scribble over it (the wrapper must have copied it) */
                           memset(buf, 0xCD, vb + ib); }
        else if (r < 85) { sa2v_gfx_rect rects[4]; sa2v_gfx_clear k; memset(&k, 0, sizeof k); k.flags = rnd(&f) % 8u; k.color = rnd(&f); k.z = 1.0f;
                           k.nrects = rnd(&f) % 5u; for (uint32_t i = 0; i < 4; i++) { rects[i].left = (int32_t)i; rects[i].top = (int32_t)rnd(&f) % 9; rects[i].right = 9; rects[i].bottom = 7; }
                           k.rects = (rnd(&f) & 3u) ? rects : NULL; if (!k.rects) k.nrects = 0;
                           be->clear(c, &f.s, &k); fe_clear_dirty(&f.s); memset(rects, 0xEE, sizeof rects); }
        else if (r < 88) { be->present(c, &f.s); }
        else if (r < 90) { be->begin_scene(c); }
        else if (r < 92) { be->end_scene(c); }
        else if (r < 98) { sa2v_gfx_resource res; memset(&res, 0, sizeof res); res.id = 1u + rnd(&f) % 50u; res.kind = (uint8_t)(1u + rnd(&f) % 9u);
                           res.width = 64; res.height = 64; uint8_t code[200];
                           if (res.kind >= SA2V_RES_DECL) { fill(&f, code, sizeof code); res.code = code; res.code_bytes = 8u + rnd(&f) % 190u; }
                           uint32_t w = rnd(&f) % 3u;
                           if (w == 0) be->resource_create(c, &res);
                           else if (w == 1) be->resource_destroy(c, &res);
                           else { sa2v_gfx_update u; memset(&u, 0, sizeof u); u.w = 64; u.h = 64; u.bytes = (rnd(&f) % 40u == 0) ? big : 4u * (1u + rnd(&f) % 4096u);
                                  fill(&f, buf, u.bytes); u.data = buf; be->resource_update(c, &res, &u); memset(buf, 0xAB, u.bytes); }
                           memset(code, 0x55, sizeof code); }
        else if (r < 99 || rnd(&f) % 8u) fe_mutate(&f);
        else { dd.width = 320u + rnd(&f) % 640u; be->device_reset(c, &dd); f.s.vp.w = dd.width; f.s.dirty |= SA2V_DIRTY_VIEWPORT; }
    }
    be->present(c, &f.s);
    be->device_destroy(c);
}

typedef struct { const char *name; sa2v_gfx_thread_cfg cfg; uint32_t slow; } variant;
static void variants(variant *v, int *n) {
    int k = 0;
    sa2v_gfx_thread_cfg_default(&v[k].cfg); v[k].name = "default (1 MB ring, batch 32, spin 2000, ahead 1)"; v[k].slow = 0; k++;
    sa2v_gfx_thread_cfg_default(&v[k].cfg); v[k].cfg.verify = 1; v[k].name = "verify mode"; v[k].slow = 0; k++;
    sa2v_gfx_thread_cfg_default(&v[k].cfg); v[k].cfg.ring_kb = 64; v[k].cfg.batch = 1; v[k].cfg.spin = 0; v[k].name = "64 KB ring, batch 1, spin 0 (wraps, sleeps)"; v[k].slow = 0; k++;
    sa2v_gfx_thread_cfg_default(&v[k].cfg); v[k].cfg.ring_kb = 64; v[k].cfg.frames_ahead = 3; v[k].name = "64 KB ring, slow inner, ahead 3 (ring full)"; v[k].slow = 16; k++;
    sa2v_gfx_thread_cfg_default(&v[k].cfg); v[k].cfg.frames_ahead = 0; v[k].cfg.batch = 1000; v[k].cfg.spin = 50; v[k].name = "batch 1000, unbounded frames"; v[k].slow = 0; k++;
    /* compact state deltas (fe-hotpath, run.cfg gxm_delta=2) */
    sa2v_gfx_thread_cfg_default(&v[k].cfg); v[k].cfg.delta_v2 = 1; v[k].name = "delta v2 (compact masks)"; v[k].slow = 0; k++;
    sa2v_gfx_thread_cfg_default(&v[k].cfg); v[k].cfg.delta_v2 = 1; v[k].cfg.verify = 1; v[k].name = "delta v2 + verify mode"; v[k].slow = 0; k++;
    sa2v_gfx_thread_cfg_default(&v[k].cfg); v[k].cfg.delta_v2 = 1; v[k].cfg.ring_kb = 64; v[k].cfg.batch = 1; v[k].cfg.spin = 0; v[k].name = "delta v2, 64 KB ring, batch 1, spin 0"; v[k].slow = 0; k++;
    /* gxm_plock (small-wins): owner fast path / verify counters */
    sa2v_gfx_thread_cfg_default(&v[k].cfg); v[k].cfg.delta_v2 = 1; v[k].cfg.plock = 1; v[k].name = "delta v2 + plock 1 (owner fast path)"; v[k].slow = 0; k++;
    sa2v_gfx_thread_cfg_default(&v[k].cfg); v[k].cfg.delta_v2 = 1; v[k].cfg.plock = 1; v[k].cfg.ring_kb = 64; v[k].cfg.frames_ahead = 3; v[k].name = "plock 1, 64 KB ring, slow inner, ahead 3"; v[k].slow = 16; k++;
    sa2v_gfx_thread_cfg_default(&v[k].cfg); v[k].cfg.plock = 2; v[k].name = "plock 2 (verify counters)"; v[k].slow = 0; k++;
    *n = k;
}

static void print_stats(sa2v_gfx_thread *t) { char line[600]; sa2v_gfx_thread_stats_line(t, line, sizeof line); printf("      %s\n", line); }

static void test_codec(void) {
    printf("delta codec round trip\n");
    static fe f; memset(&f, 0, sizeof f); f.rng = 12345;
    static sa2v_gfx_state ws; static uint32_t buf[(SA2V_GFX_DELTA_MAX + 3) / 4];
    fe_mark_all(&f.s);
    uint32_t n = sa2v_gfx_delta_enc(&f.s, 1, buf); sa2v_gfx_delta_apply(&ws, buf);
    CHECK(n == 4u + ((sizeof(sa2v_gfx_state) + 3u) & ~3u)); CHECK(!memcmp(&ws, &f.s, sizeof ws));
    fe_clear_dirty(&f.s);
    uint32_t bad = 0, total = 0, maxb = 0;
    for (int i = 0; i < 200000; i++) {
        int k = (int)(rnd(&f) % 6u); for (int j = 0; j < k; j++) fe_mutate(&f);
        n = sa2v_gfx_delta_enc(&f.s, 0, buf);
        uint32_t m = sa2v_gfx_delta_apply(&ws, buf);
        if (m != n || memcmp(&ws, &f.s, sizeof ws)) bad++;
        total += n; if (n > maxb) maxb = n;
        if (rnd(&f) % 4u) fe_clear_dirty(&f.s);       /* sometimes a "present" (no clear) between records */
    }
    printf("  200000 random deltas: %u mismatches, mean %.1f B, max %u B (full state %u B)\n", bad, total / 200000.0, maxb, (unsigned)sizeof(sa2v_gfx_state));
    CHECK(bad == 0);
    /* v2 (compact masks): the same random walk, the decoded copy must match the front end word for word, v1 and v2 records mixed */
    static sa2v_gfx_state ws2; memset(&f, 0, sizeof f); f.rng = 54321; fe_mark_all(&f.s);
    n = sa2v_gfx_delta_enc2(&f.s, 1, buf); sa2v_gfx_delta_apply(&ws2, buf); CHECK(!memcmp(&ws2, &f.s, sizeof ws2));
    fe_clear_dirty(&f.s);
    uint32_t bad2 = 0, total1 = 0, total2 = 0, v1n = 0;
    for (int i = 0; i < 200000; i++) {
        int k = (int)(rnd(&f) % 6u); for (int j = 0; j < k; j++) fe_mutate(&f);
        const uint32_t n1 = sa2v_gfx_delta_enc(&f.s, 0, buf);
        const int use1 = rnd(&f) % 5u == 0;               /* every 5th record v1: the worker decodes both forms */
        n = use1 ? n1 : sa2v_gfx_delta_enc2(&f.s, 0, buf);
        uint32_t m = sa2v_gfx_delta_apply(&ws2, buf);
        if (m != n || memcmp(&ws2, &f.s, sizeof ws2)) bad2++;
        if (!use1) { total1 += n1; total2 += n; v1n++; }
        if (rnd(&f) % 4u) fe_clear_dirty(&f.s);
    }
    printf("  200000 random deltas v2 (1 in 5 sent as v1): %u mismatches, mean %.1f B (v1 for the same states %.1f B)\n", bad2, total2 / (double)v1n, total1 / (double)v1n);
    CHECK(bad2 == 0);
}

/* Force the exact eight-byte tail seen in the Vita crash; ASan checks the marker
 * write and the digest checks that consuming it preserves the queued commands. */
static void test_short_wrap(void) {
    digest ref = {0}, got = {0};
    sa2v_gfx_backend rb = digest_backend(&ref), inner = digest_backend(&got);
    sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg);
    cfg.ring_kb = 64;
    sa2v_gfx_thread *t;
    sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
    CHECK(t != NULL);
    uint8_t code[32768]; memset(code, 0x5a, sizeof code);
    sa2v_gfx_resource res = {0}; res.code = code;
    const uint32_t fixed = 16u + (((uint32_t)sizeof res + 7u) & ~7u);
    for (unsigned i = 0; i < 2; i++) {
        res.code_bytes = 32768u - fixed - 8u * i;
        rb.resource_create(rb.ctx, &res); tb.resource_create(tb.ctx, &res);
    }
    rb.begin_scene(rb.ctx); tb.begin_scene(tb.ctx);
    sa2v_gfx_thread_fence(t);
    CHECK(sa2v_gfx_thread_stats_get(t)->wraps == 1);
    CHECK(same(&ref, &got, "eight-byte wrap tail"));
    sa2v_gfx_thread_shutdown(t); digest_free(&ref); digest_free(&got);
}

/* Zero-copy (lent) texture updates, 2026-10-27: the worker reads the caller's bytes in place; after upload_wait the caller
 * rewrites them. A 256 KB level through a 64 KB ring proves no ring space or direct call is needed; the slow inner backend
 * makes the worker lag so the waits really wait; the digests prove each update was seen with the bytes of its own turn
 * (under ThreadSanitizer: tsan-gfx-thread, the wait is the only ordering between the rewrite and the worker's read). */
static void test_lend(void) {
    digest ref, got; memset(&ref, 0, sizeof ref); memset(&got, 0, sizeof got); got.slow = 1;
    sa2v_gfx_backend rb = digest_backend(&ref), inner = digest_backend(&got);
    sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.ring_kb = 64; cfg.batch = 1;
    sa2v_gfx_thread *t;
    sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
    CHECK(t != NULL && tb.resource_update_borrowed != NULL && tb.upload_wait != NULL);
    if (!t || !tb.resource_update_borrowed || !tb.upload_wait) return;
    static uint8_t img[256u << 10];
    sa2v_gfx_resource res; memset(&res, 0, sizeof res); res.id = 5; res.kind = SA2V_RES_TEXTURE; res.width = res.height = 256; res.format = 21;
    sa2v_gfx_update u; memset(&u, 0, sizeof u); u.w = u.h = 256; u.pitch = 1024; u.rows = 256; u.bytes = sizeof img; u.data = img;
    uint32_t old = 0;
    for (uint32_t i = 0; i < 64; i++) {
        memset(img, (int)(i * 37u + 1u), sizeof img); img[i * 4099u % sizeof img] ^= 0xA5;
        rb.resource_update(rb.ctx, &res, &u);
        const uint32_t tk = tb.resource_update_borrowed(tb.ctx, &res, &u);
        CHECK(tk != 0);
        rb.begin_scene(rb.ctx); tb.begin_scene(tb.ctx); rb.end_scene(rb.ctx); tb.end_scene(tb.ctx);
        if (i % 3u == 2u) tb.upload_wait(tb.ctx, old);   /* a ticket already consumed: returns */
        tb.upload_wait(tb.ctx, tk);                       /* only now may the bytes change */
        old = tk;
    }
    sa2v_gfx_thread_fence(t);
    const sa2v_gfx_thread_stats *st = sa2v_gfx_thread_stats_get(t);
    printf("  lent updates: 64 x 256 KB through a 64 KB ring: lent %u, waits %u (%.1f ms), direct calls %u\n", st->lent, st->waits_lent, st->wait_us_lent / 1000.0, st->direct_calls);
    CHECK(st->lent == 64u); CHECK(st->direct_calls == 0u); CHECK(st->waits_lent > 0u);
    CHECK(same(&ref, &got, "lent texture updates"));
    sa2v_gfx_thread_shutdown(t); digest_free(&ref); digest_free(&got);
}

static void test_synth(void) {
    printf("synthetic streams: direct vs threaded (per-call digests incl. the whole state)\n");
    variant v[12]; int nv; variants(v, &nv);
    const uint32_t ops = getenv("SA2V_GT_OPS") ? (uint32_t)atoi(getenv("SA2V_GT_OPS")) : 30000u;
    for (int seed = 1; seed <= 3; seed++) {
        digest ref; memset(&ref, 0, sizeof ref);
        sa2v_gfx_backend rb = digest_backend(&ref);
        synth(&rb, 0x9E3779B9u * (uint32_t)seed, ops, 700u << 10, 0);
        printf("  seed %d: %zu calls (draw %u, up %u, clear %u, present %u, update %u)\n", seed, ref.n, ref.by_kind[SA2V_TAP_DRAW], ref.by_kind[SA2V_TAP_DRAW_UP],
               ref.by_kind[SA2V_TAP_CLEAR], ref.by_kind[SA2V_TAP_PRESENT], ref.by_kind[SA2V_TAP_RES_UPDATE]);
        for (int i = 0; i < nv; i++) {
            digest g; memset(&g, 0, sizeof g); g.slow = v[i].slow;
            sa2v_gfx_backend in = digest_backend(&g); sa2v_gfx_thread *t;
            sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &v[i].cfg, &t);
            CHECK(t != NULL);
            uint64_t t0 = sa2v_plat_mono_us();
            synth(&tb, 0x9E3779B9u * (uint32_t)seed, ops, 700u << 10, 0);
            sa2v_gfx_thread_fence(t);
            uint64_t us = sa2v_plat_mono_us() - t0;
            char what[120]; snprintf(what, sizeof what, "%s [%.0f ms]", v[i].name, us / 1000.0);
            CHECK(same(&ref, &g, what));
            const sa2v_gfx_thread_stats *s = sa2v_gfx_thread_stats_get(t);
            if (v[i].cfg.verify) CHECK(s->verify_mismatch == 0);
            if (seed == 1) print_stats(t);
            sa2v_gfx_thread_shutdown(t);
            digest_free(&g);
        }
        digest_free(&ref);
    }
}

/* diag_nod3d (TEST ONLY run.cfg key): level 3 = the wrapper records everything, the worker applies every delta but never calls the inner
 * backend's draws: the inner call stream must equal the direct one with the draw / draw_up / draw_packet calls removed, every other
 * call (clear / present carry the whole state in their digest) byte-identical, so the worker's state copy kept up with the front end.
 * Level 1 / 2 = draws dropped before recording: zero inner draws. Level 0 again afterwards = the plain stream. */
extern int sa2v_diag_nod3d;
static int is_draw_kind(uint8_t k) { return k == SA2V_TAP_DRAW || k == SA2V_TAP_DRAW_UP || k == SA2V_TAP_DRAW_PACKET; }
static void test_nod3d(void) {
    printf("diag_nod3d: wrapper records, worker discards (level 3) / draws dropped (1, 2) / off\n");
    const uint32_t ops = getenv("SA2V_GT_OPS") ? (uint32_t)atoi(getenv("SA2V_GT_OPS")) : 30000u;
    for (int seed = 1; seed <= 2; seed++) {
        digest ref; memset(&ref, 0, sizeof ref);
        sa2v_gfx_backend rb = digest_backend(&ref);
        sa2v_diag_nod3d = 0;
        synth(&rb, 0x9E3779B9u * (uint32_t)seed, ops, 700u << 10, 0);
        digest flt; memset(&flt, 0, sizeof flt);
        flt.d = (uint64_t *)malloc(ref.n * sizeof *flt.d); flt.cap = ref.n;
        for (size_t i = 0; i < ref.n; i++) if (!is_draw_kind(ref.k[i])) flt.d[flt.n++] = ref.d[i];
        CHECK(flt.n < ref.n && flt.n > 0);
        for (int level = 0; level <= 3; level++) {
            for (int v2 = 0; v2 < 2; v2++) {
                digest g; memset(&g, 0, sizeof g);
                sa2v_gfx_backend in = digest_backend(&g); sa2v_gfx_thread *t;
                sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.delta_v2 = v2; cfg.ring_kb = 256;
                sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &cfg, &t);
                CHECK(t != NULL);
                sa2v_diag_nod3d = level;
                synth(&tb, 0x9E3779B9u * (uint32_t)seed, ops, 700u << 10, 0);
                sa2v_gfx_thread_fence(t);
                sa2v_diag_nod3d = 0;
                char what[120]; snprintf(what, sizeof what, "nod3d=%d, delta v%d%s", level, v2 + 1, level == 3 ? " (== direct without draws)" : level ? " (no draws)" : " (== direct)");
                if (level == 0) CHECK(same(&ref, &g, what));
                else if (level == 3) CHECK(same(&flt, &g, what));
                else { uint32_t nd = g.by_kind[SA2V_TAP_DRAW] + g.by_kind[SA2V_TAP_DRAW_UP] + g.by_kind[SA2V_TAP_DRAW_PACKET]; printf("  %-58s %u inner draws\n", what, nd); CHECK(nd == 0); }
                sa2v_gfx_thread_shutdown(t);
                digest_free(&g);
            }
        }
        digest_free(&flt); digest_free(&ref);
    }
}

static void test_contract(void) {
    printf("negative control: a render-state write without its dirty bit\n");
    digest ref; memset(&ref, 0, sizeof ref); sa2v_gfx_backend rb = digest_backend(&ref);
    synth(&rb, 777, 40000, 100u << 10, 1);
    for (int verify = 0; verify <= 1; verify++) {
        digest g; memset(&g, 0, sizeof g); sa2v_gfx_backend in = digest_backend(&g);
        sa2v_gfx_thread_cfg c; sa2v_gfx_thread_cfg_default(&c); c.verify = verify; sa2v_gfx_thread *t;
        sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &c, &t);
        synth(&tb, 777, 40000, 100u << 10, 1);
        sa2v_gfx_thread_fence(t);
        const sa2v_gfx_thread_stats *s = sa2v_gfx_thread_stats_get(t);
        int ok = same(&ref, &g, verify ? "verify=1 (expected IDENTICAL, mismatches repaired)" : "verify=0 (expected DIFFERENT: contract broken)");
        CHECK(verify ? ok : !ok);
        if (verify) { printf("      verify mismatches %u (first at state word %u = rs[%u])\n", s->verify_mismatch, s->verify_first_word, s->verify_first_word);
                      CHECK(s->verify_mismatch > 0 && s->verify_first_word == 17); }
        sa2v_gfx_thread_shutdown(t); digest_free(&g);
    }
    digest_free(&ref);
}

static FILE *open_trace(const char *p, int *pipe) {
    size_t L = strlen(p); *pipe = 0;
    if (L > 3 && !strcmp(p + L - 3, ".gz")) { char cmd[1200]; snprintf(cmd, sizeof cmd, "gzip -dc '%s'", p); *pipe = 1; return popen(cmd, "r"); }
    return fopen(p, "rb");
}
static void close_trace(FILE *f, int pipe) { if (pipe) pclose(f); else fclose(f); }

static void test_trace(const char *path) {
    printf("recorded game trace %s: direct vs threaded\n", path);
    int pp; FILE *f = open_trace(path, &pp); if (!f) { printf("  cannot open\n"); g_fail++; return; }
    digest ref; memset(&ref, 0, sizeof ref); sa2v_gfx_backend rb = digest_backend(&ref);
    sa2v_tap_replay_stats rs; uint64_t t0 = sa2v_plat_mono_us();
    int r = sa2v_gfx_tap_replay(f, &rb, 0, &rs); close_trace(f, pp);
    printf("  replay -> %d: %llu calls, %u frames, %.1f MB%s; draw %u up %u clear %u present %u create %u update %u destroy %u [%.0f ms]\n", r,
           (unsigned long long)rs.calls, rs.frames, rs.bytes / 1048576.0, rs.truncated ? " (truncated)" : "", rs.by_kind[SA2V_TAP_DRAW], rs.by_kind[SA2V_TAP_DRAW_UP],
           rs.by_kind[SA2V_TAP_CLEAR], rs.by_kind[SA2V_TAP_PRESENT], rs.by_kind[SA2V_TAP_RES_CREATE], rs.by_kind[SA2V_TAP_RES_UPDATE],
           rs.by_kind[SA2V_TAP_RES_DESTROY], (sa2v_plat_mono_us() - t0) / 1000.0);
    CHECK(r == 0 && rs.calls > 0);
    variant v[12]; int nv; variants(v, &nv);
    for (int i = 0; i < nv; i++) {
        if (v[i].slow) continue;
        f = open_trace(path, &pp);
        digest g; memset(&g, 0, sizeof g); sa2v_gfx_backend in = digest_backend(&g); sa2v_gfx_thread *t;
        sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &v[i].cfg, &t);
        t0 = sa2v_plat_mono_us();
        sa2v_gfx_tap_replay(f, &tb, 0, NULL); close_trace(f, pp);
        sa2v_gfx_thread_fence(t);
        char what[120]; snprintf(what, sizeof what, "%s [%.0f ms]", v[i].name, (sa2v_plat_mono_us() - t0) / 1000.0);
        CHECK(same(&ref, &g, what));
        const sa2v_gfx_thread_stats *s = sa2v_gfx_thread_stats_get(t);
        if (v[i].cfg.verify) CHECK(s->verify_mismatch == 0);
        print_stats(t);
        if (i == 0) {
            const uint32_t draws = rs.by_kind[SA2V_TAP_DRAW] + rs.by_kind[SA2V_TAP_DRAW_UP] + rs.by_kind[SA2V_TAP_CLEAR] + rs.by_kind[SA2V_TAP_PRESENT];
            const double bytes = (double)((uint64_t)s->bytes_hi << 32 | s->bytes_lo);
            printf("      ring traffic per frame %.1f KB, per state record %.0f B incl. payload (%u state records)\n",
                   rs.frames ? bytes / rs.frames / 1024.0 : 0.0, draws ? bytes / draws : 0.0, draws);
        }
        sa2v_gfx_thread_shutdown(t); digest_free(&g);
    }
    /* the real (host stub) GXM backend as the inner: same counters */
    {
        f = open_trace(path, &pp);
        sa2v_gfx_backend gb = sa2v_gfx_gxm_backend(NULL);
        sa2v_gxm_stats a = *sa2v_gxm_stats_get();
        sa2v_gfx_tap_replay(f, &gb, 0, NULL); close_trace(f, pp);
        sa2v_gxm_stats b = *sa2v_gxm_stats_get();
        f = open_trace(path, &pp);
        sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&gb, NULL, &t);
        sa2v_gfx_tap_replay(f, &tb, 0, NULL); close_trace(f, pp);
        sa2v_gfx_thread_fence(t);
        sa2v_gxm_stats c = *sa2v_gxm_stats_get();
        sa2v_gfx_thread_shutdown(t);
        printf("  GXM host stub inner: direct draws %u up %u clears %u presents %u scenes %u | threaded %u %u %u %u %u\n",
               b.draws - a.draws, b.draws_up - a.draws_up, b.clears - a.clears, b.presents - a.presents, b.scenes - a.scenes,
               c.draws - b.draws, c.draws_up - b.draws_up, c.clears - b.clears, c.presents - b.presents, c.scenes - b.scenes);
        CHECK(c.draws - b.draws == b.draws - a.draws && c.draws_up - b.draws_up == b.draws_up - a.draws_up && c.clears - b.clears == b.clears - a.clears &&
              c.presents - b.presents == b.presents - a.presents && c.scenes - b.scenes == b.scenes - a.scenes);
    }
    digest_free(&ref);
}


/* ----------------------------------------------------------------------------------------- recorded game stream (gfx_thread_ops.py):
 * K mini front ends with the setter rules of runtime/d3d9/sa2v_d3d9.c (compare-and-set, per-entry dirty bit + category,
 * clear after draw/clear, UP draws unbind stream 0) in lockstep: front end 0 -> digest (direct), 1..K-1 -> thread wrapper -> digest */
enum { O_RS = 1, O_SS, O_TEX, O_STREAM, O_FREQ, O_VSF, O_PSF, O_VSI, O_PSI, O_VSB, O_PSB, O_VP, O_SCISSOR, O_RT, O_DS, O_DECL, O_VS, O_PS,
       O_IND, O_DRAW, O_DRAWI, O_DRAWUP, O_DRAWIUP, O_CLEAR, O_PRESENT, O_BEGIN, O_END, O_CREATE, O_UPDATE };
typedef struct { sa2v_gfx_state s; sa2v_gfx_backend be; uint32_t res_kind[65536]; } ofe;
static void o_set(sa2v_gfx_state *s, uint32_t *field, uint32_t v, uint32_t cat) { if (*field != v) { *field = v; s->dirty |= cat; } }
static void o_unbind0(sa2v_gfx_state *s, int and_ind) {
    if (s->stream[0].vb || s->stream[0].offset || s->stream[0].stride) { s->stream[0].vb = 0; s->stream[0].offset = 0; s->stream[0].stride = 0; s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS; }
    if (and_ind && s->indices) { s->indices = 0; s->dirty |= SA2V_DIRTY_INDICES; }
}
static void o_consts_f(sa2v_gfx_state *s, int ps, uint32_t start, uint32_t count, const uint32_t *w, uint32_t nw) {
    float (*regs)[4] = ps ? s->psf : s->vsf; uint32_t *dm = ps ? s->psf_dirty : s->vsf_dirty; const uint32_t lim = ps ? 224u : 256u;
    if (start >= lim || count > lim - start || 4u * count > nw) return;
    uint32_t ch = 0;
    for (uint32_t i = 0; i < count; i++) if (memcmp(regs[start + i], w + 4u * i, 16)) { memcpy(regs[start + i], w + 4u * i, 16); dm[(start + i) >> 5] |= 1u << ((start + i) & 31u); ch++; }
    if (ch) s->dirty |= ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF;
}
static void ofe_op(ofe *f, uint32_t op, const uint32_t *w, uint32_t nw) {
    sa2v_gfx_state *s = &f->s; const sa2v_gfx_backend *b = &f->be; void *c = b->ctx;
    switch (op) {
    case O_RS: if (w[0] < 256u && s->rs[w[0]] != w[1]) { s->rs[w[0]] = w[1]; s->rs_dirty[w[0] >> 5] |= 1u << (w[0] & 31u); s->dirty |= SA2V_DIRTY_RS; } break;
    case O_SS: if (w[0] < 16u && w[1] && w[1] < 16u && s->ss[w[0]][w[1]] != w[2]) { s->ss[w[0]][w[1]] = w[2]; s->ss_dirty[w[0]] |= (uint16_t)(1u << w[1]); s->dirty |= SA2V_DIRTY_SAMPLERS; } break;
    case O_TEX: if (w[0] < 16u && s->tex[w[0]] != w[1]) { s->tex[w[0]] = w[1]; s->tex_dirty |= (uint16_t)(1u << w[0]); s->dirty |= SA2V_DIRTY_TEXTURES; } break;
    case O_STREAM: if (w[0] < 16u) { sa2v_gfx_stream *t = &s->stream[w[0]];
        if (t->vb != w[1] || t->offset != w[2] || t->stride != w[3]) { t->vb = w[1]; t->offset = w[2]; t->stride = w[3]; s->stream_dirty |= (uint16_t)(1u << w[0]); s->dirty |= SA2V_DIRTY_STREAMS; } } break;
    case O_FREQ: if (w[0] < 16u && s->stream[w[0]].freq != w[1]) { s->stream[w[0]].freq = w[1]; s->stream_dirty |= (uint16_t)(1u << w[0]); s->dirty |= SA2V_DIRTY_STREAMS; } break;
    case O_VSF: case O_PSF: o_consts_f(s, op == O_PSF, w[0], w[1], w + 2, nw - 2); break;
    case O_VSI: case O_PSI: { int32_t (*regs)[4] = op == O_VSI ? s->vsi : s->psi; uint16_t *dm = op == O_VSI ? &s->vsi_dirty : &s->psi_dirty;
        if (w[0] < 16u && w[1] <= 16u - w[0] && 4u * w[1] <= nw - 2) for (uint32_t i = 0; i < w[1]; i++)
            if (memcmp(regs[w[0] + i], w + 2 + 4u * i, 16)) { memcpy(regs[w[0] + i], w + 2 + 4u * i, 16); *dm |= (uint16_t)(1u << (w[0] + i)); s->dirty |= SA2V_DIRTY_INTBOOL; } break; }
    case O_VSB: case O_PSB: { uint32_t *regs = op == O_VSB ? s->vsb : s->psb; uint16_t *dm = op == O_VSB ? &s->vsb_dirty : &s->psb_dirty;
        if (w[0] < 16u && w[1] <= 16u - w[0] && w[1] <= nw - 2) for (uint32_t i = 0; i < w[1]; i++) { uint32_t v = w[2 + i] ? 1u : 0u;
            if (regs[w[0] + i] != v) { regs[w[0] + i] = v; *dm |= (uint16_t)(1u << (w[0] + i)); s->dirty |= SA2V_DIRTY_INTBOOL; } } break; }
    case O_VP: if (memcmp(&s->vp, w, 24)) { memcpy(&s->vp, w, 24); s->dirty |= SA2V_DIRTY_VIEWPORT; } break;
    case O_SCISSOR: if (memcmp(&s->scissor, w, 16)) { memcpy(&s->scissor, w, 16); s->dirty |= SA2V_DIRTY_SCISSOR; } break;
    case O_RT: if (w[0] < 4u && !(w[0] == 0 && !w[1])) o_set(s, &s->rt[w[0]], w[1], SA2V_DIRTY_TARGETS); break;
    case O_DS: o_set(s, &s->ds, w[0], SA2V_DIRTY_TARGETS); break;
    case O_DECL: o_set(s, &s->decl, w[0], SA2V_DIRTY_DECL); break;
    case O_VS: o_set(s, &s->vs, w[0], SA2V_DIRTY_VS); break;
    case O_PS: o_set(s, &s->ps, w[0], SA2V_DIRTY_PS); break;
    case O_IND: o_set(s, &s->indices, w[0], SA2V_DIRTY_INDICES); break;
    case O_DRAW: { sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = w[0]; d.start_vertex = w[1]; d.prim_count = w[2]; b->draw(c, s, &d); fe_clear_dirty(s); break; }
    case O_DRAWI: { if (!s->indices) break; sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = w[0]; d.base_vertex = w[1]; d.min_vertex = w[2]; d.vertices = w[3];
        d.start_index = w[4]; d.prim_count = w[5]; d.indexed = 1; b->draw(c, s, &d); fe_clear_dirty(s); break; }
    case O_DRAWUP: { sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = w[0]; d.prim_count = w[1]; d.stride = w[2]; d.up = 1; d.vertices = w[2] ? w[3] / w[2] : 0;
        b->draw_up(c, s, &d, w + 4, w[3], NULL, 0); fe_clear_dirty(s); o_unbind0(s, 0); break; }
    case O_DRAWIUP: { sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = w[0]; d.min_vertex = w[1]; d.vertices = w[2]; d.prim_count = w[3]; d.index_format = w[4];
        d.stride = w[5]; d.indexed = 1; d.up = 1; const uint8_t *v = (const uint8_t *)(w + 8);
        b->draw_up(c, s, &d, v, w[6], v + ((w[6] + 3u) & ~3u), w[7]); fe_clear_dirty(s); o_unbind0(s, 1); break; }
    case O_CLEAR: { sa2v_gfx_rect rects[32]; sa2v_gfx_clear k; memset(&k, 0, sizeof k); uint32_t n = w[0] > 32u ? 32u : w[0];
        if (16u * n > w[5]) n = w[5] / 16u;
        memcpy(rects, w + 6, 16u * n); k.flags = w[1]; k.color = w[2]; memcpy(&k.z, &w[3], 4); k.stencil = w[4]; k.nrects = n; k.rects = rects;
        b->clear(c, s, &k); fe_clear_dirty(s); break; }
    case O_PRESENT: b->present(c, s); break;
    case O_BEGIN: b->begin_scene(c); break;
    case O_END: b->end_scene(c); break;
    case O_CREATE: { sa2v_gfx_resource r; memset(&r, 0, sizeof r); r.id = w[0]; r.kind = (uint8_t)w[1]; r.width = w[2]; r.height = w[3];
        r.code = w[4] ? (const uint8_t *)(w + 5) : NULL; r.code_bytes = w[4]; if (w[0] < 65536u) f->res_kind[w[0]] = w[1]; b->resource_create(c, &r); break; }
    case O_UPDATE: { sa2v_gfx_resource r; memset(&r, 0, sizeof r); r.id = w[0]; r.kind = (uint8_t)(w[0] < 65536u ? f->res_kind[w[0]] : 0);
        sa2v_gfx_update u; memset(&u, 0, sizeof u); u.bytes = w[1]; u.w = w[1]; u.data = (const uint8_t *)(w + 2); b->resource_update(c, &r, &u); break; }
    default: break;
    }
}
static void test_ops(const char *path) {
    printf("recorded game stream (op stream %s): direct vs threaded in lockstep\n", path);
    FILE *f = strcmp(path, "-") ? fopen(path, "rb") : stdin;
    if (!f) { printf("  cannot open\n"); g_fail++; return; }
    variant v[12]; int nv; variants(v, &nv);
    int nk = 0; int pick[8];
    for (int i = 0; i < nv; i++) if (!v[i].slow) pick[nk++] = i;
    static ofe fes[8]; static digest dg[8]; sa2v_gfx_thread *th[8] = {0};
    memset(fes, 0, sizeof fes); memset(dg, 0, sizeof dg);
    const int K = nk + 1;
    for (int k = 0; k < K; k++) {
        sa2v_gfx_backend in = digest_backend(&dg[k]);
        fes[k].be = k == 0 ? in : sa2v_gfx_thread_backend(&in, &v[pick[k - 1]].cfg, &th[k]);
        fe_mark_all(&fes[k].s);
        sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd); dd.width = 960; dd.height = 544;
        fes[k].be.device_create(fes[k].be.ctx, &dd);
    }
    uint32_t *w = NULL; size_t cap = 0; uint64_t ops = 0, words = 0; uint32_t frames = 0, draws = 0, upb = 0;
    const uint64_t t0 = sa2v_plat_mono_us();
    for (;;) {
        uint32_t h[2]; if (fread(h, 4, 2, f) != 2) break;
        if (h[1] > cap) { cap = h[1] + 4096u; w = (uint32_t *)realloc(w, 4u * cap); }
        if (fread(w, 4, h[1], f) != h[1]) break;
        if (h[1] < 8) memset(w + h[1], 0, 4u * (8u - h[1]));       /* short ops read as zeros */
        for (int k = 0; k < K; k++) ofe_op(&fes[k], h[0], w, h[1]);
        ops++; words += h[1];
        if (h[0] == O_PRESENT) frames++;
        if (h[0] >= O_DRAW && h[0] <= O_DRAWIUP) draws++;
        if (h[0] == O_DRAWUP) upb += w[3];
    }
    if (f != stdin) fclose(f);
    for (int k = 1; k < K; k++) sa2v_gfx_thread_fence(th[k]);
    printf("  %llu ops (%.1f MB), %u presents, %u draws, %.1f MB UP vertex data [%.1f s for %d front ends]\n", (unsigned long long)ops, words * 4.0 / 1048576.0,
           frames, draws, upb / 1048576.0, (sa2v_plat_mono_us() - t0) / 1e6, K);
    printf("  direct: %zu backend calls (draw %u, up %u, clear %u, present %u, create %u, update %u)\n", dg[0].n, dg[0].by_kind[SA2V_TAP_DRAW], dg[0].by_kind[SA2V_TAP_DRAW_UP],
           dg[0].by_kind[SA2V_TAP_CLEAR], dg[0].by_kind[SA2V_TAP_PRESENT], dg[0].by_kind[SA2V_TAP_RES_CREATE], dg[0].by_kind[SA2V_TAP_RES_UPDATE]);
    CHECK(ops > 0 && dg[0].n > 0);
    for (int k = 1; k < K; k++) {
        CHECK(same(&dg[0], &dg[k], v[pick[k - 1]].name));
        const sa2v_gfx_thread_stats *st = sa2v_gfx_thread_stats_get(th[k]);
        if (v[pick[k - 1]].cfg.verify) CHECK(st->verify_mismatch == 0);
        print_stats(th[k]);
        if (k == 1) {
            const double bytes = (double)((uint64_t)st->bytes_hi << 32 | st->bytes_lo);
            const uint32_t srec = st->deltas + st->full_states;
            printf("      per frame: %.1f KB ring traffic, %.0f state records; mean record %.0f B (incl. UP data and uploads)\n",
                   frames ? bytes / frames / 1024.0 : 0.0, frames ? (double)srec / frames : 0.0, st->records ? bytes / st->records : 0.0);
        }
        sa2v_gfx_thread_shutdown(th[k]);
    }
    for (int k = 0; k < K; k++) digest_free(&dg[k]);
    free(w);
}

/* ----------------------------------------------------------------------------------------- Stage 2a packet records (H-B)
 * draw_packet through the submission thread: the inner backend must receive the same record, delta runs and WHOLE state
 * (values and dirty masks) as when called directly. The mini front end writes each packet's post-state into its state first
 * (contract C1), either without dirty bits for the fields the record names (cheapest: the worker writes them into its copy)
 * or with them (compare-and-set, like the setters), mixed with every other call kind; big deltas wrap a 64 KB ring. */
typedef struct { sa2v_gfx_state *s; } pk_fe;
static void pk_set(sa2v_gfx_state *s, uint32_t *field, uint32_t v, uint32_t cat, int with_dirty) { if (*field != v) { *field = v; if (with_dirty) s->dirty |= cat; } }
static void pk_write_post(sa2v_gfx_state *s, const sa2v_pkt_record *r, const uint8_t *dl, uint32_t db, int with_dirty) {
    if (sa2v_pkt_delta_check(r, dl, db)) db = 0;          /* (a malformed blob: write the ids only) */
    pk_set(s, &s->vs, r->vs_id, SA2V_DIRTY_VS, with_dirty);
    pk_set(s, &s->ps, r->ps_id, SA2V_DIRTY_PS, with_dirty);
    pk_set(s, &s->decl, r->decl_id, SA2V_DIRTY_DECL, with_dirty);
    sa2v_gfx_stream *t = &s->stream[0];
    if (t->vb != r->vb_id || t->offset != r->vb_offset || t->stride != r->vb_stride) {
        t->vb = r->vb_id; t->offset = r->vb_offset; t->stride = r->vb_stride;
        if (with_dirty) { s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS; }
    }
    for (uint32_t i = 0; i < r->ntex; i++) {
        const uint32_t st = r->tex[i].stage;
        if (s->tex[st] != r->tex[i].tex_id) { s->tex[st] = r->tex[i].tex_id; if (with_dirty) { s->tex_dirty |= (uint16_t)(1u << st); s->dirty |= SA2V_DIRTY_TEXTURES; } }
    }
    uint32_t off = 0;
    for (uint32_t i = 0; db && i < (uint32_t)r->ndelta_vs + r->ndelta_ps; i++) {
        uint16_t h[2]; memcpy(h, dl + off, 4);
        const int ps = i >= r->ndelta_vs;
        float (*regs)[4] = ps ? s->psf : s->vsf; uint32_t *dm = ps ? s->psf_dirty : s->vsf_dirty;
        for (uint32_t k = 0; k < h[1]; k++) {
            const uint32_t reg = h[0] + k;
            if (memcmp(regs[reg], dl + off + 4 + 16u * k, 16)) {
                memcpy(regs[reg], dl + off + 4 + 16u * k, 16);
                if (with_dirty) { dm[reg >> 5] |= 1u << (reg & 31u); s->dirty |= ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF; }
            }
        }
        off += sa2v_pkt_run_bytes(h[1]);
    }
}
/* random delta: up to 3 VS runs + 2 PS runs, each in its own 64-register region (runs never overlap); the first one has
 * `big` registers when big (<= 64) */
static uint32_t pk_rand_delta(fe *f, sa2v_pkt_record *r, uint8_t *out, uint32_t big) {
    uint32_t n = 0; float v[64][4];
    r->ndelta_vs = (uint8_t)(rnd(f) % 4u); r->ndelta_ps = (uint8_t)(rnd(f) % 3u);
    for (uint32_t i = 0; i < (uint32_t)r->ndelta_vs + r->ndelta_ps; i++) {
        const uint32_t region = i < r->ndelta_vs ? i : i - r->ndelta_vs;
        uint32_t cnt = big && i == 0 ? big : 1u + rnd(f) % 4u, reg = 64u * region + rnd(f) % (65u - cnt);
        for (uint32_t k = 0; k < cnt; k++) { v[k][0] = (float)(rnd(f) % 50u); v[k][1] = 1.0f; v[k][2] = (float)k; v[k][3] = 0.25f; }
        n += sa2v_pkt_delta_put(out + n, reg, cnt, (const float (*)[4])v);
    }
    return n;
}
static void pk_rand_def(fe *f, sa2v_pkt_record *r, uint32_t slot) {
    memset(r, 0, sizeof *r);
    r->pipe_cache = slot; r->vs_id = 1u + rnd(f) % 6u; r->ps_id = 1u + rnd(f) % 6u; r->decl_id = 1u + rnd(f) % 4u;
    r->vb_id = 1u + rnd(f) % 8u; r->vb_offset = 4u * (rnd(f) % 16u); r->vb_stride = 12u + 4u * (rnd(f) % 8u); r->pipe_key = rnd(f);
    r->prim = 4u + rnd(f) % 2u; r->start = rnd(f) % 100u; r->count = 1u + rnd(f) % 300u;
    r->ntex = (uint8_t)(rnd(f) % (SA2V_PKT_TEX + 1u));
    for (uint32_t i = 0; i < r->ntex; i++) { r->tex[i].stage = (uint8_t)i; r->tex[i].tex_id = 1u + rnd(f) % 7u; r->tex[i].sampler_key = (uint16_t)rnd(f); }
}
/* mode: 0 = post-state written without dirty bits, 1 = with, 2 = mixed per draw. bad_every: every Nth packet names a vertex
 * buffer the front end's state does not hold (C1 broken on purpose). Returns the packets drawn. */
static uint32_t synth_pkt(const sa2v_gfx_backend *be, uint32_t seed, uint32_t ops, int mode, uint32_t bad_every, uint32_t *n_bad) {
    static fe f; memset(&f, 0, sizeof f); f.rng = seed;
    static uint8_t dl[16384], vbuf[8192];
    static sa2v_pkt_record defs[16];
    for (uint32_t i = 0; i < 16; i++) pk_rand_def(&f, &defs[i], i ? i : 0);   /* def 0: pipe_cache 0 (no slot) */
    void *c = be->ctx; uint32_t npk = 0, nb = 0;
    sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd); dd.width = 960; dd.height = 544;
    be->device_create(c, &dd); fe_mark_all(&f.s);
    for (uint32_t op = 0; op < ops; op++) {
        const uint32_t r = rnd(&f) % 100u;
        if (r < 30) fe_mutate(&f);
        else if (r < 40) { sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = 4; d.prim_count = 1u + rnd(&f) % 100u; be->draw(c, &f.s, &d); fe_clear_dirty(&f.s); }
        else if (r < 80) {
            sa2v_pkt_record rec = defs[rnd(&f) % 16u];
            const uint32_t db = pk_rand_delta(&f, &rec, dl, rnd(&f) % 40u == 0 ? 32u + rnd(&f) % 33u : 0u);
            const int wd = mode == 2 ? (int)(rnd(&f) & 1u) : mode;
            pk_write_post(&f.s, &rec, dl, db, wd);
            if (rnd(&f) & 1u) { uint32_t i = 7u + rnd(&f) % 20u, v = rnd(&f) % 5u; if (f.s.rs[i] != v) { f.s.rs[i] = v; f.s.rs_dirty[i >> 5] |= 1u << (i & 31u); f.s.dirty |= SA2V_DIRTY_RS; } }
            npk++;
            if (bad_every && npk % bad_every == 0) { rec.vb_id += 100u; nb++; }
            be->draw_packet(c, &f.s, &rec, db ? dl : NULL, db);
            fe_clear_dirty(&f.s);
            memset(dl, 0xEE, db);                          /* the caller reuses its delta buffer at once */
        }
        else if (r < 84) { sa2v_gfx_clear k; memset(&k, 0, sizeof k); k.flags = 3; be->clear(c, &f.s, &k); fe_clear_dirty(&f.s); }
        else if (r < 88) { sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.up = 1; d.stride = 24; d.prim = 5; uint32_t vb = 24u * (1u + rnd(&f) % 200u);
                           fill(&f, vbuf, vb); be->draw_up(c, &f.s, &d, vbuf, vb, NULL, 0); fe_clear_dirty(&f.s); }
        else if (r < 91) be->present(c, &f.s);
        else if (r < 93) be->begin_scene(c);
        else if (r < 95) be->end_scene(c);
        else { sa2v_gfx_resource res; memset(&res, 0, sizeof res); res.id = 1u + rnd(&f) % 8u; res.kind = SA2V_RES_VB; res.width = 4096;
               sa2v_gfx_update u; memset(&u, 0, sizeof u); u.bytes = 4u * (1u + rnd(&f) % 512u); u.w = u.bytes; fill(&f, vbuf, u.bytes); u.data = vbuf;
               be->resource_update(c, &res, &u); }
    }
    be->present(c, &f.s);
    be->device_destroy(c);
    if (n_bad) *n_bad = nb;
    return npk;
}

static void test_pkt_thread(void) {
    printf("packet records (draw_packet): direct vs threaded (record + delta runs + whole state per call)\n");
    variant v[12]; int nv; variants(v, &nv);
    const uint32_t ops = getenv("SA2V_GT_OPS") ? (uint32_t)atoi(getenv("SA2V_GT_OPS")) : 30000u;
    for (int mode = 0; mode <= 2; mode++) {
        digest ref; memset(&ref, 0, sizeof ref); sa2v_gfx_backend rb = digest_backend(&ref);
        const uint32_t npk = synth_pkt(&rb, 0xA5A5u + (uint32_t)mode, ops, mode, 0, NULL);
        printf("  post-state %s: %zu calls, %u packet draws\n", mode == 0 ? "without dirty bits" : mode == 1 ? "with dirty bits   " : "mixed             ", ref.n, npk);
        CHECK(npk > 0 && ref.packets == npk);
        for (int i = 0; i < nv; i++) {
            digest g; memset(&g, 0, sizeof g); g.slow = v[i].slow;
            sa2v_gfx_backend in = digest_backend(&g); sa2v_gfx_thread *t;
            sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &v[i].cfg, &t);
            CHECK(t != NULL && tb.draw_packet != NULL);
            synth_pkt(&tb, 0xA5A5u + (uint32_t)mode, ops, mode, 0, NULL);
            sa2v_gfx_thread_fence(t);
            CHECK(same(&ref, &g, v[i].name));
            const sa2v_gfx_thread_stats *s = sa2v_gfx_thread_stats_get(t);
            CHECK(s->packets == npk); CHECK(s->packet_bad == 0);
            if (v[i].cfg.verify) { CHECK(s->verify_mismatch == 0); CHECK(s->packet_incoherent == 0); }
            if (v[i].cfg.ring_kb == 64) CHECK(s->wraps > 0);
            if (mode == 2 && (i == 0 || v[i].cfg.ring_kb == 64)) print_stats(t);
            sa2v_gfx_thread_shutdown(t); digest_free(&g);
        }
        digest_free(&ref);
    }
    /* a backend without draw_packet: the wrapper must not offer it (the front end then draws through the COM path) */
    { digest g; memset(&g, 0, sizeof g); sa2v_gfx_backend in = digest_backend(&g); in.draw_packet = NULL; sa2v_gfx_thread *t;
      sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, NULL, &t); CHECK(t && tb.draw_packet == NULL); sa2v_gfx_thread_shutdown(t); digest_free(&g); }
}

/* a delta larger than half the ring (only a broken caller: real deltas are <= ~8 KB): state record, then the call on the
 * caller's thread once the worker is idle; same digest; counted as malformed */
static void test_pkt_oversized(void) {
    printf("packet record larger than half the ring: direct call\n");
    digest ref, got; memset(&ref, 0, sizeof ref); memset(&got, 0, sizeof got);
    sa2v_gfx_backend rb = digest_backend(&ref), inner = digest_backend(&got);
    sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.ring_kb = 64; cfg.verify = 1;
    sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
    static sa2v_gfx_state s; memset(&s, 0, sizeof s); fe_mark_all(&s);
    static uint8_t blob[40000]; memset(blob, 0x3C, sizeof blob);
    sa2v_pkt_record r; memset(&r, 0, sizeof r); r.vs_id = 2; r.vb_id = 3; r.vb_stride = 24; r.prim = 4; r.count = 9;
    sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd);
    rb.device_create(rb.ctx, &dd); tb.device_create(tb.ctx, &dd);
    pk_write_post(&s, &r, blob, 0, 0);
    for (int i = 0; i < 3; i++) {
        rb.draw_packet(rb.ctx, &s, &r, blob, sizeof blob); tb.draw_packet(tb.ctx, &s, &r, blob, sizeof blob);
        sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = 4; d.prim_count = 3;
        rb.draw(rb.ctx, &s, &d); tb.draw(tb.ctx, &s, &d); fe_clear_dirty(&s);
    }
    sa2v_gfx_thread_fence(t);
    const sa2v_gfx_thread_stats *st = sa2v_gfx_thread_stats_get(t);
    CHECK(st->packet_bad == 3u && st->direct_calls >= 3u && st->packets == 3u);
    CHECK(same(&ref, &got, "40 KB delta through a 64 KB ring"));
    sa2v_gfx_thread_shutdown(t); digest_free(&ref); digest_free(&got);
}

/* negative control (contract C1): every 97th packet names a vertex buffer the front end's state does not hold. Verify mode
 * must count each one (packet_incoherent) and repair the worker's copy afterwards: every call other than those packet draws
 * keeps the direct digest. Without verify the bad record's vb stays in the worker's copy (expected DIFFERENT later). */
static void test_pkt_contract(void) {
    printf("negative control: packets whose record disagrees with the front end's state (C1 broken)\n");
    digest ref; memset(&ref, 0, sizeof ref); sa2v_gfx_backend rb = digest_backend(&ref);
    uint32_t nbad = 0;
    synth_pkt(&rb, 4711, 30000, 0, 97, &nbad);
    for (int verify = 0; verify <= 1; verify++) {
        digest g; memset(&g, 0, sizeof g); sa2v_gfx_backend in = digest_backend(&g);
        sa2v_gfx_thread_cfg c; sa2v_gfx_thread_cfg_default(&c); c.verify = verify; sa2v_gfx_thread *t;
        sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &c, &t);
        synth_pkt(&tb, 4711, 30000, 0, 97, NULL);
        sa2v_gfx_thread_fence(t);
        const sa2v_gfx_thread_stats *s = sa2v_gfx_thread_stats_get(t);
        size_t diff_pkt = 0, diff_other = 0;
        CHECK(ref.n == g.n);
        for (size_t i = 0; i < ref.n && i < g.n; i++) if (ref.d[i] != g.d[i]) { if (ref.k[i] == K_PKT) diff_pkt++; else diff_other++; }
        printf("  verify=%d: %u bad records; differing calls: %zu packet draws, %zu others; incoherent %u, verify mismatches %u\n",
               verify, nbad, diff_pkt, diff_other, s->packet_incoherent, s->verify_mismatch);
        if (verify) { CHECK(s->packet_incoherent == nbad); CHECK(diff_other == 0); CHECK(diff_pkt == nbad); }
        else CHECK(diff_other > 0);
        sa2v_gfx_thread_shutdown(t); digest_free(&g);
    }
    CHECK(nbad > 0);
    digest_free(&ref);
}

/* ----------------------------------------------------------------------------------------- resolved-state equivalence (H-B)
 * rsv: a host model of what the GXM backend RESOLVES for a draw, with the GXM backend's caching structure (sa2v_gfx_gxm.c):
 *   - COM draws: the "same pipeline" fast path g.pc, kept while no VS/PS/RS/DECL/TARGETS dirty bit is set and stride / prim
 *     are unchanged; its textures kept while no TEXTURES bit is set; a clear with dirty state drops it;
 *   - packet draws: a slot per pipe_cache keyed on sa2v_pkt_pipe_key (the same helper the GXM backend uses) + the resource
 *     epoch; textures re-checked per stage against the slot's ids; afterwards g.pc is invalid (C2);
 *   - constants: two programs' staging copies (picked by the resolved vertex shader's parity), refreshed through register-
 *     file generations exactly like sync_consts (incremental from the changed-register masks when the generation follows,
 *     else full; forced after BeginScene / Present); packet masks = dirty masks | delta runs (sa2v_pkt_delta_masks);
 *   - storage (vertex buffer, texture) resolved at apply time: a generation per id, bumped by every update / create / destroy.
 * The digest of a draw is the RESOLVED state: pipeline words, primitive / start / count, stream 0 (vb, its storage
 * generation, offset, stride), per stage 0-3 the texture id + storage generation + the 13 sampler states, and both staged
 * constant arrays (256 VS + 256 PS registers). This is the hash H-C can use in its recorder hash mode (RESULT.md).
 * A COM-path front end and a packet-path front end run the same game-like stream in lockstep; their draw digests must be
 * identical, directly and through the submission thread. Three mutations must each make them differ (test sensitivity). */
#define RSV_IDS 64u
#define RSV_SLOTS 64u
typedef struct { int valid, tex_valid; uint32_t epoch, stride, prim; uint32_t pipe[SA2V_PKT_PIPE_KEYW]; uint32_t tex[4], tid[4]; } rsv_pc;
typedef struct {
    uint32_t gen[RSV_IDS], epoch;
    rsv_pc pc, slot[RSV_SLOTS]; uint32_t key[RSV_SLOTS][SA2V_PKT_PIPE_KEYW];
    float vstage[2][256][4], pstage[2][256][4]; uint32_t vgen, pgen, vsynced[2], psynced[2]; int force;
    int no_c2, key_no_rs;                              /* mutations of the backend side */
    uint32_t slot_hits, slot_misses, fast_hits, draws;
    digest *out;
} rsv;
#define RV(c) ((rsv *)(c))
static void rsv_capture(const sa2v_gfx_state *s, uint32_t prim, uint32_t *w) {
    sa2v_pkt_record z; memset(&z, 0, sizeof z); z.prim = prim; sa2v_pkt_pipe_key(s, &z, 1, w);
}
static void rsv_sync(float (*stage)[4], uint32_t *synced, const float (*regs)[4], const uint32_t *mask, int now, uint32_t gen, int force) {
    if (*synced == gen && !force) return;
    if (!force && now && *synced + 1u == gen) { for (uint32_t k = 0; k < 256u; k++) if (mask[k >> 5] & (1u << (k & 31u))) memcpy(stage[k], regs[k], 16); }
    else memcpy(stage, regs, 256u * 16u);
    *synced = gen;
}
static void rsv_emit(rsv *m, const sa2v_gfx_state *s, const rsv_pc *pc, uint32_t prim, uint32_t start, uint32_t count,
                     const uint32_t *vmask, int vnow, const uint32_t *pmask, int pnow) {
    const int core = (int)(pc->pipe[0] & 1u), pcore = (int)(pc->pipe[1] & 1u);
    rsv_sync(m->vstage[core], &m->vsynced[core], s->vsf, vmask, vnow, m->vgen, m->force);
    rsv_sync(m->pstage[pcore], &m->psynced[pcore], s->psf, pmask, pnow, m->pgen, m->force);
    m->force = 0;
    uint32_t pw[SA2V_PKT_PIPE_KEYW]; memcpy(pw, pc->pipe, sizeof pw); pw[8] = 0;        /* (the packet's own pipe_key is not state) */
    uint64_t h = fnv(1469598103934665603ull, pw, sizeof pw);
    h = h32(h, prim); h = h32(h, start); h = h32(h, count);
    const uint32_t vb = s->stream[0].vb;
    h = h32(h, vb); h = h32(h, vb < RSV_IDS ? m->gen[vb] : 0xFFFFu); h = h32(h, s->stream[0].offset); h = h32(h, s->stream[0].stride);
    for (int i = 0; i < 4; i++) { const uint32_t t = pc->tex[i]; h = h32(h, t); h = h32(h, t < RSV_IDS ? m->gen[t] : 0xFFFFu); h = fnv(h, &s->ss[i][1], 13u * 4u); }
    h = fnv(h, m->vstage[core], sizeof m->vstage[core]); h = fnv(h, m->pstage[pcore], sizeof m->pstage[pcore]);
    m->draws++;
    push(m->out, SA2V_TAP_DRAW, h);
}
static void rsv_draw(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d) {
    rsv *m = RV(c); const uint32_t dirty = s->dirty;
    if (dirty & SA2V_DIRTY_VSF) m->vgen++;
    if (dirty & SA2V_DIRTY_PSF) m->pgen++;
    rsv_pc *pc = &m->pc;
    const int hit = pc->valid && pc->epoch == m->epoch && !(dirty & (SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_RS | SA2V_DIRTY_DECL | SA2V_DIRTY_TARGETS)) &&
                    pc->stride == s->stream[0].stride && pc->prim == d->prim;
    if (hit) m->fast_hits++;
    else { rsv_capture(s, d->prim, pc->pipe); pc->valid = 1; pc->epoch = m->epoch; pc->stride = s->stream[0].stride; pc->prim = d->prim; pc->tex_valid = 0; }
    if (!(hit && pc->tex_valid && !(dirty & SA2V_DIRTY_TEXTURES))) { memcpy(pc->tex, s->tex, sizeof pc->tex); pc->tex_valid = 1; }
    rsv_emit(m, s, pc, d->prim, d->start_vertex, d->prim_count, s->vsf_dirty, (dirty & SA2V_DIRTY_VSF) != 0, s->psf_dirty, (dirty & SA2V_DIRTY_PSF) != 0);
}
static void rsv_draw_packet(void *c, const sa2v_gfx_state *s, const sa2v_pkt_record *r, const void *dl, uint32_t db) {
    rsv *m = RV(c);
    if (!m->no_c2) m->pc.valid = 0;                    /* C2 */
    uint32_t vm[8] = {0}, pm[8] = {0};
    if (s->dirty & SA2V_DIRTY_VSF) memcpy(vm, s->vsf_dirty, sizeof vm);
    if (s->dirty & SA2V_DIRTY_PSF) memcpy(pm, s->psf_dirty, sizeof pm);
    CHECK(sa2v_pkt_delta_check(r, dl, db) == 0);
    sa2v_pkt_delta_masks(r, dl, db, vm, pm);
    uint32_t va = 0, pa = 0; for (int w = 0; w < 8; w++) { va |= vm[w]; pa |= pm[w]; }
    if (va) m->vgen++;
    if (pa) m->pgen++;
    const uint32_t si = r->pipe_cache % RSV_SLOTS;
    rsv_pc *pc = &m->slot[si];
    uint32_t key[SA2V_PKT_PIPE_KEYW]; sa2v_pkt_pipe_key(s, r, 1, key);
    if (m->key_no_rs) memset(key + 9, 0, 15u * 4u);
    if (!r->pipe_cache) pc->valid = 0;
    const int hit = pc->valid && pc->epoch == m->epoch && !memcmp(m->key[si], key, sizeof key);
    if (hit) m->slot_hits++;
    else { m->slot_misses++; memcpy(m->key[si], key, sizeof key); rsv_capture(s, r->prim, pc->pipe); pc->valid = 1; pc->epoch = m->epoch; pc->tex_valid = 0; }
    if (!(hit && pc->tex_valid && !memcmp(pc->tid, s->tex, sizeof pc->tid))) { memcpy(pc->tex, s->tex, sizeof pc->tex); memcpy(pc->tid, s->tex, sizeof pc->tid); pc->tex_valid = 1; }
    rsv_emit(m, s, pc, r->prim, r->start, r->count, vm, va != 0, pm, pa != 0);
    if (!m->no_c2) m->pc.valid = 0;
}
static void rsv_clear(void *c, const sa2v_gfx_state *s, const sa2v_gfx_clear *k) {
    (void)k; rsv *m = RV(c);
    if (s->dirty) m->pc.valid = 0;
    if (s->dirty & SA2V_DIRTY_VSF) m->vgen++;
    if (s->dirty & SA2V_DIRTY_PSF) m->pgen++;
}
static void rsv_force(void *c) { RV(c)->force = 1; }
static void rsv_present(void *c, const sa2v_gfx_state *s) { (void)s; RV(c)->force = 1; }
static void rsv_dev(void *c, const sa2v_gfx_device_desc *d) { (void)d; RV(c)->epoch++; RV(c)->pc.valid = 0; }
static void rsv_void(void *c) { (void)c; }
static void rsv_res(void *c, const sa2v_gfx_resource *r) { rsv *m = RV(c); m->epoch++; if (r->id < RSV_IDS) m->gen[r->id]++; }
static void rsv_upd(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) { (void)u; if (r->id < RSV_IDS) RV(c)->gen[r->id]++; }
static void rsv_draw_up(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    (void)v; (void)vb; (void)ix; (void)ib; rsv_draw(c, s, d);
}
static sa2v_gfx_backend rsv_backend(rsv *m) {
    sa2v_gfx_backend b; memset(&b, 0, sizeof b);
    b.name = "rsv"; b.ctx = m;
    b.device_create = rsv_dev; b.device_reset = rsv_dev; b.device_destroy = rsv_void; b.begin_scene = rsv_force; b.end_scene = rsv_void;
    b.clear = rsv_clear; b.draw = rsv_draw; b.draw_up = rsv_draw_up; b.present = rsv_present;
    b.resource_create = rsv_res; b.resource_update = rsv_upd; b.resource_destroy = rsv_res; b.draw_packet = rsv_draw_packet;
    return b;
}

/* -------- the game-like stream: mesh sets (each = one packet) with STATIC / FRAME / DRAW constant lanes, other COM draws,
 * inherited render-state changes, VB / texture re-uploads, destroy + re-create, clears, frames */
typedef struct {
    sa2v_pkt_record r;
    struct { uint16_t st; uint32_t v; } rs[4];          /* render states the set writes (rs_post) */
    struct { uint8_t stage, type; uint32_t v; } ss[2];  /* sampler states (ss_post) */
    float stat_vs[4][4], stat_ps[1][4];                  /* STATIC lanes: VS c20-c23, PS c0 */
} rsv_set;
enum { L_DRAW = 0, L_FRAME = 4, L_STATIC = 20 };        /* VS lanes: c0-c3 per draw, c4-c7 per frame, c20-c23 static */
typedef struct { sa2v_gfx_state s; } rfe;
static void rf_u(sa2v_gfx_state *s, uint32_t *f, uint32_t v, uint32_t cat, int dirty) { if (*f != v) { *f = v; if (dirty) s->dirty |= cat; } }
static void rf_rs(sa2v_gfx_state *s, uint32_t i, uint32_t v) { if (s->rs[i] != v) { s->rs[i] = v; s->rs_dirty[i >> 5] |= 1u << (i & 31u); s->dirty |= SA2V_DIRTY_RS; } }
static void rf_ss(sa2v_gfx_state *s, uint32_t st, uint32_t ty, uint32_t v) { if (s->ss[st][ty] != v) { s->ss[st][ty] = v; s->ss_dirty[st] |= (uint16_t)(1u << ty); s->dirty |= SA2V_DIRTY_SAMPLERS; } }
static void rf_tex(sa2v_gfx_state *s, uint32_t st, uint32_t id, int dirty) { if (s->tex[st] != id) { s->tex[st] = id; if (dirty) { s->tex_dirty |= (uint16_t)(1u << st); s->dirty |= SA2V_DIRTY_TEXTURES; } } }
static void rf_stream0(sa2v_gfx_state *s, uint32_t vb, uint32_t off, uint32_t stride, int dirty) {
    sa2v_gfx_stream *t = &s->stream[0];
    if (t->vb != vb || t->offset != off || t->stride != stride) { t->vb = vb; t->offset = off; t->stride = stride; if (dirty) { s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS; } }
}
/* writes `count` registers; returns 1 if any changed */
static int rf_consts(sa2v_gfx_state *s, int ps, uint32_t reg, uint32_t count, const float (*v)[4], int dirty) {
    float (*regs)[4] = ps ? s->psf : s->vsf; uint32_t *dm = ps ? s->psf_dirty : s->vsf_dirty; int ch = 0;
    for (uint32_t i = 0; i < count; i++) if (memcmp(regs[reg + i], v[i], 16)) {
        memcpy(regs[reg + i], v[i], 16); ch = 1;
        if (dirty) { dm[(reg + i) >> 5] |= 1u << ((reg + i) & 31u); s->dirty |= ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF; }
    }
    return ch;
}
static int rf_differs(const sa2v_gfx_state *s, int ps, uint32_t reg, uint32_t count, const float (*v)[4]) { return memcmp((ps ? s->psf : s->vsf)[reg], v, 16u * count) != 0; }

/* the COM path for one set: every setter with compare-and-set dirty bits, then DrawPrimitive */
static void rf_set_com(rfe *f, const sa2v_gfx_backend *b, const rsv_set *z, const float (*frame)[4], const float (*drawv)[4]) {
    sa2v_gfx_state *s = &f->s; const sa2v_pkt_record *r = &z->r;
    rf_u(s, &s->vs, r->vs_id, SA2V_DIRTY_VS, 1); rf_u(s, &s->ps, r->ps_id, SA2V_DIRTY_PS, 1); rf_u(s, &s->decl, r->decl_id, SA2V_DIRTY_DECL, 1);
    rf_stream0(s, r->vb_id, r->vb_offset, r->vb_stride, 1);
    for (uint32_t i = 0; i < r->ntex; i++) rf_tex(s, r->tex[i].stage, r->tex[i].tex_id, 1);
    for (int i = 0; i < 4; i++) rf_rs(s, z->rs[i].st, z->rs[i].v);
    for (int i = 0; i < 2; i++) rf_ss(s, z->ss[i].stage, z->ss[i].type, z->ss[i].v);
    rf_consts(s, 0, L_STATIC, 4, z->stat_vs, 1); rf_consts(s, 1, 0, 1, z->stat_ps, 1);
    rf_consts(s, 0, L_FRAME, 4, frame, 1); rf_consts(s, 0, L_DRAW, 4, drawv, 1);
    sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = r->prim; d.start_vertex = r->start; d.prim_count = r->count; d.vertices = r->prim == 4 ? 3u * r->count : r->count + 2u;
    b->draw(b->ctx, s, &d); fe_clear_dirty(s);
}
/* the packet path: rs/ss post-state with dirty bits (not in the record); the record's fields and the constant lanes written
 * into the state with dirty bits (mode 1), without (mode 0: the delta runs name them) or with dirty bits and no delta runs
 * (mode 2). drop: leave one changed lane out of the delta (mode 0): the backend cannot see it (a broken front end). */
static void rf_set_pkt(rfe *f, const sa2v_gfx_backend *b, const rsv_set *z, const float (*frame)[4], const float (*drawv)[4], int mode, int drop) {
    sa2v_gfx_state *s = &f->s; sa2v_pkt_record r = z->r;
    static uint8_t dl[4096]; uint32_t db = 0;
    for (int i = 0; i < 4; i++) rf_rs(s, z->rs[i].st, z->rs[i].v);
    for (int i = 0; i < 2; i++) rf_ss(s, z->ss[i].stage, z->ss[i].type, z->ss[i].v);
    const int wd = mode != 0;
    rf_u(s, &s->vs, r.vs_id, SA2V_DIRTY_VS, wd); rf_u(s, &s->ps, r.ps_id, SA2V_DIRTY_PS, wd); rf_u(s, &s->decl, r.decl_id, SA2V_DIRTY_DECL, wd);
    rf_stream0(s, r.vb_id, r.vb_offset, r.vb_stride, wd);
    for (uint32_t i = 0; i < r.ntex; i++) rf_tex(s, r.tex[i].stage, r.tex[i].tex_id, wd);
    struct { int ps; uint32_t reg, n; const float (*v)[4]; } lanes[4] = { {0, L_DRAW, 4, drawv}, {0, L_FRAME, 4, frame}, {0, L_STATIC, 4, z->stat_vs}, {1, 0, 1, z->stat_ps} };
    r.ndelta_vs = r.ndelta_ps = 0;
    int dropped = 0;
    for (int i = 0; i < 4; i++) {
        if (!rf_differs(s, lanes[i].ps, lanes[i].reg, lanes[i].n, lanes[i].v)) continue;   /* delta = the lanes that changed */
        if (mode != 2 && !(drop && !dropped && mode == 0)) {
            db += sa2v_pkt_delta_put(dl + db, lanes[i].reg, lanes[i].n, lanes[i].v);
            if (lanes[i].ps) r.ndelta_ps++; else r.ndelta_vs++;
        } else if (mode != 2) dropped = 1;
        rf_consts(s, lanes[i].ps, lanes[i].reg, lanes[i].n, lanes[i].v, wd);
    }
    b->draw_packet(b->ctx, s, &r, db ? dl : NULL, db); fe_clear_dirty(s);
}
static void rsv_make_sets(fe *g, rsv_set *z, int n) {
    static const uint16_t rs_pick[6] = { 22, 23, 27, 19, 20, 15 };   /* CULL ZFUNC ALPHABLEND SRCBLEND DESTBLEND ALPHATEST */
    for (int i = 0; i < n; i++) {
        memset(&z[i], 0, sizeof z[i]);
        sa2v_pkt_record *r = &z[i].r;
        r->pipe_cache = (uint32_t)i;                     /* set 0: no slot (resolved every use) */
        r->vs_id = 1u + rnd(g) % 6u; r->ps_id = 1u + rnd(g) % 6u; r->decl_id = 7u + rnd(g) % 3u;
        r->vb_id = 10u + rnd(g) % 6u; r->vb_offset = 16u * (rnd(g) % 8u); r->vb_stride = 24u + 4u * (rnd(g) % 3u);
        r->prim = 4u + rnd(g) % 2u; r->start = rnd(g) % 50u; r->count = 1u + rnd(g) % 200u; r->pipe_key = rnd(g);
        r->ntex = 2; for (int k = 0; k < 2; k++) { r->tex[k].stage = (uint8_t)k; r->tex[k].tex_id = 20u + rnd(g) % 10u; r->tex[k].sampler_key = (uint16_t)rnd(g); }
        for (int k = 0; k < 4; k++) { z[i].rs[k].st = rs_pick[(k + i) % 6]; z[i].rs[k].v = 1u + rnd(g) % 3u; }
        for (int k = 0; k < 2; k++) { z[i].ss[k].stage = (uint8_t)k; z[i].ss[k].type = (uint8_t)(5u + rnd(g) % 3u); z[i].ss[k].v = rnd(g) % 3u; }
        for (int k = 0; k < 4; k++) for (int j = 0; j < 4; j++) z[i].stat_vs[k][j] = (float)(rnd(g) % 9u);
        for (int j = 0; j < 4; j++) z[i].stat_ps[0][j] = (float)(rnd(g) % 5u);
    }
}
/* one stream into backend `pb` with the packet path (packets = 1) or the COM path; drop_every: mutation of the front end */
static void rsv_stream(const sa2v_gfx_backend *pb, int packets, uint32_t seed, uint32_t ops, uint32_t drop_every, uint32_t *npk) {
    static fe g; memset(&g, 0, sizeof g); g.rng = seed;
    static rfe f; memset(&f, 0, sizeof f);
    static rsv_set sets[24]; rsv_make_sets(&g, sets, 24);
    float frame[4][4], drawv[4][4];
    for (int k = 0; k < 4; k++) for (int j = 0; j < 4; j++) frame[k][j] = drawv[k][j] = 0.0f;
    const sa2v_gfx_backend *b = pb; void *c = b->ctx; uint32_t n = 0;
    sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd); dd.width = 960; dd.height = 544;
    b->device_create(c, &dd); fe_mark_all(&f.s); f.s.rt[0] = 1; f.s.ds = 2;
    for (uint32_t i = 0; i < 64; i++) { sa2v_gfx_resource res; memset(&res, 0, sizeof res); res.id = i; res.kind = SA2V_RES_VB; b->resource_create(c, &res); }
    for (uint32_t op = 0; op < ops; op++) {
        const uint32_t r = rnd(&g) % 100u;
        if (r < 60) {                                       /* a mesh set: the same set comes back often (slot hits) */
            const rsv_set *z = &sets[rnd(&g) % 24u];
            if (rnd(&g) % 3u) for (int k = 0; k < 4; k++) drawv[k][rnd(&g) % 4u] = (float)(rnd(&g) % 7u);   /* matrix / UV scroll */
            const int mode = (int)(rnd(&g) % 3u);
            if (packets) { n++; rf_set_pkt(&f, b, z, (const float (*)[4])frame, (const float (*)[4])drawv, mode, drop_every && n % drop_every == 0); }
            else rf_set_com(&f, b, z, (const float (*)[4])frame, (const float (*)[4])drawv);
        } else if (r < 72) {                                /* another COM draw (UI, effects): random state */
            sa2v_gfx_state *s = &f.s; const uint32_t w = rnd(&g) % 6u;
            if (w == 0) rf_u(s, &s->vs, 1u + rnd(&g) % 6u, SA2V_DIRTY_VS, 1);
            if (w == 1) rf_tex(s, rnd(&g) % 4u, 20u + rnd(&g) % 10u, 1);
            if (w == 2) { float v[2][4] = {{(float)(rnd(&g) % 5u), 0, 0, 1}, {1, 2, 3, 4}}; rf_consts(s, 0, 8u + rnd(&g) % 100u, 2, (const float (*)[4])v, 1); }
            if (w == 3) rf_stream0(s, 10u + rnd(&g) % 6u, 0, 24, 1);
            if (w == 4) { float v[1][4] = {{(float)(rnd(&g) % 5u), 0, 0, 1}}; rf_consts(s, 1, 1u + rnd(&g) % 40u, 1, (const float (*)[4])v, 1); }
            sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = 4u + rnd(&g) % 2u; d.prim_count = 1u + rnd(&g) % 50u;
            b->draw(c, s, &d); fe_clear_dirty(s);
        } else if (r < 78) {                                /* inherited: ZWRITE / COLORWRITE (no set writes them) change between uses */
            const uint32_t which = (rnd(&g) & 1u) ? 14u : 168u, v = rnd(&g) % 2u;
            rf_rs(&f.s, which, which == 168u ? (v ? 15u : 7u) : v);
        }
        else if (r < 84) { sa2v_gfx_resource res; memset(&res, 0, sizeof res); res.id = 10u + rnd(&g) % 20u;   /* DISCARD lock / re-upload / lent texture */
                           sa2v_gfx_update u; memset(&u, 0, sizeof u); b->resource_update(c, &res, &u); }
        else if (r < 86) { sa2v_gfx_resource res; memset(&res, 0, sizeof res); res.id = 10u + rnd(&g) % 20u;   /* release + re-create at the same id */
                           b->resource_destroy(c, &res); b->resource_create(c, &res); }
        else if (r < 89) { sa2v_gfx_clear k; memset(&k, 0, sizeof k); k.flags = 3; b->clear(c, &f.s, &k); fe_clear_dirty(&f.s); }
        else if (r < 92) { b->present(c, &f.s); b->begin_scene(c);                                             /* next frame: lights, view */
                           for (int k = 0; k < 4; k++) frame[k][rnd(&g) % 4u] = (float)(rnd(&g) % 11u); }
        else if (r < 95) { float v[1][4] = {{(float)(rnd(&g) % 3u), 1, 1, 1}}; rf_consts(&f.s, 0, L_FRAME + rnd(&g) % 4u, 1, (const float (*)[4])v, 1); }   /* game writes a frame lane itself */
        else fe_mutate(&g);                                 /* (on the generator only: keeps the rng sequences of both paths equal) */
    }
    b->present(c, &f.s);
    if (npk) *npk = n;
}

static void test_pkt_equivalence(void) {
    printf("resolved backend state: COM path vs draw_packet (host model of the GXM backend's caches)\n");
    const uint32_t ops = getenv("SA2V_GT_OPS") ? (uint32_t)atoi(getenv("SA2V_GT_OPS")) : 30000u;
    for (uint32_t seed = 1; seed <= 3; seed++) {
        static rsv ma, mb; digest da, db; memset(&da, 0, sizeof da); memset(&db, 0, sizeof db);
        memset(&ma, 0, sizeof ma); ma.out = &da; memset(&mb, 0, sizeof mb); mb.out = &db;
        sa2v_gfx_backend ba = rsv_backend(&ma), bb = rsv_backend(&mb);
        uint32_t npk = 0;
        rsv_stream(&ba, 0, 0xC0FFEEu * seed, ops, 0, NULL);
        rsv_stream(&bb, 1, 0xC0FFEEu * seed, ops, 0, &npk);
        printf("  seed %u: %u draws (%u packets): COM fast-pipe hits %u | packet run: slot hits %u misses %u, fast-pipe hits %u\n",
               seed, ma.draws, npk, ma.fast_hits, mb.slot_hits, mb.slot_misses, mb.fast_hits);
        CHECK(npk > 0 && mb.slot_hits > 0 && mb.slot_misses > 0);
        CHECK(same(&da, &db, "packet path, direct"));
        for (int verify = 0; verify <= 1; verify++) {
            static rsv mt; digest dt; memset(&dt, 0, sizeof dt); memset(&mt, 0, sizeof mt); mt.out = &dt;
            sa2v_gfx_backend in = rsv_backend(&mt); sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.verify = verify; cfg.ring_kb = 64;
            sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &cfg, &t);
            rsv_stream(&tb, 1, 0xC0FFEEu * seed, ops, 0, NULL);
            sa2v_gfx_thread_fence(t);
            CHECK(same(&da, &dt, verify ? "packet path, submission thread, verify (64 KB ring)" : "packet path, submission thread (64 KB ring)"));
            const sa2v_gfx_thread_stats *st = sa2v_gfx_thread_stats_get(t);
            if (verify) { CHECK(st->verify_mismatch == 0 && st->packet_incoherent == 0); }
            sa2v_gfx_thread_shutdown(t); digest_free(&dt);
        }
        if (seed == 1) {                                    /* each mutation must be caught */
            static const char *what[3] = { "mutation: backend skips the C2 marking (expected DIFFERENT)", "mutation: slot key without the render states (expected DIFFERENT)",
                                           "mutation: front end drops a changed lane from the delta (expected DIFFERENT)" };
            for (int mu = 0; mu < 3; mu++) {
                static rsv mm; digest dm; memset(&dm, 0, sizeof dm); memset(&mm, 0, sizeof mm); mm.out = &dm;
                mm.no_c2 = mu == 0; mm.key_no_rs = mu == 1;
                sa2v_gfx_backend bm = rsv_backend(&mm);
                rsv_stream(&bm, 1, 0xC0FFEEu * seed, ops, mu == 2 ? 50u : 0u, NULL);
                CHECK(!same(&da, &dm, what[mu]));
                digest_free(&dm);
            }
        }
        digest_free(&da); digest_free(&db);
    }
}

/* ----------------------------------------------------------------------------------------- process exit (sa2v_gfx_thread_exit)
 * work/exit-hang/RESULT.md: the exit path must (1) run device_destroy on the worker AFTER every queued call, even with a scene
 * left open, then stop the worker; (2) never wait longer than its timeout when the worker is stuck in a call (12:29 case) or a
 * producer holds the lock while it waits for that stuck worker (main inside Present). A "stall" backend blocks in draw /
 * device_destroy / present until released. */
typedef struct { digest g; volatile int stall_draw, stall_destroy, stall_present, in_stall, calls; } stall_be;
static void stall_until(volatile int *f, stall_be *s) {
    __atomic_store_n(&s->in_stall, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(f, __ATOMIC_ACQUIRE)) sa2v_plat_sleep_us(200);
    __atomic_store_n(&s->in_stall, 0, __ATOMIC_RELEASE);
}
#define IN_STALL(s) __atomic_load_n(&(s).in_stall, __ATOMIC_ACQUIRE)
static void s_draw(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) {
    stall_be *s = (stall_be *)c; if (__atomic_load_n(&s->stall_draw, __ATOMIC_ACQUIRE)) stall_until(&s->stall_draw, s);
    d_draw(&s->g, st, d); __atomic_fetch_add(&s->calls, 1, __ATOMIC_RELEASE);
}
static void s_destroy(void *c) { stall_be *s = (stall_be *)c; if (__atomic_load_n(&s->stall_destroy, __ATOMIC_ACQUIRE)) stall_until(&s->stall_destroy, s); d_dev_destroy(&s->g); __atomic_fetch_add(&s->calls, 1, __ATOMIC_RELEASE); }
static void s_present(void *c, const sa2v_gfx_state *st) { stall_be *s = (stall_be *)c; if (__atomic_load_n(&s->stall_present, __ATOMIC_ACQUIRE)) stall_until(&s->stall_present, s); d_present(&s->g, st); __atomic_fetch_add(&s->calls, 1, __ATOMIC_RELEASE); }
static sa2v_gfx_backend stall_backend(stall_be *s) {
    sa2v_gfx_backend b = digest_backend(&s->g); b.ctx = s;
    b.device_create = NULL; b.device_reset = NULL;   /* (the digest callbacks take the digest; only these three are wrapped) */
    b.begin_scene = NULL; b.end_scene = NULL; b.clear = NULL; b.draw_up = NULL; b.resource_create = NULL; b.resource_update = NULL;
    b.resource_destroy = NULL; b.draw_packet = NULL;
    b.draw = s_draw; b.device_destroy = s_destroy; b.present = s_present;
    return b;
}
typedef struct { sa2v_gfx_backend *tb; sa2v_gfx_state *st; volatile int done; } presenter;
static void presenter_run(void *arg) {   /* "main" inside Present: the second Present waits for the first (frames_ahead 1) */
    presenter *p = (presenter *)arg;
    p->tb->present(p->tb->ctx, p->st); p->tb->present(p->tb->ctx, p->st);
    __atomic_store_n(&p->done, 1, __ATOMIC_RELEASE);
}
static void test_exit(void) {
    printf("process exit (sa2v_gfx_thread_exit):\n");
    static sa2v_gfx_state st; memset(&st, 0, sizeof st);
    sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = 4; d.prim_count = 12;
    {   /* 1: open scene, queued draws, slow worker: everything queued runs, then device_destroy, then the worker stops */
        digest ref, got; memset(&ref, 0, sizeof ref); memset(&got, 0, sizeof got); got.slow = 1;
        sa2v_gfx_backend rb = digest_backend(&ref), inner = digest_backend(&got);
        sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.ring_kb = 64; cfg.batch = 1000;
        sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
        CHECK(t != NULL);
        sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd); dd.width = 960; dd.height = 544;
        rb.device_create(rb.ctx, &dd); tb.device_create(tb.ctx, &dd);
        rb.begin_scene(rb.ctx); tb.begin_scene(tb.ctx);
        for (int i = 0; i < 300; i++) { st.dirty = 1; rb.draw(rb.ctx, &st, &d); tb.draw(tb.ctx, &st, &d); }   /* no end_scene */
        rb.device_destroy(rb.ctx);                         /* what the exit path must add after the queued calls */
        const uint64_t t0 = sa2v_plat_mono_us();
        const int r = sa2v_gfx_thread_exit(t, 2000000u);
        const uint64_t us = sa2v_plat_mono_us() - t0;
        printf("  open scene + 300 queued draws (slow worker): exit -> %d in %.1f ms\n", r, us / 1000.0);
        CHECK(r == 0);
        CHECK(got.n > 0 && got.k[got.n - 1] == SA2V_TAP_DEV_DESTROY);
        CHECK(same(&ref, &got, "exit: queued calls, then device_destroy, nothing after"));
        CHECK(sa2v_gfx_thread_exit(t, 1000u) == -1);       /* a second call: no worker any more */
        digest_free(&ref); digest_free(&got);              /* (t and its ring are left: the process exits next) */
    }
    {   /* 2: worker stuck inside a draw -> 2 (queue not drained) after the timeout, not later; it finishes once released */
        static stall_be s; memset(&s, 0, sizeof s); s.stall_draw = 1;
        sa2v_gfx_backend inner = stall_backend(&s);
        sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.batch = 1;   /* (wake the worker at each record) */
        sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
        st.dirty = 1; tb.draw(tb.ctx, &st, &d); tb.draw(tb.ctx, &st, &d);
        for (int i = 0; i < 2000 && !IN_STALL(s); i++) sa2v_plat_sleep_us(1000);
        CHECK(IN_STALL(s));
        const uint64_t t0 = sa2v_plat_mono_us();
        const int r = sa2v_gfx_thread_exit(t, 200000u);
        const uint64_t us = sa2v_plat_mono_us() - t0;
        printf("  worker stuck in a draw: exit -> %d in %.1f ms (timeout 200 ms)\n", r, us / 1000.0);
        CHECK(r == 2); CHECK(us >= 200000u && us < 600000u);
        __atomic_store_n(&s.stall_draw, 0, __ATOMIC_RELEASE);
        for (int i = 0; i < 2000 && __atomic_load_n(&s.calls, __ATOMIC_ACQUIRE) < 2; i++) sa2v_plat_sleep_us(1000);
        CHECK(__atomic_load_n(&s.calls, __ATOMIC_ACQUIRE) == 2 && s.g.n == 2);
        digest_free(&s.g);
    }
    {   /* 3: worker stuck inside device_destroy (GPU never idle: sceGxmFinish does not return) -> 3 after the timeout */
        static stall_be s; memset(&s, 0, sizeof s); s.stall_destroy = 1;
        sa2v_gfx_backend inner = stall_backend(&s);
        sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg);
        sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
        st.dirty = 1; tb.draw(tb.ctx, &st, &d);
        const uint64_t t0 = sa2v_plat_mono_us();
        const int r = sa2v_gfx_thread_exit(t, 200000u);
        const uint64_t us = sa2v_plat_mono_us() - t0;
        printf("  worker stuck in device_destroy: exit -> %d in %.1f ms (timeout 200 ms)\n", r, us / 1000.0);
        CHECK(r == 3); CHECK(us >= 200000u && us < 600000u); CHECK(IN_STALL(s));
        __atomic_store_n(&s.stall_destroy, 0, __ATOMIC_RELEASE);
        for (int i = 0; i < 2000 && __atomic_load_n(&s.calls, __ATOMIC_ACQUIRE) < 2; i++) sa2v_plat_sleep_us(1000);
        CHECK(__atomic_load_n(&s.calls, __ATOMIC_ACQUIRE) == 2);   /* draw + the late device_destroy */
        sa2v_plat_sleep_us(20000);                        /* (the worker leaves on R_QUIT before digest_free) */
        digest_free(&s.g);
    }
    {   /* 4: "main" waits inside Present for a stuck worker, holding the producer lock -> 1 after the timeout */
        static stall_be s; memset(&s, 0, sizeof s); s.stall_present = 1;
        sa2v_gfx_backend inner = stall_backend(&s);
        sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.frames_ahead = 1;
        sa2v_gfx_thread *t; static sa2v_gfx_backend tb; tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
        static presenter p; p.tb = &tb; p.st = &st; p.done = 0;
        CHECK(sa2v_plat_thread_create(presenter_run, &p, 256u << 10, "exit_presenter") == 0);
        for (int i = 0; i < 2000 && !IN_STALL(s); i++) sa2v_plat_sleep_us(1000);
        CHECK(IN_STALL(s));
        sa2v_plat_sleep_us(20000);                        /* the presenter is now in its second Present's wait */
        const uint64_t t0 = sa2v_plat_mono_us();
        const int r = sa2v_gfx_thread_exit(t, 200000u);
        const uint64_t us = sa2v_plat_mono_us() - t0;
        printf("  producer holds the lock waiting for a stuck worker: exit -> %d in %.1f ms (timeout 200 ms)\n", r, us / 1000.0);
        CHECK(r == 1); CHECK(us >= 200000u && us < 600000u); CHECK(!__atomic_load_n(&p.done, __ATOMIC_ACQUIRE));
        __atomic_store_n(&s.stall_present, 0, __ATOMIC_RELEASE);
        for (int i = 0; i < 2000 && !__atomic_load_n(&p.done, __ATOMIC_ACQUIRE); i++) sa2v_plat_sleep_us(1000);
        CHECK(__atomic_load_n(&p.done, __ATOMIC_ACQUIRE));
        /* the presenter has left: now the exit gets the lock and completes (the realistic case: main parks after Present) */
        const int r2 = sa2v_gfx_thread_exit(t, 2000000u);
        printf("  same, after the presenter returned: exit -> %d\n", r2);
        CHECK(r2 == 0); CHECK(s.g.n == 3 && s.g.k[2] == SA2V_TAP_DEV_DESTROY);
        digest_free(&s.g);
    }
}

/* ----------------------------------------------------------------------------------------- dfast (ce60-offload) */
extern int sa2v_gfx_dfast_mut;
static uint32_t dfast_rng = 12345u;
static uint32_t dfr(void) { dfast_rng = dfast_rng * 1664525u + 1013904223u; return dfast_rng >> 8; }
static int dfast_round(int mut, uint32_t *elig, uint32_t *bad) {
    sa2v_gfx_dfast_mut = mut; *elig = 0; *bad = 0;
    static sa2v_gfx_state st; static uint32_t a[SA2V_GFX_DELTA_MAX / 4u], b[SA2V_GFX_DELTA_MAX / 4u];
    for (int it = 0; it < 200000; it++) {
        uint32_t *w = (uint32_t *)(void *)&st; for (unsigned i = 0; i < sizeof st / 4u; i++) w[i] = dfr();
        memset(st.rs_dirty, 0, sizeof st.rs_dirty); memset(st.ss_dirty, 0, sizeof st.ss_dirty); memset(st.vsf_dirty, 0, sizeof st.vsf_dirty);
        memset(st.psf_dirty, 0, sizeof st.psf_dirty); st.vsi_dirty = st.psi_dirty = st.vsb_dirty = st.psb_dirty = 0;
        const uint32_t k = dfr() % 8u;
        uint32_t c = 0;
        if (k & 1) { c |= SA2V_DIRTY_STREAMS; st.stream_dirty = (uint16_t)((dfr() % 6u) ? 1u : (1u << (dfr() % 16u)) | ((dfr() & 1) ? 1u : 0u)); }
        if (k & 2) { c |= SA2V_DIRTY_TEXTURES; st.tex_dirty = (uint16_t)((dfr() % 6u) ? 1u : (1u << (dfr() % 16u))); }
        if (k & 4) { c |= SA2V_DIRTY_SAMPLERS; st.ss_dirty[0] = (uint16_t)(dfr() & 0x3FFEu); if (!(dfr() % 6u)) st.ss_dirty[1 + dfr() % 15u] = (uint16_t)(2u << (dfr() % 12u)); }
        if (!(dfr() % 8u)) c |= 1u << (dfr() % 14u);        /* sometimes another category (not eligible) */
        if (c & SA2V_DIRTY_RS) st.rs_dirty[dfr() % 8u] = 1u << (dfr() % 32u);
        if (c & SA2V_DIRTY_VSF) st.vsf_dirty[dfr() % 8u] = 1u << (dfr() % 32u);
        if (c & SA2V_DIRTY_PSF) st.psf_dirty[dfr() % 8u] = 1u << (dfr() % 32u);
        if (c & SA2V_DIRTY_STREAMS && !st.stream_dirty) st.stream_dirty = 1u;
        if (c & SA2V_DIRTY_TEXTURES && !st.tex_dirty) st.tex_dirty = 1u;
        if (c & SA2V_DIRTY_INTBOOL) st.vsb_dirty = 1u;
        if (!(c & SA2V_DIRTY_STREAMS)) st.stream_dirty = 0;
        if (!(c & SA2V_DIRTY_TEXTURES)) st.tex_dirty = 0;
        st.dirty = c;
        const uint32_t n = sa2v_gfx_delta_small(&st, a);
        if (!n) continue;
        (*elig)++;
        const uint32_t m = sa2v_gfx_delta_enc2(&st, 0, b);
        if (n != m || memcmp(a, b, n)) (*bad)++;
    }
    sa2v_gfx_dfast_mut = 0;
    return 0;
}
static void test_dfast(void) {
    printf("dfast: small-pattern delta == delta_enc2 bytes (random states)\n");
    uint32_t e, bad;
    dfast_round(0, &e, &bad); printf("  eligible %u of 200000, different %u\n", e, bad); CHECK(e > 20000u); CHECK(bad == 0);
    dfast_round(1, &e, &bad); printf("  mutant 1 (no sampler summary word): different %u\n", bad); CHECK(bad > 0);
    dfast_round(2, &e, &bad); printf("  mutant 2 (any single stream as stream 0): different %u\n", bad); CHECK(bad > 0);
}

/* ----------------------------------------------------------------------------------------- gxm_plock (owner fast path) */
typedef struct { sa2v_gfx_thread *t; volatile int stop, fences, setp; } plock_other;
static void plock_other_run(void *arg) {   /* another thread: fences while the owner streams draws */
    plock_other *o = (plock_other *)arg;
    __atomic_store_n(&o->setp, sa2v_gfx_thread_set_plock(o->t, 0), __ATOMIC_RELEASE);   /* refused: not the owner */
    while (!__atomic_load_n(&o->stop, __ATOMIC_ACQUIRE)) { sa2v_gfx_thread_fence(o->t); __atomic_fetch_add(&o->fences, 1, __ATOMIC_RELAXED); sa2v_plat_sleep_us(200); }
}
extern void *(*sa2v_gfx_wait_begin)(void); extern void (*sa2v_gfx_wait_end)(void *token);
static sa2v_gfx_thread *plock_wb_t; static int plock_wb_n, plock_wb_held; static uint32_t plock_wb_rel;
static void *plock_wb_begin(void) {   /* test 5: the block hook called inside pwait (as the runtime lock's retake would) */
    const uint32_t r0 = sa2v_gfx_thread_stats_get(plock_wb_t)->plock_block_rel;
    sa2v_gfx_thread_owner_release(plock_wb_t);
    plock_wb_rel += sa2v_gfx_thread_stats_get(plock_wb_t)->plock_block_rel - r0;
    plock_wb_held = sa2v_gfx_thread_lock_busy(plock_wb_t); plock_wb_n++;
    return NULL;
}
static void plock_wb_end(void *k) { (void)k; }
typedef struct { stall_be *s; } plock_unstall;
static void plock_unstall_run(void *arg) { plock_unstall *u = (plock_unstall *)arg; sa2v_plat_sleep_us(50000); __atomic_store_n(&u->s->stall_draw, 0, __ATOMIC_RELEASE); }
typedef struct { sa2v_gfx_thread *t; volatile int r, done; } plock_exiter;
static void plock_exit_run(void *arg) { plock_exiter *e = (plock_exiter *)arg; __atomic_store_n(&e->r, sa2v_gfx_thread_exit(e->t, 200000u), __ATOMIC_RELEASE); __atomic_store_n(&e->done, 1, __ATOMIC_RELEASE); }
static void test_plock(void) {
    printf("gxm_plock: owner fast path with other threads\n");
    static sa2v_gfx_state st; memset(&st, 0, sizeof st);
    sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = 4; d.prim_count = 12;
    {   /* 1: the owner streams 20 frames x 400 draws; another thread fences every 0.2 ms: same calls, lock handed over */
        digest ref, got; memset(&ref, 0, sizeof ref); memset(&got, 0, sizeof got);
        sa2v_gfx_backend rb = digest_backend(&ref), inner = digest_backend(&got);
        sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.plock = 1; cfg.delta_v2 = 1;
        sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
        CHECK(t != NULL);
        rb.present(rb.ctx, &st); tb.present(tb.ctx, &st);  /* the first Present makes this thread the owner */
        static plock_other o; o.t = t; o.stop = 0; o.fences = 0; o.setp = 99;
        CHECK(sa2v_plat_thread_create(plock_other_run, &o, 256u << 10, "plock_other") == 0);
        for (int f = 0; f < 20; f++) {
            for (int i = 0; i < 400; i++) { d.prim_count = 1u + (uint32_t)(f * 400 + i) % 500u; st.dirty = 1; rb.draw(rb.ctx, &st, &d); tb.draw(tb.ctx, &st, &d); }
            rb.present(rb.ctx, &st); tb.present(tb.ctx, &st);
            sa2v_plat_sleep_us(300);
        }
        __atomic_store_n(&o.stop, 1, __ATOMIC_RELEASE);
        for (int i = 0; i < 2000 && __atomic_load_n(&o.fences, __ATOMIC_RELAXED) == 0; i++) sa2v_plat_sleep_us(1000);
        sa2v_plat_sleep_us(5000);
        sa2v_gfx_thread_fence(t);
        const sa2v_gfx_thread_stats *x = sa2v_gfx_thread_stats_get(t);
        const int nf = __atomic_load_n(&o.fences, __ATOMIC_ACQUIRE), sp = __atomic_load_n(&o.setp, __ATOMIC_ACQUIRE);
        printf("  owner 8000 draws + 21 presents, other thread %d fences: fast %u owner acq %u foreign %u handoffs %u\n", nf, x->plock_fast, x->plock_owner_acq, x->plock_foreign, x->plock_handoffs);
        CHECK(sp == -1); CHECK(nf > 0); CHECK(x->plock_foreign > 0); CHECK(x->plock_fast > 2000u);   /* timing-dependent (TSan: more handoffs) */
        CHECK(same(&ref, &got, "plock 1 with a fencing thread: calls"));
        CHECK(sa2v_gfx_thread_set_plock(t, 0) == 0);       /* the owner may switch (live A/B) ... */
        st.dirty = 1; rb.draw(rb.ctx, &st, &d); tb.draw(tb.ctx, &st, &d);
        CHECK(sa2v_gfx_thread_set_plock(t, 1) == 0);       /* ... and back */
        st.dirty = 1; rb.draw(rb.ctx, &st, &d); tb.draw(tb.ctx, &st, &d);
        sa2v_gfx_thread_fence(t);
        CHECK(same(&ref, &got, "plock 1 -> 0 -> 1 between calls"));
        print_stats(t);
        sa2v_gfx_thread_shutdown(t); digest_free(&ref); digest_free(&got);
    }
    {   /* 2: exit from another thread while the owner keeps the lock and does not call: timeout (1); after the owner's
         * release (the park hook) the exit completes (0) */
        digest got; memset(&got, 0, sizeof got);
        sa2v_gfx_backend inner = digest_backend(&got);
        sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.plock = 1;
        sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
        tb.present(tb.ctx, &st);
        st.dirty = 1; tb.draw(tb.ctx, &st, &d);            /* the owner now keeps the lock */
        static plock_exiter e; e.t = t; e.r = -9; e.done = 0;
        CHECK(sa2v_plat_thread_create(plock_exit_run, &e, 256u << 10, "plock_exit") == 0);
        for (int i = 0; i < 2000 && !__atomic_load_n(&e.done, __ATOMIC_ACQUIRE); i++) sa2v_plat_sleep_us(1000);
        { const int er = __atomic_load_n(&e.r, __ATOMIC_ACQUIRE); printf("  exit from another thread, owner keeps the lock and is idle: exit -> %d\n", er); CHECK(er == 1); }
        sa2v_gfx_thread_owner_release(t);                  /* what the park hook does */
        e.r = -9; e.done = 0;
        CHECK(sa2v_plat_thread_create(plock_exit_run, &e, 256u << 10, "plock_exit2") == 0);
        for (int i = 0; i < 2000 && !__atomic_load_n(&e.done, __ATOMIC_ACQUIRE); i++) sa2v_plat_sleep_us(1000);
        { const int er = __atomic_load_n(&e.r, __ATOMIC_ACQUIRE); printf("  same after owner_release: exit -> %d\n", er); CHECK(er == 0); } CHECK(got.n > 0 && got.k[got.n - 1] == SA2V_TAP_DEV_DESTROY);
        digest_free(&got);
    }
    {   /* 3: exit on the owner itself while it keeps the lock -> 0 */
        digest got; memset(&got, 0, sizeof got);
        sa2v_gfx_backend inner = digest_backend(&got);
        sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.plock = 1;
        sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
        tb.present(tb.ctx, &st); st.dirty = 1; tb.draw(tb.ctx, &st, &d);
        const int r = sa2v_gfx_thread_exit(t, 200000u);
        printf("  exit on the owner while it keeps the lock: exit -> %d\n", r);
        CHECK(r == 0);
        digest_free(&got);
    }
    {   /* 4: the Vita freeze (neon25b-plock1-ng): the owner keeps the lock and then BLOCKS waiting for a loader thread whose
         * D3DX call needs the producer lock. Without a release the loader cannot finish (shown with a timeout); with the
         * sched block hook (sa2v_gfx_thread_owner_release before the owner sleeps) it does, and its record goes through. */
        digest got; memset(&got, 0, sizeof got);
        sa2v_gfx_backend inner = digest_backend(&got);
        sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.plock = 1;
        sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
        tb.present(tb.ctx, &st); st.dirty = 1; tb.draw(tb.ctx, &st, &d);   /* the owner keeps the lock */
        static plock_other o; o.t = t; o.stop = 0; o.fences = 0; o.setp = 99;   /* the "loader": a lock-taking call (fence) */
        CHECK(sa2v_plat_thread_create(plock_other_run, &o, 256u << 10, "plock_loader") == 0);
        sa2v_plat_sleep_us(100000);
        const int before = __atomic_load_n(&o.fences, __ATOMIC_ACQUIRE);
        const uint32_t rel0 = sa2v_gfx_thread_stats_get(t)->plock_block_rel;
        sa2v_gfx_thread_owner_release(t);                  /* what the sched block hook does before the owner sleeps */
        for (int i = 0; i < 2000 && __atomic_load_n(&o.fences, __ATOMIC_ACQUIRE) == 0; i++) sa2v_plat_sleep_us(1000);
        const int after = __atomic_load_n(&o.fences, __ATOMIC_ACQUIRE);
        printf("  owner keeps the lock and blocks: loader calls in 100 ms %d; after the block-hook release %d (block_rel %u)\n", before, after,
               sa2v_gfx_thread_stats_get(t)->plock_block_rel - rel0);
        CHECK(before == 0); CHECK(after > 0); CHECK(sa2v_gfx_thread_stats_get(t)->plock_block_rel == rel0 + 1u);
        __atomic_store_n(&o.stop, 1, __ATOMIC_RELEASE); sa2v_plat_sleep_us(5000);
        st.dirty = 1; tb.draw(tb.ctx, &st, &d);            /* the owner takes it again at its next call */
        sa2v_gfx_thread_fence(t);
        CHECK(got.n > 0);
        sa2v_gfx_thread_shutdown(t); digest_free(&got);
    }
    {   /* 5: inside a producer call the hook must NOT drop the lock: pwait's rl_wait_release hooks (wait_begin / the runtime
         * lock retake) run under it. A fence on the owner with a stalled worker reaches sa2v_gfx_wait_begin; the hook called
         * there must leave block_rel unchanged and the lock held (a foreign fencer stays out until the owner's call ends). */
        static stall_be sb; memset(&sb, 0, sizeof sb);
        sa2v_gfx_backend inner = stall_backend(&sb);
        sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.plock = 1;
        sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&inner, &cfg, &t);
        tb.present(tb.ctx, &st);
        plock_wb_t = t; plock_wb_n = 0; plock_wb_rel = 0;
        __atomic_store_n(&sb.stall_draw, 1, __ATOMIC_RELEASE);
        st.dirty = 1; tb.draw(tb.ctx, &st, &d);
        for (int i = 0; i < 2000 && !IN_STALL(sb); i++) sa2v_plat_sleep_us(1000);
        sa2v_gfx_wait_begin = plock_wb_begin; sa2v_gfx_wait_end = plock_wb_end;
        static plock_unstall u; u.s = &sb; CHECK(sa2v_plat_thread_create(plock_unstall_run, &u, 256u << 10, "plock_unstall") == 0);
        sa2v_gfx_thread_fence(t);                          /* waits in pwait: wait_begin runs the hook inside the call */
        sa2v_gfx_wait_begin = NULL; sa2v_gfx_wait_end = NULL;
        printf("  hook inside a producer call (pwait): wait_begin calls %d, released there %u, lock held there %d\n", plock_wb_n, plock_wb_rel, plock_wb_held);
        CHECK(plock_wb_n > 0); CHECK(plock_wb_rel == 0); CHECK(plock_wb_held == 1);
        sa2v_gfx_thread_shutdown(t); digest_free(&sb.g);
    }
}


/* ----------------------------------------------------------------------------------------- rq_up (placed UP data) */
extern volatile int sa2v_gt_rq_up;
extern uint32_t sa2v_rq_up_n[16];
#define UPS 131072u
typedef struct {
    uint8_t ring[4 * UPS];
    uint32_t n_copy, n_placed, n_present, splits[8], nsplit;
    struct { uint32_t voff, ioff, vb, ib, mx, slice; uint64_t hv; } pl[16];
    uint32_t copy_vb[16];
} upmock;
static upmock UM;
static int um_ring(void *c, uint8_t **b, uint32_t *sl, uint32_t *ns) { (void)c; *b = UM.ring; *sl = UPS; *ns = 4; return 1; }
static void um_split(void *c, uint32_t sp) { (void)c; if (UM.nsplit < 8) UM.splits[UM.nsplit++] = sp; }
static void um_draw_up(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    (void)c; (void)s; (void)d; (void)v; (void)ix; (void)ib; if (UM.n_copy < 16) UM.copy_vb[UM.n_copy] = vb; UM.n_copy++;
}
static void um_placed(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d, uint32_t vo, uint32_t vb, uint32_t io, uint32_t ib, uint32_t mx) {
    (void)c; (void)s; (void)d;
    if (UM.n_placed < 16) { UM.pl[UM.n_placed].voff = vo; UM.pl[UM.n_placed].ioff = io; UM.pl[UM.n_placed].vb = vb; UM.pl[UM.n_placed].ib = ib; UM.pl[UM.n_placed].mx = mx;
                            UM.pl[UM.n_placed].slice = vo / UPS; UM.pl[UM.n_placed].hv = fnv(1469598103934665603ull, UM.ring + vo, vb); }
    UM.n_placed++;
}
static void um_present(void *c, const sa2v_gfx_state *s) { (void)c; (void)s; UM.n_present++; }
static void um_nop_dev(void *c, const sa2v_gfx_device_desc *d) { (void)c; (void)d; }
static void test_up_placed(void) {
    printf("rq_up: the producer places UP data in the backend's frame ring (slice = frame %% 4), fallbacks, split, verify\n");
    memset(&UM, 0, sizeof UM);
    sa2v_gfx_backend in; memset(&in, 0, sizeof in); in.name = "upmock"; in.device_create = um_nop_dev; in.draw_up = um_draw_up; in.present = um_present;
    in.up_ring = um_ring; in.up_split = um_split; in.draw_up_placed = um_placed;
    sa2v_gfx_thread_cfg c; sa2v_gfx_thread_cfg_default(&c); sa2v_gfx_thread *t;
    sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &c, &t);
    sa2v_gfx_state st; memset(&st, 0, sizeof st);
    sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd);
    tb.device_create(tb.ctx, &dd);
    memset(sa2v_rq_up_n, 0, sizeof sa2v_rq_up_n);
    uint8_t vtx[600]; uint16_t idx[6] = {0, 1, 2, 2, 1, 3};
    for (unsigned i = 0; i < sizeof vtx; i++) vtx[i] = (uint8_t)(i * 7 + 3);
    sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.up = 1; d.prim = 4; d.prim_count = 2; d.stride = 24; d.vertices = 4; d.indexed = 1; d.index_format = 101;
    sa2v_gt_rq_up = 3;
    tb.draw_up(tb.ctx, &st, &d, vtx, 96, idx, 12);                 /* frame 0: mode not applied yet: the copy path */
    tb.present(tb.ctx, &st);                                       /* frame 1 is placed */
    tb.draw_up(tb.ctx, &st, &d, vtx, 96, idx, 12);                 /* indexed, placed */
    sa2v_gfx_draw dn = d; dn.indexed = 0; dn.prim = 5; dn.prim_count = 2;
    tb.draw_up(tb.ctx, &st, &dn, vtx, 96, NULL, 0);                /* non-indexed, placed */
    sa2v_gfx_draw dl = d; dl.indexed = 0; dl.prim = 3; dl.prim_count = 3;
    tb.draw_up(tb.ctx, &st, &dl, vtx, 96, NULL, 0);                /* line strip: copy path */
    static uint8_t big[100000];
    tb.draw_up(tb.ctx, &st, &dn, big, sizeof big, NULL, 0);        /* does not fit the producer's part: copy path */
    sa2v_gfx_draw db = d; uint16_t bad[6] = {0, 1, 2, 2, 1, 900};
    tb.draw_up(tb.ctx, &st, &db, vtx, 96, bad, 12);                /* index beyond the vertices: placed with mx = 900 (the backend refuses it, as before) */
    tb.present(tb.ctx, &st);
    sa2v_gfx_thread_fence(t);
    CHECK(UM.n_copy == 3 && UM.n_placed == 3);
    CHECK(UM.nsplit == 2 && UM.splits[0] != 0 && UM.splits[1] != 0 && UM.splits[0] == UM.splits[1]);
    CHECK(UM.pl[0].slice == 1 && UM.pl[1].slice == 1 && UM.pl[2].slice == 1);
    CHECK(UM.pl[0].ib == 12 && UM.pl[0].mx == 3 && UM.pl[0].ioff == UM.pl[0].voff + 96 && UM.pl[1].ib == 0 && UM.pl[2].mx == 900);
    CHECK(UM.pl[0].voff % 16 == 0 && UM.pl[1].voff == UM.pl[0].ioff + 16 && UM.pl[0].hv == fnv(1469598103934665603ull, vtx, 96));
    CHECK(!memcmp(UM.ring + UM.pl[0].ioff, idx, 12));
    CHECK(UM.copy_vb[1] == 96 && UM.copy_vb[2] == sizeof big);
    CHECK(sa2v_rq_up_n[11] == 1 && sa2v_rq_up_n[12] == 0 && sa2v_rq_up_n[15] == 96 + 12 + 96 + 96 + 12);
    /* frame 2 (slice 2): verify mode places AND copies; mismatches 0 */
    sa2v_gt_rq_up = 7; tb.present(tb.ctx, &st);                    /* frame 3: mode 7 (the Present above applied mode 3 to frame 2 = nothing recorded) */
    tb.draw_up(tb.ctx, &st, &d, vtx, 96, idx, 12);
    tb.present(tb.ctx, &st);
    sa2v_gfx_thread_fence(t);
    CHECK(UM.n_placed == 4 && UM.pl[3].slice == 3 && sa2v_rq_up_n[13] == 0);
    /* off again: the Present after the mode change carries split 0, the next frame is copied */
    sa2v_gt_rq_up = 0; tb.present(tb.ctx, &st);
    tb.draw_up(tb.ctx, &st, &d, vtx, 96, idx, 12);
    tb.present(tb.ctx, &st);
    sa2v_gfx_thread_fence(t);
    CHECK(UM.n_placed == 4 && UM.n_copy == 4 && UM.splits[UM.nsplit - 1] == 0);
    sa2v_gfx_thread_shutdown(t);
}

/* native-mt L1: job sub-streams + splice (sa2v_gfx_thread.h "Job sub-streams"). The reference is ONE producer issuing, in stream order: the main
 * calls, and at each splice point the group's draws with the group's own state (a copy of the main state taken at the POST, all dirty at its
 * first draw: C-J1), then the main state all dirty (C-J2). The threaded run builds each group on a second thread while the main producer goes on,
 * and splices it later; every inner call digest (draw descriptor + the WHOLE state incl. dirty masks) must be identical.
 * SA2V_GT_SPLICE_MUT=1/2/3: the mutants of sa2v_gfx_splice_mut (2 also skips the test's own mark-all: no resync at all) must FAIL. */
#include <pthread.h>
typedef struct { fe j, j0; uint32_t k; sa2v_gfx_job *job; const sa2v_gfx_backend *direct; int v2; uint32_t slow_us, bad; } sp_group;
static uint32_t sp_icount(uint32_t prim, uint32_t c) { switch (prim) { case 1: return c; case 2: return 2 * c; case 3: return c + 1; case 4: return 3 * c; case 5: case 6: return c + 2; } return 0; }
/* native-mt E: one random UP draw (lists / strips / fans / lines, indexed 16 / 32 bit with now and then an index past the vertices) */
static void sp_up(fe *f, const sa2v_gfx_backend *direct, sa2v_gfx_job *job, uint32_t *bad) {
    uint8_t v[2048] __attribute__((aligned(16))); uint8_t ix[1024] __attribute__((aligned(16)));
    sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.up = 1;
    static const uint32_t strides[3] = { 16, 24, 32 };
    d.stride = strides[rnd(f) % 3u]; d.prim = 1u + rnd(f) % 6u; d.prim_count = 1u + rnd(f) % 20u;
    uint32_t vb, ib = 0; const void *ip = NULL;
    if (rnd(f) & 1u) {
        d.indexed = 1; d.index_format = (rnd(f) & 1u) ? 101u : 102u; d.vertices = 3u + rnd(f) % 60u; vb = d.vertices * d.stride;
        const uint32_t ni = sp_icount(d.prim, d.prim_count), w = d.index_format == 101u ? 2u : 4u; ib = ni * w;
        for (uint32_t i = 0; i < ni; i++) { uint32_t x = rnd(f) % (rnd(f) % 30u ? d.vertices : 5000u); if (w == 2u) { uint16_t h = (uint16_t)x; memcpy(ix + 2u * i, &h, 2); } else memcpy(ix + 4u * i, &x, 4); }
        ip = ix;
    } else { d.vertices = sp_icount(d.prim, d.prim_count); vb = d.vertices * d.stride; }
    for (uint32_t i = 0; i < vb; i++) v[i] = (uint8_t)rnd(f);
    if (direct) direct->draw_up(direct->ctx, &f->s, &d, v, vb, ip, ib);
    else if (!sa2v_gfx_job_draw_up(job, &f->s, &d, v, vb, ip, ib)) (*bad)++;
}
static int sp_with_up;            /* the groups and the main stream carry UP draws */
static void sp_group_run(sp_group *g) {          /* the group's draws: into the job (threaded) or straight into the backend (reference) */
    fe_mark_all(&g->j.s);
    for (uint32_t i = 0; i < g->k; i++) {
        for (uint32_t m = rnd(&g->j) % 4u; m; m--) fe_mutate(&g->j);
        if (sp_with_up && rnd(&g->j) % 3u == 0) { sp_up(&g->j, g->direct, g->job, &g->bad); fe_clear_dirty(&g->j.s); continue; }
        sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = 1u + rnd(&g->j) % 6u; d.prim_count = 1u + rnd(&g->j) % 500u; d.indexed = rnd(&g->j) & 1u;
        if (d.indexed) { d.start_index = rnd(&g->j) % 64u; d.min_vertex = rnd(&g->j) % 8u; } else d.start_vertex = rnd(&g->j) % 99u;
        d.vertices = 3u + rnd(&g->j) % 900u;
        if (g->direct) g->direct->draw(g->direct->ctx, &g->j.s, &d); else if (!sa2v_gfx_job_draw(g->job, &g->j.s, &d)) g->bad++;   /* (no CHECK on the job thread: its counters are the main thread's) */
        fe_clear_dirty(&g->j.s);
    }
}
static void *sp_thread(void *a) { sp_group *g = (sp_group *)a; if (g->slow_us) sa2v_plat_sleep_us(g->slow_us); sp_group_run(g); sa2v_gfx_job_finish(g->job, 1); return NULL; }
static uint32_t sp_arena, sp_refused;   /* native-mt E: arena bytes asked for at each post (0 = none); splices refused (C-J5) -> drawn inline */
static void sp_place(const sa2v_gfx_backend *be, sa2v_gfx_thread *t, sp_group *g, sa2v_gfx_job *job) {
    if (!t) { g->direct = be; sp_group_run(g); return; }
    if (sa2v_gfx_thread_splice(t, job)) return;
    static sp_group tmp; tmp = *g; tmp.j = g->j0; tmp.direct = be; tmp.job = NULL;   /* refused: the caller draws the group inline, from its post state */
    sp_group_run(&tmp); sp_refused++;
}
static void sp_stream(const sa2v_gfx_backend *be, sa2v_gfx_thread *t, uint32_t seed, uint32_t ops, int v2, uint32_t slow_us, int skip_mark) {
    static fe f; memset(&f, 0, sizeof f); f.rng = seed;
    void *c = be->ctx;
    sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd); dd.width = 640; dd.height = 480;
    be->device_create(c, &dd); fe_mark_all(&f.s);
    static uint8_t jbuf[2][256u << 10]; static sa2v_gfx_job job[2]; static sp_group grp[2]; pthread_t th[2]; int live[2] = { 0, 0 };
    uint32_t due[2] = { 0, 0 };
    for (int q = 0; q < 2; q++) sa2v_gfx_job_init(&job[q], jbuf[q], sizeof jbuf[q]);
    for (uint32_t op = 0; op < ops; op++) {
        for (int q = 0; q < 2; q++) if (live[q] && op == due[q]) {                 /* the group's place in the stream */
            sp_place(be, t, &grp[q], &job[q]);
            if (!skip_mark) fe_mark_all(&f.s);                                    /* C-J2 */
            live[q] = 2;
        }
        for (int q = 0; q < 2; q++) if (live[q] == 2) { if (t) { if (op & 1u) sa2v_gfx_thread_fence(t); pthread_join(th[q], NULL); CHECK(grp[q].bad == 0); while (!sa2v_gfx_job_idle(&job[q])) sa2v_plat_sleep_us(20); } live[q] = 0; }   /* the slot is free again at the same op in both runs (the build ran concurrently between post and splice) */
        uint32_t r = rnd(&f) % 100u;
        if (r < 45) fe_mutate(&f);
        else if (r < 80 && sp_with_up && r >= 72) { sp_up(&f, be, NULL, NULL); fe_clear_dirty(&f.s); }
        else if (r < 80) { sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = 1u + rnd(&f) % 6u; d.prim_count = 1u + rnd(&f) % 500u; d.indexed = rnd(&f) & 1u;
                           be->draw(c, &f.s, &d); fe_clear_dirty(&f.s); }
        else if (r < 84) { be->present(c, &f.s); fe_clear_dirty(&f.s); }
        else if (r < 90) {                                                         /* post a group: its state = the main state NOW; it is placed 1..40 ops later */
            int q = !live[0] ? 0 : !live[1] ? 1 : -1;
            uint32_t k = 1u + rnd(&f) % 60u, gap = 1u + rnd(&f) % 40u, gs = rnd(&f) | 1u;   /* drawn from the main rng in both runs: same stream */
            if (q >= 0) {
                memset(&grp[q], 0, sizeof grp[q]); grp[q].j.s = f.s; grp[q].j.rng = gs; grp[q].k = k; grp[q].job = &job[q]; grp[q].v2 = v2; grp[q].slow_us = (gs % 5u == 0) ? slow_us : 0;
                grp[q].j0 = grp[q].j;
                due[q] = op + gap; live[q] = 1;
                if (t) { sa2v_gfx_job_begin(&job[q], v2); if (sp_arena) sa2v_gfx_job_up_arena(t, &job[q], sp_arena); pthread_create(&th[q], NULL, sp_thread, &grp[q]); }   /* begin = the POSTER's call: the job is BUILD before anyone can splice it */
            }
        }
    }
    for (int q = 0; q < 2; q++) if (live[q]) {                                     /* groups still open at the end: place them now */
        if (live[q] == 1) { sp_place(be, t, &grp[q], &job[q]); if (!skip_mark) fe_mark_all(&f.s); }
        if (t) pthread_join(th[q], NULL);
    }
    be->present(c, &f.s); fe_clear_dirty(&f.s);
    if (t) { sa2v_gfx_thread_fence(t); for (int q = 0; q < 2; q++) CHECK(sa2v_gfx_job_idle(&job[q])); }
}
/* native-mt E (SA2V_GT_SPLICE_UP=0 skips): the same with UP draws in the groups and the main stream, the digest backend offering a placeable ring,
 * and rq_up modes 0x12 (main inline UP + job arenas placed), 0x16 (+ verify copies), 0x10 (job arenas only), 0x02 (main only: jobs copy);
 * every job asks for an 8 KB arena (bigger groups spill into the copy path). Splices refused by C-J5 are drawn inline by the caller.
 * SA2V_GT_SPLICE_MUT=4 (no C-J5 check) / 5 (arena not reserved) must FAIL. */
static void test_splice(void) {
    const int mut = getenv("SA2V_GT_SPLICE_MUT") ? atoi(getenv("SA2V_GT_SPLICE_MUT")) : 0;
    const int with_up = getenv("SA2V_GT_SPLICE_UP") ? atoi(getenv("SA2V_GT_SPLICE_UP")) : 1;
    printf("job sub-streams + splice: one producer in stream order vs main producer + job threads%s\n", mut ? " (MUTANT: must fail)" : "");
    const uint32_t ops_all = getenv("SA2V_GT_OPS") ? (uint32_t)atoi(getenv("SA2V_GT_OPS")) : 20000u;
    variant v[12]; int nv; variants(v, &nv);
    static uint8_t ring[4u * DG_SLICE] __attribute__((aligned(16)));
    for (int up = 0; up <= with_up; up++) for (int seed = 1; seed <= 2; seed++) {
        sp_with_up = up;
        const uint32_t ops = up ? ops_all / 2u : ops_all;      /* (the UP pass runs 24 configurations: half the stream keeps the test near its old time) */
        digest ref; memset(&ref, 0, sizeof ref);
        sa2v_gfx_backend rb = digest_backend(&ref);
        sp_arena = 0; sp_stream(&rb, NULL, 0x85EBCA6Bu * (uint32_t)seed, ops, 0, 0, 0);
        printf("  %sseed %d: %zu calls (draw %u, draw_up %u, present %u)\n", up ? "UP draws, " : "", seed, ref.n, ref.by_kind[SA2V_TAP_DRAW], ref.by_kind[SA2V_TAP_DRAW_UP], ref.by_kind[SA2V_TAP_PRESENT]);
        static const int modes[4] = { 0x12, 0x16, 0x10, 0x02 };
        for (int i = 0; i < nv; i++) for (int m = 0; m < (up ? 4 : 1); m++) for (int slow = 0; slow < 2; slow++) {
            if (v[i].cfg.verify) continue;                       /* the mirror follows the main producer only; a job has no mirror */
            if (up && m > 0 && i > 0) continue;                  /* the extra modes on the default variant only */
            const int mode = up ? modes[m] : 0;
            digest g; memset(&g, 0, sizeof g); g.slow = v[i].slow;
            sa2v_gfx_backend in = up ? digest_backend_up(&g, ring) : digest_backend(&g); sa2v_gfx_thread *t;
            sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &v[i].cfg, &t);
            CHECK(t != NULL);
            const uint32_t n0[4] = { sa2v_gfx_splice_n[0], sa2v_gfx_splice_n[1], sa2v_gfx_splice_n[2], sa2v_gfx_splice_n[3] };
            uint32_t u0[8]; memcpy(u0, sa2v_gfx_job_up_n, sizeof u0); const uint32_t r15 = sa2v_rq_up_n[15], r13 = sa2v_rq_up_n[13];
            sa2v_gt_rq_up = mode; sp_arena = up ? 8192u : 0u; sp_refused = 0;
            sa2v_gfx_splice_mut = mut;
            sp_stream(&tb, t, 0x85EBCA6Bu * (uint32_t)seed, ops, v[i].cfg.delta_v2, slow ? 300u : 0u, mut == 2);
            sa2v_gfx_splice_mut = 0;
            sa2v_gfx_thread_fence(t);
            uint32_t U[8]; for (int k = 0; k < 8; k++) U[k] = sa2v_gfx_job_up_n[k] - u0[k];
            char what[300];
            if (up) snprintf(what, sizeof what, "splice+UP mode %02x %s%s (splices %u, refused %u; arenas %u/%u, job UP placed %u copied %u, main placed %u B, waits %u)",
                             mode, v[i].name, slow ? " slow" : "", sa2v_gfx_splice_n[0] - n0[0], U[6], U[0], U[0] + U[1], U[2], U[4], sa2v_rq_up_n[15] - r15, U[7]);
            else snprintf(what, sizeof what, "splice %s%s (splices %u replayed %u lost %u worker waits %u)", v[i].name, slow ? " slow jobs" : "",
                          sa2v_gfx_splice_n[0] - n0[0], sa2v_gfx_splice_n[1] - n0[1], sa2v_gfx_splice_n[2] - n0[2], sa2v_gfx_splice_n[3] - n0[3]);
            CHECK(same(&ref, &g, what));
            CHECK(sa2v_gfx_splice_n[2] == n0[2]);
            if (!mut) CHECK(sa2v_gfx_splice_n[1] - n0[1] == sa2v_gfx_splice_n[0] - n0[0]);
            CHECK(U[6] == sp_refused);
            if (up && !mut) {
                CHECK(g.off_slice == 0); CHECK(sa2v_rq_up_n[13] == r13);   /* no placed draw outside its frame's slice; verify copies equal */
                if (v[i].cfg.frames_ahead == 1 && (mode & 16)) { CHECK(U[0] > 0); CHECK(U[2] > 0); CHECK(U[4] > 0); }   /* both job paths ran */
                if (!(mode & 16)) CHECK(U[0] == 0 && U[2] == 0);
            }
            if (seed == 1 && i == 0 && !up) printf("      %s\n", what);
            sa2v_gfx_thread_shutdown(t);
            digest_free(&g);
        }
        sa2v_gt_rq_up = 0; sp_arena = 0; sp_with_up = 0;
        digest_free(&ref);
    }
}


/* ----------------------------------------------------------------------------------------- run_tex (ce60-mechgpu, docs/MECHGPU_20261205.md)
 * Mech-stage shaped streams: plain draws changing stream 0 / texture 0 / sampler 0 ADDRESSU-V (eligible), mixed with changes that must
 * NOT take the run (texture 1, sampler 1, sampler 0 MINFILTER, constants, render states, indexed / offset draws, clears, presents).
 * Direct vs threaded digests (whole state incl. dirty masks) for rv2n_b / run_tex combinations and ring stress; mutants must differ. */
extern int sa2v_rv2n_b, sa2v_run_tex, sa2v_run_tex_mut; extern uint32_t sa2v_gfx_runx_n[4], sa2v_gfx_run_n[3];
static void rt_stream(const sa2v_gfx_backend *b, uint32_t seed, uint32_t ops) {
    void *c = b->ctx; static fe f; memset(&f, 0, sizeof f); f.rng = seed;
    fe_mark_all(&f.s); b->begin_scene(c);
    sa2v_gfx_clear k0; memset(&k0, 0, sizeof k0); k0.flags = 3; b->clear(c, &f.s, &k0); fe_clear_dirty(&f.s);
    for (uint32_t i = 0; i < ops; i++) {
        sa2v_gfx_state *s = &f.s; const uint32_t r = rnd(&f) % 100u;
        if (r < 2) { b->present(c, s); b->begin_scene(c); continue; }
        if (r < 3) { sa2v_gfx_clear k; memset(&k, 0, sizeof k); k.flags = 2; b->clear(c, s, &k); fe_clear_dirty(s); continue; }
        if (rnd(&f) % 10u < 8u) rf_stream0(s, 100u + rnd(&f) % 40u, (rnd(&f) % 3u) * 64u, 24u + 8u * (rnd(&f) % 2u), 1);
        if (rnd(&f) % 10u < 6u) rf_tex(s, 0, 20u + rnd(&f) % 12u, 1);
        if (rnd(&f) % 10u < 4u) rf_ss(s, 0, 1, 1u + rnd(&f) % 3u);
        if (rnd(&f) % 10u < 3u) rf_ss(s, 0, 2, 1u + rnd(&f) % 3u);
        const uint32_t x = rnd(&f) % 100u;                   /* ineligible extras */
        if (x < 4) rf_tex(s, 1, 50u + rnd(&f) % 4u, 1);
        else if (x < 8) rf_ss(s, 1, 1, 1u + rnd(&f) % 3u);
        else if (x < 11) rf_ss(s, 0, 5, 1u + rnd(&f) % 2u);
        else if (x < 14) rf_ss(s, 0, 3, 1u + rnd(&f) % 3u);
        else if (x < 20) { float v[1][4] = {{(float)(rnd(&f) % 7u), 1, 2, 3}}; rf_consts(s, 0, rnd(&f) % 16u, 1, (const float (*)[4])v, 1); }
        else if (x < 23) rf_rs(s, 27u, rnd(&f) % 2u);
        else if (x < 25) rf_u(s, &s->ps, 1u + rnd(&f) % 3u, SA2V_DIRTY_PS, 1);
        else if (x < 27) { s->stream[1].vb = 300u + rnd(&f) % 3u; s->stream_dirty |= 2u; s->dirty |= SA2V_DIRTY_STREAMS; }
        sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = 4u + rnd(&f) % 2u; d.prim_count = 1u + rnd(&f) % 60u; d.vertices = 3u * d.prim_count; d.start_vertex = rnd(&f) % 4u;
        const uint32_t y = rnd(&f) % 100u;
        if (y < 6) { d.indexed = 1; d.index_format = 101; } else if (y < 9) d.base_vertex = 2; else if (y < 11) d.min_vertex = 1;
        b->draw(c, s, &d); fe_clear_dirty(s);
    }
    b->present(c, &f.s);
}
static void test_run_tex(void) {
    printf("run_tex: plain draws with stream 0 / texture 0 / sampler 0 ADDRESSU-V deltas as run items\n");
    const uint32_t ops = getenv("SA2V_GT_OPS") ? (uint32_t)atoi(getenv("SA2V_GT_OPS")) : 30000u;
    for (uint32_t seed = 1; seed <= 3; seed++) {
        digest ref; memset(&ref, 0, sizeof ref); sa2v_gfx_backend rb = digest_backend(&ref);
        rt_stream(&rb, 0xBEEF00u + seed, ops);
        static const int combos[5][2] = { {0, 0}, {1, 0}, {0, 1}, {0, 2}, {1, 1} };
        for (int ci = 0; ci < 5; ci++) for (int ring = 0; ring < 2; ring++) {
            sa2v_rv2n_b = combos[ci][0]; sa2v_run_tex = combos[ci][1];
            const uint32_t x0 = sa2v_gfx_runx_n[0], x1 = sa2v_gfx_runx_n[1], x2 = sa2v_gfx_runx_n[2], r1 = sa2v_gfx_run_n[1];
            digest g; memset(&g, 0, sizeof g); sa2v_gfx_backend in = digest_backend(&g); sa2v_gfx_thread *t;
            sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.delta_v2 = 1;
            if (ring) { cfg.ring_kb = 64; cfg.batch = 1; cfg.spin = 0; }
            sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &cfg, &t);
            rt_stream(&tb, 0xBEEF00u + seed, ops);
            sa2v_gfx_thread_fence(t);
            char what[160]; snprintf(what, sizeof what, "seed %u rv2n_b %d run_tex %d %s: ext items %u eligible %u worker ext %u appended %u", seed, combos[ci][0], combos[ci][1],
                                     ring ? "64 KB ring batch 1 spin 0" : "1 MB ring", sa2v_gfx_runx_n[0] - x0, sa2v_gfx_runx_n[1] - x1, sa2v_gfx_runx_n[2] - x2, sa2v_gfx_run_n[1] - r1);
            CHECK(same(&ref, &g, what));
            if (combos[ci][1] == 1) { CHECK(sa2v_gfx_runx_n[0] - x0 > ops / 10u); CHECK(sa2v_gfx_runx_n[2] - x2 == sa2v_gfx_runx_n[0] - x0); }
            if (combos[ci][1] == 2) { CHECK(sa2v_gfx_runx_n[1] - x1 > ops / 10u); CHECK(sa2v_gfx_runx_n[0] - x0 == 0 && sa2v_gfx_runx_n[2] - x2 == 0); }
            if (combos[ci][1] == 0) CHECK(sa2v_gfx_runx_n[1] - x1 == 0 && sa2v_gfx_runx_n[0] - x0 == 0);
            sa2v_gfx_thread_shutdown(t); digest_free(&g);
        }
        if (seed == 1) for (int mu = 1; mu <= 4; mu++) {     /* each mutation must be caught */
            static const char *what[5] = { "", "mutation: worker drops the sampler dirty marks (expected DIFFERENT)", "mutation: worker drops ADDRESSV (expected DIFFERENT)",
                                           "mutation: producer ignores samplers 1-15 (expected DIFFERENT)", "mutation: producer drops the texture flag (expected DIFFERENT)" };
            sa2v_rv2n_b = 0; sa2v_run_tex = 1; sa2v_run_tex_mut = mu;
            digest g; memset(&g, 0, sizeof g); sa2v_gfx_backend in = digest_backend(&g); sa2v_gfx_thread *t;
            sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.delta_v2 = 1;
            sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &cfg, &t);
            rt_stream(&tb, 0xBEEF00u + seed, ops);
            sa2v_gfx_thread_fence(t);
            CHECK(!same(&ref, &g, what[mu]));
            sa2v_gfx_thread_shutdown(t); digest_free(&g);
            sa2v_run_tex_mut = 0;
        }
        digest_free(&ref);
    }
    sa2v_rv2n_b = 0; sa2v_run_tex = 0;
}


/* ce60-mbake (2026-12-05): v2 item extensions (sa2v_v2_iext, v2_batch_x; docs/MBAKE_DESIGN_20261205.md s.1).
 * 1. flags 0 through v2_batch_x = v2_batch, call for call (digests of every inner call, whole state included);
 * 2. an IDX item reaches the inner draw as an indexed draw with exactly the extension's fields and indices = ib, and the rest of its state equals
 *    the same item drawn non-indexed (constants from the header row and the block, render state, textures, stream 0);
 * 3. a PLACED item reaches draw_up_placed with the offsets / sizes / max index given and the bytes the producer wrote in this frame's slice;
 * 4. a PLACED item with an inner backend that has no draw_up_placed is dropped and counted, never drawn. */
#define V2C_N 8
static struct { int n, nplaced; sa2v_gfx_state st[V2C_N]; sa2v_gfx_draw d[V2C_N]; uint32_t pv[V2C_N][5]; uint8_t bytes[V2C_N][64]; uint8_t *ring; } v2c;
static void v2c_draw(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d) { (void)c; if (v2c.n < V2C_N) { v2c.st[v2c.n] = *s; v2c.d[v2c.n] = *d; v2c.pv[v2c.n][0] = ~0u; v2c.n++; } }
static void v2c_placed(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d, uint32_t vo, uint32_t vb, uint32_t io, uint32_t ib, uint32_t mx) {
    (void)c; v2c.nplaced++;
    if (v2c.n < V2C_N) { v2c.st[v2c.n] = *s; v2c.d[v2c.n] = *d; uint32_t *q = v2c.pv[v2c.n]; q[0] = vo; q[1] = vb; q[2] = io; q[3] = ib; q[4] = mx;
        memcpy(v2c.bytes[v2c.n], v2c.ring + vo, vb < 64u ? vb : 64u); v2c.n++; }
}
static void v2c_reset(void *c) { (void)c; }
static int v2c_ring(void *c, uint8_t **b, uint32_t *sl, uint32_t *ns) { (void)c; *b = v2c.ring; *sl = DG_SLICE; *ns = 4; return 1; }
static void v2c_void(void *c) { (void)c; }
static void v2c_dev(void *c, const sa2v_gfx_device_desc *d) { (void)c; (void)d; }
static void v2c_present(void *c, const sa2v_gfx_state *s) { (void)c; (void)s; }
extern uint32_t sa2v_gfx_v2_n[6];
static void dg_v2_reset(void *c) { push(G(c), 251u, 251u); }
static void v2x_blocks(const sa2v_gfx_backend *tb) {
    static sa2v_v2_cblk cb; memset(&cb, 0, sizeof cb); cb.vs = 3; cb.ps = 4; cb.n = 3;
    cb.r[0].reg = 0; cb.r[0].kind = 1;                     /* VS c0 = header row 0 (a per-instance matrix row) */
    cb.r[1].reg = 12; cb.r[1].kind = 2;                    /* VS c12 = header row 1 */
    cb.r[2].reg = 5; cb.r[2].ps = 1; cb.r[2].v[0] = 0.5f; cb.r[2].v[3] = 1.0f;   /* PS c5 static */
    static sa2v_v2_rsb rb; memset(&rb, 0, sizeof rb); rb.v[7] = 1; rb.m[0] = 1u << 7; rb.v[27] = 0x22; rb.m[0] |= 1u << 27;
    static sa2v_v2_ssb sb; memset(&sb, 0, sizeof sb); sb.v[0][1] = 3; sb.m[0] = 1u << 1;
    CHECK(tb->v2_def(tb->ctx, SA2V_V2_DEF_CB, 200, &cb, (uint32_t)(offsetof(sa2v_v2_cblk, r) + 3u * sizeof cb.r[0])));
    CHECK(tb->v2_def(tb->ctx, SA2V_V2_DEF_RSB, 200, &rb, sizeof rb));
    CHECK(tb->v2_def(tb->ctx, SA2V_V2_DEF_SSB, 200, &sb, sizeof sb));
}
static void v2x_run(sa2v_v2_hdr *h, sa2v_v2_item *it, unsigned n) {
    memset(h, 0, sizeof *h); h->n = n;
    for (unsigned r = 0; r < 16; r++) for (unsigned k = 0; k < 4; k++) h->cam[r][k] = (float)(r * 4 + k) + 0.25f;
    for (unsigned i = 0; i < n; i++) { memset(&it[i], 0, sizeof it[i]); it[i].vb = 40 + i; it[i].start = 3 * i; it[i].prim = 4; it[i].count = 10 + i;
        it[i].decl = 9; it[i].tex[0] = 77; it[i].texm = 1; it[i].cb = 200; it[i].rsb = 200; it[i].ssb = 200; it[i].stride = 24; }
}
static void v2x_mtx(const uint32_t *m, int p24, const uint32_t *fb, uint32_t *t1, uint32_t *t2) {   /* a stand-in for dl_obj's expansion: any function of all inputs */
    for (int i = 0; i < 16; i++) { t1[i] = m[i] * 3u + fb[15 - i] + (uint32_t)p24 * 0x10001u; t2[i] = (m[15 - i] ^ fb[i]) + 7u * (uint32_t)i; }
}
static void test_v2x(void) {
    sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd);
    static sa2v_gfx_state st; memset(&st, 0, sizeof st);
    sa2v_v2_hdr h; sa2v_v2_item it[4]; sa2v_v2_iext x[4]; memset(x, 0, sizeof x);
    {   /* 1: flags 0 */
        digest ga, gb; memset(&ga, 0, sizeof ga); memset(&gb, 0, sizeof gb);
        for (int k = 0; k < 2; k++) {
            sa2v_gfx_backend in = digest_backend(k ? &gb : &ga); in.v2_reset = dg_v2_reset;
            sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, NULL, &t); CHECK(t && tb.v2_batch_x);
            tb.device_create(tb.ctx, &dd); v2x_blocks(&tb); v2x_run(&h, it, 4);
            CHECK(k ? tb.v2_batch_x(tb.ctx, &st, &h, it, x) : tb.v2_batch(tb.ctx, &st, &h, it));
            tb.present(tb.ctx, &st); sa2v_gfx_thread_fence(t); sa2v_gfx_thread_shutdown(t);
        }
        CHECK(ga.n > 4 && same(&ga, &gb, "v2_batch_x flags 0 == v2_batch"));
        digest_free(&ga); digest_free(&gb);
    }
    static uint8_t ring[4 * DG_SLICE]; v2c.ring = ring;
    for (int noplaced = 0; noplaced < 2; noplaced++) {   /* 2 + 3, then 4 */
        memset(&v2c.n, 0, sizeof v2c.n); v2c.n = 0; v2c.nplaced = 0;
        sa2v_gfx_backend in; memset(&in, 0, sizeof in); in.name = "v2cap";
        in.device_create = v2c_dev; in.device_reset = v2c_dev; in.device_destroy = v2c_void; in.begin_scene = v2c_void; in.end_scene = v2c_void;
        in.draw = v2c_draw; in.present = v2c_present; in.v2_reset = v2c_reset;
        if (!noplaced) { in.up_ring = v2c_ring; in.draw_up_placed = v2c_placed; in.up_split = dg_split; }
        sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, NULL, &t); CHECK(t != NULL);
        sa2v_gt_rq_up = 0x12;
        tb.device_create(tb.ctx, &dd); tb.present(tb.ctx, &st);          /* the ring is known after the device; placing starts with the next frame */
        v2x_blocks(&tb); v2x_run(&h, it, 3);
        memset(x, 0, sizeof x);
        x[1].flags = SA2V_V2X_IDX; x[1].ib = 55; x[1].start_index = 12; x[1].base_vertex = 3; x[1].min_vertex = 1; x[1].vertices = 30;
        uint32_t off = ~0u; uint8_t *dst = sa2v_gfx_thread_v2_up_alloc(t, 96, &off);
        if (!noplaced) CHECK(dst != NULL);
        uint8_t src[96]; for (unsigned i = 0; i < sizeof src; i++) src[i] = (uint8_t)(i * 7 + 1);
        if (dst) memcpy(dst, src, sizeof src); else off = 0;
        x[2].flags = SA2V_V2X_PLACED; x[2].voff = off; x[2].vbytes = 72; x[2].ioff = off + 80; x[2].ibytes = 12; x[2].index_format = 101; x[2].max_index = 2; x[2].vertices = 3;
        const uint32_t drop0 = sa2v_gfx_v2_n[3];
        CHECK(tb.v2_batch_x(tb.ctx, &st, &h, it, x));
        tb.present(tb.ctx, &st); sa2v_gfx_thread_fence(t); sa2v_gfx_thread_shutdown(t);
        sa2v_gt_rq_up = 0;
        if (noplaced) { CHECK(v2c.n == 2 && v2c.nplaced == 0 && sa2v_gfx_v2_n[3] == drop0 + 1u); continue; }
        CHECK(v2c.n == 3 && v2c.nplaced == 1 && sa2v_gfx_v2_n[3] == drop0);
        if (v2c.n != 3) continue;
        const sa2v_gfx_draw *d0 = &v2c.d[0], *d1 = &v2c.d[1], *d2 = &v2c.d[2];
        CHECK(!d0->indexed && d0->start_vertex == 0 && d0->prim_count == 10);
        CHECK(d1->indexed == 1 && d1->start_index == 12 && d1->base_vertex == 3 && d1->min_vertex == 1 && d1->vertices == 30 && d1->prim_count == 11 && d1->start_vertex == 0);
        CHECK(v2c.st[1].indices == 55 && v2c.st[1].stream[0].vb == 41 && v2c.st[1].stream[0].stride == 24);
        CHECK(!memcmp(v2c.st[1].vsf[0], h.cam[0], 16) && !memcmp(v2c.st[1].vsf[12], h.cam[1], 16) && v2c.st[1].psf[5][0] == 0.5f && v2c.st[1].rs[7] == 1 && v2c.st[1].rs[27] == 0x22);
        CHECK(v2c.st[1].tex[0] == 77 && v2c.st[1].ss[0][1] == 3 && v2c.st[1].vs == 3 && v2c.st[1].ps == 4 && v2c.st[1].decl == 9);
        { sa2v_gfx_state a = v2c.st[0], b = v2c.st[1]; a.indices = b.indices = 0; a.stream[0].vb = b.stream[0].vb = 0; a.dirty = b.dirty = 0;
          memset(a.rs_dirty, 0, sizeof a.rs_dirty); memset(b.rs_dirty, 0, sizeof b.rs_dirty); memset(a.ss_dirty, 0, sizeof a.ss_dirty); memset(b.ss_dirty, 0, sizeof b.ss_dirty);
          a.tex_dirty = b.tex_dirty = 0; a.stream_dirty = b.stream_dirty = 0; memset(a.vsf_dirty, 0, sizeof a.vsf_dirty); memset(b.vsf_dirty, 0, sizeof b.vsf_dirty);
          memset(a.psf_dirty, 0, sizeof a.psf_dirty); memset(b.psf_dirty, 0, sizeof b.psf_dirty);
          a.vsi_dirty = b.vsi_dirty = a.psi_dirty = b.psi_dirty = a.vsb_dirty = b.vsb_dirty = a.psb_dirty = b.psb_dirty = 0;   /* (the run's first draw carries every dirty mark) */
          CHECK(!memcmp(&a, &b, sizeof a)); if (memcmp(&a, &b, sizeof a)) { const uint8_t *pa = (const uint8_t *)&a, *pb = (const uint8_t *)&b; for (size_t q = 0; q < sizeof a; q++) if (pa[q] != pb[q]) { printf("    state differs at byte %zu (%u vs %u)\n", q, pa[q], pb[q]); break; } } }                                      /* the IDX item's state = the plain item's, apart from indices / stream 0 */
        CHECK(d2->up == 1 && d2->indexed == 1 && d2->index_format == 101 && d2->stride == 24 && d2->vertices == 3 && d2->prim_count == 12);
        CHECK(v2c.pv[2][0] == off && v2c.pv[2][1] == 72 && v2c.pv[2][2] == off + 80 && v2c.pv[2][3] == 12 && v2c.pv[2][4] == 2);
        CHECK(!memcmp(v2c.bytes[2], src, 64));
        CHECK(!memcmp(v2c.st[2].vsf[0], h.cam[0], 16) && v2c.st[2].tex[0] == 77 && v2c.st[2].rs[27] == 0x22);
    }
    {   /* 5: header flag SA2V_V2H_MTX (worker-side dl_obj expansion) == the same rows expanded on the producer; mutants 1 (P24 ignored) and 2 (rows 4-7 wrong) differ */
        extern void (*sa2v_gfx_inst_mtx)(const uint32_t *, int, const uint32_t *, uint32_t *, uint32_t *); extern int sa2v_gfx_v2_mtx_mut;
        void (*const save)(const uint32_t *, int, const uint32_t *, uint32_t *, uint32_t *) = sa2v_gfx_inst_mtx;
        sa2v_gfx_inst_mtx = v2x_mtx;
        static sa2v_v2_cblk cm; memset(&cm, 0, sizeof cm); cm.vs = 3; cm.ps = 4; cm.n = 6;
        for (unsigned r = 0; r < 4; r++) { cm.r[r].reg = (uint8_t)r; cm.r[r].kind = (uint8_t)(1 + r); }        /* VS c0-3 = rows 0-3 */
        cm.r[4].reg = 12; cm.r[4].kind = 5; cm.r[5].reg = 15; cm.r[5].kind = 8;                                  /* VS c12 / c15 = rows 4 / 7 */
        for (int mut = 0; mut <= 2; mut++) {
            digest ga, gb; memset(&ga, 0, sizeof ga); memset(&gb, 0, sizeof gb);
            for (int k = 0; k < 2; k++) {
                sa2v_gfx_backend in = digest_backend(k ? &gb : &ga); in.v2_reset = dg_v2_reset;
                sa2v_gfx_thread *t; sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, NULL, &t); CHECK(t && tb.v2_batch_x);
                tb.device_create(tb.ctx, &dd); v2x_blocks(&tb);
                CHECK(tb.v2_def(tb.ctx, SA2V_V2_DEF_CB, 201, &cm, (uint32_t)(offsetof(sa2v_v2_cblk, r) + 6u * sizeof cm.r[0])));
                v2x_run(&h, it, 3); for (unsigned i = 0; i < 3; i++) it[i].cb = 201; memset(x, 0, sizeof x);
                uint32_t m[16], fb[16], t1[16], t2[16]; memcpy(m, h.cam[0], 64); memcpy(fb, h.cam[4], 64);
                if (k) { h.pad[2] = SA2V_V2H_MTX | SA2V_V2H_P24; sa2v_gfx_v2_mtx_mut = mut; }   /* worker expands */
                else { v2x_mtx(m, 1, fb, t1, t2); memcpy(h.cam[0], t1, 64); memcpy(h.cam[4], t2, 64); }   /* producer expanded */
                CHECK(tb.v2_batch_x(tb.ctx, &st, &h, it, x));
                tb.present(tb.ctx, &st); sa2v_gfx_thread_fence(t); sa2v_gfx_thread_shutdown(t); sa2v_gfx_v2_mtx_mut = 0;
            }
            if (!mut) CHECK(ga.n > 3 && same(&ga, &gb, "v2 MTX header == producer expansion"));
            else CHECK(!same_quiet(&ga, &gb));   /* the mutant is caught */
            digest_free(&ga); digest_free(&gb);
        }
        sa2v_gfx_inst_mtx = save;
    }
    printf("  v2x: flags-0 equivalence, IDX, PLACED, PLACED-without-backend, MTX header (+2 mutants) checked\n");
}
static void ncx_clear_dirty(sa2v_gfx_state *s) {
    memset(s->rs_dirty, 0, sizeof s->rs_dirty); memset(s->ss_dirty, 0, sizeof s->ss_dirty);
    s->tex_dirty = 0; s->stream_dirty = 0;
    memset(s->vsf_dirty, 0, sizeof s->vsf_dirty); memset(s->psf_dirty, 0, sizeof s->psf_dirty);
    s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0;
    s->dirty = 0;
}
extern uint32_t sa2v_gfx_ncx_n[2];
static void ncx_ref_draw(const sa2v_gfx_backend *b, sa2v_gfx_state *s, const sa2v_gfx_ncx *nx) {
    float sv0[3][4], sv12[3][4], svp[19][4], svt[3][4];
    const uint32_t fl = nx->flags;
    const uint32_t m_vsf0 = (fl & SA2V_NCX_F_NRM) ? 0x7007u : 7u;
    const uint32_t m_vsf5 = ((fl & SA2V_NCX_F_PROJ) ? 0x00777770u : 0u) | ((fl & (SA2V_NCX_F_TG1 | SA2V_NCX_F_TG2)) ? 7u : 0u);
    memcpy(sv0, s->vsf[0], 48);
    for (unsigned r = 0; r < 3u; r++) memcpy(s->vsf[r], nx->m12 + 4u * r, 16);
    if (fl & SA2V_NCX_F_NRM) { memcpy(sv12, s->vsf[12], 48); for (unsigned r = 0; r < 3u; r++) memcpy(s->vsf[12u + r], nx->m12 + 4u * r, 12); }
    if (fl & SA2V_NCX_F_PROJ) {
        memcpy(svp, s->vsf[164], sizeof svp);
        for (unsigned r = 0; r < 19u; r++) {
            if ((r & 3u) == 3u) continue;
            const float x = svp[r][0], y = svp[r][1], z = svp[r][2]; float *o = s->vsf[164u + r];
            o[0] = (x * nx->m12[0] + y * nx->m12[4]) + z * nx->m12[8];
            o[1] = (x * nx->m12[1] + y * nx->m12[5]) + z * nx->m12[9];
            o[2] = (x * nx->m12[2] + y * nx->m12[6]) + z * nx->m12[10];
            o[3] = ((x * nx->m12[3] + y * nx->m12[7]) + z * nx->m12[11]) + svp[r][3];
        }
    }
    if (fl & (SA2V_NCX_F_TG1 | SA2V_NCX_F_TG2)) {
        memcpy(svt, s->vsf[160], sizeof svt);
        const int tg2 = (fl & SA2V_NCX_F_TG2) != 0;
        for (unsigned r = 0; r < 3u; r++) {
            const float x = svt[r][0], y = svt[r][1], z = svt[r][2]; float *o = s->vsf[160u + r];
            o[0] = (x * nx->m12[0] + y * nx->m12[4]) + z * nx->m12[8];
            o[1] = (x * nx->m12[1] + y * nx->m12[5]) + z * nx->m12[9];
            o[2] = (x * nx->m12[2] + y * nx->m12[6]) + z * nx->m12[10];
            o[3] = tg2 ? ((x * nx->m12[3] + y * nx->m12[7]) + z * nx->m12[11]) + svt[r][3] : svt[r][3];
        }
    }
    const uint32_t old_ib = s->indices;
    s->stream[0].vb = nx->vb; s->stream[0].offset = 0; s->stream[0].stride = nx->stride;
    s->indices = nx->ib;
    s->vsf_dirty[0] |= m_vsf0; if (m_vsf5) s->vsf_dirty[5] |= m_vsf5;
    s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_VSF | SA2V_DIRTY_STREAMS | SA2V_DIRTY_INDICES;
    b->draw(b->ctx, s, &nx->draw);
    ncx_clear_dirty(s);
    memcpy(s->vsf[0], sv0, 48);
    if (fl & SA2V_NCX_F_NRM) memcpy(s->vsf[12], sv12, 48);
    if (fl & SA2V_NCX_F_PROJ) memcpy(s->vsf[164], svp, sizeof svp);
    if (fl & (SA2V_NCX_F_TG1 | SA2V_NCX_F_TG2)) memcpy(s->vsf[160], svt, sizeof svt);
    s->stream[0].vb = 0; s->stream[0].offset = 0; s->stream[0].stride = 0;
    s->indices = old_ib;
    s->vsf_dirty[0] |= m_vsf0; if (m_vsf5) s->vsf_dirty[5] |= m_vsf5;
    s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_VSF | SA2V_DIRTY_STREAMS | SA2V_DIRTY_INDICES;
}
static void test_ncx_draw(void) {
    printf("ncx_draw: R_DRAW_NCX offload + carry across mixed draws\n");
    static sa2v_gfx_state sr, st; memset(&sr, 0, sizeof sr); memset(&st, 0, sizeof st);
    for (unsigned r = 0; r < 4; r++) { sr.vsf[r][r] = 1.0f; st.vsf[r][r] = 1.0f; }
    for (unsigned r = 0; r < 3; r++) { sr.vsf[12 + r][r] = 1.0f; st.vsf[12 + r][r] = 1.0f; }
    for (unsigned r = 160; r < 183; r++) for (unsigned k = 0; k < 4; k++) { sr.vsf[r][k] = st.vsf[r][k] = (float)(r * 4 + k) * 0.01f; }
    sr.indices = st.indices = 77u; sr.vs = st.vs = 5u; sr.ps = st.ps = 9u;
    sr.dirty = st.dirty = 0x3FFFu; memset(sr.vsf_dirty, 0xFF, sizeof sr.vsf_dirty); memset(st.vsf_dirty, 0xFF, sizeof st.vsf_dirty);
    digest ref, got; memset(&ref, 0, sizeof ref); memset(&got, 0, sizeof got);
    sa2v_gfx_backend rb = digest_backend(&ref), in = digest_backend(&got);
    sa2v_gfx_thread *t; sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.delta_v2 = 1;
    sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &cfg, &t);
    static const uint32_t fls[6] = { SA2V_NCX_F_NRM | SA2V_NCX_F_PROJ, SA2V_NCX_F_NRM | SA2V_NCX_F_TG1, SA2V_NCX_F_NRM | SA2V_NCX_F_PROJ | SA2V_NCX_F_TG2, 0u, SA2V_NCX_F_NRM, SA2V_NCX_F_NRM | SA2V_NCX_F_PROJ };
    const uint32_t n0 = sa2v_gfx_ncx_n[0], n1 = sa2v_gfx_ncx_n[1];
    sa2v_rv2n_b = 1;
    for (int i = 0; i < 6; i++) {
        sa2v_gfx_ncx nx; memset(&nx, 0, sizeof nx);
        nx.draw.prim = 5; nx.draw.indexed = 1; nx.draw.vertices = 20 + (uint32_t)i; nx.draw.prim_count = 10 + (uint32_t)i;
        nx.vb = 500u + (uint32_t)i; nx.ib = 600u + (uint32_t)i; nx.stride = 32u; nx.flags = fls[i];
        for (int k = 0; k < 12; k++) nx.m12[k] = (float)(i * 12 + k + 1) * 0.125f;
        sr.tex[0] = st.tex[0] = 10u + (uint32_t)i; sr.tex_dirty |= 1u; st.tex_dirty |= 1u; sr.dirty |= SA2V_DIRTY_TEXTURES; st.dirty |= SA2V_DIRTY_TEXTURES;
        ncx_ref_draw(&rb, &sr, &nx);
        CHECK(tb.draw_ncx(tb.ctx, &st, &nx) == 1);
        ncx_clear_dirty(&st);
        if (i == 3 || i == 5) {   /* interleave normal plain draw (hits R_DRAW_RUN when rv2n_b=1!) */
            sa2v_gfx_draw gd; memset(&gd, 0, sizeof gd); gd.prim = 4; gd.prim_count = 4; gd.vertices = 12;
            sr.stream[0].vb = st.stream[0].vb = 900u; sr.stream[0].stride = st.stream[0].stride = 24u;
            sr.stream_dirty |= 1u; st.stream_dirty |= 1u; sr.dirty |= SA2V_DIRTY_STREAMS; st.dirty |= SA2V_DIRTY_STREAMS;
            rb.draw(rb.ctx, &sr, &gd); ncx_clear_dirty(&sr);
            tb.draw(tb.ctx, &st, &gd); ncx_clear_dirty(&st);
        }
    }
    sa2v_gfx_thread_fence(t);
    CHECK(sa2v_gfx_ncx_n[0] - n0 == 6u && sa2v_gfx_ncx_n[1] - n1 == 6u);
    CHECK(ref.n == got.n);
    /* Verify every draw hash matches (values of all registers, stream 0, indices, textures, draw args) */
    CHECK(same(&ref, &got, "ncx_draw sequence matches reference"));
    sa2v_gfx_thread_shutdown(t); digest_free(&ref); digest_free(&got);
    sa2v_rv2n_b = 0;
}

int main(int argc, char **argv) {
    { extern int sa2v_gfx_dfast; if (getenv("SA2V_GT_DFAST")) sa2v_gfx_dfast = atoi(getenv("SA2V_GT_DFAST")); }   /* trace replays with the dfast path (0/1/2) */
    if (getenv("SA2V_GT_DFAST_ONLY")) { test_dfast(); printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail); return g_fail ? 1 : 0; }
    if (getenv("SA2V_GT_PLOCK_ONLY")) { test_plock(); printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail); return g_fail ? 1 : 0; }
    if (getenv("SA2V_GT_V2X_ONLY")) { test_v2x(); printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail); return g_fail ? 1 : 0; }
    if (getenv("SA2V_GT_RUNTEX_ONLY")) { test_run_tex(); printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail); return g_fail ? 1 : 0; }
    if (getenv("SA2V_GT_NCX_ONLY")) { test_ncx_draw(); printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail); return g_fail ? 1 : 0; }
    { extern int sa2v_rv2n_b, sa2v_run_tex; if (getenv("SA2V_GT_RV2N_B")) sa2v_rv2n_b = atoi(getenv("SA2V_GT_RV2N_B")); if (getenv("SA2V_GT_RUN_TEX")) sa2v_run_tex = atoi(getenv("SA2V_GT_RUN_TEX")); }   /* trace replays with the run paths on */
    if (getenv("SA2V_GT_TRACE_ONLY")) {       /* ce60-mechgpu: only the recorded-trace proofs (the ASan splice / plock suites took ~13 of 17 min per process) */
        for (int i = 1; i < argc; i++) test_trace(argv[i]);
        printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail); return g_fail ? 1 : 0;
    }
    if (getenv("SA2V_GT_SPLICE_ONLY")) { test_splice(); printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail); return g_fail ? 1 : 0; }
    test_up_placed();
    test_codec();
    test_plock();
    test_short_wrap();
    test_lend();
    test_exit();
    test_splice();
    if (!getenv("SA2V_GT_STREAM_ONLY")) { test_dfast(); test_v2x(); test_run_tex(); test_ncx_draw(); { extern int sa2v_rv2n_b, sa2v_run_tex; if (getenv("SA2V_GT_RV2N_B")) sa2v_rv2n_b = atoi(getenv("SA2V_GT_RV2N_B")); if (getenv("SA2V_GT_RUN_TEX")) sa2v_run_tex = atoi(getenv("SA2V_GT_RUN_TEX")); } test_synth(); test_nod3d(); test_contract(); test_pkt_thread(); test_pkt_oversized(); test_pkt_contract(); test_pkt_equivalence(); }
    if (getenv("SA2V_GT_TAPTEST")) {          /* write a synthetic stream through the tap, then replay it like a game trace */
        const char *p = getenv("SA2V_GT_TAPTEST"); int pp; FILE *f; size_t L = strlen(p);
        char cmd[1200]; snprintf(cmd, sizeof cmd, "gzip -1 > '%s'", p);
        if (L > 3 && !strcmp(p + L - 3, ".gz")) { f = popen(cmd, "w"); pp = 1; } else { f = fopen(p, "wb"); pp = 0; }
        digest g; memset(&g, 0, sizeof g); sa2v_gfx_backend in = digest_backend(&g);
        sa2v_gfx_backend tb = sa2v_gfx_tap_backend(&in, f, 0);
        synth(&tb, 4242, 8000, 300u << 10, 0);
        close_trace(f, pp);
        printf("tap: wrote %zu calls to %s\n", g.n, p);
        test_trace(p);
        digest_free(&g);
    }
    for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "--ops") && i + 1 < argc) test_ops(argv[++i]); else test_trace(argv[i]); }
    printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
