/* sa2v_rpk.c: render packet groups (contract and rules: sa2v_rpk.h). The packet thread, the per-group buffers, capture / submit, counters.
 * Everything exact lives below this file: the front-end job (private state, record buffer) and the splice record (sa2v_d3d9.c, sa2v_gfx_thread.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_rpk.h"
#include "sa2v_d3d9.h"
#include "sa2v_plat.h"
#ifdef __vita__
#include <psp2/kernel/sysmem.h>
#endif

int sa2v_rpk, sa2v_rpk_core = 2; uint32_t sa2v_rpk_mask = 0xFFFFFFFFu;
#define RPK_MAXG 16
enum { RN_BEGIN, RN_OFF, RN_BUSY, RN_NODEV, RN_SUBMIT, RN_SPLICED, RN_EMPTY, RN_NOPOST, RN_NOSPLICE, RN_ENTRIES, RN_FULL, RN_DRAWN, RN_FAILED,
       RN_VGROUPS, RN_VDRAWS, RN_VBAD, RN_VSKIP, RN_VLEN, RN_VOVF, RN_RECFULL, RN_N };
#define RPK_VMAX 1024u
typedef struct { uint32_t h[7]; } rpk_vh;   /* geo rs ss tex bind vsf psf */
typedef struct {
    sa2v_rpk_desc d; sa2v_rpk_hdr hdr; uint8_t *buf, *rec; sa2v_fe_job fj;
    const uint8_t *g; uint32_t n; int open; volatile int busy;
    sa2v_rpk_rep *rep; uint32_t nrep; int rec_on; uint64_t t_begin; int t_path; uint64_t main_us[3], main_n[3]; uint32_t last_frame; uint64_t frames;
    rpk_vh *vm, *vj; uint32_t nvm, nvj, vcomp[7]; int v_job, v_pending; struct { uint32_t group, idx, mask; rpk_vh m, j; } vfirst[4]; uint32_t nvfirst;
    uint64_t c[RN_N], draw_us, draw_max_us;
} rpk_group;
static rpk_group G[RPK_MAXG]; static int ng;
static struct { sa2v_plat_sem go; volatile int up; volatile uint32_t head, tail; uint8_t q[64]; } T;

static void *rpk_alloc(uint32_t bytes) {
#ifdef __vita__
    const uint32_t n = (bytes + 0xFFFu) & ~0xFFFu; void *p = NULL;
    const SceUID id = sceKernelAllocMemBlock("sa2v_rpk", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, n, NULL);
    if (id < 0 || sceKernelGetMemBlockBase(id, &p) < 0) return NULL;
    return p;
#else
    return malloc(bytes);
#endif
}
static inline uint32_t g32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

/* ---- verify (rpk=2): the group is drawn by the stock path as always (submit returns 0) AND by the drawer into a job that is never spliced; every draw of both is hashed
 * with its resolved state (per component: geometry incl. UP bytes, render states, sampler states, textures, declaration / shaders (+ streams and indices of buffer draws),
 * VS and PS float registers without the dead lanes PS c0.yzw / VS c155.yzw the game fills with stack bytes). The drawer's draws must be the stock draws in order (the
 * stock list is longer by the tail entries). Counted per group, the first four mismatches kept for the RPK line. Costs two ~11 KB hashes per draw: a check, not a speed mode. */
