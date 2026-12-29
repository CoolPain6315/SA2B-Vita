/* sa2v_cull.c: the exact mesh-set frustum cull (Phase 2 2f part 2; contract and proof: sa2v_cull.h). Reads only the
 * D3D9 front end's state and the guest-heap copies the front end keeps (shader tokens, declaration elements, vertex
 * buffer stores); writes nothing but its own caches and counters. */
#include "sa2v_cull.h"
#include "sa2v_d3d9.h"
#include "sa2v_rt.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

uint32_t sa2v_cull_counts[SA2V_CULL_NCOUNT];
enum { C_TEST, C_CULL, C_RTGT, C_PROG, C_LAYOUT, C_KEEP, C_EVAL, C_BOX, C_VERTS, C_VCHK, C_VBAD, C_VTIGHT, C_PASS, C_BOXV };
int sa2v_cull_verify;   /* mdraw 12-12 (run.cfg / ab_live cdw_cull=2): every would-cull draw is drawn anyway and re-checked per vertex */
int sa2v_cull_timing;   /* mdraw 12-12b (cdw_cull=3): cull on + the cost lines (CULLT) */
int sa2v_cull_minv;     /* mdraw 12-12b (cdw_cull_minv=N): draws fetching fewer than N vertices are not tested */
/* cost accounting (CULLT line): clock units are 1 us on the Vita (sceKernelGetProcessTimeWide, ~0.7 us a read), 1 ns on
 * the host. Per call site (0 chunkdraw COM route, 1 packet replay, 2 land_nat3 M4 direct): tests, culls, and in timing
 * mode the time of the draw call that follows the test (kept: the full route; culled: the armed route). Groups: runs of
 * tests between two plane evaluations (one constant set = in practice one model); "all culled" = every test of the run
 * culled, i.e. the whole model was invisible and its state list was paid for nothing. */
#if defined(__arm__)
#  include <psp2/kernel/processmgr.h>
static inline uint64_t cull_now(void) { return sceKernelGetProcessTimeWide(); }
#  define CULL_UNIT 1.0
#else
#  include <time.h>
static inline uint64_t cull_now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec; }
#  define CULL_UNIT 1000.0
#endif
static struct {
    uint64_t test, eval, box, fcur, fmax, tmax, bmax, emax, dsum[3][2];
    uint32_t dn[3][2], site[3][2], grp, gall, galld, gn, gok, frames_t, minv_skip;
} ct;
static void grp_close(void) { if (ct.gn) { ct.grp++; if (ct.gok) { ct.gall++; ct.galld += ct.gn; } } ct.gn = 0; ct.gok = 1; }
void sa2v_cull_site(int site, int culled, uint64_t t0) {
    ct.site[site][culled != 0]++;
    if (t0) { const uint64_t dt = cull_now() - t0; ct.dsum[site][culled != 0] += dt; ct.dn[site][culled != 0]++; }
}
uint64_t sa2v_cull_clock(void) { return sa2v_cull_timing ? cull_now() : 0; }

/* ------------------------------------------------------------------------------------------- program analysis */
enum { OP_MOV = 1, OP_ADD = 2, OP_SUB = 3, OP_MAD = 4, OP_MUL = 5, OP_DP3 = 8, OP_DP4 = 9, OP_DCL = 31, OP_DEF = 81 };
enum { RT_TEMP = 0, RT_INPUT = 1, RT_CONST = 2, RT_RASTOUT = 4, RT_OUTPUT = 6 };
enum { S_TEMP, S_POS, S_CONST, S_LIT };
#define MAXI 48                 /* slice instructions */
#define MAXC 24                 /* constant registers the slice reads */
#define MAXL 16                 /* def literals the slice reads */
typedef struct { uint8_t kind, neg, swz[4]; uint16_t num; } csrc;       /* num: temp / constant register, literal index */
typedef struct { uint8_t op, nsrc, dout, lanes; uint16_t dnum; csrc s[3]; } cins;   /* dout: the position output */
typedef struct {
    uint32_t id, gen, state;    /* state 0 empty, 1 ok, 2 refused */
    uint32_t nins, ncreg, nlit, depth;
    double eps;
    cins ins[MAXI];
    uint16_t creg[MAXC];
    float lit[MAXL][4];
    /* the last plane evaluation: the slice's constant registers as they were, and the planes L R B T E */
    float cval[MAXC][4];
    int have;
    double q[5][5], qm[5][5];
} vs_ent;
static vs_ent vs_tab[32];

static uint32_t tok_at(const uint8_t *p, uint32_t i) { uint32_t v; memcpy(&v, p + 4u * i, 4); return v; }
static unsigned reg_type(uint32_t t) { return ((t >> 28) & 7u) | ((t >> 8) & 0x18u); }

