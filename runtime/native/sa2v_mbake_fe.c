/* ce60-mbake milestone 1b: front-end (D3D) census of the model draw 0x42BED0 (HOST ONLY tool, docs/MBAKE_DESIGN_20261205.md s.4 step 2).
 * SA2V_MBK_FE=1 (with SA2V_MBK_CENSUS=1, which arms the hooks in body_42b5a0). Per (caller class, model) a few calls are sampled; in each the
 * land bake's FE tap records every draw's resolved state. Sample 1 is the reference; later samples are compared draw by draw:
 *   SET   a VS / PS register / render state / sampler that differs from the state at the call's start (the model draw set it)
 *   VAR   it differs from the reference sample
 *   a register that is SET in some sample and VAR is a "model-written varying constant": a replay must compute it per call. For those the
 *   tool searches guest windows (the heap context block, the matrix tables, the light / colour globals) for 16 bytes equal to the register in
 *   EVERY sample (GUEST class: the replay copies them into a header row), else they stay UNEXPLAINED.
 * Also per model: draw sequence stable (count / prim / vb id / offset / decl / shader pair / textures), vertex buffers written during the call
 * (unlocks), UP draws, the FE exit state (registers set by the call, exit values stable).
 * Output (stderr): MBKF lines, every 600 passes of 0x42BED0 (the harness never runs atexit). */
#if !defined(__vita__)
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include "sa2v_d3d9.h"

extern void (*sa2v_d3d9_lbk_tap)(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g);
const sa2v_gfx_state *sa2v_d3d9_lbk_state(void);
struct sa2v_d3d9 *sa2v_d3d9_lbk_dev(void);

#define FD 32u            /* draws per call kept */
#define FM 1024u          /* models */
#define NS 6u             /* samples per model */
#define NCAND 4u
typedef struct { uint32_t kind, prim, cnt, verts, sv, bv, mv, si, vb, voff, vstr, ib, decl, vs, ps, tex[4]; } fdesc;
typedef struct { fdesc d; sa2v_gfx_state st; } fdraw;
typedef struct { uint32_t setv[8], setp[8], varv[8], varp[8], rsset[8], rsvar[8]; uint32_t cand_v[256][NCAND], cand_p[256][NCAND]; uint8_t ncv[256], ncp[256]; uint32_t rowv[256], rowp[256]; uint8_t desc_var, tex_var, ss_var, texset, ssset; uint8_t texv_any, ssv_any; } fpos;
typedef struct { uint32_t cls, model, calls, samples, nd, seq_bad, unlocks, ups, exit_var; fdraw *ref; fpos *pos; sa2v_gfx_state *ref_exit; uint32_t exv[8], exp_[8], exrs[8]; } fmdl;
static fmdl fm[FM]; static unsigned nfm;
static int on = -1; static int cur = -1; static unsigned cur_nd, cur_samp; static int cur_seq_bad;
static sa2v_gfx_state *st0; static uint32_t un0, up0; static uint8_t *G;
static uint64_t passes;
void sa2v_lf_chain_pub(const uint8_t *g, const float *top, int p24, float A[16], float B[16], float M1160[16], float M14E0[16]);
static float rows[32][4];   /* the chain's outputs for the call's matrix-stack top, p24 = 0 (rows 0-15) and 1 (16-31): A, B, the two tables transposed */
static void rows_of(const uint8_t *g) {
    const uint32_t mt = *(const uint32_t *)(g + 0x01A557FCu); float top[12]; memcpy(top, g + mt, 48);
    for (int p = 0; p < 2; p++) { float A[16], B[16], M1[16], M2[16]; sa2v_lf_chain_pub(g, top, p, A, B, M1, M2);
        memcpy(rows[16 * p], A, 64); memcpy(rows[16 * p + 4], B, 64);
        for (int k = 0; k < 4; k++) for (int j = 0; j < 4; j++) { rows[16 * p + 8 + k][j] = M1[4 * j + k]; rows[16 * p + 12 + k][j] = M2[4 * j + k]; } }
}
static uint32_t rowmask(const float v[4]) { uint32_t m = 0; for (unsigned k = 0; k < 32; k++) if (!memcmp(rows[k], v, 16)) m |= 1u << k; return m; }

