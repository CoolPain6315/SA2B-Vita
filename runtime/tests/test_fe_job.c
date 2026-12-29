/* native-mt L2 piece A: the front-end job context (sa2v_d3d9.h "front-end job context", docs/NATIVE_MT.md s.8), on the REAL D3D9
 * front end (sa2v_d3d9.c: COM thunks, refcounts, dirty bits) and the REAL submission thread (gxm/sa2v_gfx_thread.c).
 *
 * One random stream of main-thread front-end calls (COM methods and sa2v_d3d9_fe_*), resource creates / destroys / uploads and
 * "groups" (the land natives' call set: fe_set_rs / _set_sampler / _set_texture_id / _set_stream_id / _set_decl_id /
 * _set_consts_host / _fe_set_shader / _fe_draw + the id lookups, with refused arguments and bad addresses mixed in) is run twice:
 *   REFERENCE  one thread, the digest backend directly under the front end. At a group's place: the main state is set to the
 *              state of the POST, all dirty (C-J1), the group's calls are made on the main path, the main state is put back,
 *              all dirty (C-J2). A group that the job run must refuse is simply drawn inline.
 *   JOB RUN    the submission thread wraps the digest backend; each group is posted (fe_job_post), built by a second thread
 *              between fe_job_bind / fe_job_unbind while the main thread goes on, and spliced at its place (fe_job_splice).
 *              Refused groups (resource created / destroyed since the post, cancelled, record buffer full, unbind(0), a call
 *              outside the seam) are drawn inline by the main thread, as a caller of the interface does.
 * Every inner-backend call digest (kind + arguments; draws: descriptor + the WHOLE state incl. dirty masks) must be identical,
 * the lookups / return values of every group too, and the splice decisions must be the expected ones.
 * SA2V_FJ_MUT=1..8 (sa2v_d3d9_fe_job_mut): each mutant must FAIL. SA2V_FJ_OPS=n: stream length (default 12000).
 * Build (no Makefile rule on purpose: the Makefile belongs to piece B; `make -n build/test_packet` gives SRCS / HOSTP):
 *   cc <flags of build/test_packet> $(SRCS) $(HOSTP) tests/test_fe_job.c -o build/test_fe_job      (ASan + UBSan)
 *   the same with -fsanitize=thread -> build/tsan_fe_job, run with TSAN_OPTIONS=halt_on_error=1 */
#include "sa2v_rt.h"
#include "sa2v_state.h"
#include "sa2v_com.h"
#include "sa2v_d3d9.h"
#include "sa2v_gfx_thread.h"
#include "sa2v_plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
void sa2v_d3d9_set_const_f(sa2v_d3d9 *d, int ps, uint32_t start, const float *v, uint32_t count);   /* (sa2v_d3d9.c; a mutating entry outside the seam) */
extern volatile int sa2v_gt_rq_up;   /* (gxm/sa2v_gfx_thread.c: rq_up mode bits; 0x10 = job UP arenas, native-mt E) */

static int g_checks, g_fail;
#define CHECK(c) do { g_checks++; if (!(c)) { if (g_fail++ < 25) printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ------------------------------------------------------------------------------------------------ runtime harness (as test_packet.c) */
#define WIN_LO 0x200000u
#define WIN_HI 0x1200000u
#define STACK_TOP 0x300000u
#define SCRATCH 0x1000000u
#define COMBASE 0x1100000u
#define DT (SCRATCH + 0x8000u)
static uint8_t *g_mem; static sa2v_rt g_rt; static uint8_t g_state[4096]; static sa2v_com g_com; static sa2v_d3d9 g_d3;
static int g_traps;
static void on_trap(sa2v_rt *rt) { (void)rt; g_traps++; }
static uint32_t callv(const char *dll, const char *name, unsigned n, const uint32_t *args) {
    int slot = sa2v_find_import(dll, name);
    if (slot < 0) { printf("  no import %s!%s\n", dll, name); g_traps++; return 0; }
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP), esp = esp0 - 4u * n - 4u;
    for (unsigned i = 0; i < n; i++) sa2v_wr32(&g_rt, esp + 4u + 4u * i, args[i]);
    sa2v_wr32(&g_rt, esp, 0xDEAD0001u);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp);
    sa2v_import_call(g_state, g_mem, (uint32_t)slot);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp0);
    return sa2v_state_get(g_state, SA2V_OFF_EAX);
}
static uint32_t com_callv(uint32_t obj, unsigned slot, unsigned n, const uint32_t *args) {
    uint32_t vt = sa2v_rd32(&g_rt, obj), target = sa2v_rd32(&g_rt, vt + 4 * slot);
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP), esp = esp0 - 4u * n - 8u, p = esp;
    sa2v_wr32(&g_rt, p, 0xBEEF0002u); p += 4; sa2v_wr32(&g_rt, p, obj); p += 4;
    for (unsigned i = 0; i < n; i++) sa2v_wr32(&g_rt, p + 4 * i, args[i]);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp); sa2v_state_set(g_state, SA2V_OFF_ECX, 0x5555u);
    sa2v_thunk_dispatch(g_state, g_mem, target);
    uint32_t eax = sa2v_state_get(g_state, SA2V_OFF_EAX);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp0);
    return eax;
}
#define SCALL(obj, slot, ...) ({ uint32_t _a[] = {0, ##__VA_ARGS__}; com_callv(obj, slot, (unsigned)(sizeof _a / 4 - 1), _a + 1); })
enum { S_Release = 2, S_Present = 17, S_CreateTexture = 23, S_CreateVolume = 24, S_CreateCube = 25, S_CreateVB = 26, S_BeginScene = 41, S_EndScene = 42,
       S_CreateDecl = 86, S_CreateVS = 91, S_SetVS = 92, S_CreatePS = 106, S_SetPS = 107, S_BufLock = 11, S_BufUnlock = 12 };