/* one decoded instruction of the whole program */
typedef struct { uint32_t op, dst, nsrc, src[3], rel, cond; } pins;
#define MAXP 512
static pins prog[MAXP];

/* parse + backward slice of the position lanes x, y, w; returns 1 = usable */
static int analyse(vs_ent *e, const uint8_t *code, uint32_t bytes) {
    const uint32_t n = bytes / 4u;
    if (n < 2) return 0;
    const uint32_t ver = tok_at(code, 0);
    if ((ver & 0xFFFF0000u) != 0xFFFE0000u || ((ver >> 8) & 0xFFu) < 2u) return 0;    /* vs_2_0 or later (instruction lengths) */
    const int sm3 = ((ver >> 8) & 0xFFu) >= 3u;
    int pos_in = -1, pos_out = sm3 ? -1 : 0;
    uint32_t np = 0, depth = 0;
    struct { uint16_t reg; float v[4]; } defs[64]; uint32_t ndef = 0;
    for (uint32_t i = 1; i < n;) {
        const uint32_t t = tok_at(code, i);
        if (t == 0x0000FFFFu) break;
        const uint32_t op = t & 0xFFFFu;
        if (op == 0xFFFEu) { i += 1u + ((t >> 16) & 0x7FFFu); continue; }   /* comment */
        const uint32_t len = (t >> 24) & 0xFu;
        if (i + 1u + len > n) return 0;
        if (op == 25u || op == 26u || op == 28u || op == 30u) return 0;  /* call, callnz, ret, label: subroutines */
        if (op == 27u || op == 38u || op == 40u || op == 41u) { depth++; i += 1u + len; continue; }   /* loop, rep, if, ifc */
        if (op == 29u || op == 39u || op == 43u) { if (!depth) return 0; depth--; i += 1u + len; continue; }   /* endloop, endrep, endif */
        if (op == 42u || op == 44u || op == 45u || op == 96u) { if (!depth) return 0; i += 1u + len; continue; }   /* else, break, breakc, breakp */
        if (op == OP_DCL) {
            if (len != 2) return 0;
            const uint32_t u = tok_at(code, i + 1), dtk = tok_at(code, i + 2), ty = reg_type(dtk), num = dtk & 0x7FFu;
            if ((u & 0x1Fu) == 0u && ((u >> 16) & 0xFu) == 0u) {          /* POSITION0 */
                if (ty == RT_INPUT) pos_in = (int)num;
                else if (ty == RT_OUTPUT) pos_out = (int)num;
            }
        } else if (op == OP_DEF) {
            if (len != 5 || ndef >= 64) return 0;
            const uint32_t dtk = tok_at(code, i + 1);
            defs[ndef].reg = (uint16_t)(dtk & 0x7FFu);
            for (int k = 0; k < 4; k++) { const uint32_t b = tok_at(code, i + 2 + (uint32_t)k); memcpy(&defs[ndef].v[k], &b, 4); }
            ndef++;
        } else if (op != 0u && op != 47u && op != 48u && len > 0) {       /* nop, defb, defi: nothing */
            if (np >= MAXP) return 0;
            pins *p = &prog[np++];
            memset(p, 0, sizeof *p);
            p->op = op; p->cond = depth > 0 || (t & (1u << 28)) != 0;   /* inside a loop / branch, or predicated */
            uint32_t k = i + 1, end = i + 1 + len;
            p->dst = tok_at(code, k++);
            if (p->dst & (1u << 13)) { p->rel = 1; k++; }
            while (k < end) {
                const uint32_t s = tok_at(code, k++);
                if (s & (1u << 13)) { p->rel = 1; k++; }
                if (p->nsrc < 3) p->src[p->nsrc] = s;
                p->nsrc++;
            }
        }
        i += 1u + len;
    }
    if (pos_in < 0 || pos_out < 0 || depth) return 0;
    const unsigned out_ty = sm3 ? RT_OUTPUT : RT_RASTOUT;
    /* needed lanes: temps r0..r31 and the position output */
    uint8_t need_t[32] = {0}; uint8_t need_o = 1u | 2u | 8u;            /* x, y, w */
    cins rev[MAXI]; uint32_t nr = 0;
    uint8_t cmark[256] = {0};
    int lit_of[256]; for (int k = 0; k < 256; k++) lit_of[k] = -1;
    for (uint32_t d = 0; d < ndef; d++) if (defs[d].reg < 256) lit_of[defs[d].reg] = (int)d;
    e->nlit = 0; e->ncreg = 0;
    int lit_idx[64]; for (int k = 0; k < 64; k++) lit_idx[k] = -1;
    for (uint32_t j = np; j-- > 0;) {
        const pins *p = &prog[j];
        const unsigned dty = reg_type(p->dst), dn = p->dst & 0x7FFu, mask = (p->dst >> 16) & 0xFu;
        uint8_t *need = dty == RT_TEMP && dn < 32 ? &need_t[dn] : (dty == out_ty && (int)dn == pos_out) ? &need_o : NULL;
        if (!need || !(mask & *need)) continue;
        const unsigned L = mask & *need;
        if (p->rel || p->cond || ((p->dst >> 20) & 0xFFu)) return 0;   /* relative, conditional, result modifier or shift */
        unsigned ns;
        switch (p->op) {
        case OP_MOV: ns = 1; break;
        case OP_ADD: case OP_SUB: case OP_MUL: case OP_DP3: case OP_DP4: ns = 2; break;
        case OP_MAD: ns = 3; break;
        default: return 0;                                               /* a position lane through anything else */
        }
        if (p->nsrc != ns || nr >= MAXI) return 0;
        *need &= (uint8_t)~L;
        cins *c = &rev[nr++];
        memset(c, 0, sizeof *c);
        c->op = (uint8_t)p->op; c->nsrc = (uint8_t)ns; c->lanes = (uint8_t)L;
        c->dout = need == &need_o; c->dnum = (uint16_t)dn;
        for (unsigned k = 0; k < ns; k++) {
            const uint32_t s = p->src[k];
            const unsigned sty = reg_type(s), sn = s & 0x7FFu, mod = (s >> 24) & 0xFu;
            if (mod > 1u) return 0;                                      /* only none / negate */
            csrc *cs = &c->s[k];
            cs->neg = (uint8_t)mod;
            for (int l = 0; l < 4; l++) cs->swz[l] = (uint8_t)((s >> (16 + 2 * l)) & 3u);
            /* the source lanes this instruction reads for the needed result lanes */
            unsigned rl = 0;
            if (p->op == OP_DP3) rl = (1u << cs->swz[0]) | (1u << cs->swz[1]) | (1u << cs->swz[2]);
            else if (p->op == OP_DP4) rl = (1u << cs->swz[0]) | (1u << cs->swz[1]) | (1u << cs->swz[2]) | (1u << cs->swz[3]);
            else for (int l = 0; l < 4; l++) if (L & (1u << l)) rl |= 1u << cs->swz[l];
            if (sty == RT_TEMP && sn < 32) { cs->kind = S_TEMP; cs->num = (uint16_t)sn; need_t[sn] |= (uint8_t)rl; }
            else if (sty == RT_INPUT && (int)sn == pos_in) { cs->kind = S_POS; }
            else if (sty == RT_CONST && sn < 256) {
                if (lit_of[sn] >= 0) {
                    const int d = lit_of[sn];
                    if (lit_idx[d] < 0) { if (e->nlit >= MAXL) return 0; lit_idx[d] = (int)e->nlit; memcpy(e->lit[e->nlit], defs[d].v, 16); e->nlit++; }
                    cs->kind = S_LIT; cs->num = (uint16_t)lit_idx[d];
                } else {
                    cs->kind = S_CONST; cs->num = (uint16_t)sn;
                    if (!cmark[sn]) { if (e->ncreg >= MAXC) return 0; cmark[sn] = 1; e->creg[e->ncreg++] = (uint16_t)sn; }
                }
            } else return 0;                                             /* other inputs, address / loop registers, ... */
        }
    }
    if (need_o) return 0;                                                /* a position lane never written */
    for (int k = 0; k < 32; k++) if (need_t[k]) return 0;               /* read of an unwritten temp */
    e->nins = nr;
    for (uint32_t k = 0; k < nr; k++) e->ins[k] = rev[nr - 1 - k];
    /* rounding depth (float32 roundings along the longest path): add/sub/mul 1, mad 2, dp3 3, dp4 4 */
    uint8_t dt[32][4]; memset(dt, 0, sizeof dt); uint8_t dmax = 0;
    for (uint32_t k = 0; k < nr; k++) {
        const cins *c = &e->ins[k];
        const uint8_t add = c->op == OP_MOV ? 0 : c->op == OP_MAD ? 2 : c->op == OP_DP3 ? 3 : c->op == OP_DP4 ? 4 : 1;
        uint8_t m = 0;
        for (unsigned s = 0; s < c->nsrc; s++) if (c->s[s].kind == S_TEMP) for (int l = 0; l < 4; l++) if (dt[c->s[s].num][l] > m) m = dt[c->s[s].num][l];
        const uint8_t v = (uint8_t)(m + add);
        if (!c->dout) for (int l = 0; l < 4; l++) if (c->lanes & (1u << l)) dt[c->dnum][l] = v;
        if (v > dmax) dmax = v;
    }
    e->depth = dmax;
    e->eps = ldexp(1.0, -12);
    if (dmax * ldexp(1.0, -21) > e->eps) e->eps = dmax * ldexp(1.0, -21);
    if (e->eps > ldexp(1.0, -8)) return 0;
    e->have = 0;
    return 1;
}

