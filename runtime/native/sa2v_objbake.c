/* sa2v_objbake.c: obj_bake (run.cfg obj_bake=, default 0; 12-13 WB scenery merge, Jast 04:43 Track 1). 9 = CENSUS only.
 *
 * Target: the static scenery display 0x76F060 (WB: 18 copies of one 17-part model + 3 small; 327 draws a frame, skipping the
 * callback = core 0 -5.6 ms). A merge serves each copy's parts from one pre-transformed vertex set, so it needs to know, from
 * the real draws on the Vita (the tap sa2v_d3d9_lbk_tap, the resolved state of every draw):
 *   - per (table entry, draw k): shader pair, declaration, stream 0 (vb, offset, stride), prim / start / count, textures 0-1,
 *     render-state and sampler hashes: do they repeat across copies and frames (static geometry proof)?
 *   - the part transform D_k = inv(T) x C_k, T = the matrix-stack top at the 0x4934B0 root call (camera x copy), C_k = VS c0-2
 *     of draw k: constant across copies and frames => parts can be pre-transformed into the copy's root space;
 *   - VS / PS constant registers (beyond c0-3) that differ between the parts of one copy, between copies, between frames;
 *   - render states / samplers / textures that change inside one copy (the merge keys).
 * Log: OBJBAKE lines (sa2v_objbake_report). Wiring: sa2v_ne.c disp_cb calls pre / post around 0x76F060; -Wl,--wrap=sub_4934b0. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include "sa2v_guestcall.h"
#include "sa2v_d3d9.h"

int sa2v_objbake;
extern int sa2v_objbake_scope; extern uint64_t sa2v_objbake_n[12];
static void bk_pre(const uint8_t *g, uint32_t task); static void bk_report(void (*sink)(const char *));
extern void (*sa2v_d3d9_lbk_tap)(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g);

static inline uint32_t g32(const uint8_t *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
static inline float gf(const uint8_t *g, uint32_t a) { float v; memcpy(&v, g + a, 4); return v; }
static uint32_t fnv(const void *p, size_t n) { const uint8_t *b = p; uint32_t h = 2166136261u; while (n--) { h ^= *b++; h *= 16777619u; } return h; }

#define OB_K 32u      /* draws per copy kept */
#define OB_E 8u       /* table entries (models) kept */
typedef struct { uint32_t vs, ps, decl, vb, off, stride, prim, start, count, tex0, tex1, rsh, ssh, kind; double D[12]; float vsf[160][4], psf[8][4]; } ob_draw;
static struct {
    uint32_t ent[OB_E], entn[OB_E]; unsigned nent; ob_draw d[OB_E][OB_K]; uint8_t nd[OB_E], have[OB_E];
    /* current copy */
    const uint8_t *g; int on, ei, k; double T[12]; int tok; uint32_t d1;
    ob_draw cur[OB_K];
    /* tallies */
    uint64_t copies, draws, key_bad, d_cmp, nd_bad, root_calls, tap_kinds[4];
    double d_max;
    uint32_t vs_in[8], ps_in[2], vs_x[8], ps_x[2];   /* regs differing inside one copy / vs the first copy of the same entry (same k) */
    uint32_t rs_chg_in, ss_chg_in, tex_chg_in, shader_chg_in, decl_chg_in, vb_chg_in, distinct_tex;
    uint32_t texs[16]; unsigned ntex;
} OB;
static void (*ob_prev_tap)(int, const sa2v_gfx_state *, const sa2v_gfx_draw *);

static int inv34(const double *m, double *o) {
    const double c00 = m[5] * m[10] - m[6] * m[9], c01 = m[6] * m[8] - m[4] * m[10], c02 = m[4] * m[9] - m[5] * m[8];
    const double det = m[0] * c00 + m[1] * c01 + m[2] * c02; if (det == 0 || det != det) return 0; const double id = 1.0 / det;
    o[0] = c00 * id; o[1] = (m[2] * m[9] - m[1] * m[10]) * id; o[2] = (m[1] * m[6] - m[2] * m[5]) * id;
    o[4] = c01 * id; o[5] = (m[0] * m[10] - m[2] * m[8]) * id; o[6] = (m[2] * m[4] - m[0] * m[6]) * id;
    o[8] = c02 * id; o[9] = (m[1] * m[8] - m[0] * m[9]) * id; o[10] = (m[0] * m[5] - m[1] * m[4]) * id;
    for (int i = 0; i < 3; i++) o[4 * i + 3] = -(o[4 * i] * m[3] + o[4 * i + 1] * m[7] + o[4 * i + 2] * m[11]);
    return 1;
}
static void mul34(const double *a, const double *b, double *o) {
    for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) o[4 * i + j] = a[4 * i] * b[j] + a[4 * i + 1] * b[4 + j] + a[4 * i + 2] * b[8 + j];
        o[4 * i + 3] = a[4 * i] * b[3] + a[4 * i + 1] * b[7] + a[4 * i + 2] * b[11] + a[4 * i + 3]; }
}