/* ------------------------------------------------------------------------------------------------ digest backend */
typedef struct { uint64_t *d; size_t n, cap; uint32_t draws; uint32_t presents, placed, off_slice; uint8_t *ring; } digest;
static uint64_t fnv(uint64_t h, const void *p, size_t n) { const uint8_t *b = (const uint8_t *)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 0x100000001B3ull; } return h; }
#define H0 1469598103934665603ull
static void push(void *c, uint32_t kind, uint64_t h) {
    digest *g = (digest *)c;
    if (g->n == g->cap) { g->cap = g->cap ? g->cap * 2 : 4096; g->d = (uint64_t *)realloc(g->d, g->cap * sizeof *g->d); }
    g->d[g->n++] = fnv(h, &kind, 4);
}
static void d_dev_create(void *c, const sa2v_gfx_device_desc *d) { push(c, 1, fnv(H0, d, sizeof *d)); }
static void d_dev_reset(void *c, const sa2v_gfx_device_desc *d) { push(c, 2, fnv(H0, d, sizeof *d)); }
static void d_dev_destroy(void *c) { push(c, 3, 7); }
static void d_begin(void *c) { push(c, 4, 1); }
static void d_end(void *c) { push(c, 5, 2); }
static void d_clear(void *c, const sa2v_gfx_state *s, const sa2v_gfx_clear *k) { sa2v_gfx_clear cc = *k; cc.rects = NULL; push(c, 6, fnv(fnv(H0, &cc, sizeof cc), s, sizeof *s)); }
static void d_draw(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d) { ((digest *)c)->draws++; push(c, 7, fnv(fnv(H0, d, sizeof *d), s, sizeof *s)); }
static void d_draw_up(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    uint64_t h = fnv(H0, d, sizeof *d); if (v) h = fnv(h, v, vb); if (ix) h = fnv(h, ix, ib); push(c, 8, fnv(h, s, sizeof *s));
}
static void d_present(void *c, const sa2v_gfx_state *s) { ((digest *)c)->presents++; push(c, 9, fnv(H0, s, sizeof *s)); }
/* native-mt E: a placeable UP ring (4 slices); a placed draw digests as the draw_up the copy path makes, if its bytes lie in the current frame's slice */
#define DG_SLICE (1u << 20)
static int dg_ring(void *c, uint8_t **b, uint32_t *sl, uint32_t *ns) { *b = ((digest *)c)->ring; *sl = DG_SLICE; *ns = 4; return 1; }
static void dg_split(void *c, uint32_t sp) { (void)c; (void)sp; }
static void dg_placed(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d, uint32_t vo, uint32_t vb, uint32_t io, uint32_t ib, uint32_t mx) {
    digest *g = (digest *)c; (void)mx; const uint32_t cur = g->presents % 4u; g->placed++;
    if (vo / DG_SLICE != cur || (ib && io / DG_SLICE != cur)) { g->off_slice++; push(c, 250, vo); return; }
    d_draw_up(c, s, d, g->ring + vo, vb, ib ? g->ring + io : NULL, ib);
}
static uint64_t hres(const sa2v_gfx_resource *r) { sa2v_gfx_resource rr = *r; rr.code = NULL; uint64_t h = fnv(H0, &rr, sizeof rr); return r->code ? fnv(h, r->code, r->code_bytes) : h; }
static void d_res_create(void *c, const sa2v_gfx_resource *r) { push(c, 10, hres(r)); }
static void d_res_destroy(void *c, const sa2v_gfx_resource *r) { push(c, 11, hres(r)); }
static void d_res_update(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) {
    sa2v_gfx_update uu = *u; uu.data = NULL; uint64_t h = fnv(hres(r), &uu, sizeof uu); if (u->data) h = fnv(h, u->data, u->bytes); push(c, 12, h);
}
static sa2v_gfx_backend digest_backend(digest *g) {
    sa2v_gfx_backend b; memset(&b, 0, sizeof b);
    b.name = "digest"; b.ctx = g;
    b.device_create = d_dev_create; b.device_reset = d_dev_reset; b.device_destroy = d_dev_destroy;
    b.begin_scene = d_begin; b.end_scene = d_end; b.clear = d_clear; b.draw = d_draw; b.draw_up = d_draw_up; b.present = d_present;
    b.resource_create = d_res_create; b.resource_update = d_res_update; b.resource_destroy = d_res_destroy;
    if (g->ring) { b.up_ring = dg_ring; b.up_split = dg_split; b.draw_up_placed = dg_placed; }
    return b;
}