/* ------------------------------------------------------------------------------------------- plane evaluation */
typedef struct { double a[5], m[5]; } aff;      /* a: coefficients of v.x v.y v.z v.w and the constant; m >= 0: magnitude */
static aff tr[32][4];
static inline int aff_const(const aff *x) { return x->m[0] == 0 && x->m[1] == 0 && x->m[2] == 0 && x->m[3] == 0; }
static int eval_planes(vs_ent *e, const sa2v_gfx_state *st) {
    aff out[4]; memset(out, 0, sizeof out);
    for (uint32_t k = 0; k < e->nins; k++) {
        const cins *c = &e->ins[k];
        aff res[4];   /* every source lane is read before any lane is written (the destination may be a source) */
        for (int l = 0; l < 4; l++) {
            if (!(c->lanes & (1u << l))) continue;
            aff v[3][4];   /* per source: the lanes the op reads, already swizzled: lane i of the operand */
            for (unsigned s = 0; s < c->nsrc; s++) {
                const csrc *cs = &c->s[s];
                for (int i = 0; i < 4; i++) {
                    aff *x = &v[s][i];
                    const unsigned w = cs->swz[i];
                    if (cs->kind == S_TEMP) *x = tr[cs->num][w];
                    else {
                        memset(x, 0, sizeof *x);
                        if (cs->kind == S_POS) { x->a[w] = 1; x->m[w] = 1; }
                        else { const double k2 = cs->kind == S_LIT ? (double)e->lit[cs->num][w] : (double)st->vsf[cs->num][w]; x->a[4] = k2; x->m[4] = fabs(k2); }
                    }
                    if (cs->neg) for (int z = 0; z < 5; z++) x->a[z] = -x->a[z];
                }
            }
            aff r; memset(&r, 0, sizeof r);
            /* products: one factor must be structurally constant (its magnitude has no input part) */
            #define MULACC(A, B) do { const aff *a_ = (A), *b_ = (B); \
                if (aff_const(a_)) { for (int z = 0; z < 5; z++) { r.a[z] += a_->a[4] * b_->a[z]; r.m[z] += a_->m[4] * b_->m[z]; } } \
                else if (aff_const(b_)) { for (int z = 0; z < 5; z++) { r.a[z] += b_->a[4] * a_->a[z]; r.m[z] += b_->m[4] * a_->m[z]; } } \
                else return 0; } while (0)
            switch (c->op) {
            case OP_MOV: r = v[0][l]; break;
            case OP_ADD: for (int z = 0; z < 5; z++) { r.a[z] = v[0][l].a[z] + v[1][l].a[z]; r.m[z] = v[0][l].m[z] + v[1][l].m[z]; } break;
            case OP_SUB: for (int z = 0; z < 5; z++) { r.a[z] = v[0][l].a[z] - v[1][l].a[z]; r.m[z] = v[0][l].m[z] + v[1][l].m[z]; } break;
            case OP_MUL: MULACC(&v[0][l], &v[1][l]); break;
            case OP_MAD: MULACC(&v[0][l], &v[1][l]); for (int z = 0; z < 5; z++) { r.a[z] += v[2][l].a[z]; r.m[z] += v[2][l].m[z]; } break;
            case OP_DP3: for (int i = 0; i < 3; i++) MULACC(&v[0][i], &v[1][i]); break;
            case OP_DP4: for (int i = 0; i < 4; i++) MULACC(&v[0][i], &v[1][i]); break;
            default: return 0;
            }
            #undef MULACC
            for (int z = 0; z < 5; z++) if (!isfinite(r.a[z]) || !isfinite(r.m[z])) return 0;
            res[l] = r;
        }
        for (int l = 0; l < 4; l++) if (c->lanes & (1u << l)) { if (c->dout) out[l] = res[l]; else tr[c->dnum][l] = res[l]; }
    }
    /* planes (inside >= 0): L = w + x, R = w - x, B = w + y, T = w - y, E = w */
    const aff *X = &out[0], *Y = &out[1], *W = &out[3];
    for (int z = 0; z < 5; z++) {
        e->q[0][z] = W->a[z] + X->a[z]; e->q[1][z] = W->a[z] - X->a[z];
        e->q[2][z] = W->a[z] + Y->a[z]; e->q[3][z] = W->a[z] - Y->a[z]; e->q[4][z] = W->a[z];
        e->qm[0][z] = e->qm[1][z] = W->m[z] + X->m[z];
        e->qm[2][z] = e->qm[3][z] = W->m[z] + Y->m[z];
        e->qm[4][z] = W->m[z];
    }
    return 1;
}

