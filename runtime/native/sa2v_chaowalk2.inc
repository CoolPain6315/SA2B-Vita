/* sa2v_chaowalk2.inc: chao_walker v2 (run.cfg chao_walker=5 on, 6 verify against the original, 8 on with phase timers; host fuzz SA2V_CHAO_WALKER=7).
 * Included by sa2v_chaowalk.c after walker_run(); v1 (modes 0-4) is unchanged and shares the helpers above.
 *
 * What v2 changes against v1 (every change is exact: same guest-visible writes, bit for bit; the verify mode proves it on the real garden):
 *  1. NATIVE INVERSE. v1 ran the translated guest functions 0x7806F0 -> 0x427040 -> 0x424FF0 once per vertex node (12-13 times per Chao per tick). On the
 *     ARM build that is ~8000 instructions of x87 emulation (every op in double with explicit 24-bit rounding, VFP<->core transfers) per call.
 *     inv3x4() is the same arithmetic as float C: 0x426BF0 (3x4 -> 4x4 transposed, last column 0 0 0 1), 0x424FF0 (2x2 minors, determinant, adjugate,
 *     generated from the x86 by tools/profile/gen_inv4.py into sa2v_chaowalk_inv4.inc), 0x425350 (x 1/det), 0x426BA0 (back to 3x4), or the identity
 *     matrix the game keeps at 0x1AF1A50 when |det| <= the epsilon at 0x89E8B4. All ops are float ops of float operands in the original's order;
 *     the FP exception flags are checked once with the rest of the node (underflow / overflow / invalid => the exact path, as for every other node).
 *  2. One FPSCR read per node (the node's own check and the vertex stage's check are merged: the flags are cumulative, nothing is written before it).
 *  3. The vertex stage's address-structure checks (about 50 overlap tests) are cached per node on the tuple they depend on (pure function of addresses).
 *  4. Vertex loop: the point transform is fused into the loop; the +-0.6 clamps use integer tests on the float bit patterns (a NaN input cannot hide:
 *     it always shows in the staged outputs, which are summed for the finite check); the finite-check sums use 3 independent accumulators.
 *  5. Identity scale (sx = sy = sz = 1.0f exactly): the 3x4 product with the scale matrix is a bit copy except for the sign of exact zeros, which the
 *     integer formula m_scale2() reproduces (derivation in the comment there).
 *  6. Rotation key angles: deg_u(u) = (float)u * 45/8192 (exact in float: u*45 < 2^22); deg_i likewise inside |i| <= 372827, else the double path.
 */
#ifndef WALK2_INC
#define WALK2_INC

#if defined(__arm__)
#define WALK_LINE_MASK 0x3FFFu
#else
#define WALK_LINE_MASK 0x3FFu
#endif

#include "sa2v_chaowalk_inv4.inc"

static int g_nc_relax;   /* set by the ne_chao engine around its walk: node_fast2 skips its finite-sum check */
/* neon25/26: last-tick pose + sin/cos memo for sa2v_chaowalk_pose_disp (100% bit-identical keyframe + trig bypass on display!) */
#define CW_DMEMO_N 512u
typedef struct {
    uint32_t node, curA, curB, tA, nA, tB, nB, wb, p0, r0;
    float pos[3];
    int32_t rr[3];
    float sc[6];   /* sz, cz, sy, cy, sx, cx */
} cw_dmemo_t;
static cw_dmemo_t cw_dmemo[CW_DMEMO_N];
static inline uint32_t cw_dmemo_idx(uint32_t node) { return ((node >> 4) ^ (node >> 13)) & (CW_DMEMO_N - 1u); }
static int g_prof;   /* mode 8 (or -DWALK_PROF on the host): phase timers; the clock read costs about a microsecond on the Vita, so only mode 8 pays it */
#ifdef WALK_PROF
#define P2_ON 1
#else
#define P2_ON g_prof
#endif
#define P2_T() (P2_ON ? w_now() : 0u)
#define P2_ADD(f_, t_) do { if (P2_ON) S2.f_ += w_now() - (t_); } while (0)
static struct {
    uint64_t calls, walked, declined, v1_used, nodes_fast, nodes_vertex, ex_flag, ex_decline, ex_vertex, ex_stack;
    uint64_t sc_id, sc_all, vc_hit, vc_miss, inv_ident, inv_all;
    uint64_t t_walk_ns, t_node_ns, t_vtx_ns, t_inv_ns, t_exact_ns, t_retry_ns, v_ok, v_bad, v_stack_diff;
    uint64_t fl_node, fl_vtx, fl_fin_node, fl_fin_vtx, flbits[8];
    uint64_t kf_steps, kf_calls, rot_nodes, rot_nodes_all3zero;
    uint64_t memo_loc_same, memo_loc_all, memo_p_same, memo_cz_same, memo_cz_all;
    uint64_t rt_try, rt_node, rt_mat, rt_pts, rt_nf, rt_ok, rt_decl;
} S2;
/* ---- stage timers (diagnostic; run.cfg walk_stages=1 with chao_walker=5; default off, one predictable branch per mark when off) ----
 * Chain timer: a mark charges the time since the previous mark to ONE stage and costs one clock read, so every interval holds exactly one read: net = raw - count * c,
 * c measured at the first timed call (4096 marks back to back). Only every 4th walker call is timed (less perturbation); the rest runs untouched. */
enum { SG_PRE, SG_KEYP, SG_KEYR, SG_COMPOSE, SG_JOINT, SG_FLAG, SG_V_PREP, SG_V_INV, SG_V_MAT, SG_V_LOOP, SG_V_CHK, SG_WB_NODE, SG_WB_VTX, SG_RETRY, SG_EXACT, SG_SETUP, SG_END, SG_CAL, SG_N };
static const char *const sg_name[SG_N] = { "pre/loop", "keyPos", "keyRot", "sincos+compose", "joint+wlist+chk", "nodeflag", "v.prep", "v.invert", "v.matrix", "v.springloop", "v.chk", "wb.node", "wb.vtx", "retry", "exact", "setup", "end", "cal" };
int sa2v_walk_stages;   /* run.cfg walk_stages */
static int sg_on, sg_mute;
static uint64_t sg_last, sg_ns[SG_N], sg_cnt[SG_N], sg_calls_timed, sg_nodes, sg_vnodes, sg_verts, sg_tot_ns;
static double sg_c_ns;
static inline void sg_mark(int st) {
    if (__builtin_expect(sg_on && !sg_mute, 0)) { const uint64_t t = w_now(); sg_ns[st] += t - sg_last; sg_cnt[st]++; sg_last = t; }
}
#define SGM(st_) sg_mark(st_)
static void sg_calibrate(void) {
    if (sg_c_ns > 0.0) return;
    sg_on = 1; sg_mute = 0;
    const uint64_t t0 = w_now(); sg_last = t0;
    for (int i = 0; i < 4096; i++) sg_mark(SG_CAL);
    const uint64_t t1 = w_now();
    sg_c_ns = (double)(t1 - t0) / 4096.0; if (sg_c_ns < 1.0) sg_c_ns = 1.0;
    sg_ns[SG_CAL] = 0; sg_cnt[SG_CAL] = 0;
}
extern uint32_t sa2v_frameskip_ticks __attribute__((weak));
/* two lines (the WLOG buffer is 1000 bytes): part 0 header + stages 0..8, part 1 stages 9..16 */
int sa2v_walkstg_line(char *b, int cap, int part) {
    if (!sg_calls_timed) return 0;
    const double tc = (double)sg_calls_timed;
    const double ticks = (&sa2v_frameskip_ticks && sa2v_frameskip_ticks) ? (double)sa2v_frameskip_ticks : 0.0;
    const double cpt = ticks > 0.0 ? (double)S2.calls / ticks : 0.0;   /* walker calls (Chao) per logic tick */
    int l = 0;
    if (part == 0) l += snprintf(b, (size_t)cap, "WALKSTG timed %llu of %llu calls (every 4th), clock %.3f us/mark, calls/tick %.2f, per timed call: nodes %.1f vertex-nodes %.2f vertices %.1f | net us/tick (cnt/call):",
        (unsigned long long)sg_calls_timed, (unsigned long long)S2.calls, sg_c_ns / 1e3, cpt, (double)sg_nodes / tc, (double)sg_vnodes / tc, (double)sg_verts / tc);
    else l += snprintf(b, (size_t)cap, "WALKSTG2:");
    double sum = 0.0;
    const int a = part == 0 ? 0 : 9, e = part == 0 ? 9 : SG_CAL;
    for (int i = a; i < e && l < cap - 80; i++) {
        const double net = ((double)sg_ns[i] - (double)sg_cnt[i] * sg_c_ns) / 1e3 / tc;   /* us per timed call, net of the clock reads */
        sum += net;
        l += snprintf(b + l, (size_t)(cap - l), " %s %.2f(%.1f)", sg_name[i], net * cpt, (double)sg_cnt[i] / tc);
    }
    l += snprintf(b + l, (size_t)(cap - l), " | part sum %.2f us/tick (per call %.2f)", sum * cpt, sum);
    return l;
}
static void sg_emit(void) { char b[900]; for (int p = 0; p < 2; p++) if (sa2v_walkstg_line(b, sizeof b, p)) WLOG("%s", b); }
static int g_noretry;   /* mode 9: v2 without the split retry (A/B for the denormal-exact loop) */