static rpk_group *tap_main, *tap_job; static void (*tap_o_draw)(void *, const sa2v_gfx_state *, const sa2v_gfx_draw *);
static void (*tap_o_up)(void *, const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, const void *, uint32_t);
static inline uint32_t vmix(uint32_t h, const void *p, size_t bytes) {
    const uint8_t *b = (const uint8_t *)p; size_t i = 0;
    for (; i + 4 <= bytes; i += 4) { uint32_t w; memcpy(&w, b + i, 4); h = (h ^ w) * 0x9E3779B1u; h ^= h >> 15; }
    for (; i < bytes; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}
void sa2v_rpk_vhash(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib, uint32_t out7[7]);
static void vhash(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib, rpk_vh *o) {
    const uint32_t gw[11] = { d->prim, d->prim_count, d->vertices, d->start_vertex, d->base_vertex, d->min_vertex, d->start_index, d->stride, d->index_format, d->indexed, d->up };
    uint32_t h = vmix(0x811C9DC5u, gw, sizeof gw); if (v && vb) h = vmix(h, v, vb); if (ix && ib) h = vmix(h, ix, ib); o->h[0] = h;
    o->h[1] = vmix(0x811C9DC5u, st->rs, sizeof st->rs);
    o->h[2] = vmix(0x811C9DC5u, st->ss, sizeof st->ss);
    o->h[3] = vmix(0x811C9DC5u, st->tex, sizeof st->tex);
    { const uint32_t bw[4] = { st->decl, st->vs, st->ps, st->fvf }; h = vmix(0x811C9DC5u, bw, sizeof bw); if (!d->up) { h = vmix(h, st->stream, sizeof st->stream); h = vmix(h, &st->indices, 4); } o->h[4] = h; }
    h = vmix(0x811C9DC5u, st->vsf, 155u * 16u + 4u); o->h[5] = vmix(h, st->vsf[156], sizeof st->vsf - 156u * 16u);
    h = vmix(0x811C9DC5u, st->psf, 4u); o->h[6] = vmix(h, st->psf[1], sizeof st->psf - 16u);
}
void sa2v_rpk_vhash(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib, uint32_t out7[7]) { rpk_vh h; vhash(st, d, v, vb, ix, ib, &h); memcpy(out7, h.h, sizeof h.h); }
int sa2v_rpk_novj;   /* see sa2v_native_ninja2.c */
#ifdef __vita__
#define RPK_NOVJ 1
#else
#define RPK_NOVJ (getenv("SA2V_RPK_NOVJ_OFF") ? 0 : 1)   /* host mutant: record with deferred vertex jobs, as elf-rpk1 did */
#endif
static sa2v_rpk_rep *rec_dst; static uint32_t rec_cap, rec_n, rec_full;
static rpk_group *rec_main; static void (*rec_o_draw)(void *, const sa2v_gfx_state *, const sa2v_gfx_draw *);
static void (*rec_o_up)(void *, const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, const void *, uint32_t);
static void rec_note(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    rpk_group *p = rec_main; sa2v_rpk_rep *r;
    if (rec_dst) { if (rec_n >= rec_cap || (v && vb > sizeof rec_dst[0].v) || (ix && ib > sizeof rec_dst[0].ix)) { rec_full++; rec_n++; return; } r = &rec_dst[rec_n++]; }
    else { if (!p) return;
    if (p->nrep >= p->d.max_reps || (v && vb > sizeof p->rep[0].v) || (ix && ib > sizeof p->rep[0].ix)) { p->c[RN_RECFULL]++; return; }
    r = &p->rep[p->nrep++]; } r->st = *st; r->g = *d; r->vb = v ? vb : 0; r->ib = ix ? ib : 0;
    if (r->vb) memcpy(r->v, v, vb); if (r->ib) memcpy(r->ix, ix, ib);
}
static void rec_draw(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) { rec_note(st, d, NULL, 0, NULL, 0); if (rec_o_draw) rec_o_draw(ctx, st, d); }
static void rec_up(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) { rec_note(st, d, v, vb, ix, ib); if (rec_o_up) rec_o_up(ctx, st, d, v, vb, ix, ib); }
/* main thread, between begin and submit: the stock draws made from here to rec_end are also RECORDED (resolved state, descriptor, UP bytes) as the group's
 * representatives; rec_begin returns the index the next recorded draw gets (-1 = recording not possible: draw without it). */
int sa2v_rpk_rec_begin(int gid) {
    rpk_group *p = &G[gid]; sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!p->open || !p->rep || !d || rec_main || rec_dst || tap_main) return -1;
    sa2v_d3d9_pm_flush(d);   /* a merged batch still pending from EARLIER draws would be emitted inside the window and recorded as this instance's */
    rec_o_draw = d->be.draw; rec_o_up = d->be.draw_up; rec_main = p; d->be.draw = rec_draw; d->be.draw_up = rec_up; sa2v_rpk_novj = RPK_NOVJ;
    return (int)p->nrep;
}
int sa2v_rpk_rec_end(int gid) {
    rpk_group *p = &G[gid]; sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (rec_main != p) return (int)p->nrep;
    if (d) sa2v_d3d9_pm_flush(d);   /* the instance's own draw may still sit in the open merge batch: it belongs inside the window */
    if (d) { d->be.draw = rec_o_draw; d->be.draw_up = rec_o_up; } rec_main = NULL; sa2v_rpk_novj = 0;
    return (int)p->nrep;
}
/* the same recording into the caller's own memory (a table that outlives one packet): begin returns 0 when it cannot record; end returns the number of draws seen
 * in the window (more than cap = not all were stored) */