/* ------------------------------------------------------------------------------------------- declarations, boxes */
typedef struct { uint32_t id, gen, state, off, comps; } decl_ent;   /* state 1 ok, 2 refused */
static decl_ent decl_tab[32];
typedef struct { uint32_t vb, gen, wgen, off, stride, nv, comps, ok; float lo[4], hi[4]; } box_ent;
#define NBOX 2048u
static box_ent box_tab[NBOX];

static const sa2v_d3d_res *res_of(const sa2v_d3d9 *d, uint32_t id, unsigned kind) {
    if (!id || id > SA2V_COM_MAX_OBJ) return NULL;
    const sa2v_d3d_res *r = &d->res[id - 1u];
    return r->live && r->kind == kind ? r : NULL;
}

#if !defined(__arm__)
#include <stdlib.h>
/* host research harness: env SA2V_CULL_STATS=N prints the report every N tests (the harness ends with _exit) */
static long cull_every = -1;
static void cull_host_sink(const char *l) { fprintf(stderr, "CHUNKDRAW %s\n", l); }
static long cull_frames = -1;   /* env SA2V_CULL_FRAMES=N: the report every N frames that ran a test (mdraw) */
static void cull_host_stats(void) {
    if (cull_every < 0) { const char *e = getenv("SA2V_CULL_STATS"); cull_every = e ? atol(e) : 0; }
    if (cull_every > 0 && sa2v_cull_counts[C_TEST] % (uint32_t)cull_every == 0) sa2v_cull_report(cull_host_sink);
}
static void cull_host_frame(void) {
    if (cull_frames < 0) { const char *e = getenv("SA2V_CULL_FRAMES"); cull_frames = e ? atol(e) : 0; }
    if (cull_frames > 0 && sa2v_cull_counts[C_PASS] % (uint32_t)cull_frames == 0) sa2v_cull_report(cull_host_sink);
}
__attribute__((constructor)) static void cull_env(void) {   /* host: run.cfg cdw_cull=2 / 3 halves, cdw_cull_minv */
    const char *e = getenv("SA2V_CULL_VERIFY"); if (e) sa2v_cull_verify = atoi(e);
    e = getenv("SA2V_CULL_TIMING"); if (e) sa2v_cull_timing = atoi(e);
    e = getenv("SA2V_CULL_MINV"); if (e) sa2v_cull_minv = atoi(e);
}
#define CULL_HOST_STATS() cull_host_stats()
#define CULL_HOST_FRAME() cull_host_frame()
/* host mutant (TEST ONLY, env SA2V_CULL_MUT=1): the plane test culls boxes that reach up to 5 % of the magnitude inside a
 * plane, so visible draws are culled: the verify mode must count them BAD */