/* ------------------------------------------------------------------------------------------------ the world */
enum { NTEX = 6, NVB = 3, NDECL = 2, NSH = 2, NXT = 4, NADDR_T = NTEX + 5, NSLOT = 3, MAXGRP = 6000 };
static struct {
    uint32_t dev, tex[NTEX], vb[NVB], decl[NDECL], vs[NSH], ps[NSH], xt[NXT];
} W;
static uint32_t rnd(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 8; }
static void put_shader(uint32_t at, uint32_t version, uint32_t salt) {
    uint32_t p = at;
    sa2v_wr32(&g_rt, p, version); p += 4;
    sa2v_wr32(&g_rt, p, 0x0200001Fu); p += 4; sa2v_wr32(&g_rt, p, 0x80000000u | salt); p += 4; sa2v_wr32(&g_rt, p, 0x900F0000u); p += 4;
    sa2v_wr32(&g_rt, p, 0x0000FFFFu);
}
static uint32_t mk_tex(uint32_t w) { SCALL(W.dev, S_CreateTexture, w, w, 1, 0, 21, 1, DT + 0x20, 0); return sa2v_rd32(&g_rt, DT + 0x20); }
static uint32_t mk_vb(void) { SCALL(W.dev, S_CreateVB, 24u * 600u, 8, 0, 0, DT + 0x20, 0); return sa2v_rd32(&g_rt, DT + 0x20); }
static uint32_t mk_decl(uint8_t usage) {
    uint8_t b[24] = {0}; b[4] = 2; b[10] = 12; b[12] = 1; b[14] = usage; b[16] = 0xFF; b[20] = 17;
    sa2v_wr(&g_rt, DT + 0x600, b, 24); SCALL(W.dev, S_CreateDecl, DT + 0x600, DT + 0x20); return sa2v_rd32(&g_rt, DT + 0x20);
}
static void world_setup(const sa2v_gfx_backend *be) {
    free(g_mem); g_mem = (uint8_t *)calloc(WIN_HI, 1);
    sa2v_rt_init(&g_rt, g_mem, WIN_LO, WIN_HI, 0x400000, 0x500000, 0x600000, 0x1000000);
    sa2v_rt_set_current(&g_rt);
    memset(g_state, 0, sizeof g_state); sa2v_state_set(g_state, SA2V_OFF_ESP, STACK_TOP);
    memset(&g_com, 0, sizeof g_com);
    sa2v_com_attach(&g_com, &g_rt, COMBASE);
    g_rt.on_trap = on_trap;
    sa2v_d3d9_attach(&g_d3, &g_com, be);
    memset(&W, 0, sizeof W);
    uint32_t d3d = callv("d3d9.dll", "Direct3DCreate9", 1, (const uint32_t[]){32});
    uint32_t pp = DT + 0x100;
    sa2v_fill(&g_rt, pp, 0, 56);
    sa2v_wr32(&g_rt, pp, 960); sa2v_wr32(&g_rt, pp + 4, 544); sa2v_wr32(&g_rt, pp + 8, 22); sa2v_wr32(&g_rt, pp + 12, 1);
    sa2v_wr32(&g_rt, pp + 24, 1); sa2v_wr32(&g_rt, pp + 32, 1); sa2v_wr32(&g_rt, pp + 36, 1); sa2v_wr32(&g_rt, pp + 40, 75);
    SCALL(d3d, 16, 0, 1, 0, 0x40, pp, DT + 0x40);
    W.dev = sa2v_rd32(&g_rt, DT + 0x40);
    for (int i = 0; i < NTEX - 2; i++) W.tex[i] = mk_tex(8u << (i & 1));
    SCALL(W.dev, S_CreateCube, 8, 1, 0, 21, 1, DT + 0x20, 0); W.tex[NTEX - 2] = sa2v_rd32(&g_rt, DT + 0x20);
    SCALL(W.dev, S_CreateVolume, 4, 4, 4, 1, 0, 21, 1, DT + 0x20, 0); W.tex[NTEX - 1] = sa2v_rd32(&g_rt, DT + 0x20);
    for (int i = 0; i < NVB; i++) W.vb[i] = mk_vb();
    for (int i = 0; i < NDECL; i++) W.decl[i] = mk_decl((uint8_t)(5 + i));
    for (uint32_t i = 0; i < NSH; i++) {
        put_shader(DT + 0x700, 0xFFFE0300u, i); SCALL(W.dev, S_CreateVS, DT + 0x700, DT + 0x20); W.vs[i] = sa2v_rd32(&g_rt, DT + 0x20);
        put_shader(DT + 0x700, 0xFFFF0300u, i); SCALL(W.dev, S_CreatePS, DT + 0x700, DT + 0x20); W.ps[i] = sa2v_rd32(&g_rt, DT + 0x20);
    }
    for (int i = 0; i < NXT; i++) W.xt[i] = mk_tex(8);
    SCALL(W.dev, S_BeginScene);
}
/* an address handed to a lookup: live objects of the right and of the wrong kind, NULL, and things that are no object */
static uint32_t pick_addr(uint32_t *rng, int cls) {
    const uint32_t r = rnd(rng) % 16u;
    if (r == 0) return 0;
    if (r == 1) return W.vs[0];                                  /* wrong kind */
    if (r == 2) return W.dev;
    if (r == 3) return W.tex[0] + 4u;                            /* not an object address */
    if (r == 4) return COMBASE - 0x40u;
    if (r == 5) return cls == 0 ? W.vb[0] : W.tex[1];
    if (r == 6) return 0x12345678u;
    return cls == 0 ? W.tex[rnd(rng) % NTEX] : cls == 1 ? W.vb[rnd(rng) % NVB] : W.decl[rnd(rng) % NDECL];
}