/* constants of v2 beyond K: the inverse's epsilon and the vertex clamp bounds */
static struct { int ok, tried; float eps, cA, cB; uint32_t epsb, mA, mB; } K2;
static int k2_init(const u8 *g) {
    if (K2.tried) return K2.ok;
    K2.tried = 1;
    K2.eps = RF(g, 0x89E8B4u); K2.cA = RF(g, 0x8AF048u); K2.cB = RF(g, 0x905750u);
    K2.epsb = fbits(K2.eps); K2.mA = fbits(K2.cA); K2.mB = fbits(K2.cB) & 0x7FFFFFFFu;
    /* eps positive normal; cA positive normal; cB negative normal: then "d > cA" is (d positive and |d| bits > cA's) and "d < cB" is (d negative and |d| bits > |cB| bits), NaN aside */
    K2.ok = K.ok && K2.epsb >= 0x00800000u && K2.epsb < 0x7F800000u && K2.mA >= 0x00800000u && K2.mA < 0x7F800000u &&
            (fbits(K2.cB) >> 31) && K2.mB >= 0x00800000u && K2.mB < 0x7F800000u;
    if (!K2.ok) WLOG("WALK2 disabled: a constant differs from the expected value (eps %08x cA %08x cB %08x)", K2.epsb, K2.mA, fbits(K2.cB));
    return K2.ok;
}

/* ---- 1. the native njInvertMatrix (0x427040 on a 3x4 matrix, in place) ---- */
static inline void inv3x4(const u8 *g, const float *m, float *out) {
    float a[16];
    a[0] = m[0]; a[4] = m[1]; a[8]  = m[2];  a[12] = m[3];
    a[1] = m[4]; a[5] = m[5]; a[9]  = m[6];  a[13] = m[7];
    a[2] = m[8]; a[6] = m[9]; a[10] = m[10]; a[14] = m[11];
    a[3] = 0.0f; a[7] = 0.0f; a[11] = 0.0f; a[15] = 1.0f;     /* 0x426BF0: [eax+0Ch] [eax+1Ch] [eax+2Ch] = the float at 0x8AF004 (0.0, checked in k_init), [eax+3Ch] = fld1 */
    float det, adj[12];
    const float one = 1.0f;
    INV4_GEN_BODY(a, one, det, adj);
    /* fcom st(1) (0.0) / fchs: |det|; fcomp eps: the matrix is inverted unless eps >= |det| (an unordered compare takes the inverse path, as C0 is set) */
    const uint32_t tb = fbits(det) & 0x7FFFFFFFu;
    S2.inv_all++;
    if (MUT(16) ? tb < K2.epsb : (MUT(24) ? tb >= K2.epsb : tb > K2.epsb)) {
        const float inv = one / det;                              /* fld1 ... fdivrp */
        for (int k = 0; k < 12; k++) out[k] = adj[k] * inv;       /* 0x425350: every float * inv */
    } else {
        static const uint8_t ord[12] = { 0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14 };
        S2.inv_ident++;
        for (int k = 0; k < 12; k++) { const uint32_t u = cpf(R32(g, 0x1AF1A50u + 4u * (uint32_t)(MUT(19) ? ord[k] ^ 1u : ord[k]))); memcpy(out + k, &u, 4); }   /* the game's identity matrix: rep movsd, then FLD/FSTP copies */
    }
}

/* ---- 6. key angles ---- */
#define DEG45 0.0054931640625f   /* 45 / 8192 */
static inline float deg_u2(uint32_t u) { return (float)u * (MUT(20) ? 0.0054931645f : DEG45); }
static inline float deg_i2(int32_t i) { return ((uint32_t)(i + 372827) <= 745654u) ? (float)i * DEG45 : deg_i(i); }

static inline int kf_rot2(const u8 *g, uint32_t base, float t, uint32_t cnt, int32_t *out) {
    if (!(t > -2147483648.0f && t < 2147483648.0f)) return 0;
    const uint32_t e = (uint32_t)(int32_t)t;
    uint32_t a = base, c = base + 8u, guard = 0;
    uint32_t f = R16(g, a), fc = 0;
    int have_fc = 0;
    if (e > f) {
        cw_kfh_t *hr = &cw_kfh_rot[((base >> 3) ^ (base >> 13)) & 1023u];
        if (hr->base == base && hr->off >= 8u && hr->off < 0x8000u) {
            const uint32_t ha = base + hr->off, hf = R16(g, ha);
            if (hf <= e && R16(g, ha - 8u) < e) {
                a = ha; c = ha + 8u; f = hf;
                if (!(e > f)) goto kf_rot2_done;
            }
        }
        for (;;) {
            fc = R16(g, c);
            if (e < fc) { have_fc = 1; break; }
            a = c; c += 8u; f = fc;
            if (!(e > f)) break;
            if (++guard > 4096u) return 0;
        }
        hr->base = base; hr->off = a - base;
    }
kf_rot2_done:
#ifdef WALK_STAT
    S2.kf_steps += (a - base) >> 3; S2.kf_calls++;
#endif
    const float v = t - (float)(int32_t)f;
    float w; uint32_t nx;
    if (f == cnt - 1u) { w = v; nx = base; }
    else {
        const int32_t dd = (int32_t)((have_fc ? fc : R16(g, c)) - f);
        if (dd == 0) return 0;
        w = v / (float)dd; nx = c;
    }
    float cd[3], nd[3];
    for (int k = 0; k < 3; k++) { cd[k] = deg_u2(R16(g, a + 2u + 2u * (uint32_t)k)); nd[k] = deg_u2(R16(g, nx + 2u + 2u * (uint32_t)k)); }
    return rot_lerp(cd, nd, w, out);
}

#ifdef WALK_STAT
/* host-only: how often would a per-node memo hit? (not a feature; counted only) */
typedef struct { uint32_t node; float loc[9]; float P[12]; float cz[9]; int v; } memo_t;
static memo_t memo_tab[4096];
#endif

/* start the sin and cos table lines of an angle coming (the tables are 4 KB quarters; the lookup index is random, so each is likely an L1 miss) */
static inline void pf_sc(const u8 *g, int32_t ang) {
    const uint32_t k = ((uint32_t)(ang >> 4)) & 0xFFFu;
    uint32_t sa, ca;
    switch (k & 0xC00u) {
    case 0x000: sa = 0x8ACF88u + 4u * k; ca = 0x8ADF88u - 4u * k; break;
    case 0x400: sa = 0x8AEF88u - 4u * k; ca = 0x8ABF88u + 4u * k; break;
    case 0x800: sa = 0x8AAF88u + 4u * k; ca = 0x8AFF88u - 4u * k; break;
    default:    sa = 0x8B0F88u - 4u * k; ca = 0x8A9F88u + 4u * k; break;
    }
    __builtin_prefetch(g + sa); __builtin_prefetch(g + ca);
}