static int cull_mut = -1;
#define CULL_MUT_MARGIN(mm) ((cull_mut < 0 ? (cull_mut = getenv("SA2V_CULL_MUT") ? atoi(getenv("SA2V_CULL_MUT")) : 0) : cull_mut) ? 0.05 * (mm) : 0.0)
#else
#define CULL_HOST_FRAME() ((void)0)
#define CULL_MUT_MARGIN(mm) 0.0
#define CULL_HOST_STATS() ((void)0)
#endif
/* verify (sa2v_cull_verify, mdraw 2026-12-12): a draw the test would cull is re-checked from scratch, independent of the
 * double-precision plane forms, the margin and both caches (planes per constants, boxes per wgen): every fetched vertex is
 * read again from the buffer store as it is NOW and run through the program's position slice in float32 (the GPU's
 * order: mad = mul then add, dp = left-to-right sums) with the constants as they are NOW. The draw is bad when no clip
 * half-space (w+x, w-x, w+y, w-y, w) has every vertex strictly negative (it could produce a pixel); tight when the cull
 * holds but not against a 1 % enlarged frustum (1.01 w +- x, 1.01 w +- y, w + 2^-10) -- informational: a visible pop at
 * the screen edge would show up here first. The caller always draws (sa2v_cull_test returns 0 in verify mode). */
