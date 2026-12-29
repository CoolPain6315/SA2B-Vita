/* Host micro-benchmark of the GXM submission thread's PRODUCER side (the main thread's cost per draw with gxm_thread=1):
 * a front-end-like loop changes a few VS constant registers (+ a stream source / texture / render state some draws), calls
 * draw through the thread backend (inner backend: a no-op, so the worker keeps up) and clears the dirty masks as
 * sa2v_d3d9.c's clear_dirty does. Prints ns per draw for each shape. Build/run: make -C runtime bench-gfx-thread */
#include "sa2v_gfx_thread.h"
#include "sa2v_pkt_apply.h"
#include "sa2v_plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static void nop_draw(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d) { (void)c; (void)s; (void)d; }
static void nop_present(void *c, const sa2v_gfx_state *s) { (void)c; (void)s; }
static void nop_dev(void *c, const sa2v_gfx_device_desc *d) { (void)c; (void)d; }
static void nop_pkt(void *c, const sa2v_gfx_state *s, const sa2v_pkt_record *r, const void *dl, uint32_t db) { (void)c; (void)s; (void)r; (void)dl; (void)db; }
static double now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }
static void clear_dirty(sa2v_gfx_state *s) {
    const uint32_t c = s->dirty; if (!c) return; s->dirty = 0;
    if (c & SA2V_DIRTY_RS) memset(s->rs_dirty, 0, sizeof s->rs_dirty);
    if (c & SA2V_DIRTY_SAMPLERS) memset(s->ss_dirty, 0, sizeof s->ss_dirty);
    if (c & SA2V_DIRTY_TEXTURES) s->tex_dirty = 0;
    if (c & SA2V_DIRTY_STREAMS) s->stream_dirty = 0;
    if (c & SA2V_DIRTY_VSF) memset(s->vsf_dirty, 0, sizeof s->vsf_dirty);
    if (c & SA2V_DIRTY_PSF) memset(s->psf_dirty, 0, sizeof s->psf_dirty);
    if (c & SA2V_DIRTY_INTBOOL) s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0;
}
/* ---- Stage 2a (H-B, 2026-10-28): one land-table-like mesh set per draw, two sets alternating so every set changes the state.
 * A set = VS, PS, declaration, stream 0, 2 textures, 6 render states, 4 sampler states, constant lanes c0-c3 (per-draw matrix),
 * c4-c7 (per frame), c20-c23 (material, per set), PS c0 (per set). COM: every setter compare-and-set with its dirty bits, then
 * draw. Packet: render / sampler states with dirty bits (not in the record), the record's fields and the changed lanes written
 * without dirty bits (mode 0) or with them (mode 1: the delta runs stay empty), then draw_packet. Host numbers, producer side. */