/* ------------------------------------------------------------------------------------------------ native-mt E: UP draws on the seam */
static int g_up;                       /* the groups and the main stream make UP draws (sa2v_d3d9_fe_draw_up / _draw_indexed_up) */
static uint32_t pverts(uint32_t prim, uint32_t c) { switch (prim) { case 1: return c; case 2: return 2 * c; case 3: return c + 1; case 4: return 3 * c; case 5: case 6: return c + 2; } return 0; }
static uint32_t up_call(uint32_t *rng) {
    uint8_t v[1024] __attribute__((aligned(16))); uint16_t ix[64];
    uint32_t prim = 1u + rnd(rng) % 6u; const uint32_t cnt = 1u + rnd(rng) % 12u, w = rnd(rng) % 40u;
    if (w == 0) prim = 7u;                                       /* refused (INVALIDCALL), as the COM method refuses it */
    for (unsigned i = 0; i < sizeof v; i++) v[i] = (uint8_t)rnd(rng);
    if (rnd(rng) & 1u) {
        const uint32_t nv = 4u + rnd(rng) % 30u, ni = pverts(prim, cnt);
        for (uint32_t i = 0; i < ni && i < 64u; i++) ix[i] = (uint16_t)(rnd(rng) % nv);
        return sa2v_d3d9_fe_draw_indexed_up(&g_d3, prim, 0, nv, cnt, w == 1 ? NULL : ix, 101, v, 24);
    }
    return sa2v_d3d9_fe_draw_up(&g_d3, prim, cnt, w == 1 ? NULL : v, 24);
}

/* ------------------------------------------------------------------------------------------------ one group of seam calls */
typedef struct {
    uint32_t rng, k, mode, flags, idx;     /* mode 0 fast, 1 slow (sleeps), 2 gated (the builder starts when the main thread says so) */
    sa2v_fe_job *fj;
    volatile uint32_t go;
    uint64_t rh;                           /* digest of every return value / lookup result (job run: written by the builder) */
    uint64_t rh_inline; uint32_t inl, rel; /* job run: the group was drawn inline by the main thread; rel: ops until the slot is free again */
    sa2v_gfx_state post;                   /* reference: the main state at the post */
} grp;
enum { GF_CANCEL = 1, GF_UNBIND0 = 2, GF_FOREIGN = 4, GF_SMALL = 8 };
static void grp_run(grp *g, int bound) {
    sa2v_d3d9 *d = &g_d3; uint32_t rng = g->rng; uint64_t rh = H0;
#define RH(v) do { int64_t v_ = (int64_t)(v); rh = fnv(rh, &v_, 8); } while (0)
    for (uint32_t i = 0; i < g->k; i++) {
        uint32_t r = rnd(&rng) % 100u;
        if ((g->flags & GF_SMALL) && i < 3u) r = 99u;             /* three real draws first: the small record buffer overflows for certain */
        if (g->mode == 1 && bound && (i % 7u) == 3u) sa2v_plat_sleep_us(40);
        if (r < 22) { uint32_t st = rnd(&rng) % 40u, v = rnd(&rng) % 3u; if (rnd(&rng) % 30u == 0) st = 5000u; RH(sa2v_d3d9_fe_set_rs(d, 7u + st, v)); }
        else if (r < 34) { uint32_t n = rnd(&rng) % 5u, t = rnd(&rng) % 9u, v = rnd(&rng) % 3u; if (rnd(&rng) % 30u == 0) n = 99u; RH(sa2v_d3d9_fe_set_sampler(d, n, t, v)); }
        else if (r < 46) { const uint32_t a = pick_addr(&rng, 0), stage = rnd(&rng) % 3u; const int64_t id = sa2v_d3d9_fe_tex_id(d, a); RH(id); if (id >= 0) sa2v_d3d9_fe_set_texture_id(d, stage, (uint32_t)id); }
        else if (r < 55) { const uint32_t a = pick_addr(&rng, 1), off = 24u * (rnd(&rng) % 3u); const int64_t id = sa2v_d3d9_fe_vb_id(d, a); RH(id); if (id >= 0) sa2v_d3d9_fe_set_stream_id(d, rnd(&rng) % 2u, (uint32_t)id, off, 24); }
        else if (r < 61) { const uint32_t a = pick_addr(&rng, 2); const int64_t id = sa2v_d3d9_fe_decl_id(d, a); RH(id); if (id >= 0) sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id); }
        else if (r < 80) {
            float v[4][4]; const int ps = (int)(rnd(&rng) & 1u); uint32_t start = rnd(&rng) % 20u, n = 1u + rnd(&rng) % 4u;
            for (unsigned q = 0; q < 16; q++) v[q / 4][q % 4] = (float)(rnd(&rng) % 3u);
            if (rnd(&rng) % 30u == 0) start = ps ? 222u : 255u;    /* over the end of the file when n > 2 / 1: refused */
            RH(sa2v_d3d9_fe_set_consts_host(d, ps, start, rnd(&rng) % 40u == 0 ? NULL : v, n));
        }
        else if (r < 82 && (g->flags & GF_FOREIGN) && bound) { float f[4] = { 1, 2, 3, 4 }; sa2v_d3d9_set_const_f(d, 0, 30, f, 1); }   /* outside the seam: fails the job, changes nothing */
        else if (r < 88) {                                       /* SetVertexShader / SetPixelShader by address: live, NULL, wrong kind, no object */
            const int ps = (int)(rnd(&rng) & 1u); const uint32_t w = rnd(&rng) % 8u;
            const uint32_t a = w == 0 ? 0u : w == 1 ? W.tex[0] : w == 2 ? (ps ? W.vs[0] : W.ps[0]) : w == 3 ? 0x12345678u : (ps ? W.ps : W.vs)[rnd(&rng) % NSH];
            RH(sa2v_d3d9_fe_set_shader(d, ps, a));
        }
        else if (g_up && r < 94) RH(up_call(&rng));
        else { uint32_t prim = 1u + rnd(&rng) % 6u, cnt = 1u + rnd(&rng) % 300u; if (r < 99u && rnd(&rng) % 25u == 0) { if (rnd(&rng) & 1u) prim = 7u; else cnt = 0u; }
               RH(sa2v_d3d9_fe_draw(&g_rt, d, prim, rnd(&rng) % 50u, cnt)); }
    }
    if ((g->flags & GF_FOREIGN) && bound) { float f[4] = { 1, 2, 3, 4 }; sa2v_d3d9_set_const_f(d, 0, 30, f, 1); }
    g->rh = rh;