/* ---- one node, fast path (v1's node_fast without the display-memo recording, plus 5. and 6.) ---- */
static int node_fast2(WK *w, uint32_t node, const float *P, float *M, uint32_t *nwl, wrec *wl, float *M2, int *useM2, float *accp, int *vtxp) {
    const u8 *g = w->g;
    const uint32_t D = w->D;
    const uint32_t t98 = R32(g, node + 0x98), t94 = R32(g, node + 0x94);
    int vtx = 0;
    *vtxp = 0;
    if (!t98 && !t94) {
        const uint32_t fl = R32(g, D + 0xA0u);
        if ((fl & 0x20u) && R32(g, node + 4) && (fl & 0x1000u)) {
            if (R32(g, node + 0x90)) return ST_VERTEX;
            if (!R32(g, node + 0x8C)) vtx = 1;
        }
    }
    *vtxp = vtx;
    memcpy(M, P, 48);
    *useM2 = 0;
    const uint32_t curA = w->curA, curB = w->curB;
    float posA[3], posB[3], pos[3];
    {
        const uint32_t kp = R32(g, curA);
        if (!kp) { posA[0] = RF(g, node + 8); posA[1] = RF(g, node + 0xC); posA[2] = RF(g, node + 0x10); }
        else {
            float o[3];
            if (!kf_pos(g, kp, RF(g, G_AC), R32(g, G_B0), o)) return ST_DECLINE;
            posA[0] = RF(g, node + 0x38) + o[0]; posA[1] = RF(g, node + 0x3C) + o[1]; posA[2] = RF(g, node + 0x40) + o[2];
        }
        if (curB) {
            const uint32_t kq = R32(g, curB);
            if (!kq) { posB[0] = RF(g, node + 8); posB[1] = RF(g, node + 0xC); posB[2] = RF(g, node + 0x10); }
            else {
                float o[3];
                if (!kf_pos(g, kq, RF(g, G_B8), R32(g, G_BC), o)) return ST_DECLINE;
                posB[0] = RF(g, node + 0x38) + o[0]; posB[1] = RF(g, node + 0x3C) + o[1]; posB[2] = RF(g, node + 0x40) + o[2];
            }
            const float wb = RF(g, G_C0), a = 1.0f - wb;
            for (int k = 0; k < 3; k++) pos[k] = wb * posB[k] + posA[k] * a;
        } else { pos[0] = posA[0]; pos[1] = posA[1]; pos[2] = posA[2]; }
    }
    SGM(SG_KEYP);
    m_translate(M, pos[0], pos[1], pos[2]);
    int32_t rr[3];
    {
        int32_t ra[3], rb[3];
        const uint32_t kp = R32(g, curA + 4);
        if (!kp) { ra[0] = (int32_t)R32(g, node + 0x14); ra[1] = (int32_t)R32(g, node + 0x18); ra[2] = (int32_t)R32(g, node + 0x1C); }
        else if (!kf_rot2(g, kp, RF(g, G_AC), R32(g, G_B0), ra)) return ST_DECLINE;
        if (curB) {
            const uint32_t kq = R32(g, curB + 4);
            if (!kq) { rb[0] = (int32_t)R32(g, node + 0x14); rb[1] = (int32_t)R32(g, node + 0x18); rb[2] = (int32_t)R32(g, node + 0x1C); }
            else if (!kf_rot2(g, kq, RF(g, G_B8), R32(g, G_BC), rb)) return ST_DECLINE;
            float cd[3] = { deg_i2(ra[0]), deg_i2(ra[1]), deg_i2(ra[2]) }, nd[3] = { deg_i2(rb[0]), deg_i2(rb[1]), deg_i2(rb[2]) };
            if (!rot_lerp(cd, nd, RF(g, G_C0), rr)) return ST_DECLINE;
        } else { rr[0] = ra[0]; rr[1] = ra[1]; rr[2] = ra[2]; }
        SGM(SG_KEYR);
        if (rr[2]) pf_sc(g, rr[2]);
        if (rr[1]) pf_sc(g, rr[1]);
        if (rr[0]) pf_sc(g, rr[0]);
        float sz = 0.0f, cz = 1.0f, sy = 0.0f, cy = 1.0f, sx = 0.0f, cx = 1.0f;
        if (rr[2]) {
            njsincos2(g, rr[2], &sz, &cz);
            const float ns = -sz;
            const float a0 = M[0], b0 = M[1], a4 = M[4], b4 = M[5], a8 = M[8], b8 = M[9];
            M[0] = b0 * sz + a0 * cz; M[1] = MUT(2) ? b0 * cz + a0 * sz : b0 * cz + a0 * ns;
            M[4] = b4 * sz + a4 * cz; M[5] = MUT(2) ? b4 * cz + a4 * sz : b4 * cz + a4 * ns;
            M[8] = b8 * sz + a8 * cz; M[9] = MUT(2) ? b8 * cz + a8 * sz : b8 * cz + a8 * ns;
        }
        if (rr[1]) {
            njsincos2(g, rr[1], &sy, &cy);
            const float ns = -sy;
            const float a0 = M[0], c0 = M[2], a4 = M[4], c4 = M[6], a8 = M[8], c8 = M[10];
            M[0] = a0 * cy + c0 * ns; M[2] = a0 * sy + c0 * cy;
            M[4] = a4 * cy + c4 * ns; M[6] = a4 * sy + c4 * cy;
            M[8] = a8 * cy + c8 * ns; M[10] = a8 * sy + c8 * cy;
        }
        if (rr[0]) {
            njsincos2(g, rr[0], &sx, &cx);
            const float ns = -sx;
            const float b0 = M[1], c0 = M[2], b4 = M[5], c4 = M[6], b8 = M[9], c8 = M[10];
            M[1] = c0 * sx + b0 * cx; M[2] = c0 * cx + b0 * ns;
            M[5] = c4 * sx + b4 * cx; M[6] = c4 * cx + b4 * ns;
            M[9] = c8 * sx + b8 * cx; M[10] = c8 * cx + b8 * ns;
        }
        /* neon26: save exact (pos, rr, sin/cos) keyed by (node, cursors, times, blend, node rest pose) for display!
         * (neon27 tried writing on the last tick only: NG display +0.8 ms/f, reverted in neon27e) */
        {
            cw_dmemo_t *dm = &cw_dmemo[cw_dmemo_idx(node)];
            dm->node = node; dm->curA = curA; dm->curB = curB;
            dm->tA = R32(g, G_AC); dm->nA = R32(g, G_B0);
            dm->tB = curB ? R32(g, G_B8) : 0u; dm->nB = curB ? R32(g, G_BC) : 0u;
            dm->wb = curB ? R32(g, G_C0) : 0u;
            dm->p0 = R32(g, node + 8); dm->r0 = R32(g, node + 0x14);
            dm->pos[0] = pos[0]; dm->pos[1] = pos[1]; dm->pos[2] = pos[2];
            dm->rr[0] = rr[0]; dm->rr[1] = rr[1]; dm->rr[2] = rr[2];
            dm->sc[0] = sz; dm->sc[1] = cz; dm->sc[2] = sy; dm->sc[3] = cy; dm->sc[4] = sx; dm->sc[5] = cx;
        }
    }
    float sx = 1.0f, sy = 1.0f, sz = 1.0f;
    if (!(g[node] & 4u)) {
        sx = RF(g, node + 0x20); sy = RF(g, node + 0x24); sz = RF(g, node + 0x28);
        if (g_nc_relax) {
            M[0] *= sx; M[1] *= sy; M[2] *= sz;
            M[4] *= sx; M[5] *= sy; M[6] *= sz;
            M[8] *= sx; M[9] *= sy; M[10] *= sz;
        } else {
            m_scale(M, sx, sy, sz);
        }
        S2.sc_all++;
    }
#ifdef WALK_STAT
    {
        memo_t *mt = &memo_tab[((node >> 4) ^ (node >> 14)) & 4095u];
        float loc[9] = { pos[0], pos[1], pos[2], (float)rr[0], (float)rr[1], (float)rr[2], sx, sy, sz };
        S2.memo_loc_all++;
        if (mt->node == node && mt->v) {
            const int same_loc = !memcmp(mt->loc, loc, sizeof loc), same_p = !memcmp(mt->P, P, 48);
            S2.memo_loc_same += same_loc; S2.memo_p_same += same_loc && same_p;
        }
        mt->node = node; mt->v = 1; memcpy(mt->loc, loc, sizeof loc); memcpy(mt->P, P, 48);
        S2.rot_nodes++; S2.rot_nodes_all3zero += !(rr[0] | rr[1] | rr[2]);
    }
#endif
    SGM(SG_COMPOSE);
    w->curA = curA + 0x10u; if (curB) w->curB = curB + 0x10u;
    uint32_t nw = 0;
#define WRF_(ad_, fv_) do { wl[nw].a = (ad_); wl[nw].v = fbits(fv_); wl[nw].f = 1; nw++; } while (0)
#define WRW_(ad_, uv_) do { wl[nw].a = (ad_); wl[nw].v = (uv_); wl[nw].f = 0; nw++; } while (0)
    {
        static const uint8_t cs[33] = { 0, 10, 10, 1, 10, 2, 10, 10, 10, 10, 3, 10, 4, 10, 5, 10, 6, 10, 10, 7, 10, 10, 10, 10, 10, 10, 10, 8, 10, 10, 10, 10, 9 };
        const uint32_t ix = w->ord - 1u;
        const unsigned cse = ix <= 0x20u ? cs[ix] : 10u;
        float m2[12], v3[3], o3[3];
        switch (cse) {
        case 0: WRF_(D + 0x5C0, M[3]); WRF_(D + 0x5C4, M[7]); WRF_(D + 0x5C8, M[11]);
                if (R32(g, D + 0x674) & 8u) WRF_(D + 0x5C4, RF(g, D + 0x18) + K.k001);
                break;
        case 1: WRF_(D + 0x5D8, M[3]); WRF_(D + 0x5DC, M[7]); WRF_(D + 0x5E0, M[11]); break;
        case 3: WRF_(D + 0x5E4, M[3]); WRF_(D + 0x5E8, M[7]); WRF_(D + 0x5EC, M[11]); break;
        case 2: case 4: {
            memcpy(m2, M, 48);
            m_translate(m2, RF(g, 0xB5D144u), RF(g, 0x906288u), cse == 2 ? RF(g, 0x165DFD4u) : RF(g, 0xE9923Cu));
            const uint32_t b = cse == 2 ? 0x5F0u : 0x5FCu;
            WRF_(D + b, m2[3]); WRF_(D + b + 4, m2[7]); WRF_(D + b + 8, m2[11]);
            float y;
            if (R32(g, D + 0x674) & 8u) y = RF(g, D + 0x18) + K.k001; else y = m2[7] + K.k04;
            wl[nw - 2].v = fbits(y);
            memcpy(M2, m2, 48); *useM2 = 1; break; }
        case 5: {
            memcpy(m2, M, 48); m2[3] = 0.0f; m2[7] = 0.0f; m2[11] = 0.0f;
            v3[0] = 0.0f; v3[1] = 1.0f; v3[2] = 0.0f;
            m_mulv(m2, v3, o3);
            WRF_(D + 0x70C, o3[0]); WRF_(D + 0x710, o3[1]); WRF_(D + 0x714, o3[2]);
            memcpy(m2, M, 48);
            m_translate(m2, 0.0f, RF(g, 0x12848D4u), 0.0f);
            WRF_(D + 0x5CC, m2[3]); WRF_(D + 0x5D0, m2[7]); WRF_(D + 0x5D4, m2[11]);
            if (R32(g, D + 0x674) & 8u) wl[nw - 2].v = fbits(RF(g, D + 0x18) + K.k001);
            memcpy(M2, m2, 48); *useM2 = 1; break; }
        case 6: case 7: case 8: {
            const uint32_t Db = cse == 8 ? D + 0x510u : D;
            memcpy(m2, M, 48); m2[3] = 0.0f; m2[7] = 0.0f; m2[11] = 0.0f;
            if (cse == 6) { v3[0] = 1.0f; v3[1] = 0.0f; v3[2] = 0.0f; }
            else if (cse == 7) { v3[0] = RF(g, 0xB087CCu); v3[1] = 0.0f; v3[2] = 0.0f; }
            else { v3[0] = 0.0f; v3[1] = 0.0f; v3[2] = 1.0f; }
            m_mulv(m2, v3, o3);
            const uint32_t dst = cse == 6 ? Db + 0x62Cu : cse == 7 ? Db + 0x644u : Db + 0x104u, jb = cse == 6 ? Db + 0x620u : cse == 7 ? Db + 0x638u : Db + 0xF8u;
            WRF_(dst, o3[0]); WRF_(dst + 4, o3[1]); WRF_(dst + 8, o3[2]);
            WRF_(jb, M[3]); WRF_(jb + 4, M[7]); WRF_(jb + 8, M[11]);
            memcpy(M2, m2, 48); *useM2 = 1; break; }
        case 9: {
            const uint32_t d3 = D + 0x6ECu;
            WRF_(d3 + 0x2C, M[3]); WRF_(d3 + 0x30, M[7]); WRF_(d3 + 0x34, M[11]);
            const uint32_t ang = R32(g, d3 + 0x10);
            const float sr = njsincos(g, (int32_t)ang, 0) * K.k045;
            WRW_(d3 + 0x10, (ang + 0x470u) & 0xFFFFu);
            WRF_(d3 + 0x30, sr + M[7]);
            break; }
        default: break;
        }
    }
    if (t98) {
        float v = RF(g, node + 0xA0), v2;
        if (R32(g, node + 0xA4)) {
            v2 = v + K.k01;
            WRF_(node + 0xA0, v2);
            if (1.0f < v2) WRF_(node + 0xA0, 1.0f);
        } else {
            v2 = v - K.k01;
            WRF_(node + 0xA0, v2);
            if (K.k00 > v2) { WRF_(node + 0xA0, K.k00); WRW_(node + 0x98, 0); }
        }
    }
    if (g_nc_relax) *accp = 0.0f;   /* ne_chao (sa2v_nchao.inc): no finite check, the engine does not retry */
    else {
    float acc = ((M[0] + M[1]) + (M[2] + M[3])) + (((M[4] + M[5]) + (M[6] + M[7])) + ((M[8] + M[9]) + (M[10] + M[11])));
    if (*useM2) acc += ((M2[0] + M2[1]) + (M2[2] + M2[3])) + (((M2[4] + M2[5]) + (M2[6] + M2[7])) + ((M2[8] + M2[9]) + (M2[10] + M2[11])));
    for (uint32_t i = 0; i < nw; i++) if (wl[i].f) { float f; memcpy(&f, &wl[i].v, 4); acc += f; }
    *accp = acc - acc;
    }
    *nwl = nw;
    SGM(SG_JOINT);
    return ST_OK;
}