static float vf_src(const vs_ent *e, const sa2v_gfx_state *st, const csrc *cs, int lane, float t[32][4], const float pos[4]) {
    const unsigned w = cs->swz[lane];
    const float v = cs->kind == S_TEMP ? t[cs->num][w] : cs->kind == S_POS ? pos[w] : cs->kind == S_LIT ? e->lit[cs->num][w] : st->vsf[cs->num][w];
    return cs->neg ? -v : v;
}
static int vf_vertex(const vs_ent *e, const sa2v_gfx_state *st, const float pos[4], float out[4]) {
    float t[32][4]; memset(t, 0, sizeof t);
    for (uint32_t k = 0; k < e->nins; k++) {
        const cins *c = &e->ins[k];
        float res[4] = {0, 0, 0, 0};
        for (int l = 0; l < 4; l++) {
            if (!(c->lanes & (1u << l))) continue;
            volatile float r;   /* volatile: one float32 rounding per operation (no contraction into fma, no excess precision) */
            switch (c->op) {
            case OP_MOV: r = vf_src(e, st, &c->s[0], l, t, pos); break;
            case OP_ADD: r = vf_src(e, st, &c->s[0], l, t, pos) + vf_src(e, st, &c->s[1], l, t, pos); break;
            case OP_SUB: r = vf_src(e, st, &c->s[0], l, t, pos) - vf_src(e, st, &c->s[1], l, t, pos); break;
            case OP_MUL: r = vf_src(e, st, &c->s[0], l, t, pos) * vf_src(e, st, &c->s[1], l, t, pos); break;
            case OP_MAD: { volatile float m = vf_src(e, st, &c->s[0], l, t, pos) * vf_src(e, st, &c->s[1], l, t, pos); r = m + vf_src(e, st, &c->s[2], l, t, pos); } break;
            case OP_DP3: case OP_DP4: {
                volatile float a = 0; const int n = c->op == OP_DP3 ? 3 : 4;
                for (int i = 0; i < n; i++) { volatile float m = vf_src(e, st, &c->s[0], i, t, pos) * vf_src(e, st, &c->s[1], i, t, pos); a = a + m; }
                r = a; } break;
            default: return 0;
            }
            res[l] = r;
        }
        for (int l = 0; l < 4; l++) if (c->lanes & (1u << l)) { if (c->dout) out[l] = res[l]; else t[c->dnum][l] = res[l]; }
    }
    return 1;
}
static void vf_check(const vs_ent *e, const sa2v_gfx_state *st, const uint8_t *p, uint32_t nv, uint32_t stride, uint32_t comps) {
    sa2v_cull_counts[C_VCHK]++;
    unsigned strict = 31u, wide = 31u;   /* planes every vertex is outside of so far */
    for (uint32_t v = 0; v < nv && (strict | wide); v++, p += stride) {
        float pos[4] = {0, 0, 0, 1.0f}, o[4] = {0, 0, 0, 0};
        for (uint32_t i = 0; i < comps; i++) memcpy(&pos[i], p + 4u * i, 4);
        if (!vf_vertex(e, st, pos, o)) { strict = wide = 0; break; }
        const float x = o[0], y = o[1], w = o[3], W = 1.01f * w;
        const float q[5] = {w + x, w - x, w + y, w - y, w}, qw[5] = {W + x, W - x, W + y, W - y, w + 0x1p-10f};
        for (int k = 0; k < 5; k++) { if (!(q[k] < 0)) strict &= ~(1u << k); if (!(qw[k] < 0)) wide &= ~(1u << k); }
    }
    if (!strict) sa2v_cull_counts[C_VBAD]++;
    else if (!wide) sa2v_cull_counts[C_VTIGHT]++;
}

static int cull_test_body(sa2v_d3d9 *d, uint32_t prim, uint32_t start, uint32_t count);
/* timing mode (sa2v_cull_timing): the whole test, plane evaluations (k 1), box builds (k 2); per-frame sum and maxima */
#define CULL_T0() const uint64_t ct0_ = sa2v_cull_timing ? cull_now() : 0
#define CULL_T1(k) do { if (sa2v_cull_timing) { const uint64_t dt_ = cull_now() - ct0_; if ((k) == 1) { ct.eval += dt_; if (dt_ > ct.emax) ct.emax = dt_; } \
                        else { ct.box += dt_; if (dt_ > ct.bmax) ct.bmax = dt_; } } } while (0)