#undef RH
}
static void *builder(void *a) {
    grp *g = (grp *)a;
    if (g->mode == 1) sa2v_plat_sleep_us(250);
    if (g->mode == 2) while (!__atomic_load_n(&g->go, __ATOMIC_ACQUIRE)) sa2v_plat_sleep_us(20);
    sa2v_d3d9_fe_job_bind(g->fj);
    grp_run(g, 1);
    sa2v_d3d9_fe_job_unbind(!(g->flags & GF_UNBIND0));
    return NULL;
}
static void st_all_dirty(sa2v_gfx_state *s) {          /* = sa2v_d3d9.c st_mark_all */
    s->dirty = 0x3FFFu;
    memset(s->rs_dirty, 0xFF, sizeof s->rs_dirty);
    for (unsigned i = 0; i < SA2V_GFX_SAMPLERS; i++) s->ss_dirty[i] = 0xFFFEu;
    s->tex_dirty = 0xFFFFu; s->stream_dirty = 0xFFFFu;
    memset(s->vsf_dirty, 0xFF, sizeof s->vsf_dirty); memset(s->psf_dirty, 0xFF, sizeof s->psf_dirty);
    s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0xFFFFu;
}
/* reference: the main state becomes `to` (object bindings through the setters, so the refcounts follow), all dirty */
static void ref_switch(const sa2v_gfx_state *to) {
    sa2v_d3d9 *d = &g_d3;
    for (uint32_t i = 0; i < SA2V_GFX_SAMPLERS; i++) sa2v_d3d9_fe_set_texture_id(d, i, to->tex[i]);
    for (uint32_t i = 0; i < SA2V_GFX_STREAMS; i++) sa2v_d3d9_fe_set_stream_id(d, i, to->stream[i].vb, to->stream[i].offset, to->stream[i].stride);
    sa2v_d3d9_fe_set_decl_id(d, to->decl);
    sa2v_d3d9_fe_set_shader(d, 0, to->vs ? g_com.objs[to->vs - 1u].addr : 0u); sa2v_d3d9_fe_set_shader(d, 1, to->ps ? g_com.objs[to->ps - 1u].addr : 0u);
    d->st = *to; st_all_dirty(&d->st);
}