static void ob_tap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *gd) {
    if (ob_prev_tap) ob_prev_tap(kind, st, gd);
    if (!OB.on) return;
    OB.tap_kinds[kind & 3]++;
    if (OB.k >= (int)OB_K) { OB.k++; return; }
    ob_draw *d = &OB.cur[OB.k++];
    d->kind = (uint32_t)kind; d->vs = st->vs; d->ps = st->ps; d->decl = st->decl; d->vb = st->stream[0].vb; d->off = st->stream[0].offset; d->stride = st->stream[0].stride;
    d->prim = gd->prim; d->start = gd->up ? 0 : (gd->indexed ? gd->start_index : gd->start_vertex); d->count = gd->prim_count;
    d->tex0 = st->tex[0]; d->tex1 = st->tex[1];
    d->rsh = fnv(st->rs, sizeof st->rs); d->ssh = fnv(st->ss, sizeof st->ss);
    memcpy(d->vsf, st->vsf, sizeof d->vsf); memcpy(d->psf, st->psf, sizeof d->psf);
    if (OB.tok) { double C[12], iT[12]; for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) C[4 * i + j] = st->vsf[i][j];
        if (inv34(OB.T, iT)) mul34(iT, C, d->D); else memset(d->D, 0, sizeof d->D); }
}

/* 0x4934B0 root call: T = the stack top as it enters (camera x copy) */
void *__real_sub_4934b0(void *state, uint32_t pc, void *memory);
static void bk_root(const uint8_t *g, uint32_t root);
void *__wrap_sub_4934b0(void *state, uint32_t pc, void *memory) {
    if (sa2v_objbake == 1 && sa2v_objbake_scope == 1) {   /* the copy's root call (0x76F060 -> 0x4934B0); nested calls are inside the translated body */
        sa2v_objbake_scope = 2;
        bk_root((const uint8_t *)memory, gc_rd32((const uint8_t *)memory + gc_rd32((const uint8_t *)state + GC_ESP) + 4u));
        void *r = __real_sub_4934b0(state, pc, memory);
        return r;
    }
    if (OB.on && !OB.tok) {
        const uint8_t *g = memory; const uint32_t top = g32(g, 0x1A557FCu);
        for (int i = 0; i < 12; i++) OB.T[i] = gf(g, top + 4u * i);
        OB.tok = 1; OB.root_calls++;
    }
    return __real_sub_4934b0(state, pc, memory);
}

/* obj_bake=8 (TEST ONLY, wrong image): inside a 0x76F060 copy only the first model reaches 0x42B5A0's chain + draw; the rest
 * leave through the stock culled exit. Lower bound of what a per-copy merged model saves (the tree walk and per-part light
 * code still run). */