typedef struct { uint32_t vs, ps, decl, vb, off, stride, tex[2], rs[6], ss[4]; float mat[4][4], mps[1][4]; sa2v_pkt_record rec; } bset;
static const uint16_t b_rs[6] = { 22, 23, 27, 19, 20, 15 };
static const uint8_t b_ss[4][2] = { {0, 5}, {0, 6}, {1, 5}, {1, 1} };
static inline void bs_u(sa2v_gfx_state *s, uint32_t *f, uint32_t v, uint32_t cat, int dirty) { if (*f != v) { *f = v; if (dirty) s->dirty |= cat; } }
static inline void bs_rs(sa2v_gfx_state *s, uint32_t i, uint32_t v) { if (s->rs[i] != v) { s->rs[i] = v; s->rs_dirty[i >> 5] |= 1u << (i & 31u); s->dirty |= SA2V_DIRTY_RS; } }
static inline void bs_ss(sa2v_gfx_state *s, uint32_t st, uint32_t ty, uint32_t v) { if (s->ss[st][ty] != v) { s->ss[st][ty] = v; s->ss_dirty[st] |= (uint16_t)(1u << ty); s->dirty |= SA2V_DIRTY_SAMPLERS; } }
static inline int bs_c(sa2v_gfx_state *s, int ps, uint32_t reg, uint32_t n, const float (*v)[4], int dirty) {
    float (*r)[4] = ps ? s->psf : s->vsf; uint32_t *dm = ps ? s->psf_dirty : s->vsf_dirty; int ch = 0;
    for (uint32_t i = 0; i < n; i++) if (memcmp(r[reg + i], v[i], 16)) { memcpy(r[reg + i], v[i], 16); ch = 1; if (dirty) { dm[(reg + i) >> 5] |= 1u << ((reg + i) & 31u); s->dirty |= ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF; } }
    return ch;
}
static void bs_common(sa2v_gfx_state *s, const bset *z, int dirty) {
    bs_u(s, &s->vs, z->vs, SA2V_DIRTY_VS, dirty); bs_u(s, &s->ps, z->ps, SA2V_DIRTY_PS, dirty); bs_u(s, &s->decl, z->decl, SA2V_DIRTY_DECL, dirty);
    sa2v_gfx_stream *t = &s->stream[0];
    if (t->vb != z->vb || t->offset != z->off || t->stride != z->stride) { t->vb = z->vb; t->offset = z->off; t->stride = z->stride; if (dirty) { s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS; } }
    for (int i = 0; i < 2; i++) if (s->tex[i] != z->tex[i]) { s->tex[i] = z->tex[i]; if (dirty) { s->tex_dirty |= (uint16_t)(1u << i); s->dirty |= SA2V_DIRTY_TEXTURES; } }
}
static void bench_sets(int threaded, unsigned N) {
    static bset sets[2];
    for (int k = 0; k < 2; k++) {
        bset *z = &sets[k]; memset(z, 0, sizeof *z);
        z->vs = 3u + k; z->ps = 5u + k; z->decl = 7u + k; z->vb = 9u + k; z->off = 64u * k; z->stride = 24u + 4u * k; z->tex[0] = 11u + k; z->tex[1] = 13u + k;
        for (int i = 0; i < 6; i++) z->rs[i] = 1u + (uint32_t)((i + k) % 3); for (int i = 0; i < 4; i++) z->ss[i] = 1u + (uint32_t)((i * k) % 3);
        for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) z->mat[i][j] = (float)(i * 4 + j + 100 * k);
        z->mps[0][0] = (float)k;
        sa2v_pkt_record *r = &z->rec;                                         /* built once, as H-A's packet table holds it */
        r->pipe_cache = 1u + (uint32_t)k; r->vs_id = z->vs; r->ps_id = z->ps; r->decl_id = z->decl; r->vb_id = z->vb; r->vb_offset = z->off; r->vb_stride = z->stride;
        r->prim = 4; r->count = 20; r->ntex = 2; r->tex[0].stage = 0; r->tex[0].tex_id = z->tex[0]; r->tex[1].stage = 1; r->tex[1].tex_id = z->tex[1];
    }
    static const char *names[3] = { "COM sequence (13 setters + 16 const regs, draw)", "packet, record fields w/o dirty bits (delta runs)", "packet, record fields with dirty bits (no runs)  " };
    for (int mode = 0; mode < 3; mode++) {
        sa2v_gfx_backend in; memset(&in, 0, sizeof in);
        in.draw = nop_draw; in.present = nop_present; in.device_create = nop_dev; in.draw_packet = nop_pkt;
        sa2v_gfx_thread *t = NULL; sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.core = -1;
        sa2v_gfx_backend be = threaded ? sa2v_gfx_thread_backend(&in, &cfg, &t) : in;
        sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd); be.device_create(be.ctx, &dd);
        static sa2v_gfx_state st; memset(&st, 0, sizeof st);
        static uint8_t dl[1024];
        float frame[4][4] = {{0}}, drawm[4][4] = {{0}};
        double best = 1e30; uint64_t bytes0 = 0, rec0 = 0, bytes1 = 0, rec1 = 0;
        for (int rep = 0; rep < 5; rep++) {
            if (t) { const sa2v_gfx_thread_stats *q = sa2v_gfx_thread_stats_get(t); bytes0 = (uint64_t)q->bytes_hi << 32 | q->bytes_lo; rec0 = q->records; }
            const double t0 = now_ns();
            for (unsigned i = 0; i < N; i++) {
                const bset *z = &sets[i & 1u];
                drawm[3][0] = (float)i;                                          /* the per-draw matrix always changes */
                if ((i & 511u) == 0) frame[0][0] = (float)i;                      /* frame lanes once per "frame" */
                for (int k = 0; k < 6; k++) bs_rs(&st, b_rs[k], z->rs[k]);
                for (int k = 0; k < 4; k++) bs_ss(&st, b_ss[k][0], b_ss[k][1], z->ss[k]);
                if (mode == 0) {
                    bs_common(&st, z, 1);
                    bs_c(&st, 0, 0, 4, (const float (*)[4])drawm, 1); bs_c(&st, 0, 4, 4, (const float (*)[4])frame, 1);
                    bs_c(&st, 0, 20, 4, (const float (*)[4])z->mat, 1); bs_c(&st, 1, 0, 1, (const float (*)[4])z->mps, 1);
                    sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = 4; d.prim_count = 20; d.vertices = 60;
                    be.draw(be.ctx, &st, &d);
                } else {
                    const int wd = mode == 2;
                    bs_common(&st, z, wd);
                    sa2v_pkt_record r = z->rec;
                    uint32_t db = 0;
                    if (bs_c(&st, 0, 0, 4, (const float (*)[4])drawm, wd) && !wd) { db += sa2v_pkt_delta_put(dl + db, 0, 4, (const float (*)[4])drawm); r.ndelta_vs++; }
                    if (bs_c(&st, 0, 4, 4, (const float (*)[4])frame, wd) && !wd) { db += sa2v_pkt_delta_put(dl + db, 4, 4, (const float (*)[4])frame); r.ndelta_vs++; }
                    if (bs_c(&st, 0, 20, 4, (const float (*)[4])z->mat, wd) && !wd) { db += sa2v_pkt_delta_put(dl + db, 20, 4, (const float (*)[4])z->mat); r.ndelta_vs++; }
                    if (bs_c(&st, 1, 0, 1, (const float (*)[4])z->mps, wd) && !wd) { db += sa2v_pkt_delta_put(dl + db, 0, 1, (const float (*)[4])z->mps); r.ndelta_ps++; }
                    be.draw_packet(be.ctx, &st, &r, db ? dl : NULL, db);
                }
                clear_dirty(&st);
                if ((i & 511u) == 511u) be.present(be.ctx, &st);
            }
            const double ns = (now_ns() - t0) / N;
            if (ns < best) { best = ns; if (t) { const sa2v_gfx_thread_stats *q = sa2v_gfx_thread_stats_get(t); bytes1 = ((uint64_t)q->bytes_hi << 32 | q->bytes_lo) - bytes0; rec1 = q->records - rec0; } }
        }
        if (t) printf("%s: %6.1f ns per draw, %5.1f B per record (best of 5 x %u)\n", names[mode], best, rec1 ? (double)bytes1 / rec1 : 0.0, N);
        else printf("%s: %6.1f ns per draw (best of 5 x %u)\n", names[mode], best, N);
        if (t) sa2v_gfx_thread_shutdown(t);
    }
}