/* ------------------------------------------------------------------------------------------------ the stream */
#define NLD(i) __atomic_load_n(&sa2v_d3d9_fe_job_n[i], __ATOMIC_RELAXED)
static uint64_t g_rh[2][MAXGRP]; static uint32_t g_ng[2], g_nsplice[2], g_ninline[2];
static void stream(int job_run, sa2v_gfx_thread *t, uint32_t seed, uint32_t ops, int slow) {
    static grp G[NSLOT]; static sa2v_fe_job FJ[NSLOT]; static uint8_t *buf[NSLOT];
    pthread_t th[NSLOT]; int live[NSLOT] = { 0 }; uint32_t due[NSLOT] = { 0 }, freeat[NSLOT] = { 0 }; int moved[NSLOT] = { 0 }, pres[NSLOT] = { 0 };
    const uint32_t small_cap = SA2V_GFX_DELTA_MAX + 2048u;      /* the whole state + one more draw: the third draw does not fit */
    sa2v_d3d9 *d = &g_d3; uint32_t rng = seed;
    g_ng[job_run] = g_nsplice[job_run] = g_ninline[job_run] = 0;
    for (int q = 0; q < NSLOT; q++) {
        if (!buf[q]) buf[q] = (uint8_t *)malloc(1u << 20);
        memset(&G[q], 0, sizeof G[q]);
        if (job_run) { sa2v_d3d9_fe_job_init(&FJ[q], buf[q], q == NSLOT - 1 ? small_cap : (1u << 20)); if (g_up) sa2v_d3d9_fe_job_up(&FJ[q], 8192u); }
    }
    if (g_up) { SCALL(W.dev, S_EndScene); SCALL(W.dev, S_Present, 0, 0, 0, 0); SCALL(W.dev, S_BeginScene); }   /* rq_up applies from the first Present */
    for (uint32_t op = 0; op < ops + 60u; op++) {
        for (int q = 0; q < NSLOT; q++) if (live[q] == 1 && op == due[q]) {                    /* the group's place in the stream */
            grp *g = &G[q];
            const int expect = !moved[q] && !g->flags && !(g_up && pres[q]);   /* C-J5: an arena job placed in a later frame is refused */
            if (job_run) {
                if (g->flags & GF_CANCEL) { sa2v_d3d9_fe_job_cancel(&FJ[q]); __atomic_store_n(&g->go, 1u, __ATOMIC_RELEASE); }
                else if (g->flags) { __atomic_store_n(&g->go, 1u, __ATOMIC_RELEASE); pthread_join(th[q], NULL); live[q] = 3; }   /* a builder-side failure: known once it ended */
                const int got = sa2v_d3d9_fe_job_splice(&FJ[q]);
                __atomic_store_n(&g->go, 1u, __ATOMIC_RELEASE);
                CHECK(got == expect);
                if (!got) { static grp tmp; memset(&tmp, 0, sizeof tmp); tmp.rng = g->rng; tmp.k = g->k; tmp.flags = g->flags; grp_run(&tmp, 0); g->rh_inline = tmp.rh; g->inl = 1; g_ninline[1]++; }
                else g_nsplice[1]++;
                if (live[q] == 3 && !moved[q])
                    CHECK(sa2v_d3d9_fe_job_why(&FJ[q]) == ((g->flags & GF_SMALL) ? (uint32_t)SA2V_FJ_FULL : (g->flags & GF_FOREIGN) ? (uint32_t)SA2V_FJ_FOREIGN : (uint32_t)SA2V_FJ_UNBIND));
            } else if (expect) {
                const sa2v_gfx_state keep = d->st;
                ref_switch(&g->post); grp_run(g, 0); ref_switch(&keep);
                g_nsplice[0]++;
            } else { grp_run(g, 0); g_ninline[0]++; }
            if (live[q] != 3) live[q] = 2;
            freeat[q] = op + g->rel;
        }
        for (int q = 0; q < NSLOT; q++) if (live[q] >= 2 && op >= freeat[q]) {                 /* the slot is free again at the same op in both runs */
            if (job_run) {
                if (live[q] == 2) pthread_join(th[q], NULL);
                if (G[q].idx < MAXGRP) g_rh[1][G[q].idx] = G[q].inl ? G[q].rh_inline : G[q].rh;
                if (!sa2v_d3d9_fe_job_idle(&FJ[q])) { sa2v_gfx_thread_fence(t); CHECK(sa2v_d3d9_fe_job_idle(&FJ[q])); }
            } else if (G[q].idx < MAXGRP) g_rh[0][G[q].idx] = G[q].rh;
            live[q] = 0;
        }
        if (op >= ops) continue;                                                              /* tail: only place what is still open */
        const uint32_t r = rnd(&rng) % 100u;
        if (r < 14) sa2v_d3d9_fe_set_rs(d, 7u + rnd(&rng) % 40u, rnd(&rng) % 3u);
        else if (r < 20) sa2v_d3d9_fe_set_sampler(d, rnd(&rng) % 5u, 1u + rnd(&rng) % 8u, rnd(&rng) % 3u);
        else if (r < 28) { const int64_t id = sa2v_d3d9_fe_tex_id(d, rnd(&rng) % 5u ? W.tex[rnd(&rng) % NTEX] : W.xt[rnd(&rng) % NXT]); if (id >= 0) sa2v_d3d9_fe_set_texture_id(d, rnd(&rng) % 3u, (uint32_t)id); }
        else if (r < 33) { const int64_t id = sa2v_d3d9_fe_vb_id(d, W.vb[rnd(&rng) % NVB]); if (id >= 0) sa2v_d3d9_fe_set_stream_id(d, 0, (uint32_t)id, 0, 24); }
        else if (r < 36) { const int64_t id = sa2v_d3d9_fe_decl_id(d, W.decl[rnd(&rng) % NDECL]); if (id >= 0) sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id); }
        else if (r < 48) { float v[2][4]; for (unsigned q = 0; q < 8; q++) v[q / 4][q % 4] = (float)(rnd(&rng) % 3u); sa2v_d3d9_fe_set_consts_host(d, (int)(rnd(&rng) & 1u), rnd(&rng) % 20u, v, 2); }
        else if (r < 51) { if (rnd(&rng) & 1u) SCALL(W.dev, S_SetVS, W.vs[rnd(&rng) % NSH]); else SCALL(W.dev, S_SetPS, rnd(&rng) % 7u ? W.ps[rnd(&rng) % NSH] : 0u); }
        else if (r < 72 && g_up && r >= 66) up_call(&rng);
        else if (r < 72) sa2v_d3d9_fe_draw(&g_rt, d, 1u + rnd(&rng) % 6u, rnd(&rng) % 50u, 1u + rnd(&rng) % 300u);
        else if (r < 74) { SCALL(W.dev, S_EndScene); SCALL(W.dev, S_Present, 0, 0, 0, 0); SCALL(W.dev, S_BeginScene); for (int q = 0; q < NSLOT; q++) if (live[q] == 1) pres[q] = 1; }
        else if (r < 77) {                                                                    /* an upload: does not move the job generation */
            const uint32_t vb = W.vb[rnd(&rng) % NVB]; SCALL(vb, S_BufLock, 0, 0, DT + 0x88, 0);
            const uint32_t p = sa2v_rd32(&g_rt, DT + 0x88); if (p) sa2v_fill(&g_rt, p + 24u * (rnd(&rng) % 100u), (uint8_t)rnd(&rng), 48); SCALL(vb, S_BufUnlock);
        }
        else if (r < 79) {                                                                    /* destroy + create a texture: every unspliced open job is stale */
            uint32_t gated_open = 0; const uint32_t i = rnd(&rng) % NXT;
            for (int q = 0; q < NSLOT; q++) if (job_run && live[q] == 1 && G[q].mode == 2 && !moved[q]) gated_open = 1;
            const uint32_t n11 = NLD(11), n14 = NLD(14);
            for (uint32_t s2 = 0; s2 < 3u; s2++) if (d->st.tex[s2] == sa2v_d3d9_idx(d, W.xt[i])) sa2v_d3d9_fe_set_texture_id(d, s2, 0);
            SCALL(W.xt[i], S_Release); W.xt[i] = mk_tex(8);
            for (int q = 0; q < NSLOT; q++) if (live[q] == 1) moved[q] = 1;
            if (gated_open) CHECK(NLD(11) > n11 && NLD(14) > n14);   /* a job not bound yet is closed on the spot, before the table changes */
        }
        else if (r < 90) {                                                                    /* post a group; it is placed 1..30 ops later */
            int q = -1; const uint32_t want_small = rnd(&rng) % 9u == 0;
            if (want_small) { if (!live[NSLOT - 1]) q = NSLOT - 1; } else for (int z = 0; z < NSLOT - 1 && q < 0; z++) if (!live[z]) q = z;
            const uint32_t k = 3u + rnd(&rng) % 70u, gap = 1u + rnd(&rng) % 30u, gs = rnd(&rng) | 1u, fl = rnd(&rng) % 12u, md = rnd(&rng) % 6u, rel = rnd(&rng) % 4u;
            if (q >= 0 && g_ng[job_run] < MAXGRP) {
                grp *g = &G[q]; memset(g, 0, sizeof *g);
                g->rng = gs; g->k = k; g->fj = &FJ[q]; g->idx = g_ng[job_run]++; g->rel = rel;
                g->flags = (q == NSLOT - 1 ? GF_SMALL : 0u) | (fl == 0 ? GF_CANCEL : fl == 1 ? GF_UNBIND0 : fl == 2 ? GF_FOREIGN : 0u);
                g->mode = md < 2 ? 2u : (slow && md < 5) ? 1u : 0u;
                due[q] = op + gap; live[q] = 1; moved[q] = 0; pres[q] = 0;
                if (job_run) { CHECK(sa2v_d3d9_fe_job_post(&FJ[q]) == 1); pthread_create(&th[q], NULL, builder, g); }
                else g->post = d->st;
            }
        }
        else if (r < 92 && job_run) sa2v_gfx_thread_fence(t);                                  /* (timing only: no inner call) */
    }
    SCALL(W.dev, S_EndScene); SCALL(W.dev, S_Present, 0, 0, 0, 0);
    if (job_run) sa2v_gfx_thread_fence(t);
}