int sa2v_objbake_scope; static unsigned ob_parts; uint64_t sa2v_objbake_skipped;
int sa2v_objbake_m1_part(const uint8_t *g, uint32_t model);
int sa2v_objbake_part(const uint8_t *g, uint32_t model) { if (sa2v_objbake == 1) return sa2v_objbake_m1_part(g, model); if (ob_parts++ == 0) return 0; sa2v_objbake_skipped++; return 1; }
void sa2v_objbake_pre(const uint8_t *g, uint32_t task, uint32_t tgt) {
    if (tgt == 0x76F060u && sa2v_objbake == 8) { sa2v_objbake_scope = 1; ob_parts = 0; return; }
    if (tgt == 0x76F060u && sa2v_objbake == 1) { bk_pre(g, task); return; }
    if (tgt != 0x76F060u || sa2v_objbake != 9) return;
    const uint32_t d1 = g32(g, task + 0x34u);
    OB.ei = (int)(0x9DFA58u + 0x2Cu * g[d1 + 3u]); OB.k = 0; OB.tok = 0; OB.d1 = d1; OB.g = g; OB.on = 1;
    if (sa2v_d3d9_lbk_tap != ob_tap) { ob_prev_tap = sa2v_d3d9_lbk_tap; sa2v_d3d9_lbk_tap = ob_tap; }
}
static void reg_diff(const float (*a)[4], const float (*b)[4], unsigned n, unsigned from, uint32_t *m) {
    for (unsigned r = from; r < n; r++) if (memcmp(a[r], b[r], 16)) m[r >> 5] |= 1u << (r & 31);
}
static void bk_post(void);
void sa2v_objbake_post(void) {
    if (sa2v_objbake == 1) bk_post();
    sa2v_objbake_scope = 0;
    if (!OB.on) return;
    OB.on = 0; sa2v_d3d9_lbk_tap = ob_prev_tap; ob_prev_tap = NULL;
    OB.copies++;
    const int n = OB.k > (int)OB_K ? (int)OB_K : OB.k;
    OB.draws += (uint64_t)OB.k;
    for (int k = 1; k < n; k++) {   /* inside the copy */
        const ob_draw *a = &OB.cur[k - 1], *b = &OB.cur[k];
        reg_diff(a->vsf, b->vsf, 160, 4, OB.vs_in); reg_diff(a->psf, b->psf, 8, 0, OB.ps_in);
        OB.rs_chg_in += a->rsh != b->rsh; OB.ss_chg_in += a->ssh != b->ssh; OB.tex_chg_in += a->tex0 != b->tex0 || a->tex1 != b->tex1;
        OB.shader_chg_in += a->vs != b->vs || a->ps != b->ps; OB.decl_chg_in += a->decl != b->decl; OB.vb_chg_in += a->vb != b->vb;
    }
    for (int k = 0; k < n; k++) { unsigned i; for (i = 0; i < OB.ntex; i++) if (OB.texs[i] == OB.cur[k].tex0) break; if (i == OB.ntex && OB.ntex < 16) OB.texs[OB.ntex++] = OB.cur[k].tex0; }
    if (n <= 0) return;
    const uint32_t ent = (uint32_t)OB.ei;
    int e = -1; for (unsigned i = 0; i < OB.nent; i++) if (OB.ent[i] == ent && OB.entn[i] == (uint32_t)n) e = (int)i;
    if (e < 0) { if (OB.nent >= OB_E) { OB.nd_bad++; return; } e = (int)OB.nent; OB.ent[OB.nent] = ent; OB.entn[OB.nent++] = (uint32_t)n; }
    if (!OB.have[e]) { memcpy(OB.d[e], OB.cur, sizeof OB.cur); OB.nd[e] = (uint8_t)n; OB.have[e] = 1; return; }
    for (int k = 0; k < n; k++) {
        const ob_draw *a = &OB.d[e][k], *b = &OB.cur[k];
        if (a->vs != b->vs || a->ps != b->ps || a->decl != b->decl || a->vb != b->vb || a->off != b->off || a->stride != b->stride || a->prim != b->prim ||
            a->start != b->start || a->count != b->count || a->tex0 != b->tex0 || a->tex1 != b->tex1 || a->rsh != b->rsh || a->ssh != b->ssh) OB.key_bad++;
        reg_diff(a->vsf, b->vsf, 160, 4, OB.vs_x); reg_diff(a->psf, b->psf, 8, 0, OB.ps_x);
        if (OB.tok) { double m = 0; for (int i = 0; i < 12; i++) { const double x = fabs(a->D[i] - b->D[i]) / (fabs(a->D[i]) + 1.0); if (x > m) m = x; } OB.d_cmp++; if (m > OB.d_max) OB.d_max = m; }
    }
}
static void fmt_mask(char *b, size_t n, const uint32_t *m, unsigned regs) {
    size_t o = 0; b[0] = 0;
    for (unsigned r = 0; r < regs && o + 12 < n; r++) if (m[r >> 5] >> (r & 31) & 1u) { unsigned e = r; while (e + 1 < regs && (m[(e + 1) >> 5] >> ((e + 1) & 31) & 1u)) e++;
        o += (size_t)snprintf(b + o, n - o, e > r ? "%u-%u," : "%u,", r, e); r = e; }
    if (!o) snprintf(b, n, "none");
}
void sa2v_objbake_report(void (*sink)(const char *)) {
    if (sa2v_objbake == 1) { bk_report(sink); return; }
    if (sa2v_objbake == 8 || sa2v_objbake_skipped) { char m[120]; snprintf(m, sizeof m, "OBJBAKE ceiling(8): parts skipped %llu", (unsigned long long)sa2v_objbake_skipped); sink(m); }
    if (!OB.copies) return;
    char l[1400], a[200], b[200], c[200], d[200];
    fmt_mask(a, sizeof a, OB.vs_in, 160); fmt_mask(b, sizeof b, OB.ps_in, 8); fmt_mask(c, sizeof c, OB.vs_x, 160); fmt_mask(d, sizeof d, OB.ps_x, 8);
    snprintf(l, sizeof l, "OBJBAKE census: copies %llu draws %llu (taps vb %llu up %llu ivb %llu iup %llu), root calls %llu, entries %u, draws/copy-entry0 %u | key mismatches %llu, entry slots full %llu, D compares %llu max rel %.3g | inside a copy: VS regs differ %s; PS %s; changes rs %u ss %u tex %u shader %u decl %u vb %u; distinct tex0 %u | across copies/frames: VS %s; PS %s",
        (unsigned long long)OB.copies, (unsigned long long)OB.draws, (unsigned long long)OB.tap_kinds[0], (unsigned long long)OB.tap_kinds[1], (unsigned long long)OB.tap_kinds[2], (unsigned long long)OB.tap_kinds[3],
        (unsigned long long)OB.root_calls, OB.nent, OB.nd[0], (unsigned long long)OB.key_bad, (unsigned long long)OB.nd_bad, (unsigned long long)OB.d_cmp, OB.d_max,
        a, b, OB.rs_chg_in, OB.ss_chg_in, OB.tex_chg_in, OB.shader_chg_in, OB.decl_chg_in, OB.vb_chg_in, OB.ntex, c, d);
    sink(l);
    for (unsigned e = 0; e < OB.nent && e < 2; e++) for (unsigned k = 0; k < OB.nd[e] && k < 17; k++) {   /* per draw: D (part transform) and the varying registers */
        const ob_draw *x = &OB.d[e][k]; const double *D = x->D; const float (*v)[4] = x->vsf;
        snprintf(l, sizeof l, "OBJBAKE e%u k%u D %.4g %.4g %.4g %.4g | %.4g %.4g %.4g %.4g | %.4g %.4g %.4g %.4g || c12 %.4g %.4g %.4g %.4g c13 %.4g %.4g %.4g %.4g c14 %.4g %.4g %.4g %.4g c15 %.4g %.4g %.4g %.4g c40 %.4g %.4g %.4g %.4g c155 %.4g %.4g %.4g %.4g",
            e, k, D[0], D[1], D[2], D[3], D[4], D[5], D[6], D[7], D[8], D[9], D[10], D[11],
            v[12][0], v[12][1], v[12][2], v[12][3], v[13][0], v[13][1], v[13][2], v[13][3], v[14][0], v[14][1], v[14][2], v[14][3], v[15][0], v[15][1], v[15][2], v[15][3],
            v[40][0], v[40][1], v[40][2], v[40][3], v[155][0], v[155][1], v[155][2], v[155][3]);
        sink(l);
    }
    for (unsigned e = 0; e < OB.nent && e < 4; e++) {   /* the first copy of each entry, draw by draw */
        size_t o = (size_t)snprintf(l, sizeof l, "OBJBAKE entry 0x%X draws %u:", OB.ent[e], OB.nd[e]);
        for (unsigned k = 0; k < OB.nd[e] && o + 60 < sizeof l; k++) { const ob_draw *x = &OB.d[e][k];
            o += (size_t)snprintf(l + o, sizeof l - o, " [%u vs%u ps%u dc%u vb%u+%u/%u p%u s%u n%u t%u,%u r%04x]", k, x->vs, x->ps, x->decl, x->vb, x->off, x->stride, x->prim, x->start, x->count, x->tex0, x->tex1, x->rsh & 0xFFFFu); }
        sink(l);
    }
}