int sa2v_cull_test(sa2v_d3d9 *d, uint32_t prim, uint32_t start, uint32_t count) {
    { static uint32_t lastf = ~0u; if (d->frames != lastf) {   /* frames with a test (the per-frame denominator) */
        lastf = d->frames; sa2v_cull_counts[C_PASS]++; CULL_HOST_FRAME();
        if (ct.fcur > ct.fmax) ct.fmax = ct.fcur;
        ct.fcur = 0; grp_close(); } }
    if (__builtin_expect(sa2v_cull_minv > 0, 0) && (prim == 4u ? 3u * count : count + 2u) < (uint32_t)sa2v_cull_minv) { ct.minv_skip++; return 0; }
    if (__builtin_expect(!sa2v_cull_timing, 1)) return cull_test_body(d, prim, start, count);
    const uint64_t t0 = cull_now();
    const int r = cull_test_body(d, prim, start, count);
    const uint64_t dt = cull_now() - t0;
    ct.test += dt; ct.fcur += dt; if (dt > ct.tmax) ct.tmax = dt;
    return r;
}
static int cull_test_body(sa2v_d3d9 *d, uint32_t prim, uint32_t start, uint32_t count) {
    SA2V_DLO_FLUSH(__LINE__);   /* dl_obj: the test reads the constants */
    sa2v_cull_counts[C_TEST]++;
    CULL_HOST_STATS();
    const sa2v_gfx_state *st = &d->st;
    /* target and viewport */
    const sa2v_d3d_res *rt = res_of(d, st->rt[0], SA2V_T_SURFACE);
    if (prim < 4u || prim > 6u || !count || !rt || !rt->implicit || rt->usage != 1u
        || st->vp.x || st->vp.y || st->vp.w != rt->w || st->vp.h != rt->h) { sa2v_cull_counts[C_RTGT]++; return 0; }
    /* program */
    vs_ent *e = &vs_tab[st->vs & 31u];
    if (e->id != st->vs || e->gen != d->res_gen || !e->state) {
        const sa2v_d3d_res *r = res_of(d, st->vs, SA2V_T_VS);
        memset(e, 0, sizeof *e);
        e->id = st->vs; e->gen = d->res_gen;
        e->state = r && r->store && r->aux && analyse(e, d->rt->mem + r->store, r->aux) ? 1u : 2u;
    }
    if (e->state != 1u) { sa2v_cull_counts[C_PROG]++; return 0; }
    /* declaration: POSITION0 on stream 0 */
    decl_ent *de = &decl_tab[st->decl & 31u];
    if (de->id != st->decl || de->gen != d->res_gen || !de->state) {
        const sa2v_d3d_res *r = res_of(d, st->decl, SA2V_T_DECL);
        de->id = st->decl; de->gen = d->res_gen; de->state = 2;
        if (r && r->store && r->aux >= 8u) {
            const uint8_t *el = d->rt->mem + r->store;
            for (uint32_t k = 0; k + 8u <= r->aux; k += 8u) {
                uint16_t sn, off; memcpy(&sn, el + k, 2); memcpy(&off, el + k + 2, 2);
                if (sn == 0xFFu) break;
                const uint8_t type = el[k + 4], method = el[k + 5], usage = el[k + 6], uidx = el[k + 7];
                if (usage != 0u || uidx != 0u) continue;
                if (sn == 0u && method == 0u && (type == 2u || type == 3u)) { de->state = 1; de->off = off; de->comps = type == 2u ? 3u : 4u; }
                break;
            }
        }
    }
    const sa2v_gfx_stream *s0 = &st->stream[0];
    const sa2v_d3d_res *vb = res_of(d, s0->vb, SA2V_T_VB);
    if (de->state != 1u || !vb || !vb->store || s0->freq != 1u || !s0->stride) { sa2v_cull_counts[C_LAYOUT]++; return 0; }
    /* planes for the current constants */
    int same = e->have;
    for (uint32_t k = 0; same && k < e->ncreg; k++) if (memcmp(e->cval[k], st->vsf[e->creg[k]], 16)) same = 0;
    if (!same) {
        sa2v_cull_counts[C_EVAL]++; grp_close();
        for (uint32_t k = 0; k < e->ncreg; k++) memcpy(e->cval[k], st->vsf[e->creg[k]], 16);
        { CULL_T0(); e->have = eval_planes(e, st) ? 1 : -1; CULL_T1(1); }
    }
    if (e->have != 1) { sa2v_cull_counts[C_PROG]++; return 0; }   /* -1: not affine for these constants (kept until they change) */
    /* the box of the fetched positions */
    const uint32_t nv = prim == 4u ? 3u * count : count + 2u;
    const uint64_t off = (uint64_t)s0->offset + (uint64_t)start * s0->stride + de->off;
    const uint64_t last = off + (uint64_t)(nv - 1u) * s0->stride + 4u * de->comps;
    if (last > vb->w || last > vb->store_bytes) { sa2v_cull_counts[C_LAYOUT]++; return 0; }
    const uint32_t h = ((s0->vb * 2654435761u) ^ ((uint32_t)off * 40503u) ^ (nv * 97u)) & (NBOX - 1u);
    box_ent *b = &box_tab[h];
    if (b->vb != s0->vb || b->gen != d->res_gen || b->wgen != vb->wgen || b->off != (uint32_t)off || b->stride != s0->stride
        || b->nv != nv || b->comps != de->comps) {
        sa2v_cull_counts[C_BOX]++; sa2v_cull_counts[C_BOXV] += nv;
        CULL_T0();
        b->vb = s0->vb; b->gen = d->res_gen; b->wgen = vb->wgen; b->off = (uint32_t)off; b->stride = s0->stride; b->nv = nv; b->comps = de->comps;
        b->ok = 1;
        for (int i = 0; i < 4; i++) { b->lo[i] = INFINITY; b->hi[i] = -INFINITY; }
        if (de->comps == 3u) b->lo[3] = b->hi[3] = 1.0f;
        const uint8_t *p = d->rt->mem + vb->store + (uint32_t)off;
        for (uint32_t v = 0; v < nv; v++, p += s0->stride)
            for (uint32_t i = 0; i < de->comps; i++) {
                float f; memcpy(&f, p + 4u * i, 4);
                if (!isfinite(f)) b->ok = 0;
                if (f < b->lo[i]) b->lo[i] = f;
                if (f > b->hi[i]) b->hi[i] = f;
            }
        CULL_T1(2);
    }
    if (!b->ok) { sa2v_cull_counts[C_LAYOUT]++; return 0; }
    for (int pl = 0; pl < 5; pl++) {
        const double *q = e->q[pl], *m = e->qm[pl];
        double mx = q[4], mm = m[4];
        for (int i = 0; i < 4; i++) {
            const double lo = b->lo[i], hi = b->hi[i];
            mx += q[i] >= 0 ? q[i] * hi : q[i] * lo;
            mm += m[i] * (fabs(lo) > fabs(hi) ? fabs(lo) : fabs(hi));
        }
        if (mx + e->eps * mm < CULL_MUT_MARGIN(mm)) {
            sa2v_cull_counts[C_CULL]++; sa2v_cull_counts[C_VERTS] += nv; ct.gn++;
            if (__builtin_expect(sa2v_cull_verify, 0)) { vf_check(e, st, d->rt->mem + vb->store + (uint32_t)off, nv, s0->stride, de->comps); return 0; }
            return 1;
        }
    }
    sa2v_cull_counts[C_KEEP]++; ct.gn++; ct.gok = 0;
    return 0;
}

