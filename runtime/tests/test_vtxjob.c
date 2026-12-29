/* test_vtxjob.c: host tests of the deferred vertex jobs (runtime/native/sa2v_vtxjob.c; vtx-jobs helper 2026-10-28).
 * Two guest memories start identical: A runs the REAL inline natives (sub_42e440 from sa2v_native_ninja.c, sub_42ed60
 * from sa2v_native_ninja2.c), B runs the same calls through the job hooks (a real worker thread). Checked per call:
 * every register, ESP and the 0x42ED60 frame temporaries; after each model: the whole vertex array; the gathered vertex
 * bytes of the 2c compact draws: A gathers inline (sa2v_cpk_build) and draws on a digest backend directly, B builds with
 * defer = 1 and draws through the GXM submission thread's draw_up_fill (the job writes into the ring, the thread waits).
 *   T1 random models: 29h / 2Ch chunks (modes 0, 1, 2, 7: stores, weighted adds, the -1 marker, no store), overlapping
 *      slot ranges (V1 order), PC24 and PC53, counts 0..300, inline (not eligible) calls between deferred ones (V2 sync);
 *   T2 rule V3: B's source vertices and matrix are overwritten right after each post (before the job can run): the
 *      job must still use the values at post time;
 *   T4 vtx_clip (2026-10-30): flag-path models (begin eligible 2) whose loops run in copy mode (flag 0; 0x42ED60's chain of
 *      scalings starts from the stack garbage), deferred with sa2v_vj_clip = 1, inline with 0 (models 300..449);
 *   T3 2c: deferred builds with cache hits and misses, arena flushes (sync), nocache (late slots), the gather job bytes
 *      equal the inline gather; digests of the draw streams A (direct) and B (thread + fill) are identical.
 * Run under ASan/UBSan (make test) and ThreadSanitizer (make tsan-vtxjob). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"
#include "sa2v_vtxjob.h"
extern int sa2v_vtx_garden_inline;
#include "sa2v_chunkpkt.h"
#include "sa2v_gfx_thread.h"

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; if (fails < 30) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

typedef void *gfn(void *, uint32_t, void *);
gfn sub_42e440, sub_42ed60;
int sa2v_chunkpkt_mode_now(void) { return CPK_ON; }    /* (sa2v_chunkpkt_hook.c in the game) */