/* ---- 3. the vertex stage's structure checks, cached on the address tuple they are a pure function of ---- */
typedef struct { uint32_t k[9]; } vkey_t;
static vkey_t vcache[512];
static int vstruct_ok(const WK *w, uint32_t node, uint32_t slot, uint32_t n, uint32_t Aa, uint32_t Wa, uint32_t Pa, uint32_t Sa, uint32_t C) {
    const uint32_t k[9] = { Aa, Wa, Pa, Sa, n, C, slot, w->D, w->hi };
    const uint32_t h = (((Wa >> 3) ^ (Aa >> 5) ^ (slot << 3)) * 2654435761u) >> 23;   /* 9 bits; 2-way: entries h and h ^ 1 */
    vkey_t *e0 = &vcache[h], *e1 = &vcache[h ^ 1u];
    {
        const uint32_t d0 = (e0->k[0]^k[0])|(e0->k[1]^k[1])|(e0->k[2]^k[2])|(e0->k[3]^k[3])|(e0->k[4]^k[4])|(e0->k[5]^k[5])|(e0->k[6]^k[6])|(e0->k[7]^k[7])|(e0->k[8]^k[8]);
        if (!d0) { S2.vc_hit++; return 1; }
        const uint32_t d1 = (e1->k[0]^k[0])|(e1->k[1]^k[1])|(e1->k[2]^k[2])|(e1->k[3]^k[3])|(e1->k[4]^k[4])|(e1->k[5]^k[5])|(e1->k[6]^k[6])|(e1->k[7]^k[7])|(e1->k[8]^k[8]);
        if (!d1) { S2.vc_hit++; return 1; }
    }
    S2.vc_miss++;
    vkey_t *e = (S2.vc_miss & 1u) ? e0 : e1;
    (void)node;
    const uint32_t n24 = 24u * n, n12 = 12u * n;
    if ((uint64_t)Aa + n24 > 0x100000000ull || (uint64_t)Wa + n24 > 0x100000000ull || (uint64_t)Pa + n12 > 0x100000000ull || (uint64_t)Sa + n12 > 0x100000000ull) return 0;
    if (n) {
        const uint32_t fx[5][2] = { { C ? C : 0x1DBD920u, 0x30 }, { slot, 0x90 }, { w->D + 0x5C0u, 0x170 }, { 0x1DBD920u, 0x30 + 12u * n + 0x40 }, { 0x25F02A0u, 0x30 } };
        for (int i = 0; i < 5; i++) if (ovl32(Aa, n24, fx[i][0], fx[i][1]) || ovl32(Wa, n24, fx[i][0], fx[i][1]) || ovl32(Pa, n12, fx[i][0], fx[i][1]) || ovl32(Sa, n12, fx[i][0], fx[i][1])) return 0;
        if (ovl32(Aa, n24, Wa, n24) || ovl32(Aa, n24, Pa, n12) || ovl32(Aa, n24, Sa, n12) || ovl32(Wa, n24, Pa, n12) || ovl32(Wa, n24, Sa, n12)) return 0;
    }
    if (C && (ovl32(C, 0x30, slot, 0x90) || ovl32(C, 0x30, w->D + 0x5C0u, 0x170) || ovl32(C, 0x30, 0x1DBD920u, 0x30 + 12u * n + 0x40))) return 0;
    memcpy(e->k, k, sizeof k);
    return 1;
}

/* clamp d to [cB, cA] (cA > 0 > cB, normal): integer tests on the bit pattern; the same result as v1's float compares for every non-NaN d */
#define CLAMP2(d_, dr_) do { const uint32_t b_ = fbits(dr_), m_ = b_ & 0x7FFFFFFFu; \
        if (b_ >> 31) (d_) = (m_ > (MUT(18) ? K2.mB + 1u : K2.mB)) ? cBm : (dr_); else (d_) = (m_ > K2.mA) ? cAm : (dr_); } while (0)