void sa2v_cull_reset(void) { memset(sa2v_cull_counts, 0, sizeof sa2v_cull_counts); memset(&ct, 0, sizeof ct); }
void sa2v_cull_report(void (*sink)(const char *)) {
    char line[560];
    const uint32_t *c = sa2v_cull_counts;
    snprintf(line, sizeof line, "CULL tests %u, culled %u (%u vertices), drawn: box inside/crossing %u, not provable: target/viewport %u, program %u, layout/buffer %u; "
             "plane evaluations %u, boxes built %u (%u vertices read) | frames %u | verify %d: checked %u BAD %u tight %u",
             c[C_TEST], c[C_CULL], c[C_VERTS], c[C_KEEP], c[C_RTGT], c[C_PROG], c[C_LAYOUT], c[C_EVAL], c[C_BOX], c[C_BOXV], c[C_PASS],
             sa2v_cull_verify, c[C_VCHK], c[C_VBAD], c[C_VTIGHT]);
    sink(line);
    /* cost line. clock read cost r: measured here (back-to-back reads); "net" subtracts one read per timed interval
     * (a test interval also holds its nested evaluation / box reads: 2 each) */
    uint64_t r0 = cull_now(), r1 = r0; for (int i = 0; i < 256; i++) r1 = cull_now();
    const double rd = (double)(r1 - r0) / 256.0, U = CULL_UNIT, F = c[C_PASS] ? (double)c[C_PASS] : 1.0;
    const double tnet = (double)ct.test - rd * ((double)c[C_TEST] + 2.0 * c[C_EVAL] + 2.0 * c[C_BOX]);
    const double ka = ct.dn[0][0] + ct.dn[1][0] + ct.dn[2][0], kc = ct.dn[0][1] + ct.dn[1][1] + ct.dn[2][1];
    const double kd = (double)(ct.dsum[0][0] + ct.dsum[1][0] + ct.dsum[2][0]), cd = (double)(ct.dsum[0][1] + ct.dsum[1][1] + ct.dsum[2][1]);
    const double kmean = ka ? kd / ka - rd : 0, cmean = kc ? cd / kc - rd : 0;
    snprintf(line, sizeof line, "CULLT timing %d minv %d (skipped %u) | sites tests/culled: com %u/%u packet %u/%u l3 %u/%u | groups %u, all culled %u (%u draws) | "
             "clock read %.3f us",
             sa2v_cull_timing, sa2v_cull_minv, ct.minv_skip, ct.site[0][0] + ct.site[0][1], ct.site[0][1], ct.site[1][0] + ct.site[1][1], ct.site[1][1],
             ct.site[2][0] + ct.site[2][1], ct.site[2][1], ct.grp, ct.gall, ct.galld, rd / U);
    sink(line);
    if (!sa2v_cull_timing) return;
    snprintf(line, sizeof line, "CULLT us per frame: tests %.3f net %.3f (evals %.3f, boxes %.3f), max frame %.1f, max test %.1f eval %.1f box %.1f | draw call after the test us: "
             "kept %.2f culled %.2f -> saved per frame %.3f, minus net tests %.3f (> 0: the cull pays on this core)",
             ct.test / U / F, tnet / U / F, ct.eval / U / F, ct.box / U / F, (double)ct.fmax / U, (double)ct.tmax / U, (double)ct.emax / U, (double)ct.bmax / U,
             kmean / U, cmean / U, (kmean - cmean) * c[C_CULL] / U / F, ((kmean - cmean) * c[C_CULL] - tnet) / U / F);
    sink(line);
}