#define GSIZE  0x02700000u
#define MATP   0x01A557FCu    /* the current-matrix pointer */
#define VBUF   0x025EFE48u
#define VBUFN  0x025EFE4Cu
#define MAT    0x01000000u
#define ARR    0x02000000u    /* vertex array, 0x4000 * 64 bytes */
#define SRC    0x00800000u
#define STR    0x00600000u    /* the {dst, src, count} struct */
#define ESP0   0x00700000u
#define LIST   0x01200000u
#define UPBUF  0x01300000u
static uint8_t *GA, *GB, SA[4096], SB[4096];
static int g_big;   /* T_BIG=1: vtx_big on; one chunk in ten has 1,200..4,700 entries (28..131 KB of source: over the 32 KB cap, some over the 128 KB segment) */
static uint32_t rng = 0x1234567u;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static float rf(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFFF) / 16777216.0f; }
static void w32(uint8_t *g, uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }
static uint32_t r32(const uint8_t *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
static void wf(uint8_t *g, uint32_t a, float f) { memcpy(g + a, &f, 4); }
static void both32(uint32_t a, uint32_t v) { w32(GA, a, v); w32(GB, a, v); }

static void set_state(uint8_t *s, uint32_t eax, uint32_t ebx, uint32_t esp, int p24) {
    memset(s, 0, sizeof SA);
    memcpy(s + HOST_EAX, &eax, 4); memcpy(s + HOST_EBX, &ebx, 4); memcpy(s + HOST_ESP, &esp, 4);
    const uint32_t ecx = 0xC0C0C0C0u, edx = 0xD0D0D0D0u; memcpy(s + HOST_ECX, &ecx, 4); memcpy(s + HOST_EDX, &edx, 4);
    const uint16_t cw = p24 ? 0x007F : 0x027F; memcpy(s + HOST_FPU_CW, &cw, 2);
}
static int regs_equal(void) {
    static const int off[] = { HOST_EAX, HOST_ECX, HOST_EDX, HOST_ESP };
    for (unsigned i = 0; i < 4; i++) if (memcmp(SA + off[i], SB + off[i], 4)) return 0;
    return 1;
}
static void new_matrix(void) {
    for (int k = 0; k < 12; k++) { const float v = (k % 4 == 3) ? rf(-500, 500) : rf(-1.5f, 1.5f); wf(GA, MAT + 4u * k, v); wf(GB, MAT + 4u * k, v); }
    both32(MATP, MAT);
}
/* one vertex chunk call on both memories: type 0x29 (stride 18h) or 0x2C (stride 1Ch, word = weight << 16 | index) */
static void chunk(int type, int deferred, int p24, int clobber, int xform) {
    int32_t n = (int32_t)(rnd() % 301u) - (rnd() % 16u == 0 ? 5 : 0);
    if (g_big && rnd() % 10u == 0) n = 1200 + (int32_t)(rnd() % 3500u);
    const uint32_t first = rnd() % 0x3000u, dst = ARR + first * 0x20u, stride = type == 0x29 ? 0x18u : 0x1Cu;
    const uint32_t src = SRC + (rnd() % 1024u) * 4u, mode = (rnd() % 8u == 0) ? 7u : rnd() % 3u;
    for (int32_t i = 0; i < (n > 0 ? n : 0); i++) {
        for (int k = 0; k < 6; k++) { const float v = rnd() % 64u == 0 ? 0.0f : (k < 3 ? rf(-300, 300) : rf(-1, 1)); wf(GA, src + i * stride + 4u * k, v); wf(GB, src + i * stride + 4u * k, v); }
        if (type == 0x2C) both32(src + i * stride + 0x18u, (rnd() % 256u) << 16 | ((first + rnd() % 400u) & 0x3FFFu));
    }
    both32(STR, type == 0x2C ? ARR : dst); both32(STR + 4, src); both32(STR + 8, (uint32_t)n);
    const uint32_t E = ESP0 - (rnd() % 16u) * 4u;
    both32(E, 0x0042D1F5u); both32(E + 4, xform ? 1u : 0u); /* return address, the xform flag (0: copy mode, the clip/light-flag path) */
    for (int k = 1; k <= 8; k++) { const uint32_t v = rnd(); both32(E - 4u * k, v); }   /* stack garbage below ESP */
    set_state(SA, STR, mode, E, p24); set_state(SB, STR, mode, E, p24);
    const sa2v_vj_hooks *vj = sa2v_vj_hooks_p;
    if (type == 0x29) sub_42e440(SA, 0, GA); else sub_42ed60(SA, 0, GA);
    if (deferred) { if (type == 0x29) vj->xf29(SB, 0, GB); else vj->xf2c(SB, 0, GB); }
    else { if (type == 0x29) sub_42e440(SB, 0, GB); else sub_42ed60(SB, 0, GB); }   /* (begin() waited for the queue) */
    CHECK(regs_equal(), "type %x n %d mode %u p24 %d: registers", type, n, mode, p24);
    CHECK(memcmp(GA + E - 0x20, GB + E - 0x20, 0x28) == 0, "type %x n %d: frame temporaries / stack", type, n);
    if (clobber && deferred) {                               /* T2: main overwrites the source and the matrix at once */
        for (int32_t i = 0; i < (n > 0 ? n : 0); i++) for (int k = 0; k < 7; k++) w32(GB, src + i * stride + 4u * k, rnd());
        for (int k = 0; k < 12; k++) w32(GB, MAT + 4u * k, rnd());
        for (int32_t i = 0; i < (n > 0 ? n : 0); i++) for (int k = 0; k < 7; k++) w32(GB, src + i * stride + 4u * k, r32(GA, src + i * stride + 4u * k));
        for (int k = 0; k < 12; k++) w32(GB, MAT + 4u * k, r32(GA, MAT + 4u * k));
    }
}

/* ---- draw digests: A direct, B through the GXM submission thread */
typedef struct { uint64_t h; uint32_t draws; } digest;
static uint64_t fnv(uint64_t h, const void *p, size_t n) { const uint8_t *b = (const uint8_t *)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 0x100000001B3ull; } return h; }
static void d_draw_up(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    (void)st; digest *g = (digest *)c;
    g->h = fnv(fnv(fnv(g->h, d, sizeof *d), v, vb), ix, ib); g->draws++;
}
static void d_nop(void *c) { (void)c; }
static void d_dev(void *c, const sa2v_gfx_device_desc *d) { (void)c; (void)d; }
static sa2v_gfx_backend digest_be(digest *g) {
    sa2v_gfx_backend b; memset(&b, 0, sizeof b);
    b.name = "digest"; b.ctx = g; b.draw_up = d_draw_up; b.begin_scene = d_nop; b.end_scene = d_nop; b.device_create = d_dev;
    return b;
}