/* ===================================================================================== obj_bake=1: the merge (12-13)
 * Per root object of a 0x76F060 copy (hi / lo LOD trees are separate roots): the first copy drawn is CAPTURED (tap on: every
 * draw, the model 0x42B5A0 was drawing it for, its state). Members = the tree's models with no translucent mesh set ([+0x12] = 0;
 * the others go through the game's sort queue 0x4932C0 / 0x4926D0 and stay stock). Part 0 = the first member drawn: it is drawn
 * by the game every frame (it sets every register, light and shadow state of the copy). Every other member draw is turned into
 * triangles in part 0's frame (E_k = inv(C_0) C_k from the VS rows c0-2; normals by E_k's 3x3, the shader renormalises; parts with
 * E_k = identity are copied byte for byte), grouped by (texture 0-1, c40) and uploaded once into a host vertex buffer.
 * Each later copy: members after part 0 leave 0x42B5A0 through the game's culled exit (0x42B6EB); right after part 0's 0x42BED0
 * the groups are drawn with the front end's state as part 0 left it (only stream 0, textures 0-1 and c40 change, and are put back).
 * Refused (capture): another shader / declaration / render-state / sampler set than part 0, VS registers other than c0-3, c12-15,
 * c40 differing, PS c0-31 differing, no float3 POSITION. Per copy, stock instead: a shadow caster within reach of the copy's
 * bound (0x495EB0's test with a margin), part 0's stream / texture not the captured ones (then the bake is dropped and taken again). */
#define BK_N 24u
#define BK_G 12u
#define BK_M 40u
#define CAP_D 64u
typedef struct { uint32_t tex0, tex1; float c40[4]; uint32_t start, nprim; } bk_grp;
typedef struct { uint32_t root, mem[BK_M], nmem, part0, p0_vb, p0_tex0, stride, ngrp, state, fails, needq0; float c155x; double R; bk_grp grp[BK_G]; } bk_rec;   /* state 0 free, 1 ok, 2 refused */
typedef struct { uint32_t model, vs, ps, decl, vb, off, stride, prim, start, count, tex0, tex1, rsh, ssh; float c40[4], c155x; double C[12]; uint32_t vbad, pbad; } cap_d;
static bk_rec BK[BK_N]; static unsigned bk_n; static uint32_t bk_last[6];   /* last capture: draws, model-less draws, distinct models, with translucent sets, queue word, members */
static struct { int on; uint32_t root, model; unsigned n; cap_d d[CAP_D]; float vsf0[160][4], psf0[32][4]; int have0; } CAP;
static bk_rec *bk_cur; static int bk_first_done, bk_emit_pend; static float bk_pos[3];
static uint32_t bk_pool, bk_pool_used, bk_devgen; static uint8_t *bk_scr;
static void (*bk_prev_tap)(int, const sa2v_gfx_state *, const sa2v_gfx_draw *); static const uint8_t *bk_cap_g; static bk_rec *bk_cap_rec;
#define BK_POOL_BYTES (768u * 1024u)
uint64_t sa2v_objbake_n[12];   /* 0 copies, 1 baked copies, 2 parts skipped, 3 groups drawn, 4 shadow stock, 5 stale drops, 6 captures, 7 refused, 8 capture refuse reason last, 9 vertices baked, 10 no-bake copies, 11 pool full */
uint32_t sa2v_d3d9_lbk_devgen(void);
struct sa2v_d3d9 *sa2v_d3d9_lbk_dev(void);
const sa2v_gfx_state *sa2v_d3d9_lbk_state(void);
void sa2v_d3d9_lbk_begin(void);
void sa2v_d3d9_lbk_draw(uint32_t prim, uint32_t start, uint32_t count);
uint32_t sa2v_d3d9_lbk_vb_new(uint32_t bytes);
void sa2v_d3d9_lbk_vb_put(uint32_t id, uint32_t off, const void *data, uint32_t n);
const uint8_t *sa2v_d3d9_lbk_vb_bytes(uint32_t id, uint32_t *bytes, uint32_t *wgen);
uint32_t sa2v_d3d9_lbk_decl(uint32_t id, const uint8_t **elems);
void sa2v_d3d9_fe_set_texture_id(struct sa2v_d3d9 *d, uint32_t stage, uint32_t id);
void sa2v_d3d9_fe_set_stream_id(struct sa2v_d3d9 *d, uint32_t n, uint32_t id, uint32_t offset, uint32_t stride);
uint32_t sa2v_d3d9_fe_set_consts_host(struct sa2v_d3d9 *d, int ps, uint32_t start, const void *src, uint32_t count);