/* guest windows searched for a register's 16 bytes (GUEST class) */
static const uint32_t win[][2] = { {0x02C41000u, 0x02C44000u}, {0x01AF1000u, 0x01AF2000u}, {0x01A55000u, 0x01A56000u}, {0x025EF000u, 0x025F1000u},
                                   {0x01933000u, 0x01935000u}, {0x0174F000u, 0x01750000u} };
static unsigned find16(const float v[4], uint32_t *out, unsigned max) {
    unsigned n = 0;
    for (unsigned w = 0; w < sizeof win / sizeof win[0] && n < max; w++)
        for (uint32_t a = win[w][0]; a + 16u <= win[w][1] && n < max; a += 4u) if (!memcmp(G + a, v, 16)) out[n++] = a;
    return n;
}
static void cand_update(uint32_t *c, uint8_t *nc, const float v[4], int first) {
    if (first) { *nc = (uint8_t)find16(v, c, NCAND); if (!*nc) *nc = 0xFF; return; }   /* 0xFF = no candidate ever */
    if (*nc == 0xFF) return;
    unsigned k = 0; for (unsigned i = 0; i < *nc; i++) if (!memcmp(G + c[i], v, 16)) c[k++] = c[i];
    *nc = k ? (uint8_t)k : 0xFF;
}
static unsigned fm_find(uint32_t cls, uint32_t model) {
    for (unsigned i = 0; i < nfm; i++) if (fm[i].cls == cls && fm[i].model == model) return i;
    if (nfm < FM) { fm[nfm].cls = cls; fm[nfm].model = model; return nfm++; }
    return FM;
}
static void desc_of(fdesc *o, int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g) {
    memset(o, 0, sizeof *o);
    o->kind = (uint32_t)kind; o->prim = g->prim; o->cnt = g->prim_count; o->verts = g->vertices; o->sv = g->start_vertex; o->bv = g->base_vertex; o->mv = g->min_vertex;
    o->si = g->start_index; o->decl = st->decl; o->vs = st->vs; o->ps = st->ps; o->ib = g->up ? 0 : st->indices;
    if (!g->up) { o->vb = st->stream[0].vb; o->voff = st->stream[0].offset; o->vstr = st->stream[0].stride; } else o->vstr = g->stride;
    for (int k = 0; k < 4; k++) o->tex[k] = st->tex[k];
}
static void tap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g) {
    if (cur < 0) return;
    fmdl *m = &fm[cur]; const unsigned di = cur_nd++;
    if (di >= FD) { cur_seq_bad = 1; return; }
    fdesc d; desc_of(&d, kind, st, g);
    if (cur_samp == 0) {
        if (!m->ref) { m->ref = calloc(FD, sizeof *m->ref); m->pos = calloc(FD, sizeof *m->pos); }
        if (!m->ref || !m->pos) { cur = -1; return; }
        m->ref[di].d = d; memcpy(&m->ref[di].st, st, sizeof *st);
        fpos *p = &m->pos[di];
        for (int k = 0; k < 4; k++) { if (st->tex[k] != st0->tex[k]) p->texset |= (uint8_t)(1u << k); if (memcmp(st->ss[k], st0->ss[k], sizeof st->ss[k])) p->ssset |= (uint8_t)(1u << k); }
        for (unsigned r = 0; r < 256; r++) {
            if (memcmp(st->vsf[r], st0->vsf[r], 16)) { p->setv[r >> 5] |= 1u << (r & 31); cand_update(p->cand_v[r], &p->ncv[r], st->vsf[r], 1); p->rowv[r] = rowmask(st->vsf[r]); }
            if (memcmp(st->psf[r], st0->psf[r], 16)) { p->setp[r >> 5] |= 1u << (r & 31); cand_update(p->cand_p[r], &p->ncp[r], st->psf[r], 1); p->rowp[r] = rowmask(st->psf[r]); }
            if (st->rs[r] != st0->rs[r]) p->rsset[r >> 5] |= 1u << (r & 31);
        }
        return;
    }
    if (di >= m->nd) { cur_seq_bad = 1; return; }
    const fdraw *rf = &m->ref[di]; fpos *p = &m->pos[di];
    if (memcmp(&rf->d, &d, offsetof(fdesc, tex))) p->desc_var = 1, cur_seq_bad = 1;
    for (int k = 0; k < 4; k++) {   /* a texture / sampler the call SET (differs from the call's start) and that differs from the reference */
        if (st->tex[k] != st0->tex[k]) p->texset |= (uint8_t)(1u << k);
        if (rf->d.tex[k] != d.tex[k]) p->texv_any |= (uint8_t)(1u << k);
        if (memcmp(st->ss[k], st0->ss[k], sizeof st->ss[k])) p->ssset |= (uint8_t)(1u << k);
        if (memcmp(rf->st.ss[k], st->ss[k], sizeof st->ss[k])) p->ssv_any |= (uint8_t)(1u << k);
    }
    p->tex_var = (p->texset & p->texv_any) != 0; p->ss_var = (p->ssset & p->ssv_any) != 0;
    for (unsigned r = 0; r < 256; r++) {
        const int sv = memcmp(st->vsf[r], st0->vsf[r], 16) != 0, sp = memcmp(st->psf[r], st0->psf[r], 16) != 0;
        if (sv) { const int first = !(p->setv[r >> 5] & (1u << (r & 31))); p->setv[r >> 5] |= 1u << (r & 31); cand_update(p->cand_v[r], &p->ncv[r], st->vsf[r], first); p->rowv[r] = (first ? ~0u : p->rowv[r]) & rowmask(st->vsf[r]); }
        if (sp) { const int first = !(p->setp[r >> 5] & (1u << (r & 31))); p->setp[r >> 5] |= 1u << (r & 31); cand_update(p->cand_p[r], &p->ncp[r], st->psf[r], first); p->rowp[r] = (first ? ~0u : p->rowp[r]) & rowmask(st->psf[r]); }
        if (memcmp(st->vsf[r], rf->st.vsf[r], 16)) p->varv[r >> 5] |= 1u << (r & 31);
        if (memcmp(st->psf[r], rf->st.psf[r], 16)) p->varp[r >> 5] |= 1u << (r & 31);
        if (st->rs[r] != st0->rs[r]) p->rsset[r >> 5] |= 1u << (r & 31);
        if (st->rs[r] != rf->st.rs[r]) p->rsvar[r >> 5] |= 1u << (r & 31);
    }
}
void sa2v_mbkf_begin(uint8_t *g, uint32_t cls, uint32_t model) {
    if (on < 0) { const char *e = getenv("SA2V_MBK_FE"); on = e && *e == '1'; }
    cur = -1; passes++;
    if (!on) return;
    const unsigned mi = fm_find(cls, model); if (mi >= FM) return;
    fmdl *m = &fm[mi]; const uint32_t c = ++m->calls;
    if (m->samples >= NS || !(c >= 3u && (c <= 5u || c % 60u == 0u))) return;
    const sa2v_gfx_state *st = sa2v_d3d9_lbk_state(); struct sa2v_d3d9 *d = sa2v_d3d9_lbk_dev(); if (!st || !d) return;
    if (!st0) st0 = malloc(sizeof *st0);
    if (!st0) return;
    memcpy(st0, st, sizeof *st); G = g; rows_of(g);
    un0 = d->stats.unlocks; up0 = d->stats.draws_up;
    cur = (int)mi; cur_nd = 0; cur_samp = m->samples; cur_seq_bad = 0; sa2v_d3d9_lbk_tap = tap;
}
static void report(void);
void sa2v_mbkf_end(void) {
    if (cur >= 0) {
        fmdl *m = &fm[cur]; struct sa2v_d3d9 *d = sa2v_d3d9_lbk_dev(); const sa2v_gfx_state *st = sa2v_d3d9_lbk_state();
        sa2v_d3d9_lbk_tap = NULL;
        m->unlocks += d->stats.unlocks - un0; m->ups += d->stats.draws_up - up0;
        if (cur_samp == 0) { m->nd = cur_nd > FD ? FD : cur_nd; m->ref_exit = malloc(sizeof *st); if (m->ref_exit) memcpy(m->ref_exit, st, sizeof *st); }
        else if (cur_nd != m->nd) cur_seq_bad = 1;
        for (unsigned r = 0; r < 256; r++) {
            if (memcmp(st->vsf[r], st0->vsf[r], 16)) m->exv[r >> 5] |= 1u << (r & 31);
            if (memcmp(st->psf[r], st0->psf[r], 16)) m->exp_[r >> 5] |= 1u << (r & 31);
            if (st->rs[r] != st0->rs[r]) m->exrs[r >> 5] |= 1u << (r & 31);
        }
        if (cur_samp && m->ref_exit && (memcmp(st->tex, m->ref_exit->tex, sizeof st->tex) || st->vs != m->ref_exit->vs || st->ps != m->ref_exit->ps || st->decl != m->ref_exit->decl)) m->exit_var++;
        if (cur_seq_bad) m->seq_bad++;
        m->samples++; cur = -1;
    }
    if (on > 0 && passes % 600u == 0u) report();
}
static int nbits(const uint32_t *m, unsigned n) { int k = 0; for (unsigned i = 0; i < n; i++) k += __builtin_popcount(m[i]); return k; }
static void report(void) {
    static const char *const nm[5] = { "qflush", "objhelp", "deform", "land", "other" };
    unsigned tot[5][6]; memset(tot, 0, sizeof tot);   /* per class: models sampled>=3, seq ok, no unexplained, all ok (+tex stable), calls of ok models, calls */
    unsigned nunx_reg[2][256]; memset(nunx_reg, 0, sizeof nunx_reg);
    fprintf(stderr, "MBKF report after %llu passes, %u models\n", (unsigned long long)passes, nfm);
    for (unsigned i = 0; i < nfm; i++) {
        fmdl *m = &fm[i]; const unsigned c = m->cls < 5 ? m->cls : 4; tot[c][5] += m->calls;
        if (m->samples < 3 || !m->pos) continue;
        tot[c][0]++;
        int unx = 0, guest = 0, setvar = 0, texvar = 0, rsvar = 0, row = 0;
        char ub[400]; int uo = 0; ub[0] = 0;
        for (unsigned di = 0; di < m->nd; di++) {
            const fpos *p = &m->pos[di]; texvar |= p->tex_var; texvar |= p->ss_var << 1;
            for (unsigned r = 0; r < 256; r++) {
                const uint32_t b = 1u << (r & 31);
                if ((p->setv[r >> 5] & b) && (p->varv[r >> 5] & b)) { setvar++; if (p->rowv[r]) row++; else if (p->ncv[r] != 0xFF && p->ncv[r]) guest++; else { unx++; nunx_reg[0][r]++; if (uo < 360) uo += snprintf(ub + uo, sizeof ub - (size_t)uo, " d%u:vs%u", di, r); } }
                if ((p->setp[r >> 5] & b) && (p->varp[r >> 5] & b)) { setvar++; if (p->rowp[r]) row++; else if (p->ncp[r] != 0xFF && p->ncp[r]) guest++; else { unx++; nunx_reg[1][r]++; if (uo < 360) uo += snprintf(ub + uo, sizeof ub - (size_t)uo, " d%u:ps%u", di, r); } }
                if ((p->rsset[r >> 5] & b) && (p->rsvar[r >> 5] & b)) rsvar++;
            }
        }
        const int seq_ok = m->seq_bad == 0;
        if (seq_ok) tot[c][1]++;
        if (seq_ok && !unx) tot[c][2]++;
        if (seq_ok && !unx && !texvar && !rsvar && !m->unlocks) { tot[c][3]++; tot[c][4] += m->calls; }
        fprintf(stderr, "MBKF model %s %08x calls %u samples %u draws %u (UP %u, VB unlocks %u) seq_bad %u | model-set varying: %d (ROW %d, GUEST %d, UNEXPLAINED %d%s) rs %d tex/ss var %d | exit sets VS %d PS %d RS %d exit_var %u\n",
                nm[c], m->model, m->calls, m->samples, m->nd, m->ups, m->unlocks, m->seq_bad, setvar, row, guest, unx, ub, rsvar, texvar, nbits(m->exv, 8), nbits(m->exp_, 8), nbits(m->exrs, 8), m->exit_var);
        if (guest && m->samples >= 3) {   /* the GUEST addresses of the first explained registers */
            int shown = 0;
            for (unsigned di = 0; di < m->nd && shown < 6; di++) { const fpos *p = &m->pos[di];
                for (unsigned r = 0; r < 256 && shown < 6; r++) { const uint32_t b = 1u << (r & 31);
                    if ((p->setv[r >> 5] & b) && (p->varv[r >> 5] & b) && p->ncv[r] && p->ncv[r] != 0xFF) { fprintf(stderr, "MBKF   guest d%u vs%u = [%08x]\n", di, r, p->cand_v[r][0]); shown++; }
                    if ((p->setp[r >> 5] & b) && (p->varp[r >> 5] & b) && p->ncp[r] && p->ncp[r] != 0xFF) { fprintf(stderr, "MBKF   guest d%u ps%u = [%08x]\n", di, r, p->cand_p[r][0]); shown++; } } }
        }
    }
    {   /* which chain row explains each ROW register (first row of the intersected mask; p24 rows 16-31) */
        static unsigned rh[2][256][33]; memset(rh, 0, sizeof rh);
        for (unsigned i = 0; i < nfm; i++) { fmdl *m = &fm[i]; if (m->samples < 3 || !m->pos) continue;
            for (unsigned di = 0; di < m->nd; di++) { const fpos *p = &m->pos[di];
                for (unsigned r = 0; r < 256; r++) { const uint32_t b = 1u << (r & 31);
                    if ((p->setv[r >> 5] & b) && (p->varv[r >> 5] & b)) rh[0][r][p->rowv[r] ? __builtin_ctz(p->rowv[r]) : 32]++;
                    if ((p->setp[r >> 5] & b) && (p->varp[r >> 5] & b)) rh[1][r][p->rowp[r] ? __builtin_ctz(p->rowp[r]) : 32]++; } } }
        for (int sp = 0; sp < 2; sp++) for (unsigned r = 0; r < 256; r++) { char b[300]; int o = 0;
            for (unsigned k = 0; k < 33; k++) if (rh[sp][r][k]) o += snprintf(b + o, sizeof b - (size_t)o, " %s%u:%u", k == 32 ? "none" : "row", k == 32 ? 0u : k, rh[sp][r][k]);
            if (o) fprintf(stderr, "MBKF rowmap %s%u:%s\n", sp ? "ps" : "vs", r, b); }
    }
    for (unsigned c = 0; c < 5; c++) if (tot[c][0])
        fprintf(stderr, "MBKF class %s: models sampled %u, sequence stable %u, no unexplained constant %u, fully bakeable (also tex/rs stable, no VB writes) %u = calls %u of %u\n",
                nm[c], tot[c][0], tot[c][1], tot[c][2], tot[c][3], tot[c][4], tot[c][5]);
    char b[1200]; int o = 0;
    for (int s = 0; s < 2; s++) for (unsigned r = 0; r < 256; r++) if (nunx_reg[s][r] && o < 1150) o += snprintf(b + o, sizeof b - (size_t)o, " %s%u:%u", s ? "ps" : "vs", r, nunx_reg[s][r]);
    fprintf(stderr, "MBKF unexplained registers (reg:draw positions):%s\n", b);
}
#endif