/* a strip list of `ns` strips with entries {slot, u, v} at LIST (both memories) */
static uint32_t make_list(uint32_t first, uint32_t span) {
    const uint32_t ns = 1u + rnd() % 6u; uint32_t p = LIST;
    for (uint32_t k = 0; k < ns; k++) {
        const int16_t c = (int16_t)((3 + (int)(rnd() % 40u)) * ((rnd() & 1u) ? 1 : -1));
        memcpy(GA + p, &c, 2); memcpy(GB + p, &c, 2); p += 2;
        for (int j = 0; j < (c < 0 ? -c : c); j++) {
            const int16_t e[3] = { (int16_t)(first + rnd() % span), (int16_t)(rnd() % 256u), (int16_t)(rnd() % 256u) };
            memcpy(GA + p, e, 6); memcpy(GB + p, e, 6); p += 6;
        }
    }
    return ns;
}
static sa2v_gfx_backend beA, beB; static digest dA, dB; static sa2v_gfx_thread *th;
static uint32_t ncpk_def, ncpk_late;
static void strip_draw(uint32_t first) {
    sa2v_cpk_in in; memset(&in, 0, sizeof in);
    in.list = LIST; in.nstrip = make_list(first, 200u); in.varr = ARR; in.uv16 = rnd() & 1u; in.base = UPBUF; in.off = 0;
    both32(0x01933F04u, 0); GA[0x01A5570Au] = GB[0x01A5570Au] = 0;
    both32(0x01933F00u, 0); both32(0x01933EFCu, 0); both32(0x01933F08u, 0);
    sa2v_cpk_draw da, db; sa2v_cpk_globals ga, gb;
    const int ra = sa2v_cpk_build(GA, &in, 32u, &da, &ga);
    if (ra) return;
    static uint8_t va[SA2V_CPK_MAXV * 32u]; memcpy(va, da.vtx, da.nvtx * 32u);   /* (the next build reuses the scratch) */
    static uint16_t ia[SA2V_CPK_MAXV]; memcpy(ia, da.idx, da.nexp * 2u);
    const int rb = sa2v_cpk_build2(GB, &in, 32u, &db, &gb, sa2v_vj_mode() == 1);   /* paused (live A/B): inline gather, as sa2v_chunkpkt_hook.c */
    CHECK(rb == ra && db.nvtx == da.nvtx && db.nexp == da.nexp && memcmp(db.idx, ia, da.nexp * 2u) == 0, "2c deferred topology");
    sa2v_gfx_draw d; memset(&d, 0, sizeof d);
    d.prim = 5; d.prim_count = da.nexp - 2u; d.vertices = da.nvtx; d.stride = 32; d.indexed = 1; d.index_format = 101; d.up = 1;
    static sa2v_gfx_state st;
    beA.draw_up(beA.ctx, &st, &d, va, da.nvtx * 32u, ia, da.nexp * 2u);
    if (!db.vtx) {
        ncpk_def++;
        const struct sa2v_gfx_fill *f = sa2v_vj_gather_fill(GB, in.varr, db.nvtx, db.slot, db.uv);
        beB.draw_up_fill(beB.ctx, &st, &d, db.nvtx * 32u, db.idx, db.nexp * 2u, f);
    } else { ncpk_late++; beB.draw_up(beB.ctx, &st, &d, db.vtx, db.nvtx * 32u, db.idx, db.nexp * 2u); }
}