int sa2v_rpk_rec_begin_to(sa2v_rpk_rep *dst, uint32_t cap) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!dst || !cap || !d || rec_main || rec_dst || tap_main) return 0;
    sa2v_d3d9_pm_flush(d);
    rec_o_draw = d->be.draw; rec_o_up = d->be.draw_up; rec_dst = dst; rec_cap = cap; rec_n = 0; d->be.draw = rec_draw; d->be.draw_up = rec_up; sa2v_rpk_novj = RPK_NOVJ;
    return 1;
}
uint32_t sa2v_rpk_rec_end_to(void) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!rec_dst) return 0;
    if (d) { sa2v_d3d9_pm_flush(d); d->be.draw = rec_o_draw; d->be.draw_up = rec_o_up; }
    rec_dst = NULL; sa2v_rpk_novj = 0;
    return rec_n;
}
int sa2v_rpk_idle(int gid) {   /* 1 = a begin would not be refused as busy (no side effect) */
    if (gid < 0 || gid >= ng) return 0;
    return !__atomic_load_n(&G[gid].busy, __ATOMIC_ACQUIRE) && sa2v_d3d9_fe_job_idle(&G[gid].fj) && !G[gid].open;
}
const sa2v_rpk_rep *sa2v_rpk_reps(int gid, uint32_t *n) { if (n) *n = G[gid].nrep; return G[gid].rep; }
/* drawer (packet thread): representative `r` with this instance's texture 0 and matrix registers (VS c0-3, VS c12-15, PS c100-103: 3 x 16 floats) */
uint32_t sa2v_rpk_replay(const sa2v_rpk_rep *r, uint32_t tex0, const float *vs_c0_3, const float *vs_c12_15, const float *ps_c100_103) {
    static sa2v_gfx_state want;   /* (one packet thread) */
    want = r->st; want.tex[0] = tex0;
    memcpy(want.vsf[0], vs_c0_3, 64); memcpy(want.vsf[12], vs_c12_15, 64); memcpy(want.psf[100], ps_c100_103, 64);
    return sa2v_d3d9_fe_job_replay(&want, &r->g, r->v, r->vb, r->ib ? r->ix : NULL, r->ib);
}
static void tap_draw(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) {
    rpk_group *p = tap_main; if (p) { if (p->nvm < RPK_VMAX) vhash(st, d, NULL, 0, NULL, 0, &p->vm[p->nvm++]); else p->c[RN_VOVF]++; }
    if (tap_o_draw) tap_o_draw(ctx, st, d);
}
static void tap_up(void *ctx, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    rpk_group *p = tap_main; if (p) { if (p->nvm < RPK_VMAX) vhash(st, d, v, vb, ix, ib, &p->vm[p->nvm++]); else p->c[RN_VOVF]++; }
    if (tap_o_up) tap_o_up(ctx, st, d, v, vb, ix, ib);
}
static void tap_jobdraw(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {   /* packet thread */
    rpk_group *p = tap_job; if (!p) return;
    if (p->nvj < RPK_VMAX) vhash(st, d, v, vb, ix, ib, &p->vj[p->nvj++]); else p->c[RN_VOVF]++;
}
static void verify_compare(rpk_group *p) {   /* main thread, the drawer has left */
    p->v_pending = 0;
    if (sa2v_d3d9_fe_job_why(&p->fj)) { p->c[RN_VSKIP]++; return; }   /* the job was closed under it (a resource change): nothing to compare */
    p->c[RN_VGROUPS]++;
    if (p->nvj > p->nvm) p->c[RN_VLEN]++;
    const uint32_t n = p->nvj < p->nvm ? p->nvj : p->nvm;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t mask = 0; for (int k = 0; k < 7; k++) if (p->vm[i].h[k] != p->vj[i].h[k]) { mask |= 1u << k; p->vcomp[k]++; }
        p->c[RN_VDRAWS]++;
        if (mask) { p->c[RN_VBAD]++; if (p->nvfirst < 4) { p->vfirst[p->nvfirst].group = (uint32_t)p->c[RN_VGROUPS]; p->vfirst[p->nvfirst].idx = i; p->vfirst[p->nvfirst].mask = mask; p->vfirst[p->nvfirst].m = p->vm[i]; p->vfirst[p->nvfirst].j = p->vj[i]; p->nvfirst++; } }
    }
}
static void rpk_worker(void *arg) {
    (void)arg;
    if (sa2v_rpk_core >= 0 && sa2v_rpk_core <= 2) sa2v_plat_set_cores(1u << sa2v_rpk_core);
    __atomic_store_n(&T.up, 1, __ATOMIC_RELEASE);
    for (;;) {
        sa2v_plat_sem_wait(&T.go);
        while (__atomic_load_n(&T.tail, __ATOMIC_ACQUIRE) != __atomic_load_n(&T.head, __ATOMIC_ACQUIRE)) {
            rpk_group *p = &G[T.q[T.tail & 63u]];
            const uint64_t t0 = sa2v_plat_mono_us();
            if (p->v_job) tap_job = p;
            sa2v_d3d9_fe_job_bind(&p->fj);
            const int rc = p->d.draw(sa2v_d3d9_nce_dev, p->g, &p->hdr, p->buf);
            sa2v_d3d9_fe_job_unbind(rc == 0);
            tap_job = NULL;
            const uint64_t dt = sa2v_plat_mono_us() - t0;
            p->draw_us += dt; if (dt > p->draw_max_us) p->draw_max_us = dt;
            if (rc == 0 && !sa2v_d3d9_fe_job_why(&p->fj)) p->c[RN_DRAWN]++; else p->c[RN_FAILED]++;
            __atomic_store_n(&T.tail, T.tail + 1u, __ATOMIC_RELEASE);
            __atomic_store_n(&p->busy, 0, __ATOMIC_RELEASE);   /* the last touch of the group: the main thread may begin it again */
        }
    }
}
void sa2v_rpk_boot(void) {
    if (T.up) return;
    if (sa2v_plat_sem_init(&T.go)) return;
    if (sa2v_plat_thread_create(rpk_worker, NULL, 256u * 1024u, "sa2v_rpk") != 0) return;
    while (!__atomic_load_n(&T.up, __ATOMIC_ACQUIRE)) sa2v_plat_sleep_us(100);
}