int main(int argc, char **argv) {
    const unsigned N = argc > 1 ? (unsigned)atoi(argv[1]) : 1000000;
    printf("=== Stage 2a mesh sets: COM sequence vs draw_packet\n--- direct (no-op backend: front-end state writes only)\n");
    bench_sets(0, N);
    printf("--- thread backend (producer side: state writes + ring record)\n");
    bench_sets(1, N);
    printf("=== the original shapes\n");
    sa2v_gfx_backend in; memset(&in, 0, sizeof in);
    in.draw = nop_draw; in.present = nop_present; in.device_create = nop_dev;
    static sa2v_gfx_state st; memset(&st, 0, sizeof st);
    static const struct { const char *what; unsigned vsregs, psregs; int stream, tex, rs; } cases[] = {
        {"4 VS regs                               ", 4, 0, 0, 0, 0},
        {"4 VS regs + stream source               ", 4, 0, 1, 0, 0},
        {"8 VS regs + 2 PS regs + stream + texture", 8, 2, 1, 1, 0},
        {"8 VS + 2 PS + stream + texture + 2 RS + 1 SS", 8, 2, 1, 1, 1},
        {"nothing changed                         ", 0, 0, 0, 0, 0},
    };
    for (int threaded = 0; threaded < 2; threaded++) {
        sa2v_gfx_thread *t = NULL; sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.core = -1; if (getenv("RING_KB")) cfg.ring_kb = (uint32_t)atoi(getenv("RING_KB")); if (getenv("BATCH")) cfg.batch = (uint32_t)atoi(getenv("BATCH"));
        sa2v_gfx_backend be = threaded ? sa2v_gfx_thread_backend(&in, &cfg, &t) : in;
        sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd); dd.width = 960; dd.height = 544; be.device_create(be.ctx, &dd);
        printf("--- %s\n", threaded ? "thread backend (producer side)" : "direct (no-op backend: front-end loop only)");
        for (unsigned c = 0; c < sizeof cases / sizeof cases[0]; c++) {
            double best = 1e30;
            for (int rep = 0; rep < 5; rep++) {
                const double t0 = now_ns();
                for (unsigned i = 0; i < N; i++) {
                    for (unsigned k = 0; k < cases[c].vsregs; k++) { unsigned r = (i * 3u + k * 5u) & 255u; st.vsf[r][0] = (float)i; st.vsf_dirty[r >> 5] |= 1u << (r & 31); st.dirty |= SA2V_DIRTY_VSF; }
                    for (unsigned k = 0; k < cases[c].psregs; k++) { unsigned r = k; st.psf[r][1] = (float)i; st.psf_dirty[0] |= 1u << r; st.dirty |= SA2V_DIRTY_PSF; }
                    if (cases[c].stream) { st.stream[0].vb = 1 + (i & 7); st.stream_dirty |= 1; st.dirty |= SA2V_DIRTY_STREAMS; }
                    if (cases[c].tex) { st.tex[0] = 1 + (i & 3); st.tex_dirty |= 1; st.dirty |= SA2V_DIRTY_TEXTURES; }
                    if (cases[c].rs) { st.rs[7] = i; st.rs[27] = i; st.rs_dirty[0] |= 0x08000080u; st.ss[0][5] = i; st.ss_dirty[0] |= 1u << 5; st.dirty |= SA2V_DIRTY_RS | SA2V_DIRTY_SAMPLERS; }
                    sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.prim = 4; d.prim_count = 20; d.vertices = 60;
                    be.draw(be.ctx, &st, &d);
                    clear_dirty(&st);
                    if ((i & 511u) == 511u) be.present(be.ctx, &st);
                }
                const double ns = (now_ns() - t0) / N;
                if (ns < best) best = ns;
            }
            printf("%s: %6.1f ns per draw (best of 5 x %u)\n", cases[c].what, best, N);
        }
        if (t) { char line[512]; sa2v_gfx_thread_stats_line(t, line, sizeof line); printf("%s\n", line); sa2v_gfx_thread_shutdown(t); }
    }
    return 0;
}