static inline int gokb(uint32_t a) { return a - 0x10000u < 0x0BFF0000u; }
static double bk_tree_r(const uint8_t *g, uint32_t obj, double dist, int depth, unsigned *budget) {   /* 0x4934B0 applies every node's translation, no scale */
    double R = 0;
    for (; obj; obj = g32(g, obj + 0x30u)) {
        if (!gokb(obj) || depth > 32 || !*budget) return -1;
        (*budget)--;
        double p2 = 0; for (int i = 0; i < 3; i++) { const double a = gf(g, obj + 8u + 4u * i); p2 += a * a; }
        if (!(p2 < 1e12)) return -1;
        const double dn = dist + sqrt(p2);
        const uint32_t m = g32(g, obj + 4u);
        if (m) { if (!gokb(m)) return -1; double c2 = 0; for (int i = 0; i < 3; i++) { const double a = gf(g, m + 0x14u + 4u * i); c2 += a * a; }
            const double r = gf(g, m + 0x20u); if (!(r >= 0) || r > 1e5 || !(c2 < 1e12)) return -1; if (dn + sqrt(c2) + r > R) R = dn + sqrt(c2) + r; }
        const uint32_t ch = g32(g, obj + 0x2Cu);
        if (ch) { const double rc = bk_tree_r(g, ch, dn, depth + 1, budget); if (rc < 0) return -1; if (rc > R) R = rc; }
    }
    return R;
}
static int bk_shadowed(const uint8_t *g, const float c[3], double R) {   /* landbake lb_shadowed_at, the copy's bound as the sphere */
    const int32_t n = (int16_t)(g[0x01A5A3ECu] | g[0x01A5A3EDu] << 8);
    if (n <= 0) return 0;
    for (int32_t i = 0; i < n && i < 256; i++) { const uint32_t a = 0x019ED3F8u + 0x20u * (uint32_t)i;
        if (!g[a]) continue;
        const double dx = gf(g, a + 4) - c[0], dy = gf(g, a + 8) - c[1], dz = gf(g, a + 12) - c[2], s = gf(g, a + 16) + R + 1.0;
        if (!(dx * dx + dy * dy + dz * dz > s * s)) return 1; }
    return 0;
}
static bk_rec *bk_find(uint32_t root) { for (unsigned i = 0; i < bk_n; i++) if (BK[i].root == root) return &BK[i]; return NULL; }
static int bk_member(const bk_rec *b, uint32_t m) { for (unsigned i = 0; i < b->nmem; i++) if (b->mem[i] == m) return 1; return 0; }

