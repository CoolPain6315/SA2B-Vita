/* sa2v_landbake.c: LAND PRE-BAKE for the LandManager stages (Dry Lagoon first; branch ov26-bake, 2026-11-27; design docs/DL_27_PLAN.md "Land bake design",
 * approved by Jast as NOT pixel-identical; details docs/LAND_BAKE.md).
 *
 * run.cfg land_bake= (host env SA2V_LAND_BAKE), default 0 = nothing here runs:
 *   9  CENSUS (host): the native LandManager walk runs stock; every draw of every entry is tapped and the LBKC lines say what a bake has to know (entry
 *      transforms, shader pairs, vertex layouts, which constant registers differ between entries and between frames).
 *
 * Hooks: sa2v_nlwalk.c (pass + entry hooks of the native walk 0x47C2E0; sa2v_nland.c takes the native walk when land_bake > 0), sa2v_d3d9.c (lbk seam). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sa2v_guestcall.h"
#include "sa2v_d3d9.h"

int sa2v_land_bake;
void (*sa2v_nlw_pass_hook)(void *s, uint8_t *g, int phase, uint32_t list, int32_t n);   /* called by sa2v_nlwalk.c */
int (*sa2v_nlw_entry_hook)(void *s, uint8_t *g, uint32_t col, int32_t i, int32_t n);
extern void (*sa2v_d3d9_lbk_tap)(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g);
extern void (*sa2v_d3d9_lbk_tap_up)(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g, const void *vtx, uint32_t vbytes, const void *idx, uint32_t ibytes);
extern int sa2v_d3d9_lbk_dryrun;
uint64_t sa2v_frame_start_us;
uint32_t sa2v_prev_cpu_us, sa2v_prev_pre_us;
const sa2v_gfx_state *sa2v_d3d9_lbk_state(void);
const uint8_t *sa2v_d3d9_lbk_vb_bytes(uint32_t id, uint32_t *bytes, uint32_t *wgen);
uint32_t sa2v_d3d9_lbk_decl(uint32_t id, const uint8_t **elems);
void sa2v_lbk_log(const char *l);   /* weak sink below; the app / harness may define the strong one */

static inline uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline float rdf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
static void lbk_out(const char *l) { fprintf(stderr, "%s\n", l); }
__attribute__((weak)) void sa2v_lbk_log(const char *l) { lbk_out(l); }
#define LOG(...) do { char b_[1500]; snprintf(b_, sizeof b_, __VA_ARGS__); sa2v_lbk_log(b_); } while (0)

/* ================================================================ census (land_bake=9) ================================================================ */
#define CN_ENT 512u
#define CN_DR 12u
typedef struct { double W[5][12]; int wok; float vsf[256][4], psf[256][4]; uint32_t vb, off, stride, decl, vs, ps, tex0, tex1, prim, start, count, kind, seen; } cn_draw;
typedef struct { uint32_t col, obj, model, flags, seen, nd, maxd; float pos[3]; uint32_t rot[3]; cn_draw *d; } cn_ent;
static struct {
    cn_ent e[CN_ENT]; unsigned ne; cn_ent *cur; unsigned di, pass, passes[4];
    uint32_t vs_frame[8], ps_frame[8];      /* registers that changed between two frames for the same (entry, draw) */
    uint32_t vs_entry[8], ps_entry[8];      /* registers that differ between two entries' draws in the same pass */
    uint32_t vs_draw[8], ps_draw[8];        /* registers that differ between two draws of the same entry in the same pass */
    const cn_draw *prev_in_pass; unsigned prev_ent;
    uint64_t draws, kinds[4], taps_outside, over;
    uint32_t pairs[32][3]; unsigned npairs; uint32_t decls[16][2]; unsigned ndecl; uint32_t strides[8][2]; unsigned nstr;
} CN;
static void cn_mask(uint32_t *vm, uint32_t *pm, const cn_draw *a, const sa2v_gfx_state *st) {
    for (unsigned r = 0; r < 256; r++) {
        if (memcmp(a->vsf[r], st->vsf[r], 16)) vm[r >> 5] |= 1u << (r & 31);
        if (memcmp(a->psf[r], st->psf[r], 16)) pm[r >> 5] |= 1u << (r & 31);
    }
}
static void cn_count(uint32_t (*t)[2], unsigned *n, unsigned cap, uint32_t key) { unsigned i; for (i = 0; i < *n; i++) if (t[i][0] == key) break; if (i == *n) { if (*n >= cap) return; t[(*n)++][0] = key; t[i][1] = 0; } t[i][1]++; }
/* 3x4 affine (rows r0 r1 r2, each x y z t) in double */
typedef struct { double m[12]; } m34;
static m34 m34_from(const float (*r)[4]) { m34 o; for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) o.m[4 * i + j] = (double)r[i][j]; return o; }
static m34 m34_mul(const m34 *a, const m34 *b) { m34 o; for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) o.m[4 * i + j] = a->m[4 * i] * b->m[j] + a->m[4 * i + 1] * b->m[4 + j] + a->m[4 * i + 2] * b->m[8 + j];
    o.m[4 * i + 3] = a->m[4 * i] * b->m[3] + a->m[4 * i + 1] * b->m[7] + a->m[4 * i + 2] * b->m[11] + a->m[4 * i + 3]; } return o; }
static int m34_inv(const m34 *a, m34 *o) {
    const double *m = a->m; const double c00 = m[5] * m[10] - m[6] * m[9], c01 = m[6] * m[8] - m[4] * m[10], c02 = m[4] * m[9] - m[5] * m[8];
    const double det = m[0] * c00 + m[1] * c01 + m[2] * c02; if (det == 0 || det != det) return 0; const double id = 1.0 / det;
    o->m[0] = c00 * id; o->m[1] = (m[2] * m[9] - m[1] * m[10]) * id; o->m[2] = (m[1] * m[6] - m[2] * m[5]) * id;
    o->m[4] = c01 * id; o->m[5] = (m[0] * m[10] - m[2] * m[8]) * id; o->m[6] = (m[2] * m[4] - m[0] * m[6]) * id;
    o->m[8] = c02 * id; o->m[9] = (m[1] * m[8] - m[0] * m[9]) * id; o->m[10] = (m[0] * m[5] - m[1] * m[4]) * id;
    for (int i = 0; i < 3; i++) o->m[4 * i + 3] = -(o->m[4 * i] * m[3] + o->m[4 * i + 1] * m[7] + o->m[4 * i + 2] * m[11]);
    return 1; }
static double m34_dist(const m34 *a, const m34 *b) { double d = 0; for (int i = 0; i < 12; i++) { const double x = a->m[i] - b->m[i], s = (a->m[i] < 0 ? -a->m[i] : a->m[i]) + 1.0; const double r = (x < 0 ? -x : x) / s; if (r > d) d = r; } return d; }
static struct { m34 V; int vok; m34 W[5]; int wok[5]; uint32_t wsrc[5]; uint64_t h1_cmp[5], h1_bad[5]; double h1_max[5]; uint64_t c155_chg, c40_chg, ps5_chg, c66_chg, samples; uint32_t c155_vals[8]; unsigned n155;
                uint64_t wframe_cmp, wframe_chg; m34 Wprev[5]; int wprev_ok[5]; double eerr_max; uint64_t e_cmp; } HY;
static struct { uint64_t cmp[5], bad[5]; double max[5]; uint64_t psvs_cmp, psvs_bad; } H3;
static void cn_tap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g) {
    if (!CN.cur) { CN.taps_outside++; return; }
    H3.psvs_cmp++; if (memcmp(st->vsf[164], st->psf[164], 16 * 20)) H3.psvs_bad++;
    if (HY.vok && CN.di < CN_DR) {   /* hypotheses: E = V^-1 MV; slot k (c160 + 4k) = W_k E with W_k the same for every entry of the pass */
        m34 MV = m34_from(st->vsf), Vi, E, Ei;
        if (m34_inv(&HY.V, &Vi)) { E = m34_mul(&Vi, &MV);
            /* E against the object's own translation (rotations: the rotation part is checked for orthonormality only) */
            { const cn_ent *e = CN.cur; const double dx = E.m[3] - (double)e->pos[0], dy = E.m[7] - (double)e->pos[1], dz = E.m[11] - (double)e->pos[2]; double er = dx < 0 ? -dx : dx; if ((dy < 0 ? -dy : dy) > er) er = dy < 0 ? -dy : dy; if ((dz < 0 ? -dz : dz) > er) er = dz < 0 ? -dz : dz; if (er > HY.eerr_max) HY.eerr_max = er; HY.e_cmp++; }
            if (m34_inv(&E, &Ei)) for (int k = 0; k < 5; k++) { m34 S = m34_from(st->vsf + 164 + 4 * k), W = m34_mul(&S, &Ei);
                if (CN.cur->d) { cn_draw *dd = &CN.cur->d[CN.di];   /* H3: W of (entry, draw, k) is the same in every frame */
                    if (dd->wok) { m34 P; memcpy(P.m, dd->W[k], sizeof P.m); const double d3 = m34_dist(&W, &P); H3.cmp[k]++; if (d3 > 1e-3) H3.bad[k]++; if (d3 > H3.max[k]) H3.max[k] = d3; }
                    memcpy(dd->W[k], W.m, sizeof W.m); if (k == 4) dd->wok = 1; }
                if (!HY.wok[k]) { HY.W[k] = W; HY.wok[k] = 1; HY.wsrc[k] = CN.cur->col; }
                else { const double d = m34_dist(&W, &HY.W[k]); HY.h1_cmp[k]++; if (d > 1e-3) HY.h1_bad[k]++; if (d > HY.h1_max[k]) HY.h1_max[k] = d; } } }
    }
    CN.draws++; CN.kinds[kind & 3]++;
    cn_ent *e = CN.cur;
    if (CN.di >= CN_DR) { CN.over++; CN.di++; return; }
    if (!e->d) { e->d = calloc(CN_DR, sizeof *e->d); if (!e->d) return; }
    cn_draw *d = &e->d[CN.di];
    if (d->seen) { HY.samples++; if (memcmp(d->vsf[155], st->vsf[155], 12)) HY.c155_chg++; if (memcmp(d->vsf[40], st->vsf[40], 16)) HY.c40_chg++; if (memcmp(d->psf[5], st->psf[5], 16)) HY.ps5_chg++; if (memcmp(d->vsf[66], st->vsf[66], 16)) HY.c66_chg++; }
    { uint32_t v; memcpy(&v, st->vsf[155], 4); unsigned i; for (i = 0; i < HY.n155; i++) if (HY.c155_vals[i] == v) break; if (i == HY.n155 && i < 8) HY.c155_vals[HY.n155++] = v; }
    if (d->seen) cn_mask(CN.vs_frame, CN.ps_frame, d, st);
    if (CN.prev_in_pass) {
        cn_draw tmp; memcpy(tmp.vsf, CN.prev_in_pass->vsf, sizeof tmp.vsf); memcpy(tmp.psf, CN.prev_in_pass->psf, sizeof tmp.psf);
        if (CN.prev_ent == (unsigned)(e - CN.e)) cn_mask(CN.vs_draw, CN.ps_draw, &tmp, st); else cn_mask(CN.vs_entry, CN.ps_entry, &tmp, st);
    }
    memcpy(d->vsf, st->vsf, sizeof d->vsf); memcpy(d->psf, st->psf, sizeof d->psf);
    d->vb = st->stream[0].vb; d->off = st->stream[0].offset; d->stride = st->stream[0].stride; d->decl = st->decl; d->vs = st->vs; d->ps = st->ps;
    d->tex0 = st->tex[0]; d->tex1 = st->tex[1]; d->prim = g->prim; d->start = g->start_vertex; d->count = g->prim_count; d->kind = (uint32_t)kind; d->seen++;
    { unsigned i; for (i = 0; i < CN.npairs; i++) if (CN.pairs[i][0] == st->vs && CN.pairs[i][1] == st->ps) break; if (i == CN.npairs && i < 32) { CN.pairs[i][0] = st->vs; CN.pairs[i][1] = st->ps; CN.pairs[i][2] = 0; CN.npairs++; } if (i < 32) CN.pairs[i][2]++; }
    cn_count(CN.decls, &CN.ndecl, 16, st->decl); cn_count(CN.strides, &CN.nstr, 8, st->stream[0].stride | (g->prim << 16));
    CN.prev_in_pass = d; CN.prev_ent = (unsigned)(e - CN.e);
    CN.di++; if (CN.di > e->maxd) e->maxd = CN.di;
}
static void cn_fmt(char *b, size_t n, const uint32_t *m) {   /* register mask as ranges */
    size_t o = 0; b[0] = 0;
    for (unsigned r = 0; r < 256;) { if (!(m[r >> 5] >> (r & 31) & 1)) { r++; continue; } unsigned e = r; while (e + 1 < 256 && (m[(e + 1) >> 5] >> ((e + 1) & 31) & 1)) e++;
        o += (size_t)snprintf(b + o, o < n ? n - o : 0, e > r ? "%u-%u " : "%u ", r, e); r = e + 1; if (o + 12 >= n) break; }
}
const uint8_t *sa2v_d3d9_lbk_shader(uint32_t id, uint32_t *bytes);
static void cn_mid_report(void);
/* the float constant registers a D3D9 shader reads (SM2 / SM3 token stream): source parameters of register type CONST (2); a relative index marks `rel` */
static void cn_shader_regs(uint32_t id, uint32_t *m, int *rel, unsigned *ver) {
    uint32_t n = 0; const uint8_t *b = sa2v_d3d9_lbk_shader(id, &n); memset(m, 0, 32); *rel = 0; *ver = 0;
#if !defined(__arm__)
    { const char *dd = getenv("SA2V_LBK_DUMPSH"); uint32_t nb = 0; const uint8_t *bb = dd ? sa2v_d3d9_lbk_shader(id, &nb) : NULL;   /* host: the shader's bytes for tools/shaders/sm3_to_cg.py */
      if (bb && nb) { char fn[512]; snprintf(fn, sizeof fn, "%s/lbk%u.%s.bin", dd, id, (rd32(bb) & 0xFFFF0000u) == 0xFFFF0000u ? "ps" : "vs"); FILE *f = fopen(fn, "wb"); if (f) { fwrite(bb, 1, nb, f); fclose(f); } } }
#endif
    if (!b || n < 8) return;
    const uint32_t nt = n / 4u; uint32_t i = 1; *ver = rd32(b) & 0xFFFFu;
    const int sm2p = ((*ver >> 8) & 0xFFu) >= 2u;
    while (i < nt) {
        const uint32_t t = rd32(b + 4u * i), op = t & 0xFFFFu; i++;
        if (op == 0xFFFFu) break;
        if (op == 0xFFFEu) { i += (t >> 16) & 0x7FFFu; continue; }                 /* comment */
        uint32_t len = sm2p ? (t >> 24) & 0xFu : 0;
        if (op == 81u) { i += 5; continue; }                                        /* def c#: a literal, not a read */
        if (op == 31u) { i += 2; continue; }                                        /* dcl */
        if (!sm2p) break;
        const int has_dst = !(op == 28u || op == 42u || op == 43u || op == 44u || op == 45u || op == 40u || op == 41u || op == 38u || op == 39u || op == 27u || op == 29u || op == 37u || op == 0u);
        for (uint32_t k = 0; k < len && i < nt; k++) {
            const uint32_t p = rd32(b + 4u * i); i++;
            const uint32_t rt = ((p >> 28) & 7u) | ((p >> 8) & 0x18u), rn = p & 0x7FFu;
            const int relp = (p >> 13) & 1;
            if (relp && ((*ver >> 8) & 0xFFu) >= 3u) { i++; if (k + 1 < len) k++; }   /* SM3: the relative-address token follows */
            if (k == 0 && has_dst) continue;
            if (rt == 2u) { if (rn < 256u) m[rn >> 5] |= 1u << (rn & 31); if (relp) *rel = 1; }
        }
    }
}
static void cn_report(const uint8_t *g) {
    unsigned ident = 0, rot = 0, trans = 0, nd = 0, big = 0;
    for (unsigned i = 0; i < CN.ne; i++) { const cn_ent *e = &CN.e[i]; const int r = e->rot[0] || e->rot[1] || e->rot[2], t = e->pos[0] != 0 || e->pos[1] != 0 || e->pos[2] != 0;
        if (!r && !t) ident++; if (r) rot++; if (t) trans++; nd += e->maxd; if (e->maxd > CN_DR) big++; }
    LOG("LBKC passes opaque %u delayed %u other %u | entries seen %u: identity %u, translated %u, rotated %u | draws tapped %llu (vb %llu indexed %llu up %llu iup %llu), outside an entry %llu, over %u a entry %llu | draw slots %u, entries over the slot cap %u",
        CN.passes[1], CN.passes[2], CN.passes[0] + CN.passes[3], CN.ne, ident, trans, rot, (unsigned long long)CN.draws, (unsigned long long)CN.kinds[0], (unsigned long long)CN.kinds[1],
        (unsigned long long)CN.kinds[2], (unsigned long long)CN.kinds[3], (unsigned long long)CN.taps_outside, CN_DR, (unsigned long long)CN.over, nd, big);
    char a[300], b[300];
    cn_fmt(a, sizeof a, CN.vs_frame); cn_fmt(b, sizeof b, CN.ps_frame); LOG("LBKC registers changing between frames (same entry, same draw): VS %s| PS %s", a, b);
    cn_fmt(a, sizeof a, CN.vs_entry); cn_fmt(b, sizeof b, CN.ps_entry); LOG("LBKC registers differing between entries in a pass: VS %s| PS %s", a, b);
    cn_fmt(a, sizeof a, CN.vs_draw); cn_fmt(b, sizeof b, CN.ps_draw); LOG("LBKC registers differing between the draws of one entry: VS %s| PS %s", a, b);
    { char l[600]; size_t o = 0; l[0] = 0; for (unsigned i = 0; i < CN.npairs; i++) o += (size_t)snprintf(l + o, o < sizeof l ? sizeof l - o : 0, "%u/%u x%u ", CN.pairs[i][0], CN.pairs[i][1], CN.pairs[i][2]); LOG("LBKC shader pairs (vs id / ps id x draws): %s", l); }
    { char l[600]; size_t o = 0; l[0] = 0;
      for (unsigned i = 0; i < CN.ndecl; i++) { const uint8_t *el = NULL; const uint32_t n = sa2v_d3d9_lbk_decl(CN.decls[i][0], &el);
        o += (size_t)snprintf(l + o, o < sizeof l ? sizeof l - o : 0, "decl %u x%u [", CN.decls[i][0], CN.decls[i][1]);
        for (uint32_t k = 0; k < n && k < 8; k++) o += (size_t)snprintf(l + o, o < sizeof l ? sizeof l - o : 0, "s%u+%u t%u u%u.%u ", el[8 * k] | el[8 * k + 1] << 8, el[8 * k + 2] | el[8 * k + 3] << 8, el[8 * k + 4], el[8 * k + 6], el[8 * k + 7]);
        o += (size_t)snprintf(l + o, o < sizeof l ? sizeof l - o : 0, "] "); }
      LOG("LBKC declarations (stream+offset type usage.index): %s", l); }
    { char l[300]; size_t o = 0; l[0] = 0; for (unsigned i = 0; i < CN.nstr; i++) o += (size_t)snprintf(l + o, o < sizeof l ? sizeof l - o : 0, "prim %u stride %u x%u ", CN.strides[i][0] >> 16, CN.strides[i][0] & 0xFFFFu, CN.strides[i][1]); LOG("LBKC primitive / stride: %s", l); }
    for (unsigned i = 0; i < CN.npairs; i++) { uint32_t vm[8], pm[8]; int vr, pr; unsigned vv, pv; char a2[300], b2[300];
        cn_shader_regs(CN.pairs[i][0], vm, &vr, &vv); cn_shader_regs(CN.pairs[i][1], pm, &pr, &pv); cn_fmt(a2, sizeof a2, vm); cn_fmt(b2, sizeof b2, pm);
        LOG("LBKC pair %u/%u reads: VS(%x%s) c %s| PS(%x%s) c %s", CN.pairs[i][0], CN.pairs[i][1], vv, vr ? " REL" : "", a2, pv, pr ? " REL" : "", b2); }
    for (unsigned i = 0, shown = 0; i < CN.ne && shown < 5; i++) { const cn_ent *e = &CN.e[i]; if (!e->d || !e->d[0].seen) continue; shown++; const cn_draw *d = &e->d[0];
        LOG("LBKC values col %08x: c40 %.4f %.4f %.4f %.4f | c66 %.4f %.4f %.4f %.4f | c155 %.4f %.4f %.4f %.4f | c20 %.4f %.4f %.4f %.4f | c153 %.4f %.4f %.4f %.4f | ps5 %.4f %.4f %.4f %.4f | c164 %.4f %.4f %.4f %.4f c165 %.4f %.4f %.4f %.4f c166 %.4f %.4f %.4f %.4f | c12 %.4f %.4f %.4f %.4f c13 %.4f %.4f %.4f %.4f c14 %.4f %.4f %.4f %.4f c15 %.4f %.4f %.4f %.4f",
            e->col, d->vsf[40][0], d->vsf[40][1], d->vsf[40][2], d->vsf[40][3], d->vsf[66][0], d->vsf[66][1], d->vsf[66][2], d->vsf[66][3], d->vsf[155][0], d->vsf[155][1], d->vsf[155][2], d->vsf[155][3],
            d->vsf[20][0], d->vsf[20][1], d->vsf[20][2], d->vsf[20][3], d->vsf[153][0], d->vsf[153][1], d->vsf[153][2], d->vsf[153][3], d->psf[5][0], d->psf[5][1], d->psf[5][2], d->psf[5][3],
            d->vsf[164][0], d->vsf[164][1], d->vsf[164][2], d->vsf[164][3], d->vsf[165][0], d->vsf[165][1], d->vsf[165][2], d->vsf[165][3], d->vsf[166][0], d->vsf[166][1], d->vsf[166][2], d->vsf[166][3],
            d->vsf[12][0], d->vsf[12][1], d->vsf[12][2], d->vsf[12][3], d->vsf[13][0], d->vsf[13][1], d->vsf[13][2], d->vsf[13][3], d->vsf[14][0], d->vsf[14][1], d->vsf[14][2], d->vsf[14][3], d->vsf[15][0], d->vsf[15][1], d->vsf[15][2], d->vsf[15][3]); }
    LOG("LBKC hypotheses: E translation vs the object's position max err %.5f (%llu draws) | slot k = W_k E, W_k equal across the entries of a pass: k0 %llu/%llu bad max %.4g, k1 %llu/%llu max %.4g, k2 %llu/%llu max %.4g, k3 %llu/%llu max %.4g, k4 %llu/%llu max %.4g | W_k changed between passes %llu of %llu",
        HY.eerr_max, (unsigned long long)HY.e_cmp, (unsigned long long)HY.h1_bad[0], (unsigned long long)HY.h1_cmp[0], HY.h1_max[0], (unsigned long long)HY.h1_bad[1], (unsigned long long)HY.h1_cmp[1], HY.h1_max[1],
        (unsigned long long)HY.h1_bad[2], (unsigned long long)HY.h1_cmp[2], HY.h1_max[2], (unsigned long long)HY.h1_bad[3], (unsigned long long)HY.h1_cmp[3], HY.h1_max[3], (unsigned long long)HY.h1_bad[4], (unsigned long long)HY.h1_cmp[4], HY.h1_max[4],
        (unsigned long long)HY.wframe_chg, (unsigned long long)HY.wframe_cmp);
    { float f[8]; for (unsigned i = 0; i < 8; i++) memcpy(&f[i], &HY.c155_vals[i], 4);
      LOG("LBKC per (entry, draw) between frames, of %llu samples: c155 changed %llu, c40 %llu, c66 %llu, ps5 %llu | c155.x values seen (%u): %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f | W0 now: %.4f %.4f %.4f %.4f / %.4f %.4f %.4f %.4f / %.4f %.4f %.4f %.4f",
          (unsigned long long)HY.samples, (unsigned long long)HY.c155_chg, (unsigned long long)HY.c40_chg, (unsigned long long)HY.c66_chg, (unsigned long long)HY.ps5_chg, HY.n155, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7],
          HY.Wprev[0].m[0], HY.Wprev[0].m[1], HY.Wprev[0].m[2], HY.Wprev[0].m[3], HY.Wprev[0].m[4], HY.Wprev[0].m[5], HY.Wprev[0].m[6], HY.Wprev[0].m[7], HY.Wprev[0].m[8], HY.Wprev[0].m[9], HY.Wprev[0].m[10], HY.Wprev[0].m[11]); }
    LOG("LBKC H3 world slot W(entry, draw, k) the same in every frame: k0 %llu/%llu bad max %.4g, k1 %llu/%llu max %.4g, k2 %llu/%llu max %.4g, k3 %llu/%llu max %.4g, k4 %llu/%llu max %.4g | PS c164-183 != VS c164-183 in %llu of %llu draws",
        (unsigned long long)H3.bad[0], (unsigned long long)H3.cmp[0], H3.max[0], (unsigned long long)H3.bad[1], (unsigned long long)H3.cmp[1], H3.max[1], (unsigned long long)H3.bad[2], (unsigned long long)H3.cmp[2], H3.max[2],
        (unsigned long long)H3.bad[3], (unsigned long long)H3.cmp[3], H3.max[3], (unsigned long long)H3.bad[4], (unsigned long long)H3.cmp[4], H3.max[4], (unsigned long long)H3.psvs_bad, (unsigned long long)H3.psvs_cmp);
    cn_mid_report();
    /* a few entries in full */
    for (unsigned i = 0, shown = 0; i < CN.ne && shown < 6; i++) { const cn_ent *e = &CN.e[i]; if (!e->d || !e->maxd) continue; shown++;
        uint32_t vbytes = 0, wg = 0; const uint8_t *vb = sa2v_d3d9_lbk_vb_bytes(e->d[0].vb, &vbytes, &wg);
        LOG("LBKC entry col %08x obj %08x model %08x flags %08x pos %.3f %.3f %.3f rot %x %x %x | draws %u | draw0 vb %u (+%u stride %u, store %s %u bytes wgen %u) decl %u vs %u ps %u tex %u/%u prim %u start %u count %u | c0 %.4f %.4f %.4f %.4f c1 %.4f %.4f %.4f %.4f c2 %.4f %.4f %.4f %.4f c3 %.4f %.4f %.4f %.4f",
            e->col, e->obj, e->model, e->flags, e->pos[0], e->pos[1], e->pos[2], e->rot[0], e->rot[1], e->rot[2], e->maxd, e->d[0].vb, e->d[0].off, e->d[0].stride, vb ? "yes" : "NO", vbytes, wg,
            e->d[0].decl, e->d[0].vs, e->d[0].ps, e->d[0].tex0, e->d[0].tex1, e->d[0].prim, e->d[0].start, e->d[0].count,
            e->d[0].vsf[0][0], e->d[0].vsf[0][1], e->d[0].vsf[0][2], e->d[0].vsf[0][3], e->d[0].vsf[1][0], e->d[0].vsf[1][1], e->d[0].vsf[1][2], e->d[0].vsf[1][3],
            e->d[0].vsf[2][0], e->d[0].vsf[2][1], e->d[0].vsf[2][2], e->d[0].vsf[2][3], e->d[0].vsf[3][0], e->d[0].vsf[3][1], e->d[0].vsf[3][2], e->d[0].vsf[3][3]); }
    { const uint32_t mp = rd32(g + 0x01A557FCu); LOG("LBKC matrix stack top at the report (3x4): %.4f %.4f %.4f %.4f | %.4f %.4f %.4f %.4f | %.4f %.4f %.4f %.4f", rdf(g + mp), rdf(g + mp + 4), rdf(g + mp + 8), rdf(g + mp + 12), rdf(g + mp + 16), rdf(g + mp + 20), rdf(g + mp + 24), rdf(g + mp + 28), rdf(g + mp + 32), rdf(g + mp + 36), rdf(g + mp + 40), rdf(g + mp + 44)); }
}
static void cn_pass(void *s, uint8_t *g, int phase, uint32_t list, int32_t n) {
    (void)s; (void)list; (void)n;
    if (phase == 0) { CN.pass = g[0x025EFEE0u] & 3u; CN.passes[CN.pass]++; CN.prev_in_pass = NULL; sa2v_d3d9_lbk_tap = cn_tap;
        { const uint32_t mp = rd32(g + 0x01A557FCu); float t[3][4]; memcpy(t, g + mp, 48); HY.V = m34_from((const float (*)[4])t); HY.vok = 1; }
        for (int k = 0; k < 5; k++) { if (HY.wok[k] && HY.wprev_ok[k]) { HY.wframe_cmp++; if (m34_dist(&HY.W[k], &HY.Wprev[k]) > 1e-3) HY.wframe_chg++; } if (HY.wok[k]) { HY.Wprev[k] = HY.W[k]; HY.wprev_ok[k] = 1; } HY.wok[k] = 0; } }
    else { sa2v_d3d9_lbk_tap = NULL; CN.cur = NULL; if (((CN.passes[1] + CN.passes[2]) & 511u) == 500u) cn_report(g); }
}
static int cn_entry(void *s, uint8_t *g, uint32_t col, int32_t i, int32_t n) {
    (void)s; (void)i; (void)n;
    if (!col) { CN.cur = NULL; return 0; }
    unsigned k; for (k = 0; k < CN.ne; k++) if (CN.e[k].col == col) break;
    if (k == CN.ne) { if (CN.ne >= CN_ENT) { CN.cur = NULL; return 0; } CN.ne++; memset(&CN.e[k], 0, sizeof CN.e[k]); CN.e[k].col = col; }
    cn_ent *e = &CN.e[k]; const uint32_t obj = rd32(g + col + 0x10u);
    e->obj = obj; e->model = rd32(g + obj + 4u); e->flags = rd32(g + col + 0x1Cu); e->seen++;
    for (int a = 0; a < 3; a++) { e->pos[a] = rdf(g + obj + 8u + 4u * (unsigned)a); e->rot[a] = rd32(g + obj + 0x14u + 4u * (unsigned)a); }
    CN.cur = e; CN.di = (CN.pass == 2u) ? CN_DR / 2u : 0u;   /* the delayed pass's draws go to the upper half of the slots */
    return 0;
}

/* what each part of a stock entry changes in the front end: masks of VS / PS registers and of the shader pair / textures / render states / samplers, per walk part
 * (1 = the two light calls 0x495EB0 + 0x496160, 2 = 0x42B5A0 incl. the model draw, 3 = 0x496310) */
void (*sa2v_nlw_mid_hook)(uint8_t *g, uint32_t col, int where);
static struct { sa2v_gfx_state *snap; uint32_t vs[4][8], ps[4][8], other[4]; uint64_t n[4], shader_chg[4], rs_chg[4], tex_chg[4], ss_chg[4]; uint32_t rsm[4][8]; uint64_t tab_cmp, tab_bad; } MD;
static void cn_mid(uint8_t *g, uint32_t col, int where) {
    (void)col;
    const sa2v_gfx_state *st = sa2v_d3d9_lbk_state(); if (!st) return;
    if (!MD.snap) MD.snap = malloc(sizeof *MD.snap);
    if (!MD.snap) return;
    if (where > 0) { MD.n[where]++;
        for (unsigned r = 0; r < 256; r++) { if (memcmp(MD.snap->vsf[r], st->vsf[r], 16)) MD.vs[where][r >> 5] |= 1u << (r & 31); if (memcmp(MD.snap->psf[r], st->psf[r], 16)) MD.ps[where][r >> 5] |= 1u << (r & 31); }
        if (MD.snap->vs != st->vs || MD.snap->ps != st->ps) MD.shader_chg[where]++;
        for (unsigned r = 0; r < 256; r++) if (MD.snap->rs[r] != st->rs[r]) { MD.rsm[where][r >> 5] |= 1u << (r & 31); }
        if (memcmp(MD.snap->rs, st->rs, sizeof st->rs)) MD.rs_chg[where]++;
        if (memcmp(MD.snap->tex, st->tex, sizeof st->tex)) MD.tex_chg[where]++;
        if (memcmp(MD.snap->ss, st->ss, sizeof st->ss)) MD.ss_chg[where]++;
        if (where == 2) {   /* the matrix table 0x1AF1160 + 40h k against VS c160 + 4k after the model draw (the state-10 handler's upload) */
            for (unsigned k = 0; k < 6; k++) { MD.tab_cmp++; float t[16]; memcpy(t, g + 0x01AF1160u + 0x40u * k, 64); float tt[12]; for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) tt[4 * i + j] = t[4 * j + i];
                if (memcmp(tt, st->vsf[160 + 4 * k], 48) && memcmp(t, st->vsf[160 + 4 * k], 48)) MD.tab_bad++; } }
    }
    memcpy(MD.snap, st, sizeof *st);
}
static void cn_mid_report(void) {
    for (int w = 1; w <= 3; w++) { char a[300], b[300], c[200]; cn_fmt(a, sizeof a, MD.vs[w]); cn_fmt(b, sizeof b, MD.ps[w]); cn_fmt(c, sizeof c, MD.rsm[w]);
        LOG("LBKC part %d (%s) x%llu changes: VS c %s| PS c %s| shader pair %llu, textures %llu, samplers %llu, render states %llu (rs %s)", w, w == 1 ? "lights 0x495EB0 + 0x496160" : w == 2 ? "0x42B5A0 + model draw" : "0x496310",
            (unsigned long long)MD.n[w], a, b, (unsigned long long)MD.shader_chg[w], (unsigned long long)MD.tex_chg[w], (unsigned long long)MD.ss_chg[w], (unsigned long long)MD.rs_chg[w], c); }
    LOG("LBKC matrix table 0x1AF1160 + 40h k vs VS c160 + 4k after the model draw: %llu of %llu slots differ (as rows and transposed)", (unsigned long long)MD.tab_bad, (unsigned long long)MD.tab_cmp);
}
/* ================================================================ the bake (land_bake=1, 2 = verify) ================================================================
 * Per LandManager entry (COL record `col`, object [col+10h], GC model [obj+4]) the OPAQUE pass's draws are captured from the stock walk (three samples some
 * passes apart, taken only when no shadow caster reaches the entry), classified and baked:
 *   vertices   positions moved to WORLD space once (E = V^-1 MV of the samples, which must agree), in a pool of host-owned vertex buffers;
 *   constants  every float register the entry's shader pair reads is CAMERA (bit-equal to a row of the matrix chain's outputs for the entry's matrix in every
 *              sample: A = VS c0-3, B = VS c12-15, the two matrix-table blocks transposed), STATIC (equal in every sample), or INHERITED (changes between
 *              samples: set by other code, left alone). Anything else rejects the entry (it stays on the stock path);
 *   state      render states / the samplers the pixel shader declares: static or inherited the same way; textures, declaration, shader pair: static.
 * Per opaque pass: the visible list is the game's own; an entry is drawn from the bake when it is baked, no ACTIVE shadow caster reaches it (the test of
 * 0x495EB0 with a margin: such entries get shadow matrices, textures and another shader pair from the light code: stock), it has no fog flag, it is not the
 * last entry of its side-effect class nor the list's last entry (those run stock: the state later draws inherit, rule R3 of sa2v_rpk.h). The baked entries are
 * drawn first, with the chain's outputs for the camera matrix (the stack top at the walk's start) as the CAMERA registers, then every front-end value that was
 * touched is put back, so the guest's render caches still describe the front end for the stock entries that follow.
 * Delayed (translucent) pass: nl_walk=2's rule (an entry whose model has no translucent mesh set is not walked, except the last of each class).
 * NOT exact by design: the transform is V x (E x v) instead of (V x E) x v, baked entries are drawn before the stock ones, entries the stock path culls inside
 * 0x42B5A0 are drawn (the GPU clips them), the guest words a stock entry writes (0x1AF1160 / 0x1AF14E0, rs+328h, the wrapper caches) keep older values. */
void sa2v_lf_chain_pub(const uint8_t *g, const float *top, int p24, float A[16], float B[16], float M1160[16], float M14E0[16]);
void sa2v_d3d9_lbk_begin(void);
void sa2v_d3d9_lbk_set_shader_id(int ps, uint32_t id);
void sa2v_d3d9_lbk_draw(uint32_t prim, uint32_t start, uint32_t count);
uint32_t sa2v_d3d9_lbk_vb_new(uint32_t bytes);
void sa2v_d3d9_lbk_vb_free(uint32_t id);
void sa2v_d3d9_lbk_vb_put(uint32_t id, uint32_t off, const void *data, uint32_t n);
const uint8_t *sa2v_d3d9_lbk_ib_bytes(uint32_t id, uint32_t *bytes, uint32_t *fmt);
uint32_t sa2v_d3d9_lbk_resgen(void);
uint32_t sa2v_d3d9_lbk_devgen(void);
extern void (*sa2v_d3d9_lbk_destroy_hook)(uint32_t id);
struct sa2v_d3d9 *sa2v_d3d9_lbk_dev(void);
uint32_t sa2v_d3d9_fe_set_rs(struct sa2v_d3d9 *d, uint32_t state, uint32_t value);
uint32_t sa2v_d3d9_fe_set_sampler(struct sa2v_d3d9 *d, uint32_t s, uint32_t type, uint32_t value);
void sa2v_d3d9_fe_set_texture_id(struct sa2v_d3d9 *d, uint32_t stage, uint32_t id);
void sa2v_d3d9_fe_set_stream_id(struct sa2v_d3d9 *d, uint32_t n, uint32_t id, uint32_t offset, uint32_t stride);
void sa2v_d3d9_fe_set_decl_id(struct sa2v_d3d9 *d, uint32_t id);
uint32_t sa2v_d3d9_fe_set_consts_host(struct sa2v_d3d9 *d, int ps, uint32_t start, const void *src, uint32_t count);

#define LB_ENT 4096u           /* entries (open addressing by col | pass/mode bits; 4096 fits dual-mode LandTable) */
#define LB_DR 48u              /* neon25: bumped 16->48 to bake all 26 big City Escape buildings! */
#define LB_MAXD 16384u         /* Wave 42B: bumped 12288->16384 for full-stage idle pre-bake */
#define LB_CREG 96u            /* registers per constant block */
#define LB_CBLK 256u
#define LB_RSB 64u
#define LB_SSB 64u
#define LB_SLOTS 8u            /* 8 slots x 48 draws x 9.5 KB = ~3.6 MB transient */
#define LB_SLOTS_MAX 64u       /* land_bake_slots (CE60 landfix): slots 8.. are allocated on demand, one sample per draw of the entry they hold (docs/CE60_LANDFIX.md) */
int sa2v_lbk_slots = 16; /* capped default (was 64 -> 29 MB C-heap OOM on 32 MB Vita heap!); slots 8.. freed immediately on trim/reset */
void sa2v_lbk_set_slots(int n);
/* the extra slots work only once the level has run 120 ticks (FrameCount 0x174B03C) with the player controllable (ControllerEnabled[0] 0x174AFFF): the loading / fall-in passes keep the stock 8 slots,
 * because constants sampled there (PS c1 holds leftovers until about tick 36, VS c40.z) differ from the ones the level runs with (host verify, docs/CE60_LANDFIX.md). */
/* Wave 48: fix 0x0174B040 (GameMode==5) -> 0x01934BE0 (GameState: 7=LoadFinished/fade-in, 8/9/16=Ingame) so fade-in pre-bake unlocks 32 slots! */
static inline int lb_gs_ok(const uint8_t *g) {
    const int16_t gs = (int16_t)gc_rd16(g + 0x01934BE0u);
    return gs == 7 || gs == 8 || gs == 9 || gs == 16;
}
static inline int lb_in_play(const uint8_t *g) {
    if (!g || rd32(g + 0x0174B03Cu) < 38u) return 0;
    const int16_t gs = (int16_t)gc_rd16(g + 0x01934BE0u);
    /* Wave 71A: include gs==8/9 (death/transition live rendering) in the 450 us cap so dying never unleashes 32 ms/f prebakes! */
    return (g[0x0174AFFFu] == 1u && gs == 16) || gs == 8 || gs == 9;
}
static inline unsigned lb_nslots(const uint8_t *g) {
    if (!g || rd32(g + 0x0174B03Cu) < 38u) return LB_SLOTS;
    const unsigned cap = (sa2v_lbk_slots > (int)LB_SLOTS) ? (unsigned)sa2v_lbk_slots : LB_SLOTS;
    if (!lb_in_play(g) && lb_gs_ok(g)) return cap;
    return (g[0x0174AFFFu] == 1u || lb_gs_ok(g)) ? cap : LB_SLOTS;
}
int sa2v_lbk_bpm = 24; static inline unsigned lb_bakes_pass_max(const uint8_t *g) { (void)g; return (unsigned)sa2v_lbk_bpm; }   /* run.cfg land_bake_pass_max= (Wave 41: default 24 + 4.0 ms/pass budget so street block switches retire quickly) */
static unsigned lb_pass_bakes, lb_pass_taps;
static uint32_t lb_pass_bake_us, lb_pass_tap_us;
static uint64_t lb_tap_t0;
static inline void lb_pass_budget_reset(void) { lb_pass_bakes = 0u; lb_pass_bake_us = 0u; lb_pass_taps = 0u; lb_pass_tap_us = 0u; lb_tap_t0 = 0ull; }
static inline int lb_live_play(const uint8_t *g) { return lb_in_play(g); }
static inline int lb_bake_budget_full(const uint8_t *g) {
    if (!lb_pass_bakes) return 0;
    if (lb_live_play(g)) return (lb_pass_bakes >= 16u || lb_pass_bake_us >= 1800u);
    return (lb_pass_bakes >= lb_bakes_pass_max(g) || lb_pass_bake_us >= 4000u);
}
static inline int lb_tap_budget_full(const uint8_t *g) {
    if (!lb_pass_taps) return 0;
    if (lb_live_play(g)) return (lb_pass_taps >= 24u || lb_pass_tap_us >= 1800u);
    return (lb_pass_taps >= 32u || lb_pass_tap_us >= 4500u);
}
#define LB_GAP 1u              /* passes between two samples of an entry (3 distinct frames: N, N+1, N+2) */
#define LB_POOLS 32u           /* Wave 42B: bumped 24->32 (16 MB max, full uint32_t lb_pgmask) so full-stage pre-bake never hits LBR_POOL */
#define LB_POOL_BYTES (512u * 1024u)
#define LB_NSTG 4u
enum { LBS_NEW = 0, LBS_S1, LBS_S2, LBS_BAKED, LBS_REJ };
enum { LBR_NONE = 0, LBR_DRAWS, LBR_KIND, LBR_GEOM, LBR_PAIR, LBR_CONST, LBR_E, LBR_VB, LBR_POOL, LBR_TABLE, LBR_TEX, LBR_MODEL, LBR_SEQ, LBR_N };
static const char *const lbr_name[LBR_N] = {"-", "draw count", "draw kind", "geometry", "shader pair", "constant", "transform", "vertex data", "pool full", "tables full", "texture", "model", "draw sequence"};
typedef struct { uint32_t vb, ib, off, stride, decl, vs, ps, prim, start, count, base_vertex, start_index, up_off, up_ntri, tex[LB_NSTG]; uint32_t rs[SA2V_GFX_RS]; uint32_t ss[LB_NSTG][SA2V_GFX_SS_TYPES]; float vsf[256][4], psf[256][4];
                 uint32_t vs_chg[8], ps_chg[8], rs_chg[8]; uint16_t ss_chg[LB_NSTG]; uint8_t tex_chg, kind; uint8_t vkind[256], pkind[256]; uint64_t h;
                 uint32_t tex0_param, tex0_tl; uint16_t tex0_idx; uint8_t tex0_dyn_ok, tex0_pad; } lb_samp;   /* h: land_bake_geo content hash of the draw's source range (0 = not taken) */   /* kind: 0 not a camera row, 1 + k = camera row k in every sample */
typedef struct { uint8_t reg, ps, kind, pad; float v[4]; } lb_creg;
typedef struct { uint32_t vs, ps, n; lb_creg r[LB_CREG]; } lb_cblk;
typedef struct { uint32_t v[SA2V_GFX_RS], m[8]; } lb_rsb;
typedef struct { uint32_t v[LB_NSTG][SA2V_GFX_SS_TYPES]; uint16_t m[LB_NSTG]; } lb_ssb;
typedef struct { uint32_t pool_vb, start, prim, count, decl, tex[LB_NSTG], key; uint16_t cb, rsb, ssb; uint8_t texm, pad; uint64_t src_h; } lb_draw;   /* src_h: hash of the source bytes the bake copied (verify / geo re-checks) */
typedef struct { uint32_t col, obj, model, mode; uint8_t state, why, nd, slot, all_opaque, geo, trt, grt, krt; uint16_t d0; uint32_t next_pass, src_vb[2], src_wgen[2]; double E[12]; } lb_ent;
static struct {
    lb_ent e[LB_ENT]; unsigned ne;
    lb_draw *d; unsigned nd;
    lb_cblk *cb; unsigned ncb; lb_rsb *rsb; unsigned nrsb; lb_ssb *ssb; unsigned nssb;
    lb_samp *samp[LB_SLOTS_MAX]; unsigned samp_cap[LB_SLOTS_MAX]; lb_ent *slot_ent[LB_SLOTS_MAX]; float (*slot_cam)[16][4];   /* per slot: the 16 camera rows of the previous sample are not kept: kinds are and-ed */
    uint32_t pool[LB_POOLS], pool_used[LB_POOLS]; unsigned npool;
    uint32_t resgen, level, list_key, devgen; int have_key;
    uint8_t used_ids[8192];   /* bit per front-end id (< 65536) a baked draw names: texture, declaration, shader, pool */
    uint64_t destroy_hits, destroy_slot, empty_samples; char vbad[3][160], vseq[3][260]; unsigned nvbad, nvseq; uint32_t v_rsm[8];
    /* shadows (2026-11-27): per land shader mode (0 / 1 = [0x1AF1960] bit 1) the plain pair and the shadow-receiving pair, learnt from stock draws.
     * The two pairs share the vertex program (VS 14 == 18, 22 == 26 on DL, VERIFIED by sm3_to_cg); the shadow PS multiplies the colour by 0.25 / 1 from the
     * five masks BEFORE the gamma and the fog: a reached baked entry is drawn with the shadow pair, the projectors of the casters 0x495EB0 selects (rows of the
     * caster matrix *(0x19ED374 + 20h k): world space, no entry transform) in VS c164 + 4k and the count in c155.x; the mask textures are bound by 0x495EB0. */
    uint32_t base_pair[2][2], sh_pair[2][2]; int cur_sh; uint64_t sh_drawn, sh_nopair, sh_cmp, sh_bad155; double sh_dev; uint64_t sh_samples; float sh_c155; int sh_n;
    uint64_t bk_nosamp, bk_notex, dr_notex, no_slot, not_lit, v_sel[2][2], mode_skip, mode_retry; uint32_t cur_mode;
    /* per pass */
    uint32_t passno; lb_ent *cur; unsigned cur_di; int cur_bad; float camV[12]; float cam_e[16][4]; int p24; const uint8_t *g;
    uint8_t *mark; const lb_ent **mark_ent; unsigned mark_cap; int32_t last[4];
    sa2v_gfx_state *snap;
    /* counters */
    uint64_t passes[3], ent_baked_drawn, ent_stock, ent_shadow, ent_tail, ent_unbaked, ent_fog, draws_baked, p2_skipped, resets, rej[LBR_N], baked_entries, baked_draws_total, verts, pool_bytes;
    uint64_t rs_sets, ss_sets, tex_sets, c_sets, restores, us_batch, n_batch;
    /* verify */
    uint64_t v_creg_bits, v_draws, v_creg_bad, v_tex_bad, v_rs_bad, v_seq_bad, v_seq_n, v_cam_n; double v_cam_max, v_pos_max; uint32_t v_badreg[8], v_badpreg[8];
    uint64_t rs_why[4]; int rs_pending;
    /* land_bake_geo (ce60-soland): geometry mismatches between samples by field (vb off stride decl prim start count), examples, content-equal accepts,
     * retries, bake-time re-hash failures; geo-accepted entries + their rotating re-check (one a pass: the entry runs stock, its source bytes hashed) */
    uint64_t geo_n, geo_f[7], geo_same, geo_retry, geo_rehash_bad, gchk_n, gchk_draws, gchk_bad, gchk_skip, v_geo_n, v_geo_bad; char geo_ex[3][150]; unsigned ngeo_ex;
    lb_ent *geo_list[256]; unsigned ngeo, geo_rr; lb_ent *gchk; int gchk_badcur;
} LB;
extern int sa2v_land_mt __attribute__((weak));   /* land_mt serves baked entries from its own twin walk, without the geo re-check: no geo accepts while it is on */
int sa2v_lbk_geo;   /* run.cfg land_bake_geo= (host SA2V_LAND_BAKE_GEO), default 0: see lb_tap ("a later sample") and docs/LAND_BAKE.md "land_bake_geo" */
uint64_t sa2v_plat_mono_us(void) __attribute__((weak));
static inline uint64_t lb_now(void) { return sa2v_plat_mono_us ? sa2v_plat_mono_us() : 0; }
#if defined(__arm__)
#  include "offsets_vita.h"
#  define LB_CW VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define LB_CW HOST_FPU_CW
#endif
static inline uint32_t q32l(uint32_t b) { return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b; }
static inline int lb_pc24(const void *s) { uint16_t cw; memcpy(&cw, (const uint8_t *)s + LB_CW, 2); return (cw & 0x300u) == 0; }
/* a register against a camera row: equal within 1e-4 relative (the stock value may come from another arithmetic path: dl_obj's deferred upload, nl_chain) */
static inline int lb_row_eq(const float *a, const float *b) { for (int i = 0; i < 4; i++) { const float d = a[i] - b[i], m = b[i] < 0 ? -b[i] : b[i]; if (!((d < 0 ? -d : d) <= 1e-4f * (1.0f + m))) return 0; } return 1; }

static lb_ent *lb_find(uint32_t col, int add) {
    unsigned h = (((col >> 4) ^ ((col & 1u) ? 0x55555555u : 0u) ^ ((col & 2u) ? 0x33333333u : 0u)) * 2654435761u) % LB_ENT;
    for (unsigned i = 0; i < LB_ENT; i++, h = (h + 1u) % LB_ENT) {
        if (LB.e[h].col == col) return &LB.e[h];
        if (!LB.e[h].col) { if (!add || LB.ne >= LB_ENT - 32u) return NULL; memset(&LB.e[h], 0, sizeof LB.e[h]); LB.e[h].col = col; LB.ne++; return &LB.e[h]; }
    }
    return NULL;
}
static int lb_alloc(void) {
    if (LB.d) return 1;
    LB.d = calloc(LB_MAXD, sizeof *LB.d); LB.cb = calloc(LB_CBLK, sizeof *LB.cb); LB.rsb = calloc(LB_RSB, sizeof *LB.rsb); LB.ssb = calloc(LB_SSB, sizeof *LB.ssb);
    LB.snap = malloc(sizeof *LB.snap); LB.mark = calloc(1024, 1); LB.mark_ent = calloc(1024, sizeof *LB.mark_ent); LB.mark_cap = 1024;
    if (!LB.d || !LB.cb || !LB.rsb || !LB.ssb || !LB.snap || !LB.mark || !LB.mark_ent) { LOG("LBK out of memory: land_bake off"); sa2v_land_bake = 0; return 0; }
    return 1;
}
/* land_merge=2 (CE static batching step B, docs/CE_STATIC_BATCHING_PLAN.md): triangle-list draws are stored in 16 KB pages, one page per
 * look (constants / states / samplers / textures / declaration / stride), so neighbours of one look sit next to each other and land_mt's
 * merge joins them. Page pools are whole pools the normal allocator skips (lb_pgmask); a failed bake only wastes its page bytes. */
#define LB_PAGE 16384u
#define LB_PGT 512u
typedef struct { uint32_t tex[LB_NSTG], decl; uint16_t cb, rsb, ssb; uint8_t texm, st, pk, ok; uint32_t cur, end; } lb_page;
static lb_page lb_pg[LB_PGT]; static uint32_t lb_pgmask, lb_pgused[LB_POOLS]; uint32_t sa2v_lbk_pg_n, sa2v_lbk_pg_fail;
#define lb_pg_n sa2v_lbk_pg_n
#define lb_pg_fail sa2v_lbk_pg_fail
static void lb_page_reset(void) { memset(lb_pg, 0, sizeof lb_pg); lb_pgmask = 0; memset(lb_pgused, 0, sizeof lb_pgused); }
static int lb_page_alloc(const lb_draw *bd, uint32_t st_, uint32_t bytes, unsigned *ppk, uint32_t *pat) {
    if (bytes > LB_PAGE) return 0;
    uint32_t h = 2166136261u; h = (h ^ bd->cb) * 16777619u; h = (h ^ bd->rsb) * 16777619u; h = (h ^ bd->ssb) * 16777619u; h = (h ^ bd->decl) * 16777619u; h = (h ^ st_) * 16777619u; h = (h ^ bd->texm) * 16777619u;
    for (unsigned t = 0; t < LB_NSTG; t++) h = (h ^ bd->tex[t]) * 16777619u;
    lb_page *pg = NULL;
    for (unsigned n = 0, i = h & (LB_PGT - 1u); n < LB_PGT; n++, i = (i + 1u) & (LB_PGT - 1u)) {
        lb_page *q = &lb_pg[i];
        if (!q->ok) { pg = q; pg->ok = 1; pg->cb = bd->cb; pg->rsb = bd->rsb; pg->ssb = bd->ssb; pg->decl = bd->decl; pg->st = (uint8_t)st_; pg->texm = bd->texm; memcpy(pg->tex, bd->tex, sizeof pg->tex); pg->cur = pg->end = 0; break; }
        if (q->cb == bd->cb && q->rsb == bd->rsb && q->ssb == bd->ssb && q->decl == bd->decl && q->st == st_ && q->texm == bd->texm && !memcmp(q->tex, bd->tex, sizeof q->tex)) { pg = q; break; }
    }
    if (!pg) { lb_pg_fail++; return 0; }
    uint32_t at = (pg->cur + st_ - 1u) / st_ * st_;
    if (!pg->end || !LB.pool[pg->pk] || !(lb_pgmask >> pg->pk & 1u) || at + bytes > pg->end) {   /* a new page */
        unsigned k;
        for (k = 0; k < LB_POOLS; k++) if ((lb_pgmask >> k & 1u) && LB.pool[k] && lb_pgused[k] + LB_PAGE <= LB_POOL_BYTES) break;
        if (k == LB_POOLS) {
            for (k = 0; k < LB_POOLS; k++) if (!LB.pool[k]) break;
            if (k == LB_POOLS) { lb_pg_fail++; return 0; }
            LB.pool[k] = sa2v_d3d9_lbk_vb_new(LB_POOL_BYTES); if (!LB.pool[k]) { lb_pg_fail++; return 0; }
            if (LB.npool < k + 1u) LB.npool = k + 1u; LB.pool_bytes += LB_POOL_BYTES; lb_pgmask |= 1u << k; lb_pgused[k] = 0; LB.pool_used[k] = LB_POOL_BYTES;
        }
        pg->pk = (uint8_t)k; pg->cur = lb_pgused[k]; pg->end = lb_pgused[k] + LB_PAGE; lb_pgused[k] += LB_PAGE; lb_pg_n++;
        at = (pg->cur + st_ - 1u) / st_ * st_;
        if (at + bytes > pg->end) { lb_pg_fail++; return 0; }
    }
    pg->cur = at + bytes; *ppk = pg->pk; *pat = at; return 1;
}
extern int sa2v_land_mt __attribute__((weak));
extern int sa2v_d3d9_v2_land_ok(void) __attribute__((weak));
extern int sa2v_d3d9_v2_land(sa2v_v2_land_fn fn, const void *rec, uint32_t bytes) __attribute__((weak));
extern uint32_t sa2v_cdw_st8_addr __attribute__((weak));
extern int64_t sa2v_d3d9_lbk_tex_id(uint32_t com_addr) __attribute__((weak));
static int lb_lt_on, lb_prebake_active;
/* Wave 66B/68A: lock-free per-pass dynamic stage-0 texture table for 0x492970 LandTable entries (MH animated runway/water textures). */
#define LB_MAXDTEX 128u
static struct { uint32_t param_addr, tl; uint16_t idx, pad; } lb_dt[LB_MAXDTEX];
static unsigned lb_ndt;
static uint8_t  lb_dtex_slot[LB_MAXD];   /* 0 = static, 1..LB_MAXDTEX = dynamic stage-0 slot */
static uint32_t lb_dtex_live[LB_MAXDTEX];
static int      lb_dtex_ok;
static inline int64_t lb_resolve_tex0(const uint8_t *g, uint32_t tl, uint32_t idx) {
    if (!g || !&sa2v_d3d9_lbk_tex_id || tl < 0x10000u || tl >= 0x10000000u) return -1;
    const uint32_t arr = rd32(g + tl), cnt = rd32(g + tl + 4u);
    if (idx >= cnt || arr < 0x10000u || arr >= 0x10000000u || arr + 12u * idx + 12u >= 0x10000000u) return -1;
    const uint32_t tex = rd32(g + arr + 12u * idx + 8u);
    if (tex < 0x10000u || tex >= 0x10000000u) return -1;
    const uint32_t tx = rd32(g + tex + 0x0Cu);
    if (tx < 0x10000u || tx >= 0x10000000u) return -1;
    const uint32_t w = rd32(g + tx + 0x20u);
    if (w < 0x10000u || w >= 0x10000000u) return -1;
    return sa2v_d3d9_lbk_tex_id(rd32(g + w + 0x0Cu));
}
static inline void lb_dtex_refresh(const uint8_t *g) {
    lb_dtex_ok = 1;
    for (unsigned i = 0; i < lb_ndt; i++) {
        uint32_t idx = lb_dt[i].idx;
        if (lb_dt[i].param_addr >= 0x10000u && lb_dt[i].param_addr < 0x10000000u)
            idx = rd32(g + lb_dt[i].param_addr) & 0x1FFFu;
        const int64_t tid = lb_resolve_tex0(g, lb_dt[i].tl, idx);
        if (tid <= 0) { lb_dtex_ok = 0; lb_dtex_live[i] = 0u; }
        else lb_dtex_live[i] = (uint32_t)tid;
    }
}
static uint32_t v2_gen;   /* rv2n: bumped by lb_reset (block indices restart) */
static void lb_reset(const uint8_t *g) {
    if (&sa2v_d3d9_v2_land && &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok()) sa2v_d3d9_v2_land(NULL, NULL, 0);
    v2_gen++;
    lb_ndt = 0; lb_dtex_ok = 1; memset(lb_dtex_slot, 0, sizeof lb_dtex_slot);
    memset(LB.e, 0, sizeof LB.e); LB.ne = 0; LB.nd = 0; LB.ncb = 0; LB.nrsb = 0; LB.nssb = 0;
    for (unsigned k = 0; k < LB_SLOTS_MAX; k++) {
        LB.slot_ent[k] = NULL;
        if (LB.samp[k]) { free(LB.samp[k]); LB.samp[k] = NULL; LB.samp_cap[k] = 0; }
    }
    for (unsigned k = 0; k < LB_POOLS; k++) LB.pool_used[k] = 0; lb_page_reset();
    memset(LB.used_ids, 0, sizeof LB.used_ids); LB.ngeo = 0; LB.gchk = NULL;
    LB.resgen = sa2v_d3d9_lbk_resgen(); LB.devgen = sa2v_d3d9_lbk_devgen(); LB.level = rd32(g + 0x01934B70u) & 0xFFFFu; LB.list_key = rd32(g + 0x019459DCu); LB.have_key = 1; LB.resets++;
}
/* Release all GPU VB pools (up to 16 MB CDRAM) + transient C-heap sample slots on stage exit (0x41C150) so menus never run out of CDRAM/LPDDR. */
void sa2v_lbk_release_pools(void) {
    if (!LB.d && !LB.npool) return;
    if (&sa2v_d3d9_v2_land && &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok()) sa2v_d3d9_v2_land(NULL, NULL, 0);
    v2_gen++;
    lb_ndt = 0; lb_dtex_ok = 1; memset(lb_dtex_slot, 0, sizeof lb_dtex_slot);
    memset(LB.e, 0, sizeof LB.e); LB.ne = 0; LB.nd = 0; LB.ncb = 0; LB.nrsb = 0; LB.nssb = 0;
    for (unsigned k = 0; k < LB_SLOTS_MAX; k++) {
        LB.slot_ent[k] = NULL;
        if (LB.samp[k]) { free(LB.samp[k]); LB.samp[k] = NULL; LB.samp_cap[k] = 0; }
    }
    lb_page_reset();
    memset(LB.used_ids, 0, sizeof LB.used_ids); LB.ngeo = 0; LB.gchk = NULL; LB.have_key = 0; LB.rs_pending = 0;
    for (unsigned k = 0; k < LB_POOLS; k++) {
        const uint32_t id = LB.pool[k];
        LB.pool[k] = 0; LB.pool_used[k] = 0;
        if (id) sa2v_d3d9_lbk_vb_free(id);
    }
    LB.npool = 0; LB.pool_bytes = 0;
}
/* shader pair facts: registers read, samplers declared */
enum { LB_NSH = 64 }; static struct { uint32_t id; uint32_t m[8]; uint16_t samp; int rel; uint8_t ln[256]; } lb_sh[LB_NSH]; static unsigned lb_nsh; uint32_t sa2v_lb_sh_miss;   /* LB_NSH (ce60 12-09): was 16; CE has more shaders, so slot 15 was re-parsed on almost every bake / tap */
/* 2026-12-07 (Jast: the City Escape tunnel's shadow gone): the LANES of each constant register the shader reads (bit 0-3 = x y z w, the union of the source
 * swizzles). The universal VS reads only .x of its selectors (c40 = colour from the vertex or the register, c52 = lights on ...); the other lanes hold
 * leftovers that change from frame to frame. Comparing whole registers made such a selector "inherited": the baked draw then ran with the last draw's value. */
static void lb_lanes(uint32_t id, uint8_t *ln) {
    uint32_t n = 0; const uint8_t *b = sa2v_d3d9_lbk_shader(id, &n); memset(ln, 0, 256);
    if (!b || n < 8 || ((rd32(b) >> 8) & 0xFFu) < 2u) { memset(ln, 15, 256); return; }
    const uint32_t nt = n / 4u, sm3 = ((rd32(b) >> 8) & 0xFFu) >= 3u;
    for (uint32_t i = 1; i < nt; ) {
        const uint32_t t = rd32(b + 4u * i), op = t & 0xFFFFu; i++;
        if (op == 0xFFFFu) break;
        if (op == 0xFFFEu) { i += (t >> 16) & 0x7FFFu; continue; }
        const uint32_t end = i + ((t >> 24) & 0xFu);
        if (op == 81u || op == 31u) { i = end; continue; }                          /* def / dcl */
        while (i < end && i < nt) {
            const uint32_t q = rd32(b + 4u * i), rt = ((q >> 28) & 7u) | ((q >> 8) & 0x18u), rn = q & 0x7FFu; i++;
            if (((q >> 13) & 1u) && sm3) i++;                                       /* the relative-address token */
            if (rt == 2u && rn < 256u) for (unsigned k = 0; k < 4u; k++) ln[rn] |= (uint8_t)(1u << ((q >> (16u + 2u * k)) & 3u));   /* (a destination is never a CONST register) */
        }
        i = end;
    }
}
static const uint8_t *lb_shader_ln(uint32_t id) { for (unsigned i = 0; i < lb_nsh; i++) if (lb_sh[i].id == id) return lb_sh[i].ln; static uint8_t all[256]; memset(all, 15, 256); return all; }
static inline uint32_t lb_lane_diff(const uint32_t *a, const uint32_t *c, unsigned l) { return ((l & 1u) ? a[0] ^ c[0] : 0u) | ((l & 2u) ? a[1] ^ c[1] : 0u) | ((l & 4u) ? a[2] ^ c[2] : 0u) | ((l & 8u) ? a[3] ^ c[3] : 0u); }
static uint64_t lb_uvcam;   /* UV-matrix rows that looked like a camera row (LBK line "UVCAM") */
static uint32_t lb_inh_v[8], lb_inh_p[8];   /* registers some baked draw left inherited (LBK line "INHERITED") */
static void lb_shader(uint32_t id, const uint32_t **m, uint16_t *samp) {
    for (unsigned i = 0; i < lb_nsh; i++) if (lb_sh[i].id == id) { *m = lb_sh[i].m; if (samp) *samp = lb_sh[i].samp; return; }
    const unsigned k = lb_nsh < LB_NSH ? lb_nsh++ : LB_NSH - 1u; sa2v_lb_sh_miss++; unsigned ver; lb_sh[k].id = id; cn_shader_regs(id, lb_sh[k].m, &lb_sh[k].rel, &ver); lb_lanes(id, lb_sh[k].ln);

    { uint32_t n = 0; const uint8_t *b = sa2v_d3d9_lbk_shader(id, &n); uint16_t sm = 0;   /* dcl of a sampler register (type 3): dcl token, usage token, destination token */
      for (uint32_t i = 1; b && 4u * i + 12u <= n; ) { const uint32_t t = rd32(b + 4u * i), op = t & 0xFFFFu; if (op == 0xFFFFu) break; if (op == 0xFFFEu) { i += 1u + ((t >> 16) & 0x7FFFu); continue; }
          const uint32_t len = (t >> 24) & 0xFu; if (op == 31u && len == 2u) { const uint32_t p = rd32(b + 4u * i + 8u); const uint32_t rt = ((p >> 28) & 7u) | ((p >> 8) & 0x18u); if (rt == 10u && (p & 0x7FFu) < 16u) sm |= (uint16_t)(1u << (p & 0x7FFu)); }   /* D3DSPR_SAMPLER = 10 (bug until bake3: 3 = t#, so no stage was ever baked: Vita m147 flat magenta land) */
          i += 1u + len; }
      lb_sh[k].samp = sm; }
    *m = lb_sh[k].m; if (samp) *samp = lb_sh[k].samp;
}
/* the 16 camera rows of a matrix-stack top: A rows 0-3, B rows 0-3, the two matrix-table blocks transposed (as cdw_424480 uploads them) */
static void lb_cam_rows(const uint8_t *g, const float *top, int p24, float out[16][4]) {
    float A[16], B[16], M1[16], M2[16]; sa2v_lf_chain_pub(g, top, p24, A, B, M1, M2);
    memcpy(out[0], A, 64); memcpy(out[4], B, 64);
    for (int k = 0; k < 4; k++) for (int j = 0; j < 4; j++) { out[8 + k][j] = M1[4 * j + k]; out[12 + k][j] = M2[4 * j + k]; }
}
static int lb_shadowed_at(const uint8_t *g, uint32_t flags, uint32_t center_addr, uint32_t radius_addr) {
    if (flags & 0x8000u) return 0;
    const int32_t n = (int16_t)gc_rd16(g + 0x01A5A3ECu);
    if (n <= 0) return 0;
    const float cx = rdf(g + center_addr), cy = rdf(g + center_addr + 4u), cz = rdf(g + center_addr + 8u), R = rdf(g + radius_addr);
    for (int32_t i = 0; i < n && i < 256; i++) { const uint8_t *c = g + 0x019ED3F8u + 0x20u * (uint32_t)i;
        if (!c[0]) continue;
        const float dx = rdf(c + 4) - cx, dy = rdf(c + 8) - cy, dz = rdf(c + 12) - cz, s = rdf(c + 16) + R + 1.0f;
        if (!(dx * dx + dy * dy + dz * dz > s * s)) return 1; }   /* (a NaN counts as reached) */
    return 0;
}
static int lb_shadowed(const uint8_t *g, uint32_t col) {   /* 0x495EB0's selection test, with a margin (an entry with flag 8000h runs no light code: never shadowed) */
    return lb_shadowed_at(g, GM32(g, col + 0x1Cu), col, col + 0x0Cu);
}
static void lb_reject(lb_ent *e, int why) { if (e->state == LBS_REJ) return; e->state = LBS_REJ; e->why = (uint8_t)why; LB.rej[why]++; for (unsigned k = 0; k < LB_SLOTS_MAX; k++) if (LB.slot_ent[k] == e) LB.slot_ent[k] = NULL; }
static int lb_m34_inv_f(const float *top, m34 *o) { m34 a; for (int i = 0; i < 12; i++) a.m[i] = (double)top[i]; return m34_inv(&a, o); }

/* Wave 45: transient scratch + UP capture buffer + triangle unpacker to unlock LBR_KIND (kind 1/2/3 draws) */
#define LB_UP_CAP (512u * 1024u)
static uint8_t *lb_scratch, *lb_up_buf;
static size_t lb_scratch_cap, lb_up_cap;
static uint32_t lb_up_used;
static inline void lb_tap_clear(void) { sa2v_d3d9_lbk_tap = NULL; sa2v_d3d9_lbk_tap_up = NULL; }
static uint8_t *lb_scratch_get(size_t need) {
    if (need <= lb_scratch_cap) return lb_scratch;
    uint8_t *p = realloc(lb_scratch, need);
    if (!p) return NULL;
    lb_scratch = p; lb_scratch_cap = need; return p;
}
static int lb_up_append(const void *src, uint32_t bytes, uint32_t *off_out) {
    if ((uint64_t)lb_up_used + bytes > LB_UP_CAP) return 0;
    if ((size_t)lb_up_used + bytes > lb_up_cap) {
        size_t nc = lb_up_cap ? lb_up_cap * 2u : 65536u;
        while (nc < (size_t)lb_up_used + bytes) nc *= 2u;
        if (nc > LB_UP_CAP) nc = LB_UP_CAP;
        uint8_t *p = realloc(lb_up_buf, nc);
        if (!p) return 0;
        lb_up_buf = p; lb_up_cap = nc;
    }
    *off_out = lb_up_used;
    memcpy(lb_up_buf + lb_up_used, src, bytes);
    lb_up_used += bytes;
    return 1;
}
static uint64_t lb_bytes_hash(const uint8_t *p, size_t n) {
    uint64_t h = 0x9E3779B97F4A7C15ull ^ (uint64_t)n; size_t i = 0;
    for (; i + 8u <= n; i += 8u) { uint64_t w; memcpy(&w, p + i, 8); h ^= w; h *= 0xFF51AFD7ED558CCDull; h ^= h >> 32; }
    for (; i < n; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
    h ^= h >> 29; h *= 0xC4CEB9FE1A85EC53ull; h ^= h >> 32;
    return h | 1u;
}
static int lb_unpack_tris(int indexed, const uint8_t *vb, uint32_t vbytes, uint32_t off, uint32_t stride,
                          const uint8_t *ib, uint32_t ibytes, uint32_t ifmt,
                          uint32_t prim, uint32_t start, uint32_t count, uint32_t base_v, uint32_t start_i,
                          uint32_t *out_tri, uint8_t **out_ptr) {
    if ((prim != 4u && prim != 5u && prim != 6u) || !count || stride < 12u || stride > 64u || !vb) return 0;
    const uint32_t nsrc = (prim == 4u) ? (3u * count) : (count + 2u);
    if (indexed) {
        if (!ib || (ifmt != 101u && ifmt != 102u)) return 0;
        const uint32_t isz = (ifmt == 102u) ? 4u : 2u;
        if ((uint64_t)(start_i + nsrc) * isz > ibytes) return 0;
    } else {
        if ((uint64_t)off + (uint64_t)(start + nsrc) * stride > vbytes) return 0;
    }
    const uint64_t max_b = (uint64_t)count * 3u * stride;
    if (max_b > LB_POOL_BYTES) return 0;
    uint8_t *dst = lb_scratch_get((size_t)max_b);
    if (!dst) return 0;
    uint32_t ov = 0u;
    for (uint32_t t = 0u; t < count; t++) {
        uint32_t km[3], vi[3];
        if (prim == 4u) { km[0] = 3u * t; km[1] = 3u * t + 1u; km[2] = 3u * t + 2u; }
        else if (prim == 5u) { if (t & 1u) { km[0] = t + 1u; km[1] = t; km[2] = t + 2u; } else { km[0] = t; km[1] = t + 1u; km[2] = t + 2u; } }
        else { km[0] = 0u; km[1] = t + 1u; km[2] = t + 2u; }
        if (indexed) {
            for (int v = 0; v < 3; v++) {
                const uint32_t ip = start_i + km[v];
                uint32_t idx;
                if (ifmt == 102u) memcpy(&idx, ib + (size_t)ip * 4u, 4);
                else { uint16_t w16; memcpy(&w16, ib + (size_t)ip * 2u, 2); idx = w16; }
                const int64_t svi = (int64_t)(int32_t)base_v + (int64_t)idx;
                if (svi < 0) return 0;
                vi[v] = (uint32_t)svi;
            }
            if (vi[0] == vi[1] || vi[1] == vi[2] || vi[0] == vi[2]) continue;
        } else {
            vi[0] = start + km[0]; vi[1] = start + km[1]; vi[2] = start + km[2];
        }
        for (int v = 0; v < 3; v++) {
            if ((uint64_t)off + ((uint64_t)vi[v] + 1u) * stride > vbytes) return 0;
            memcpy(dst + (size_t)(ov++) * stride, vb + off + (size_t)vi[v] * stride, stride);
        }
    }
    *out_tri = ov / 3u; *out_ptr = dst;
    return 1;
}
static uint64_t lb_src_hash_idx(uint32_t vbid, uint32_t ibid, uint32_t off, uint32_t stride,
                                uint32_t prim, uint32_t count, uint32_t base_v, uint32_t start_i) {
    uint32_t vbytes = 0, wg = 0, ibytes = 0, ifmt = 0;
    const uint8_t *vb = sa2v_d3d9_lbk_vb_bytes(vbid, &vbytes, &wg);
    const uint8_t *ib = sa2v_d3d9_lbk_ib_bytes(ibid, &ibytes, &ifmt);
    uint32_t ot = 0u; uint8_t *dst = NULL;
    if (!lb_unpack_tris(1, vb, vbytes, off, stride, ib, ibytes, ifmt, prim, 0u, count, base_v, start_i, &ot, &dst)) return 0u;
    return ot ? lb_bytes_hash(dst, (size_t)ot * 3u * stride) : 1u;
}

/* a front-end object is being destroyed: a baked draw that names it would draw from a freed / reused id -> reset at the next pass (the pools stay);
 * an entry being sampled whose source buffer / texture it is starts again */
static void lb_destroy(uint32_t id) {
    if (id < 65536u && (LB.used_ids[id >> 3] >> (id & 7u) & 1u)) { LB.destroy_hits++; LB.rs_pending = 1;
        for (unsigned k = 0; k < LB_POOLS; k++) if (LB.pool[k] == id) { LB.pool[k] = 0; LB.pool_used[k] = 0; lb_pgmask &= ~(1u << k); lb_pgused[k] = 0; } }
    for (unsigned k = 0; k < LB_SLOTS_MAX; k++) { lb_ent *e = LB.slot_ent[k]; if (!e || !LB.samp[k]) continue;
        for (unsigned i = 0; i < e->nd && i < LB_DR && i < LB.samp_cap[k]; i++) { const lb_samp *sp = &LB.samp[k][i]; int hit = (sp->kind <= 1u && sp->vb == id) || (sp->kind == 1u && sp->ib == id) || sp->decl == id || sp->vs == id || sp->ps == id;
            for (unsigned t = 0; t < LB_NSTG; t++) hit |= sp->tex[t] == id;
            if (hit) { LB.destroy_slot++; e->state = LBS_NEW; LB.slot_ent[k] = NULL; if (LB.cur == e) { LB.cur = NULL; lb_tap_clear(); } break; } } }
}
/* ---- capture: the tap while a sampled entry's stock walk runs ---- */
/* slots 8.. (land_bake_slots): the sample array grows with the entry's draw count (8, 16, 32, 48) and is dropped again when a big entry leaves the slot */
static int lb_samp_ensure(unsigned slot, unsigned n) {
    const unsigned cap = LB.samp_cap[slot]; if (cap >= n) return 1;
    unsigned nc = cap ? cap * 2u : 8u; if (nc < n) nc = n; if (nc > LB_DR) nc = LB_DR;
    lb_samp *p = realloc(LB.samp[slot], (size_t)nc * sizeof *p); if (!p) return 0;
    memset(p + cap, 0, (size_t)(nc - cap) * sizeof *p); LB.samp[slot] = p; LB.samp_cap[slot] = nc; return 1;
}
uint32_t sa2v_lbk_nosamp;   /* lb_sample_end: sample array missing for a sampled entry (guard, 2026-12-19) */
static void lb_samp_trim(unsigned slot) { if (LB.samp[slot]) { free(LB.samp[slot]); LB.samp[slot] = NULL; LB.samp_cap[slot] = 0; } }
static inline int lb_modei(uint32_t mode) { return (mode & 2u) ? 1 : 0; }
/* land_bake_geo: 64-bit hash of the bytes draw (prim, start, count) fetches from stream 0 (vb, off, stride); 0 = not readable. A hash, so the bake re-reads
 * and re-hashes the bytes it actually copies (lb_bake) and verify compares hashes of every stock draw of a baked entry (land_bake=2). */
static uint64_t lb_src_hash(uint32_t vbid, uint32_t off, uint32_t stride, uint32_t prim, uint32_t start, uint32_t count) {
    if (!vbid || prim < 4u || prim > 5u || !count || !stride) return 0;
    const uint32_t nv = prim == 4u ? 3u * count : count + 2u; uint32_t vbytes = 0, wg = 0;
    const uint8_t *vb = sa2v_d3d9_lbk_vb_bytes(vbid, &vbytes, &wg);
    if (!vb || (uint64_t)off + (uint64_t)(start + nv) * stride > vbytes) return 0;
    const uint8_t *p = vb + off + (size_t)start * stride; const size_t n = (size_t)nv * stride;
    uint64_t h = 0x9E3779B97F4A7C15ull ^ (uint64_t)n; size_t i = 0;
    for (; i + 8u <= n; i += 8u) { uint64_t w; memcpy(&w, p + i, 8); h ^= w; h *= 0xFF51AFD7ED558CCDull; h ^= h >> 32; }
    for (; i < n; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
    h ^= h >> 29; h *= 0xC4CEB9FE1A85EC53ull; h ^= h >> 32;
    return h | 1u;
}
#if defined(__arm__)
#define LB_FIX_TEX 0   /* bit 1 is host-only: NOT exact (MH verify textures 498 -> 4533: those entries' textures are animated, they change after the bake) */
#else
#define LB_FIX_TEX 1
#endif
static int lb_fixmut;   /* host mutant SA2V_LBK_FIXMUT=1: bake a texture that changed between the samples (the first sample's); verify must count texture bad */
int sa2v_lbk_fix;   /* run.cfg land_bake_fix= (host SA2V_LAND_BAKE_FIX), default 0. bit 0: a later sample taken in another land shader mode ([0x1AF1960] bit 1) restarts
                     * the entry's sampling in the current mode (stock: "shader pair" reject for good; MH: 8 entries sampled across the level-start mode switch) */
static uint64_t lb_fix_remode, lb_fix_retex, lb_fix_regeo, lb_fix_regeo_ok;   /* bit 2 (value 4, ce60-lbslots): a later sample whose draw moved (vb / offset / start / count /
                     * ...: "geometry") restarts the entry's sampling from scratch LB_REGEO_GAP pass(es) later (up to LB_REGEO_N times) instead of a reject for good. Exact by
                     * construction: the restarted entry is sampled and checked exactly as a new one. Vita MH: geometry rejects 19 (slots 8) -> 35 (slots 32). */
#define LB_REGEO_N 3u
#define LB_REGEO_GAP 1u    /* Vita ef12 MH (land_bake_geo=1 retries, next pass): 33 mismatches -> 33 retries -> 0 geometry rejects, so the next pass is enough */   /* bit 1: a sampled texture that differed between the samples restarts the sampling (up to 3 times) instead of a
                     * "texture" reject (MH: the first sample of an entry coming into view can carry another stage-0 texture, then it is steady) */
static inline int lb_eq(const void *a_, const void *b_, size_t n);
static void lb_tap_core(int kind, const sa2v_gfx_state *st_in, const sa2v_gfx_draw *g,
                        const void *up_v, uint32_t up_vb, const void *up_ix, uint32_t up_ib) {
    lb_ent *e = LB.cur; if (!e || LB.cur_bad) return;
    if ((sa2v_lbk_fix & 1) && e->state != LBS_NEW && LB.cur_mode != e->mode) { lb_fix_remode++; LB.cur_bad = 0xFE; return; }
    /* Wave 45 Layer 1: 0x41BE30 first-touch emits DrawPrimitiveUP (kind=2) before creating its cached kind=0 VB; retry once so next sample sees kind=0! */
    if (e->state == LBS_NEW && kind == 2 && LB.g && LB.g[0x0093BEB3u] != 0u && !e->krt) {
        e->krt = 1u; LB.cur_bad = 0xFE; return;
    }
    const sa2v_gfx_state *st = st_in; static sa2v_gfx_state *mapped;
    const int sh_nsel = LB.cur_sh ? (int16_t)gc_rd16(LB.g + 0x01A5A3F0u) : 0;
    if (LB.cur_sh && sh_nsel > 0) {   /* a shadow-reached sample with >=1 caster selected: check projector model, then classify as plain pair */
        const int mi = lb_modei(LB.cur_mode);
        if (!LB.sh_pair[mi][0] && LB.base_pair[mi][0] && (st_in->vs != LB.base_pair[mi][0] || st_in->ps != LB.base_pair[mi][1])) {
            LB.sh_pair[mi][0] = st_in->vs; LB.sh_pair[mi][1] = st_in->ps;
        }
        if (!LB.base_pair[mi][0] || st_in->vs != LB.sh_pair[mi][0] || st_in->ps != LB.sh_pair[mi][1]) { LB.cur_bad = 0xFE; return; }   /* (retry later) */
        { m34 Vi, MV = m34_from(st_in->vsf), E; const int n = sh_nsel;
          float c155; memcpy(&c155, st_in->vsf[155], 4); LB.sh_cmp++; if (c155 != (float)(n + 1)) { LB.sh_bad155++; LB.sh_c155 = c155; LB.sh_n = n; }
          if (lb_m34_inv_f(LB.camV, &Vi)) { E = m34_mul(&Vi, &MV);
            for (int k = 0; k < n && k < 5; k++) { const uint32_t cm = GM32(LB.g, 0x019ED374u + 0x20u * (uint32_t)k); if (!cm) continue; float c[12]; memcpy(c, LB.g + cm, 48); m34 W = m34_from((const float (*)[4])c), S = m34_mul(&W, &E);
              for (int r = 0; r < 3; r++) for (int j = 0; j < 4; j++) { const float lv = st_in->vsf[164 + 4 * k + r][j]; double d = S.m[4 * r + j] - (double)lv; d = d < 0 ? -d : d; d /= 1.0 + (lv < 0 ? -lv : lv); if (d > LB.sh_dev) LB.sh_dev = d; } } } }
        if (!mapped) mapped = malloc(sizeof *mapped); if (!mapped) { LB.cur_bad = 0xFE; return; }
        memcpy(mapped, st_in, sizeof *mapped); mapped->vs = LB.base_pair[mi][0]; mapped->ps = LB.base_pair[mi][1]; st = mapped;
    } else { const int mi = lb_modei(LB.cur_mode); if (!LB.base_pair[mi][0]) { LB.base_pair[mi][0] = st_in->vs; LB.base_pair[mi][1] = st_in->ps; } }
    const uint32_t stride = (kind >= 2) ? g->stride : st->stream[0].stride;
    const int prim_ok = (g->prim >= 4u && g->prim <= 6u);
    if (kind < 0 || kind > 3 || !prim_ok || !g->prim_count || stride < 12u || stride > 64u) { LB.cur_bad = LBR_KIND; return; }
    if (kind >= 2 && (!up_v || !up_vb || (kind == 3 && (!up_ix || !up_ib || (g->index_format != 101u && g->index_format != 102u))))) { LB.cur_bad = LBR_KIND; return; }
    if (LB.cur_di >= LB_DR) { LB.cur_bad = LBR_DRAWS; return; }
    if (LB.cur_di >= LB.samp_cap[e->slot] && !lb_samp_ensure(e->slot, LB.cur_di + 1u)) { LB.cur_bad = 0xFE; return; }   /* (no memory for the sample: again later) */
    lb_samp *sp = &LB.samp[e->slot][LB.cur_di]; const unsigned di = LB.cur_di++;
    const uint32_t *vm, *pm; uint16_t smp = 0; lb_shader(st->vs, &vm, NULL); lb_shader(st->ps, &pm, &smp);
    float cam[16][4]; { static float c_mv[12], c_cam[16][4]; static const lb_ent *c_e; static uint32_t c_pass; static int c_p24; float mv[12]; memcpy(mv, st->vsf[0], 48); if (c_e == e && c_pass == LB.passno && c_p24 == LB.p24 && lb_eq(c_mv, mv, 48)) memcpy(cam, c_cam, sizeof cam); else { lb_cam_rows(LB.g, mv, LB.p24, cam); memcpy(c_mv, mv, 48); memcpy(c_cam, cam, sizeof cam); c_e = e; c_pass = LB.passno; c_p24 = LB.p24; } }   /* (ce60 12-09) camera rows of the entry's earlier draw with the same matrix, same pass */
    uint32_t up_ntri = 0u; uint8_t *up_ptr = NULL; uint64_t up_h = 0u;
    if (kind >= 2) {
        if (!lb_unpack_tris(kind == 3, (const uint8_t *)up_v, up_vb, 0u, stride,
                            (const uint8_t *)up_ix, up_ib, g->index_format,
                            g->prim, 0u, g->prim_count, 0u, 0u, &up_ntri, &up_ptr)) { LB.cur_bad = LBR_VB; return; }
        up_h = up_ntri ? lb_bytes_hash(up_ptr, (size_t)up_ntri * 3u * stride) : 1u;
    }
    if (e->state == LBS_NEW) {
        (void)di;
        sp->kind = (uint8_t)kind;
        sp->vb = (kind <= 1) ? st->stream[0].vb : 0u;
        sp->ib = (kind == 1) ? st->indices : 0u;
        sp->off = (kind <= 1) ? st->stream[0].offset : 0u;
        sp->stride = stride; sp->decl = st->decl; sp->vs = st->vs; sp->ps = st->ps;
        sp->prim = g->prim;
        sp->start = (kind == 0) ? g->start_vertex : 0u;
        sp->count = g->prim_count;
        sp->base_vertex = (kind == 1) ? g->base_vertex : 0u;
        sp->start_index = (kind == 1) ? g->start_index : 0u;
        sp->up_off = 0u; sp->up_ntri = up_ntri;
        if (kind >= 2) sp->h = up_h;
        else if (kind == 1) sp->h = sa2v_lbk_geo ? lb_src_hash_idx(sp->vb, sp->ib, sp->off, sp->stride, sp->prim, sp->count, sp->base_vertex, sp->start_index) : 0u;
        else sp->h = sa2v_lbk_geo ? lb_src_hash(sp->vb, sp->off, sp->stride, sp->prim, sp->start, sp->count) : 0u;
#if !defined(__arm__)
        { static int fk = -1; if (fk < 0) fk = getenv("SA2V_LBK_GEOFAKE") ? atoi(getenv("SA2V_LBK_GEOFAKE")) : 0;   /* host test: the first sample records a moved place (off ^ 1<<28): */
          if (fk && sp->h && kind == 0 && (e->col >> 4) % (unsigned)fk == 0u) sp->off ^= 0x10000000u;
          static int f1 = -1; if (f1 < 0) f1 = getenv("SA2V_LBK_GEOFAKE1") ? atoi(getenv("SA2V_LBK_GEOFAKE1")) : 0;   /* ce60-lbslots: the same, first sampling attempt only */
          if (f1 && !e->grt && kind == 0 && sp->prim >= 4u && (e->col >> 4) % (unsigned)f1 == 0u) sp->off ^= 0x10000000u; }
#endif
        for (uint32_t sm = smp & ((1u << LB_NSTG) - 1u); sm; ) { const unsigned t = (unsigned)__builtin_ctz(sm); sm &= sm - 1u; sp->tex[t] = st->tex[t]; memcpy(sp->ss[t], st->ss[t], sizeof sp->ss[t]); sp->ss_chg[t] = 0; }
        sp->tex0_dyn_ok = 0; sp->tex0_param = 0; sp->tex0_tl = 0; sp->tex0_idx = 0;
        if ((lb_lt_on || lb_prebake_active) && (smp & 1u) && LB.g && st->tex[0]) {
            const uint32_t ctx = rd32(LB.g + 0x02670544u);
            const uint32_t tl = (ctx >= 0x10000u && ctx < 0x10000000u) ? rd32(LB.g + ctx + 0x20u) : 0u;
            /* Wave 70C: prefer stage-0 st8 param address over 0x01934708 (which stage-1 st8 can overwrite). */
            uint32_t pa = (&sa2v_cdw_st8_addr) ? sa2v_cdw_st8_addr : 0u;
            if (pa < 0x10000u || pa >= 0x10000000u) pa = 0u;
            const uint32_t idx = pa ? (rd32(LB.g + pa) & 0x1FFFu) : (rd32(LB.g + 0x01934708u) & 0x1FFFu);
            if (lb_resolve_tex0(LB.g, tl, idx) == (int64_t)st->tex[0]) {
                sp->tex0_tl = tl; sp->tex0_idx = (uint16_t)idx; sp->tex0_param = pa; sp->tex0_dyn_ok = 1u;
            }
        }
        memcpy(sp->rs, st->rs, sizeof sp->rs);
        for (unsigned w = 0; w < 8u; w++) {
            uint32_t m = vm[w] | (w == 5u ? 7u : 0u);
            while (m) { const unsigned b = (unsigned)__builtin_ctz(m); m &= m - 1u; const unsigned r = (w << 5) | b; memcpy(sp->vsf[r], st->vsf[r], 16); }
            uint32_t mp = w < 7u ? pm[w] : 0u;
            while (mp) { const unsigned b = (unsigned)__builtin_ctz(mp); mp &= mp - 1u; const unsigned r = (w << 5) | b; memcpy(sp->psf[r], st->psf[r], 16); }
        }
        memset(sp->vs_chg, 0, sizeof sp->vs_chg); memset(sp->ps_chg, 0, sizeof sp->ps_chg); memset(sp->rs_chg, 0, sizeof sp->rs_chg); sp->tex_chg = 0;
        memset(sp->vkind, 0, sizeof sp->vkind); memset(sp->pkind, 0, sizeof sp->pkind);
        /* the matrix registers by their place (A = VS c0-3 / PS c100-103, B = VS c12-15), the matrix-table blocks at any slot of c160.. (rows 8-15) */
        for (unsigned r = 0; r < 4u; r++) if (lb_row_eq(st->vsf[r], cam[r])) sp->vkind[r] = (uint8_t)(1u + r);
        for (unsigned r = 12u; r < 16u; r++) if (lb_row_eq(st->vsf[r], cam[4u + r - 12u])) sp->vkind[r] = (uint8_t)(5u + r - 12u);
        for (unsigned r = 100u; r < 104u; r++) if (lb_row_eq(st->psf[r], cam[r - 100u])) sp->pkind[r] = (uint8_t)(1u + r - 100u);
        for (unsigned r = 160u; r < 184u; r++) if ((vm[r >> 5] | pm[r >> 5]) >> (r & 31) & 1u) for (unsigned k = 8u; k < 16u; k++) if ((k & 3u) == ((r - 160u) & 3u)) {   /* (ce60 12-09: only registers a shader reads; kinds of others are never used) */
            if (!sp->vkind[r] && lb_row_eq(st->vsf[r], cam[k])) sp->vkind[r] = (uint8_t)(1u + k);
            if (!sp->pkind[r] && lb_row_eq(st->psf[r], cam[k])) sp->pkind[r] = (uint8_t)(1u + k);
        }
        return;
    }
    /* a later sample: the same draw sequence; and-ing the kinds, or-ing the changes */
    if (sp->kind != (uint8_t)kind) {
        if ((sa2v_lbk_fix & 4) && e->grt < LB_REGEO_N) { e->grt++; lb_fix_regeo++; LB.cur_bad = 0xFD; return; }
        LB.cur_bad = LBR_GEOM; return;
    }
    if (kind >= 2) {
        if (sp->stride != stride || sp->decl != st->decl || sp->prim != g->prim || sp->count != g->prim_count || sp->up_ntri != up_ntri || sp->h != up_h) {
            if ((sa2v_lbk_fix & 4) && e->grt < LB_REGEO_N) { e->grt++; lb_fix_regeo++; LB.cur_bad = 0xFD; return; }
            LB.cur_bad = LBR_GEOM; return;
        }
        if (up_ntri > 0u) {
            uint32_t uo = 0u;
            if (!lb_up_append(up_ptr, up_ntri * 3u * stride, &uo)) { LB.cur_bad = LBR_POOL; return; }
            sp->up_off = uo;
        }
    } else if (kind == 1) {
        if (sp->stride != stride || sp->decl != st->decl || sp->prim != g->prim || sp->count != g->prim_count) {
            if ((sa2v_lbk_fix & 4) && e->grt < LB_REGEO_N) { e->grt++; lb_fix_regeo++; LB.cur_bad = 0xFD; return; }
            LB.cur_bad = LBR_GEOM; return;
        }
        if (sp->vb != st->stream[0].vb || sp->ib != st->indices || sp->off != st->stream[0].offset ||
            sp->base_vertex != g->base_vertex || sp->start_index != g->start_index) {
            if (sa2v_lbk_geo && !(&sa2v_land_mt && sa2v_land_mt) && sp->h &&
                lb_src_hash_idx(st->stream[0].vb, st->indices, st->stream[0].offset, stride, g->prim, g->prim_count, g->base_vertex, g->start_index) == sp->h) {
                LB.geo_same++; e->geo |= 1u;
                sp->vb = st->stream[0].vb; sp->ib = st->indices; sp->off = st->stream[0].offset;
                sp->base_vertex = g->base_vertex; sp->start_index = g->start_index;
            } else if ((sa2v_lbk_fix & 4) && e->grt < LB_REGEO_N) { e->grt++; lb_fix_regeo++; LB.cur_bad = 0xFD; return; }
            else { LB.cur_bad = LBR_GEOM; return; }
        }
    } else { const unsigned gd = (sp->vb != st->stream[0].vb ? 1u : 0u) | (sp->off != st->stream[0].offset ? 2u : 0u) | (sp->stride != st->stream[0].stride ? 4u : 0u) | (sp->decl != st->decl ? 8u : 0u)
                        | (sp->prim != g->prim ? 16u : 0u) | (sp->start != g->start_vertex ? 32u : 0u) | (sp->count != g->prim_count ? 64u : 0u);
      if (gd) {   /* diag (every build): which fields moved, first three examples (LBK line "GEOM") */
        LB.geo_n++; for (unsigned k = 0; k < 7u; k++) if (gd >> k & 1u) LB.geo_f[k]++;
        if (LB.ngeo_ex < 3u) snprintf(LB.geo_ex[LB.ngeo_ex++], sizeof LB.geo_ex[0], "pass %u col %08x d%u s%d: vb %u>%u off %u>%u start %u>%u count %u>%u prim %u>%u decl %u>%u", LB.passno, e->col, LB.cur_di - 1u, (int)e->state,
                                      sp->vb, st->stream[0].vb, sp->off, st->stream[0].offset, sp->start, g->start_vertex, sp->count, g->prim_count, sp->prim, g->prim, sp->decl, st->decl);
        if (sa2v_lbk_geo && !(&sa2v_land_mt && sa2v_land_mt) && !(gd & (4u | 8u | 16u | 64u)) && sp->h && lb_src_hash(st->stream[0].vb, st->stream[0].offset, st->stream[0].stride, g->prim, g->start_vertex, g->prim_count) == sp->h) {
            LB.geo_same++; e->geo |= 1u; sp->vb = st->stream[0].vb; sp->off = st->stream[0].offset; sp->start = g->start_vertex;
        } else if (sa2v_lbk_geo && (e->geo >> 1) < 3u) { e->geo = (uint8_t)(e->geo + 2u); LB.geo_retry++; LB.cur_bad = 0xFE; return; }
        else if ((sa2v_lbk_fix & 4) && e->grt < LB_REGEO_N) { e->grt++; lb_fix_regeo++; LB.cur_bad = 0xFD; return; }   /* land_bake_fix bit 2: restart (exact) */
        else { LB.cur_bad = LBR_GEOM;
#if !defined(__arm__)
        if (getenv("SA2V_LBK_TRACE")) { char l[400]; snprintf(l, sizeof l, "LBKG pass %u col %08x draw %u: vb %u->%u off %u->%u stride %u->%u decl %u->%u prim %u->%u start %u->%u count %u->%u", LB.passno, e->col, LB.cur_di - 1u, sp->vb, st->stream[0].vb, sp->off, st->stream[0].offset, sp->stride, st->stream[0].stride, sp->decl, st->decl, sp->prim, g->prim, sp->start, g->start_vertex, sp->count, g->prim_count); lbk_out(l); }
#endif
        return; } } }
    if (sp->vs != st->vs || sp->ps != st->ps) { LB.cur_bad = LBR_PAIR;
#if !defined(__arm__)
        if (getenv("SA2V_LBK_TRACE")) { char l[300]; snprintf(l, sizeof l, "LBKS pass %u tick %u col %08x draw %u state %d mode %u/%u sh %d: vs %u->%u ps %u->%u tex0 %u->%u", LB.passno, rd32(LB.g + 0x0174B03Cu), e->col, LB.cur_di - 1u, (int)e->state, e->mode, LB.cur_mode, LB.cur_sh, sp->vs, st->vs, sp->ps, st->ps, sp->tex[0], st->tex[0]); lbk_out(l); }
#endif
        return; }
#if !defined(__arm__)
    if (getenv("SA2V_LBK_TRACE")) for (unsigned t = 0; t < LB_NSTG; t++) if (sp->tex[t] != st->tex[t]) { char l[200]; snprintf(l, sizeof l, "LBKX pass %u col %08x draw %u stage %u tex %u -> %u (state %d)", LB.passno, e->col, LB.cur_di - 1u, t, sp->tex[t], st->tex[t], (int)e->state); lbk_out(l); }
#endif
    for (uint32_t sm = smp & ((1u << LB_NSTG) - 1u); sm; ) {
        const unsigned t = (unsigned)__builtin_ctz(sm); sm &= sm - 1u;
        if (sp->tex[t] != st->tex[t]) sp->tex_chg |= (uint8_t)(1u << t);
        for (unsigned k = 1; k < SA2V_GFX_SS_TYPES; k++) if (sp->ss[t][k] != st->ss[t][k]) sp->ss_chg[t] |= (uint16_t)(1u << k);
    }
    if (sp->tex0_dyn_ok && LB.g) {
        const uint32_t ctx = rd32(LB.g + 0x02670544u);
        const uint32_t tl = (ctx >= 0x10000u && ctx < 0x10000000u) ? rd32(LB.g + ctx + 0x20u) : 0u;
        uint32_t pa = (&sa2v_cdw_st8_addr) ? sa2v_cdw_st8_addr : 0u;
        if (pa < 0x10000u || pa >= 0x10000000u) pa = 0u;
        const uint32_t idx = pa ? (rd32(LB.g + pa) & 0x1FFFu) : (rd32(LB.g + 0x01934708u) & 0x1FFFu);
        if (tl != sp->tex0_tl || pa != sp->tex0_param || (!pa && idx != sp->tex0_idx) ||
            lb_resolve_tex0(LB.g, tl, idx) != (int64_t)st->tex[0]) sp->tex0_dyn_ok = 0u;
    }
    if (!lb_eq(sp->rs, st->rs, sizeof sp->rs)) for (unsigned r = 0; r < SA2V_GFX_RS; r++) if (sp->rs[r] != st->rs[r]) sp->rs_chg[r >> 5] |= 1u << (r & 31);   /* (ce60 12-09: whole-block check first) */
    const uint8_t *vln = lb_shader_ln(st->vs), *pln = lb_shader_ln(st->ps);
    for (unsigned w = 0; w < 8u; w++) {
        uint32_t m = vm[w] | (w == 5u ? 7u : 0u);
        while (m) {
            const unsigned b = (unsigned)__builtin_ctz(m); m &= m - 1u; const unsigned r = (w << 5) | b;
            if (sp->vkind[r] && !lb_row_eq(st->vsf[r], cam[sp->vkind[r] - 1u])) sp->vkind[r] = 0;
            if (!(sp->vs_chg[w] & (1u << b))) {
                const uint32_t *a = (const uint32_t *)(const void *)sp->vsf[r], *c = (const uint32_t *)(const void *)st->vsf[r];
                const uint32_t d = lb_lane_diff(a, c, r == 155u ? 1u : vln[r] ? vln[r] : 15u);
                if (d) sp->vs_chg[w] |= 1u << b;
            }
        }
        uint32_t mp = w < 7u ? pm[w] : 0u;
        while (mp) {
            const unsigned b = (unsigned)__builtin_ctz(mp); mp &= mp - 1u; const unsigned r = (w << 5) | b;
            if (sp->pkind[r] && !lb_row_eq(st->psf[r], cam[sp->pkind[r] - 1u])) sp->pkind[r] = 0;
            if (!(sp->ps_chg[w] & (1u << b))) {
                const uint32_t *a = (const uint32_t *)(const void *)sp->psf[r], *c = (const uint32_t *)(const void *)st->psf[r];
                if (lb_lane_diff(a, c, pln[r] ? pln[r] : 15u)) sp->ps_chg[w] |= 1u << b;
            }
        }
    }
}
typedef uint32_t __attribute__((may_alias)) lb_u32a; static inline int lb_eq(const void *a_, const void *b_, size_t n) { const lb_u32a *a = a_, *b = b_; uint32_t acc = 0;   /* may_alias: lb_ssb has uint16_t members (12-09: without it -O2 compared a stale sb -> "tables full") */ for (size_t k = 0; k < n / 4u; k++) acc |= a[k] ^ b[k]; return acc == 0u; }   /* (ce60 12-09) whole aligned uint32 structs: 1 = equal (no early exit; most compares are equal) */ static unsigned lb_intern_rs(const lb_rsb *b) { for (unsigned i = 0; i < LB.nrsb; i++) if (lb_eq(&LB.rsb[i], b, sizeof *b)) return i; if (LB.nrsb >= LB_RSB) return 0xFFFFu; LB.rsb[LB.nrsb] = *b; return LB.nrsb++; }
static unsigned lb_intern_ss(const lb_ssb *b) { for (unsigned i = 0; i < LB.nssb; i++) if (lb_eq(&LB.ssb[i], b, sizeof *b)) return i; if (LB.nssb >= LB_SSB) return 0xFFFFu; LB.ssb[LB.nssb] = *b; return LB.nssb++; }
static unsigned lb_intern_cb(const lb_cblk *b) {
    for (unsigned i = 0; i < LB.ncb; i++) if (LB.cb[i].vs == b->vs && LB.cb[i].ps == b->ps && LB.cb[i].n == b->n && !memcmp(LB.cb[i].r, b->r, b->n * sizeof b->r[0])) return i;
    if (LB.ncb >= LB_CBLK) return 0xFFFFu; LB.cb[LB.ncb] = *b; return LB.ncb++;
}
/* the third sample is in: classify and bake; 0 = baked, else the reject reason */
static int lb_bake(lb_ent *e, unsigned nd) {
    if (LB.nd + nd > LB_MAXD) return LBR_TABLE;
    const unsigned d0 = LB.nd; uint32_t used0[LB_POOLS]; memcpy(used0, LB.pool_used, sizeof used0); uint8_t sp_skip[LB_DR];
    unsigned dyn_need = 0u;
    uint8_t dyn_draw[LB_DR]; memset(dyn_draw, 0, sizeof dyn_draw);
    for (unsigned i = 0; i < nd; i++) {
        lb_samp *sp = &LB.samp[e->slot][i]; lb_draw *bd = &LB.d[d0 + i]; memset(bd, 0, sizeof *bd); 
        const uint32_t *vm, *pm; uint16_t smp = 0; lb_shader(sp->vs, &vm, NULL); lb_shader(sp->ps, &pm, &smp);
        /* 2026-12-07 (Jast: the Big Foot sky's texture turns with the camera): plain UVs (texgen selector c140.x >= 2) go through c160-162 = the UV matrix, never a
         * camera block. While a level loads the camera has no yaw, so a camera row can be exactly (1 0 0 0) = the UV matrix's row: the bake then took that row
         * for a camera row and the texture followed the camera. Only the texgen modes that read the position / normal (c140.x < 2) may have camera rows there. */
        if ((vm[4] >> 12 & 1u) && sp->vsf[140][0] >= 2.0f) for (unsigned q = 160u; q < 163u; q++) { if (sp->vkind[q]) lb_uvcam++; sp->vkind[q] = 0; sp->pkind[q] = 0; }
        /* constants */
        const uint8_t *vln_ = lb_shader_ln(sp->vs); static lb_cblk cb; cb.vs = sp->vs; cb.ps = sp->ps; cb.n = 0; memset(cb.r, 0, sizeof cb.r);
        /* the matrix registers must be recognised (a stale matrix is not a rounding matter): VS c0-2, c12-15 when read; and the matrix slots in use (c155.x of
         * them from c160, 4 registers each) must be the chain's blocks or constant: anything else (a light / shadow matrix in the entry's space) keeps the entry stock */
        { int bad = 0; for (unsigned r = 0; r < 3; r++) if ((vm[0] >> r & 1u) && sp->vkind[r] != 1u + r) bad = 1;
          for (unsigned r = 12; r < 16; r++) if ((vm[0] >> r & 1u) && sp->vkind[r] != 5u + r - 12u) bad = 1;
          /* c155 (shadow count) and c163-183 (the five shadow projectors) only feed the mask coordinates the shadow PS reads: not baked (set per draw for reached
           * entries); c160-162 = the UV matrix (o8) */
          for (unsigned r = 160; r < 184 && !bad; r++) { const int used = r < 163u, chg = (int)((sp->vs_chg[r >> 5] >> (r & 31)) & 1u); if (used && chg && !sp->vkind[r]) bad = 1; sp_skip[r - 160u] = (uint8_t)!used; }
          if (bad) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_CONST; } }
        for (int ps = 0; ps < 2; ps++) for (unsigned w_ = 0; w_ < 8u; w_++) for (uint32_t bits_ = (ps ? pm : vm)[w_]; bits_; ) {   /* (ce60 12-09: set bits only, same order) */
            const unsigned r = (w_ << 5) | (unsigned)__builtin_ctz(bits_); bits_ &= bits_ - 1u;
            if (!ps && r - 160u < 24u && sp_skip[r - 160u]) continue;      /* a shadow projector: per draw */
            if (!ps && r == 155u) continue;
            if (ps && (r == 50u || r == 51u)) { lb_inh_p[r >> 5] |= 1u << (r & 31); continue; }   /* stage fog (underwater/above-water): always inherited */
            const uint8_t kind = ps ? sp->pkind[r] : sp->vkind[r]; const int chg = (int)(((ps ? sp->ps_chg : sp->vs_chg)[r >> 5] >> (r & 31)) & 1u);
            if (!kind && chg) { (ps ? lb_inh_p : lb_inh_v)[r >> 5] |= 1u << (r & 31); continue; }   /* inherited */
            if (cb.n >= LB_CREG) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_TABLE; }
            lb_creg *c = &cb.r[cb.n++]; c->reg = (uint8_t)r; c->ps = (uint8_t)ps; c->kind = kind; memcpy(c->v, ps ? sp->psf[r] : sp->vsf[r], 16); if (kind) memset(c->v, 0, 16);
            if (!ps && !kind) { const unsigned l = vln_[r] ? vln_[r] : 15u; for (unsigned j = 0; j < 4u; j++) if (!(l >> j & 1u)) c->v[j] = 0; }   /* a lane the VS never reads (the shadow pair has the same VS): one value, so equal blocks stay one block */
        }
 const unsigned cbi = lb_intern_cb(&cb);
        /* render states, samplers, textures: reject if critical cull/depth/blend RS changed between samples (matches sa2v_objworld.c Wave 39 guard) */
        { const uint32_t crit_rs = (1u << 14) | (1u << 15) | (1u << 19) | (1u << 20) | (1u << 22) | (1u << 23) | (1u << 27);
          if (sp->rs_chg[0] & crit_rs) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_CONST; } }
        static lb_rsb rb; for (unsigned w = 0; w < SA2V_GFX_RS / 32u; w++) { const uint32_t keep = ~sp->rs_chg[w] & (w == (154u >> 5) ? ~(1u << (154u & 31)) : ~0u); rb.m[w] = keep; for (unsigned j = 0; j < 32u; j++) rb.v[32u * w + j] = (keep >> j & 1u) ? sp->rs[32u * w + j] : 0u; }   /* (ce60 12-09: = memset + per-register loop) */
        static lb_ssb sb; memset(&sb, 0, sizeof sb); for (unsigned t = 0; t < LB_NSTG; t++) if (smp >> t & 1u) for (unsigned k = 1; k < SA2V_GFX_SS_TYPES; k++) if (!(sp->ss_chg[t] >> k & 1u)) { sb.v[t][k] = sp->ss[t][k]; sb.m[t] |= (uint16_t)(1u << k); }
 const unsigned rbi = lb_intern_rs(&rb), sbi = lb_intern_ss(&sb);
        if (cbi == 0xFFFFu || rbi == 0xFFFFu || sbi == 0xFFFFu) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_TABLE; }
        for (unsigned t = 0; t < LB_NSTG; t++) if (smp >> t & 1u) {
            if ((sp->tex_chg >> t & 1u) && !lb_fixmut) {
                if (t == 0u && sp->tex_chg == 1u && sp->tex0_dyn_ok && (lb_lt_on || lb_prebake_active)) {
                    int dup = 0;
                    for (unsigned q = 0u; q < lb_ndt; q++) {
                        if (lb_dt[q].param_addr == sp->tex0_param && lb_dt[q].tl == sp->tex0_tl && lb_dt[q].idx == sp->tex0_idx) { dup = 1; break; }
                    }
                    if (dup || lb_ndt + dyn_need < LB_MAXDTEX) {
                        dyn_draw[i] = 1u;
                        if (!dup) dyn_need++;
                    } else { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_TEX; }
                } else { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_TEX; }
            }
            bd->tex[t] = sp->tex[t]; bd->texm |= (uint8_t)(1u << t);
        }
        if (!smp) LB.bk_nosamp++; else if (!(bd->texm & 1u) || !bd->tex[0]) LB.bk_notex++;
        bd->cb = (uint16_t)cbi; bd->rsb = (uint16_t)rbi; bd->ssb = (uint16_t)sbi; bd->decl = sp->decl; bd->prim = sp->prim; bd->count = sp->count;
        /* vertices: position (usage 0, float3) and optional normal (usage 3, float3) to world space */
        const uint8_t *el = NULL; const uint32_t ne = sa2v_d3d9_lbk_decl(sp->decl, &el); uint32_t poff = 0xFFFFu, noff = 0xFFFFu;
#if !defined(__arm__)
        { static int vbt = -1, nvbt; if (vbt < 0) vbt = getenv("SA2V_LBK_VBTRACE") != NULL;   /* host diag: the declaration of each sampled draw (LBKVB) */
          if (vbt && nvbt < 400) { nvbt++; char t[600]; int o = snprintf(t, sizeof t, "LBKVB col %08x draw %u decl %u stride %u prim %u count %u vb %u:", e->col, i, sp->decl, sp->stride, sp->prim, sp->count, sp->vb);
            for (uint32_t k = 0; k < ne && o < 560; k++) o += snprintf(t + o, sizeof t - (size_t)o, " [s%u o%u t%u u%u i%u]", el[8 * k] | el[8 * k + 1] << 8, el[8 * k + 2] | el[8 * k + 3] << 8, el[8 * k + 4], el[8 * k + 6], el[8 * k + 7]);
            lbk_out(t); } }
#endif
        for (uint32_t k = 0; k < ne; k++) { if ((el[8 * k] | el[8 * k + 1] << 8) != 0u) { if ((el[8 * k] | el[8 * k + 1] << 8) == 0xFFu) break; LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_VB; }
            if (el[8 * k + 6] == 0u && el[8 * k + 7] == 0u) { if (el[8 * k + 4] != 2u) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_VB; } poff = el[8 * k + 2] | (uint32_t)el[8 * k + 3] << 8; }
            if (el[8 * k + 6] == 3u) { if (el[8 * k + 7] != 0u || el[8 * k + 4] != 2u) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_VB; } noff = el[8 * k + 2] | (uint32_t)el[8 * k + 3] << 8; }   /* float3 normal: transformed by E's 3x3 below (unlocks LC/IG land) */
            if (el[8 * k + 6] == 6u || el[8 * k + 6] == 7u) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_VB; } }   /* tangents / binormals: not handled */
        const uint32_t st_ = sp->stride;
        uint32_t out_prim = sp->prim, out_count = sp->count, nv = 0u, wg = 0u;
        uint8_t *scratch = NULL;
        if (poff + 12u > st_ || (noff != 0xFFFFu && noff + 12u > st_)) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_VB; }
        if (sp->kind == 0u) {
            uint32_t vbytes = 0u; const uint8_t *vb = sa2v_d3d9_lbk_vb_bytes(sp->vb, &vbytes, &wg);
            if (sp->prim == 6u) {
                /* Wave 64E: unpack kind==0 TRIANGLEFAN into TRIANGLES so LBR_KIND stops rejecting MH/IG/EE/LC land fans & unlocks land_merge=2! */
                uint32_t ot = 0u;
                if (!lb_unpack_tris(0, vb, vbytes, sp->off, st_, NULL, 0u, 0u, 6u, sp->start, sp->count, 0u, 0u, &ot, &scratch) || !ot) {
                    LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_VB;
                }
                out_prim = 4u; out_count = ot; nv = 3u * ot;
            } else {
                nv = sp->prim == 4u ? 3u * sp->count : sp->count + 2u;
                if (!vb || (uint64_t)sp->off + (uint64_t)(sp->start + nv) * st_ > vbytes || (uint64_t)nv * st_ > LB_POOL_BYTES) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_VB; }
                scratch = lb_scratch_get((size_t)nv * st_);
                if (!scratch) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_POOL; }
                memcpy(scratch, vb + sp->off + (size_t)sp->start * st_, (size_t)nv * st_);
            }
            bd->src_h = sa2v_lbk_geo ? lb_src_hash(sp->vb, sp->off, st_, sp->prim, sp->start, sp->count) : 0u;
            if (sa2v_lbk_geo && sp->h && bd->src_h != sp->h) { LB.geo_rehash_bad++; LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_GEOM; }
        } else if (sp->kind == 1u) {
            uint32_t vbytes = 0u, ibytes = 0u, ifmt = 0u;
            const uint8_t *vb = sa2v_d3d9_lbk_vb_bytes(sp->vb, &vbytes, &wg);
            const uint8_t *ib = sa2v_d3d9_lbk_ib_bytes(sp->ib, &ibytes, &ifmt);
            uint32_t ot = 0u;
            if (!lb_unpack_tris(1, vb, vbytes, sp->off, st_, ib, ibytes, ifmt, sp->prim, 0u, sp->count, sp->base_vertex, sp->start_index, &ot, &scratch) || !ot) {
                LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_VB;
            }
            out_prim = 4u; out_count = ot; nv = 3u * ot;
            bd->src_h = sa2v_lbk_geo ? lb_bytes_hash(scratch, (size_t)nv * st_) : 0u;
            if (sa2v_lbk_geo && sp->h && bd->src_h != sp->h) { LB.geo_rehash_bad++; LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_GEOM; }
        } else {
            out_prim = 4u; out_count = sp->up_ntri; nv = 3u * out_count;
            const size_t need_u = (size_t)nv * st_;
            if (!out_count || !lb_up_buf || (uint64_t)sp->up_off + need_u > lb_up_used || need_u > LB_POOL_BYTES) {
                LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_VB;
            }
            scratch = lb_scratch_get(need_u);
            if (!scratch) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_POOL; }
            memcpy(scratch, lb_up_buf + sp->up_off, need_u);
            bd->src_h = sp->h;
        }
        bd->prim = out_prim; bd->count = out_count;
        const size_t need = (size_t)nv * st_;
        unsigned pk = 0; uint32_t at = 0; extern int sa2v_land_merge; const int paged = !dyn_draw[i] && sa2v_land_merge >= 2 && out_prim == 4u && lb_page_alloc(bd, st_, (uint32_t)need, &pk, &at);
        if (!paged) for (pk = 0; pk < LB_POOLS; pk++) { if (lb_pgmask >> pk & 1u) continue; if (!LB.pool[pk]) { LB.pool[pk] = sa2v_d3d9_lbk_vb_new(LB_POOL_BYTES); if (!LB.pool[pk]) { pk = LB_POOLS; break; } LB.npool = pk + 1u; LB.pool_bytes += LB_POOL_BYTES; }
            at = (LB.pool_used[pk] + st_ - 1u) / st_ * st_; if (at + (uint32_t)need <= LB_POOL_BYTES) break; }
        if (pk >= LB_POOLS) { LB.nd = d0; memcpy(LB.pool_used, used0, sizeof used0); return LBR_POOL; }
        { const float e00 = (float)e->E[0], e01 = (float)e->E[1], e02 = (float)e->E[2], e03 = (float)e->E[3];
          const float e10 = (float)e->E[4], e11 = (float)e->E[5], e12 = (float)e->E[6], e13 = (float)e->E[7];
          const float e20 = (float)e->E[8], e21 = (float)e->E[9], e22 = (float)e->E[10], e23 = (float)e->E[11];
          uint8_t *vp = scratch + poff;
          if (noff == 0xFFFFu) {
              for (uint32_t v = 0; v < nv; v++, vp += st_) {
                  float *fp = (float *)(void *)vp;
                  const float x = fp[0], y = fp[1], z = fp[2];
                  fp[0] = e00 * x + e01 * y + e02 * z + e03;
                  fp[1] = e10 * x + e11 * y + e12 * z + e13;
                  fp[2] = e20 * x + e21 * y + e22 * z + e23;
              }
          } else {
              uint8_t *np = scratch + noff;
              for (uint32_t v = 0; v < nv; v++, vp += st_, np += st_) {
                  float *fp = (float *)(void *)vp;
                  const float x = fp[0], y = fp[1], z = fp[2];
                  fp[0] = e00 * x + e01 * y + e02 * z + e03;
                  fp[1] = e10 * x + e11 * y + e12 * z + e13;
                  fp[2] = e20 * x + e21 * y + e22 * z + e23;
                  float *fn = (float *)(void *)np;
                  const float nx = fn[0], ny = fn[1], nz = fn[2];
                  fn[0] = e00 * nx + e01 * ny + e02 * nz;
                  fn[1] = e10 * nx + e11 * ny + e12 * nz;
                  fn[2] = e20 * nx + e21 * ny + e22 * nz;
              }
          } }
        sa2v_d3d9_lbk_vb_put(LB.pool[pk], at, scratch, (uint32_t)need);
        if (!paged) LB.pool_used[pk] = at + nv * st_; bd->pool_vb = LB.pool[pk]; bd->start = at / st_; bd->pad = (uint8_t)st_;
        if (i < 2) { e->src_vb[i] = (sp->kind <= 1u) ? sp->vb : 0u; e->src_wgen[i] = (sp->kind <= 1u) ? wg : 0u; }
        LB.verts += nv;
    }
    uint8_t ao = 1u;
    for (unsigned i = 0; i < nd; i++) {
        lb_draw *bd = &LB.d[d0 + i]; const lb_cblk *cb = &LB.cb[bd->cb];
        uint8_t ds = 0u;
        if (dyn_draw[i]) {
            const lb_samp *sp = &LB.samp[e->slot][i];
            for (unsigned q = 0u; q < lb_ndt; q++) {
                if (lb_dt[q].param_addr == sp->tex0_param && lb_dt[q].tl == sp->tex0_tl && lb_dt[q].idx == sp->tex0_idx) {
                    ds = (uint8_t)(q + 1u);
                    break;
                }
            }
            if (!ds && lb_ndt < LB_MAXDTEX) {
                lb_dt[lb_ndt].param_addr = sp->tex0_param;
                lb_dt[lb_ndt].tl = sp->tex0_tl;
                lb_dt[lb_ndt].idx = sp->tex0_idx;
                lb_dtex_live[lb_ndt] = sp->tex[0];
                ds = (uint8_t)(++lb_ndt);
            }
        }
        lb_dtex_slot[d0 + i] = ds;
        bd->key = ((uint32_t)(bd->cb & 0xFFu) << 24) | ((uint32_t)(bd->rsb & 0x3Fu) << 18) | ((uint32_t)(bd->ssb & 0x3Fu) << 12) | (ds ? (0xF00u | ds) : (bd->tex[0] & 0xFFFu));
        const lb_rsb *rb = &LB.rsb[bd->rsb];
        if ((rb->m[27u >> 5] >> (27u & 31u) & 1u) && rb->v[27u] != 0u) ao = 0u;
        uint32_t ids[4 + LB_NSTG] = { bd->pool_vb, bd->decl, cb->vs, cb->ps };
        for (unsigned t = 0; t < LB_NSTG; t++) ids[4 + t] = ((bd->texm >> t & 1u) && !(t == 0u && ds)) ? bd->tex[t] : 0u;
        for (unsigned k = 0; k < 4 + LB_NSTG; k++) if (ids[k] && ids[k] < 65536u) LB.used_ids[ids[k] >> 3] |= (uint8_t)(1u << (ids[k] & 7u));
    }
    e->d0 = (uint16_t)d0; e->nd = (uint8_t)nd; e->all_opaque = ao; LB.nd = d0 + nd; e->state = LBS_BAKED; LB.baked_entries++; LB.baked_draws_total += nd; if (e->grt) lb_fix_regeo_ok++;
    if (e->geo & 1u) { if (LB.ngeo < 256u) LB.geo_list[LB.ngeo++] = e; else { e->state = LBS_REJ; e->why = LBR_GEOM; LB.rej[LBR_GEOM]++; LB.baked_entries--; } }   /* geo entries are re-checked in turn (no room: stays stock) */
    return 0;
}
/* lb_prebake_active declared above next to lb_lt_on */
static float lb_pre_camv[LB_SLOTS_MAX][12];
/* a sampled entry's stock walk has ended */
static void lb_sample_end(const uint8_t *g) {
    lb_ent *e = LB.cur; LB.cur = NULL; lb_tap_clear();
    if (lb_tap_t0) { lb_pass_tap_us += (uint32_t)(lb_now() - lb_tap_t0); lb_tap_t0 = 0ull; }
    if (!e) return;
    if (LB.cur_bad == 0xFE) { e->next_pass = LB.passno + 1u; e->state = LBS_NEW; LB.slot_ent[e->slot] = NULL; return; }
    if (LB.cur_bad == 0xFD) { const unsigned sl = e->slot; e->next_pass = LB.passno + LB_REGEO_GAP; e->state = LBS_NEW; LB.slot_ent[sl] = NULL; lb_samp_trim(sl); return; }   /* land_bake_fix 4: geometry moved, sample again later */   /* shadow pair not learnt yet: again later */
    if (LB.cur_bad) { lb_reject(e, LB.cur_bad); return; }
    if (e->state != LBS_NEW && LB.cur_mode != e->mode) { LB.mode_retry++; e->next_pass = LB.passno + 1u; return; }   /* another pass mode: sample again later */
    if (!LB.cur_di) {
        LB.empty_samples++;
        if (!lb_prebake_active && lb_pass_taps > 0u) lb_pass_taps--;
        /* Wave 53: when a live frustum-culled 0x47C2E0 draw returns 0 draws on an entry ALREADY in-flight from LBKPRE_LM (LBS_S1/LBS_S2),
         * do NOT wipe its state back to LBS_NEW or clear its slot — doing so caused an infinite 663-717 pass ping-pong in Pumpkin Hill & Chao Race! */
        if (!lb_prebake_active && e->state != LBS_NEW) { e->next_pass = LB.passno; return; }
        e->next_pass = LB.passno + 1u; e->state = LBS_NEW; LB.slot_ent[e->slot] = NULL; return;
    }
    /* 2026-12-19 crash (fix1219r4, teleport test, core 1797680656): draws were counted but the slot's sample array is gone (NULL + 0x548 read below).
     * Sample the entry again later instead of reading it. */
    if (__builtin_expect(!LB.samp[e->slot], 0)) { extern uint32_t sa2v_lbk_nosamp; if (sa2v_lbk_nosamp++ < 4u) LOG("LBK nosamp guard: slot %u di %u pass %u", (unsigned)e->slot, (unsigned)LB.cur_di, (unsigned)LB.passno); e->next_pass = LB.passno + 1u; e->state = LBS_NEW; LB.slot_ent[e->slot] = NULL; return; }
    /* E = V^-1 MV from the first draw's matrix registers; with no draw the entry bakes as empty */
    if (LB.cur_di) { m34 Vi, MV = m34_from((const float (*)[4])LB.samp[e->slot][0].vsf), E; (void)g;
        { const sa2v_gfx_state *st = sa2v_d3d9_lbk_state(); (void)st; }
        if (!lb_m34_inv_f(LB.camV, &Vi)) { lb_reject(e, LBR_E); return; }
        if (e->state == LBS_NEW) { E = m34_mul(&Vi, &MV); memcpy(e->E, E.m, sizeof e->E); } }
    if (e->state == LBS_NEW) { e->nd = (uint8_t)LB.cur_di; e->mode = LB.cur_mode; e->state = LBS_S1; e->next_pass = LB.passno + LB_GAP; memcpy(lb_pre_camv[e->slot], LB.camV, 48u); return; }
    if (LB.cur_di != e->nd) { lb_reject(e, LBR_SEQ); return; }
    if (e->state == LBS_S1) {
        int cam_moved = 0;
        if (lb_prebake_active) {
            float dmax = 0.0f;
            for (int i = 0; i < 12; i++) {
                const float d = LB.camV[i] - lb_pre_camv[e->slot][i];
                const float ad = d < 0.0f ? -d : d;
                if (ad > dmax) dmax = ad;
            }
            if (dmax > 0.05f) cam_moved = 1;
        }
        if (!cam_moved) { e->state = LBS_S2; e->next_pass = LB.passno + LB_GAP; return; }
    }
    const unsigned nd = e->nd, slot = e->slot; extern uint32_t sa2v_lbq_bus, sa2v_lbq_bn, sa2v_lbq_bv; const uint64_t bt0 = lb_now(); const uint64_t vt0 = LB.verts; const int why = lb_bake(e, nd); const uint32_t dt = (uint32_t)(lb_now() - bt0); sa2v_lbq_bus += dt; sa2v_lbq_bn++; sa2v_lbq_bv += (uint32_t)(LB.verts - vt0); lb_pass_bakes++; lb_pass_bake_us += dt;
    if (why == LBR_TEX && LB_FIX_TEX && (sa2v_lbk_fix & 2) && e->trt < 3u) { e->trt++; lb_fix_retex++; e->state = LBS_NEW; e->next_pass = LB.passno + 1u; LB.slot_ent[slot] = NULL; lb_samp_trim(slot); return; }
    if (why) lb_reject(e, why);
    else { extern void sa2v_lmt_note(uint32_t col) __attribute__((weak)); if (&sa2v_lmt_note) sa2v_lmt_note(e->col & ~3u); }
    LB.slot_ent[slot] = NULL; lb_samp_trim(slot);
}
/* the transform of a later sample against the first one (called from the tap's first draw of that sample via the entry hook's end): done in lb_tap? no: here */
static int lb_e_same(lb_ent *e, const sa2v_gfx_state *st) {
    m34 Vi, MV = m34_from(st->vsf), E, E0; if (!lb_m34_inv_f(LB.camV, &Vi)) return 0; E = m34_mul(&Vi, &MV); memcpy(E0.m, e->E, sizeof E0.m);
    for (int i = 0; i < 12; i++) { const double d = E.m[i] - E0.m[i], lim = (i & 3) == 3 ? 0.05 : 1e-3; if ((d < 0 ? -d : d) > lim) return 0; }
    return 1;
}
static void lb_tap_wrap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g) {
    lb_ent *e = LB.cur;
    if (e && !LB.cur_bad && LB.cur_di == 0 && e->state != LBS_NEW && !lb_e_same(e, st)) LB.cur_bad = LBR_E;
    lb_tap_core(kind, st, g, NULL, 0u, NULL, 0u);
}
static void lb_tap_up_wrap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g,
                           const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    lb_ent *e = LB.cur;
    if (e && !LB.cur_bad && LB.cur_di == 0 && e->state != LBS_NEW && !lb_e_same(e, st)) LB.cur_bad = LBR_E;
    lb_tap_core(kind, st, g, v, vb, ix, ib);
}
static inline void lb_tap_arm(void) {
    lb_up_used = 0u;
    if (&sa2v_cdw_st8_addr) sa2v_cdw_st8_addr = 0u;
    sa2v_d3d9_lbk_tap = lb_tap_wrap;
    sa2v_d3d9_lbk_tap_up = lb_tap_up_wrap;
}
/* Wave 42: 1-draw shadow-pair learner for already-baked entries when sh_pair[mi] is not yet known (eliminates 170+ frames of shadow-nopair stock fallback at stage start) */
static void lb_shlearn_tap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g) {
    (void)kind; (void)g;
    if (!LB.g) return;
    const int sh_nsel = (int16_t)gc_rd16(LB.g + 0x01A5A3F0u);
    const int mi = lb_modei(LB.cur_mode);
    if (sh_nsel > 0 && LB.base_pair[mi][0] && !LB.sh_pair[mi][0] &&
        (st->vs != LB.base_pair[mi][0] || st->ps != LB.base_pair[mi][1])) {
        LB.sh_pair[mi][0] = st->vs; LB.sh_pair[mi][1] = st->ps;
        lb_tap_clear();
    }
}
#if !defined(__arm__)
/* host diagnostics (CE60 landfix): verify mismatches by entry (printed with the LBK line, SA2V_LBK_REPORT) */
static struct { uint32_t col; uint64_t tex, creg, draws; uint8_t state; uint32_t bakedpass; } lbv[1024]; static unsigned lbv_n;
static void lbv_note(uint32_t col, int tex, int creg) { unsigned i; for (i = 0; i < lbv_n; i++) if (lbv[i].col == col) break; if (i == lbv_n) { if (lbv_n >= 1024u) return; lbv[lbv_n++].col = col; } lbv[i].draws++; lbv[i].tex += (uint64_t)tex; lbv[i].creg += (uint64_t)creg; }
void sa2v_lbk_vlines(void (*sink)(const char *)) { char l[300]; unsigned nt = 0, nc = 0; for (unsigned i = 0; i < lbv_n; i++) { nt += lbv[i].tex != 0; nc += lbv[i].creg != 0; }
    snprintf(l, sizeof l, "LBKV entries verified %u, with texture mismatches %u, with constant mismatches %u", lbv_n, nt, nc); sink(l);
    for (unsigned i = 0; i < lbv_n; i++) if (lbv[i].tex || lbv[i].creg) { snprintf(l, sizeof l, "LBKV col %08x draws %llu tex %llu creg %llu", lbv[i].col, (unsigned long long)lbv[i].draws, (unsigned long long)lbv[i].tex, (unsigned long long)lbv[i].creg); sink(l); } }
#else
#define lbv_note(a, b, c) ((void)0)
#endif
/* ---- land_bake_geo re-check: one geo-accepted entry a pass runs stock (not drawn from the bake); every draw's source bytes must hash to what the bake
 * copied, with the same shape, else the entry leaves the bake for good (LBR_GEOM). Bounds a drift to the rotation length (geo entries visible a pass). ---- */
static void lb_gtap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g) {
    lb_ent *e = LB.cur; if (!e) return; (void)kind;
    if (LB.cur_di >= e->nd) { LB.cur_di++; LB.gchk_badcur = 1; return; }
    const lb_draw *bd = &LB.d[e->d0 + LB.cur_di++]; LB.gchk_draws++;
    if (bd->prim != g->prim || bd->count != g->prim_count || bd->pad != st->stream[0].stride || bd->decl != st->decl ||
        lb_src_hash(st->stream[0].vb, st->stream[0].offset, st->stream[0].stride, g->prim, g->start_vertex, g->prim_count) != bd->src_h) LB.gchk_badcur = 1;
#if !defined(__arm__)
    { static int mu = -1; static unsigned nmu; if (mu < 0) mu = getenv("SA2V_LBK_GEOMUT") ? atoi(getenv("SA2V_LBK_GEOMUT")) : 0; if (mu > 0 && ++nmu % (unsigned)mu == 0u) LB.gchk_badcur = 1; }   /* host mutant: must count as drift */
#endif
}
static void lb_gchk_end(void) {
    lb_ent *e = LB.cur; LB.cur = NULL; sa2v_d3d9_lbk_tap = NULL;
    if (!e) return;
    if (!LB.cur_di) { LB.gchk_skip++; return; }   /* culled this pass (0x42B400): nothing drawn, nothing to compare */
    LB.gchk_n++;
    if (LB.gchk_badcur || LB.cur_di != e->nd) { LB.gchk_bad++; e->state = LBS_REJ; e->why = LBR_GEOM; LB.rej[LBR_GEOM]++; for (unsigned k = 0; k < LB.ngeo; k++) if (LB.geo_list[k] == e) { LB.geo_list[k] = LB.geo_list[--LB.ngeo]; break; } }
}
static inline void lb_gchk_pick(void) {   /* once a pass: the next geo entry in turn */
    LB.gchk = NULL; LB.gchk_badcur = 0;
    if (sa2v_lbk_geo && LB.ngeo) { if (LB.geo_rr >= LB.ngeo) LB.geo_rr = 0; LB.gchk = LB.geo_list[LB.geo_rr++]; }
#if !defined(__arm__)
    { static int nc = -1; if (nc < 0) nc = getenv("SA2V_LBK_GEONOCHK") != NULL; if (nc) LB.gchk = NULL; }   /* host proof only: no re-check, so a geo bake must draw exactly what geo 0 draws */
#endif
}
/* ---- verify (land_bake=2): a baked entry's stock draws against its bake ---- */
static void lb_vtap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g) {
    lb_ent *e = LB.cur; if (!e) return; (void)kind;
    if (LB.cur_di >= e->nd) { LB.v_seq_n++; LB.cur_di++; return; }
    const lb_draw *bd = &LB.d[e->d0 + LB.cur_di++]; const lb_cblk *cb = &LB.cb[bd->cb]; LB.v_draws++;
    const int mi_ = lb_modei(e->mode); const int pair_ok = (cb->vs == st->vs && cb->ps == st->ps) || (LB.cur_sh && st->vs == LB.sh_pair[mi_][0] && st->ps == LB.sh_pair[mi_][1] && cb->vs == LB.base_pair[mi_][0] && cb->ps == LB.base_pair[mi_][1]);
    if (!pair_ok || bd->prim != g->prim || bd->count != g->prim_count || bd->decl != st->decl) { LB.v_seq_bad++;
        if (LB.nvseq < 3) snprintf(LB.vseq[LB.nvseq++], sizeof LB.vseq[0], "col %08x fl %08x f2d8 %08x f1960 %08x 25effcc %02x d%u pair %u/%u live %u/%u prim %u/%u count %u/%u decl %u/%u c40 %.3g %.3g %.3g %.3g", e->col, GM32(LB.g, (e->col & ~3u) + 0x1Cu), GM32(LB.g, 0x025F02D8u), GM32(LB.g, 0x01AF1960u), LB.g[0x025EFFCCu], LB.cur_di - 1u, cb->vs, cb->ps, st->vs, st->ps, bd->prim, g->prim, bd->count, g->prim_count, bd->decl, st->decl, st->vsf[40][0], st->vsf[40][1], st->vsf[40][2], st->vsf[40][3]); }
    const uint8_t *vl_ = lb_shader_ln(cb->vs), *pl_ = lb_shader_ln(cb->ps);
    for (unsigned i = 0; i < cb->n; i++) { const lb_creg *c = &cb->r[i]; float lv_[4]; memcpy(lv_, c->ps ? st->psf[c->reg] : st->vsf[c->reg], 16); const float *live = lv_;
        if (!c->kind) { const unsigned l = (c->ps ? pl_ : vl_)[c->reg]; if (l) for (unsigned j = 0; j < 4u; j++) if (!(l >> j & 1u)) lv_[j] = c->v[j]; }   /* only the lanes the shader reads */
        if (!c->kind) { if (memcmp(live, c->v, 16)) LB.v_creg_bits++; if (memcmp(live, c->v, 16) && !lb_row_eq(live, c->v)) { LB.v_creg_bad++; lbv_note(e->col, 0, 1);
#if !defined(__arm__)
            { static int nv; if (getenv("SA2V_LBK_VTRACE") && !(getenv("SA2V_LBK_VTRACE")[0] == '2' && c->ps && c->reg == 1u) && nv++ < 20000) { char l[300]; snprintf(l, sizeof l, "LBKC pass %u col %08x %s c%u baked %.5g %.5g %.5g %.5g live %.5g %.5g %.5g %.5g", LB.passno, e->col, c->ps ? "PS" : "VS", c->reg, c->v[0], c->v[1], c->v[2], c->v[3], live[0], live[1], live[2], live[3]); lbk_out(l); } }
#endif

            if (LB.nvbad < 3) snprintf(LB.vbad[LB.nvbad++], sizeof LB.vbad[0], "%s%s c%u col %08x baked %.4g %.4g %.4g %.4g live %.4g %.4g %.4g %.4g", LB.cur_sh ? "shadowed " : "", c->ps ? "PS" : "VS", c->reg, e->col, c->v[0], c->v[1], c->v[2], c->v[3], live[0], live[1], live[2], live[3]); if (!c->ps) LB.v_badreg[c->reg >> 5] |= 1u << (c->reg & 31); else LB.v_badpreg[c->reg >> 5] |= 1u << (c->reg & 31); } }
        else if (!c->ps && c->kind >= 1 && c->kind <= 3) {   /* A row: (A_world x E) against the stock row */
            const float *aw = LB.cam_e[c->kind - 1u]; double row[4];
            for (int j = 0; j < 3; j++) row[j] = aw[0] * e->E[j] + aw[1] * e->E[4 + j] + aw[2] * e->E[8 + j];
            row[3] = aw[0] * e->E[3] + aw[1] * e->E[7] + aw[2] * e->E[11] + aw[3];
            for (int j = 0; j < 4; j++) { double d = row[j] - (double)live[j]; if (d < 0) d = -d; if (d > LB.v_cam_max) LB.v_cam_max = d; } LB.v_cam_n++; } }
    { const uint8_t ds = lb_dtex_slot[(size_t)(bd - LB.d)];
      int tb = 0; for (unsigned t = 0; t < LB_NSTG; t++) { const uint32_t exp_t = (t == 0u && ds) ? lb_dtex_live[ds - 1u] : bd->tex[t]; if ((bd->texm >> t & 1u) && exp_t != st->tex[t]) { LB.v_tex_bad++; tb++; } } lbv_note(e->col, tb, 0); }
    if (bd->src_h) { LB.v_geo_n++; if (bd->prim != g->prim || bd->count != g->prim_count || bd->pad != st->stream[0].stride ||   /* ce60-soland: the stock draw's source bytes = the bytes the bake copied */
                                       lb_src_hash(st->stream[0].vb, st->stream[0].offset, st->stream[0].stride, g->prim, g->start_vertex, g->prim_count) != bd->src_h) LB.v_geo_bad++; }
    { const lb_rsb *rb = &LB.rsb[bd->rsb]; for (unsigned r = 0; r < SA2V_GFX_RS; r++) if ((rb->m[r >> 5] >> (r & 31) & 1u) && rb->v[r] != st->rs[r]) { LB.v_rs_bad++; LB.v_rsm[r >> 5] |= 1u << (r & 31); } }
}
/* ---- replay ---- */
static inline void lb_set_c(struct sa2v_d3d9 *d, const sa2v_gfx_state *st, sa2v_gfx_state *orig, uint32_t *touched, int ps, unsigned reg, const float *v) {
    const uint32_t *a = (const uint32_t *)(const void *)(ps ? st->psf[reg] : st->vsf[reg]);
    uint32_t b0, b1, b2, b3;
    const uint8_t *pb = (const uint8_t *)v;
    memcpy(&b0, pb, 4); memcpy(&b1, pb + 4, 4); memcpy(&b2, pb + 8, 4); memcpy(&b3, pb + 12, 4);
    if (((a[0] ^ b0) | (a[1] ^ b1) | (a[2] ^ b2) | (a[3] ^ b3)) == 0u) return;
    const uint32_t bit = 1u << (reg & 31);
    if (!(touched[reg >> 5] & bit)) { touched[reg >> 5] |= bit; memcpy(ps ? orig->psf[reg] : orig->vsf[reg], a, 16); }
    sa2v_d3d9_fe_set_consts_host(d, ps, reg, v, 1); LB.c_sets++;
}
static inline void lb_emit_draw(struct sa2v_d3d9 *d, const sa2v_gfx_state *st, sa2v_gfx_state *orig,
                                uint32_t *tv, uint32_t *tp, uint32_t *trs, uint16_t *tss, uint8_t *ttex,
                                unsigned *cur_cb, unsigned *cur_rs, unsigned *cur_ss,
                                const lb_draw *bd, int shd, uint32_t spv, uint32_t spp) {
    const lb_cblk *cb = &LB.cb[bd->cb];
    const uint32_t wv = shd ? spv : cb->vs, wp = shd ? spp : cb->ps;
    if (st->vs != wv) sa2v_d3d9_lbk_set_shader_id(0, wv);
    if (st->ps != wp) sa2v_d3d9_lbk_set_shader_id(1, wp);
    if (bd->cb != *cur_cb) {
        *cur_cb = bd->cb;
        for (unsigned c = 0; c < cb->n; c++) { const lb_creg *r = &cb->r[c]; lb_set_c(d, st, orig, r->ps ? tp : tv, r->ps, r->reg, r->kind ? LB.cam_e[r->kind - 1u] : r->v); }
    }
    if (bd->rsb != *cur_rs) {
        *cur_rs = bd->rsb; const lb_rsb *rb = &LB.rsb[bd->rsb];
        for (unsigned w = 0; w < SA2V_GFX_RS / 32u; w++) {
            uint32_t bits = rb->m[w];
            while (bits) {
                const unsigned b = (unsigned)__builtin_ctz(bits); bits &= bits - 1u;
                const unsigned r = (w << 5) | b;
                if (st->rs[r] != rb->v[r]) {
                    const uint32_t bm = 1u << b;
                    if (!(trs[w] & bm)) { trs[w] |= bm; orig->rs[r] = st->rs[r]; }
                    sa2v_d3d9_fe_set_rs(d, r, rb->v[r]); LB.rs_sets++;
                }
            }
        }
    }
    if (bd->ssb != *cur_ss) {
        *cur_ss = bd->ssb; const lb_ssb *sb = &LB.ssb[bd->ssb];
        for (unsigned t = 0; t < LB_NSTG; t++) {
            uint32_t bits = sb->m[t] & ~1u;
            while (bits) {
                const unsigned q = (unsigned)__builtin_ctz(bits); bits &= bits - 1u;
                if (st->ss[t][q] != sb->v[t][q]) {
                    const uint16_t bm = (uint16_t)(1u << q);
                    if (!(tss[t] & bm)) { tss[t] |= bm; orig->ss[t][q] = st->ss[t][q]; }
                    sa2v_d3d9_fe_set_sampler(d, t, q, sb->v[t][q]); LB.ss_sets++;
                }
            }
        }
    }
    const uint8_t ds_em = lb_dtex_slot[(size_t)(bd - LB.d)];
    for (uint32_t tm = bd->texm; tm; ) {
        const unsigned t = (unsigned)__builtin_ctz(tm); tm &= tm - 1u;
        const uint32_t tid_em = (t == 0u && ds_em) ? lb_dtex_live[ds_em - 1u] : bd->tex[t];
        if (st->tex[t] != tid_em) {
            const uint8_t bm = (uint8_t)(1u << t);
            if (!(*ttex & bm)) { *ttex |= bm; orig->tex[t] = st->tex[t]; }
            sa2v_d3d9_fe_set_texture_id(d, t, tid_em); LB.tex_sets++;
        }
    }
    if (st->decl != bd->decl) sa2v_d3d9_fe_set_decl_id(d, bd->decl);
    if (st->stream[0].vb != bd->pool_vb || st->stream[0].stride != bd->pad || st->stream[0].offset) sa2v_d3d9_fe_set_stream_id(d, 0, bd->pool_vb, 0, bd->pad);
    if (__builtin_expect(!(bd->texm & 1u) || !st->tex[0], 0)) LB.dr_notex++;   /* a baked draw whose stage 0 is not set by the bake / is empty */
    sa2v_d3d9_lbk_draw(bd->prim, bd->start, bd->count); LB.draws_baked++;
}
int sa2v_lbk_noshadow;   /* host env SA2V_LBK_NOSHADOW=1: reached entries stay stock (the 2026-11-27 morning behaviour) */
typedef struct { uint32_t key; uint16_t didx; } lb_ord_t;
static lb_ord_t lb_ord[LB_MAXD], lb_tmp[LB_MAXD];
/* neon26b: O(N) 4-pass 8-bit LSD radix sort (skips constant bytes, zero O(N^2) worst case!). */
static void lb_sort_ord(unsigned nord) {
    if (nord <= 1u) return;
    if (nord <= 24u) {
        for (unsigned i = 1u; i < nord; i++) {
            const lb_ord_t v = lb_ord[i];
            unsigned j = i;
            while (j > 0u && lb_ord[j - 1u].key > v.key) { lb_ord[j] = lb_ord[j - 1u]; j--; }
            lb_ord[j] = v;
        }
        return;
    }
    uint16_t cnt[256];
    lb_ord_t *src = lb_ord, *dst = lb_tmp;
    for (unsigned sh = 0u; sh < 32u; sh += 8u) {
        const unsigned nb = (sh == 24u && LB.ncb <= 64u) ? 64u : 256u;
        memset(cnt, 0, nb * sizeof cnt[0]);
        for (unsigned i = 0u; i < nord; i++) cnt[(src[i].key >> sh) & 0xFFu]++;
        /* skip pass if all items fall in a single bucket (e.g. rsb==0) */
        if (cnt[(src[0].key >> sh) & 0xFFu] == nord) continue;
        unsigned sum = 0u;
        for (unsigned b = 0u; b < nb; b++) { const unsigned c = cnt[b]; cnt[b] = (uint16_t)sum; sum += c; }
        for (unsigned i = 0u; i < nord; i++) {
            const unsigned b = (src[i].key >> sh) & 0xFFu;
            dst[cnt[b]++] = src[i];
        }
        lb_ord_t *t = src; src = dst; dst = t;
    }
    if (src != lb_ord) memcpy(lb_ord, src, nord * sizeof lb_ord[0]);
}
/* rv2n (Renderer V2 direct runs, docs/RENDERER_V2_N.md; run.cfg rv2n=0/1, live-switchable): the sorted opaque baked draws go to the GXM worker as
 * v2 runs (blocks by value once, then ~48 B a draw) instead of front-end setters + one front-end draw each. The worker builds exactly the state
 * lb_emit_draw would have built, on a scratch copy, so the front end's state is never touched (nothing to put back). */
int sa2v_rv2n;
int sa2v_rv2n_min = 128;   /* smallest sorted pass sent as v2 runs: a run resets the worker's pipe cache + tracking, which cost +0.45 ms in Neutral Garden (~50 draws per pass); City Escape passes are ~570 */
int sa2v_d3d9_v2_ok(void);
int sa2v_d3d9_v2_def(uint32_t kind, uint32_t idx, const void *data, uint32_t bytes);
int sa2v_d3d9_v2_batch(const sa2v_v2_hdr *h, const sa2v_v2_item *it);
_Static_assert(sizeof(lb_creg) == sizeof(sa2v_v2_creg) && LB_CREG == SA2V_V2_CREG && sizeof(lb_cblk) == sizeof(sa2v_v2_cblk), "rv2n cb layout");
_Static_assert(sizeof(lb_rsb) == sizeof(sa2v_v2_rsb) && sizeof(lb_ssb) == sizeof(sa2v_v2_ssb) && LB_NSTG == SA2V_V2_NSTG, "rv2n rs/ss layout");
_Static_assert(LB_CBLK <= SA2V_V2_TAB && LB_RSB <= SA2V_V2_TAB && LB_SSB <= SA2V_V2_TAB, "rv2n table sizes");
static struct { unsigned sent_cb, sent_rs, sent_ss; uint32_t gen_seen; uint64_t runs, draws, fallbacks, defs;
                uint32_t sh_vs[64], sh_ps[64]; } V2;
static int lb_v2_sync(void) {   /* send the blocks interned since the last run */
    if (V2.gen_seen != v2_gen) { V2.gen_seen = v2_gen; V2.sent_cb = V2.sent_rs = V2.sent_ss = 0; memset(V2.sh_vs, 0, sizeof V2.sh_vs); memset(V2.sh_ps, 0, sizeof V2.sh_ps); }
    for (; V2.sent_cb < LB.ncb; V2.sent_cb++) { const lb_cblk *b = &LB.cb[V2.sent_cb]; const uint32_t bytes = 12u + b->n * (uint32_t)sizeof b->r[0];
        if (!sa2v_d3d9_v2_def(SA2V_V2_DEF_CB, V2.sent_cb, b, bytes)) return 0; V2.defs++; }
    for (; V2.sent_rs < LB.nrsb; V2.sent_rs++) { if (!sa2v_d3d9_v2_def(SA2V_V2_DEF_RSB, V2.sent_rs, &LB.rsb[V2.sent_rs], sizeof(lb_rsb))) return 0; V2.defs++; }
    for (; V2.sent_ss < LB.nssb; V2.sent_ss++) { if (!sa2v_d3d9_v2_def(SA2V_V2_DEF_SSB, V2.sent_ss, &LB.ssb[V2.sent_ss], sizeof(lb_ssb))) return 0; V2.defs++; }
    return 1;
}
static int lb_v2_sync_sh_cb(unsigned cb_idx, uint32_t spv, uint32_t spp) {
    if (LB.ncb > 64u || cb_idx >= 64u || !spv || !spp) return 0;
    if (V2.sh_vs[cb_idx] == spv && V2.sh_ps[cb_idx] == spp) return 1;
    lb_cblk shb = LB.cb[cb_idx];
    shb.vs = spv; shb.ps = spp;
    const uint32_t bytes = 12u + shb.n * (uint32_t)sizeof shb.r[0];
    if (!sa2v_d3d9_v2_def(SA2V_V2_DEF_CB, 64u + cb_idx, &shb, bytes)) return 0;
    V2.sh_vs[cb_idx] = spv; V2.sh_ps[cb_idx] = spp; V2.defs++;
    return 1;
}
/* the sorted opaque run lb_ord[0, nord) + optional in-order non-shadowed blended tail lb_ord[nord, ntot) as v2 runs;
 * coalesces contiguous land_merge=2 triangle-list page draws inside [0, nord).
 * Returns: 1 = all recorded, 0 = none, -k = first k source draws recorded. */
static void lb_sort_page_ties(unsigned nord) {
    unsigned i = 0;
    while (i < nord) {
        const uint32_t k = lb_ord[i].key;
        unsigned j = i + 1u;
        while (j < nord && lb_ord[j].key == k) j++;
        if (j - i > 1u) {
            for (unsigned a = i + 1u; a < j; a++) {
                const lb_ord_t v = lb_ord[a];
                const lb_draw *vd = &LB.d[v.didx];
                unsigned b = a;
                while (b > i) {
                    const lb_draw *pd = &LB.d[lb_ord[b - 1u].didx];
                    if (pd->pool_vb < vd->pool_vb || (pd->pool_vb == vd->pool_vb && pd->start <= vd->start)) break;
                    lb_ord[b] = lb_ord[b - 1u];
                    b--;
                }
                lb_ord[b] = v;
            }
        }
        i = j;
    }
}
static int lb_v2_emit_range_ex(unsigned nord, unsigned ntot, uint32_t spv, uint32_t spp) {
    if (!ntot || !sa2v_d3d9_v2_ok() || !lb_v2_sync()) { V2.fallbacks++; return 0; }
    const unsigned cb_off = spv ? 64u : 0u;
    if (spv) {
        for (unsigned k = 0; k < ntot; k++) {
            if (!lb_v2_sync_sh_cb(LB.d[lb_ord[k].didx].cb, spv, spp)) { V2.fallbacks++; return 0; }
        }
    }
    static sa2v_v2_hdr h; static sa2v_v2_item it[SA2V_V2_RUN];
    memset(&h, 0, sizeof h);
    memcpy(h.cam, LB.cam_e, sizeof h.cam);
    unsigned i = 0, out = 0, emitted_src = 0;
    while (i < ntot) {
        const lb_draw *bd = &LB.d[lb_ord[i].didx];
        const uint8_t ds_cur = lb_dtex_slot[lb_ord[i].didx];
        sa2v_v2_item cur;
        cur.vb = bd->pool_vb; cur.start = bd->start; cur.prim = bd->prim; cur.count = bd->count; cur.decl = bd->decl;
        memcpy(cur.tex, bd->tex, sizeof cur.tex); if (ds_cur) cur.tex[0] = lb_dtex_live[ds_cur - 1u];
        cur.cb = (uint16_t)(cb_off + bd->cb); cur.rsb = bd->rsb; cur.ssb = bd->ssb; cur.texm = bd->texm; cur.stride = bd->pad;
        const uint16_t bd_cb = bd->cb;
        if (__builtin_expect(!(bd->texm & 1u) || !cur.tex[0], 0)) LB.dr_notex++;
        const int can_coalesce = (i < nord) && (cur.prim == 4u) && !ds_cur;
        i++;
        if (can_coalesce) {
            while (i < nord) {
                const lb_draw *nx = &LB.d[lb_ord[i].didx];
                if (nx->prim == 4u && nx->pool_vb == cur.vb && nx->start == cur.start + 3u * cur.count &&
                    nx->cb == bd_cb && nx->rsb == cur.rsb && nx->ssb == cur.ssb && nx->decl == cur.decl &&
                    nx->pad == cur.stride && nx->texm == cur.texm && lb_eq(nx->tex, cur.tex, sizeof cur.tex)) {
                    cur.count += nx->count;
                    if (__builtin_expect(!(nx->texm & 1u) || !nx->tex[0], 0)) LB.dr_notex++;
                    i++;
                } else break;
            }
        }
        it[out++] = cur;
        if (out == SA2V_V2_RUN || i == ntot) {
            h.n = out;
            if (!sa2v_d3d9_v2_batch(&h, it)) { V2.fallbacks++; return emitted_src ? -(int)emitted_src : 0; }
            LB.draws_baked += out; V2.draws += out;
            emitted_src = i;
            out = 0;
        }
    }
    V2.runs++;
    return 1;
}
static inline int lb_v2_emit_range(unsigned nord, unsigned ntot) { return lb_v2_emit_range_ex(nord, ntot, 0u, 0u); }

/* rv1215c / Wave 47: Core 2 land_mt offload for LandManager 0x47C2E0 lb_batch (1024 fits Hidden Base's 527 entries without over=1 Core-0 fallback!) */
#define LB_LM_MAXE 1024u
typedef struct {
    float cam[16][4];
    uint16_t n_op, n_bl;
    struct { uint16_t d0, nd; } e[LB_LM_MAXE];
} lb_lm_rec;
static uint64_t lb_lm_runs, lb_lm_draws;
static void lb_lm_sort_ord(lb_ord_t *a, uint32_t n) {
    for (uint32_t i = 1u; i < n; i++) {
        const lb_ord_t v = a[i]; uint32_t j = i;
        while (j > 0u && a[j - 1u].key > v.key) { a[j] = a[j - 1u]; j--; }
        a[j] = v;
    }
}
static int lb_lm_gxm(const void *recp, uint32_t bytes, sa2v_v2_hdr *h, sa2v_v2_item *it, uint32_t *cur) {
    static lb_ord_t w_ord[LB_MAXD];
    static sa2v_v2_item w_mi[LB_MAXD];
    static uint32_t w_n;
    const lb_lm_rec *r = (const lb_lm_rec *)recp;
    if (*cur == 0u) {
        w_n = 0u;
        if (bytes < (uint32_t)((uintptr_t)&r->e[0] - (uintptr_t)r)) return 0;
        const uint32_t ne = (uint32_t)r->n_op + (uint32_t)r->n_bl;
        if (ne > LB_LM_MAXE || bytes < (uint32_t)((uintptr_t)&r->e[ne] - (uintptr_t)r)) return 0;
        uint32_t nord = 0u;
        for (uint32_t i = 0u; i < r->n_op; i++) {
            const uint32_t d0 = r->e[i].d0, nd = r->e[i].nd;
            for (uint32_t k = 0u; k < nd && nord < LB_MAXD; k++) {
                const uint32_t di = d0 + k;
                w_ord[nord].key = LB.d[di].key; w_ord[nord].didx = (uint16_t)di; nord++;
            }
        }
        lb_lm_sort_ord(w_ord, nord);
        /* page-tie sort inside each key group */
        for (uint32_t i = 0u; i < nord; ) {
            const uint32_t key = w_ord[i].key;
            uint32_t j = i + 1u; while (j < nord && w_ord[j].key == key) j++;
            for (uint32_t a = i + 1u; a < j; a++) {
                const lb_ord_t v = w_ord[a]; const lb_draw *vd = &LB.d[v.didx]; uint32_t b = a;
                while (b > i) {
                    const lb_draw *pd = &LB.d[w_ord[b - 1u].didx];
                    if (pd->pool_vb < vd->pool_vb || (pd->pool_vb == vd->pool_vb && pd->start <= vd->start)) break;
                    w_ord[b] = w_ord[b - 1u]; b--;
                }
                w_ord[b] = v;
            }
            i = j;
        }
        uint32_t ntot = nord;
        for (uint32_t i = 0u; i < r->n_bl; i++) {
            const uint32_t d0 = r->e[r->n_op + i].d0, nd = r->e[r->n_op + i].nd;
            for (uint32_t k = 0u; k < nd && ntot < LB_MAXD; k++) {
                const uint32_t di = d0 + k;
                w_ord[ntot].key = LB.d[di].key; w_ord[ntot].didx = (uint16_t)di; ntot++;
            }
        }
        uint32_t i = 0u;
        while (i < ntot && w_n < LB_MAXD) {
            const lb_draw *bd = &LB.d[w_ord[i].didx];
            sa2v_v2_item c;
            c.vb = bd->pool_vb; c.start = bd->start; c.prim = bd->prim; c.count = bd->count; c.decl = bd->decl;
            memcpy(c.tex, bd->tex, sizeof c.tex); c.cb = bd->cb; c.rsb = bd->rsb; c.ssb = bd->ssb; c.texm = bd->texm; c.stride = bd->pad;
            const int can_c = (i < nord) && (c.prim == 4u);
            i++;
            if (can_c) {
                while (i < nord) {
                    const lb_draw *nx = &LB.d[w_ord[i].didx];
                    if (nx->prim == 4u && nx->pool_vb == c.vb && nx->start == c.start + 3u * c.count &&
                        nx->cb == c.cb && nx->rsb == c.rsb && nx->ssb == c.ssb && nx->decl == c.decl &&
                        nx->pad == c.stride && nx->texm == c.texm && lb_eq(nx->tex, c.tex, sizeof c.tex)) {
                        c.count += nx->count; i++;
                    } else break;
                }
            }
            w_mi[w_n++] = c;
        }
    }
    if (*cur >= w_n) return 0;
    const uint32_t k = (w_n - *cur < SA2V_V2_RUN) ? (w_n - *cur) : SA2V_V2_RUN;
    memcpy(h->cam, r->cam, sizeof h->cam); h->n = k;
    memcpy(it, w_mi + *cur, k * sizeof *it);
    *cur += k;
    return 1;
}

/* Wave 6: Core 2 shadowed-land offload (eliminates Core 0 gc_call(0x495EB0/0x496310), sort, and FE restore on BOTH 0x47C2E0 and 0x492970) */
extern int64_t sa2v_d3d9_lbk_tex_id(uint32_t com_addr) __attribute__((weak));
#define LB_SH_MAXG 12u
#define LB_SH_MAXE 512u
typedef struct { uint16_t d0, nd; } lb_sh_ent;
typedef struct {
    sa2v_v2_sh sh;
    uint16_t e0, n_op, n_bl, pad;
} lb_sh_grp;
_Static_assert((sizeof(lb_sh_grp) & 7u) == 0u, "lb_sh_grp 8B aligned");
typedef struct {
    float cam[16][4];
    uint16_t n_shg, n_ent, pad0, pad1;
    uint8_t data[12u * sizeof(lb_sh_grp) + LB_SH_MAXE * sizeof(lb_sh_ent)];
} lb_sh_rec;
static uint64_t lb_sh_mt_runs, lb_sh_mt_draws;

static uint32_t lb_map_bc58(const uint8_t *g, uint32_t k) {
    for (unsigned i = 0; i < 6u; i++) if (rd32(g + 0x0174BC58u + 8u * i) == k) return rd32(g + 0x0174BC5Cu + 8u * i);
    return 0u;
}
static int lb_fill_sh(const uint8_t *g, uint64_t sig, sa2v_v2_sh *out) {
    if (!&sa2v_d3d9_lbk_tex_id) return 0;
    const unsigned nsel = (unsigned)(sig >> 48);
    if (!nsel || nsel > 5u) return 0;
    const uint32_t rs = rd32(g + 0x01A557BCu), t_filt = rd32(g + 0x0174C1CCu), t_addr = rd32(g + 0x0174C1C0u);
    if (rs < 0x10000u || t_filt < 0x10000u || t_addr < 0x10000u) return 0;
    const uint8_t ov = g[0x01A557A4u];
    const uint32_t sv2 = rd32(g + rs + 0x628u), sv5 = rd32(g + rs + 0x634u);
    if (sv2 >= 16u || sv5 >= 16u) return 0;
    const uint32_t addru = rd32(g + t_addr + 8u * 3u + 4u);
    const uint32_t addrw = rd32(g + t_addr + 8u * sv5 + 4u);
    const uint32_t mipf  = rd32(g + t_filt + 8u * sv2 + 4u);
    memset(out, 0, sizeof *out);
    out->nsel = (uint8_t)nsel;
    for (unsigned slot = 0; slot < nsel; slot++) {
        const uint32_t k = (uint32_t)((sig >> (8u * (nsel - 1u - slot))) & 0xFFu) - 1u;
        const uint8_t *c = g + 0x019ED3F8u + 0x20u * k;
        const int16_t stg = (int16_t)gc_rd16(g + 0x017145BCu + 2u * slot);
        if (stg < 2 || stg >= (int16_t)SA2V_GFX_SAMPLERS) return 0;
        const uint32_t mat = rd32(c + 0x14u);
        if (mat < 0x10000u || rd32(g + mat + 0x18u) != 0xFFFFFFFFu) return 0;
        out->stage[slot] = (uint8_t)stg;
        out->tex_mask |= (uint16_t)(1u << (unsigned)stg);
        const uint32_t tw = rd32(g + mat);
        if (tw) {
            if (tw < 0x10000u) return 0;
            const int64_t tid = sa2v_d3d9_lbk_tex_id(rd32(g + tw + 0x0Cu));
            if (tid < 0) return 0;
            out->tex[slot] = (uint32_t)tid;
            const uint32_t k3 = (ov & 4u) ? rd32(g + 0x01A557B0u) : rd32(g + mat + 0x0Cu);
            const uint32_t k4 = (ov & 8u) ? rd32(g + 0x01A557B4u) : rd32(g + mat + 0x10u);
            const uint32_t sv0 = lb_map_bc58(g, k3), sv1 = lb_map_bc58(g, k4);
            if (sv0 >= 16u || sv1 >= 16u) return 0;
            out->ss[slot][0] = addru; out->ss[slot][1] = addru; out->ss[slot][2] = addrw; out->ss[slot][3] = 0u;
            out->ss[slot][4] = rd32(g + t_filt + 8u * sv1 + 4u);
            out->ss[slot][5] = rd32(g + t_filt + 8u * sv0 + 4u);
            out->ss[slot][6] = mipf;
            out->ss_valid |= (uint8_t)(1u << slot);
        }
        const uint32_t cm = rd32(c + 0x1Cu);
        if (cm >= 0x10000u) { memcpy(out->proj[slot], g + cm, 48u); out->cm_valid |= (uint8_t)(1u << slot); }
    }
    return 1;
}
static int lb_sh_gxm(const void *recp, uint32_t bytes, sa2v_v2_hdr *h, sa2v_v2_item *it, uint32_t *cur) {
    static lb_ord_t w_ord[LB_MAXD];
    static sa2v_v2_item w_mi[LB_MAXD];
    static uint32_t w_n;
    const lb_sh_rec *r = (const lb_sh_rec *)recp;
    const uint32_t hdr_b = (uint32_t)((uintptr_t)r->data - (uintptr_t)r);
    if (bytes < hdr_b) return 0;
    const uint32_t ng = r->n_shg, ne = r->n_ent;
    if (ng > LB_SH_MAXG || ne > LB_SH_MAXE) return 0;
    const uint32_t grp_b = ng * (uint32_t)sizeof(lb_sh_grp);
    if (bytes < hdr_b + grp_b + ne * (uint32_t)sizeof(lb_sh_ent)) return 0;
    const lb_sh_grp *grps = (const lb_sh_grp *)(const void *)r->data;
    const lb_sh_ent *ents = (const lb_sh_ent *)(const void *)(r->data + grp_b);
    uint32_t gi = (*cur) >> 16, pos = (*cur) & 0xFFFFu;
    while (gi < ng) {
        const lb_sh_grp *gp = &grps[gi];
        if (pos == 0u) {
            w_n = 0u;
            uint32_t nord = 0u;
            for (uint32_t i = 0u; i < gp->n_op && (uint32_t)gp->e0 + i < ne; i++) {
                const uint32_t d0 = ents[gp->e0 + i].d0, nd = ents[gp->e0 + i].nd;
                for (uint32_t k = 0u; k < nd && nord < LB_MAXD; k++) {
                    const uint32_t di = d0 + k;
                    w_ord[nord].key = LB.d[di].key; w_ord[nord].didx = (uint16_t)di; nord++;
                }
            }
            lb_lm_sort_ord(w_ord, nord);
            for (uint32_t i = 0u; i < nord; ) {
                const uint32_t key = w_ord[i].key;
                uint32_t j = i + 1u; while (j < nord && w_ord[j].key == key) j++;
                for (uint32_t a = i + 1u; a < j; a++) {
                    const lb_ord_t v = w_ord[a]; const lb_draw *vd = &LB.d[v.didx]; uint32_t b = a;
                    while (b > i) {
                        const lb_draw *pd = &LB.d[w_ord[b - 1u].didx];
                        if (pd->pool_vb < vd->pool_vb || (pd->pool_vb == vd->pool_vb && pd->start <= vd->start)) break;
                        w_ord[b] = w_ord[b - 1u]; b--;
                    }
                    w_ord[b] = v;
                }
                i = j;
            }
            uint32_t ntot = nord;
            for (uint32_t i = 0u; i < gp->n_bl && (uint32_t)gp->e0 + gp->n_op + i < ne; i++) {
                const uint32_t d0 = ents[gp->e0 + gp->n_op + i].d0, nd = ents[gp->e0 + gp->n_op + i].nd;
                for (uint32_t k = 0u; k < nd && ntot < LB_MAXD; k++) {
                    const uint32_t di = d0 + k;
                    w_ord[ntot].key = LB.d[di].key; w_ord[ntot].didx = (uint16_t)di; ntot++;
                }
            }
            uint32_t i = 0u;
            while (i < ntot && w_n < LB_MAXD) {
                const lb_draw *bd = &LB.d[w_ord[i].didx];
                sa2v_v2_item c;
                c.vb = bd->pool_vb; c.start = bd->start; c.prim = bd->prim; c.count = bd->count; c.decl = bd->decl;
                memcpy(c.tex, bd->tex, sizeof c.tex);
                c.cb = (uint16_t)(bd->cb + 64u); c.rsb = bd->rsb; c.ssb = bd->ssb; c.texm = bd->texm; c.stride = bd->pad;
                const int can_c = (i < nord) && (c.prim == 4u);
                i++;
                if (can_c) {
                    while (i < nord) {
                        const lb_draw *nx = &LB.d[w_ord[i].didx];
                        if (nx->prim == 4u && nx->pool_vb == c.vb && nx->start == c.start + 3u * c.count &&
                            (uint16_t)(nx->cb + 64u) == c.cb && nx->rsb == c.rsb && nx->ssb == c.ssb && nx->decl == c.decl &&
                            nx->pad == c.stride && nx->texm == c.texm && lb_eq(nx->tex, c.tex, sizeof c.tex)) {
                            c.count += nx->count; i++;
                        } else break;
                    }
                }
                w_mi[w_n++] = c;
            }
            if (!w_n) { gi++; continue; }
        }
        const uint32_t k = (w_n - pos < SA2V_V2_RUN) ? (w_n - pos) : SA2V_V2_RUN;
        memset(h, 0, sizeof *h);
        memcpy(h->cam, r->cam, sizeof h->cam);
        h->n = k;
        const sa2v_v2_sh *sh_ptr = &gp->sh;
        memcpy(&h->pad[0], &sh_ptr, sizeof sh_ptr);
        h->pad[2] = SA2V_V2H_SH;
        memcpy(it, w_mi + pos, k * sizeof *it);
        pos += k;
        if (pos >= w_n) { gi++; pos = 0u; }
        *cur = (gi << 16) | pos;
        return 1;
    }
    return 0;
}

/* rv1215c + Wave 16: order-preserving pass == 2 (translucent 0x47C270) span buffer offloaded to Core 2 v2_land */
static uint16_t p2_span[LB_MAXD];
static unsigned p2_span_n;
static int p2_v2_ready;
static uint64_t p2_baked_ent, p2_baked_dr;
typedef struct { float cam[16][4]; uint32_t n; uint16_t didx[LB_MAXD]; } lb_p2_rec;
static int lb_p2_gxm(const void *recp, uint32_t bytes, sa2v_v2_hdr *h, sa2v_v2_item *it, uint32_t *cur) {
    const lb_p2_rec *r = (const lb_p2_rec *)recp;
    const uint32_t hdr_b = (uint32_t)((uintptr_t)r->didx - (uintptr_t)r);
    if (bytes < hdr_b || r->n > LB_MAXD || bytes < hdr_b + 2u * r->n) return 0;
    if (*cur >= r->n) return 0;
    const uint32_t k = (r->n - *cur < SA2V_V2_RUN) ? (r->n - *cur) : SA2V_V2_RUN;
    memset(h, 0, sizeof *h);
    memcpy(h->cam, r->cam, sizeof h->cam);
    h->n = k;
    for (uint32_t j = 0; j < k; j++) {
        const lb_draw *bd = &LB.d[r->didx[*cur + j]];
        sa2v_v2_item *q = &it[j];
        q->vb = bd->pool_vb; q->start = bd->start; q->prim = bd->prim; q->count = bd->count; q->decl = bd->decl;
        memcpy(q->tex, bd->tex, sizeof q->tex);
        q->cb = bd->cb; q->rsb = bd->rsb; q->ssb = bd->ssb; q->texm = bd->texm; q->stride = bd->pad;
    }
    *cur += k;
    return 1;
}
static void lb_p2_flush(void) {
    if (!p2_span_n) return;
    const unsigned n = p2_span_n;
    p2_span_n = 0;
    if (&sa2v_d3d9_v2_land && &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok() && sa2v_d3d9_v2_ok() && lb_v2_sync()) {
        static lb_p2_rec rec;
        memcpy(rec.cam, LB.cam_e, sizeof rec.cam);
        rec.n = n;
        memcpy(rec.didx, p2_span, n * sizeof p2_span[0]);
        const uint32_t rb = (uint32_t)((uintptr_t)&rec.didx[n] - (uintptr_t)&rec);
        if (sa2v_d3d9_v2_land(lb_p2_gxm, &rec, rb)) { V2.draws += n; V2.runs++; return; }
    }
    for (unsigned i = 0; i < n; i++) { lb_ord[i].key = 0u; lb_ord[i].didx = p2_span[i]; }
    (void)lb_v2_emit_range_ex(0u, n, 0u, 0u);
}
/* exact 0x495EB0 caster-sequence predictor with 0.05 safety margin: 1 = unambiguous signature in *sig_out */
static int lb_caster_sig(const uint8_t *g, uint32_t col, uint64_t *sig_out) {
    const int32_t nc = (int16_t)gc_rd16(g + 0x01A5A3ECu);
    if (nc <= 0) { *sig_out = 0; return 1; }
    if (nc > 255) return 0;
    const float cx = rdf(g + col), cy = rdf(g + col + 4u), cz = rdf(g + col + 8u), ro = rdf(g + col + 0x0Cu);
    uint64_t sig = 0; unsigned nsel = 0;
    for (int32_t k = 0; k < nc; k++) {
        const uint8_t *c = g + 0x019ED3F8u + 0x20u * (uint32_t)k;
        if (!c[0]) continue;
        const float dx = rdf(c + 4u) - cx, dy = rdf(c + 8u) - cy, dz = rdf(c + 12u) - cz;
        const float d2 = dx * dx + dy * dy + dz * dz, sum = rdf(c + 16u) + ro;
        const float s_hi = sum + 0.06f, s_lo = sum > 0.06f ? (sum - 0.06f) : 0.0f;
        if (d2 > s_hi * s_hi) continue;
        if (d2 >= s_lo * s_lo) {
            const float diff = sqrtf(d2) - sum;
            if (diff != diff || (diff >= -0.05f && diff <= 0.05f)) return 0;
            if (diff >= 0.0f) continue;
        }
        sig = (sig << 8) | (uint64_t)(k + 1u);
        if (++nsel >= 5u) break;
    }
    *sig_out = sig | ((uint64_t)nsel << 48);
    return 1;
}
int sa2v_lbk_v2_line(char *b, int n) {
    extern uint32_t sa2v_gfx_v2_n[6] __attribute__((weak));
    const uint32_t *w = &sa2v_gfx_v2_n ? sa2v_gfx_v2_n : NULL;
    extern int sa2v_rv2n_b __attribute__((weak)); extern uint32_t sa2v_gfx_run_n[3] __attribute__((weak));
    const uint32_t *rn = &sa2v_gfx_run_n ? sa2v_gfx_run_n : NULL;
    return snprintf(b, (size_t)n, "RV2N rv2n %d min %d: runs %llu draws %llu fallbacks %llu defs %llu | worker runs %u draws %u defs %u dropped %u cb-switches %u const-regs %u"
                    " | B rv2n_b %d: runs %u appended %u worker items %u",
                    sa2v_rv2n, sa2v_rv2n_min, (unsigned long long)V2.runs, (unsigned long long)V2.draws, (unsigned long long)V2.fallbacks, (unsigned long long)V2.defs,
                    w ? w[0] : 0u, w ? w[1] : 0u, w ? w[2] : 0u, w ? w[3] : 0u, w ? w[4] : 0u, w ? w[5] : 0u,
                    &sa2v_rv2n_b ? sa2v_rv2n_b : -1, rn ? rn[0] : 0u, rn ? rn[1] : 0u, rn ? rn[2] : 0u);
}
static void lb_batch(void *s, uint8_t *g, uint32_t list, int32_t n) {
    struct sa2v_d3d9 *d = sa2v_d3d9_lbk_dev(); const sa2v_gfx_state *st = sa2v_d3d9_lbk_state();
    if (!d || !st) return;
    const uint64_t t0 = lb_now();
    sa2v_gfx_state *orig = LB.snap;   /* neon2: no 22 KB memcpy per pass; read live `st` directly and lazily save only touched fields in `orig` */
    sa2v_d3d9_lbk_begin();
    const uint32_t orig_vs = st->vs, orig_ps = st->ps, orig_decl = st->decl;
    const uint32_t orig_vb = st->stream[0].vb, orig_vbo = st->stream[0].offset, orig_vbs = st->stream[0].stride;
    uint32_t tv[8] = {0}, tp[8] = {0}, trs[8] = {0}; uint16_t tss[LB_NSTG] = {0}; uint8_t ttex = 0; unsigned cur_cb = 0xFFFFu, cur_rs = 0xFFFFu, cur_ss = 0xFFFFu;
    /* neon2: gather non-shadowed, non-alpha-blended opaque draws and sort by (cb, rsb, ssb, tex[0]) to slash redundant state churn;
     * rv1213y: append non-shadowed !all_opaque draws in exact original order so ALL non-shadowed land emits via R_V2_BATCH without FE overhead */
    static uint64_t sh_sig[LB_ENT];
    static uint8_t sh_sok[LB_ENT];
    const int use_sh_v2 = sa2v_rv2n != 0;
    if (use_sh_v2 && n <= (int32_t)LB_ENT) {
        for (int32_t i = 0; i < n; i++) {
            if (LB.mark[i] != 2) continue;
            sh_sok[i] = (uint8_t)lb_caster_sig(g, GM32(g, list + 4u * (uint32_t)i), &sh_sig[i]);
            if (sh_sok[i] && (sh_sig[i] >> 48) == 0u) LB.mark[i] = 1;
        }
    }
    unsigned nord = 0; int any_other = 0, any_blend = 0;
    int lm_sent = 0;
    if (sa2v_rv2n && &sa2v_land_mt && sa2v_land_mt == 1 && &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok() && lb_v2_sync()) {
        static lb_lm_rec rec;
        uint16_t n_op = 0, n_bl = 0;
        uint32_t op_nd = 0, bl_nd = 0;
        int over = 0;
        for (int32_t i = 0; i < n; i++) {
            if (!LB.mark[i]) continue;
            if (LB.mark[i] == 2) { any_other = 1; continue; }
            const lb_ent *e = LB.mark_ent[i]; if (!e) continue;
            if (e->all_opaque) {
                if (n_op >= LB_LM_MAXE || op_nd + e->nd > LB_MAXD) { over = 1; break; }
                rec.e[n_op].d0 = e->d0; rec.e[n_op].nd = e->nd; n_op++; op_nd += e->nd;
            } else any_blend = 1;
        }
        if (!over && any_blend) {
            for (int32_t i = 0; i < n; i++) {
                if (LB.mark[i] != 1) continue;
                const lb_ent *e = LB.mark_ent[i]; if (!e || e->all_opaque) continue;
                if ((uint32_t)n_op + n_bl >= LB_LM_MAXE || op_nd + bl_nd + e->nd > LB_MAXD) { over = 1; break; }
                rec.e[n_op + n_bl].d0 = e->d0; rec.e[n_op + n_bl].nd = e->nd; n_bl++; bl_nd += e->nd;
            }
        }
        if (!over && (n_op + n_bl) > 0u && (op_nd + bl_nd) >= 1u) {
            memcpy(rec.cam, LB.cam_e, sizeof rec.cam);
            rec.n_op = n_op; rec.n_bl = n_bl;
            const uint32_t rb = (uint32_t)((uintptr_t)&rec.e[n_op + n_bl] - (uintptr_t)&rec);
            if (sa2v_d3d9_v2_land(lb_lm_gxm, &rec, rb)) {
                for (int32_t i = 0; i < n; i++) if (LB.mark[i] == 1) { LB.mark[i] = 3; LB.ent_baked_drawn++; }
                LB.draws_baked += op_nd + bl_nd; V2.draws += op_nd + bl_nd; V2.runs++;
                lb_lm_runs++; lb_lm_draws += op_nd + bl_nd;
                lm_sent = 1;
            }
        }
    }
    unsigned ntot = 0, i_v2 = 0;
    if (!lm_sent) {
        any_other = 0; any_blend = 0;
        for (int32_t i = 0; i < n; i++) {
            if (!LB.mark[i]) continue;
            if (LB.mark[i] == 2) { any_other = 1; continue; }
            const lb_ent *e = LB.mark_ent[i]; if (!e) continue;
            if (e->all_opaque && nord + e->nd <= LB_MAXD) {
                for (unsigned k = 0; k < e->nd; k++) {
                    const uint16_t di = (uint16_t)(e->d0 + k);
                    lb_ord[nord].key = LB.d[di].key;
                    lb_ord[nord].didx = di; nord++;
                }
                LB.ent_baked_drawn++;
                LB.mark[i] = 3;   /* emitted via sorted opaque batch (still suppresses stock draw in lb_entry) */
            } else any_blend = 1;
        }
        lb_sort_ord(nord);
        lb_sort_page_ties(nord);
        ntot = nord;
        if (any_blend) {
            for (int32_t i = 0; i < n; i++) {
                if (LB.mark[i] != 1) continue;
                const lb_ent *e = LB.mark_ent[i]; if (!e) continue;
                if (ntot + e->nd <= LB_MAXD) {
                    for (unsigned k = 0; k < e->nd; k++) {
                        const uint16_t di = (uint16_t)(e->d0 + k);
                        lb_ord[ntot].key = LB.d[di].key;
                        lb_ord[ntot].didx = di; ntot++;
                    }
                    LB.ent_baked_drawn++;
                    LB.mark[i] = 3;
                } else any_other = 1;
            }
        }
        if (sa2v_rv2n && ntot >= (unsigned)sa2v_rv2n_min) { const int r_ = lb_v2_emit_range(nord, ntot); i_v2 = r_ > 0 ? ntot : r_ < 0 ? (unsigned)-r_ : 0u; }
        for (unsigned i = i_v2; i < ntot; i++)
            lb_emit_draw(d, st, orig, tv, tp, trs, tss, &ttex, &cur_cb, &cur_rs, &cur_ss, &LB.d[lb_ord[i].didx], 0, 0, 0);
    }
    if (any_other && use_sh_v2 && n <= (int32_t)LB_ENT && &sa2v_land_mt && sa2v_land_mt == 1 &&
        &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok() && lb_v2_sync()) {
        static lb_sh_rec srec;
        static lb_sh_grp tgrp[LB_SH_MAXG];
        static lb_sh_ent tent[LB_SH_MAXE];
        static int32_t tmark[LB_SH_MAXE];
        uint16_t n_shg = 0u, n_ent = 0u;
        uint32_t tot_dr = 0u;
        for (int32_t i = 0; i < n && n_shg < LB_SH_MAXG; i++) {
            if (LB.mark[i] != 2 || !sh_sok[i]) continue;
            const lb_ent *e0 = LB.mark_ent[i]; if (!e0) continue;
            const int mi = lb_modei(e0->mode);
            const uint32_t spv = LB.sh_pair[mi][0], spp = LB.sh_pair[mi][1];
            if (!spv || !spp) continue;
            sa2v_v2_sh sh;
            if (!lb_fill_sh(g, sh_sig[i], &sh)) continue;
            const uint64_t gsig = sh_sig[i];
            const uint32_t gmode = e0->mode;
            const uint16_t e_start = n_ent;
            uint16_t g_op = 0u, g_bl = 0u;
            uint32_t g_dr = 0u;
            int cb_ok = 1;
            for (int32_t j = i; j < n && cb_ok; j++) {
                if (LB.mark[j] != 2 || !sh_sok[j] || sh_sig[j] != gsig) continue;
                const lb_ent *ej = LB.mark_ent[j];
                if (!ej || ej->mode != gmode || !ej->all_opaque) continue;
                if (n_ent >= LB_SH_MAXE || g_dr + ej->nd > LB_MAXD) break;
                for (unsigned k = 0; k < ej->nd; k++) if (!lb_v2_sync_sh_cb(LB.d[ej->d0 + k].cb, spv, spp)) { cb_ok = 0; break; }
                if (!cb_ok) break;
                tent[n_ent].d0 = ej->d0; tent[n_ent].nd = ej->nd; tmark[n_ent] = j; n_ent++; g_op++; g_dr += ej->nd;
            }
            for (int32_t j = i; j < n && cb_ok; j++) {
                if (LB.mark[j] != 2 || !sh_sok[j] || sh_sig[j] != gsig) continue;
                const lb_ent *ej = LB.mark_ent[j];
                if (!ej || ej->mode != gmode || ej->all_opaque) continue;
                if (n_ent >= LB_SH_MAXE || g_dr + ej->nd > LB_MAXD) break;
                for (unsigned k = 0; k < ej->nd; k++) if (!lb_v2_sync_sh_cb(LB.d[ej->d0 + k].cb, spv, spp)) { cb_ok = 0; break; }
                if (!cb_ok) break;
                tent[n_ent].d0 = ej->d0; tent[n_ent].nd = ej->nd; tmark[n_ent] = j; n_ent++; g_bl++; g_dr += ej->nd;
            }
            if (!cb_ok || (g_op + g_bl) == 0u) { n_ent = e_start; continue; }
            tgrp[n_shg].sh = sh; tgrp[n_shg].e0 = e_start; tgrp[n_shg].n_op = g_op; tgrp[n_shg].n_bl = g_bl; tgrp[n_shg].pad = 0u;
            n_shg++; tot_dr += g_dr;
            for (uint16_t k = e_start; k < n_ent; k++) LB.mark[tmark[k]] = 4;   /* tentatively claimed */
        }
        if (n_shg > 0u) {
            memcpy(srec.cam, LB.cam_e, sizeof srec.cam);
            srec.n_shg = n_shg; srec.n_ent = n_ent; srec.pad0 = 0u; srec.pad1 = 0u;
            const uint32_t grp_b = (uint32_t)n_shg * (uint32_t)sizeof(lb_sh_grp);
            const uint32_t ent_b = (uint32_t)n_ent * (uint32_t)sizeof(lb_sh_ent);
            memcpy(srec.data, tgrp, grp_b);
            memcpy(srec.data + grp_b, tent, ent_b);
            const uint32_t rb = (uint32_t)((uintptr_t)srec.data - (uintptr_t)&srec) + grp_b + ent_b;
            if (sa2v_d3d9_v2_land(lb_sh_gxm, &srec, rb)) {
                for (uint16_t k = 0; k < n_ent; k++) { LB.mark[tmark[k]] = 3; LB.ent_baked_drawn++; LB.sh_drawn++; }
                LB.draws_baked += tot_dr; V2.draws += tot_dr; V2.runs += n_shg;
                lb_sh_mt_runs += n_shg; lb_sh_mt_draws += tot_dr;
            } else {
                for (uint16_t k = 0; k < n_ent; k++) LB.mark[tmark[k]] = 2;
            }
        }
        any_other = 0;
        for (int32_t i = 0; i < n; i++) if (LB.mark[i] == 1 || LB.mark[i] == 2) { any_other = 1; break; }
    }
    const int fe_touched = (!lm_sent && (i_v2 < ntot)) || any_other;
    if (any_other) {
        for (int32_t i = 0; i < n; i++) {
            if (LB.mark[i] != 1 && LB.mark[i] != 2) continue;
            const uint32_t col = GM32(g, list + 4u * (uint32_t)i); const lb_ent *e = LB.mark_ent[i]; if (!e) continue;
            const int shd = LB.mark[i] == 2; uint32_t spv = 0, spp = 0;
            if (shd) {   /* the game's own caster selection: fills 0x19ED358.., binds the masks (0x41FA60), sets the shadow mode bit */
                const uint32_t a1[2] = { col, q32l(GM32(g, col + 0x0Cu)) }; gc_regs rl = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, GM32(g, 0x01A557FCu), GM32(g, col + 0x10u) + 8u, col };
                gc_call(s, 0x00495EB0u, &rl, 2, a1);
                cur_cb = 0xFFFFu; cur_rs = 0xFFFFu; cur_ss = 0xFFFFu;
                const int nsel = (int16_t)gc_rd16(g + 0x01A5A3F0u); float c155[4] = { (float)(nsel + 1), 0, 0, 0 }; memcpy(&c155[1], &st->vsf[155][1], 12);
                lb_set_c(d, st, orig, tv, 0, 155, c155);
                for (int k = 0; k < nsel && k < 5; k++) { const uint32_t cm = GM32(g, 0x019ED374u + 0x20u * (uint32_t)k); if (!cm) continue;
                    for (int r = 0; r < 3; r++) { float row[4]; memcpy(row, g + cm + 16u * (uint32_t)r, 16); lb_set_c(d, st, orig, tv, 0, 164u + 4u * (unsigned)k + (unsigned)r, row); } }
                const int mi = lb_modei(e->mode); spv = LB.sh_pair[mi][0]; spp = LB.sh_pair[mi][1]; LB.sh_drawn++;
                if (use_sh_v2 && spv && spp) {
                    const int grp_ok = (n <= (int32_t)LB_ENT) && sh_sok[i] && ((int)(sh_sig[i] >> 48) == nsel);
                    const uint64_t gsig = grp_ok ? sh_sig[i] : 0u;
                    const uint32_t gmode = e->mode;
                    unsigned gnord = 0, gntot = 0;
                    int any_gblend = 0;
                    /* collect entry i + all matching shadowed entries into lb_ord */
                    for (int32_t j = i; j < n; j++) {
                        if (j != i && (!grp_ok || LB.mark[j] != 2 || !sh_sok[j] || sh_sig[j] != gsig)) continue;
                        const lb_ent *ej = LB.mark_ent[j];
                        if (!ej || ej->mode != gmode) continue;
                        if (ej->all_opaque && gnord + ej->nd <= LB_MAXD) {
                            for (unsigned k = 0; k < ej->nd; k++) {
                                const uint16_t di = (uint16_t)(ej->d0 + k);
                                lb_ord[gnord].key = LB.d[di].key; lb_ord[gnord].didx = di; gnord++;
                            }
                            LB.mark[j] = 3; LB.ent_baked_drawn++; if (j != i) LB.sh_drawn++;
                        } else if (j == i || grp_ok) {
                            any_gblend = 1;
                        }
                        if (!grp_ok) break;
                    }
                    lb_sort_ord(gnord); lb_sort_page_ties(gnord);
                    gntot = gnord;
                    if (any_gblend) {
                        for (int32_t j = i; j < n; j++) {
                            if (j != i && (!grp_ok || LB.mark[j] != 2 || !sh_sok[j] || sh_sig[j] != gsig)) continue;
                            if (LB.mark[j] != 2) continue;
                            const lb_ent *ej = LB.mark_ent[j];
                            if (!ej || ej->mode != gmode) continue;
                            if (gntot + ej->nd <= LB_MAXD) {
                                for (unsigned k = 0; k < ej->nd; k++) {
                                    const uint16_t di = (uint16_t)(ej->d0 + k);
                                    lb_ord[gntot].key = LB.d[di].key; lb_ord[gntot].didx = di; gntot++;
                                }
                                LB.mark[j] = 3; LB.ent_baked_drawn++; if (j != i) LB.sh_drawn++;
                            }
                            if (!grp_ok) break;
                        }
                    }
                    unsigned gi_v2 = 0;
                    if (gntot > 0u) {
                        const int r_ = lb_v2_emit_range_ex(gnord, gntot, spv, spp);
                        gi_v2 = r_ > 0 ? gntot : r_ < 0 ? (unsigned)-r_ : 0u;
                    }
                    for (unsigned k = gi_v2; k < gntot; k++)
                        lb_emit_draw(d, st, orig, tv, tp, trs, tss, &ttex, &cur_cb, &cur_rs, &cur_ss, &LB.d[lb_ord[k].didx], 1, spv, spp);
                    gc_regs r3 = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, GM32(g, GM32(g, col + 0x10u) + 4u), GM32(g, col + 0x10u) + 8u, col };
                    gc_call(s, 0x00496310u, &r3, 0, NULL); cur_cb = 0xFFFFu; cur_rs = 0xFFFFu; cur_ss = 0xFFFFu;
                    continue;
                }
            }
            for (unsigned k = 0; k < e->nd; k++)
                lb_emit_draw(d, st, orig, tv, tp, trs, tss, &ttex, &cur_cb, &cur_rs, &cur_ss, &LB.d[e->d0 + k], shd, spv, spp);
            if (shd) { gc_regs r3 = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, GM32(g, GM32(g, col + 0x10u) + 4u), GM32(g, col + 0x10u) + 8u, col }; gc_call(s, 0x00496310u, &r3, 0, NULL); cur_cb = 0xFFFFu; cur_rs = 0xFFFFu; cur_ss = 0xFFFFu; }
            LB.ent_baked_drawn++;
        }
    }
    /* put back what was touched */
    if (fe_touched) {
        for (unsigned w = 0; w < 8u; w++) {
            uint32_t bv = tv[w]; while (bv) { const unsigned b = (unsigned)__builtin_ctz(bv); bv &= bv - 1u; const unsigned r = (w << 5) | b; sa2v_d3d9_fe_set_consts_host(d, 0, r, orig->vsf[r], 1); }
            uint32_t bp = w < 7u ? tp[w] : 0u; while (bp) { const unsigned b = (unsigned)__builtin_ctz(bp); bp &= bp - 1u; const unsigned r = (w << 5) | b; sa2v_d3d9_fe_set_consts_host(d, 1, r, orig->psf[r], 1); }
        }
        for (unsigned w = 0; w < SA2V_GFX_RS / 32u; w++) { uint32_t br = trs[w]; while (br) { const unsigned b = (unsigned)__builtin_ctz(br); br &= br - 1u; const unsigned r = (w << 5) | b; sa2v_d3d9_fe_set_rs(d, r, orig->rs[r]); } }
        for (unsigned t = 0; t < LB_NSTG; t++) { uint32_t bs = tss[t]; while (bs) { const unsigned q = (unsigned)__builtin_ctz(bs); bs &= bs - 1u; sa2v_d3d9_fe_set_sampler(d, t, q, orig->ss[t][q]); } if (ttex >> t & 1u) sa2v_d3d9_fe_set_texture_id(d, t, orig->tex[t]); }
        if (st->decl != orig_decl) sa2v_d3d9_fe_set_decl_id(d, orig_decl);
        if (st->stream[0].vb != orig_vb || st->stream[0].offset != orig_vbo || st->stream[0].stride != orig_vbs) sa2v_d3d9_fe_set_stream_id(d, 0, orig_vb, orig_vbo, orig_vbs);
        if (st->vs != orig_vs) sa2v_d3d9_lbk_set_shader_id(0, orig_vs);
        if (st->ps != orig_ps) sa2v_d3d9_lbk_set_shader_id(1, orig_ps);
        LB.restores++;
    }
    LB.us_batch += lb_now() - t0; LB.n_batch++;
}
/* the land shader mode word [0x1AF1960] without bit 0 (shadows, per entry): bit 1 switches the land shader pair (14/16 -> 22/24, VS c40.z) for the whole pass */
static inline uint32_t lb_mode(const uint8_t *g) { return GM32(g, 0x01AF1960u) & ~1u; }
static inline unsigned lb_class(uint32_t f) { return ((f >> 15) & 1u) | ((f >> 21) & 2u); }
int sa2v_lbk_line(char *b, int n);
static float p2_cas[64][4];
static int p2_ncas, p2_cas_full;
static inline int lb_p2_shadowed(const uint8_t *g, uint32_t col) {
    if (!p2_ncas) return 0;
    if (p2_cas_full) return lb_shadowed(g, col);
    const float cx = rdf(g + col), cy = rdf(g + col + 4u), cz = rdf(g + col + 8u), R = rdf(g + col + 0x0Cu);
    for (int k = 0; k < p2_ncas; k++) {
        const float dx = p2_cas[k][0] - cx, dy = p2_cas[k][1] - cy, dz = p2_cas[k][2] - cz, ss = p2_cas[k][3] + R;
        if (!(dx * dx + dy * dy + dz * dz > ss * ss)) return 1;
    }
    return 0;
}
static void lb_lm_prebake(void *s, uint8_t *g);
static void lb_pass(void *s, uint8_t *g, int phase, uint32_t list, int32_t n) {
    if (phase) { lb_p2_flush(); LB.cur = NULL; lb_tap_clear();
        lb_lm_prebake(s, g);
#if !defined(__arm__)
        if (((LB.passes[1] + LB.passes[2]) & 255u) == 250u) { char l[2400]; sa2v_lbk_line(l, sizeof l); lbk_out(l); }   /* host: the harness leaves through _exit */
#endif
        return; }
    if (!lb_alloc()) return;
    lb_pass_budget_reset();
    const unsigned pass = g[0x025EFEE0u] & 3u; LB.passes[pass == 1u ? 1 : pass == 2u ? 2 : 0]++; LB.passno++;
    const uint32_t cur_lvl = rd32(g + 0x01934B70u) & 0xFFFFu;
    const int key_chg = (pass == 1u) && (LB.list_key != rd32(g + 0x019459DCu));
    if (!LB.have_key || LB.devgen != sa2v_d3d9_lbk_devgen() || LB.level != cur_lvl || key_chg) {
        const int dev = LB.have_key && LB.devgen != sa2v_d3d9_lbk_devgen();
        LB.rs_why[!LB.have_key ? 0 : dev ? 1 : LB.level != cur_lvl ? 2 : 3]++;
        if (dev) { for (unsigned k = 0; k < LB_POOLS; k++) LB.pool[k] = 0; LB.npool = 0; }   /* the device's buffers are gone with it */
        lb_reset(g); }
    if (LB.rs_pending) { LB.rs_pending = 0; LB.rs_why[1]++; lb_reset(g); }
    for (int k = 0; k < 4; k++) LB.last[k] = -1;
    for (int32_t i = 0; i < n; i++) LB.last[lb_class(GM32(g, GM32(g, list + 4u * (uint32_t)i) + 0x1Cu))] = i;
    if ((unsigned)n > LB.mark_cap) {
        const unsigned nc = (unsigned)n + 256u;
        uint8_t *m = realloc(LB.mark, nc); const lb_ent **me = realloc(LB.mark_ent, nc * sizeof *LB.mark_ent);
        if (!m || !me) { if (m) LB.mark = m; if (me) LB.mark_ent = me; return; }
        LB.mark = m; LB.mark_ent = me; LB.mark_cap = nc;
    }
    memset(LB.mark, 0, (size_t)(n > 0 ? n : 0));
    p2_span_n = 0; p2_v2_ready = 0;
    if (pass == 2u && GM32(g, 0x01A5A2D8u)) {
        LB.p24 = lb_pc24(s); LB.g = g;
        memcpy(LB.camV, g + GM32(g, 0x01A557FCu), 48);
        p2_ncas = 0;
        { const int32_t cn = (int16_t)gc_rd16(g + 0x01A5A3ECu);
          for (int32_t k = 0; k < cn && k < 256 && p2_ncas < 64; k++) {
              const uint8_t *c = g + 0x019ED3F8u + 0x20u * (uint32_t)k;
              if (!c[0]) continue;
              p2_cas[p2_ncas][0] = rdf(c + 4); p2_cas[p2_ncas][1] = rdf(c + 8); p2_cas[p2_ncas][2] = rdf(c + 12); p2_cas[p2_ncas][3] = rdf(c + 16) + 1.0f;
              p2_ncas++;
          } }
        p2_cas_full = p2_ncas >= 64;
        if (sa2v_land_bake == 1 && sa2v_rv2n) {
            lb_cam_rows(g, LB.camV, LB.p24, LB.cam_e);
            p2_v2_ready = sa2v_d3d9_v2_ok() && lb_v2_sync();
        }
        return;
    }
    if (pass != 1u || !GM32(g, 0x01A5A2D8u)) return;                 /* the opaque pass of the GC path only */
    LB.p24 = lb_pc24(s); LB.g = g;
    memcpy(LB.camV, g + GM32(g, 0x01A557FCu), 48);
    lb_gchk_pick();
    /* compact active shadow casters once per pass instead of scanning guest caster slots per land entry */
    float cas[64][4]; int ncas = 0;
    { const int32_t cn = (int16_t)gc_rd16(g + 0x01A5A3ECu);
      for (int32_t k = 0; k < cn && k < 256 && ncas < 64; k++) {
          const uint8_t *c = g + 0x019ED3F8u + 0x20u * (uint32_t)k;
          if (!c[0]) continue;
          cas[ncas][0] = rdf(c + 4); cas[ncas][1] = rdf(c + 8); cas[ncas][2] = rdf(c + 12); cas[ncas][3] = rdf(c + 16) + 1.0f;
          ncas++;
      } }
    const int cas_full = ncas >= 64;
    const uint32_t mode_now = lb_mode(g), mbit = mode_now & 2u;
    int any = 0;
    for (int32_t i = 0; i < n; i++) {
        const uint32_t col = GM32(g, list + 4u * (uint32_t)i), fl = GM32(g, col + 0x1Cu);
        const lb_ent *e = lb_find(col | mbit, 0);
        if (!e || e->state != LBS_BAKED) { LB.ent_unbaked++; continue; }
        if (fl & 0x400000u) { LB.ent_fog++; continue; }
        if (i == n - 1 || i == LB.last[lb_class(fl)]) { LB.ent_tail++; continue; }
        int shm = 0;
        if (!(fl & 0x8000u) && ncas > 0) {
            int hit = 0;
            if (cas_full) hit = lb_shadowed(g, col);
            else {
                const float cx = rdf(g + col), cy = rdf(g + col + 4u), cz = rdf(g + col + 8u), R = rdf(g + col + 0x0Cu);
                for (int k = 0; k < ncas; k++) {
                    const float dx = cas[k][0] - cx, dy = cas[k][1] - cy, dz = cas[k][2] - cz, ss = cas[k][3] + R;
                    if (!(dx * dx + dy * dy + dz * dz > ss * ss)) { hit = 1; break; }
                }
            }
            if (hit) { const int mi = lb_modei(mode_now); if (!LB.sh_pair[mi][0] || sa2v_lbk_noshadow) { LB.ent_shadow++; if (!LB.sh_pair[mi][0]) LB.sh_nopair++; continue; } shm = 1; }
        }
        if (e->obj != GM32(g, col + 0x10u) || e->model != GM32(g, e->obj + 4u)) { LB.ent_unbaked++; continue; }
        if (e->mode != mode_now) { LB.mode_skip++; continue; }
        if (__builtin_expect(e->geo & 1u, 0) && (e == LB.gchk || !sa2v_lbk_geo)) continue;   /* land_bake_geo: the re-checked entry runs stock this pass (lb_entry arms lb_gtap); key off: geo entries stay stock */
        if (sa2v_land_bake == 1) { LB.mark[i] = (uint8_t)(1 + shm); LB.mark_ent[i] = e; any = 1; }
    }
    if (sa2v_land_bake == 2 || any) lb_cam_rows(g, LB.camV, LB.p24, LB.cam_e);
    if (any) lb_batch(s, g, list, n);
}
/* ce60-mbake (mbake_land=1): the land-bake state of the entry being walked, for the model bake's stock-land rule (it may take an entry only when
 * the land bake will never draw it: rejected or not lit). 0xFF = no entry / unknown, 0xFE = not lit / no model (the land bake skips it), else LBS_*. */
unsigned sa2v_lbk_cur_st = 0xFFu;
static int lb_entry_(void *s, uint8_t *g, uint32_t col, int32_t i, int32_t n);
static int lb_entry(void *s, uint8_t *g, uint32_t col, int32_t i, int32_t n) {
    sa2v_lbk_cur_st = 0xFFu;
    const int r = lb_entry_(s, g, col, i, n);
    if (col && !r && (g[0x025EFEE0u] & 3u) == 1u) {
        const uint32_t fl = GM32(g, col + 0x1Cu), obj = GM32(g, col + 0x10u), model = GM32(g, obj + 4u);
        if (!GM32(g, 0x01A5A2D8u) || (fl & 0x400000u) || !model) sa2v_lbk_cur_st = 0xFEu;
        else { const lb_ent *e = LB.d ? lb_find(col | (lb_mode(g) & 2u), 0) : NULL; sa2v_lbk_cur_st = e ? e->state : 0xFFu; }
    }
    return r;
}
static inline int lb_finf(float v) { return v == v && v < 1e15f && v > -1e15f; }
static inline void lb_pmulf(float a, float lo, float hi, float *o_lo, float *o_hi) { const float x = a * lo, y = a * hi; *o_lo = x < y ? x : y; *o_hi = x < y ? y : x; }
/* Wave 17: single-precision Z-first 0x42B400 6-plane frustum cull with per-pass cached camV row norms, frustum planes & 32-entry model cn cache (eliminates 4x double sqrt() per entry) */
static int lb_entry_culled(const uint8_t *g, uint32_t obj, uint32_t model) {
    if (!(GM32(g, 0x025F02D8u) & 0x100u)) return 0;
    static struct {
        int valid, ok;
        uint32_t passno;
        float camV[12], rn[3], A560, A564, A568, A56C, A570, A574, K0, K4;
    } lc;
    if (!lc.valid || lc.passno != LB.passno || memcmp(lc.camV, LB.camV, 48) != 0) {
        lc.passno = LB.passno;
        memcpy(lc.camV, LB.camV, 48);
        lc.valid = 1; lc.ok = 0;
        if (rdf(g + 0x008AF004u) == 0.0f) {
            int fin = 1;
            for (int i = 0; i < 3; i++) {
                const float b0 = lc.camV[4 * i], b1 = lc.camV[4 * i + 1], b2 = lc.camV[4 * i + 2], b3 = lc.camV[4 * i + 3];
                if (!lb_finf(b0) || !lb_finf(b1) || !lb_finf(b2) || !lb_finf(b3)) { fin = 0; break; }
                lc.rn[i] = sqrtf(b0 * b0 + b1 * b1 + b2 * b2) * 1.0005f;
            }
            lc.A560 = rdf(g + 0x02670560u); lc.A564 = rdf(g + 0x02670564u);
            lc.A568 = rdf(g + 0x02670568u); lc.A56C = rdf(g + 0x0267056Cu);
            lc.A570 = rdf(g + 0x02670570u); lc.A574 = rdf(g + 0x02670574u);
            lc.K0 = rdf(g + 0x02670300u); lc.K4 = rdf(g + 0x02670304u);
            if (fin && lb_finf(lc.A560) && lb_finf(lc.A564) && lb_finf(lc.A568) && lb_finf(lc.A56C) &&
                lb_finf(lc.A570) && lb_finf(lc.A574) && lb_finf(lc.K0) && lb_finf(lc.K4)) lc.ok = 1;
        }
    }
    if (!lc.ok) return 0;
    const float rf = rdf(g + model + 0x20u);
    if (!(rf > 0.0f) || !lb_finf(rf)) return 0;
    const float P0 = rdf(g + obj + 8u), P1 = rdf(g + obj + 0x0Cu), P2 = rdf(g + obj + 0x10u);
    if (!lb_finf(P0) || !lb_finf(P1) || !lb_finf(P2)) return 0;
    static struct { uint32_t m, r0, r1, r2; float cn; } lcn[32];
    const uint32_t r0 = GM32(g, model + 0x14u), r1 = GM32(g, model + 0x18u), r2 = GM32(g, model + 0x1Cu);
    const unsigned cs = ((model >> 4) * 2654435761u) >> 27;
    float cn;
    if (__builtin_expect(lcn[cs].m == model && lcn[cs].r0 == r0 && lcn[cs].r1 == r1 && lcn[cs].r2 == r2, 1)) {
        cn = lcn[cs].cn;
    } else {
        const float c0 = rdf(g + model + 0x14u), c1 = rdf(g + model + 0x18u), c2 = rdf(g + model + 0x1Cu);
        if (!lb_finf(c0) || !lb_finf(c1) || !lb_finf(c2)) return 0;
        cn = sqrtf(c0 * c0 + c1 * c1 + c2 * c2);
        lcn[cs].m = model; lcn[cs].r0 = r0; lcn[cs].r1 = r1; lcn[cs].r2 = r2; lcn[cs].cn = cn;
    }
#define LB_PR_GT(a_lo, b_hi, ma, mb) ((a_lo) - (b_hi) > 1e-4f * ((ma) + (mb)) + 1e-20f)
    /* Z planes FIRST */
    const float z0 = lc.camV[8] * P0, z1 = lc.camV[9] * P1, z2 = lc.camV[10] * P2, z3 = lc.camV[11];
    const float zt = z0 + z1 + z2 + z3;
    const float zB = lc.rn[2] * cn;
    const float zm = 1e-4f * (__builtin_fabsf(z0) + __builtin_fabsf(z1) + __builtin_fabsf(z2) + __builtin_fabsf(z3) + zB) + 1e-20f;
    const float zlo = zt - zB - zm, zhi = zt + zB + zm;
    const float md = 1e-4f * (rf + __builtin_fabsf(zlo) + __builtin_fabsf(zhi));
    const float dl = rf - zhi - md, dh = rf - zlo + md, tl = -zhi - rf - md;
    if (LB_PR_GT(lc.A564, dh, __builtin_fabsf(lc.A564), __builtin_fabsf(dh))) return 1;
    if (LB_PR_GT(tl, lc.A560, __builtin_fabsf(tl), __builtin_fabsf(lc.A560))) return 1;
    /* X planes SECOND */
    const float x0 = lc.camV[0] * P0, x1 = lc.camV[1] * P1, x2 = lc.camV[2] * P2, x3 = lc.camV[3];
    const float xt = x0 + x1 + x2 + x3;
    const float xB = lc.rn[0] * cn;
    const float xm = 1e-4f * (__builtin_fabsf(x0) + __builtin_fabsf(x1) + __builtin_fabsf(x2) + __builtin_fabsf(x3) + xB) + 1e-20f;
    const float xlo = xt - xB - xm, xhi = xt + xB + xm;
    float pl, ph, al, ah, ql, qh, bl, bh;
    lb_pmulf(lc.K0, xlo - rf, xhi - rf, &pl, &ph); lb_pmulf(lc.A568, dl, dh, &al, &ah);
    if (LB_PR_GT(pl, ah, __builtin_fabsf(pl), __builtin_fabsf(ah))) return 1;
    lb_pmulf(lc.K0, xlo + rf, xhi + rf, &ql, &qh); lb_pmulf(lc.A56C, dl, dh, &bl, &bh);
    if (LB_PR_GT(bl, qh, __builtin_fabsf(bl), __builtin_fabsf(qh))) return 1;
    /* Y planes THIRD */
    const float y0 = lc.camV[4] * P0, y1 = lc.camV[5] * P1, y2 = lc.camV[6] * P2, y3 = lc.camV[7];
    const float yt = y0 + y1 + y2 + y3;
    const float yB = lc.rn[1] * cn;
    const float ym = 1e-4f * (__builtin_fabsf(y0) + __builtin_fabsf(y1) + __builtin_fabsf(y2) + __builtin_fabsf(y3) + yB) + 1e-20f;
    const float ylo = yt - yB - ym, yhi = yt + yB + ym;
    float ul, uh, cl, ch, wl, wh, el, eh;
    lb_pmulf(lc.K4, ylo + rf, yhi + rf, &ul, &uh); lb_pmulf(lc.A570, dl, dh, &cl, &ch);
    if (LB_PR_GT(ul, ch, __builtin_fabsf(ul), __builtin_fabsf(ch))) return 1;
    lb_pmulf(lc.K4, ylo - rf, yhi - rf, &wl, &wh); lb_pmulf(lc.A574, dl, dh, &el, &eh);
    if (LB_PR_GT(el, wh, __builtin_fabsf(el), __builtin_fabsf(wh))) return 1;
#undef LB_PR_GT
    (void)ph; (void)al; (void)ql; (void)bh; (void)uh; (void)cl; (void)wl; (void)eh;
    return 0;
}
static int lb_slot_claim(const uint8_t *g) {
    const unsigned ns = lb_nslots(g);
    for (unsigned k = 0; k < ns; k++) if (!LB.slot_ent[k]) return (int)k;
    int best = -1;
    uint32_t oldest = 0u;
    for (unsigned k = 0; k < ns; k++) {
        lb_ent *se = LB.slot_ent[k];
        if (!se || se == LB.cur) continue;
        if (LB.passno > se->next_pass + 20u) {
            const uint32_t age = LB.passno - se->next_pass;
            if (best < 0 || age > oldest) { best = (int)k; oldest = age; }
        }
    }
    if (best >= 0) { LB.slot_ent[best]->state = LBS_NEW; LB.slot_ent[best] = NULL; lb_samp_trim((unsigned)best); }
    return best;
}
static int lb_entry_(void *s, uint8_t *g, uint32_t col, int32_t i, int32_t n) {
    (void)s; (void)n;
    if (!col) { if (LB.cur) { if (sa2v_d3d9_lbk_tap == lb_vtap) {
                const int sel = (int16_t)gc_rd16(g + 0x01A5A3F0u) > 0; const int f8 = (GM32(g, (LB.cur->col & ~3u) + 0x1Cu) & 0x8000u) != 0; LB.v_sel[f8][sel]++;
                LB.cur = NULL; sa2v_d3d9_lbk_tap = NULL; } else if (sa2v_d3d9_lbk_tap == lb_shlearn_tap) { LB.cur = NULL; sa2v_d3d9_lbk_tap = NULL; } else if (sa2v_d3d9_lbk_tap == lb_gtap) lb_gchk_end(); else lb_sample_end(g); } return 0; }
    if (!LB.d) return 0;
    const unsigned pass = g[0x025EFEE0u] & 3u; const uint32_t fl = GM32(g, col + 0x1Cu), obj = GM32(g, col + 0x10u), model = GM32(g, obj + 4u);
    if (pass == 2u) {                                                 /* nl_walk=2 + rv1215c order-preserving translucent bake */
        if (n > 1 && GM32(g, 0x01A5A2D8u) && i != LB.last[lb_class(fl)] && model &&
            (!gc_rd16(g + model + 0x12u) || (sa2v_land_bake == 1 && i != n - 1 && !(fl & 0x400000u) && lb_entry_culled(g, obj, model)))) {
            LB.p2_skipped++;
            return 1;
        }
        if (sa2v_land_bake == 1 && sa2v_rv2n && GM32(g, 0x01A5A2D8u) && !(fl & 0x400000u) && model && i != n - 1 && i != LB.last[lb_class(fl)]) {
            lb_ent *e = lb_find(col | 1u | (lb_mode(g) & 2u), 1);
            if (e && e->state == LBS_BAKED && e->obj == obj && e->model == model && e->mode == lb_mode(g) &&
                !(e->geo & 1u) && !lb_p2_shadowed(g, col) && p2_v2_ready) {
                if (p2_span_n + e->nd > LB_MAXD) lb_p2_flush();
                if (p2_span_n + e->nd <= LB_MAXD) {
                    for (unsigned k = 0; k < e->nd; k++) p2_span[p2_span_n++] = (uint16_t)(e->d0 + k);
                    p2_baked_ent++; p2_baked_dr += e->nd;
                    if ((int16_t)gc_rd16(g + 0x01A5A3ECu) > 0) gc_wr16(g + 0x01A5A3F0u, 0);
                    return 1;
                }
            }
            lb_p2_flush();
            if (e && e->state != LBS_REJ && e->state != LBS_BAKED) {
                if (e->state == LBS_NEW) {
                    if (!lb_tap_budget_full(g)) {
                        const int k = lb_slot_claim(g);
                        if (k >= 0) {
                            LB.slot_ent[k] = e; e->slot = (uint8_t)k; e->obj = obj; e->model = model;
                            LB.cur = e; LB.cur_di = 0; LB.cur_bad = 0; LB.cur_mode = lb_mode(g); LB.cur_sh = lb_p2_shadowed(g, col);
                            lb_pass_taps++; lb_tap_t0 = lb_now();
                            lb_tap_arm();
    /* Wave 68A: force GC state-8 (texture) dirty before each prebake draw so l3_list_live always calls l3_st8
     * even when consecutive entries share v or animate texlist[idx] in place (fixes MH LBR_TEX rejects). */
    gc_wr32(g + 0x01934734u, 0xFFFFFFFFu);
                        }
                    }
                } else if (LB.passno >= e->next_pass) {
                    if (lb_tap_budget_full(g) || (e->state == LBS_S2 && lb_bake_budget_full(g))) { e->next_pass = LB.passno + 1u; return 0; }
                    if (e->obj != obj || e->model != model) lb_reject(e, LBR_MODEL);
                    else {
                        LB.cur = e; LB.cur_di = 0; LB.cur_bad = 0; LB.cur_mode = lb_mode(g); LB.cur_sh = lb_shadowed(g, col);
                        lb_pass_taps++; lb_tap_t0 = lb_now();
                        lb_tap_arm();
    /* Wave 68A: force GC state-8 (texture) dirty before each prebake draw so l3_list_live always calls l3_st8
     * even when consecutive entries share v or animate texlist[idx] in place (fixes MH LBR_TEX rejects). */
    gc_wr32(g + 0x01934734u, 0xFFFFFFFFu);
                    }
                }
            }
            return 0;
        }
        lb_p2_flush();
        return 0;
    }
    if (pass != 1u) return 0;
    if (LB.mark[i]) { if ((int16_t)gc_rd16(g + 0x01A5A3ECu) > 0) gc_wr16(g + 0x01A5A3F0u, 0); return 1; }   /* drawn from the bake; 0x495EB0's count word as it leaves it for an entry no caster reaches */
    /* rv1213z + rv1214b: in pass 1 (opaque only), skip GC models with 0 opaque mesh sets OR provably frustum-culled by 0x42B400 (eliminates 44/65 wasted land walks on Pumpkin Hill!) */
    if (n > 1 && i != n - 1 && i != LB.last[lb_class(fl)] && GM32(g, 0x01A5A2D8u) && !(fl & 0x400000u) && model &&
        (!gc_rd16(g + model + 0x10u) || (sa2v_land_bake == 1 && lb_entry_culled(g, obj, model)))) {
        if ((int16_t)gc_rd16(g + 0x01A5A3ECu) > 0) gc_wr16(g + 0x01A5A3F0u, 0);
        return 1;
    }
    LB.ent_stock++;
    if (!GM32(g, 0x01A5A2D8u) || (fl & 0x400000u) || !model) { LB.not_lit++; return 0; }
    lb_ent *e = lb_find(col | (lb_mode(g) & 2u), 1); if (!e) return 0;
    if (e->state == LBS_REJ) return 0;
    if (e->state == LBS_BAKED) { if (sa2v_land_bake == 2 && e->mode == lb_mode(g)) { LB.cur_sh = lb_shadowed(g, col); LB.cur = e; LB.cur_di = 0; sa2v_d3d9_lbk_tap = lb_vtap; }
                                 else if (e == LB.gchk && sa2v_land_bake == 1) { LB.cur = e; LB.cur_di = 0; LB.gchk_badcur = 0; sa2v_d3d9_lbk_tap = lb_gtap; }
                                 else if (sa2v_land_bake == 1 && lb_shadowed(g, col) && !LB.sh_pair[lb_modei(lb_mode(g))][0] && LB.base_pair[lb_modei(lb_mode(g))][0]) { LB.cur_mode = lb_mode(g); LB.cur = e; sa2v_d3d9_lbk_tap = lb_shlearn_tap; }
        return 0; }
#if !defined(__arm__)
    { static int dl = -1; if (dl < 0) dl = getenv("SA2V_LBK_DELAY") ? atoi(getenv("SA2V_LBK_DELAY")) : 0; if (e->state == LBS_NEW && (int)LB.passno < dl) return 0; }   /* host diag (ce60-soland): no new sample before pass N */
#endif
    if (e->state == LBS_NEW) { if (lb_tap_budget_full(g)) return 0; const int k = lb_slot_claim(g); if (k < 0) { LB.no_slot++; return 0; } LB.slot_ent[k] = e; e->slot = (uint8_t)k; e->obj = obj; e->model = model; }
    else { if (LB.passno < e->next_pass) return 0; if (lb_tap_budget_full(g) || (e->state == LBS_S2 && lb_bake_budget_full(g))) { e->next_pass = LB.passno + 1u; return 0; } if (e->obj != obj || e->model != model) { lb_reject(e, LBR_MODEL); return 0; } }
    LB.cur = e; LB.cur_di = 0; LB.cur_bad = 0; LB.cur_mode = lb_mode(g); LB.cur_sh = lb_shadowed(g, col); if (LB.cur_sh) LB.sh_samples++; lb_pass_taps++; lb_tap_t0 = lb_now(); lb_tap_arm();
    return 0;
}
int sa2v_lbk_line(char *b, int n) {
    extern uint32_t sa2v_lbq_ph[4], sa2v_lbq_ph2[6]; int o = snprintf(b, (size_t)n, "LBK land_bake %d slots %d: passes opaque %llu delayed %llu | entries known %u baked %llu (%llu draws, %llu vertices, %u pools = %llu KB) rejected",
                     sa2v_land_bake, sa2v_lbk_slots, (unsigned long long)LB.passes[1], (unsigned long long)LB.passes[2], LB.ne, (unsigned long long)LB.baked_entries, (unsigned long long)LB.baked_draws_total, (unsigned long long)LB.verts, LB.npool, (unsigned long long)(LB.pool_bytes >> 10));
    for (int k = 1; k < LBR_N; k++) if (LB.rej[k] && o < n) o += snprintf(b + o, (size_t)(n - o), " %s %llu", lbr_name[k], (unsigned long long)LB.rej[k]);
    if (o < n) o += snprintf(b + o, (size_t)(n - o), " | opaque entries: from the bake %llu (%llu draws), stock %llu [not baked yet %llu, a shadow caster reaches %llu, tail / last of class %llu, fog %llu] | delayed skipped %llu baked %llu (%llu dr) | lm_mt %llu (%llu dr) | sets: constants %llu rs %llu samplers %llu textures %llu | batch %.1f us | tables: const blocks %u rs %u ss %u | resets %llu",
                              (unsigned long long)LB.ent_baked_drawn, (unsigned long long)LB.draws_baked, (unsigned long long)LB.ent_stock, (unsigned long long)LB.ent_unbaked, (unsigned long long)LB.ent_shadow, (unsigned long long)LB.ent_tail, (unsigned long long)LB.ent_fog,
                              (unsigned long long)LB.p2_skipped, (unsigned long long)p2_baked_ent, (unsigned long long)p2_baked_dr, (unsigned long long)lb_lm_runs, (unsigned long long)lb_lm_draws, LB.c_sets, LB.rs_sets, LB.ss_sets, LB.tex_sets, LB.n_batch ? (double)LB.us_batch / (double)LB.n_batch : 0.0, LB.ncb, LB.nrsb, LB.nssb, (unsigned long long)LB.resets);
    if (o < n) o += snprintf(b + o, (size_t)(n - o), " (why: first %llu device/destroyed %llu level %llu list %llu) | destroy hits %llu, samples restarted %llu, culled samples retried %llu, other pass mode: not drawn %llu, samples retried %llu",
                              (unsigned long long)LB.rs_why[0], (unsigned long long)LB.rs_why[1], (unsigned long long)LB.rs_why[2], (unsigned long long)LB.rs_why[3], (unsigned long long)LB.destroy_hits, (unsigned long long)LB.destroy_slot, (unsigned long long)LB.empty_samples, (unsigned long long)LB.mode_skip, (unsigned long long)LB.mode_retry);
    { unsigned long long sm = 0; for (unsigned k = LB_SLOTS; k < LB_SLOTS_MAX; k++) sm += (unsigned long long)LB.samp_cap[k] * sizeof(lb_samp);
      if (o < n) o += snprintf(b + o, (size_t)(n - o), " | slots %d: extra sample memory now %llu KB (sample %u B)", sa2v_lbk_slots, sm >> 10, (unsigned)sizeof(lb_samp)); }
    if (o < n) o += snprintf(b + o, (size_t)(n - o), " | VSEL lit entries: casters selected 0 %llu / >0 %llu; no-light (0x8000) entries: stale selection 0 %llu / >0 %llu",
                              (unsigned long long)LB.v_sel[0][0], (unsigned long long)LB.v_sel[0][1], (unsigned long long)LB.v_sel[1][0], (unsigned long long)LB.v_sel[1][1]);
    { char a[200]; cn_fmt(a, sizeof a, LB.v_rsm); if (o < n) o += snprintf(b + o, (size_t)(n - o), " | VRS states %s", a); }
    if (o < n) o += snprintf(b + o, (size_t)(n - o), " | TEXCHECK baked draws: PS with no sampler %llu, stage 0 not baked %llu | drawn with stage 0 unset/empty %llu (must be 0)", (unsigned long long)LB.bk_nosamp, (unsigned long long)LB.bk_notex, (unsigned long long)LB.dr_notex);
    if (o < n) o += snprintf(b + o, (size_t)(n - o), " | SHADOW pairs m0 %u/%u -> %u/%u m1 %u/%u -> %u/%u | reached entries drawn from the bake %llu, kept stock (pair unknown) %llu | shadowed samples %llu: c155 = count bad %llu of %llu, projector = caster x E max rel dev %.3g (last bad c155 %.3f count %d)",
        LB.base_pair[0][0], LB.base_pair[0][1], LB.sh_pair[0][0], LB.sh_pair[0][1], LB.base_pair[1][0], LB.base_pair[1][1], LB.sh_pair[1][0], LB.sh_pair[1][1], (unsigned long long)LB.sh_drawn, (unsigned long long)LB.sh_nopair,
        (unsigned long long)LB.sh_samples, (unsigned long long)LB.sh_bad155, (unsigned long long)LB.sh_cmp, LB.sh_dev, LB.sh_c155, LB.sh_n);
    { unsigned h[5] = {0}; for (unsigned i = 0; i < LB_ENT; i++) if (LB.e[i].col) h[LB.e[i].state < 5 ? LB.e[i].state : 4]++;
      if (o < n) o += snprintf(b + o, (size_t)(n - o), " | STATES new %u s1 %u s2 %u baked %u rejected %u | no slot %llu, no GC path / fog / no model %llu | BAKEPH us classify %u copy %u transform %u put %u shader-parse %u | CLS head %u consts %u intern_cb %u rs_ss %u intern_rs %u", h[0], h[1], h[2], h[3], h[4], (unsigned long long)LB.no_slot, (unsigned long long)LB.not_lit, sa2v_lbq_ph[0], sa2v_lbq_ph[1], sa2v_lbq_ph[2], sa2v_lbq_ph[3], sa2v_lb_sh_miss, sa2v_lbq_ph2[0], sa2v_lbq_ph2[1], sa2v_lbq_ph2[2], sa2v_lbq_ph2[3], sa2v_lbq_ph2[4]); }
    if (o < n) o += snprintf(b + o, (size_t)(n - o), " | GEOM key %d: sample mismatches %llu (vb %llu off %llu stride %llu decl %llu prim %llu start %llu count %llu), content-equal accepted %llu, retries %llu, bake re-hash bad %llu | geo entries %u, re-checks %llu (%llu draws, culled %llu) drift %llu (must be 0)",
                              sa2v_lbk_geo, (unsigned long long)LB.geo_n, (unsigned long long)LB.geo_f[0], (unsigned long long)LB.geo_f[1], (unsigned long long)LB.geo_f[2], (unsigned long long)LB.geo_f[3], (unsigned long long)LB.geo_f[4], (unsigned long long)LB.geo_f[5], (unsigned long long)LB.geo_f[6],
                              (unsigned long long)LB.geo_same, (unsigned long long)LB.geo_retry, (unsigned long long)LB.geo_rehash_bad, LB.ngeo, (unsigned long long)LB.gchk_n, (unsigned long long)LB.gchk_draws, (unsigned long long)LB.gchk_skip, (unsigned long long)LB.gchk_bad);
    if (o < n) o += snprintf(b + o, (size_t)(n - o), " | FIX key %d: mode restarts %llu, texture restarts %llu, geometry restarts %llu (entries baked after one %llu)", sa2v_lbk_fix, (unsigned long long)lb_fix_remode, (unsigned long long)lb_fix_retex, (unsigned long long)lb_fix_regeo, (unsigned long long)lb_fix_regeo_ok);
    { char a[200], c[200]; cn_fmt(a, sizeof a, lb_inh_v); cn_fmt(c, sizeof c, lb_inh_p); if (o < n) o += snprintf(b + o, (size_t)(n - o), " | INHERITED by baked draws: VS c %s PS c %s | UVCAM rows kept static %llu", a, c, (unsigned long long)lb_uvcam); }
    for (unsigned k = 0; k < LB.ngeo_ex && o < n; k++) o += snprintf(b + o, (size_t)(n - o), " | GEOX %s", LB.geo_ex[k]);
    for (unsigned k = 0; k < LB.nvseq && o < n; k++) o += snprintf(b + o, (size_t)(n - o), " | VSEQ %s", LB.vseq[k]);
    for (unsigned k = 0; k < LB.nvbad && o < n; k++) o += snprintf(b + o, (size_t)(n - o), " | VBAD %s", LB.vbad[k]);
    if (sa2v_land_bake == 2 && o < n) { char a[200], c[200]; cn_fmt(a, sizeof a, LB.v_badreg); cn_fmt(c, sizeof c, LB.v_badpreg);
        o += snprintf(b + o, (size_t)(n - o), " | VERIFY draws %llu: static constant mismatches beyond 1e-4 %llu (VS c %s| PS c %s), bit-level only %llu, textures %llu, render states %llu, sequence %llu, extra draws %llu, camera rows compared %llu max abs dev %.6g | geo checked %llu geo bad %llu",
                      (unsigned long long)LB.v_draws, (unsigned long long)LB.v_creg_bad, a, c, (unsigned long long)LB.v_creg_bits, (unsigned long long)LB.v_tex_bad, (unsigned long long)LB.v_rs_bad, (unsigned long long)LB.v_seq_bad, (unsigned long long)LB.v_seq_n, (unsigned long long)LB.v_cam_n, LB.v_cam_max, (unsigned long long)LB.v_geo_n, (unsigned long long)LB.v_geo_bad); }
    return o;
}
#if !defined(__arm__)
/* host-only diagnostics (CE60 landfix): SA2V_LBK_TRACE=P0-P1 prints, for every entry of LandTable passes P0..P1 that was NOT served from the bake, why */
static unsigned lbt_p0 = 1u, lbt_p1 = 0u, lbt_def, lbt_stock, lbt_pass_seen; static int lbt_init;
static int lbt_in(void) { if (!lbt_init) { lbt_init = 1; const char *e = getenv("SA2V_LBK_TRACE"); if (e) { unsigned a = 0, b = 0; if (sscanf(e, "%u-%u", &a, &b) == 2) { lbt_p0 = a; lbt_p1 = b; } else { lbt_p0 = 0; lbt_p1 = 0xFFFFFFFFu; } } }
    return LB.passno >= lbt_p0 && LB.passno <= lbt_p1; }
#define LBT_TICK(g) rd32((g) + 0x0174B03Cu)
#endif
/* ================================================================ 0x492970 (LandTable) hooks ================================================================ */
typedef struct { lb_ent *e; uint32_t col, obj, center_addr, radius_addr, ebp_addr; uint8_t shd; } lb_lt_item;
#define LB_LT_MAX 1024u
static lb_lt_item lb_lt_q[LB_LT_MAX];
static unsigned lb_lt_n;
static unsigned lb_lt_bakes_pass;

void sa2v_lbk_lt_begin(void *s, uint8_t *g, uint32_t lt_key) {
#if !defined(__arm__)
    if (lbt_pass_seen && lbt_in()) { char l[160]; snprintf(l, sizeof l, "LBKP pass %u tick %u baked-served %u stock %u", LB.passno, LBT_TICK(g), lbt_def, lbt_stock); lbk_out(l); }
    lbt_def = lbt_stock = 0; lbt_pass_seen = 1;
    if (getenv("SA2V_LBK_REPORT") && (LB.passno & 255u) == 255u) { char l[3000]; sa2v_lbk_line(l, sizeof l); lbk_out(l); if (sa2v_land_bake == 2) sa2v_lbk_vlines(lbk_out); }
#endif
    lb_lt_n = 0; lb_lt_on = 0; lb_lt_bakes_pass = 0; lb_pass_budget_reset();
    if (sa2v_land_bake != 1 && sa2v_land_bake != 2) return;
    if (!lb_alloc()) return;
    LB.passes[1]++; LB.passno++;
    const uint32_t cur_lvl = rd32(g + 0x01934B70u) & 0xFFFFu;
    if (!LB.have_key || LB.devgen != sa2v_d3d9_lbk_devgen() || LB.level != cur_lvl || LB.list_key != lt_key) {
        const int dev = LB.have_key && LB.devgen != sa2v_d3d9_lbk_devgen();
        LB.rs_why[!LB.have_key ? 0 : dev ? 1 : LB.level != cur_lvl ? 2 : 3]++;
        if (dev) { for (unsigned k = 0; k < LB_POOLS; k++) LB.pool[k] = 0; LB.npool = 0; }
        lb_reset(g);
        LB.list_key = lt_key;
    }
    if (LB.rs_pending) { LB.rs_pending = 0; LB.rs_why[1]++; lb_reset(g); LB.list_key = lt_key; }
    LB.p24 = lb_pc24(s); LB.g = g;
    memcpy(LB.camV, g + GM32(g, 0x01A557FCu), 48);
    if (sa2v_land_bake == 2) lb_cam_rows(g, LB.camV, LB.p24, LB.cam_e);
    lb_gchk_pick();
    if (lb_ndt) lb_dtex_refresh(g);
    lb_lt_on = 1;
}

/* Pure-opaque fast defer BEFORE translate/rotate/lights/draw: returns 1 to skip the entire entry */
int sa2v_lbk_lt_defer_fast(uint8_t *g, uint32_t col, uint32_t obj, uint32_t model, uint32_t flags, uint32_t center_addr, uint32_t radius_addr, uint32_t ebp_addr) { extern uint32_t sa2v_lbq[12];   /* LBKQ diag (ce60 12-09): why entries stay stock, per pass */
    if (!lb_lt_on || sa2v_land_bake != 1 || !model || (flags & 0x400000u) || lb_lt_n >= LB_LT_MAX) { sa2v_lbq[lb_lt_n >= LB_LT_MAX ? 1 : 2]++; return 0; }
    const uint32_t eff_mode = (flags & 0x400000u) ? (lb_mode(g) & ~2u) : lb_mode(g);
    lb_ent *e = lb_find(col | (eff_mode & 2u), 0);
    if (!e || e->state != LBS_BAKED) { sa2v_lbq[!e ? 3 : 4 + (e->state < 5 ? e->state : 4)]++; return 0; }
    if (e->obj != obj || e->model != model) { sa2v_lbq[9]++; return 0; }
    if (__builtin_expect(e->geo & 1u, 0) && (e == LB.gchk || !sa2v_lbk_geo)) { sa2v_lbq[10]++; return 0; }   /* land_bake_geo: the re-checked entry runs stock this pass (sa2v_lbk_lt_opaque_enter arms lb_gtap); key off: geo entries stay stock */
    if (e->mode != eff_mode) { LB.mode_skip++; sa2v_lbq[11]++; return 0; }
    int shm = 0;
    if (lb_shadowed_at(g, flags, center_addr, radius_addr)) {
        const int mi = lb_modei(e->mode);
        if (!LB.sh_pair[mi][0] || sa2v_lbk_noshadow) { LB.ent_shadow++; if (!LB.sh_pair[mi][0]) LB.sh_nopair++; sa2v_lbq[0]++; return 0; }
        shm = 1;
    }
#if !defined(__arm__)
    lbt_def++;
#endif
    lb_lt_item *it = &lb_lt_q[lb_lt_n++];
    it->e = e; it->col = col; it->obj = obj; it->center_addr = center_addr; it->radius_addr = radius_addr; it->ebp_addr = ebp_addr; it->shd = (uint8_t)shm;
    if ((int16_t)gc_rd16(g + 0x01A5A3ECu) > 0) gc_wr16(g + 0x01A5A3F0u, 0);
    return 1;
}

#if !defined(__arm__)
static uint32_t lbt_texcol;
static void lbt_textap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *gd) {   /* host diag SA2V_LBK_TEXT=col: what the texture of each stock draw comes from */
    const uint8_t *g = LB.g; const uint32_t tx = rd32(g + 0x01A55840u) - 4u, tl = rd32(g + rd32(g + 0x02670544u) + 0x20u);
    char l[300]; snprintf(l, sizeof l, "LBKTX pass %u tick %u col %08x kind %d count %u tex0 %u | tx %08x w %08x texlist %08x tl.tex %08x n %u | tx+0C %08x", LB.passno, rd32(g + 0x0174B03Cu), lbt_texcol, kind, gd->prim_count, st->tex[0],
                          tx, rd32(g + 0x01934868u), tl, rd32(g + tl), rd32(g + tl + 4u), rd32(g + tx + 0x0Cu));
    lbk_out(l);
}
#endif
/* Right before opaque draw (after translucent queue if any): defers if baked, else arms sampler */
static int lb_lt_opaque_enter_(uint8_t *g, uint32_t col, uint32_t obj, uint32_t model, uint32_t flags, uint32_t center_addr, uint32_t radius_addr, uint32_t ebp_addr);
/* ce60-mbake: the entry's land-bake state for the model bake's mbake_land (as lb_entry does for the nlwalk path) */
int sa2v_lbk_lt_opaque_enter(uint8_t *g, uint32_t col, uint32_t obj, uint32_t model, uint32_t flags, uint32_t center_addr, uint32_t radius_addr, uint32_t ebp_addr) {
    sa2v_lbk_cur_st = 0xFFu;
    const int r = lb_lt_opaque_enter_(g, col, obj, model, flags, center_addr, radius_addr, ebp_addr);
    if (!r && lb_lt_on) { if (!model) sa2v_lbk_cur_st = 0xFEu; else { const uint32_t em_ = (flags & 0x400000u) ? (lb_mode(g) & ~2u) : lb_mode(g); const lb_ent *e = LB.d ? lb_find(col | (em_ & 2u), 0) : NULL; sa2v_lbk_cur_st = e ? e->state : 0xFFu; } }
    return r;
}
static int lb_lt_opaque_enter_(uint8_t *g, uint32_t col, uint32_t obj, uint32_t model, uint32_t flags, uint32_t center_addr, uint32_t radius_addr, uint32_t ebp_addr) {
    if (!lb_lt_on) return 0;
    if (sa2v_lbk_lt_defer_fast(g, col, obj, model, flags, center_addr, radius_addr, ebp_addr)) return 1;
    LB.ent_stock++;
#if !defined(__arm__)
    lbt_stock++;
    if (lbt_in()) { const lb_ent *te = lb_find(col, 0); const int sh = (flags & 0x400000u) || !model ? -1 : lb_shadowed_at(g, flags, center_addr, radius_addr); char l[400];
        snprintf(l, sizeof l, "LBKT pass %u tick %u kind%d col %08x fl %08x model %08x ent %s state %d why %s mode %u/%u shadowed %d pair %u next %u nd %u slotbusy %d", LB.passno, LBT_TICK(g), ebp_addr ? 1 : 0, col, flags, model,
                 te ? "known" : "NEW", te ? (int)te->state : -1, te && te->state == LBS_REJ ? lbr_name[te->why] : "-", te ? te->mode : 0u, lb_mode(g), sh, LB.sh_pair[lb_modei(lb_mode(g))][0] ? 1u : 0u,
                 te ? te->next_pass : 0u, te ? (unsigned)te->nd : 0u, (int)(LB.cur != NULL)); lbk_out(l); }
#endif
#if !defined(__arm__)
    { static uint32_t tc = 1u; if (tc == 1u) tc = getenv("SA2V_LBK_TEXT") ? (uint32_t)strtoul(getenv("SA2V_LBK_TEXT"), NULL, 16) : 0u;
      if (tc && col == tc && !LB.cur) { LB.g = g; sa2v_d3d9_lbk_tap = lbt_textap; lbt_texcol = col; } }
#endif
    if (!model || (flags & 0x400000u)) { LB.not_lit++; return 0; }
    const uint32_t eff_mode = (flags & 0x400000u) ? (lb_mode(g) & ~2u) : lb_mode(g);
    lb_ent *e = lb_find(col | (eff_mode & 2u), 1); if (!e) return 0;
    if (e->state == LBS_REJ) return 0;
    const int shd = lb_shadowed_at(g, flags, center_addr, radius_addr);
    if (e->state == LBS_BAKED) {
        if (sa2v_land_bake == 2 && e->mode == eff_mode) { LB.cur_sh = shd; LB.cur = e; LB.cur_di = 0; sa2v_d3d9_lbk_tap = lb_vtap; }
        else if (e == LB.gchk && sa2v_land_bake == 1) { LB.cur = e; LB.cur_di = 0; LB.gchk_badcur = 0; sa2v_d3d9_lbk_tap = lb_gtap; }
        else if (sa2v_land_bake == 1 && shd && !LB.sh_pair[lb_modei(eff_mode)][0] && LB.base_pair[lb_modei(eff_mode)][0]) {
            LB.cur_mode = eff_mode; LB.cur = e; sa2v_d3d9_lbk_tap = lb_shlearn_tap;
        }
        return 0;
    }
    if (e->state == LBS_NEW) {
        if (lb_tap_budget_full(g)) return 0;
        const int k = lb_slot_claim(g);
        if (k < 0) { LB.no_slot++; return 0; }
        LB.slot_ent[k] = e; e->slot = (uint8_t)k; e->obj = obj; e->model = model;
    } else {
        if (LB.passno < e->next_pass) return 0;
        if (lb_tap_budget_full(g) || (e->state == LBS_S2 && lb_bake_budget_full(g))) { e->next_pass = LB.passno + 1u; return 0; }
        if (e->obj != obj || e->model != model) { lb_reject(e, LBR_MODEL); return 0; }
    }
    LB.cur = e; LB.cur_di = 0; LB.cur_bad = 0; LB.cur_mode = eff_mode; LB.cur_sh = shd;
    if (LB.cur_sh) LB.sh_samples++;
    lb_pass_taps++; lb_tap_t0 = lb_now();
    lb_tap_arm();
    /* Wave 68A: force GC state-8 (texture) dirty before each prebake draw so l3_list_live always calls l3_st8
     * even when consecutive entries share v or animate texlist[idx] in place (fixes MH LBR_TEX rejects). */
    gc_wr32(g + 0x01934734u, 0xFFFFFFFFu);
    return 0;
}

void sa2v_lbk_lt_opaque_leave(uint8_t *g) {
#if !defined(__arm__)
    if (sa2v_d3d9_lbk_tap == lbt_textap) { sa2v_d3d9_lbk_tap = NULL; return; }
#endif
    if (!LB.cur) return;
    if (sa2v_d3d9_lbk_tap == lb_vtap || sa2v_d3d9_lbk_tap == lb_shlearn_tap) {
        LB.cur = NULL; sa2v_d3d9_lbk_tap = NULL;
    } else if (sa2v_d3d9_lbk_tap == lb_gtap) { lb_gchk_end();
    } else {
        lb_sample_end(g);
    }
}

static int lb_caster_sig_lt(const uint8_t *g, const lb_lt_item *it, uint64_t *sig_out) {
    const int32_t nc = (int16_t)gc_rd16(g + 0x01A5A3ECu);
    if (nc <= 0) { *sig_out = 0; return 1; }
    if (nc > 255) return 0;
    const int use_ff0 = (it->ebp_addr != 0u) && (GM32(g, 0x01A5A3E8u) != 0u);
    const float y1 = use_ff0 ? (rdf(g + it->ebp_addr + 0x10u) + rdf(g + 0x0171670Cu) + 1.0f) : 0.0f;
    const float y0 = use_ff0 ? (rdf(g + it->ebp_addr + 0x0Cu) - 1.0f) : 0.0f;
    if (use_ff0 && (y1 != y1 || y0 != y0)) return 0;
    const float cx = rdf(g + it->center_addr), cy = rdf(g + it->center_addr + 4u), cz = rdf(g + it->center_addr + 8u);
    const float ro = rdf(g + it->radius_addr);
    uint64_t sig = 0; unsigned nsel = 0;
    for (int32_t k = 0; k < nc; k++) {
        const uint8_t *c = g + 0x019ED3F8u + 0x20u * (uint32_t)k;
        if (!c[0]) continue;
        if (use_ff0) {
            const float cy_ = rdf(c + 8u);
            const float d1 = y1 - cy_, d0 = cy_ - y0;
            if (d1 != d1 || d0 != d0 || (d1 >= -0.05f && d1 <= 0.05f) || (d0 >= -0.05f && d0 <= 0.05f)) return 0;
            if (d1 < 0.0f || d0 < 0.0f) continue;
        }
        const float dx = rdf(c + 4u) - cx, dy = rdf(c + 8u) - cy, dz = rdf(c + 12u) - cz;
        const float d2 = dx * dx + dy * dy + dz * dz, sum = rdf(c + 16u) + ro;
        const float s_hi = sum + 0.06f, s_lo = sum > 0.06f ? (sum - 0.06f) : 0.0f;
        if (d2 > s_hi * s_hi) continue;
        if (d2 >= s_lo * s_lo) {
            const float diff = sqrtf(d2) - sum;
            if (diff != diff || (diff >= -0.05f && diff <= 0.05f)) return 0;
            if (diff >= 0.0f) continue;
        }
        sig = (sig << 8) | (uint64_t)(k + 1u);
        if (++nsel >= 5u) break;
    }
    *sig_out = sig | ((uint64_t)nsel << 48);
    return 1;
}

/* Wave 42: idle-headroom dry-run pre-bake of unbaked LandTable entries (eliminates LANDBLK transition stutter spikes across all 0x492970 stages) */
static void lb_lt_prebake_one(void *s, uint8_t *g, lb_ent *e, uint32_t col, uint32_t obj, uint32_t model, uint32_t flags, int kind, uint32_t top0, uint32_t mode_now) {
    const uint32_t top1 = top0 + 0x30u;
    memcpy(g + top1, LB.camV, 48u);
    gc_wr32(g + 0x01A557FCu, top1);
    if (kind) {
        gc_regs rm = { GC_SET_EAX | GC_SET_ECX | GC_SET_EDX, top1, col - 0x40u, top1, 0, 0, 0 };
        gc_call(s, 0x00426E40u, &rm, 0, NULL);
    } else {
        const uint32_t ta[3] = { rd32(g + obj + 8u), rd32(g + obj + 0x0Cu), rd32(g + obj + 0x10u) };
        gc_regs rt = { GC_SET_EAX, top1, 0, 0, 0, 0, 0 };
        gc_call(s, 0x00427470u, &rt, 3, ta);
        const uint32_t rz = rd32(g + obj + 0x1Cu);
        if (rz) { gc_regs rr = { GC_SET_EBX, 0, 0, 0, top1, 0, 0 }; gc_call(s, 0x00427680u, &rr, 1, &rz); }
        const uint32_t ry = rd32(g + obj + 0x18u);
        if (ry) { gc_regs rr = { GC_SET_EBX, 0, 0, 0, top1, 0, 0 }; gc_call(s, 0x004275B0u, &rr, 1, &ry); }
        const uint32_t rx = rd32(g + obj + 0x14u);
        if (rx) { gc_regs rr = { GC_SET_EBX, 0, 0, 0, top1, 0, 0 }; gc_call(s, 0x004274E0u, &rr, 1, &rx); }
    }
    LB.cur = e; LB.cur_di = 0; LB.cur_bad = 0; LB.cur_mode = mode_now; LB.cur_sh = 0;
    const uint8_t saved_fog = g[0x025EFFCCu];
    const int nofog = (flags & 0x400000u) != 0u;
    if (nofog) { g[0x025EFFCCu] = 0u; gc_call(s, 0x0042A870u, NULL, 0, NULL); }
    lb_tap_arm();
    /* Wave 68A: force GC state-8 (texture) dirty before each prebake draw so l3_list_live always calls l3_st8
     * even when consecutive entries share v or animate texlist[idx] in place (fixes MH LBR_TEX rejects). */
    gc_wr32(g + 0x01934734u, 0xFFFFFFFFu);
    if (flags & 0x8000u) {
        gc_regs rd = { GC_SET_EBX, 0, 0, 0, model, 0, 0 };
        gc_call(s, 0x0042B5A0u, &rd, 0, NULL);
    } else {
        const uint32_t center_addr = kind ? (col - 0x0Cu) : col;
        const uint32_t radius_addr = kind ? col : (col + 0x0Cu);
        const uint32_t a1[2] = { center_addr, q32l(GM32(g, radius_addr)) };
        gc_regs rl = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, top1, obj + 8u, col };
        gc_call(s, 0x00495EB0u, &rl, 2, a1);
        const uint32_t al[2] = { obj + 8u, obj + 0x14u };
        gc_call(s, 0x00496160u, NULL, 2, al);
        gc_regs rd = { GC_SET_EBX, 0, 0, 0, model, 0, 0 };
        gc_call(s, 0x0042B5A0u, &rd, 0, NULL);
        gc_regs r3 = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, model, obj + 8u, col };
        gc_call(s, 0x00496310u, &r3, 0, NULL);
    }
    lb_sample_end(g);
    if (nofog) { g[0x025EFFCCu] = saved_fog; gc_call(s, 0x0042A870u, NULL, 0, NULL); }
    gc_wr32(g + 0x01A557FCu, top0);
}

static void lb_prebake_restore_fe(uint8_t *g, const sa2v_gfx_state *snap) {
    struct sa2v_d3d9 *d = sa2v_d3d9_lbk_dev();
    const sa2v_gfx_state *st = sa2v_d3d9_lbk_state();
    if (!d || !st || !snap) return;
    for (unsigned r = 0; r < 256u; r++) if (memcmp(st->vsf[r], snap->vsf[r], 16) != 0) sa2v_d3d9_fe_set_consts_host(d, 0, r, snap->vsf[r], 1);
    for (unsigned r = 0; r < 224u; r++) if (memcmp(st->psf[r], snap->psf[r], 16) != 0) sa2v_d3d9_fe_set_consts_host(d, 1, r, snap->psf[r], 1);
    for (unsigned r = 0; r < SA2V_GFX_RS; r++) if (st->rs[r] != snap->rs[r]) sa2v_d3d9_fe_set_rs(d, r, snap->rs[r]);
    for (unsigned t = 0; t < LB_NSTG; t++) {
        for (unsigned q = 0; q < SA2V_GFX_SS_TYPES; q++) if (st->ss[t][q] != snap->ss[t][q]) sa2v_d3d9_fe_set_sampler(d, t, q, snap->ss[t][q]);
        if (st->tex[t] != snap->tex[t]) sa2v_d3d9_fe_set_texture_id(d, t, snap->tex[t]);
    }
    if (st->decl != snap->decl) sa2v_d3d9_fe_set_decl_id(d, snap->decl);
    if (st->stream[0].vb != snap->stream[0].vb || st->stream[0].offset != snap->stream[0].offset || st->stream[0].stride != snap->stream[0].stride)
        sa2v_d3d9_fe_set_stream_id(d, 0, snap->stream[0].vb, snap->stream[0].offset, snap->stream[0].stride);
    if (st->vs != snap->vs) sa2v_d3d9_lbk_set_shader_id(0, snap->vs);
    if (st->ps != snap->ps) sa2v_d3d9_lbk_set_shader_id(1, snap->ps);
    /* audit 1219 (H2): also invalidate the game's device wrapper cache at [0x1A557C0] (decl +0x60, VB +0x64,
     * textures +0xF8..+0x137, samplers +0x138..+0x2F7, render-state force bytes +0x35C..+0x372) so the next
     * guest draw call can never skip a state bind thinking wrapper and device still match. */
    if (g) {
        const uint32_t dev = rd32(g + 0x01A557C0u);
        if (dev >= 0x10000u && dev < 0x0BF00000u) {
            gc_wr32(g + dev + 0x60u, 0xFFFFFFFFu);
            gc_wr32(g + dev + 0x64u, 0xFFFFFFFFu);
            memset(g + dev + 0xF8u, 0xFF, 64u);
            memset(g + dev + 0x138u, 0xFF, 448u);
            memset(g + dev + 0x35Cu, 1, 23u);
        }
        /* Wave 68A: also force all 11 GC state-list cache slots dirty (0x01934714..0x0193473C) so l3_list_live
         * never skips a state bind assuming the host FE still holds the last prebaked model's state. */
        for (unsigned k = 0; k < 11u; k++) gc_wr32(g + 0x01934714u + 4u * k, 0xFFFFFFFFu);
    }
}

static void lb_lt_prebake(void *s, uint8_t *g) {
    const uint32_t prev_pre = sa2v_prev_pre_us;
    sa2v_prev_pre_us = 0u;
    if (sa2v_land_bake != 1 || !LB.d || LB.list_key < 0x10000u) return;
    const uint32_t mode_now = lb_mode(g);
    const unsigned mi = lb_modei(mode_now);
    if (!LB.base_pair[mi][0]) return;
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    const int in_play = lb_in_play(g);
    if (fc < 38u || (!in_play && !lb_gs_ok(g))) return;
    if (in_play && (lb_pass_taps >= 4u || lb_pass_bakes >= 4u || lb_pass_bake_us + lb_pass_tap_us >= 1500u)) return;
    if (LB.npool >= LB_POOLS - 2u || LB.nd >= LB_MAXD - 256u) return;
    if (!sa2v_d3d9_lbk_dev() || !sa2v_d3d9_lbk_state()) return;
    const uint32_t table = LB.list_key;
    const uint32_t alt = rd32(g + 0x01A5A3E4u);
    const int kind = alt != 0u;
    const uint32_t base = alt ? alt : rd32(g + table + 0x10u);
    const int32_t count = (int32_t)(int16_t)(uint16_t)(g[table] | ((uint32_t)g[table + 1u] << 8));
    if (base < 0x10000u || count <= 0 || count > 4096) return;
    const uint32_t first = kind ? (base + 0x40u) : base;
    const uint32_t step = kind ? 0x54u : 0x20u;
    static struct {
        uint32_t gen, table, passes, us_tot, done;
        uint16_t near[64];
        unsigned near_n, near_i;
        float ref[3];
        int ref_ok;
    } pre[2];
    if (pre[mi].gen != v2_gen || pre[mi].table != table) {
        pre[mi].gen = v2_gen; pre[mi].table = table;
        pre[mi].passes = 0u; pre[mi].us_tot = 0u; pre[mi].done = 0u;
        pre[mi].near_n = 0u; pre[mi].near_i = 0u; pre[mi].ref_ok = 0;
    }
    if (pre[mi].done) return;
    const uint64_t t_start = lb_now();
    /* Wave 50/69F: full 32 ms/frame during fade-in (!in_play); cap gameplay prebake at 450 us / 13.5 ms target so it never causes a 4.86 ms spike! */
    uint32_t budget_us = in_play ? 450u : 32000u;
    if (in_play && sa2v_prev_cpu_us) {
        const uint32_t base_cpu = sa2v_prev_cpu_us > prev_pre ? (sa2v_prev_cpu_us - prev_pre) : 0u;
        const uint32_t target = 13500u;
        if (base_cpu + 500u >= target) return;
        const uint32_t headroom = target - base_cpu - 350u;
        const uint32_t allow = (headroom * 4u) / 5u;
        if (allow < 250u) return;
        if (allow < budget_us) budget_us = allow;
    }
    const uint32_t top0 = rd32(g + 0x01A557FCu);
    if (top0 < 0x10000u) return;
    int armed = 0;
    uint16_t saved_ncas = 0u, saved_nsel = 0u;
    uint32_t saved_ctrl = 0u;
    const unsigned ns = lb_nslots(g);
    /* Phase 1: advance in-flight S1/S2 slots for this table (perturb camV on S1 so stationary fade-in finishes in 2 passes, not 3!) */
    for (unsigned k = 0; k < ns; k++) {
        if (lb_now() - t_start >= budget_us || LB.npool >= LB_POOLS - 2u || LB.nd >= LB_MAXD - 256u) break;
        lb_ent *e = LB.slot_ent[k];
        if (!e || (e->state != LBS_S1 && e->state != LBS_S2) || LB.passno < e->next_pass) continue;
        const uint32_t col = e->col & ~3u;
        if (col < first) continue;
        const uint32_t off = col - first;
        const uint32_t idx = kind ? (off / 0x54u) : (off >> 5);
        if (idx >= (uint32_t)count || first + idx * step != col) continue;
        const uint32_t flags = rd32(g + (kind ? (col + 8u) : (col + 0x1Cu)));
        if (flags & 0x400000u) continue;
        const uint32_t eff_mode = mode_now;
        if (e->mode != eff_mode) continue;
        const uint32_t obj = rd32(g + (kind ? (col - 0x10u) : (col + 0x10u)));
        const uint32_t model = obj ? rd32(g + obj + 4u) : 0u;
        if (!(flags & 0x80000000u) || obj != e->obj || model != e->model || !model) continue;
        if (!armed) {
            sa2v_d3d9_lbk_begin();
            memcpy(LB.snap, sa2v_d3d9_lbk_state(), sizeof *LB.snap);
            saved_ncas = gc_rd16(g + 0x01A5A3ECu); saved_nsel = gc_rd16(g + 0x01A5A3F0u); saved_ctrl = rd32(g + 0x025F02D8u);
            gc_wr16(g + 0x01A5A3ECu, 0u); gc_wr16(g + 0x01A5A3F0u, 0u); gc_wr32(g + 0x025F02D8u, saved_ctrl & ~0x100u);
            sa2v_d3d9_lbk_dryrun = 1; lb_prebake_active = 1; armed = 1;
        }
        const int perturb = (e->state == LBS_S1);
        float saved_cam[3] = { LB.camV[3], LB.camV[7], LB.camV[11] };
        if (perturb) { LB.camV[3] += 1.0f; LB.camV[7] += 0.5f; LB.camV[11] += 1.0f; }
        lb_lt_prebake_one(s, g, e, col, obj, model, flags, kind, top0, eff_mode);
        if (perturb) { LB.camV[3] = saved_cam[0]; LB.camV[7] = saved_cam[1]; LB.camV[11] = saved_cam[2]; }
    }
    /* Phase 2: distance-prioritized nearest-64 batch around MainCharObj1[0] (0x01DEA6C0, fallback camera 0x01DCFF0C) */
    float px = 0.0f, py = 0.0f, pz = 0.0f;
    const uint32_t p1 = rd32(g + 0x01DEA6C0u);
    if (p1 >= 0x10000u && p1 < 0x0BF00000u) { px = rdf(g + p1 + 0x14u); py = rdf(g + p1 + 0x18u); pz = rdf(g + p1 + 0x1Cu); }
    else { px = rdf(g + 0x01DCFF0Cu); py = rdf(g + 0x01DCFF10u); pz = rdf(g + 0x01DCFF14u); }
    int need_refill = (pre[mi].near_i >= pre[mi].near_n);
    if (!need_refill && pre[mi].ref_ok) {
        const float dx = px - pre[mi].ref[0], dy = py - pre[mi].ref[1], dz = pz - pre[mi].ref[2];
        if (dx * dx + dy * dy + dz * dz > 300.0f * 300.0f) need_refill = 1;
    }
    int table_exhausted = 0;
    if (need_refill && lb_now() - t_start < budget_us) {
        float best_d2[64];
        unsigned bn = 0u;
        float worst_d2 = -1.0f;
        unsigned worst_k = 0u;
        for (uint32_t i = 0u; i < (uint32_t)count; i++) {
            const uint32_t col = first + i * step;
            const uint32_t flags = rd32(g + (kind ? (col + 8u) : (col + 0x1Cu)));
            if (!(flags & 0x80000000u) || (flags & 0x400000u)) continue;
            const uint32_t obj = rd32(g + (kind ? (col - 0x10u) : (col + 0x10u)));
            const uint32_t model = obj ? rd32(g + obj + 4u) : 0u;
            if (!model || !rd32(g + model + 8u)) continue;
            const uint32_t eff_mbit = (flags & 0x400000u) ? 0u : (mode_now & 2u);
            const lb_ent *ex = lb_find(col | eff_mbit, 0);
            if (ex && ex->state != LBS_NEW) continue;
            const uint32_t ca = kind ? (col - 0x0Cu) : col;
            const float dx = rdf(g + ca) - px, dy = rdf(g + ca + 4u) - py, dz = rdf(g + ca + 8u) - pz;
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (bn < 64u) {
                pre[mi].near[bn] = (uint16_t)i; best_d2[bn] = d2;
                if (d2 > worst_d2) { worst_d2 = d2; worst_k = bn; }
                bn++;
            } else if (d2 < worst_d2) {
                pre[mi].near[worst_k] = (uint16_t)i; best_d2[worst_k] = d2;
                worst_d2 = best_d2[0]; worst_k = 0u;
                for (unsigned q = 1u; q < 64u; q++) if (best_d2[q] > worst_d2) { worst_d2 = best_d2[q]; worst_k = q; }
            }
        }
        /* insertion-sort the <=64 nearest indices by ascending distance */
        for (unsigned a = 1u; a < bn; a++) {
            const uint16_t vi = pre[mi].near[a]; const float vd = best_d2[a];
            unsigned b = a;
            while (b > 0u && best_d2[b - 1u] > vd) { pre[mi].near[b] = pre[mi].near[b - 1u]; best_d2[b] = best_d2[b - 1u]; b--; }
            pre[mi].near[b] = vi; best_d2[b] = vd;
        }
        pre[mi].near_n = bn; pre[mi].near_i = 0u;
        pre[mi].ref[0] = px; pre[mi].ref[1] = py; pre[mi].ref[2] = pz; pre[mi].ref_ok = 1;
        if (bn == 0u) table_exhausted = 1;
    }
    while (pre[mi].near_i < pre[mi].near_n && lb_now() - t_start < budget_us && LB.npool < LB_POOLS - 2u && LB.nd < LB_MAXD - 256u) {
        const uint32_t i = pre[mi].near[pre[mi].near_i++];
        const uint32_t col = first + i * step;
        const uint32_t flags = rd32(g + (kind ? (col + 8u) : (col + 0x1Cu)));
        if (!(flags & 0x80000000u) || (flags & 0x400000u)) continue;
        const uint32_t obj = rd32(g + (kind ? (col - 0x10u) : (col + 0x10u)));
        const uint32_t model = obj ? rd32(g + obj + 4u) : 0u;
        if (!model || !rd32(g + model + 8u)) continue;
        const uint32_t eff_mode = mode_now;
        const uint32_t eff_mbit = eff_mode & 2u;
        lb_ent *e = lb_find(col | eff_mbit, 1);
        if (!e || e->state != LBS_NEW) continue;
        const int sl = lb_slot_claim(g);
        if (sl < 0) { pre[mi].near_i--; break; }
        LB.slot_ent[sl] = e; e->slot = (uint8_t)sl; e->obj = obj; e->model = model;
        if (!armed) {
            sa2v_d3d9_lbk_begin();
            memcpy(LB.snap, sa2v_d3d9_lbk_state(), sizeof *LB.snap);
            saved_ncas = gc_rd16(g + 0x01A5A3ECu); saved_nsel = gc_rd16(g + 0x01A5A3F0u); saved_ctrl = rd32(g + 0x025F02D8u);
            gc_wr16(g + 0x01A5A3ECu, 0u); gc_wr16(g + 0x01A5A3F0u, 0u); gc_wr32(g + 0x025F02D8u, saved_ctrl & ~0x100u);
            sa2v_d3d9_lbk_dryrun = 1; lb_prebake_active = 1; armed = 1;
        }
        lb_lt_prebake_one(s, g, e, col, obj, model, flags, kind, top0, eff_mode);
        /* Wave 50: if first-touch 0xFE just built the VB, immediately re-sample into S1 on the same pass! */
        if (e->state == LBS_NEW && e->krt == 1u && !LB.slot_ent[sl] && lb_now() - t_start < budget_us) {
            LB.slot_ent[sl] = e; e->slot = (uint8_t)sl;
            lb_lt_prebake_one(s, g, e, col, obj, model, flags, kind, top0, eff_mode);
        }
    }
    if (armed) {
        lb_prebake_active = 0;
        sa2v_d3d9_lbk_dryrun = 0;
        lb_tap_clear();
        LB.cur = NULL;
        lb_prebake_restore_fe(g, LB.snap);
        sa2v_d3d9_lbk_begin();
        gc_wr32(g + 0x025F02D8u, saved_ctrl);
        gc_wr16(g + 0x01A5A3ECu, saved_ncas);
        gc_wr16(g + 0x01A5A3F0u, saved_nsel);
        const uint32_t dt_pre = (uint32_t)(lb_now() - t_start);
        sa2v_prev_pre_us = dt_pre;
        pre[mi].passes++;
        pre[mi].us_tot += dt_pre;
    }
    if (table_exhausted) {
        int inflight = 0;
        for (unsigned k = 0; k < ns; k++) {
            lb_ent *e = LB.slot_ent[k];
            if (!e || (e->state != LBS_S1 && e->state != LBS_S2) || e->mode != mode_now) continue;
            const uint32_t col = e->col & ~3u;
            if (col >= first) {
                const uint32_t off = col - first;
                const uint32_t idx = kind ? (off / 0x54u) : (off >> 5);
                if (idx < (uint32_t)count && first + idx * step == col) { inflight = 1; break; }
            }
        }
        if (!inflight) {
            pre[mi].done = 1u;
            for (unsigned k = LB_SLOTS; k < LB_SLOTS_MAX; k++) if (!LB.slot_ent[k]) lb_samp_trim(k);
            LOG("LBKPRE done lvl %u mode %u: table %u entries, baked %llu (%llu draws, %u/%u pools = %llu KB) in %u calm passes (%u ms total)",
                LB.level, mode_now, (unsigned)count, (unsigned long long)LB.baked_entries, (unsigned long long)LB.baked_draws_total,
                LB.npool, LB_POOLS, (unsigned long long)(LB.pool_bytes >> 10), pre[mi].passes, pre[mi].us_tot / 1000u);
        }
    }
}

/* Wave 44: idle-headroom dry-run pre-bake of unbaked LandManager (0x47C2E0) GC-model entries (Pass 1 opaque + Pass 2 translucent) */
static void lb_lm_prebake_one(void *s, uint8_t *g, lb_ent *e, uint32_t col, uint32_t obj, uint32_t model, uint32_t flags, uint32_t top0, uint32_t mode_now) {
    const uint32_t top1 = top0 + 0x30u;
    memcpy(g + top1, LB.camV, 48u);
    gc_wr32(g + 0x01A557FCu, top1);
    {
        const uint32_t xyz[3] = { q32l(GM32(g, obj + 8u)), q32l(GM32(g, obj + 0x0Cu)), q32l(GM32(g, obj + 0x10u)) };
        gc_regs r = { GC_SET_EAX | GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, top1, 0, 0, top1, obj + 8u, col };
        gc_call(s, 0x00427470u, &r, 3, xyz);
        const uint32_t rz = GM32(g, obj + 0x1Cu), ry = GM32(g, obj + 0x18u), rx = GM32(g, obj + 0x14u);
        if (rz) gc_call(s, 0x00427680u, &r, 1, &rz);
        if (ry) gc_call(s, 0x004275B0u, &r, 1, &ry);
        if (rx) gc_call(s, 0x004274E0u, &r, 1, &rx);
    }
    LB.cur = e; LB.cur_di = 0; LB.cur_bad = 0; LB.cur_mode = mode_now; LB.cur_sh = 0;
    lb_tap_arm();
    /* Wave 68A: force GC state-8 (texture) dirty before each prebake draw so l3_list_live always calls l3_st8
     * even when consecutive entries share v or animate texlist[idx] in place (fixes MH LBR_TEX rejects). */
    gc_wr32(g + 0x01934734u, 0xFFFFFFFFu);
    if (!(flags & 0x8000u)) {
        const uint32_t a1[2] = { col, q32l(GM32(g, col + 0x0Cu)) };
        gc_regs rl = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, top1, obj + 8u, col };
        gc_call(s, 0x00495EB0u, &rl, 2, a1);
        const uint32_t a2[2] = { obj + 8u, obj + 0x14u };
        gc_call(s, 0x00496160u, &rl, 2, a2);
    }
    {
        gc_regs rd = { GC_SET_EBX | GC_SET_ECX | GC_SET_ESI | GC_SET_EDI, 0, obj, 0, model, obj + 8u, col };
        gc_call(s, 0x0042B5A0u, &rd, 0, NULL);
    }
    if (!(flags & 0x8000u)) {
        gc_regs r3 = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, model, obj + 8u, col };
        gc_call(s, 0x00496310u, &r3, 0, NULL);
    }
    lb_sample_end(g);
    gc_wr32(g + 0x01A557FCu, top0);
}

static void lb_lm_prebake(void *s, uint8_t *g) {
    /* Rotate shared frame budget once per presented frame (0x47C2E0 runs Pass 1 + Pass 2 in the same frame) */
    static uint64_t lm_fs_seen;
    static uint32_t lm_prev_us, lm_cur_us;
    static int lm_busy_frame;
    const uint64_t fs_key = sa2v_frame_start_us ? sa2v_frame_start_us : (uint64_t)rd32(g + 0x01A5578Cu);
    if (fs_key != lm_fs_seen) {
        lm_fs_seen = fs_key;
        lm_prev_us = sa2v_prev_pre_us;
        lm_cur_us = 0u;
        lm_busy_frame = 0;
        sa2v_prev_pre_us = 0u;
    }
    const int in_play = lb_in_play(g);
    if (in_play && (lb_pass_taps >= 4u || lb_pass_bakes >= 4u || lb_pass_bake_us + lb_pass_tap_us >= 1500u)) { lm_busy_frame = 1; return; }
    if (lm_busy_frame) return;
    if (sa2v_land_bake != 1 || !LB.d) return;
    const unsigned pass = g[0x025EFEE0u] & 3u;
    if (pass != 1u && pass != 2u) return;
    if (pass == 2u && !sa2v_rv2n) return;
    if (!GM32(g, 0x01A5A2D8u)) return;
    const uint32_t table = rd32(g + 0x019459DCu);
    if (table < 0x10000u || table >= 0x0BF00000u || table != LB.list_key) return;
    const uint32_t mode_now = lb_mode(g), mbit = mode_now & 2u;
    const unsigned mi = lb_modei(mode_now);
    if (!LB.base_pair[mi][0]) return;
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    if (fc < 38u || (!in_play && !lb_gs_ok(g))) return;
    if (LB.npool >= LB_POOLS - 2u || LB.nd >= LB_MAXD - 256u || LB.ne >= LB_ENT - 64u) return;
    if (!sa2v_d3d9_lbk_dev() || !sa2v_d3d9_lbk_state()) return;

    const int16_t c0 = (int16_t)gc_rd16(g + table);
    const int16_t c2 = (int16_t)gc_rd16(g + table + 2u);
    const int32_t count = (c2 < 0) ? (int32_t)c0 : (int32_t)c2;
    const uint32_t base = rd32(g + table + 0x10u);
    if (base < 0x10000u || base >= 0x0BF00000u || count <= 0 || count > 4096) return;

    const unsigned pidx = (pass == 2u) ? 1u : 0u;
    const uint32_t pbit = pidx;
    const uint32_t mesh_ptr_off = pidx ? 0x0Cu : 0x08u;
    const uint32_t mesh_cnt_off = pidx ? 0x12u : 0x10u;

    static struct {
        uint32_t gen, table, passes, us_tot, done;
        uint16_t near_idx[64];
        unsigned near_n, near_i;
        float ref[3];
        int ref_ok;
    } lm_pre[2][2];
    if (lm_pre[pidx][mi].gen != v2_gen || lm_pre[pidx][mi].table != table) {
        lm_pre[pidx][mi].gen = v2_gen; lm_pre[pidx][mi].table = table;
        lm_pre[pidx][mi].passes = 0u; lm_pre[pidx][mi].us_tot = 0u; lm_pre[pidx][mi].done = 0u;
        lm_pre[pidx][mi].near_n = 0u; lm_pre[pidx][mi].near_i = 0u; lm_pre[pidx][mi].ref_ok = 0;
    }
    if (lm_pre[pidx][mi].done) return;

    const uint64_t t_start = lb_now();
    /* Closed-loop single-frame budget shared across Pass 1 + Pass 2; full 32 ms during GameState==7 fade-in */
    uint32_t budget_us = in_play ? 1600u : 32000u;
    if (in_play && sa2v_prev_cpu_us) {
        const uint32_t base_cpu = sa2v_prev_cpu_us > lm_prev_us ? (sa2v_prev_cpu_us - lm_prev_us) : 0u;
        const uint32_t target = 14800u;
        if (base_cpu + 500u >= target) return;
        const uint32_t headroom = target - base_cpu - 350u;
        const uint32_t allow = (headroom * 4u) / 5u;
        if (allow < 250u) return;
        if (allow < budget_us) budget_us = allow;
    }
    if (lm_cur_us + 250u >= budget_us) return;
    budget_us -= lm_cur_us;

    const uint32_t top0 = rd32(g + 0x01A557FCu);
    if (top0 < 0x10000u || top0 + 0x30u > rd32(g + 0x02670588u)) return;

    int armed = 0;
    uint16_t saved_ncas = 0u, saved_nsel = 0u;
    uint32_t saved_ctrl = 0u;
    const unsigned ns = lb_nslots(g);

    /* Phase 1: advance in-flight S1/S2 slots belonging to THIS pass (pbit) and mode */
    for (unsigned k = 0; k < ns; k++) {
        if (lb_now() - t_start >= budget_us || LB.npool >= LB_POOLS - 2u || LB.nd >= LB_MAXD - 256u) break;
        lb_ent *e = LB.slot_ent[k];
        if (!e || (e->state != LBS_S1 && e->state != LBS_S2) || (e->col & 1u) != pbit || e->mode != mode_now || LB.passno < e->next_pass) continue;
        const uint32_t col = e->col & ~3u;
        if (col < base) continue;
        const uint32_t off = col - base;
        if ((off & 0x1Fu) || (off >> 5) >= (uint32_t)count) continue;
        const uint32_t flags = rd32(g + col + 0x1Cu);
        if (!(flags & 0x80000000u) || (flags & 0x400000u)) continue;
        const uint32_t obj = rd32(g + col + 0x10u);
        if (obj < 0x10000u || obj >= 0x0BF00000u || obj != e->obj) continue;
        const uint32_t model = rd32(g + obj + 4u);
        if (model < 0x10000u || model >= 0x0BF00000u || model != e->model) continue;
        if (!rd32(g + model + mesh_ptr_off) || !gc_rd16(g + model + mesh_cnt_off)) continue;
        if (!armed) {
            sa2v_d3d9_lbk_begin();
            memcpy(LB.snap, sa2v_d3d9_lbk_state(), sizeof *LB.snap);
            saved_ncas = gc_rd16(g + 0x01A5A3ECu); saved_nsel = gc_rd16(g + 0x01A5A3F0u); saved_ctrl = rd32(g + 0x025F02D8u);
            gc_wr16(g + 0x01A5A3ECu, 0u); gc_wr16(g + 0x01A5A3F0u, 0u); gc_wr32(g + 0x025F02D8u, saved_ctrl & ~0x100u);
            sa2v_d3d9_lbk_dryrun = 1; lb_prebake_active = 1; armed = 1;
        }
        const int perturb = (e->state == LBS_S1);
        float saved_cam[3] = { LB.camV[3], LB.camV[7], LB.camV[11] };
        if (perturb) { LB.camV[3] += 1.0f; LB.camV[7] += 0.5f; LB.camV[11] += 1.0f; }
        lb_lm_prebake_one(s, g, e, col, obj, model, flags, top0, mode_now);
        if (perturb) { LB.camV[3] = saved_cam[0]; LB.camV[7] = saved_cam[1]; LB.camV[11] = saved_cam[2]; }
    }

    /* Phase 2: distance-prioritized nearest-32 around MainCharObj1[0] (0x01DEA6C0, fallback camera 0x01DCFF0C) */
    float px = 0.0f, py = 0.0f, pz = 0.0f;
    const uint32_t p1 = rd32(g + 0x01DEA6C0u);
    if (p1 >= 0x10000u && p1 < 0x0BF00000u) { px = rdf(g + p1 + 0x14u); py = rdf(g + p1 + 0x18u); pz = rdf(g + p1 + 0x1Cu); }
    else { px = rdf(g + 0x01DCFF0Cu); py = rdf(g + 0x01DCFF10u); pz = rdf(g + 0x01DCFF14u); }

    int need_refill = (lm_pre[pidx][mi].near_i >= lm_pre[pidx][mi].near_n);
    if (!need_refill && lm_pre[pidx][mi].ref_ok) {
        const float dx = px - lm_pre[pidx][mi].ref[0], dy = py - lm_pre[pidx][mi].ref[1], dz = pz - lm_pre[pidx][mi].ref[2];
        if (dx * dx + dy * dy + dz * dz > 300.0f * 300.0f) need_refill = 1;
    }
    int table_exhausted = 0;
    if (need_refill && lb_now() - t_start < budget_us) {
        float best_d2[64];
        unsigned bn = 0u;
        float worst_d2 = -1.0f;
        unsigned worst_k = 0u;
        for (uint32_t i = 0u; i < (uint32_t)count; i++) {
            const uint32_t col = base + 0x20u * i;
            const uint32_t flags = rd32(g + col + 0x1Cu);
            if (!(flags & 0x80000000u) || (flags & 0x400000u)) continue;
            const uint32_t obj = rd32(g + col + 0x10u);
            if (obj < 0x10000u || obj >= 0x0BF00000u) continue;
            const uint32_t model = rd32(g + obj + 4u);
            if (model < 0x10000u || model >= 0x0BF00000u) continue;
            if (!rd32(g + model + mesh_ptr_off) || !gc_rd16(g + model + mesh_cnt_off)) continue;
            const lb_ent *ex = lb_find(col | pbit | mbit, 0);
            if (ex && ex->state != LBS_NEW) continue;
            const float dx = rdf(g + col) - px, dy = rdf(g + col + 4u) - py, dz = rdf(g + col + 8u) - pz;
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (bn < 64u) {
                lm_pre[pidx][mi].near_idx[bn] = (uint16_t)i; best_d2[bn] = d2;
                if (d2 > worst_d2) { worst_d2 = d2; worst_k = bn; }
                bn++;
            } else if (d2 < worst_d2) {
                lm_pre[pidx][mi].near_idx[worst_k] = (uint16_t)i; best_d2[worst_k] = d2;
                worst_d2 = best_d2[0]; worst_k = 0u;
                for (unsigned q = 1u; q < 64u; q++) if (best_d2[q] > worst_d2) { worst_d2 = best_d2[q]; worst_k = q; }
            }
        }
        for (unsigned a = 1u; a < bn; a++) {
            const uint16_t vi = lm_pre[pidx][mi].near_idx[a]; const float vd = best_d2[a];
            unsigned b = a;
            while (b > 0u && best_d2[b - 1u] > vd) { lm_pre[pidx][mi].near_idx[b] = lm_pre[pidx][mi].near_idx[b - 1u]; best_d2[b] = best_d2[b - 1u]; b--; }
            lm_pre[pidx][mi].near_idx[b] = vi; best_d2[b] = vd;
        }
        lm_pre[pidx][mi].near_n = bn; lm_pre[pidx][mi].near_i = 0u;
        lm_pre[pidx][mi].ref[0] = px; lm_pre[pidx][mi].ref[1] = py; lm_pre[pidx][mi].ref[2] = pz; lm_pre[pidx][mi].ref_ok = 1;
        if (bn == 0u) table_exhausted = 1;
    }

    while (lm_pre[pidx][mi].near_i < lm_pre[pidx][mi].near_n && lb_now() - t_start < budget_us &&
           LB.npool < LB_POOLS - 2u && LB.nd < LB_MAXD - 256u && LB.ne < LB_ENT - 64u) {
        const uint32_t i = lm_pre[pidx][mi].near_idx[lm_pre[pidx][mi].near_i++];
        const uint32_t col = base + 0x20u * i;
        const uint32_t flags = rd32(g + col + 0x1Cu);
        if (!(flags & 0x80000000u) || (flags & 0x400000u)) continue;
        const uint32_t obj = rd32(g + col + 0x10u);
        if (obj < 0x10000u || obj >= 0x0BF00000u) continue;
        const uint32_t model = rd32(g + obj + 4u);
        if (model < 0x10000u || model >= 0x0BF00000u) continue;
        if (!rd32(g + model + mesh_ptr_off) || !gc_rd16(g + model + mesh_cnt_off)) continue;
        lb_ent *e = lb_find(col | pbit | mbit, 1);
        if (!e || e->state != LBS_NEW) continue;
        const int sl = lb_slot_claim(g);
        if (sl < 0) { lm_pre[pidx][mi].near_i--; break; }
        LB.slot_ent[sl] = e; e->slot = (uint8_t)sl; e->obj = obj; e->model = model;
        if (!armed) {
            sa2v_d3d9_lbk_begin();
            memcpy(LB.snap, sa2v_d3d9_lbk_state(), sizeof *LB.snap);
            saved_ncas = gc_rd16(g + 0x01A5A3ECu); saved_nsel = gc_rd16(g + 0x01A5A3F0u); saved_ctrl = rd32(g + 0x025F02D8u);
            gc_wr16(g + 0x01A5A3ECu, 0u); gc_wr16(g + 0x01A5A3F0u, 0u); gc_wr32(g + 0x025F02D8u, saved_ctrl & ~0x100u);
            sa2v_d3d9_lbk_dryrun = 1; lb_prebake_active = 1; armed = 1;
        }
        lb_lm_prebake_one(s, g, e, col, obj, model, flags, top0, mode_now);
        if (e->state == LBS_NEW && e->krt == 1u && !LB.slot_ent[sl] && lb_now() - t_start < budget_us) {
            LB.slot_ent[sl] = e; e->slot = (uint8_t)sl;
            lb_lm_prebake_one(s, g, e, col, obj, model, flags, top0, mode_now);
        }
    }

    if (armed) {
        lb_prebake_active = 0;
        sa2v_d3d9_lbk_dryrun = 0;
        lb_tap_clear();
        LB.cur = NULL;
        lb_prebake_restore_fe(g, LB.snap);
        sa2v_d3d9_lbk_begin();
        gc_wr32(g + 0x025F02D8u, saved_ctrl);
        gc_wr16(g + 0x01A5A3ECu, saved_ncas);
        gc_wr16(g + 0x01A5A3F0u, saved_nsel);
        const uint32_t dt_pre = (uint32_t)(lb_now() - t_start);
        lm_cur_us += dt_pre;
        sa2v_prev_pre_us = lm_cur_us;
        lm_pre[pidx][mi].passes++;
        lm_pre[pidx][mi].us_tot += dt_pre;
    }

    if (table_exhausted) {
        int inflight = 0;
        for (unsigned k = 0; k < ns; k++) {
            lb_ent *e = LB.slot_ent[k];
            if (!e || (e->state != LBS_S1 && e->state != LBS_S2) || (e->col & 1u) != pbit || e->mode != mode_now) continue;
            const uint32_t col = e->col & ~3u;
            if (col >= base) {
                const uint32_t off = col - base;
                if (!(off & 0x1Fu) && (off >> 5) < (uint32_t)count) { inflight = 1; break; }
            }
        }
        if (!inflight) {
            lm_pre[pidx][mi].done = 1u;
            LOG("LBKPRE_LM p%u done lvl %u mode %u: table %u entries, baked %llu (%llu draws, %u/%u pools = %llu KB) in %u calm passes (%u ms total)",
                pass, LB.level, mode_now, (unsigned)count, (unsigned long long)LB.baked_entries, (unsigned long long)LB.baked_draws_total,
                LB.npool, LB_POOLS, (unsigned long long)(LB.pool_bytes >> 10), lm_pre[pidx][mi].passes, lm_pre[pidx][mi].us_tot / 1000u);
        }
    }
}

uint32_t sa2v_lbq_ph[4], sa2v_lbq_ph2[6]; uint32_t sa2v_lbq[12], sa2v_lbq_bus, sa2v_lbq_bn, sa2v_lbq_bv; static uint32_t lbq_lines, lbq_pass; void sa2v_lbk_lt_finish(void *s, uint8_t *g) {   /* LBKQ: one line per pass with >= 6 stock entries that could have been baked (first 600) */
    if (!lb_lt_on) return; { uint32_t *q = sa2v_lbq; const uint32_t warm = q[3] + q[4] + q[5] + q[6] + q[8] + q[11] + q[0] + q[9] + q[10]; lbq_pass++; if ((warm >= 6u || sa2v_lbq_bn) && lbq_lines < 300u) { lbq_lines++; char l[300]; snprintf(l, sizeof l, "LBKQ pass %u tick %u baked %u bakes %u us %u verts %u | stock: unknown %u new %u s1 %u s2 %u rej %u mode %u shadow-nopair %u model %u geo %u full %u flags %u", lbq_pass, rd32(g + 0x0174B03Cu), lb_lt_n, sa2v_lbq_bn, sa2v_lbq_bus, sa2v_lbq_bv, q[3], q[4], q[5], q[6], q[8], q[11], q[0], q[9], q[10], q[1], q[2]); sa2v_lbk_log(l); } memset(q, 0, sizeof sa2v_lbq); sa2v_lbq_bn = sa2v_lbq_bus = sa2v_lbq_bv = 0; }
    lb_lt_on = 0;
    LB.cur = NULL; lb_tap_clear();
    if (!lb_lt_n) { lb_lt_prebake(s, g); return; }
    struct sa2v_d3d9 *d = sa2v_d3d9_lbk_dev(); const sa2v_gfx_state *st = sa2v_d3d9_lbk_state();
    if (!d || !st) { lb_lt_n = 0; return; }
    lb_cam_rows(g, LB.camV, LB.p24, LB.cam_e);
    const uint64_t t0 = lb_now();
    sa2v_gfx_state *orig = LB.snap;
    sa2v_d3d9_lbk_begin();
    const uint32_t orig_vs = st->vs, orig_ps = st->ps, orig_decl = st->decl;
    const uint32_t orig_vb = st->stream[0].vb, orig_vbo = st->stream[0].offset, orig_vbs = st->stream[0].stride;
    uint32_t tv[8] = {0}, tp[8] = {0}, trs[8] = {0}; uint16_t tss[LB_NSTG] = {0}; uint8_t ttex = 0;
    unsigned cur_cb = 0xFFFFu, cur_rs = 0xFFFFu, cur_ss = 0xFFFFu;
    static uint64_t lt_sig[LB_LT_MAX];
    static uint8_t lt_sok[LB_LT_MAX];
    const int use_sh_v2 = sa2v_rv2n != 0;
    if (use_sh_v2) {
        for (unsigned i = 0; i < lb_lt_n; i++) {
            if (lb_lt_q[i].shd != 1u) continue;
            lt_sok[i] = (uint8_t)lb_caster_sig_lt(g, &lb_lt_q[i], &lt_sig[i]);
            if (lt_sok[i] && (lt_sig[i] >> 48) == 0u) lb_lt_q[i].shd = 0u;
        }
    }
    unsigned nord = 0; int any_other = 0, any_blend = 0;
    int lm_sent = 0;
    if (sa2v_rv2n && &sa2v_land_mt && sa2v_land_mt == 1 && &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok() && lb_v2_sync()) {
        static lb_lm_rec rec;
        uint16_t n_op = 0, n_bl = 0;
        uint32_t op_nd = 0, bl_nd = 0;
        int over = 0;
        for (unsigned i = 0; i < lb_lt_n; i++) {
            if (lb_lt_q[i].shd) { any_other = 1; continue; }
            const lb_ent *e = lb_lt_q[i].e; if (!e) continue;
            if (e->all_opaque) {
                if (n_op >= LB_LM_MAXE || op_nd + e->nd > LB_MAXD) { over = 1; break; }
                rec.e[n_op].d0 = e->d0; rec.e[n_op].nd = e->nd; n_op++; op_nd += e->nd;
            } else any_blend = 1;
        }
        if (!over && any_blend) {
            for (unsigned i = 0; i < lb_lt_n; i++) {
                if (lb_lt_q[i].shd != 0u) continue;
                const lb_ent *e = lb_lt_q[i].e; if (!e || e->all_opaque) continue;
                if ((uint32_t)n_op + n_bl >= LB_LM_MAXE || op_nd + bl_nd + e->nd > LB_MAXD) { over = 1; break; }
                rec.e[n_op + n_bl].d0 = e->d0; rec.e[n_op + n_bl].nd = e->nd; n_bl++; bl_nd += e->nd;
            }
        }
        if (!over && (n_op + n_bl) > 0u && (op_nd + bl_nd) >= 1u) {
            memcpy(rec.cam, LB.cam_e, sizeof rec.cam);
            rec.n_op = n_op; rec.n_bl = n_bl;
            const uint32_t rb = (uint32_t)((uintptr_t)&rec.e[n_op + n_bl] - (uintptr_t)&rec);
            if (sa2v_d3d9_v2_land(lb_lm_gxm, &rec, rb)) {
                for (unsigned i = 0; i < lb_lt_n; i++) if (lb_lt_q[i].shd == 0u) { lb_lt_q[i].shd = 3u; LB.ent_baked_drawn++; }
                LB.draws_baked += op_nd + bl_nd; V2.draws += op_nd + bl_nd; V2.runs++;
                lb_lm_runs++; lb_lm_draws += op_nd + bl_nd;
                lm_sent = 1;
            }
        }
    }
    unsigned ntot = 0, i_v2 = 0;
    if (!lm_sent) {
        any_other = 0; any_blend = 0;
        for (unsigned i = 0; i < lb_lt_n; i++) {
            lb_lt_item *it = &lb_lt_q[i];
            if (it->shd) { any_other = 1; continue; }
            const lb_ent *e = it->e;
            if (e->all_opaque && nord + e->nd <= LB_MAXD) {
                for (unsigned k = 0; k < e->nd; k++) {
                    const uint16_t di = (uint16_t)(e->d0 + k);
                    lb_ord[nord].key = LB.d[di].key;
                    lb_ord[nord].didx = di; nord++;
                }
                LB.ent_baked_drawn++;
                it->shd = 3u;
            } else any_blend = 1;
        }
        lb_sort_ord(nord);
        lb_sort_page_ties(nord);
        ntot = nord;
        if (any_blend) {
            for (unsigned i = 0; i < lb_lt_n; i++) {
                lb_lt_item *it = &lb_lt_q[i];
                if (it->shd != 0u) continue;
                const lb_ent *e = it->e;
                if (ntot + e->nd <= LB_MAXD) {
                    for (unsigned k = 0; k < e->nd; k++) {
                        const uint16_t di = (uint16_t)(e->d0 + k);
                        lb_ord[ntot].key = LB.d[di].key;
                        lb_ord[ntot].didx = di; ntot++;
                    }
                    LB.ent_baked_drawn++;
                    it->shd = 3u;
                } else any_other = 1;
            }
        }
        if (sa2v_rv2n && ntot >= (unsigned)sa2v_rv2n_min) { const int r_ = lb_v2_emit_range(nord, ntot); i_v2 = r_ > 0 ? ntot : r_ < 0 ? (unsigned)-r_ : 0u; }
        for (unsigned i = i_v2; i < ntot; i++)
            lb_emit_draw(d, st, orig, tv, tp, trs, tss, &ttex, &cur_cb, &cur_rs, &cur_ss, &LB.d[lb_ord[i].didx], 0, 0, 0);
    }
    if (any_other && use_sh_v2 && &sa2v_land_mt && sa2v_land_mt == 1 &&
        &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok() && lb_v2_sync()) {
        static lb_sh_rec srec;
        static lb_sh_grp tgrp[LB_SH_MAXG];
        static lb_sh_ent tent[LB_SH_MAXE];
        static uint16_t tmark[LB_SH_MAXE];
        uint16_t n_shg = 0u, n_ent = 0u;
        uint32_t tot_dr = 0u;
        for (unsigned i = 0; i < lb_lt_n && n_shg < LB_SH_MAXG; i++) {
            if (lb_lt_q[i].shd != 1u || !lt_sok[i]) continue;
            const lb_ent *e0 = lb_lt_q[i].e; if (!e0) continue;
            const int mi = lb_modei(e0->mode);
            const uint32_t spv = LB.sh_pair[mi][0], spp = LB.sh_pair[mi][1];
            if (!spv || !spp) continue;
            sa2v_v2_sh sh;
            if (!lb_fill_sh(g, lt_sig[i], &sh)) continue;
            const uint64_t gsig = lt_sig[i];
            const uint32_t gmode = e0->mode;
            const uint16_t e_start = n_ent;
            uint16_t g_op = 0u, g_bl = 0u;
            uint32_t g_dr = 0u;
            int cb_ok = 1;
            for (unsigned j = i; j < lb_lt_n && cb_ok; j++) {
                if (lb_lt_q[j].shd != 1u || !lt_sok[j] || lt_sig[j] != gsig) continue;
                const lb_ent *ej = lb_lt_q[j].e;
                if (!ej || ej->mode != gmode || !ej->all_opaque) continue;
                if (n_ent >= LB_SH_MAXE || g_dr + ej->nd > LB_MAXD) break;
                for (unsigned k = 0; k < ej->nd; k++) if (!lb_v2_sync_sh_cb(LB.d[ej->d0 + k].cb, spv, spp)) { cb_ok = 0; break; }
                if (!cb_ok) break;
                tent[n_ent].d0 = ej->d0; tent[n_ent].nd = ej->nd; tmark[n_ent] = (uint16_t)j; n_ent++; g_op++; g_dr += ej->nd;
            }
            for (unsigned j = i; j < lb_lt_n && cb_ok; j++) {
                if (lb_lt_q[j].shd != 1u || !lt_sok[j] || lt_sig[j] != gsig) continue;
                const lb_ent *ej = lb_lt_q[j].e;
                if (!ej || ej->mode != gmode || ej->all_opaque) continue;
                if (n_ent >= LB_SH_MAXE || g_dr + ej->nd > LB_MAXD) break;
                for (unsigned k = 0; k < ej->nd; k++) if (!lb_v2_sync_sh_cb(LB.d[ej->d0 + k].cb, spv, spp)) { cb_ok = 0; break; }
                if (!cb_ok) break;
                tent[n_ent].d0 = ej->d0; tent[n_ent].nd = ej->nd; tmark[n_ent] = (uint16_t)j; n_ent++; g_bl++; g_dr += ej->nd;
            }
            if (!cb_ok || (g_op + g_bl) == 0u) { n_ent = e_start; continue; }
            tgrp[n_shg].sh = sh; tgrp[n_shg].e0 = e_start; tgrp[n_shg].n_op = g_op; tgrp[n_shg].n_bl = g_bl; tgrp[n_shg].pad = 0u;
            n_shg++; tot_dr += g_dr;
            for (uint16_t k = e_start; k < n_ent; k++) lb_lt_q[tmark[k]].shd = 4u;
        }
        if (n_shg > 0u) {
            memcpy(srec.cam, LB.cam_e, sizeof srec.cam);
            srec.n_shg = n_shg; srec.n_ent = n_ent; srec.pad0 = 0u; srec.pad1 = 0u;
            const uint32_t grp_b = (uint32_t)n_shg * (uint32_t)sizeof(lb_sh_grp);
            const uint32_t ent_b = (uint32_t)n_ent * (uint32_t)sizeof(lb_sh_ent);
            memcpy(srec.data, tgrp, grp_b);
            memcpy(srec.data + grp_b, tent, ent_b);
            const uint32_t rb = (uint32_t)((uintptr_t)srec.data - (uintptr_t)&srec) + grp_b + ent_b;
            if (sa2v_d3d9_v2_land(lb_sh_gxm, &srec, rb)) {
                for (uint16_t k = 0; k < n_ent; k++) { lb_lt_q[tmark[k]].shd = 3u; LB.ent_baked_drawn++; LB.sh_drawn++; }
                LB.draws_baked += tot_dr; V2.draws += tot_dr; V2.runs += n_shg;
                lb_sh_mt_runs += n_shg; lb_sh_mt_draws += tot_dr;
            } else {
                for (uint16_t k = 0; k < n_ent; k++) lb_lt_q[tmark[k]].shd = 1u;
            }
        }
        any_other = 0;
        for (unsigned i = 0; i < lb_lt_n; i++) if (lb_lt_q[i].shd != 3u) { any_other = 1; break; }
    }
    const int fe_touched = (!lm_sent && (i_v2 < ntot)) || any_other;
    if (any_other) {
        for (unsigned i = 0; i < lb_lt_n; i++) {
            const lb_lt_item *it = &lb_lt_q[i];
            if (it->shd == 3u) continue;
            const lb_ent *e = it->e;
            const int shd = it->shd == 1u; uint32_t spv = 0, spp = 0;
            if (shd) {
                gc_regs rl = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, GM32(g, 0x01A557FCu), it->obj + 8u, it->col };
                if (it->ebp_addr && GM32(g, 0x01A5A3E8u)) {
                    const float y1 = rdf(g + it->ebp_addr + 0x10u) + rdf(g + 0x0171670Cu);
                    uint32_t y1b; memcpy(&y1b, &y1, 4);
                    const uint32_t a4[4] = { it->center_addr, q32l(GM32(g, it->radius_addr)), y1b, q32l(GM32(g, it->ebp_addr + 0x0Cu)) };
                    gc_call(s, 0x00495FF0u, &rl, 4, a4);
                } else {
                    const uint32_t a1[2] = { it->center_addr, q32l(GM32(g, it->radius_addr)) };
                    gc_call(s, 0x00495EB0u, &rl, 2, a1);
                }
                cur_cb = 0xFFFFu; cur_rs = 0xFFFFu; cur_ss = 0xFFFFu;
                const int nsel = (int16_t)gc_rd16(g + 0x01A5A3F0u); float c155[4] = { (float)(nsel + 1), 0, 0, 0 }; memcpy(&c155[1], &st->vsf[155][1], 12);
                lb_set_c(d, st, orig, tv, 0, 155, c155);
                for (int k = 0; k < nsel && k < 5; k++) {
                    const uint32_t cm = GM32(g, 0x019ED374u + 0x20u * (uint32_t)k); if (!cm) continue;
                    for (int r = 0; r < 3; r++) { float row[4]; memcpy(row, g + cm + 16u * (uint32_t)r, 16); lb_set_c(d, st, orig, tv, 0, 164u + 4u * (unsigned)k + (unsigned)r, row); }
                }
                const int mi = lb_modei(e->mode); spv = LB.sh_pair[mi][0]; spp = LB.sh_pair[mi][1]; LB.sh_drawn++;
                if (use_sh_v2 && spv && spp) {
                    const int grp_ok = lt_sok[i] && ((int)(lt_sig[i] >> 48) == nsel);
                    const uint64_t gsig = grp_ok ? lt_sig[i] : 0u;
                    const uint32_t gmode = e->mode;
                    unsigned gnord = 0, gntot = 0;
                    int any_gblend = 0;
                    for (unsigned j = i; j < lb_lt_n; j++) {
                        if (j != i && (!grp_ok || lb_lt_q[j].shd != 1u || !lt_sok[j] || lt_sig[j] != gsig)) continue;
                        const lb_ent *ej = lb_lt_q[j].e;
                        if (!ej || ej->mode != gmode) continue;
                        if (ej->all_opaque && gnord + ej->nd <= LB_MAXD) {
                            for (unsigned k = 0; k < ej->nd; k++) {
                                const uint16_t di = (uint16_t)(ej->d0 + k);
                                lb_ord[gnord].key = LB.d[di].key; lb_ord[gnord].didx = di; gnord++;
                            }
                            lb_lt_q[j].shd = 3u; LB.ent_baked_drawn++; if (j != i) LB.sh_drawn++;
                        } else if (j == i || grp_ok) {
                            any_gblend = 1;
                        }
                        if (!grp_ok) break;
                    }
                    lb_sort_ord(gnord); lb_sort_page_ties(gnord);
                    gntot = gnord;
                    if (any_gblend) {
                        for (unsigned j = i; j < lb_lt_n; j++) {
                            if (j != i && (!grp_ok || lb_lt_q[j].shd != 1u || !lt_sok[j] || lt_sig[j] != gsig)) continue;
                            if (lb_lt_q[j].shd != 1u) continue;
                            const lb_ent *ej = lb_lt_q[j].e;
                            if (!ej || ej->mode != gmode) continue;
                            if (gntot + ej->nd <= LB_MAXD) {
                                for (unsigned k = 0; k < ej->nd; k++) {
                                    const uint16_t di = (uint16_t)(ej->d0 + k);
                                    lb_ord[gntot].key = LB.d[di].key; lb_ord[gntot].didx = di; gntot++;
                                }
                                lb_lt_q[j].shd = 3u; LB.ent_baked_drawn++; if (j != i) LB.sh_drawn++;
                            }
                            if (!grp_ok) break;
                        }
                    }
                    unsigned gi_v2 = 0;
                    if (gntot > 0u) {
                        const int r_ = lb_v2_emit_range_ex(gnord, gntot, spv, spp);
                        gi_v2 = r_ > 0 ? gntot : r_ < 0 ? (unsigned)-r_ : 0u;
                    }
                    for (unsigned k = gi_v2; k < gntot; k++)
                        lb_emit_draw(d, st, orig, tv, tp, trs, tss, &ttex, &cur_cb, &cur_rs, &cur_ss, &LB.d[lb_ord[k].didx], 1, spv, spp);
                    gc_regs r3 = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, e->model, it->obj + 8u, it->col };
                    gc_call(s, 0x00496310u, &r3, 0, NULL);
                    cur_cb = 0xFFFFu; cur_rs = 0xFFFFu; cur_ss = 0xFFFFu;
                    continue;
                }
            }
            for (unsigned k = 0; k < e->nd; k++)
                lb_emit_draw(d, st, orig, tv, tp, trs, tss, &ttex, &cur_cb, &cur_rs, &cur_ss, &LB.d[e->d0 + k], shd, spv, spp);
            if (shd) {
                gc_regs r3 = { GC_SET_EBX | GC_SET_ESI | GC_SET_EDI, 0, 0, 0, e->model, it->obj + 8u, it->col };
                gc_call(s, 0x00496310u, &r3, 0, NULL);
                cur_cb = 0xFFFFu; cur_rs = 0xFFFFu; cur_ss = 0xFFFFu;
            }
            LB.ent_baked_drawn++;
        }
    }
    if (fe_touched) {
        for (unsigned w = 0; w < 8u; w++) {
            uint32_t bv = tv[w]; while (bv) { const unsigned b = (unsigned)__builtin_ctz(bv); bv &= bv - 1u; const unsigned r = (w << 5) | b; sa2v_d3d9_fe_set_consts_host(d, 0, r, orig->vsf[r], 1); }
            uint32_t bp = w < 7u ? tp[w] : 0u; while (bp) { const unsigned b = (unsigned)__builtin_ctz(bp); bp &= bp - 1u; const unsigned r = (w << 5) | b; sa2v_d3d9_fe_set_consts_host(d, 1, r, orig->psf[r], 1); }
        }
        for (unsigned w = 0; w < SA2V_GFX_RS / 32u; w++) { uint32_t br = trs[w]; while (br) { const unsigned b = (unsigned)__builtin_ctz(br); br &= br - 1u; const unsigned r = (w << 5) | b; sa2v_d3d9_fe_set_rs(d, r, orig->rs[r]); } }
        for (unsigned t = 0; t < LB_NSTG; t++) { uint32_t bs = tss[t]; while (bs) { const unsigned q = (unsigned)__builtin_ctz(bs); bs &= bs - 1u; sa2v_d3d9_fe_set_sampler(d, t, q, orig->ss[t][q]); } if (ttex >> t & 1u) sa2v_d3d9_fe_set_texture_id(d, t, orig->tex[t]); }
        if (st->decl != orig_decl) sa2v_d3d9_fe_set_decl_id(d, orig_decl);
        if (st->stream[0].vb != orig_vb || st->stream[0].offset != orig_vbo || st->stream[0].stride != orig_vbs) sa2v_d3d9_fe_set_stream_id(d, 0, orig_vb, orig_vbo, orig_vbs);
        if (st->vs != orig_vs) sa2v_d3d9_lbk_set_shader_id(0, orig_vs);
        if (st->ps != orig_ps) sa2v_d3d9_lbk_set_shader_id(1, orig_ps);
        LB.restores++;
    }
    LB.us_batch += lb_now() - t0; LB.n_batch++;
    lb_lt_n = 0;
    lb_lt_prebake(s, g);
}

/* ================================================================ key ================================================================ */
void sa2v_lbk_set_slots(int n) { sa2v_lbk_slots = n < (int)LB_SLOTS ? (int)LB_SLOTS : n > (int)LB_SLOTS_MAX ? (int)LB_SLOTS_MAX : n; }   /* run.cfg land_bake_slots= (config time only) */
/* run.cfg land_bake_geo= / ab_live land_bake_geo (0/1, live at a frame boundary): off = geo-accepted entries are not served (they run stock, no re-check
 * needed) and no new geo accepts; on again = served again, the rotating re-check resumes (a change while off is caught like any other, within one rotation) */
void sa2v_lbk_set_geo(int v) {
    sa2v_lbk_geo = v ? 1 : 0;
    if (!sa2v_lbk_geo) { LB.gchk = NULL; if (LB.cur && sa2v_d3d9_lbk_tap == lb_gtap) { LB.cur = NULL; sa2v_d3d9_lbk_tap = NULL; } }
}
void sa2v_lbk_set(int v) {
    sa2v_land_bake = v;
    if (v == 9) { sa2v_nlw_pass_hook = cn_pass; sa2v_nlw_entry_hook = cn_entry; sa2v_nlw_mid_hook = cn_mid; }
    else if (v == 1 || v == 2) { sa2v_d3d9_lbk_destroy_hook = lb_destroy; sa2v_nlw_pass_hook = lb_pass; sa2v_nlw_entry_hook = lb_entry; sa2v_nlw_mid_hook = NULL; lb_tap_clear(); LB.cur = NULL; }
    else { sa2v_nlw_pass_hook = NULL; sa2v_nlw_entry_hook = NULL; sa2v_nlw_mid_hook = NULL; lb_tap_clear(); LB.cur = NULL;
        for (unsigned k = 0; k < LB_SLOTS_MAX; k++) if (LB.slot_ent[k]) { LB.slot_ent[k]->state = LBS_NEW; LB.slot_ent[k] = NULL; } }   /* (ab_live off: the destroy hook stays, so a bake kept while off cannot name a freed id) */
}
#if !defined(__arm__)
__attribute__((constructor)) static void lbk_env(void) { const char *e = getenv("SA2V_LAND_BAKE"); if (e) sa2v_lbk_set(atoi(e)); if ((e = getenv("SA2V_LBK_NOSHADOW"))) sa2v_lbk_noshadow = atoi(e); if ((e = getenv("SA2V_LAND_BAKE_SLOTS"))) sa2v_lbk_set_slots(atoi(e)); if ((e = getenv("SA2V_LAND_BAKE_GEO"))) sa2v_lbk_set_geo(atoi(e)); if ((e = getenv("SA2V_LAND_BAKE_FIX"))) sa2v_lbk_fix = atoi(e); if ((e = getenv("SA2V_LBK_FIXMUT"))) lb_fixmut = atoi(e); }
#endif

/* ================================================================ land_mt (sa2v_landmt.h, CE60 step 5 day 2) ================================================================
 * The bake's side of "land off core 0". Everything here is NEW code at the end of the file and the functions above are not edited (their PGO
 * counts stay valid); body_492970 calls these three hooks next to the bake's own, only when run.cfg land_mt != 0. */
#include "sa2v_landmt.h"
_Static_assert(sizeof(sa2v_lmt_ord) == sizeof(lb_ord_t) && __builtin_offsetof(sa2v_lmt_ord, didx) == __builtin_offsetof(lb_ord_t, didx), "land_mt ord layout");
int sa2v_lbk_mt_query(uint32_t col, sa2v_lmt_serve *o) {
    const lb_ent *e = lb_find(col, 0); memset(o, 0, sizeof *o);
    if (!e) return 0;
    o->obj = e->obj; o->model = e->model; o->mode = e->mode; o->d0 = e->d0; o->nd = e->nd; o->baked = e->state == LBS_BAKED; o->all_opaque = e->all_opaque != 0; o->geo = e->geo;
    return 1;
}
uint32_t sa2v_lbk_mt_v2gen(void) { return v2_gen; }
int sa2v_lbk_mt_lm_prep(void *s, uint8_t *g, int pass, int32_t n, float cam_out[16][4], float camV_out[12], uint32_t *mode_out) {
    if (sa2v_land_bake != 1 || !sa2v_rv2n || !lb_alloc()) return 0;
    const uint32_t cur_lvl = rd32(g + 0x01934B70u) & 0xFFFFu;
    const int key_chg = (pass == 1) && (LB.list_key != rd32(g + 0x019459DCu));
    if (!LB.have_key || LB.devgen != sa2v_d3d9_lbk_devgen() || LB.level != cur_lvl || key_chg) {
        const int dev = LB.have_key && LB.devgen != sa2v_d3d9_lbk_devgen();
        LB.rs_why[!LB.have_key ? 0 : dev ? 1 : LB.level != cur_lvl ? 2 : 3]++;
        if (dev) { for (unsigned k = 0; k < LB_POOLS; k++) LB.pool[k] = 0; LB.npool = 0; }
        lb_reset(g);
    }
    if (LB.rs_pending) { LB.rs_pending = 0; LB.rs_why[1]++; lb_reset(g); }
    if ((unsigned)n > LB.mark_cap) {
        const unsigned nc = (unsigned)n + 256u;
        uint8_t *m = realloc(LB.mark, nc); const lb_ent **me = realloc(LB.mark_ent, nc * sizeof *LB.mark_ent);
        if (!m || !me) { if (m) LB.mark = m; if (me) LB.mark_ent = me; return 0; }
        LB.mark = m; LB.mark_ent = me; LB.mark_cap = nc;
    }
    if (!sa2v_d3d9_v2_ok() || !lb_v2_sync()) return 0;
    lb_pass_budget_reset();
    LB.passes[pass == 1 ? 1 : 2]++; LB.passno++;
    memset(LB.mark, 0, (size_t)(n > 0 ? n : 0));
    p2_span_n = 0; p2_v2_ready = 1;
    LB.p24 = lb_pc24(s); LB.g = g;
    memcpy(LB.camV, g + GM32(g, 0x01A557FCu), 48);
    memcpy(camV_out, LB.camV, 48);
    lb_cam_rows(g, LB.camV, LB.p24, LB.cam_e);
    memcpy(cam_out, LB.cam_e, sizeof LB.cam_e);
    *mode_out = lb_mode(g);
    if (pass == 1) lb_gchk_pick();
    else {
        p2_ncas = 0;
        const int32_t cn = (int16_t)gc_rd16(g + 0x01A5A3ECu);
        for (int32_t k = 0; k < cn && k < 256 && p2_ncas < 64; k++) {
            const uint8_t *c = g + 0x019ED3F8u + 0x20u * (uint32_t)k;
            if (!c[0]) continue;
            p2_cas[p2_ncas][0] = rdf(c + 4); p2_cas[p2_ncas][1] = rdf(c + 8); p2_cas[p2_ncas][2] = rdf(c + 12); p2_cas[p2_ncas][3] = rdf(c + 16) + 1.0f;
            p2_ncas++;
        }
        p2_cas_full = p2_ncas >= 64;
    }
    sa2v_d3d9_lbk_begin();
    return 1;
}
void sa2v_lbk_mt_lm_set_last(const int32_t last[4]) {
    for (int k = 0; k < 4; k++) LB.last[k] = last[k];
}
void sa2v_lbk_mt_lm_note(uint32_t ent_n, uint32_t dr_n, int pass2) {
    if (pass2) { p2_baked_ent += ent_n; p2_baked_dr += dr_n; }
    else { LB.ent_baked_drawn += ent_n; LB.draws_baked += dr_n; lb_lm_runs++; lb_lm_draws += dr_n; }
}
int sa2v_lbk_mt_shadowed(const uint8_t *g, uint32_t flags, uint32_t center_addr, uint32_t radius_addr) { return lb_shadowed_at(g, flags, center_addr, radius_addr); }
uint32_t sa2v_lbk_mt_mode(const uint8_t *g) { return lb_mode(g); }
uint32_t sa2v_lbk_mt_key(uint32_t didx) { return LB.d[didx].key; }
void sa2v_lbk_mt_items_ex(const sa2v_lmt_ord *o, uint32_t n, void *v2_items, int is_sh, const uint32_t *dtex, uint32_t n_dtex) {
    sa2v_v2_item *it = (sa2v_v2_item *)v2_items;
    const uint16_t cb_add = is_sh ? 64u : 0u;
    for (uint32_t j = 0; j < n; j++) {
        const uint32_t di = o[j].didx;
        const lb_draw *bd = &LB.d[di]; sa2v_v2_item *q = &it[j];
        q->vb = bd->pool_vb; q->start = bd->start; q->prim = bd->prim; q->count = bd->count; q->decl = bd->decl;
        memcpy(q->tex, bd->tex, sizeof q->tex);
        const uint8_t ds = lb_dtex_slot[di];
        if (ds && dtex && (uint32_t)(ds - 1u) < n_dtex) q->tex[0] = dtex[ds - 1u];
        q->cb = (uint16_t)(bd->cb + cb_add); q->rsb = bd->rsb; q->ssb = bd->ssb; q->texm = bd->texm; q->stride = bd->pad;
    }
}
uint32_t sa2v_lbk_mt_dtex_copy(uint32_t out[SA2V_LMT_MAXDTEX]) {
    if (!lb_ndt) return 0u;
    if (!lb_dtex_ok) return 0xFFFFFFFFu;
    memcpy(out, lb_dtex_live, lb_ndt * 4u);
    return lb_ndt;
}
void sa2v_lbk_mt_items(const sa2v_lmt_ord *o, uint32_t n, void *v2_items) { sa2v_lbk_mt_items_ex(o, n, v2_items, 0, NULL, 0u); }
void sa2v_lbk_mt_items_sh(const sa2v_lmt_ord *o, uint32_t n, void *v2_items) { sa2v_lbk_mt_items_ex(o, n, v2_items, 1, NULL, 0u); }
int sa2v_lbk_mt_sh_prep(const uint8_t *g, uint32_t mode_val, uint32_t ncas, const uint8_t *cas_k, sa2v_lmt_shc *out, uint8_t stg_out[5], uint8_t *both_m_out) {
    if (!&sa2v_d3d9_lbk_tex_id || !ncas || ncas > SA2V_LMT_MAXSHC || LB.ncb > 64u) return 0;
    const int mi = lb_modei(mode_val);
    const uint32_t spv = LB.sh_pair[mi][0], spp = LB.sh_pair[mi][1];
    if (!spv || !spp) return 0;
    if (!sa2v_d3d9_v2_ok() || !lb_v2_sync()) return 0;
    for (unsigned cb = 0; cb < LB.ncb; cb++) if (!lb_v2_sync_sh_cb(cb, spv, spp)) return 0;
    const int mi0 = lb_modei(mode_val & ~2u);
    *both_m_out = (uint8_t)(mi0 == mi || (LB.sh_pair[mi0][0] == spv && LB.sh_pair[mi0][1] == spp));
    const uint32_t rs = rd32(g + 0x01A557BCu), t_filt = rd32(g + 0x0174C1CCu), t_addr = rd32(g + 0x0174C1C0u);
    if (rs < 0x10000u || t_filt < 0x10000u || t_addr < 0x10000u) return 0;
    const uint8_t ov = g[0x01A557A4u];
    const uint32_t sv2 = rd32(g + rs + 0x628u), sv5 = rd32(g + rs + 0x634u);
    if (sv2 >= 16u || sv5 >= 16u) return 0;
    const uint32_t addru = rd32(g + t_addr + 8u * 3u + 4u);
    const uint32_t addrw = rd32(g + t_addr + 8u * sv5 + 4u);
    const uint32_t mipf  = rd32(g + t_filt + 8u * sv2 + 4u);
    for (unsigned slot = 0; slot < 5u; slot++) {
        const int16_t stg = (int16_t)gc_rd16(g + 0x017145BCu + 2u * slot);
        if (stg < 2 || stg >= (int16_t)SA2V_GFX_SAMPLERS) return 0;
        stg_out[slot] = (uint8_t)stg;
    }
    for (uint32_t i = 0; i < ncas; i++) {
        const uint8_t *c = g + 0x019ED3F8u + 0x20u * (uint32_t)cas_k[i];
        const uint32_t mat = rd32(c + 0x14u);
        if (mat < 0x10000u || rd32(g + mat + 0x18u) != 0xFFFFFFFFu) return 0;
        sa2v_lmt_shc *o = &out[i];
        memset(o, 0, sizeof *o);
        o->x = rdf(c + 4u); o->y = rdf(c + 8u); o->z = rdf(c + 12u); o->r = rdf(c + 16u);
        const uint32_t tw = rd32(g + mat);
        if (tw) {
            if (tw < 0x10000u) return 0;
            const int64_t tid = sa2v_d3d9_lbk_tex_id(rd32(g + tw + 0x0Cu));
            if (tid < 0) return 0;
            o->tex = (uint32_t)tid;
            const uint32_t k3 = (ov & 4u) ? rd32(g + 0x01A557B0u) : rd32(g + mat + 0x0Cu);
            const uint32_t k4 = (ov & 8u) ? rd32(g + 0x01A557B4u) : rd32(g + mat + 0x10u);
            const uint32_t sv0 = lb_map_bc58(g, k3), sv1 = lb_map_bc58(g, k4);
            if (sv0 >= 16u || sv1 >= 16u) return 0;
            o->ss[0] = addru; o->ss[1] = addru; o->ss[2] = addrw; o->ss[3] = 0u;
            o->ss[4] = rd32(g + t_filt + 8u * sv1 + 4u);
            o->ss[5] = rd32(g + t_filt + 8u * sv0 + 4u);
            o->ss[6] = mipf;
            o->ss_valid = 1u;
        }
        const uint32_t cm = rd32(c + 0x1Cu);
        if (cm >= 0x10000u) { memcpy(o->proj, g + cm, 48u); o->cm_valid = 1u; }
    }
    return 1;
}
/* right after sa2v_lbk_lt_begin: a land_mt pass may start when the bake's own pass did */
void sa2v_lbk_mt_begin(void *s, uint8_t *g, uint32_t lt_key) {
    (void)s; static uint32_t gen_seen;
    if (!lb_lt_on || sa2v_land_bake != 1) return;
    const int rs = gen_seen != v2_gen; gen_seen = v2_gen;
    sa2v_lmt_begin(g, lt_key, LB.p24, rs);
}
/* instead of sa2v_lbk_lt_opaque_leave: the same call, plus the note when the entry just became BAKED */
void sa2v_lbk_mt_leave(uint8_t *g) {
    lb_ent *c = LB.cur; const uint32_t col = c ? c->col : 0u; const unsigned st0 = c ? c->state : 0u;
    sa2v_lbk_lt_opaque_leave(g);
    if (c && st0 != LBS_BAKED && c->col == col && c->state == LBS_BAKED) sa2v_lmt_note(col & ~3u);
}
/* right before sa2v_lbk_lt_finish. Serve mode: the queue's sorted-run items go into the record's "extra" bitmap and leave the queue, the record
 * is pushed where the sorted run would be emitted, and sa2v_lbk_lt_finish then draws what is left of the queue (shadow-reached and mixed entries)
 * exactly as it always does. If the record cannot be pushed, the queue the normal walk would have built is rebuilt (the left entries the twin
 * finds visible are merged in, in walk order) and sa2v_lbk_lt_finish does everything. Verify mode: nothing is changed; the list lt_finish is
 * about to build (same loop, same lb_sort_ord) is sent with the record for the GXM thread to compare. */
void sa2v_lbk_mt_finish(void *s, uint8_t *g) {
    (void)s;
    const int mode = sa2v_lmt_end();
    if (!mode || !lb_lt_on) return;
    const uint32_t left = sa2v_lmt_left();
    if (!left && (mode == 1 || !lb_lt_n)) return;
    if (!sa2v_d3d9_lbk_dev() || !sa2v_d3d9_lbk_state()) return;                  /* (lt_finish drops the queue then: the left entries go the same way) */
    LB.cur = NULL; lb_tap_clear();                                                /* as lt_finish does before it emits */
    unsigned nord = 0; int xok = 1;
    for (unsigned i = 0; i < lb_lt_n; i++) {                                      /* lt_finish's own selection of the sorted run */
        const lb_lt_item *it = &lb_lt_q[i]; const lb_ent *e = it->e;
        if (it->shd || !(e->all_opaque && nord + e->nd <= LB_MAXD)) continue;
        xok &= sa2v_lmt_extra(it->col, e->d0, e->nd);
        for (unsigned k = 0; k < e->nd; k++) { const uint16_t di = (uint16_t)(e->d0 + k); lb_ord[nord].key = LB.d[di].key; lb_ord[nord].didx = di; nord++; }
    }
    if (mode == 2) {
        if (!lb_lt_n) { if (!sa2v_d3d9_v2_ok()) { sa2v_lmt_count(SA2V_LMT_FB_VER_SKIP); return; } }   /* (lt_finish will not flush a deferred upload for an empty queue: do not either) */
        else sa2v_d3d9_lbk_begin();
        lb_cam_rows(g, LB.camV, LB.p24, LB.cam_e);
        lb_sort_ord(nord);
        if (!(xok && sa2v_lmt_left_draws() + nord <= SA2V_LMT_MAXD && sa2v_d3d9_v2_ok() && lb_v2_sync() && sa2v_lmt_push(LB.cam_e, (const sa2v_lmt_ord *)lb_ord, nord))) sa2v_lmt_count(SA2V_LMT_FB_VER_SKIP);
        return;
    }
    lb_cam_rows(g, LB.camV, LB.p24, LB.cam_e);
    sa2v_d3d9_lbk_begin();
    if (xok && sa2v_rv2n && left + lb_lt_n <= LB_LT_MAX && sa2v_lmt_left_draws() + nord <= SA2V_LMT_MAXD && sa2v_d3d9_v2_ok() && lb_v2_sync() && sa2v_lmt_push(LB.cam_e, NULL, 0)) {
        unsigned w = 0;
        for (unsigned i = 0; i < lb_lt_n; i++) {
            const lb_lt_item *it = &lb_lt_q[i]; const lb_ent *e = it->e;
            if (!it->shd && e->all_opaque) { LB.ent_baked_drawn++; continue; }   /* in the record ("extra") */
            if (w != i) lb_lt_q[w] = *it;
            w++;
        }
        lb_lt_n = w;
        return;
    }
    /* late fallback */
    sa2v_lmt_count(SA2V_LMT_FB_LATE);
    static uint32_t cols[LB_LT_MAX]; static lb_lt_item mq[LB_LT_MAX];
    const uint32_t nv = sa2v_lmt_gather_late(cols, LB_LT_MAX); const uint32_t nvc = nv < LB_LT_MAX ? nv : LB_LT_MAX; const int kind = sa2v_lmt_kind();
    unsigned a = 0, b = 0, n = 0; int over = nv > LB_LT_MAX;
    while (a < lb_lt_n || b < nvc) {
        if (n >= LB_LT_MAX) { over = 1; break; }
        if (b >= nvc || (a < lb_lt_n && lb_lt_q[a].col < cols[b])) { mq[n++] = lb_lt_q[a++]; continue; }
        const uint32_t col = cols[b++];
        const uint32_t fl_ = rd32(g + (kind ? col + 8u : col + 0x1Cu));
        const uint32_t em_ = (fl_ & 0x400000u) ? (lb_mode(g) & ~2u) : lb_mode(g);
        lb_ent *e = lb_find(col | (em_ & 2u), 0);
        if (!e || e->state != LBS_BAKED) continue;                              /* (cannot happen: a left entry is BAKED) */
        lb_lt_item *it = &mq[n++];
        it->e = e; it->col = col; it->obj = e->obj; it->shd = 0;
        if (kind) { it->center_addr = col - 0xCu; it->radius_addr = col; it->ebp_addr = col; } else { it->center_addr = col; it->radius_addr = col + 0xCu; it->ebp_addr = 0u; }
    }
    if (over) sa2v_lmt_count(SA2V_LMT_FB_LATE_OVER);                             /* more than the queue holds: the normal walk would have drawn the rest stock */
    memcpy(lb_lt_q, mq, n * sizeof mq[0]); lb_lt_n = n;
}