int main(void) {
    const int mut = getenv("SA2V_FJ_MUT") ? atoi(getenv("SA2V_FJ_MUT")) : 0;
    const uint32_t ops = getenv("SA2V_FJ_OPS") ? (uint32_t)atoi(getenv("SA2V_FJ_OPS")) : 12000u;
    const int gtmut = getenv("SA2V_FJ_GTMUT") ? atoi(getenv("SA2V_FJ_GTMUT")) : 0;   /* sa2v_gfx_splice_mut 4 / 5 (native-mt E): must FAIL */
    const int up_max = getenv("SA2V_FJ_UP") ? atoi(getenv("SA2V_FJ_UP")) : 1;
    printf("front-end job context: fe_* calls direct vs through a job on a second thread%s\n", mut || gtmut ? " (MUTANT: must fail)" : "");
    static uint8_t ring[4u * DG_SLICE] __attribute__((aligned(16)));
    for (int up = 0; up <= up_max; up++) for (uint32_t seed = 1; seed <= 2; seed++) {
        g_up = up;
        if (up) printf(" UP draws + job UP arenas (rq_up 0x12):\n");
        digest ref; memset(&ref, 0, sizeof ref);
        sa2v_gfx_backend rb = digest_backend(&ref);
        world_setup(&rb);
        sa2v_d3d9_fe_job_thread(NULL, 0);
        { sa2v_fe_job fj; static uint8_t b[65536]; sa2v_d3d9_fe_job_init(&fj, b, sizeof b); CHECK(sa2v_d3d9_fe_job_post(&fj) == 0); }   /* no submission thread: refused */
        stream(0, NULL, 0x9E3779B9u * seed, ops, 0);
        printf("  seed %u reference: %zu inner calls (%u draws), groups %u (in place %u, inline %u), traps %d\n", seed, ref.n, ref.draws, g_ng[0], g_nsplice[0], g_ninline[0], g_traps);
        CHECK(g_traps == 0 && g_nsplice[0] > 50u && g_ninline[0] > 20u);
        for (int v = 0; v < 4; v++) {
            const int v2 = v & 1, slow = v >> 1;
            digest got; memset(&got, 0, sizeof got); if (up) got.ring = ring;
            sa2v_gfx_backend in = digest_backend(&got); sa2v_gfx_thread *t = NULL;
            sa2v_gfx_thread_cfg tc; sa2v_gfx_thread_cfg_default(&tc); tc.delta_v2 = v2;
            sa2v_gfx_backend tb = sa2v_gfx_thread_backend(&in, &tc, &t);
            CHECK(t != NULL);
            world_setup(&tb);
            sa2v_d3d9_fe_job_thread(t, v2);
            uint32_t n0[16], s0[8], N[16], u0[8], U[8]; memcpy(n0, sa2v_d3d9_fe_job_n, sizeof n0); memcpy(s0, sa2v_gfx_splice_n, sizeof s0); memcpy(u0, sa2v_gfx_job_up_n, sizeof u0);
            sa2v_d3d9_fe_job_mut = mut; sa2v_gfx_splice_mut = gtmut; sa2v_gt_rq_up = up ? 0x12 : 0;
            stream(1, t, 0x9E3779B9u * seed, ops, slow);
            sa2v_d3d9_fe_job_mut = 0; sa2v_gfx_splice_mut = 0; sa2v_gt_rq_up = 0;
            for (int k = 0; k < 8; k++) U[k] = sa2v_gfx_job_up_n[k] - u0[k];
            sa2v_gfx_thread_shutdown(t);
            sa2v_d3d9_fe_job_thread(NULL, 0);
            size_t i = 0, n = ref.n < got.n ? ref.n : got.n; while (i < n && ref.d[i] == got.d[i]) i++;
            const int ok = ref.n == got.n && i == n;
            uint32_t rhbad = 0; for (uint32_t g = 0; g < g_ng[0] && g < MAXGRP; g++) rhbad += g_rh[0][g] != g_rh[1][g];
            const uint32_t *S = sa2v_gfx_splice_n; memcpy(N, sa2v_d3d9_fe_job_n, sizeof N);
            printf("  delta v%d%s: %s (%zu vs %zu calls%s) | posts %u splices %u refused %u cancels %u done %u failed %u (unbound %u) foreign %u | closed %u waited %u | gxm replayed %u lost %u waits %u | results differ %u\n",
                   v2 + 1, slow ? " slow jobs" : "", ok ? "IDENTICAL" : "DIFFERENT", ref.n, got.n, ok ? "" : ", first difference inside", N[0] - n0[0], N[2] - n0[2], N[3] - n0[3], N[5] - n0[5],
                   N[6] - n0[6], N[7] - n0[7], N[14] - n0[14], N[10] - n0[10], N[11] - n0[11], N[12] - n0[12], S[1] - s0[1], S[2] - s0[2], S[3] - s0[3], rhbad);
            if (!ok) printf("    first difference at inner call %zu\n", i);
            if (up) {
                printf("    UP: arenas %u (refused %u), job UP draws placed %u (%u B) copied %u (%u B), splices refused C-J5 %u, guard waits %u, placed draws seen %u, outside slice %u\n",
                       U[0], U[1], U[2], U[3], U[4], U[5], U[6], U[7], got.placed, got.off_slice);
                CHECK(U[0] == N[0] - n0[0] && U[1] == 0);               /* every post got its arena */
                CHECK(U[2] > 0 && U[4] > 0 && U[6] > 0 && got.off_slice == 0);
            }
            CHECK(ok); CHECK(rhbad == 0); CHECK(g_traps == 0);
            CHECK(g_ng[1] == g_ng[0] && g_nsplice[1] == g_nsplice[0] && g_ninline[1] == g_ninline[0]);
            CHECK(S[2] == s0[2]);                                        /* no spliced job was lost */
            CHECK(S[1] - s0[1] == N[2] - n0[2]);                         /* every splice was replayed */
            CHECK(N[0] - n0[0] == g_ng[1] && N[1] == n0[1]);
            char line[600]; sa2v_d3d9_fe_job_line(line, sizeof line);
            if (seed == 1 && v == 3) printf("    %s\n", line);
            free(got.d);
        }
        free(ref.d);
    }
    printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