typedef struct { float p0, p1, p2, c0, c1, c2, w0, w1, w2, w3, w4, w5, t0, t1, t2; } vin_t;
static inline __attribute__((always_inline)) void vtx_load(const u8 *g, uint32_t i, uint32_t Aa, uint32_t Wa, uint32_t Pa, uint32_t Sa, vin_t *x) {
    const uint32_t ca = Aa + 24u * i, wa = Wa + 24u * i, pa = Pa + 12u * i, sa = Sa + 12u * i;
    x->p0 = RF(g, pa); x->p1 = RF(g, pa + 4); x->p2 = RF(g, pa + 8);
    x->c0 = RF(g, ca); x->c1 = RF(g, ca + 4); x->c2 = RF(g, ca + 8);
    x->w0 = RF(g, wa); x->w1 = RF(g, wa + 4); x->w2 = RF(g, wa + 8); x->w3 = RF(g, wa + 12); x->w4 = RF(g, wa + 16); x->w5 = RF(g, wa + 20);
    x->t0 = RF(g, sa); x->t1 = RF(g, sa + 4); x->t2 = RF(g, sa + 8);
}
/* one vertex of the spring loop (v1's arithmetic): pt = top2 * p, d = clamp(w - pt), v = d*w3 + w + c, q = v - p, r = w - w4*q, out = r*w5, t + q */
static inline __attribute__((always_inline)) void vtx_calc(const vin_t *x, const float *A, float cAm, float cBm, float *pt, float *o, float *s0, float *s1, float *s2) {
    const float e0 = (A[1] * x->p1 + A[0] * x->p0) + A[2] * x->p2;   /* m_pt(top2, p) */
    const float e1 = (A[4] * x->p0 + A[5] * x->p1) + A[6] * x->p2;
    const float e2 = (A[8] * x->p0 + A[9] * x->p1) + A[10] * x->p2;
    const float pt0 = A[3] + e0, pt1 = A[7] + e1, pt2 = A[11] + e2;
    const float d0r = x->w0 - pt0, d1r = x->w1 - pt1, d2r = x->w2 - pt2;
    float d0, d1, d2;
    CLAMP2(d0, d0r); CLAMP2(d1, d1r); CLAMP2(d2, d2r);
    const float v0 = (d0 * x->w3 + x->w0) + x->c0, v1 = (d1 * x->w3 + x->w1) + x->c1, v2 = (x->w3 * d2 + x->w2) + x->c2;
    const float q0 = v0 - x->p0, q1 = v1 - x->p1, q2 = v2 - x->p2;
    const float r0 = x->w0 - x->w4 * q0, r1 = x->w1 - x->w4 * q1, r2 = x->w2 - x->w4 * q2;
    const float o0 = r0 * x->w5, o1 = r1 * x->w5, o2 = x->w5 * r2;
    const float o6 = x->t0 + q0, o7 = x->t1 + q1, o8 = q2 + x->t2;
    pt[0] = pt0; pt[1] = pt1; pt[2] = pt2;
    o[0] = o0; o[1] = o1; o[2] = o2; o[3] = v0; o[4] = v1; o[5] = v2; o[6] = o6; o[7] = o7; o[8] = o8;
    const float q0s = MUT(23) ? 0.0f : pt0, q1s = MUT(23) ? 0.0f : pt1, q2s = MUT(23) ? 0.0f : pt2;
    *s0 += ((q0s + o0) + (v0 + o6)); *s1 += ((q1s + o1) + (v1 + o7)); *s2 += ((q2s + o2) + (v2 + o8));
}

static int vertex_stage2(WK *w, uint32_t node, const float *M, uint32_t slot, VS *v, float chk_node, uint32_t *flagsp) {
    const u8 *g = w->g;
    if (slot + 0x60u > w->hi) return ST_DECLINE;
    const uint32_t mdl = R32(g, node + 4), n = R32(g, mdl + 0x24), C = R32(g, node + 0xC4);
    if (n > VNMAX) return ST_DECLINE;
    const uint32_t Aa = R32(g, mdl + 0x28), Pa = R32(g, mdl + 0x2C), Sa = R32(g, mdl + 0x30), Wa = R32(g, mdl + 0x34);
    v->n = n; v->Aa = Aa; v->Wa = Wa; v->Pa = Pa; v->Sa = Sa; v->C = C;
    if (!vstruct_ok(w, node, slot, n, Aa, Wa, Pa, Sa, C)) return ST_DECLINE;
    float Cz[12], Cold[12], Ci[12];
    if (sg_on) { sg_vnodes++; sg_verts += n; }
    if (C) for (int i = 0; i < 12; i++) Cold[i] = RF(g, C + 4u * (uint32_t)i);
    else memcpy(Cold, M, 48);
    memcpy(Cz, Cold, 48);
    Cz[3] = 0.0f; Cz[7] = 0.0f; Cz[11] = 0.0f;
#ifdef WALK_STAT
    {
        memo_t *mt = &memo_tab[((node >> 4) ^ (node >> 14)) & 4095u];
        S2.memo_cz_all++; if (mt->node == node && mt->v == 2 && !memcmp(mt->cz, Cz, 36)) S2.memo_cz_same++;
        if (mt->node == node) { mt->v = 2; memcpy(mt->cz, Cz, 36); }
    }
#endif
    SGM(SG_V_PREP);
    const uint64_t ti0 = P2_T();
    inv3x4(g, Cz, Ci);
    P2_ADD(t_inv_ns, ti0);
    SGM(SG_V_INV);
    memcpy(v->inv, Ci, 48);
    float T1[12], Kc[12];
    for (int i = 0; i < 12; i++) Kc[i] = RF(g, 0x25F02A0u + 4u * (uint32_t)i);
    for (int i = 0; i < 12; i++) v->s1[i] = M[i] - Cold[i];
    if (C) m_mul(Kc, Ci, T1); else m_mul(Kc, Kc, T1);
    m_mul(T1, v->s1, v->top2);
    SGM(SG_V_MAT);
    const float cAm = K2.cA, cBm = K2.cB;
    const uint32_t idx = (uint32_t)((int32_t)(int16_t)w->ord - 0x12), cond = (idx > 4u || idx == (MUT(11) ? 3u : 2u));
    v->cond = cond;
    float Al[12];
    memcpy(Al, v->top2, 48);   /* locals: the staged stores below cannot alias them (the two vertices of an iteration are then free to interleave) */
    float acc0 = 0.0f, acc1 = 0.0f, acc2 = 0.0f;
    uint32_t i = 0;
    for (; i + 2u <= n; i += 2u) {
        if (i + 4u < n) { __builtin_prefetch(g + Wa + 24u * (i + 4u)); __builtin_prefetch(g + Aa + 24u * (i + 4u)); __builtin_prefetch(g + Pa + 12u * (i + 8u)); __builtin_prefetch(g + Sa + 12u * (i + 8u)); }
        vin_t x0, x1;
        vtx_load(g, i, Aa, Wa, Pa, Sa, &x0);
        vtx_load(g, i + 1u, Aa, Wa, Pa, Sa, &x1);
        vtx_calc(&x0, Al, cAm, cBm, v->pts + 3u * i, v->vo + 9u * i, &acc0, &acc1, &acc2);
        vtx_calc(&x1, Al, cAm, cBm, v->pts + 3u * (i + 1u), v->vo + 9u * (i + 1u), &acc0, &acc1, &acc2);
    }
    if (i < n) {
        vin_t x0;
        vtx_load(g, i, Aa, Wa, Pa, Sa, &x0);
        vtx_calc(&x0, Al, cAm, cBm, v->pts + 3u * i, v->vo + 9u * i, &acc0, &acc1, &acc2);
    }
    SGM(SG_V_LOOP);
    float acc = 0.0f;
    for (int i = 0; i < 12; i++) acc += v->s1[i] + v->top2[i] + v->inv[i];
    acc = ((acc + acc0) + (acc1 + acc2));
    const float c = acc - acc;
    const float cc = c + chk_node;
    *flagsp = fpc_read(cc);
    SGM(SG_V_CHK);
    return (FPC_BAD(*flagsp) || fbits(cc) != 0u) ? ST_FLAG : ST_OK;
}


/* ---- the denormal-exact retry (split stage) ----
 * A vertex node whose merged flag check failed (an underflow or a denormal operand somewhere in the node: the damped spring states decay into the denormal range)
 * used to go to the translated 0x56F5C0 (x87 emulation, tens of microseconds). The flags are cumulative, so the retry recomputes the node and the stage's matrix and
 * point parts in float with their own flag checks; when those are clean, only the per-vertex loop can have been the cause, and that loop is redone as the original does it:
 * every x87 operation is the double operation of its operands followed by the 24-bit rounding (r24, the same rounding the translated code applies), and the
 * variables the original stores to memory (d, v, q, r and the outputs) are rounded to float at the store. The sequence is read off the x86 of 0x56F940..0x56FB3F:
 *   d = clamp(float(r24(w - pt)))          v = float(r24(r24(r24(d*w3) + w) + c))     q = float(r24(v - p))
 *   r = float(r24(w - r24(w4*q)))          out[0..2] = float(r24(r*w5))               out[6..8] = float(r24(t + q))      out[3..5] = v
 * Anything else (flags in the node or the matrix part, a non-finite result) takes the translated path as before. */