int sa2v_rpk_register(const sa2v_rpk_desc *d) {
#ifndef __vita__
    { static int env; if (!env) { env = 1; const char *e; if ((e = getenv("SA2V_RPK"))) sa2v_rpk = atoi(e); if ((e = getenv("SA2V_RPK_MASK"))) sa2v_rpk_mask = (uint32_t)strtoul(e, NULL, 0); } }
#endif
    if (ng >= RPK_MAXG || !d || !d->draw || !d->entry_bytes || (d->entry_bytes & 3u) || !d->max_entries || d->rec_bytes < 16384u) return -1;
    rpk_group *p = &G[ng];
    memset(p, 0, sizeof *p); p->d = *d;
    p->buf = rpk_alloc(d->entry_bytes * d->max_entries); p->rec = rpk_alloc(d->rec_bytes);
    if (d->max_reps) { p->rep = rpk_alloc(d->max_reps * (uint32_t)sizeof(sa2v_rpk_rep)); if (!p->rep) return -1; }
    if (!p->buf || !p->rec) return -1;
    sa2v_d3d9_fe_job_init(&p->fj, p->rec, d->rec_bytes);
    if (d->up_bytes) sa2v_d3d9_fe_job_up(&p->fj, d->up_bytes);
    return ng++;
}

sa2v_rpk_hdr *sa2v_rpk_begin(int gid, const uint8_t *g) {
    if (gid < 0 || gid >= ng) return NULL;
    rpk_group *p = &G[gid];
    p->c[RN_BEGIN]++;
    p->t_begin = sa2v_plat_mono_us(); p->t_path = 0; { const uint32_t fr = g32(g + 0x01A5578Cu); if (fr != p->last_frame) { p->last_frame = fr; p->frames++; } }
    if (p->v_pending && !__atomic_load_n(&p->busy, __ATOMIC_ACQUIRE)) verify_compare(p);
    if (!sa2v_rpk || !(sa2v_rpk_mask >> gid & 1u)) { p->c[RN_OFF]++; return NULL; }
    if (!sa2v_d3d9_nce_dev) { p->c[RN_NODEV]++; return NULL; }
    if (__atomic_load_n(&p->busy, __ATOMIC_ACQUIRE) || !sa2v_d3d9_fe_job_idle(&p->fj)) { p->c[RN_BUSY]++; return NULL; }   /* the previous submit's drawer still runs (or its splice is not played yet) */
    if (!T.up) { sa2v_rpk_boot(); if (!T.up) { p->c[RN_NODEV]++; return NULL; } }
    sa2v_rpk_hdr *h = &p->hdr;
    memset(h, 0, sizeof *h);
    memcpy(h->m0, g + g32(g + 0x01A557FCu), 48);
    h->pass = g[0x025EFEE0u]; h->ctrl = g32(g + 0x025F02D8u); h->frame = g32(g + 0x01A5578Cu); h->steps = g32(g + 0x0174B03Cu);
    p->n = 0; p->nrep = 0; p->open = 1; p->g = g;
    return h;
}
void *sa2v_rpk_add(int gid) {
    rpk_group *p = &G[gid];
    if (!p->open) return NULL;
    if (p->n >= p->d.max_entries) { p->c[RN_FULL]++; return NULL; }
    return p->buf + (size_t)p->d.entry_bytes * p->n++;
}
int (*sa2v_rpk_cap)(const uint8_t *g, uint32_t model);   /* the chunk draw's capture hook (sa2v_native_ninja2.c 0x42D500): set / cleared by the capture code around one stock call chain */
void sa2v_rpk_pop(int gid) { rpk_group *p = &G[gid]; if (p->open && p->n) p->n--; }
uint32_t sa2v_rpk_count(int gid) { return G[gid].open ? G[gid].n : 0u; }
void sa2v_rpk_abandon(int gid) { if (gid >= 0 && gid < ng) G[gid].open = 0; }
int sa2v_rpk_submit(int gid, uint8_t *g, uint32_t tail_inline) {
    (void)g;
    rpk_group *p = &G[gid];
    if (!p->open) return 0;
    p->open = 0; p->c[RN_SUBMIT]++;
    if (p->n <= tail_inline) { p->c[RN_EMPTY]++; return 0; }
    p->hdr.n = p->n - tail_inline;
    if (!sa2v_d3d9_fe_job_post(&p->fj)) { p->c[RN_NOPOST]++; return 0; }
    if (sa2v_rpk == 2) {   /* verify: the drawer runs into the job, the job is never spliced, the caller draws everything inline (tapped until sa2v_rpk_end) */
        sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
        if (!p->vm) { p->vm = rpk_alloc(RPK_VMAX * sizeof(rpk_vh)); p->vj = rpk_alloc(RPK_VMAX * sizeof(rpk_vh)); }
        if (!p->vm || !p->vj || tap_main || p->v_pending) { (void)sa2v_d3d9_fe_job_cancel(&p->fj); p->c[RN_VSKIP]++; return 0; }
        p->nvm = 0; p->nvj = 0; p->v_job = 1; sa2v_d3d9_fe_job_tap = tap_jobdraw;
        __atomic_store_n(&p->busy, 1, __ATOMIC_RELEASE);
        T.q[T.head & 63u] = (uint8_t)gid; __atomic_store_n(&T.head, T.head + 1u, __ATOMIC_RELEASE);
        sa2v_plat_sem_post(&T.go);
        sa2v_d3d9_pm_flush(d);   /* a draw still pending in the merge batch belongs to what came before the group */
        tap_o_draw = d->be.draw; tap_o_up = d->be.draw_up; tap_main = p; d->be.draw = tap_draw; d->be.draw_up = tap_up;
        return 0;
    }
    p->v_job = 0;
    __atomic_store_n(&p->busy, 1, __ATOMIC_RELEASE);
    T.q[T.head & 63u] = (uint8_t)gid; __atomic_store_n(&T.head, T.head + 1u, __ATOMIC_RELEASE);
    sa2v_plat_sem_post(&T.go);
    /* the splice takes a job that is still being built: the GXM thread waits for it at this position, the main thread does not. The splice marks the main
     * front-end state all dirty (the backend's copy is the job's end state from here on); the main shadow's VALUES and the guest render caches are untouched,
     * so they still agree with each other (rule R3: the caller draws the tail entries inline now). */
    if (!sa2v_d3d9_fe_job_splice(&p->fj)) { p->c[RN_NOSPLICE]++; return 0; }   /* (the job is cancelled: the drawer's calls do nothing; busy until it has left) */
    p->c[RN_SPLICED]++; p->c[RN_ENTRIES] += p->hdr.n; p->t_path = 1;
    return 1;
}
void sa2v_rpk_end(int gid) {   /* after the group's inline draws (tail, or the whole group when submit returned 0) */
    if (gid < 0 || gid >= ng) return;
    rpk_group *p = &G[gid];
    if (rec_main == p) (void)sa2v_rpk_rec_end(gid);
    if (p->t_begin) { const int k = sa2v_rpk == 2 ? 2 : p->t_path; p->main_us[k] += sa2v_plat_mono_us() - p->t_begin; p->main_n[k]++; p->t_begin = 0; }
    if (tap_main == p) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (d) { sa2v_d3d9_pm_flush(d); d->be.draw = tap_o_draw; d->be.draw_up = tap_o_up; } tap_main = NULL; p->v_pending = 1; }
    if (p->v_pending && !__atomic_load_n(&p->busy, __ATOMIC_ACQUIRE)) verify_compare(p);
}
struct sa2v_d3d9 *sa2v_rpk_dev(void) { return sa2v_d3d9_nce_dev; }