static void bk_tap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *gd) {
    if (!CAP.on || CAP.n >= CAP_D) { CAP.n += CAP.on; return; }
    cap_d *d = &CAP.d[CAP.n++];
    memset(d, 0, sizeof *d);
    d->model = CAP.model; d->vs = st->vs; d->ps = st->ps; d->decl = st->decl; d->vb = st->stream[0].vb; d->off = st->stream[0].offset; d->stride = st->stream[0].stride;
    d->prim = (kind == 0 && !gd->up && !gd->indexed) ? gd->prim : 0; d->start = gd->start_vertex; d->count = gd->prim_count;
    d->tex0 = st->tex[0]; d->tex1 = st->tex[1]; d->rsh = fnv(st->rs, sizeof st->rs); d->ssh = fnv(st->ss, sizeof st->ss);
    memcpy(d->c40, st->vsf[40], 16); d->c155x = st->vsf[155][0];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) d->C[4 * i + j] = st->vsf[i][j];
    if (!CAP.have0) { memcpy(CAP.vsf0, st->vsf, sizeof CAP.vsf0); memcpy(CAP.psf0, st->psf, sizeof CAP.psf0); CAP.have0 = 1; }
    else {
        for (unsigned r = 4; r < 160; r++) { if ((r >= 12 && r <= 15) || r == 40) continue; if (memcmp(st->vsf[r], CAP.vsf0[r], 16)) { d->vbad = r; break; } }
        for (unsigned r = 0; r < 32; r++) if (memcmp(st->psf[r], CAP.psf0[r], 16)) { d->pbad = r + 1; break; }
    }
}
/* finish a capture into a bake (or a refusal); reason codes in sa2v_objbake_n[8] */
static void bk_refuse(bk_rec *b, int why) { b->state = 2; sa2v_objbake_n[7]++; sa2v_objbake_n[8] = (uint64_t)why; }
static void bk_build(const uint8_t *g, bk_rec *b) {
    const unsigned n = CAP.n;
    if (n > CAP_D) { bk_refuse(b, 1); return; }
    { uint32_t ms[CAP_D]; unsigned nm_ = 0, nz = 0, ntr = 0; for (unsigned i = 0; i < n; i++) { const uint32_t m = CAP.d[i].model; if (!m) { nz++; continue; } unsigned j; for (j = 0; j < nm_; j++) if (ms[j] == m) break; if (j == nm_) { ms[nm_++] = m; ntr += g32(g, m + 0xCu) && (g[m + 0x12u] | g[m + 0x13u] << 8); } }
      bk_last[0] = n; bk_last[1] = nz; bk_last[2] = nm_; bk_last[3] = ntr; bk_last[4] = g32(g, 0x01A5A3D0u); }
    int p0 = -1; unsigned nm = 0;
    for (unsigned i = 0; i < n; i++) {   /* members: models without translucent sets, in draw order */
        const uint32_t m = CAP.d[i].model;
        if (!m) continue;
        if (g32(g, m + 0xCu) && (g[m + 0x12u] | g[m + 0x13u] << 8)) { if (g32(g, 0x01A5A3D0u)) continue; b->needq0 = 1; }   /* translucent sets: inline only while the sort queue is off */
        if (p0 < 0) p0 = (int)i;
        if (!bk_member(b, m)) { if (nm >= BK_M) { bk_refuse(b, 2); return; } b->mem[nm++] = m; b->nmem = nm; }
    }
    bk_last[5] = nm;
    if (p0 < 0 || nm < 2) { bk_refuse(b, 3); return; }
    const cap_d *q = &CAP.d[p0];
    b->part0 = q->model;
    const uint8_t *el = NULL; const uint32_t ne = sa2v_d3d9_lbk_decl(q->decl, &el);
    int pos = -1, nrm = -1;
    for (uint32_t e = 0; el && e < ne; e++) { const uint8_t *x = el + 8u * e; const uint16_t strm = (uint16_t)(x[0] | x[1] << 8), off = (uint16_t)(x[2] | x[3] << 8);
        if (strm != 0) { bk_refuse(b, 4); return; }
        if (x[6] == 0 && x[7] == 0) { if (x[4] != 2) { bk_refuse(b, 5); return; } pos = off; }      /* POSITION FLOAT3 */
        else if (x[6] == 3 && x[7] == 0) { if (x[4] != 2) { bk_refuse(b, 6); return; } nrm = off; }   /* NORMAL FLOAT3 */
        else if (x[6] == 1 || x[6] == 2 || x[6] == 4 || x[6] == 6 || x[6] == 7 || x[6] == 8 || x[6] == 9) { bk_refuse(b, 7); return; }   /* weights / tangents / psize / position-like */
    }
    if (pos < 0) { bk_refuse(b, 8); return; }
    const uint32_t stride = q->stride; b->stride = stride;
    if (!stride || stride > 64u || pos + 12 > (int)stride || (nrm >= 0 && nrm + 12 > (int)stride)) { bk_refuse(b, 9); return; }
    double iC0[12]; if (!inv34(q->C, iC0)) { bk_refuse(b, 10); return; }
    /* part 0's last draw: what the front end holds when the groups are drawn */
    unsigned last0 = (unsigned)p0; for (unsigned i = (unsigned)p0; i < n; i++) if (CAP.d[i].model == q->model) last0 = i;
    b->p0_vb = CAP.d[last0].vb; b->p0_tex0 = CAP.d[last0].tex0; b->c155x = CAP.d[last0].c155x;
    /* check every member draw, then build the groups */
    if (!bk_scr) bk_scr = (uint8_t *)malloc(BK_POOL_BYTES);
    if (!bk_scr) { bk_refuse(b, 11); return; }
    uint32_t gv[BK_G]; memset(gv, 0, sizeof gv); b->ngrp = 0;
    for (unsigned pass = 0; pass < 2; pass++) {   /* pass 0: count vertices per group; pass 1: write */
        uint32_t base[BK_G], at[BK_G];
        if (pass) { uint32_t tot = 0; for (unsigned k = 0; k < b->ngrp; k++) { base[k] = tot; at[k] = 0; tot += gv[k]; }
            if (bk_pool_used + tot * stride + stride > BK_POOL_BYTES) { sa2v_objbake_n[11]++; bk_refuse(b, 12); return; } }
        for (unsigned i = 0; i < n; i++) {
            const cap_d *d = &CAP.d[i];
            if (!bk_member(b, d->model) || d->model == q->model) continue;
            if (d->vs != q->vs || d->ps != q->ps || d->decl != q->decl || d->stride != stride || d->rsh != q->rsh || d->ssh != q->ssh) { bk_refuse(b, 13); return; }
            if (d->vbad || d->pbad) { bk_refuse(b, 14); return; }
            if (d->prim != 4u && d->prim != 5u) { bk_refuse(b, 15); return; }
            if (d->c155x != b->c155x) { bk_refuse(b, 16); return; }
            const uint32_t nv = d->prim == 4u ? 3u * d->count : d->count + 2u, ntri = d->count;
            unsigned k; for (k = 0; k < b->ngrp; k++) { const bk_grp *x = &b->grp[k]; if (x->tex0 == d->tex0 && x->tex1 == d->tex1 && !memcmp(x->c40, d->c40, 16)) break; }
            if (k == b->ngrp) { if (b->ngrp >= BK_G) { bk_refuse(b, 17); return; } bk_grp *x = &b->grp[b->ngrp++]; memset(x, 0, sizeof *x); x->tex0 = d->tex0; x->tex1 = d->tex1; memcpy(x->c40, d->c40, 16); }
            if (!pass) { gv[k] += 3u * ntri; continue; }
            uint32_t vbytes = 0; const uint8_t *src = sa2v_d3d9_lbk_vb_bytes(d->vb, &vbytes, NULL);
            const uint64_t lo = (uint64_t)d->off + (uint64_t)d->start * stride, hi = lo + (uint64_t)nv * stride;
            if (!src || hi > vbytes) { bk_refuse(b, 18); return; }
            double E[12]; mul34(iC0, d->C, E);
            int ident = 1; for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) { const double w = (r == c) ? 1.0 : 0.0; if (fabs(E[4 * r + c] - w) > (c == 3 ? 1e-4 : 1e-6)) ident = 0; }
            for (uint32_t t = 0; t < ntri; t++) {
                uint32_t ix[3];
                if (d->prim == 4u) { ix[0] = 3 * t; ix[1] = 3 * t + 1; ix[2] = 3 * t + 2; }
                else if (t & 1u) { ix[0] = t + 1; ix[1] = t; ix[2] = t + 2; }   /* strip: keep the winding */
                else { ix[0] = t; ix[1] = t + 1; ix[2] = t + 2; }
                for (int v = 0; v < 3; v++) {
                    uint8_t *o = bk_scr + (size_t)(base[k] + at[k]++) * stride;
                    memcpy(o, src + lo + (uint64_t)ix[v] * stride, stride);
                    if (ident) continue;
                    float p[3], r3[3]; memcpy(p, o + pos, 12);
                    for (int r = 0; r < 3; r++) r3[r] = (float)(E[4 * r] * p[0] + E[4 * r + 1] * p[1] + E[4 * r + 2] * p[2] + E[4 * r + 3]);
                    memcpy(o + pos, r3, 12);
                    if (nrm >= 0) { memcpy(p, o + nrm, 12); for (int r = 0; r < 3; r++) r3[r] = (float)(E[4 * r] * p[0] + E[4 * r + 1] * p[1] + E[4 * r + 2] * p[2]); memcpy(o + nrm, r3, 12); }
                }
            }
        }
        if (pass) {
            uint32_t tot = 0; for (unsigned k = 0; k < b->ngrp; k++) tot += gv[k];
            if (!bk_pool) { bk_pool = sa2v_d3d9_lbk_vb_new(BK_POOL_BYTES); bk_pool_used = 0; if (!bk_pool) { bk_refuse(b, 19); return; } }
            const uint32_t at0 = (bk_pool_used + stride - 1u) / stride * stride;
            sa2v_d3d9_lbk_vb_put(bk_pool, at0, bk_scr, tot * stride);
            bk_pool_used = at0 + tot * stride;
            for (unsigned k = 0; k < b->ngrp; k++) { b->grp[k].start = at0 / stride + base[k]; b->grp[k].nprim = gv[k] / 3u; }
            sa2v_objbake_n[9] += tot;
        }
    }
    unsigned budget = 512; b->R = bk_tree_r(g, b->root, 0, 0, &budget);
    if (b->R < 0) { bk_refuse(b, 20); return; }
    b->state = 1;
}
/* hooks */
int sa2v_objbake_m1_part(const uint8_t *g, uint32_t model) {   /* from sa2v_objbake_part (mode 1) */
    (void)g;
    if (CAP.on) { CAP.model = model; return 0; }
    bk_rec *b = bk_cur;
    if (!b || !bk_member(b, model)) return 0;
    if (model == b->part0 && !bk_first_done) { bk_first_done = 1; bk_emit_pend = 1; return 0; }
    if (!bk_first_done) return 0;   /* a member before part 0 (never in the capture order): stock */
    sa2v_objbake_n[2]++; return 1;
}
void sa2v_objbake_after(const uint8_t *g) {   /* 0x42B5A0, right after 0x42BED0 */
    (void)g;
    if (!bk_emit_pend) return;
    bk_emit_pend = 0;
    bk_rec *b = bk_cur; struct sa2v_d3d9 *d = sa2v_d3d9_lbk_dev(); const sa2v_gfx_state *st = sa2v_d3d9_lbk_state();
    if (!b || !d || !st) return;
    sa2v_d3d9_lbk_begin();
    if (st->stream[0].vb != b->p0_vb || st->tex[0] != b->p0_tex0 || st->vsf[155][0] != b->c155x) {   /* stale (or part 0 shadow-reached): drop the bake, draw the rest stock */
        sa2v_objbake_n[5]++; b->state = 0; b->fails++; bk_first_done = 0; bk_cur = NULL;   /* bk_first_done 0 + bk_cur NULL: later members draw stock */
        if (b->fails > 4) b->state = 2;
        return;
    }
    const uint32_t ovb = st->stream[0].vb, ovo = st->stream[0].offset, ovs = st->stream[0].stride, ot0 = st->tex[0], ot1 = st->tex[1];
    float oc40[4]; memcpy(oc40, st->vsf[40], 16);
    sa2v_d3d9_fe_set_stream_id(d, 0, bk_pool, 0, b->stride);
    for (unsigned k = 0; k < b->ngrp; k++) {
        const bk_grp *x = &b->grp[k];
        if (st->tex[0] != x->tex0) sa2v_d3d9_fe_set_texture_id(d, 0, x->tex0);
        if (st->tex[1] != x->tex1) sa2v_d3d9_fe_set_texture_id(d, 1, x->tex1);
        if (memcmp(st->vsf[40], x->c40, 16)) sa2v_d3d9_fe_set_consts_host(d, 0, 40, x->c40, 1);
        if (x->nprim) { sa2v_d3d9_lbk_draw(4, x->start, x->nprim); sa2v_objbake_n[3]++; }
    }
    if (st->tex[0] != ot0) sa2v_d3d9_fe_set_texture_id(d, 0, ot0);
    if (st->tex[1] != ot1) sa2v_d3d9_fe_set_texture_id(d, 1, ot1);
    if (memcmp(st->vsf[40], oc40, 16)) sa2v_d3d9_fe_set_consts_host(d, 0, 40, oc40, 1);
    sa2v_d3d9_fe_set_stream_id(d, 0, ovb, ovo, ovs);
}
static void bk_pre(const uint8_t *g, uint32_t task) {
    sa2v_objbake_n[0]++;
    if (sa2v_d3d9_lbk_devgen() != bk_devgen) { bk_devgen = sa2v_d3d9_lbk_devgen(); bk_n = 0; bk_pool = 0; bk_pool_used = 0; memset(BK, 0, sizeof BK); }
    const uint32_t d1 = g32(g, task + 0x34u);
    if (!gokb(d1)) return;
    for (int i = 0; i < 3; i++) bk_pos[i] = gf(g, d1 + 0x14u + 4u * i);
    sa2v_objbake_scope = 1; bk_cur = NULL; bk_first_done = 0; bk_emit_pend = 0; CAP.on = 0;
}
static void bk_root(const uint8_t *g, uint32_t root) {
    bk_rec *b = bk_find(root);
    if (!b) { if (bk_n >= BK_N) return; b = &BK[bk_n++]; memset(b, 0, sizeof *b); b->root = root; }
    if (b->state == 2) return;
    if (b->state == 0) {   /* take this copy as the capture */
        CAP.on = 1; CAP.root = root; CAP.model = 0; CAP.n = 0; CAP.have0 = 0; bk_cap_g = g; bk_cap_rec = b;
        if (sa2v_d3d9_lbk_tap != bk_tap) { bk_prev_tap = sa2v_d3d9_lbk_tap; sa2v_d3d9_lbk_tap = bk_tap; }
        return;
    }
    if (b->needq0 && g32(g, 0x01A5A3D0u)) { sa2v_objbake_n[4]++; return; }
    if (bk_shadowed(g, bk_pos, b->R)) { sa2v_objbake_n[4]++; return; }
    bk_cur = b; sa2v_objbake_n[1]++;
}
static void bk_post(void) {
    if (CAP.on) {
        CAP.on = 0; sa2v_d3d9_lbk_tap = bk_prev_tap; bk_prev_tap = NULL;
        sa2v_objbake_n[6]++;
        if (bk_cap_rec) bk_build(bk_cap_g, bk_cap_rec);
        bk_cap_rec = NULL;
    } else if (!bk_cur) sa2v_objbake_n[10]++;
    bk_cur = NULL; bk_first_done = 0; bk_emit_pend = 0;
}
static void bk_report(void (*sink)(const char *)) { char m[600]; unsigned ok = 0, rf = 0; for (unsigned i = 0; i < bk_n; i++) { ok += BK[i].state == 1; rf += BK[i].state == 2; }
        snprintf(m, sizeof m, "OBJBAKE merge: last capture draws %u no-model %u models %u translucent %u queue %u members %u | copies %llu baked %llu, parts skipped %llu, group draws %llu, shadow-stock %llu, stale drops %llu, captures %llu refused %llu (last why %llu), vertices %llu, unbaked copies %llu, pool full %llu | bakes %u ok %u refused %u pool %u KB", bk_last[0], bk_last[1], bk_last[2], bk_last[3], bk_last[4], bk_last[5],
            (unsigned long long)sa2v_objbake_n[0], (unsigned long long)sa2v_objbake_n[1], (unsigned long long)sa2v_objbake_n[2], (unsigned long long)sa2v_objbake_n[3], (unsigned long long)sa2v_objbake_n[4],
            (unsigned long long)sa2v_objbake_n[5], (unsigned long long)sa2v_objbake_n[6], (unsigned long long)sa2v_objbake_n[7], (unsigned long long)sa2v_objbake_n[8], (unsigned long long)sa2v_objbake_n[9],
            (unsigned long long)sa2v_objbake_n[10], (unsigned long long)sa2v_objbake_n[11], bk_n, ok, rf, bk_pool_used / 1024u);
        sink(m); }