static int vertex_stage2_split(WK *w, uint32_t node, const float *M, uint32_t slot, VS *v) {
    const u8 *g = w->g;
    if (slot + 0x60u > w->hi) return ST_DECLINE;
    const uint32_t mdl = R32(g, node + 4), n = R32(g, mdl + 0x24), C = R32(g, node + 0xC4);
    if (n > VNMAX) return ST_DECLINE;
    const uint32_t Aa = R32(g, mdl + 0x28), Pa = R32(g, mdl + 0x2C), Sa = R32(g, mdl + 0x30), Wa = R32(g, mdl + 0x34);
    v->n = n; v->Aa = Aa; v->Wa = Wa; v->Pa = Pa; v->Sa = Sa; v->C = C;
    if (!vstruct_ok(w, node, slot, n, Aa, Wa, Pa, Sa, C)) return ST_DECLINE;
    float Cz[12], Cold[12], Ci[12], T1[12], Kc[12];
    if (C) for (int i = 0; i < 12; i++) Cold[i] = RF(g, C + 4u * (uint32_t)i);
    else memcpy(Cold, M, 48);
    memcpy(Cz, Cold, 48);
    Cz[3] = 0.0f; Cz[7] = 0.0f; Cz[11] = 0.0f;
    inv3x4(g, Cz, Ci);
    memcpy(v->inv, Ci, 48);
    for (int i = 0; i < 12; i++) Kc[i] = RF(g, 0x25F02A0u + 4u * (uint32_t)i);
    for (int i = 0; i < 12; i++) v->s1[i] = M[i] - Cold[i];
    if (C) m_mul(Kc, Ci, T1); else m_mul(Kc, Kc, T1);
    m_mul(T1, v->s1, v->top2);
    {
        float acc = 0.0f;
        for (int i = 0; i < 12; i++) acc += v->s1[i] + v->top2[i] + v->inv[i];
        const float c = acc - acc; const uint32_t f = fpc_read(c);
        if (FPC_BAD(f) || fbits(c) != 0u) { S2.rt_mat++; return ST_FLAG; }
    }
    const float *A = v->top2;
    {
        float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        for (uint32_t i = 0; i < n; i++) {
            const float p0 = RF(g, Pa + 12u * i), p1 = RF(g, Pa + 12u * i + 4), p2 = RF(g, Pa + 12u * i + 8);
            float *pt = v->pts + 3u * i;
            const float o0 = (A[1] * p1 + A[0] * p0) + A[2] * p2, o1 = (A[4] * p0 + A[5] * p1) + A[6] * p2, o2 = (A[8] * p0 + A[9] * p1) + A[10] * p2;
            pt[0] = A[3] + o0; pt[1] = A[7] + o1; pt[2] = A[11] + o2;
            a0 += pt[0]; a1 += pt[1]; a2 += pt[2];
        }
        const float acc = (a0 + a1) + a2, c = acc - acc; const uint32_t f = fpc_read(c);
        if (FPC_BAD(f) || fbits(c) != 0u) { S2.rt_pts++; return ST_FLAG; }
    }
    const float cAm = K2.cA, cBm = K2.cB;
    const uint32_t idx = (uint32_t)((int32_t)(int16_t)w->ord - 0x12), cond = (idx > 4u || idx == 2u);
    v->cond = cond;
#define RD(x_) ((double)(x_))
    float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t ca = Aa + 24u * i, wa = Wa + 24u * i;
        const float c0 = RF(g, ca), c1 = RF(g, ca + 4), c2 = RF(g, ca + 8);
        const float w0 = RF(g, wa), w1 = RF(g, wa + 4), w2 = RF(g, wa + 8), w3 = RF(g, wa + 12), w4 = RF(g, wa + 16), w5 = RF(g, wa + 20);
        const float p0 = RF(g, Pa + 12u * i), p1 = RF(g, Pa + 12u * i + 4), p2 = RF(g, Pa + 12u * i + 8);
        const float t0 = RF(g, Sa + 12u * i), t1 = RF(g, Sa + 12u * i + 4), t2 = RF(g, Sa + 12u * i + 8);
        const float *pt = v->pts + 3u * i; float *o = v->vo + 9u * i;
        const float d0r = (float)r24(RD(w0) - RD(pt[0])), d1r = (float)r24(RD(w1) - RD(pt[1])), d2r = (float)r24(RD(w2) - RD(pt[2]));
        float d0, d1, d2;
        CLAMP2(d0, d0r); CLAMP2(d1, d1r); CLAMP2(d2, d2r);
        const float v0 = MUT(25) ? ((d0 * w3 + w0) + c0) : (float)r24(r24(r24(RD(d0) * RD(w3)) + RD(w0)) + RD(c0)), v1 = (float)r24(r24(r24(RD(d1) * RD(w3)) + RD(w1)) + RD(c1)), v2 = (float)r24(r24(r24(RD(w3) * RD(d2)) + RD(w2)) + RD(c2));
        const float q0 = (float)r24(RD(v0) - RD(p0)), q1 = (float)r24(RD(v1) - RD(p1)), q2 = (float)r24(RD(v2) - RD(p2));
        const float r0 = MUT(26) ? (w0 - w4 * q0) : (float)r24(RD(w0) - r24(RD(w4) * RD(q0))), r1 = (float)r24(RD(w1) - r24(RD(w4) * RD(q1))), r2 = (float)r24(RD(w2) - r24(RD(w4) * RD(q2)));
        o[0] = (float)r24(RD(r0) * RD(w5)); o[1] = (float)r24(RD(r1) * RD(w5)); o[2] = (float)r24(RD(w5) * RD(r2));
        o[3] = v0; o[4] = v1; o[5] = v2;
        o[6] = (float)r24(RD(t0) + RD(q0)); o[7] = (float)r24(RD(t1) + RD(q1)); o[8] = (float)r24(RD(q2) + RD(t2));
        a0 += (o[0] + o[3]) + o[6]; a1 += (o[1] + o[4]) + o[7]; a2 += (o[2] + o[5]) + o[8];
    }
#undef RD
    const float acc = (a0 + a1) + a2, c = acc - acc;
    fpc_clear();   /* the double work above raised flags (inexact, underflow): the next node's check starts clean */
    if (fbits(c) != 0u) { S2.rt_nf++; return ST_FLAG; }
    S2.rt_ok++;
    return ST_OK;
}

static void walk2(WK *w, uint32_t node, const float *P, uint32_t pslot) {
    u8 *g = w->g;
    float M[12], M2[12]; wrec wl[WL_MAX];
    static VS vs2;
    while (node) {
        const uint32_t slot = pslot + 0x30u, sv_a = w->curA, sv_b = w->curB;
        uint32_t nwl = 0; int useM2 = 0, vtx = 0, st; float chk = 0.0f;
        {   /* the next node in walk order (child, else sibling): start its struct's cache lines coming while this node computes */
            const uint32_t nx = R32(g, node + 0x2C), nn = nx ? nx : R32(g, node + 0x30);
            { const uint32_t ta = w->curA + 0x10u; __builtin_prefetch(g + R32(g, ta)); __builtin_prefetch(g + R32(g, ta + 4)); if (w->curB) { const uint32_t tb2 = w->curB + 0x10u; __builtin_prefetch(g + R32(g, tb2)); __builtin_prefetch(g + R32(g, tb2 + 4)); } }
            if (nn) { const u8 *q = g + nn; __builtin_prefetch(q); __builtin_prefetch(q + 0x20); __builtin_prefetch(q + 0x40); __builtin_prefetch(q + 0x80); __builtin_prefetch(q + 0xA0); __builtin_prefetch(q + 0xC0); }
        }
        SGM(SG_PRE);
        const uint64_t tn0 = P2_T();
        if (slot + 0x30u > w->hi) { st = ST_DECLINE; S2.ex_stack++; }
        else {
            st = node_fast2(w, node, P, M, &nwl, wl, M2, &useM2, &chk, &vtx);
            P2_ADD(t_node_ns, tn0);
            if (st == ST_OK) {
                if (vtx) {
                    uint32_t f = 0;
                    const uint64_t tv0 = P2_T();
                    st = vertex_stage2(w, node, M, slot, &vs2, chk, &f);
                    P2_ADD(t_vtx_ns, tv0);
                    if (st == ST_FLAG) { S2.fl_vtx++; if (FPC_BAD(f)) { for (int b = 0; b < 8; b++) S2.flbits[b] += (f >> b) & 1u; } else S2.fl_fin_vtx++; }
                    if (st == ST_FLAG && !g_noretry) {   /* denormal-exact retry: see vertex_stage2_split */
                        S2.rt_try++;
                        const uint64_t trt0 = P2_T();
                        fpc_clear(); w->curA = sv_a; w->curB = sv_b;
                        nwl = 0; useM2 = 0; sg_mute++;
                        st = node_fast2(w, node, P, M, &nwl, wl, M2, &useM2, &chk, &vtx);
                        if (st == ST_OK) {
                            const uint32_t f2 = fpc_read(chk);
                            if (FPC_BAD(f2) || fbits(chk) != 0u) { st = ST_FLAG; S2.rt_node++; }
                            else if (vtx) st = vertex_stage2_split(w, node, M, slot, &vs2);
                            else st = ST_FLAG;
                        } else S2.rt_decl++;
                        P2_ADD(t_retry_ns, trt0);
                        sg_mute--; SGM(SG_RETRY);
                    }
                } else {
                    const uint32_t f = fpc_read(chk);
                    SGM(SG_FLAG);
                    if (FPC_BAD(f) || fbits(chk) != 0u) { st = ST_FLAG; S2.fl_node++; if (FPC_BAD(f)) { for (int b = 0; b < 8; b++) S2.flbits[b] += (f >> b) & 1u; } else S2.fl_fin_node++; }
                }
            }
        }
        if (st == ST_OK) {
            memcpy(g + slot, M, 48);
            if (useM2) memcpy(g + slot + 0x30u, M2, 48);
            for (uint32_t i = 0; i < nwl; i++) W32(g, wl[i].a, wl[i].v);
            if (sg_on) sg_nodes++;
            SGM(SG_WB_NODE);
            if (vtx) {
                const VS *q = &vs2;
                memcpy(g + 0x1DBD920u, q->s1, 48);
                memcpy(g + 0x1DBD960u, q->pts, 12u * q->n);
                if (q->C) { memcpy(g + q->C, M, 48); memcpy(g + slot + 0x30u, M, 48); } else memcpy(g + slot + 0x30u, q->inv, 48);
                memcpy(g + slot + 0x60u, q->top2, 48);
                for (uint32_t i = 0; i < q->n; i++) {
                    const float *o = q->vo + 9u * i; const uint32_t ca = q->Aa + 24u * i, wa = q->Wa + 24u * i;
                    memcpy(g + wa, o, 12);
                    if (q->cond) memcpy(g + ca, o + 3, 12);
                    memcpy(g + ca + 12u, o + 6, 12);
                }
                S2.nodes_vertex++;
                SGM(SG_WB_VTX);
            }
            w->ord++;
            S2.nodes_fast++;
        } else {
            w->curA = sv_a; w->curB = sv_b;
            if (st == ST_VERTEX) S2.ex_vertex++; else if (st == ST_FLAG) { S2.ex_flag++; fpc_clear(); } else if (st == ST_DECLINE && slot + 0x30u <= w->hi) S2.ex_decline++;
            const uint64_t te0 = P2_T();
            exact_node(w, node, pslot);
            memcpy(M, g + slot, 48);
            P2_ADD(t_exact_ns, te0);
            SGM(SG_EXACT);
        }
        const uint32_t ch = R32(g, node + 0x2C);
        if (ch) walk2(w, ch, M, slot);
        node = R32(g, node + 0x30);
    }
}