void sa2v_rpk_report(void (*sink)(const char *)) {
    if (!ng || (!sa2v_rpk && !G[0].c[RN_SUBMIT])) return;
    char b[520];
    for (int i = 0; i < ng; i++) {
        const rpk_group *p = &G[i]; const double ns = p->c[RN_DRAWN] + p->c[RN_FAILED] ? (double)(p->c[RN_DRAWN] + p->c[RN_FAILED]) : 1.0;
        snprintf(b, sizeof b, "RPK %d %s rpk %d | begins %llu: off %llu busy %llu no-device %llu | submits %llu: spliced %llu (entries %llu, %.1f each), nothing to send %llu, post refused %llu, "
                 "splice refused %llu | entry buffer full %llu | drawer: ok %llu failed %llu (last why %u), %.1f us each (max %llu)", i, p->d.name ? p->d.name : "?", sa2v_rpk,
                 (unsigned long long)p->c[RN_BEGIN], (unsigned long long)p->c[RN_OFF], (unsigned long long)p->c[RN_BUSY], (unsigned long long)p->c[RN_NODEV], (unsigned long long)p->c[RN_SUBMIT],
                 (unsigned long long)p->c[RN_SPLICED], (unsigned long long)p->c[RN_ENTRIES], p->c[RN_SPLICED] ? (double)p->c[RN_ENTRIES] / (double)p->c[RN_SPLICED] : 0.0,
                 (unsigned long long)p->c[RN_EMPTY], (unsigned long long)p->c[RN_NOPOST], (unsigned long long)p->c[RN_NOSPLICE], (unsigned long long)p->c[RN_FULL],
                 (unsigned long long)p->c[RN_DRAWN], (unsigned long long)p->c[RN_FAILED], (unsigned)sa2v_d3d9_fe_job_why(&p->fj), (double)p->draw_us / ns, (unsigned long long)p->draw_max_us);
        sink(b);
        {   /* the main-thread cost of the group, begin .. end: does the packet path make the main thread cheaper? */
            const double fr = p->frames ? (double)p->frames : 1.0;
            snprintf(b, sizeof b, "RPKT %d %s main thread, begin..end: stock inline %llu groups %.1f us each | packet path (capture + submit + inline head / tail) %llu groups %.1f us each | "
                     "verify %llu groups | frames %llu: %.1f us/frame in all | representatives not recorded (full) %llu", i, p->d.name ? p->d.name : "?",
                     (unsigned long long)p->main_n[0], p->main_n[0] ? (double)p->main_us[0] / (double)p->main_n[0] : 0.0, (unsigned long long)p->main_n[1], p->main_n[1] ? (double)p->main_us[1] / (double)p->main_n[1] : 0.0,
                     (unsigned long long)p->main_n[2], (unsigned long long)p->frames, (double)(p->main_us[0] + p->main_us[1] + p->main_us[2]) / fr, (unsigned long long)p->c[RN_RECFULL]);
            sink(b);
        }
        if (p->c[RN_VGROUPS] | p->c[RN_VSKIP]) {
            snprintf(b, sizeof b, "RPKV %d %s verify: groups compared %llu (not compared %llu), drawer draws %llu, MISMATCH %llu (geo %u rs %u ss %u tex %u bind %u vsf %u psf %u), "
                     "drawer made more draws than stock %llu, hash list full %llu", i, p->d.name ? p->d.name : "?", (unsigned long long)p->c[RN_VGROUPS], (unsigned long long)p->c[RN_VSKIP],
                     (unsigned long long)p->c[RN_VDRAWS], (unsigned long long)p->c[RN_VBAD], p->vcomp[0], p->vcomp[1], p->vcomp[2], p->vcomp[3], p->vcomp[4], p->vcomp[5], p->vcomp[6],
                     (unsigned long long)p->c[RN_VLEN], (unsigned long long)p->c[RN_VOVF]);
            sink(b);
            for (uint32_t k = 0; k < p->nvfirst; k++) { snprintf(b, sizeof b, "RPKV %d first mismatches: group %u draw %u parts 0x%02x (bit 0 geo .. 6 psf) | stock geo %08x vsf %08x psf %08x | drawer geo %08x vsf %08x psf %08x",
                i, p->vfirst[k].group, p->vfirst[k].idx, p->vfirst[k].mask, p->vfirst[k].m.h[0], p->vfirst[k].m.h[5], p->vfirst[k].m.h[6], p->vfirst[k].j.h[0], p->vfirst[k].j.h[5], p->vfirst[k].j.h[6]); sink(b); }
        }
    }
    if (sa2v_d3d9_fe_job_line(b, sizeof b) > 0) sink(b);   /* MTFE: posts / splices / GXM-thread waits at splices */
}