/* vtx_pool: OP_AUX jobs are barriers (FIFO, never two at once, never next to a vertex op); T_POOL=0/1/2 and T_STEAL=0/1/3 select the configuration (make test-vtxpool) */
extern int sa2v_vtx_steal;
static uint32_t aux_ctr, aux_bad, aux_active_max; static volatile uint32_t aux_active;
static void aux_fn(void *a) {
    const uint32_t now = __atomic_add_fetch(&aux_active, 1u, __ATOMIC_SEQ_CST);
    if (now > aux_active_max) aux_active_max = now;
    if (aux_ctr != (uint32_t)(uintptr_t)a) aux_bad++;
    if (((uintptr_t)a & 63u) == 0) { volatile uint32_t x = 0; for (int i = 0; i < 20000; i++) x += (uint32_t)i; }
    aux_ctr++;
    __atomic_sub_fetch(&aux_active, 1u, __ATOMIC_SEQ_CST);
}
static void aux_burst(int n) {
    uint32_t last = 0; const uint32_t base = aux_ctr;
    for (int i = 0; i < n; i++) { last = sa2v_vj_aux_post(aux_fn, (void *)(uintptr_t)(base + (uint32_t)i)); CHECK(last != 0, "aux post"); if (i % 97 == 96) sa2v_vj_aux_wait(last); }
    sa2v_vj_aux_wait(last);
    CHECK(aux_ctr == base + (uint32_t)n && aux_bad == 0 && aux_active_max == 1, "aux order: ran %u of %d, out of order %u, max concurrent %u", aux_ctr - base, n, aux_bad, aux_active_max);
}
int main(void) {
    GA = (uint8_t *)calloc(1, GSIZE); GB = (uint8_t *)calloc(1, GSIZE);
    if (!GA || !GB) { printf("no memory\n"); return 1; }
    both32(VBUF, ARR); both32(VBUFN, 0x4000u);
    for (uint32_t a = ARR; a < ARR + 0x100000u; a += 4) both32(a, rnd());       /* stale slot contents */
    sa2v_vj_cfg c; sa2v_vj_cfg_default(&c); c.mode = 1; c.core = -1; c.prio = 0; c.spin = 50;   /* short spin: sleeps and wakes too */
    if (getenv("T_POOL")) { c.pool = atoi(getenv("T_POOL")); c.pool_core = -1; c.pool_spin = 50; }
    if (getenv("T_STEAL")) sa2v_vtx_steal = atoi(getenv("T_STEAL"));
    g_big = getenv("T_BIG") && atoi(getenv("T_BIG"));
    printf("config: vtx_pool %d vtx_steal %d\n", c.pool, sa2v_vtx_steal);
    CHECK(sa2v_vj_start(&c) == 0 && sa2v_vj_hooks_p, "worker start");
    beA = digest_be(&dA);
    { sa2v_gfx_backend in = digest_be(&dB); sa2v_gfx_thread_cfg tc; sa2v_gfx_thread_cfg_default(&tc); tc.core = -1; tc.ring_kb = 256; tc.spin = 50;
      beB = sa2v_gfx_thread_backend(&in, &tc, &th); }
    CHECK(th && beB.draw_up_fill, "GXM thread with draw_up_fill");
    const sa2v_vj_hooks *vj = sa2v_vj_hooks_p;
    int models = 0, inl = 0, paused = 0, npaused = 0, nclip = 0;
    for (int m = 0; m < 1500 && vj && th; m++) {
        if (m % 150 == 149) {                                /* live A/B (sa2v_vj_pause): pause / resume at a model boundary */
            paused = !paused;
            CHECK(sa2v_vj_pause(paused) == 0, "pause(%d) at model %d", paused, m);
            CHECK((sa2v_vj_hooks_p != NULL) == !paused && sa2v_vj_mode() == (paused ? 0 : 1), "hooks / mode after pause(%d)", paused);
        }
        if (paused) npaused++;
        sa2v_vtx_big = g_big && !(m >= 1000 && m < 1150);   /* live switch off for a while: the extra ring segment is released at the next call, re-allocated after */
        const uint32_t r5 = rnd() % 5u;
        const int p24 = (rnd() & 3u) != 0, eligible = r5 == 0 ? 0 : r5 == 1 ? 2 : 1, clobber = m % 3 == 0;
        sa2v_vj_clip = !(m >= 300 && m < 450);
        const int xform = eligible == 2 ? 0 : eligible == 1 ? 1 : (int)(rnd() & 1u);
        new_matrix();
        /* scene rule: models 600-660 sit in Chao World area 2 with vtx_garden_inline=1; 660-700 same but key off; 700-740 key on in a stage (13) */
        { const int gd = m >= 600 && m < 660, off = m >= 660 && m < 700;
          sa2v_vtx_garden_inline = !off && m >= 600 && m < 740;
          const uint32_t lv = (gd || off) ? 90u : (m >= 700 && m < 740) ? 13u : 0u, ar = (gd || off) ? 2u : 0u;
          memcpy(GA + 0x01934B70u, &lv, 4); memcpy(GB + 0x01934B70u, &lv, 4); memcpy(GA + 0x0134046Cu, &ar, 4); memcpy(GB + 0x0134046Cu, &ar, 4); }
        const int ginl = sa2v_vtx_garden_inline && m >= 600 && m < 660;
        const int def = paused ? 0 : vj->begin(SB, GB, eligible);   /* paused: the natives run inline, as with hooks NULL */
        CHECK(paused || def == (!ginl && (eligible == 1 || (eligible == 2 && sa2v_vj_clip))), "begin %d eligible %d clip %d", def, eligible, sa2v_vj_clip);
        CHECK(paused || sa2v_vj_mode() == (ginl ? 0 : 1), "mode %d in a garden %d", sa2v_vj_mode(), ginl);
        if (!def) inl++;
        if (def && eligible == 2) nclip++;
        const int nch = 1 + (int)(rnd() % 5u);
        for (int k = 0; k < nch; k++) chunk((rnd() & 1u) ? 0x29 : 0x2C, def, p24, clobber, xform);
        if (def) vj->flush();
        const int nd = (int)(rnd() % 4u);
        for (int k = 0; k < nd; k++) strip_draw(rnd() % 0x2F00u);
        if (def) vj->end();
        if (m % 50 == 49) {                                  /* compare the arrays (the queue first) */
            if (!paused) vj->sync();
            CHECK(memcmp(GA + ARR, GB + ARR, 0x100000u) == 0, "vertex array after model %d", m);
        }
        if (m == 700) sa2v_cpk_nocache = 1;                  /* late-slot path */
        if (m == 900) sa2v_cpk_nocache = 0;
        models++;
    }
    if (paused) CHECK(sa2v_vj_pause(0) == 0, "resume");
    vj->sync();
    CHECK(memcmp(GA + ARR, GB + ARR, 0x100000u) == 0, "vertex array at the end");
    CHECK(npaused > 400, "coverage: %d models while paused", npaused);
    CHECK(nclip > 100 && sa2v_vj_stats_g.opscp29 > 50 && sa2v_vj_stats_g.opscp2c > 50, "coverage: clip models %d cp29 %u cp2c %u", nclip,
          sa2v_vj_stats_g.opscp29, sa2v_vj_stats_g.opscp2c);
    sa2v_gfx_thread_fence(th);
    CHECK(dA.draws == dB.draws && dA.h == dB.h, "draw digests: direct %u %016llx, thread + fill %u %016llx", dA.draws,
          (unsigned long long)dA.h, dB.draws, (unsigned long long)dB.h);
    char line[1000]; sa2v_vj_line(line, sizeof line);
    printf("%d models (%d inline), %u deferred strip draws, %u late-slot draws, arena flushes %u\n%s\n", models, inl, ncpk_def, ncpk_late,
           sa2v_cpk_stats_g.cache_flush, line);
    CHECK(ncpk_def > 100 && sa2v_cpk_stats_g.cache_flush > 0, "coverage: deferred draws %u flushes %u", ncpk_def, sa2v_cpk_stats_g.cache_flush);
    if (g_big) CHECK(sa2v_vj_stats_g.big_ops > 100 && sa2v_vj_stats_g.big_grows >= 2 && sa2v_vj_stats_g.big_frees >= 1 && sa2v_vj_stats_g.big_fail == 0 && sa2v_vj_stats_g.too_big > 0,
                     "vtx_big coverage: big ops %u (%llu KB) grows %u frees %u fail %u too_big (over one segment) %u", sa2v_vj_stats_g.big_ops, (unsigned long long)(sa2v_vj_stats_g.big_bytes >> 10),
                     sa2v_vj_stats_g.big_grows, sa2v_vj_stats_g.big_frees, sa2v_vj_stats_g.big_fail, sa2v_vj_stats_g.too_big);
    aux_burst(3000);                                         /* AUX barrier: FIFO order, one at a time */
    { char pl[1000]; if (sa2v_vj_pool_line(pl, sizeof pl)) printf("%s\n", pl);
      if (c.pool >= 2) { CHECK(sa2v_vj_pool_now() == 2 && sa2v_vj_pool_set(1) == 0 && sa2v_vj_pool_now() == 1, "pool live park");
                         aux_burst(300); CHECK(sa2v_vj_pool_set(2) == 0 && sa2v_vj_pool_now() == 2, "pool live unpark"); aux_burst(300); }
      else CHECK(sa2v_vj_pool_set(2) < 0, "pool_set refused without a second worker"); }
    sa2v_gfx_thread_shutdown(th);
    sa2v_vj_stop();
    CHECK(!sa2v_vj_hooks_p, "stopped");
    for (int cyc = 0; cyc < 3; cyc++) {                      /* shutdown / restart with the pool: no hang, no lost op */
        CHECK(sa2v_vj_start(&c) == 0, "restart %d", cyc);
        aux_burst(500);
        sa2v_vj_stop();
    }
    CHECK(sa2v_vj_stats_g.inl_garden > 20, "garden rule ran %u calls inline", sa2v_vj_stats_g.inl_garden);
    printf("vtx_steal: %u ops (%u v) run on main, verify %u checked %u bad %u skipped\n", sa2v_vj_stats_g.steals, sa2v_vj_stats_g.steal_verts, sa2v_vj_stats_g.sv_checked, sa2v_vj_stats_g.sv_bad, sa2v_vj_stats_g.sv_skip);
    if (g_big) printf("vtx_big: %u big ops (%llu KB), ring segment grows %u frees %u fail %u, ops over one segment run inline %u\n", sa2v_vj_stats_g.big_ops, (unsigned long long)(sa2v_vj_stats_g.big_bytes >> 10),
                      sa2v_vj_stats_g.big_grows, sa2v_vj_stats_g.big_frees, sa2v_vj_stats_g.big_fail, sa2v_vj_stats_g.too_big);
    printf("test_vtxjob: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