static void walk2_bench(WK *w, const float *M0);
static int walker_run2(void *state, u8 *g, uint32_t esp0, uint32_t task, uint32_t D, uint32_t root, uint32_t msp, uint32_t hi) {
    if (!k2_init(g)) return 0;
    if (sa2v_chaodc_want_record(g)) { S2.v1_used++; return walker_run(state, g, esp0, task, D, root, msp, hi); }   /* the display-memo recorder is v1's */
    u8 *s = (u8 *)state;
    float M0[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    sg_on = 0; sg_mute = 0;
    if (sa2v_walk_stages && (S2.calls & 3u) == 0u && sa2v_chao_walker != 6) { sg_calibrate(); sg_on = 1; sg_calls_timed++; sg_last = w_now(); }
    fpc_clear();
    m_translate(M0, RF(g, D + 0x14), RF(g, D + 0x18), RF(g, D + 0x1C));
    const int32_t rot = (int32_t)R32(g, D + 0xC);
    if (rot) m_roty(g, M0, rot);
    float acc = 0.0f; for (int i = 0; i < 12; i++) acc += M0[i];
    const float chk = acc - acc;
    { const uint32_t f = fpc_read(chk); if (FPC_BAD(f) || fbits(chk) != 0u) { fpc_clear(); return 0; } }
    {
        const uint32_t tab = R32(g, D + 0xD8);
        W32(g, G_AC, cpf(R32(g, D + 0xC8)));
        W32(g, G_A8, R32(g, tab)); W32(g, G_B0, R32(g, tab + 4));
        const uint32_t e = D + 0xAC;
        if (g[e] & 2u) {
            const uint32_t t2 = R32(g, e + 0x44);
            W32(g, G_B8, cpf(R32(g, e + 0x34)));
            W32(g, G_B4, R32(g, t2)); W32(g, G_BC, R32(g, t2 + 4));
            W32(g, G_C0, cpf(R32(g, e + 0x14)));
        } else W32(g, G_B4, 0);
    }
    gc_wr16(g + G_ORD, 0);
    const uint32_t slot0 = msp + 0x30u;
    memcpy(g + slot0, M0, 48);
    WK w; w.g = g; w.state = state; w.esp0 = esp0; w.task = task; w.D = D; w.hi = hi; w.rec = 0; w.ord = 0; w.curA = R32(g, G_A8); w.curB = R32(g, G_B4);
    { static int benched; if (!benched && sa2v_chao_walker != 7) { benched = 1; walk2_bench(&w, M0); } }
    SGM(SG_SETUP);
    walk2(&w, root, M0, slot0);
    W32(g, G_A8, w.curA); W32(g, G_C4, w.curA); W32(g, G_B4, w.curB);
    gc_wr16(g + G_ORD, (uint16_t)w.ord);
    W32(g, G_MSP, msp);
    gc_wr32(s + GC_ESP, esp0 + 4u);
    SGM(SG_END);
    sg_on = 0;
    return 1;
}

int sa2v_chaowalk2_line(char *b, int cap) {
    if (!S2.calls) return 0;
#ifdef WALK_STAT
    { const double nn = (double)(S2.nodes_fast ? S2.nodes_fast : 1); fprintf(stderr, "WALK2STAT kf_rot calls %llu avg scan steps %.2f | nodes %llu with all-3 rot zero %.1f%% | local inputs same as last tick %.1f%% (and parent matrix same %.1f%%) | vertex Cz same as last tick %.1f%% of %llu | scale nodes %llu\n", (unsigned long long)S2.kf_calls, S2.kf_calls ? (double)S2.kf_steps / (double)S2.kf_calls : 0.0, (unsigned long long)S2.rot_nodes, 100.0 * (double)S2.rot_nodes_all3zero / (double)(S2.rot_nodes ? S2.rot_nodes : 1), 100.0 * (double)S2.memo_loc_same / (double)(S2.memo_loc_all ? S2.memo_loc_all : 1), 100.0 * (double)S2.memo_p_same / (double)(S2.memo_loc_all ? S2.memo_loc_all : 1), 100.0 * (double)S2.memo_cz_same / (double)(S2.memo_cz_all ? S2.memo_cz_all : 1), (unsigned long long)S2.memo_cz_all, (unsigned long long)S2.sc_all); (void)nn; }
#endif
    const double nc = (double)(S2.walked ? S2.walked : 1);
    return snprintf(b, (size_t)cap,
        "WALK2 mode %d calls %llu walked %llu declined %llu v1 %llu | nodes fast %llu (vertex %llu) exact %llu (flag %llu [node %llu vtx %llu, nonfinite only %llu/%llu], decline %llu, V1 %llu, stack %llu) | "
        "flag bits IOC %llu DZC %llu OFC %llu UFC %llu x4 x5 x6 IDC %llu | inverse %llu (identity %llu) scale nodes %llu | vcache hit %llu miss %llu | verify ok %llu BAD %llu (dead-stack diffs %llu) | "
        "retry try %llu (node flagged %llu, matrix part %llu, points %llu, loop non-finite %llu, declined %llu) -> loop redone natively %llu | us/call walker %.2f | prof us/call: node %.2f vertex %.2f (inverse %.2f) exact %.2f retry %.2f (inside vertex)",
        sa2v_chao_walker, (unsigned long long)S2.calls, (unsigned long long)S2.walked, (unsigned long long)S2.declined, (unsigned long long)S2.v1_used,
        (unsigned long long)S2.nodes_fast, (unsigned long long)S2.nodes_vertex, (unsigned long long)S2.ex_flag + S2.ex_decline + S2.ex_vertex + S2.ex_stack,
        (unsigned long long)S2.ex_flag, (unsigned long long)S2.fl_node, (unsigned long long)S2.fl_vtx, (unsigned long long)S2.fl_fin_node, (unsigned long long)S2.fl_fin_vtx,
        (unsigned long long)S2.ex_decline, (unsigned long long)S2.ex_vertex, (unsigned long long)S2.ex_stack,
        (unsigned long long)S2.flbits[0], (unsigned long long)S2.flbits[1], (unsigned long long)S2.flbits[2], (unsigned long long)S2.flbits[3], (unsigned long long)S2.flbits[7],
        (unsigned long long)S2.inv_all, (unsigned long long)S2.inv_ident, (unsigned long long)S2.sc_all,
        (unsigned long long)S2.vc_hit, (unsigned long long)S2.vc_miss, (unsigned long long)S2.v_ok, (unsigned long long)S2.v_bad, (unsigned long long)S2.v_stack_diff,
        (unsigned long long)S2.rt_try, (unsigned long long)S2.rt_node, (unsigned long long)S2.rt_mat, (unsigned long long)S2.rt_pts, (unsigned long long)S2.rt_nf, (unsigned long long)S2.rt_decl, (unsigned long long)S2.rt_ok,
        S2.walked ? (double)S2.t_walk_ns / 1e3 / nc : 0.0, (double)S2.t_node_ns / 1e3 / nc, (double)S2.t_vtx_ns / 1e3 / nc, (double)S2.t_inv_ns / 1e3 / nc, (double)S2.t_exact_ns / 1e3 / nc, (double)S2.t_retry_ns / 1e3 / nc);
}

/* ---- verify windows with the full vertex arrays (v1's collect_windows stops at 64 vertices; the models go up to 82) ---- */
static void collect_windows2(const u8 *g, uint32_t task, uint32_t D, uint32_t msp) {
    nwins = 0;
    addwin(G_A8, 0x20, "cursors"); addwin(G_MSP, 4, "msp"); addwin(G_ORD, 4, "ord"); addwin(0x01DBD900u, 0x1000, "scratch");
    addwin(msp, 0x30u * 80u, "matstack"); addwin(D, 0x900, "D"); addwin(task, 0x40, "task");
    uint32_t stack[64]; unsigned sp = 0, seen = 0;
    const uint32_t root = R32(g, D + 0x510);
    if (root) stack[sp++] = root;
    while (sp && seen < 128) {
        uint32_t n = stack[--sp];
        while (n && seen < 128) {
            seen++;
            addwin(n, 0x100, "node");
            const uint32_t m = R32(g, n + 4);
            if (m) {
                addwin(m, 0x40, "model");
                const uint32_t cnt = R32(g, m + 0x24) > 512u ? 512u : R32(g, m + 0x24);
                addwin(R32(g, m + 0x28), cnt * 0x18u, "varr28"); addwin(R32(g, m + 0x2C), cnt * 12u, "varr2c");
                addwin(R32(g, m + 0x30), cnt * 12u, "varr30"); addwin(R32(g, m + 0x34), cnt * 0x18u, "varr34");
            }
            const uint32_t mc = R32(g, n + 0xC4);
            if (mc) addwin(mc, 0x30, "c4mat");
            const uint32_t c = R32(g, n + 0x2C);
            if (c && sp < 63) stack[sp++] = c;
            n = R32(g, n + 0x30);
        }
    }
}

/* ---- one-time micro benchmark (diagnostic, logged once): the translated inverse against the native one on the same matrix, on this machine ---- */
static void walk2_bench(WK *w, const float *M0) {
    float Cz[12], out[12], sink = 0.0f;
    memcpy(Cz, M0, 48); Cz[3] = 0.0f; Cz[7] = 0.0f; Cz[11] = 0.0f;
    enum { NB = 400 };
    uint64_t t0 = w_now();
    for (int i = 0; i < NB; i++) { memcpy(out, Cz, 48); guest_inverse(w, out); sink += out[0]; }
    const uint64_t tg = w_now() - t0;
    fpc_clear();
    float g_out[12]; memcpy(g_out, Cz, 48); guest_inverse(w, g_out); fpc_clear();
    t0 = w_now();
    for (int i = 0; i < NB * 20; i++) { Cz[0] = sink * 0.0f + M0[0]; inv3x4(w->g, Cz, out); sink += out[1]; }
    const uint64_t tn = w_now() - t0;
    int same = !memcmp(g_out, out, 48);
    fpc_clear();
    WLOG("WALK2BENCH inverse: translated %.2f us/call, native %.3f us/call (x%d iterations each), same bits %d (sink %g)", (double)tg / 1e3 / NB, (double)tn / 1e3 / (NB * 20), NB, same, (double)sink);
    S2.inv_all = 0; S2.inv_ident = 0;
}

/* ---- verify (mode 6): v2 first, memory restored, the original runs, every window compared, the ORIGINAL result is kept ---- */
static void *verify2_call(void *state, uint32_t pc, void *memory, void *(*real)(void *, uint32_t, void *)) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = gc_rd32(s + GC_ESP);
    uint32_t task, D, root, msp, hi;
    if (!entry_ok(s, g, esp0, &task, &D, &root, &msp, &hi)) { S2.declined++; return real(state, pc, memory); }
    const uint64_t tv0 = w_now();
    collect_windows2(g, task, D, msp);
    static u8 stk_pre[0x800], stk_w[0x800]; static const int rr[] = { GC_EAX, GC_ECX, GC_EDX, GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP };
    uint32_t regs0[8]; for (int i = 0; i < 8; i++) regs0[i] = gc_rd32(s + rr[i]);
    uint16_t sw0, cwv0; memcpy(&sw0, s + HOST_OR_VITA_SW, 2); memcpy(&cwv0, s + CW_CWOFF, 2);
    const uint32_t n0 = snap_take(g, snap_pre);
    memcpy(stk_pre, g + esp0 - 0x7F0u, 0x800);
    if (!n0) { S2.declined++; return real(state, pc, memory); }
    const int ran = walker_run2(state, g, esp0, task, D, root, msp, hi);
    if (!ran) { S2.declined++; return real(state, pc, memory); }
    snap_take(g, snap_w); memcpy(stk_w, g + esp0 - 0x7F0u, 0x800);
    uint32_t regs_w[8]; for (int i = 0; i < 8; i++) regs_w[i] = gc_rd32(s + rr[i]);
    uint16_t sw_w, cw_w; memcpy(&sw_w, s + HOST_OR_VITA_SW, 2); memcpy(&cw_w, s + CW_CWOFF, 2);
    snap_put(g, snap_pre); memcpy(g + esp0 - 0x7F0u, stk_pre, 0x800);
    for (int i = 0; i < 8; i++) gc_wr32(s + rr[i], regs0[i]);
    void *r = real(state, pc, memory);
    snap_take(g, snap_x);
    int bad = 0; uint32_t o = 0;
    for (unsigned i = 0; i < nwins; i++) {
        if (memcmp(snap_w + o, snap_x + o, wins[i].n)) {
            for (uint32_t k = 0; k < wins[i].n; k++) if (snap_w[o + k] != snap_x[o + k]) {
                const uint32_t kk = k & ~3u;
                static unsigned shown; if (shown++ < 30) { uint32_t vw, vx, vp; memcpy(&vw, snap_w + o + kk, 4); memcpy(&vx, snap_x + o + kk, 4); memcpy(&vp, snap_pre + o + kk, 4);
                    WLOG("WALK2MIS #%u window %s %08x+%x: v2 %08x original %08x (before %08x) task %08x", shown, wins[i].nm, wins[i].a, kk, vw, vx, vp, task); }
                bad = 1; break;
            }
        }
        o += wins[i].n;
    }
    int regbad = 0;
    for (int i = 3; i < 8; i++) if (regs_w[i] != gc_rd32(s + rr[i])) regbad = 1;
    { uint16_t swx, cwx; memcpy(&swx, s + HOST_OR_VITA_SW, 2); memcpy(&cwx, s + CW_CWOFF, 2); if ((sw_w & 0x3800u) != (swx & 0x3800u) || cw_w != cwx) regbad = 1; }
    if (regbad) { static unsigned sh; if (sh++ < 10) WLOG("WALK2MIS registers/x87: ebx %08x/%08x esi %08x/%08x edi %08x/%08x ebp %08x/%08x esp %08x/%08x", regs_w[3], gc_rd32(s + GC_EBX), regs_w[4], gc_rd32(s + GC_ESI), regs_w[5], gc_rd32(s + GC_EDI), regs_w[6], gc_rd32(s + GC_EBP), regs_w[7], gc_rd32(s + GC_ESP)); }
    if (memcmp(stk_w, g + esp0 - 0x7F0u, 0x800)) S2.v_stack_diff++;
    if (bad || regbad) S2.v_bad++; else S2.v_ok++;
    S2.t_walk_ns += w_now() - tv0;
    return r;
}

/* the entry for modes 5 (on), 8 (on, phase timers) and 6 (verify); returns NULL when the caller should run the original */
static void *walk2_entry(void *state, uint32_t pc, void *memory, void *(*real)(void *, uint32_t, void *), int mode) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    S2.calls++;
    if (mode == 8) g_prof = 1;
    if (mode == 9) g_noretry = 1;
    if ((S2.calls & WALK_LINE_MASK) == 0u) { char b[1500]; if (sa2v_chaowalk2_line(b, sizeof b)) WLOG("%s", b); if (sa2v_walk_stages) sg_emit(); }
    if (mode == 6) return verify2_call(state, pc, memory, real);
    const uint32_t esp0 = gc_rd32(s + GC_ESP);
    uint32_t task, D, root, msp, hi;
    if (!entry_ok(s, g, esp0, &task, &D, &root, &msp, &hi)) { S2.declined++; return real(state, pc, memory); }
    const uint64_t t0 = w_now();
    if (walker_run2(state, g, esp0, task, D, root, msp, hi)) { S2.walked++; S2.t_walk_ns += w_now() - t0; return memory; }
    S2.declined++; return real(state, pc, memory);
}

#endif
