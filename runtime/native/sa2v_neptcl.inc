/* sa2v_neptcl.inc (included by sa2v_partnat.c after sa2v_pdrawjob.inc): ne_ptcl, the native sprite-particle DRAW pass.
 * Branch native-ptcl (from fps-relax), 2026-11-21; design + numbers: docs/NATIVE_PARTICLES.md.
 *
 * What it replaces: the draw walk 0x492390 (generated body nat_491bf0 + the per-particle guest calls 0x491160 / 0x4911E0 / 0x41C070).
 * Instead of one guest-call chain and one DrawPrimitiveUP per particle, the whole walk is plain C:
 *   - the group / particle lists are walked in the game's own order with the game's own tests (group flags | 400h when N >= [G+24h],
 *     the blend-mode writes to the record [2670544h] + byte [25EFFCCh], _ftol of the age, relax_ptcl thinning, the texlist test, the
 *     record's +8 / +14h / +28h writes, the colour unpack 0x491E70 for groups with flag 80h);
 *   - the quad of every particle is built here: njCalcPoint(M, position) -> the early-out (vz > N: nothing drawn), the unrotated
 *     corners, or translate + rotateZ (angle table lookups as the game) -> the four corners; in plain single precision with the same
 *     operation order as the exact builder (pd_quad / the x87 body), so the vertices are bit-identical except for the sign of a zero;
 *   - the quads of one state RUN go to the game's vertex buffer ([1933EF8h] + cursor [1933F0Ch]) as ONE stitched triangle strip
 *     (strips joined with two repeated vertices, exactly the stitching particle_merge does) and are drawn with ONE call of the
 *     game's own draw 0x41C070 (-> DrawPrimitiveUP -> front end -> backend), instead of one call per particle;
 *   - the state setup 0x491160 stays the game's (a guest call), with part_batch's skip rule evaluated here: a particle whose setup
 *     part_batch would skip (same key, steady run) costs a key compare, no call. Every real setup is preceded by the flush of the
 *     pending run, so the device-call order is: [run] setup [run] setup ... as the game issues them, minus the redundant ones.
 * What it does NOT replace (honest scope): the particle storage (the game's 40h-byte records in guest memory, written by the spawners
 * 0x492660 / 0x492050 and updated by the task main 0x492190 -> part_job on the worker, exact) and the spawn path. Reason (docs/
 * NATIVE_PARTICLES.md section 2): after part_job the simulation is off the critical path, and a native SoA copy would have to be fed
 * from the same guest records every tick (the groups hold caller-owned callbacks / templates), so it would add a copy, not remove work.
 * Fallbacks (the whole walk runs the translated / generated path, counted): not PC24 / round-to-nearest, [1D19BA4h] == 0 (x87 _ftol),
 * the matrix stack full or below its base (the game's rotated path would overwrite the live matrix), a pillarboxed event with the
 * overlay hooks, a vertex buffer within 2 MB of its end, a particle / group pointer outside guest memory.
 *
 * Keys: run.cfg ne_ptcl= (host env SA2V_NE_PTCL), default 0 = the generated walk (unchanged). 1 = the native pass (fast quads),
 * 2 = verify: every quad is also built with the exact builder (pd_quad, the x87 body's arithmetic); the exact corners are DRAWN,
 * the fast ones compared (numerically, so -0 == +0), mismatches + max abs error in the NEPTCL line. Live A/B: ne_ptcl 0/1.
 * ne_ptcl_sort= (default 0; VISUAL COMPROMISE, off unless asked): 1 = within an ADDITIVE-blend group (mode 1: SRCALPHA / ONE, order-independent) the quads are
 * drawn grouped by texture (stable); 2 = the same for every group (alpha-blend groups: the draw order of OVERLAPPING translucent particles of different
 * textures changes; the image differs only where they overlap). It cuts the state setups and draws from one per texture change to one per texture.
 * ne_ptcl_sort=3 (IMAGE-EXACT): a quad may move ahead of earlier quads of other textures only when its screen-space bounding box (x/z, y/z of the
 * corners, a 16 x 16 conservative cell mask) overlaps none of them; non-overlapping translucent quads commute, so the picture is pixel-identical to the
 * game's order while same-texture quads are merged across the quads they do not touch. Culled particles' setups are skipped.
 * ne_ptcl_maxv= (default 2640 vertices = 63 KB, the front end's merge limit is 64 KB / 8192 vertices): the longest stitched run.
 * Coexists with relax_ptcl (thinning applies first, as in the walk), part_batch, particle_merge, part_job. pdraw_job is not used
 * while this pass handles the walk (a job posted for it is cancelled). Counters: NEPTCL line at stop. */
#include "sa2v_guestcall.h"
int sa2v_ne_ptcl;                 /* run.cfg ne_ptcl= (main.c) / host env SA2V_NE_PTCL */
int sa2v_ne_ptcl_maxv = 2640;     /* run.cfg ne_ptcl_maxv= */
int sa2v_ne_ptcl_sort;
int sa2v_ne_ptcl_merge;           /* run.cfg ne_ptcl_merge= : 1 = keep the pending run across a setup that changes no device state (exact draw order) */
#if !defined(__arm__)
int ne_trace;
__attribute__((constructor)) static void ne_trace_env(void) { ne_trace = getenv("SA2V_NE_TRACE") != NULL; }
#endif            /* run.cfg ne_ptcl_sort= (see the header) */
int sa2v_ws_overlay_event(uint32_t gamestate, uint32_t event_id);
extern int sa2v_ws_overlay __attribute__((weak));
extern int sa2v_movie_stretch __attribute__((weak));
extern int sa2v_relax_ptcl_skip(uint32_t particle);
static struct {
    uint64_t walks, handled, parts, thinned, neg, notex, colfn, real, skipped, culled, culled_skip, quads, rot, unrot, draws, solo, capflush, maxrun, overflow, badptr;
    uint64_t fb[8], v_ok, v_bad, us, us_setup, us_draw, ngroups, sorted_groups, sorted_parts, sort_over, s3_runs, s3_moved, s3_viol, s3_pairs, m_peek, m_none, m_calls, m_free;
    double maxerr;
} NE;
static const char *const ne_fbn[8] = { "fpu", "ftol", "mstack", "event", "vbuf", "recptr", "nodev", "other" };
#if defined(SA2V_NE_TIMING)
#define NE_T() sa2v_plat_mono_us()
#else
#define NE_T() 0ull
#endif
#define NE_FB(i) do { NE.fb[i]++; return 0; } while (0)
static inline uint32_t ne_ftol(float f) { const double d = (double)f; return (d > -2147483649.0 && d < 2147483648.0) ? (uint32_t)(int32_t)d : 0x80000000u; }
static inline int ne_pok(uint32_t a, uint32_t n) { return a >= 0x10000u && a + n > a && a + n <= 0x0A000000u; }
typedef struct { u8 *g; uint32_t vb, w0, nv, maxv; int overflow; int nat; const uint8_t *alias; const uint8_t *src; } ne_run;   /* src (mt_ptcl=5): the pending run's bytes are at src (the job's block), NOT in the game's buffer */   /* nat / alias: mt_ptcl=4 (the native draw; the run's bytes already placed in the UP ring) */
static int ne_draw_nat(u8 *g, ne_run *r); static void ne_draw_chk(void *state, u8 *g, ne_run *r);
static struct { uint64_t d_mat, b_nocopy, bytes_nocopy; } NJ5;   /* mt_ptcl=5 counters: runs copied to the game's buffer after all, buckets / bytes not copied */
/* one 24-byte vertex (x y z colour u v) at the run's cursor */
static inline void ne_vtx(u8 *q, uint32_t xb, uint32_t yb, uint32_t zb, uint32_t col, uint32_t ub, uint32_t vbits) {
    wr32(q, xb); wr32(q + 4, yb); wr32(q + 8, zb); wr32(q + 12, col); wr32(q + 16, ub); wr32(q + 20, vbits);
}
/* draw the pending run: the descriptor the quad builder leaves (EFC = 98h strip, F04 = vertex count, F08 = the run's offset), the
 * cursor advanced, then the game's own 0x41C070 (which zeroes the descriptor again) */
static void ne_flush(void *state, ne_run *r) {
    if (!r->nv) return;
    u8 *g = r->g;
    wr32(g + 0x01933F08u, r->w0); wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, r->nv);
    wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
    wr32(g + 0x01933F0Cu, r->w0 + 24u * r->nv);
    NE.draws++; if (r->nv > NE.maxrun) NE.maxrun = r->nv;
    const uint64_t t0_ = NE_T();
    if (r->nat == 2) ne_draw_chk(state, g, r);
    else if (!(r->nat && ne_draw_nat(g, r))) {
        if (r->src) { memcpy(g + r->vb + r->w0, r->src, 24u * r->nv); NJ5.d_mat++; }   /* mt_ptcl=5: the guest chain reads the game's buffer: the bytes go there after all */
        gc_call(state, 0x41C070u, NULL, 0, NULL);
    }
    NE.us_draw += NE_T() - t0_;
    r->w0 += 24u * r->nv; r->nv = 0; r->alias = NULL; r->src = NULL;
}
/* append one quad (corners c[12] as float bits, colour, uv words) to the run; the first quad of a run starts it, later ones are stitched */
static inline void ne_append(void *state, ne_run *r, const uint32_t *c, uint32_t col, uint32_t u01, uint32_t u23, uint32_t qa, uint32_t qb) {
    if (r->nv + 6u + 4u > r->maxv) { NE.capflush++; ne_flush(state, r); }
    if (r->w0 + 24u * (r->maxv + 8u) > 0x01400000u) { r->overflow = 1; NE.overflow++; return; }
    u8 *q = r->g + r->vb + r->w0 + 24u * r->nv;
    if (__builtin_expect(r->src != NULL, 0)) { memcpy(r->g + r->vb + r->w0, r->src, 24u * r->nv); r->src = NULL; NJ5.d_mat++; }   /* mt_ptcl=5: a quad joins a run whose bytes were not copied: copy them now (the stitch reads them) */
    r->alias = NULL;
    if (r->nv) {   /* stitch: the last vertex again, then the first vertex of this quad once more (so the strip restarts at an even index) */
        memcpy(q, q - 24, 24); ne_vtx(q + 24, c[0], c[1], c[2], col, u01, qa);
        q += 48; r->nv += 2u;
    }
    ne_vtx(q, c[0], c[1], c[2], col, u01, qa);
    ne_vtx(q + 24, c[3], c[4], c[5], col, u01, qb);
    ne_vtx(q + 48, c[6], c[7], c[8], col, u23, qa);
    ne_vtx(q + 72, c[9], c[10], c[11], col, u23, qb);
    r->nv += 4u; NE.quads++;
}
static int ne_event_gate(const u8 *g) {
    const uint32_t gsv = rd32(g + 0x0174B040u), evv = rd32(g + 0x01DB0FCCu);
    if (&sa2v_ws_overlay && sa2v_ws_overlay && sa2v_ws_overlay_event(gsv, evv)) return 1;
    if (&sa2v_movie_stretch && sa2v_movie_stretch && gsv == 8u) return 1;
    return 0;
}
/* the exact builder's corners for the same inputs (pd_quad: the x87 body's arithmetic) */
static void ne_exact(const u8 *g, const float *M, uint32_t Nb, uint32_t P, uint32_t zoffb, uint32_t sizeb, uint32_t fl, pd_ent *e) {
    e->a4 = zoffb; e->a8 = e->ac = sizeb; e->ang = rd32(g + P); e->fl = (uint8_t)(fl & 0x70u);
    e->vec = P + 8u; e->v[0] = rd32(g + P + 8u); e->v[1] = rd32(g + P + 0xCu); e->v[2] = rd32(g + P + 0x10u);
    pd_quad(g, e, M, Nb);
}
/* one prepared particle: its quad (when drawn), colour, texture record X and frame index */
typedef struct { uint32_t c[12], col, X, idx; } ne_q;
#define NE_MAXQ 3072u
#define NE_MAXB 256u
static uint32_t ne_rmask[NE_MAXB][8]; static uint8_t ne_solo_[NE_MAXQ];
#if !defined(__arm__)
static float ne_bb[NE_MAXQ][4]; static uint16_t ne_pos[NE_MAXQ]; static int ne_sortcheck = -1;
#endif
static ne_q ne_buf[NE_MAXQ]; static uint16_t ne_next[NE_MAXQ], ne_bhead[NE_MAXB], ne_btail[NE_MAXB]; static uint32_t ne_bX[NE_MAXB], ne_bidx[NE_MAXB]; static uint8_t ne_bdrawn[NE_MAXB], ne_st[NE_MAXQ];
typedef struct {
    void *state; u8 *g; uint32_t rec, M, Nb, nvb, one, last_m[12]; float Mf[12], N;
    ne_run run; int verify, pbm, have_m; sa2v_d3d9 *dev;
    uint64_t parts, thin, neg, notex, col, real, skipped, cull, cull_skip, rot, unrot, solo;
    uint32_t loops;
    uint32_t u01, u23, qa, qb, arg, ebx, fl;   /* the group's */
} ne_ctx;
/* particle P of group G (flags ebx, texlist slot t1): 0 = not drawn at all, 1 = culled (vz > N: its setup still counts), 2 = quad ready in *q.
 * Thinning, ftol, colour unpack and the texlist tests are the walk's, in its order. */
static inline int ne_prep(ne_ctx *x, uint32_t t1, uint32_t P, ne_q *q, int record_rec) {
    u8 *g = x->g; const uint32_t rec = x->rec, ebx = x->ebx, fl = x->fl;
    x->parts++;
    const uint32_t idx = ne_ftol(ldf(g + P + 0x18u));
    if (__builtin_expect(sa2v_relax_ptcl > 1, 0) && sa2v_relax_ptcl_skip(P)) { x->thin++; return 0; }
    if ((int32_t)idx < 0) { x->neg++; return 0; }
    uint32_t col = rd32(g + P + 0x14u);
    /* Wave 32: 0x491E70(0xFFFFFFFF, col) under PC24 is bit-exact identity for all 2^32 colors */
    if ((int8_t)ebx < 0) x->col++;
    if (!ne_pok(t1, 4u)) { NE.badptr++; return 0; }
    const uint32_t tl0 = rd32(g + t1);
    if (!ne_pok(tl0 + 8u, 4u)) { NE.badptr++; return 0; }
    if (rd32(g + tl0 + 8u) == 0u) { x->notex++; return 0; }
    const uint32_t tl = record_rec ? rd32(g + rd32(g + rec + 0x20u)) : tl0;
    const uint32_t ea = tl + idx * 12u + 8u;
    if (!ne_pok(ea, 4u)) { NE.badptr++; return 0; }
    const uint32_t ent = rd32(g + ea);
    if (!ne_pok(ent + 0xCu, 4u)) { NE.badptr++; return 0; }
    const uint32_t X = rd32(g + ent + 0xCu);
    if (!ne_pok(X, 4u)) { NE.badptr++; return 0; }
    q->X = X; q->idx = idx; q->col = col;
    /* ---- the quad ---- */
    const float *Mf = x->Mf, N = x->N;
    const float vx0 = ldf(g + P + 8u), vy0 = ldf(g + P + 0xCu), vz0 = ldf(g + P + 0x10u);
    float px = Mf[1] * vy0 + Mf[0] * vx0; px = px + Mf[2] * vz0;
    float py = Mf[4] * vx0 + Mf[5] * vy0; py = py + Mf[6] * vz0;
    float pz = Mf[8] * vx0 + Mf[9] * vy0; pz = pz + Mf[10] * vz0;
    const float vx = Mf[3] + px, vy = Mf[7] + py, vz = Mf[11] + pz;
    const int gt = vz > N;
    if (gt && !x->verify) { x->cull++; return 1; }
    const float p38 = ldf(g + P + 0x38u);
    const float zoff = ((ebx & 0x100u) && !(N == p38)) ? p38 : N;
    const float w = ldf(g + P + 4u) * 0.5f, h = w;
    const uint32_t ang = rd32(g + P);
    uint32_t *c = q->c;
    if ((ang & 0xFFFFu) == 0u) {
        const float xm = vx - w, xp = w + vx, zz = vz + zoff;
        float y0, y1;
        if (fl & 0x40u) { y0 = vy; y1 = (h + h) + vy; } else { y0 = vy - h; y1 = h + vy; }
        c[0] = pd_fb(xm); c[1] = pd_fb(y0); c[2] = pd_fb(zz); c[3] = pd_fb(xm); c[4] = pd_fb(y1); c[5] = pd_fb(zz);
        c[6] = pd_fb(xp); c[7] = pd_fb(y0); c[8] = pd_fb(zz); c[9] = pd_fb(xp); c[10] = pd_fb(y1); c[11] = pd_fb(zz);
        x->unrot++;
    } else {
        const float sn = pd_trig(g, ang, 0), cn = pd_trig(g, ang, 1), ns = -sn, zz = vz + zoff, nw = -w, nh = -h;
        /* corners (-w,-h) (-w,h) (w,-h) (w,h): X = vx + (ns*y + cn*x), Y = vy + (sn*x + cn*y), Z = vz + zoff (njCalcPoint of translate * rotateZ) */
        c[0] = pd_fb(vx + (ns * nh + cn * nw)); c[1] = pd_fb(vy + (sn * nw + cn * nh)); c[2] = pd_fb(zz);
        c[3] = pd_fb(vx + (ns * h + cn * nw));  c[4] = pd_fb(vy + (sn * nw + cn * h));  c[5] = pd_fb(zz);
        c[6] = pd_fb(vx + (ns * nh + cn * w));  c[7] = pd_fb(vy + (sn * w + cn * nh));  c[8] = pd_fb(zz);
        c[9] = pd_fb(vx + (ns * h + cn * w));   c[10] = pd_fb(vy + (sn * w + cn * h));  c[11] = pd_fb(zz);
        x->rot++;
    }
    if (x->verify) {
        pd_ent e; ne_exact(g, Mf, x->Nb, P, pd_qbits((double)zoff), pd_qbits(r24((double)ldf(g + P + 4u) * 0.5)), fl, &e);
        const int egt = e.kind == 0;
        int bad = egt != gt;
        if (!egt && !gt) {
            for (int i = 0; i < 12; i++) {
                const float a = pd_f(c[i]), b = pd_f(e.c[i]);
                if (!(a == b) && !(a != a && b != b)) { bad = 1; const double er = a > b ? (double)a - (double)b : (double)b - (double)a; if (er > NE.maxerr) NE.maxerr = er; }
            }
            memcpy(c, e.c, 12 * sizeof(uint32_t));   /* the exact corners are drawn */
            if (e.kind == 2) { memcpy(x->last_m, e.m, sizeof x->last_m); x->have_m = 1; }
        }
        if (bad) NE.v_bad++; else NE.v_ok++;
        if (gt) { x->cull++; return 1; }
    }
    return 2;
}
/* ---- mt_ptcl=6 (native-mt J, docs/NATIVE_MT.md s.13.5 / 13.6): the setup 0x491160 of a STEADY transition whose key differs from the previous setup's only in
 * the texture record (r8) and its texture object (t1c) without the guest chain. Census + disassembly: such a setup makes one effective device call and
 * three guest stores: T = [t1c+0Ch]; the wrapper's cached SetTexture (0x868310: skipped when byte [w+374h] != 0 and [w+F8h] == T); [w+F8h] = T;
 * [rs+63Ch] = t1c ([1A557BCh] + 63Ch, 0x41FA60); [19341A0h] = t1c (0x4291B0). Everything else the chain sets is already set (part_batch's steady premise:
 * the run's two previous setups were real). Preconditions checked per setup; any miss = the guest call. The device call goes through part_batch's own
 * replay path (pb_call_check / pb_call_do, slot 65). Not reproduced: the chain's dead registers / stack frame (as mode 4's draw), front-end statistics. */
static struct { uint64_t n, call, hit, fb, v_ok, v_bad, v_n; } NT;
#if !defined(__arm__)
int nj_mut_get(void);
#endif
static int nj_tail;   /* this walk: 1 = use the tail, 2 = verify it against the real chain (mt_ptcl=2) */
typedef struct { uint32_t T, w, rs, t1c, self; int need; } ne_tail;
static int ne_tail_ok(const u8 *g, const pb_key *k, ne_tail *t) {
    const pb_key *p = &pb.key;
    if (!pb.open || pb3.nreal < 2u) return 0;
    if (k->arg != p->arg || k->m38 != p->m38 || k->rec != p->rec || k->rc != p->rc || k->r18 != p->r18 || k->t0 != p->t0 || k->t18 != p->t18 || k->gen != p->gen || k->cre != p->cre) return 0;
    if (!k->t1c || !ne_pok(k->t1c, 0x10u)) return 0;
    const uint32_t w = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
    if (!ne_pok(w, 0x378u) || !ne_pok(rs, 0x640u)) return 0;
    const uint32_t vt = rd32(g + w);
    if (!ne_pok(vt, 0xF0u) || rd32(g + vt + 0xECu) != 0x00867540u) return 0;
    t->w = w; t->rs = rs; t->t1c = k->t1c; t->self = rd32(g + w + 0x38u);
    t->T = rd32(g + k->t1c + 0xCu);
#if !defined(__arm__)
    if (nj_mut_get() == 12) t->T = rd32(g + k->t1c + 8u);   /* mutant 12: the texture from the wrong field */
#endif
    t->need = !g[w + 0x374u] || rd32(g + w + 0xF8u) != t->T;
    return 1;
}
/* 1 = done; 0 = not possible this time (nothing was changed: the caller makes the guest call) */
static int ne_tail_do(void *state, u8 *g, sa2v_d3d9 *d, const pb_key *k, const ne_tail *t) {
    sa2v_rt *rt = pb_rt(); sa2v_com *c = rt ? (sa2v_com *)rt->com : NULL;
    if (!c || rt->trapped || rt->trace || sa2v_glue_clock || d->ty[SA2V_T_DEVICE] < 0) return 0;
    if (t->need) {
        if (!sa2v_fe_cap.on) {
            const int64_t tid = sa2v_d3d9_fe_tex_id(d, t->T);
            if (tid >= 0) { sa2v_d3d9_fe_set_texture_id(d, 0u, (uint32_t)tid); NT.call++; goto tail_done; }
        }
        pb_call pc; memset(&pc, 0, sizeof pc);
        pc.type = (uint8_t)d->ty[SA2V_T_DEVICE]; pc.slot = 65u; pc.argc = (uint8_t)c->fast[pc.type][65].argc; pc.eff = 1; pc.self = t->self; pc.caller = 0x0086836Du; pc.args[0] = 0u; pc.args[1] = t->T;
        if (!pb_call_check(rt, c, g, &pc)) return 0;
        pb_call_do(rt, c, (u8 *)state, g, &pc);
        if (rt->trapped) return 1;
        NT.call++;
    } else NT.hit++;
tail_done:
#if !defined(__arm__)
    if (nj_mut_get() != 13)   /* mutant 13: the wrapper's texture cache not updated */
#endif
    wr32(g + t->w + 0xF8u, t->T);
    wr32(g + t->rs + 0x63Cu, t->t1c); wr32(g + 0x019341A0u, t->t1c);
    pb.key = *k; NT.n++;
    return 1;
}
/* mt_ptcl=2: the real chain ran between the snapshot nt_g0 and now; compare with what the tail would have done */
static u8 nt_g0[PB_GBYTES]; static uint32_t nt_r[PB_NR][2], nt_e0;
static int nt_snap(const u8 *g, const sa2v_d3d9 *d) {
    pb_ranges(g, nt_r); unsigned o = 0, tot = 0;
    for (unsigned i = 0; i < PB_NR; i++) tot += nt_r[i][1];
    if (tot > PB_GBYTES) return 0;
    for (unsigned i = 0; i < PB_NR; i++) { if (nt_r[i][0]) memcpy(nt_g0 + o, g + nt_r[i][0], nt_r[i][1]); o += nt_r[i][1]; }
    nt_e0 = d->stats.sets - d->stats.sets_redundant;
    return 1;
}
static void nt_check(const u8 *g, const sa2v_d3d9 *d, const ne_tail *t) {
    unsigned o = 0; int bad = 0;
    for (unsigned i = 0; i < PB_NR; i++) {
        if (nt_r[i][0]) for (unsigned j = 0; j + 4u <= nt_r[i][1]; j += 4u) {
            const uint32_t b = rd32(g + nt_r[i][0] + j);
            if (rd32(nt_g0 + o + j) == b) continue;
            const uint32_t a = nt_r[i][0] + j;
            if (!((a == t->rs + 0x63Cu && b == t->t1c) || (a == t->w + 0xF8u && b == t->T) || (a == 0x019341A0u && b == t->t1c))) bad = 1;
        }
        o += nt_r[i][1];
    }
    if (rd32(g + t->w + 0xF8u) != t->T || rd32(g + t->rs + 0x63Cu) != t->t1c || rd32(g + 0x019341A0u) != t->t1c) bad = 1;
    const uint32_t eff = (d->stats.sets - d->stats.sets_redundant) - nt_e0;
    if (eff > 1u || (!t->need && eff)) bad = 1;
    NT.v_n++; if (bad) NT.v_bad++; else NT.v_ok++;
}
/* the record writes + setup 0x491160(arg) for texture record X / frame idx: skipped when part_batch would skip it (same rule, same key), else the real chain */
static inline void ne_setup(ne_ctx *x, uint32_t X, uint32_t idx, int *skipped_out) {
    u8 *g = x->g; const uint32_t rec = x->rec;
    wr32(g + rec + 8u, X + 4u); wr32(g + rec + 0x28u, idx); wr32(g + rec + 0x14u, rd32(g + X));
    int skip = 0, same_dbg = -1, havek = 0;
    pb_key k;
    if (x->pbm) {
        const uint32_t r8 = X + 4u; havek = 1;
        k.arg = x->arg; k.m38 = rd32(g + 0x1AEFC38u); k.rec = rec; k.r8 = r8; k.rc = rd32(g + rec + 0xCu); k.r18 = rd32(g + rec + 0x18u);
        k.t0 = r8 ? rd32(g + r8) : 0; k.t18 = r8 ? rd32(g + r8 + 0x18u) : 0; k.t1c = r8 ? rd32(g + r8 + 0x1Cu) : 0;
        k.gen = x->dev->res_gen; k.cre = x->dev->stats.created[SA2V_T_TEXTURE];
        const int same = pb.open && memcmp(&k, &pb.key, sizeof k) == 0; same_dbg = same;
        if (x->pbm >= 3) skip = same && pb.open && pb3.nreal >= 2u;
        else if (x->pbm == 1) skip = same && pb.same >= 2u;
    }
#if !defined(__arm__)
    if (ne_trace && x->pbm) { pb_key k2; const uint32_t r8 = X + 4u; (void)k2; fprintf(stderr, "NETR w %u arg %u r8 %08x rc %08x same %d nreal %u skip %d\n", (unsigned)pn_cnt.draw, x->arg, r8, rd32(g + rec + 0xCu), same_dbg, pb3.nreal, skip); }
#endif
    int noflush = 0;
    if (!skip && x->pbm >= 3 && pb.open && pb3.nreal >= 2u && x->run.nv) {
        /* part_batch's memo knows this transition: an entry with no effective device call changes no state, so the pending quads need no flush */
        NE.m_peek++;
        pb_key k3; const uint32_t r8 = X + 4u;
        k3.arg = x->arg; k3.m38 = rd32(g + 0x1AEFC38u); k3.rec = rec; k3.r8 = r8; k3.rc = rd32(g + rec + 0xCu); k3.r18 = rd32(g + rec + 0x18u);
        k3.t0 = r8 ? rd32(g + r8) : 0; k3.t18 = r8 ? rd32(g + r8 + 0x18u) : 0; k3.t1c = r8 ? rd32(g + r8 + 0x1Cu) : 0;
        k3.gen = x->dev->res_gen; k3.cre = x->dev->stats.created[SA2V_T_TEXTURE];
        pb_entry *e = pb_find(&pb.key, &k3, pb_hash(&pb.key, &k3));
        sa2v_rt *rt3 = pb_rt();
        if (!e || !e->ok) NE.m_none++;
        else if (e->ncalls) NE.m_calls++;
        else if (sa2v_ne_ptcl_merge && rt3 && !rt3->trapped && !rt3->trace && !sa2v_glue_clock) { noflush = 1; NE.m_free++; }
    }
#if !defined(__arm__)
    {   /* host test hook SA2V_NE_FORCE_NOFLUSH=1 (EVERY mode, so the stock run sees it too; it changes the picture, equally in both runs): every fourth real setup keeps
           the pending run, as ne_ptcl_merge's state-free transition does. Exercises a quad joining a run mode 5 did not copy (ne_append's copy-after-all). */
        static int fnf = -1; static unsigned nfnf; if (fnf < 0) fnf = getenv("SA2V_NE_FORCE_NOFLUSH") != NULL;
        if (fnf && !skip && x->run.nv && (nfnf++ & 3u) == 0u) noflush = 1;
    }
#endif
    if (skip) { pb.skipped++; x->skipped++; }
    else {
        if (!noflush) ne_flush(x->state, &x->run);
        const uint64_t t0_ = NE_T(); const uint32_t a = x->arg;
        ne_tail tl; const int tok = nj_tail && havek && x->pbm >= 3 && ne_tail_ok(g, &k, &tl);
        if (tok && nj_tail == 1 && ne_tail_do(x->state, g, x->dev, &k, &tl)) { }
        else if (tok && nj_tail == 2 && nt_snap(g, x->dev)) { gc_call(x->state, 0x491160u, NULL, 1, &a); nt_check(g, x->dev, &tl); }
        else { if (tok) NT.fb++; gc_call(x->state, 0x491160u, NULL, 1, &a); }
        NE.us_setup += NE_T() - t0_; x->real++;
    }
    if (skipped_out) *skipped_out = skip;
}
static inline void ne_emit(ne_ctx *x, const ne_q *q) {
    const float zzf = pd_f(q->c[2]);
    if (zzf > -1.13f && zzf < -1.0f) {   /* possible HUD-row candidate depth (sa2v_hud_row_candidate_state): drawn alone, as the game's own single quad */
        ne_flush(x->state, &x->run); ne_append(x->state, &x->run, q->c, q->col, x->u01, x->u23, x->qa, x->qb); ne_flush(x->state, &x->run); NE.solo++; x->solo++;
        return;
    }
    if (x->run.overflow) return;
    ne_append(x->state, &x->run, q->c, q->col, x->u01, x->u23, x->qa, x->qb);
}
/* sort=3: the quad's conservative 16x16 screen-cell mask (x/z, y/z of its corners; a quad whose z is not safely negative blocks everything) */
static inline void ne_qmask(const uint32_t *c, uint32_t *m, float *bb) {
    const float z = pd_f(c[2]);
    if (!(z < -1.0e-6f)) { for (int i = 0; i < 8; i++) m[i] = 0xFFFFFFFFu; if (bb) { bb[0] = bb[2] = -1e30f; bb[1] = bb[3] = 1e30f; } return; }
    const float inv = 1.0f / z;
    float u0 = 1e30f, u1 = -1e30f, v0 = 1e30f, v1 = -1e30f;
    for (int i = 0; i < 4; i++) { const float u = pd_f(c[3 * i]) * inv, v = pd_f(c[3 * i + 1]) * inv; if (u < u0) u0 = u; if (u > u1) u1 = u; if (v < v0) v0 = v; if (v > v1) v1 = v; }
    if (bb) { bb[0] = u0; bb[1] = u1; bb[2] = v0; bb[3] = v1; }
    int x0 = (int)((u0 + 2.0f) * 4.0f), x1 = (int)((u1 + 2.0f) * 4.0f), y0 = (int)((v0 + 1.5f) * (16.0f / 3.0f)), y1 = (int)((v1 + 1.5f) * (16.0f / 3.0f));
    if (u0 + 2.0f < 0) x0 = 0; if (u1 + 2.0f < 0) x1 = 0; if (v0 + 1.5f < 0) y0 = 0; if (v1 + 1.5f < 0) y1 = 0;
    if (x0 < 0) x0 = 0; if (x0 > 15) x0 = 15; if (x1 < 0) x1 = 0; if (x1 > 15) x1 = 15;
    if (y0 < 0) y0 = 0; if (y0 > 15) y0 = 15; if (y1 < 0) y1 = 0; if (y1 > 15) y1 = 15;
    for (int i = 0; i < 8; i++) m[i] = 0;
    const uint32_t row = (uint32_t)(((1u << (x1 + 1)) - 1u) & ~((1u << x0) - 1u));
    for (int y = y0; y <= y1; y++) m[y >> 1] |= row << ((y & 1) * 16);
}
/* ================= mt_ptcl (MT slice L3, docs/NATIVE_MT.md section 10): the walk's pure part as a job on another core =================
 * Posted at the display pass entry (sa2v_pdraw_disp_entry), the job walks the group / particle lists READ-ONLY (no guest write, no
 * guest call) and builds, for every texture-grouped group (ne_ptcl_sort >= 2, or 1 with an additive group), the PLAN the walk's first
 * phase would build: per particle the words it read (P, angle, size, position, colour, age, [P+38h]), its status (not drawn / culled /
 * quad), the texture record X, the 12 corner floats; per group the bucket list (texture, frame, drawn) and each bucket's chain, in
 * the order the walk would emit them (sort 3: the screen-cell masks and the backward bucket search are done here too).
 * Core 0, in the walk (neptcl_try), still does everything with side effects in the game's order: the group writes, 0x42A870, the
 * record writes + setup 0x491160 per bucket, the vertex bytes into the game's buffer, the draw 0x41C070. For a group it takes the
 * plan ONLY when every input the job used is equal NOW: the matrix M (pointer + 12 words) and N at the walk's entry, the sort mode,
 * the group's G / [G] / [G+24h] / [G+4] / [G+30h], and for each particle in list order: the same P, the same seven words + colour,
 * and the texture chain re-read here ([t1] -> [+8] -> entry -> [+0Ch]) giving the same status and X; the list must end where the
 * job's did. Same inputs -> the same deterministic phase 1 -> the same plan; anything else (job not finished, a mismatch, a group
 * with the colour callback (flag 80h), a full table, a bad pointer) runs the unchanged inline code for that group. So a late, stale
 * or wrong plan can only cost time; it cannot change a guest word or a draw.
 * Keys: run.cfg mt_ptcl= (host env SA2V_MT_PTCL) 0 off (default), 1 the job, 2 verify (main WAITS for the job, runs the inline
 * phase 1 as always and compares its tables with the plan: buckets, chains, statuses, corners; the inline result is drawn);
 * mt_ptcl_core= (SA2V_MT_PTCL_CORE, default 2): the job thread's core. Live A/B "mt_ptcl" 0/1. MTPTCL line at stop.
 * Host mutants SA2V_NJ_MUT (5-8: native-mt F, modes 3 / 4): 5 = one bit of the first vertex block, 6 = one bit of the first arena run, 7 = the native draw one triangle short,
 * 8 = the arena alias two vertices off; native-mt J (mode 5): 9 = the no-copy source one vertex off (shows without an arena only), 10 = control (mode 5 with the copy kept), 11 = test hook (every third
 * uncopied run refused by the native draw: the copy-after-all path; must stay identical); 1 = one corner bit of one quad in the plan (per-quad path only), 2 = validation skips the particle words (needs SA2V_NJ_POKE=1 in
 * both runs: a particle changes after the plan was made), 3 = two buckets swapped, 4 = M / N not checked at the walk. SA2V_NJ_SLOW=us:
 * two jobs in three start late (the late / busy paths).
 * Thread safety: NJ.state is the only hand-off (0 idle, 1 posted, 2 running, 3 done; main: 0 -> 1 and 3 -> 0; job thread: 1 -> 2 -> 3).
 * The plan tables and NJ's job fields are written by the job thread only between 1 and 3 and read by main only after it loaded 3
 * (acquire); the parameters are written by main before it stores 1 (release). Guest memory: the job only reads; every pointer is range
 * checked, every loop bounded. Main never waits in mode 1 (not finished at the walk = cancel flag + inline). Memory: static tables
 * 2048 x 100 B + buckets + masks = ~225 KB of .bss (not the newlib heap), one 64 KB thread stack. */
#include "sa2v_plat.h"
int sa2v_mt_ptcl;
int sa2v_mt_ptcl_core = 2;
#define NJ_MAXE 2048u
#define NJ_MAXG 48u
#define NJ_MAXBK 512u
typedef struct { ne_q q; uint32_t P, w[7]; uint16_t next; uint8_t st, tst; } nj_ent;   /* w: [P], [P+4], [P+8], [P+0Ch], [P+10h], [P+18h], [P+38h]; q.col = [P+14h]; tst = 1 + texture status when it was looked up */
typedef struct { uint32_t G, f0, f24, t1, P0, e0, ne, b0, nb, nq, parts, neg, notex, cull, rot, unrot, s3_runs, s3_moved; uint64_t vh0, vh1; uint32_t tc_idx[16], tc_X[16]; uint8_t tc_ts[16], ntex_chk; uint8_t ok; } nj_grp;
typedef struct { uint32_t X, idx; uint16_t head, tail; uint8_t drawn, blk; uint16_t s0, ns; uint32_t nv, nq, nsolo, ncap; } nj_bkt;   /* blk: the bucket's vertex blocks are in nj_vb (segments s0 .. s0+ns) */
typedef struct { uint32_t off, aoff, nv; uint8_t solo; } nj_seg;   /* one flushed run: nv vertices of 24 B at nj_vb + off (and at arena + aoff when aoff != ~0); solo = the single quad drawn alone */
#define NJ_VB (192u << 10)
#define NJ_MAXSEG 1024u
#define NJ_ARENA (160u << 10)
static uint8_t nj_vb[NJ_VB] __attribute__((aligned(16))); static nj_seg nj_s[NJ_MAXSEG];
static nj_ent nj_e[NJ_MAXE]; static uint32_t nj_P[NJ_MAXE]; static nj_grp nj_g[NJ_MAXG]; static nj_bkt nj_b[NJ_MAXBK]; static uint32_t nj_rmask[NE_MAXB][8];
#define NJ_VH_MIX(h0_, h1_, P_, w0_, w1_, w2_, w3_, w4_, col_, w5_, w6_) do { \
    uint32_t _a = (uint32_t)(h0_) ^ (P_);  _a = (_a ^ (w0_)) * 2654435761u; \
    uint32_t _b = (uint32_t)(h1_) ^ (w1_); _b = (_b ^ (w2_)) * 2246822519u; \
    _a = (_a ^ (w3_) ^ ((w4_) * 3266489917u)) * 668265263u + (_b >> 13); \
    _b = (_b ^ (col_) ^ ((w5_) * 374761393u) ^ (w6_)) * 2654435761u + (_a >> 15); \
    (h0_) = (uint64_t)_a; (h1_) = (uint64_t)_b; \
} while (0)
static struct {
    volatile uint32_t state, cancel, quit;
    const u8 *g; uint32_t M, mm[12], Nb, csr; int sort, relax; /* parameters (main, before the post) */
    int mode; uint32_t maxv, nvb; uint8_t *ar; uint32_t ar_cap; /* mode >= 3: vertex blocks (run cap maxv, the group uv word nvb); ar: the UP-ring arena of this post (mode 4) or NULL */
    uint32_t ng, nent, nbk; uint64_t us;                     /* results (job thread) */
    uint32_t vb_used, nseg, ar_used, blk_full;               /* results: block bytes, segments, arena bytes, buckets without blocks (a table was full) */
    sa2v_gfx_job gj; int gj_open;                            /* the arena's owner (C-J6: the ring waits for it while it is in BUILD); gj_open: main, begun at the post */
    sa2v_plat_sem sem; int up;
} NJ;
static struct { uint64_t posts, busy, nothread, walks_plan, walks_noplan, late, waited, inval_m, g_taken, g_notok, g_inval, g_short, q_plan, job_us, jobs, us_plan, us_noplan, walks_off, us_off, v_g_ok, v_g_bad, v_q, stale;
    uint64_t q_blk, b_blk, b_quad, b_noblk, vb_bytes, blk_full, ar_posts, ar_grants, ar_live, ar_stale, ar_bytes, d_nat, d_alias, d_guest, v_b_ok, v_b_bad, v_b_skip, v_d_ok, v_d_bad, us_m[8], walks_m[8]; } NJS;
static int nj_live, nj_blk, nj_ar_live, nj_v_ok, nj_nocopy; static uint32_t nj_gi, nj_ar_want, nj_v_gi;   /* nj_blk: this walk may take vertex blocks; nj_ar_live: their arena copies are valid for this frame; nj_ar_want: bytes to ask for at the next post */
#if !defined(__arm__)
static int nj_mut = -1;
#define NJ_MUT() (nj_mut < 0 ? (nj_mut = getenv("SA2V_NJ_MUT") ? atoi(getenv("SA2V_NJ_MUT")) : 0) : nj_mut)
#else
#define NJ_MUT() 0
#endif
/* mt_ptcl=4: the run's draw without the guest chain 0x41C070 -> 0x867D60 and its COM dispatch (the pattern of nce_cup, sa2v_chunkpkt_hook.c): the
 * declaration as 0x867D60 sets it (skipped when its cache [w+60h] holds it and byte [w+374h] is set), the DrawPrimitiveUP method itself (every gate of
 * the stock path) and the chain's guest-visible stores ([w+60h], [w+64h], the descriptor zeroed). 0 = not done (the guest call follows).
 * ne_nat_ok: the facts 0x41C070 would compute for a 98h descriptor, read from the game's own tables once per walk: type 98h -> index i with the count
 * rule "vertices - 2" (jump table 0x41C130[i] == 0x41C0DA) and the D3D type 5 (strip). */
int sa2v_d3d9_ptcl_draw_up(uint32_t decl_addr, int set_decl, uint32_t count, uint32_t guest_ptr, uint32_t stride, const void *alias, const void *src);
static int ne_nat_ok(const u8 *g) {
    uint32_t i = 0;
    for (uint32_t k = 0; k < 7u; k++) if (rd32(g + 0x0174BB60u + 8u * k) == 0x98u) { i = rd32(g + 0x0174BB64u + 8u * k); break; }
    if (i > 5u || rd32(g + 0x0041C130u + 4u * i) != 0x0041C0DAu) return 0;
    const uint32_t pt = rd32(g + 0x0174C1D4u);
    if (!ne_pok(pt, 8u * i + 8u) || rd32(g + pt + 8u * i + 4u) != 5u) return 0;
    sa2v_rt *rt = pb_rt();
    return rt && !rt->trapped && !rt->trace && !sa2v_glue_clock;
}
static inline int ne_nat_in(const u8 *g, uint32_t *wo, uint32_t *declo, int *cachedo) {
    const uint32_t w = rd32(g + 0x01A557C0u), fmt = rd32(g + 0x0174F7E8u);
    if (!ne_pok(w, 0x378u) || !ne_pok(fmt, 0x28u)) return 0;
    const uint32_t vt = rd32(g + w);
    if (!ne_pok(vt, 0x58u) || rd32(g + vt + 0x54u) != 0x00867D60u) return 0;
    const uint32_t decl = rd32(g + fmt + 0x1Cu);
    if (!decl || rd32(g + fmt + 0x24u) != 24u) return 0;
    *wo = w; *declo = decl; *cachedo = g[w + 0x374u] && rd32(g + w + 0x60u) == decl;
    return 1;
}
static int ne_draw_nat(u8 *g, ne_run *r) {
    uint32_t w, decl; int cached;
    if (r->nv < 3u || !ne_nat_in(g, &w, &decl, &cached)) { NJS.d_guest++; return 0; }
#if !defined(__arm__)
    extern int nj_mut_get(void);
    { const int m_ = nj_mut_get();   /* host mutants: 7 = one triangle short, 8 = the alias two vertices off */
      if (m_ == 7 && r->nv > 3u) { if (!sa2v_d3d9_ptcl_draw_up(decl, !cached, r->nv - 3u, r->vb + r->w0, 24u, r->alias, r->src)) { NJS.d_guest++; return 0; } goto drawn; }
      if (m_ == 8 && r->alias && r->nv > 6u) { if (!sa2v_d3d9_ptcl_draw_up(decl, !cached, r->nv - 2u, r->vb + r->w0, 24u, r->alias + 48, r->src)) { NJS.d_guest++; return 0; } goto drawn; } }
#endif
#if !defined(__arm__)
    if (nj_mut_get() == 11 && r->src) { static unsigned n11; if ((n11++ % 3u) == 0u) { NJS.d_guest++; return 0; } }   /* test hook 11 (not a mutant: must stay identical): every third uncopied run is refused here, so the guest chain draws it from the game's buffer (the copy-after-all path) */
    if (nj_mut_get() == 9 && r->src && r->nv > 6u) { if (!sa2v_d3d9_ptcl_draw_up(decl, !cached, r->nv - 2u, r->vb + r->w0, 24u, r->alias, r->src + 24)) { NJS.d_guest++; return 0; } goto drawn; }   /* mutant 9: the source one vertex off */
#endif
    if (!sa2v_d3d9_ptcl_draw_up(decl, !cached, r->nv - 2u, r->vb + r->w0, 24u, r->alias, r->src)) { NJS.d_guest++; return 0; }
#if !defined(__arm__)
drawn:
#endif
    wr32(g + w + 0x60u, decl); wr32(g + w + 0x64u, 0u);
    wr32(g + 0x01933EFCu, 0u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 0u); wr32(g + 0x01933F08u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
    NJS.d_nat++; if (r->alias) NJS.d_alias++;
    return 1;
}
/* mt_ptcl=2 (verify): the guest chain draws; before and after it, what the native draw would have done is compared with what the chain did */
static void ne_draw_chk(void *state, u8 *g, ne_run *r) {
    uint32_t w = 0, decl = 0; int cached = 0;
    sa2v_d3d9 *d = pb_dev();
    const int in = d && r->nv >= 3u && ne_nat_in(g, &w, &decl, &cached);
    const uint32_t n0 = d ? d->stats.draws_up : 0u;
    const int64_t id = in ? sa2v_d3d9_fe_decl_id(d, decl) : -1;
    gc_call(state, 0x41C070u, NULL, 0, NULL);
    if (!in || id < 0) { NJS.d_guest++; return; }
    const int ok = rd32(g + w + 0x60u) == decl && rd32(g + w + 0x64u) == 0u && d->st.decl == (uint32_t)id && d->stats.draws_up == n0 + 1u &&
                   !(rd32(g + 0x01933EFCu) | rd32(g + 0x01933F00u) | rd32(g + 0x01933F04u) | rd32(g + 0x01933F08u) | rd32(g + 0x01933F10u) | rd32(g + 0x01933F14u));
    if (ok) NJS.v_d_ok++; else NJS.v_d_bad++;
}
#if !defined(__arm__)
int nj_mut_get(void) { return NJ_MUT(); }
#endif
/* the texture chain of one particle: 0 = a pointer outside guest memory, 1 = no texture ([tl+8] == 0), 2 = *Xo valid */
static inline int nj_tex(const u8 *g, uint32_t t1, uint32_t idx, uint32_t *Xo) {
    if (!ne_pok(t1, 4u)) return 0;
    const uint32_t tl0 = rd32(g + t1);
    if (!ne_pok(tl0 + 8u, 4u)) return 0;
    if (rd32(g + tl0 + 8u) == 0u) return 1;
    const uint32_t ea = tl0 + idx * 12u + 8u;
    if (!ne_pok(ea, 4u)) return 0;
    const uint32_t ent = rd32(g + ea);
    if (!ne_pok(ent + 0xCu, 4u)) return 0;
    const uint32_t X = rd32(g + ent + 0xCu);
    if (!ne_pok(X, 4u)) return 0;
    *Xo = X; return 2;
}
/* the job's copy of ne_prep (no statistics of the walk, no guest write, no call): -1 = stop the job, else ne_prep's 0 / 1 / 2 */
static inline int nj_prep(const u8 *g, const float *Mf, float N, uint32_t ebx, uint32_t fl, uint32_t t1, uint32_t P, nj_ent *e, nj_grp *gr) {
    e->P = P; e->w[0] = rd32(g + P); e->w[1] = rd32(g + P + 4u); e->w[2] = rd32(g + P + 8u); e->w[3] = rd32(g + P + 0xCu); e->w[4] = rd32(g + P + 0x10u);
    e->w[5] = rd32(g + P + 0x18u); e->w[6] = rd32(g + P + 0x38u); e->q.col = rd32(g + P + 0x14u); e->tst = 0; e->st = 0; e->next = 0xFFFFu;
    gr->parts++;
    if (NJ.relax > 1 && ((P >> 6) % (uint32_t)NJ.relax) != 0u) return 0;
    const uint32_t idx = ne_ftol(pd_f(e->w[5]));
    if ((int32_t)idx < 0) { gr->neg++; return 0; }
    uint32_t X = 0; const int ts = nj_tex(g, t1, idx, &X);
    e->tst = (uint8_t)(1 + ts);
    if (ts == 0) return -1;
    e->q.idx = idx;
    if (ts == 1) { gr->notex++; return 0; }
    e->q.X = X;
    const float vx0 = pd_f(e->w[2]), vy0 = pd_f(e->w[3]), vz0 = pd_f(e->w[4]);
    float px = Mf[1] * vy0 + Mf[0] * vx0; px = px + Mf[2] * vz0;
    float py = Mf[4] * vx0 + Mf[5] * vy0; py = py + Mf[6] * vz0;
    float pz = Mf[8] * vx0 + Mf[9] * vy0; pz = pz + Mf[10] * vz0;
    const float vx = Mf[3] + px, vy = Mf[7] + py, vz = Mf[11] + pz;
    if (vz > N) { gr->cull++; return 1; }
    const float p38 = pd_f(e->w[6]);
    const float zoff = ((ebx & 0x100u) && !(N == p38)) ? p38 : N;
    const float w = pd_f(e->w[1]) * 0.5f, h = w;
    const uint32_t ang = e->w[0];
    uint32_t *c = e->q.c;
    if ((ang & 0xFFFFu) == 0u) {
        const float xm = vx - w, xp = w + vx, zz = vz + zoff;
        float y0, y1;
        if (fl & 0x40u) { y0 = vy; y1 = (h + h) + vy; } else { y0 = vy - h; y1 = h + vy; }
        c[0] = pd_fb(xm); c[1] = pd_fb(y0); c[2] = pd_fb(zz); c[3] = pd_fb(xm); c[4] = pd_fb(y1); c[5] = pd_fb(zz);
        c[6] = pd_fb(xp); c[7] = pd_fb(y0); c[8] = pd_fb(zz); c[9] = pd_fb(xp); c[10] = pd_fb(y1); c[11] = pd_fb(zz);
        gr->unrot++;
    } else {
        const float sn = pd_trig(g, ang, 0), cn = pd_trig(g, ang, 1), ns = -sn, zz = vz + zoff, nw = -w, nh = -h;
        c[0] = pd_fb(vx + (ns * nh + cn * nw)); c[1] = pd_fb(vy + (sn * nw + cn * nh)); c[2] = pd_fb(zz);
        c[3] = pd_fb(vx + (ns * h + cn * nw));  c[4] = pd_fb(vy + (sn * nw + cn * h));  c[5] = pd_fb(zz);
        c[6] = pd_fb(vx + (ns * nh + cn * w));  c[7] = pd_fb(vy + (sn * w + cn * nh));  c[8] = pd_fb(zz);
        c[9] = pd_fb(vx + (ns * h + cn * w));   c[10] = pd_fb(vy + (sn * w + cn * h));  c[11] = pd_fb(zz);
        gr->rot++;
    }
    return 2;
}
/* mt_ptcl >= 3 (step 2): the vertex bytes of every drawn bucket of group gr as the walk's phase 2 would write them when the bucket starts on an
 * empty run (ne_append / ne_emit: quads stitched into one strip, a new run at the cap and around every solo-depth quad). A bucket whose bytes
 * do not fit keeps blk = 0 (per-quad path on core 0). With an arena (mode 4) every run is written a second time, into the UP ring. */
static void nj_blocks(const nj_grp *gr, uint32_t fl, uint32_t *vbpos, uint32_t *nsegp, uint32_t *arpos, uint32_t *nfull) {
    const uint32_t one = 0x3F800000u, nvb = NJ.nvb, maxv = NJ.maxv;
    const uint32_t u01 = (fl & 0x10u) ? one : nvb, u23 = (fl & 0x10u) ? nvb : one, qa = (fl & 0x20u) ? nvb : one, qb = (fl & 0x20u) ? one : nvb;
    for (uint32_t b = 0; b < gr->nb; b++) {
        nj_bkt *bk = &nj_b[gr->b0 + b];
        bk->blk = 0; bk->s0 = (uint16_t)*nsegp; bk->ns = 0; bk->nv = bk->nq = bk->nsolo = bk->ncap = 0;
        if (!bk->drawn) continue;
        uint32_t pos = *vbpos, seg0 = pos, ns = 0, nv = 0, tot = 0, nq = 0, nsolo = 0, ncap = 0; int full = 0;
#define NJ_CLOSE(solo_) do { nj_seg *sg_ = &nj_s[*nsegp + ns]; sg_->off = seg0; sg_->aoff = 0xFFFFFFFFu; sg_->nv = nv; sg_->solo = (uint8_t)(solo_); ns++; tot += nv; seg0 = pos; nv = 0; } while (0)
        for (uint16_t i = bk->head; i != 0xFFFFu; i = nj_e[i].next) {
            if (nj_e[i].st != 2) continue;
            const ne_q *q = &nj_e[i].q; const uint32_t *c = q->c;
            const float zzf = pd_f(c[2]); const int solo = zzf > -1.13f && zzf < -1.0f;
            if (nv && (solo || nv + 10u > maxv)) { if (!solo) ncap++; NJ_CLOSE(0); }
            if (pos + 144u > NJ_VB || *nsegp + ns + 2u > NJ_MAXSEG) { full = 1; break; }
            u8 *w = nj_vb + pos;
            if (nv) { memcpy(w, w - 24, 24); ne_vtx(w + 24, c[0], c[1], c[2], q->col, u01, qa); w += 48; nv += 2u; pos += 48u; }
            ne_vtx(w, c[0], c[1], c[2], q->col, u01, qa);
            ne_vtx(w + 24, c[3], c[4], c[5], q->col, u01, qb);
            ne_vtx(w + 48, c[6], c[7], c[8], q->col, u23, qa);
            ne_vtx(w + 72, c[9], c[10], c[11], q->col, u23, qb);
            nv += 4u; pos += 96u; nq++;
            if (solo) { nsolo++; NJ_CLOSE(1); }
        }
        if (nv) NJ_CLOSE(0);
#undef NJ_CLOSE
        if (full || !ns) { if (full) (*nfull)++; continue; }
        if (NJ.ar) for (uint32_t k = 0; k < ns; k++) {   /* the same bytes once more, straight into the GPU-visible ring (16-aligned runs) */
            nj_seg *sg = &nj_s[*nsegp + k]; const uint32_t a = (*arpos + 15u) & ~15u, nbytes = 24u * sg->nv;
            if (a + nbytes > NJ.ar_cap) break;
            memcpy(NJ.ar + a, nj_vb + sg->off, nbytes); sg->aoff = a; *arpos = a + nbytes;
        }
        bk->blk = 1; bk->ns = (uint16_t)ns; bk->nv = tot; bk->nq = nq; bk->nsolo = nsolo; bk->ncap = ncap;
        *vbpos = pos; *nsegp += ns;
    }
}
/* the job: phase 1 of every texture-grouped group, in list order */
static void nj_run(void) {
    const u8 *g = NJ.g; const int sort = NJ.sort;
    const uint32_t csr0 = pj_csr(); pj_setcsr(NJ.csr);
    const uint64_t t0 = sa2v_plat_mono_us();
    float Mf[12]; for (int i = 0; i < 12; i++) Mf[i] = pd_f(NJ.mm[i]);
    const float N = pd_f(NJ.Nb);
    uint32_t ng = 0, ne = 0, nbk = 0, loops = 0, vbpos = 0, nseg = 0, arpos = 0, nfull = 0;
    for (uint32_t G = rd32(g + 0x01A5A3B4u); G; G = rd32(g + G + 0x34u)) {
        if (!ne_pok(G, 0x38u) || ++loops > 100000u) break;
        const uint32_t P0 = rd32(g + G + 0x30u);
        if (!P0) continue;
        if (ng >= NJ_MAXG || __atomic_load_n(&NJ.cancel, __ATOMIC_RELAXED)) break;
        nj_grp *gr = &nj_g[ng]; memset(gr, 0, sizeof *gr);
        gr->G = G; gr->f0 = rd32(g + G); gr->f24 = rd32(g + G + 0x24u); gr->t1 = rd32(g + G + 4u); gr->P0 = P0; gr->e0 = ne; gr->b0 = nbk;
        uint32_t ebx = gr->f0;
        if (N >= pd_f(gr->f24)) ebx |= 0x400u;
        const uint32_t mode = ebx & 3u, fl = ebx & 0x70u, t1 = gr->t1;
        const int sortg = (sort >= 2) || (sort == 1 && mode == 1u);
        ng++;
        if (!sortg) continue;            /* Wave 32: flag-0x80 color callback is identity for 0xFFFFFFFF -> offload to Core 2 too */
        uint32_t nq = 0, nb = 0; int ok = 1, stop = 0;
        uint64_t vh0 = UINT64_C(0x9E3779B97F4A7C15), vh1 = UINT64_C(0xBF58476D1CE4E5B9);
        uint8_t ntc = 0u;
        for (uint32_t P = P0; P; P = rd32(g + P + 0x30u)) {
            if (!ne_pok(P, 0x40u) || ++loops > 400000u) { ok = 0; stop = 1; break; }
            if (nq >= NE_MAXQ) { ok = 0; break; }
            if (ne >= NJ_MAXE) { ok = 0; stop = 1; break; }
            nj_ent *e = &nj_e[ne];
            const int st = nj_prep(g, Mf, N, ebx, fl, t1, P, e, gr);
            if (st < 0) { ok = 0; stop = 1; break; }
            const uint32_t ei = ne++;
            nj_P[ei] = P;
            NJ_VH_MIX(vh0, vh1, P, e->w[0], e->w[1], e->w[2], e->w[3], e->w[4], e->q.col, e->w[5], e->w[6]);
            if (e->tst && ntc != 0xFFu) {
                uint8_t u = 0u;
                for (; u < ntc; u++) if (gr->tc_idx[u] == e->q.idx) break;
                if (u == ntc) {
                    if (ntc < 16u) {
                        gr->tc_idx[ntc] = e->q.idx;
                        gr->tc_ts[ntc]  = (uint8_t)(e->tst - 1u);
                        gr->tc_X[ntc]   = (e->tst == 3u) ? e->q.X : 0u;
                        ntc++;
                    } else ntc = 0xFFu;
                }
            }
            if (!st) continue;
            const uint32_t Xk = e->q.X;
            if (sort == 3 && mode != 1u) {
                if (st == 1) continue;
                uint32_t m[8];
                ne_qmask(e->q.c, m, NULL);
                { const float zz = pd_f(e->q.c[2]); if (zz > -1.13f && zz < -1.0f) for (int i = 0; i < 8; i++) m[i] = 0xFFFFFFFFu; }
                int tgt = -1;
                for (int i = (int)nb - 1; i >= 0; i--) {
                    if (nj_b[gr->b0 + (uint32_t)i].X == Xk) { tgt = i; break; }
                    uint32_t hit = 0; for (int k = 0; k < 8; k++) hit |= nj_rmask[i][k] & m[k];
                    if (hit) break;
                }
                if (tgt < 0) {
                    if (nb >= NE_MAXB || gr->b0 + nb >= NJ_MAXBK) { ok = 0; if (nb < NE_MAXB) stop = 1; break; }
                    tgt = (int)nb++; nj_bkt *b = &nj_b[gr->b0 + (uint32_t)tgt]; b->X = Xk; b->idx = e->q.idx; b->head = b->tail = 0xFFFFu; b->drawn = 1; b->blk = 0;
                    for (int k = 0; k < 8; k++) nj_rmask[tgt][k] = 0;
                    gr->s3_runs++;
                } else if ((uint32_t)tgt != nb - 1u) gr->s3_moved++;
                for (int k = 0; k < 8; k++) nj_rmask[tgt][k] |= m[k];
                nj_bkt *b = &nj_b[gr->b0 + (uint32_t)tgt];
                e->st = 2;
                if (b->head == 0xFFFFu) b->head = (uint16_t)ei; else nj_e[b->tail].next = (uint16_t)ei;
                b->tail = (uint16_t)ei;
                nq++;
                continue;
            }
            uint32_t bi; for (bi = 0; bi < nb && nj_b[gr->b0 + bi].X != Xk; bi++) { }
            if (bi >= nb) {
                if (nb >= NE_MAXB || gr->b0 + nb >= NJ_MAXBK) { ok = 0; if (nb < NE_MAXB) stop = 1; break; }
                bi = nb++; nj_bkt *b = &nj_b[gr->b0 + bi]; b->X = Xk; b->idx = e->q.idx; b->head = b->tail = 0xFFFFu; b->drawn = 0; b->blk = 0;
            }
            nj_bkt *b = &nj_b[gr->b0 + bi];
            e->st = (uint8_t)st;
            if (b->head == 0xFFFFu) b->head = (uint16_t)ei; else nj_e[b->tail].next = (uint16_t)ei;
            b->tail = (uint16_t)ei;
            if (st == 2) b->drawn = 1;
            nq++;
        }
        gr->ne = ne - gr->e0; gr->nb = nb; gr->nq = nq; gr->ok = (uint8_t)ok;
        gr->vh0 = vh0; gr->vh1 = vh1; gr->ntex_chk = ntc;
        nbk += nb;
        if (ok && NJ.mode >= 2) nj_blocks(gr, fl, &vbpos, &nseg, &arpos, &nfull);
        if (stop) break;
    }
    NJ.ng = ng; NJ.nent = ne; NJ.nbk = nbk; NJ.vb_used = vbpos; NJ.nseg = nseg; NJ.ar_used = arpos; NJ.blk_full = nfull;
    NJ.us = sa2v_plat_mono_us() - t0;
    pj_setcsr(csr0);
}
static void nj_thread(void *arg) {
    (void)arg;
    if (sa2v_mt_ptcl_core >= 0) sa2v_plat_set_affinity(1u << sa2v_mt_ptcl_core);
    sa2v_plat_set_prio(158);
    for (;;) {
        sa2v_plat_sem_wait(&NJ.sem);
        if (__atomic_load_n(&NJ.quit, __ATOMIC_ACQUIRE)) break;
        uint32_t one = 1u;
        if (!__atomic_compare_exchange_n(&NJ.state, &one, 2u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) continue;
#if !defined(__arm__)
        { static int slow = -1; if (slow < 0) slow = getenv("SA2V_NJ_SLOW") ? atoi(getenv("SA2V_NJ_SLOW")) : 0; static unsigned nslow; if (slow > 0 && (nslow++ % 3u) != 0u) sa2v_plat_sleep_us((uint64_t)slow); }   /* host: late jobs */
#endif
        nj_run();
        if (NJ.gj_open) { NJ.gj.up_np = NJ.ar_used ? 1u : 0u; sa2v_gfx_job_finish(&NJ.gj, 1); }   /* the arena bytes leave this core (dsb) before the plan is published; the ring's C-J6 guard may be waiting for this */
        __atomic_store_n(&NJ.state, 3u, __ATOMIC_RELEASE);
    }
    sa2v_plat_thread_exit();
}
/* main, at the display pass entry: post the job for this pass's walk */
static void nj_post(const u8 *g) {
    if (!NJ.up) {
        if (NJ.up < 0 || sa2v_plat_sem_init(&NJ.sem) || sa2v_plat_thread_create(nj_thread, NULL, 64u << 10, "sa2v_mtptcl")) { NJ.up = -1; NJS.nothread++; return; }
        NJ.up = 1;
    }
    uint32_t st = __atomic_load_n(&NJ.state, __ATOMIC_ACQUIRE);
    if (st == 3u) { NJS.stale++; __atomic_store_n(&NJ.state, 0u, __ATOMIC_RELEASE); st = 0; }   /* a plan no walk took */
    if (st != 0u) { NJS.busy++; return; }
    const uint32_t M = rd32(g + 0x01A557FCu);
    if (!ne_pok(M, 0x60u)) return;
    NJ.g = g; NJ.M = M; for (int i = 0; i < 12; i++) NJ.mm[i] = rd32(g + M + 4u * i);
    NJ.Nb = rd32(g + 0x008AF004u); NJ.sort = sa2v_ne_ptcl_sort; NJ.relax = sa2v_relax_ptcl; NJ.csr = pj_csr_nearest();
    NJ.mode = sa2v_mt_ptcl; NJ.maxv = (uint32_t)(sa2v_ne_ptcl_maxv < 16 ? 16 : sa2v_ne_ptcl_maxv); NJ.nvb = pd_qbits((double)pd_f(NJ.Nb));
    NJ.ar = NULL; NJ.ar_cap = 0; NJ.gj_open = 0;
    if (sa2v_mt_ptcl >= 4 && nj_ar_want) {   /* an arena in the UP ring for this pass's runs (rq_up bit 16; none granted = the runs are drawn from the game's buffer) */
        uint32_t cap = 0; NJS.ar_posts++;
        NJ.ar = sa2v_d3d9_fe_up_arena(&NJ.gj, nj_ar_want, &cap, &NJ.gj_open); NJ.ar_cap = cap;
        if (NJ.ar) NJS.ar_grants++;
    }
    __atomic_store_n(&NJ.cancel, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&NJ.state, 1u, __ATOMIC_RELEASE);
    sa2v_plat_sem_post(&NJ.sem);
    NJS.posts++;
}
/* main, at the walk's entry: is there a finished plan made from this walk's M / N / sort mode? (sets nj_live) */
static void nj_walk_begin(const u8 *g, uint32_t M, int verify) {
    nj_live = 0; nj_gi = 0; nj_blk = 0; nj_ar_live = 0;
    uint32_t st = __atomic_load_n(&NJ.state, __ATOMIC_ACQUIRE);
    if (st == 0u || verify) { if (st == 1u || st == 2u) __atomic_store_n(&NJ.cancel, 1u, __ATOMIC_RELAXED); return; }
    if (st != 3u && sa2v_mt_ptcl == 2) {   /* verify: full coverage, so wait (bounded) */
        NJS.waited++;
        for (int i = 0; i < 20000 && st != 3u; i++) { sa2v_plat_sleep_us(50); st = __atomic_load_n(&NJ.state, __ATOMIC_ACQUIRE); }
    }
    if (st != 3u) { __atomic_store_n(&NJ.cancel, 1u, __ATOMIC_RELAXED); NJS.late++; return; }
    NJS.jobs++; NJS.job_us += NJ.us;
    if (sa2v_mt_ptcl >= 4) { const uint32_t w = NJ.vb_used + (NJ.vb_used >> 1) + 16384u; nj_ar_want = NJ.vb_used ? (w > NJ_ARENA ? NJ_ARENA : w) : 0u; }   /* the next post's arena: this plan's bytes + half */
    int same = NJ.M == M && NJ.Nb == rd32(g + 0x008AF004u) && NJ.sort == sa2v_ne_ptcl_sort && NJ.relax == sa2v_relax_ptcl && NJ.g == g;
    for (int i = 0; same && i < 12; i++) same = NJ.mm[i] == rd32(g + M + 4u * i);
    if (NJ_MUT() == 4) same = 1;
    if (!same) { NJS.inval_m++; __atomic_store_n(&NJ.state, 0u, __ATOMIC_RELEASE); return; }
    nj_live = sa2v_mt_ptcl;
    nj_blk = NJ.mode >= 2 && sa2v_mt_ptcl >= 2 && NJ.maxv == (uint32_t)(sa2v_ne_ptcl_maxv < 16 ? 16 : sa2v_ne_ptcl_maxv);
    NJS.vb_bytes += NJ.vb_used; NJS.blk_full += NJ.blk_full;
    if (NJ.ar && NJ.ar_used) { if (sa2v_mt_ptcl >= 4 && sa2v_d3d9_fe_up_live(&NJ.gj)) { nj_ar_live = 1; NJS.ar_live++; NJS.ar_bytes += NJ.ar_used; } else NJS.ar_stale++; }   /* (the grant's frame and ring epoch: C-J5's rule) */
#if !defined(__arm__)
    if (NJ_MUT() == 5 && NJ.vb_used) nj_vb[4] ^= 1u;                                     /* one bit of the first block */
    if (NJ_MUT() == 6 && NJ.ar && NJ.ar_used) NJ.ar[4] ^= 1u;                              /* one bit of the first arena run */
    if (NJ_MUT() == 1 && NJ.nent) { for (uint32_t i = 0; i < NJ.nent; i++) if (nj_e[i].st == 2) { nj_e[i].q.c[4] ^= 0x100u; break; } }
    if (NJ_MUT() == 3) for (uint32_t i = 0; i < NJ.ng; i++) if (nj_g[i].ok && nj_g[i].nb >= 2u) { nj_bkt t = nj_b[nj_g[i].b0]; nj_b[nj_g[i].b0] = nj_b[nj_g[i].b0 + 1u]; nj_b[nj_g[i].b0 + 1u] = t; break; }
#endif
}
static void nj_walk_end(void) {
    if (nj_live) { nj_live = 0; __atomic_store_n(&NJ.state, 0u, __ATOMIC_RELEASE); }   /* the plan is consumed: the tables may be rewritten */
}
/* is the plan of group gi valid for the live group (G, t1, P0)? 1 = every input the job used is equal now */
static int nj_valid(const u8 *g, uint32_t gi, uint32_t G, uint32_t t1, uint32_t P0) {
    if (gi >= NJ.ng) { NJS.g_short++; return 0; }
    const nj_grp *gr = &nj_g[gi];
    if (!gr->ok) { NJS.g_notok++; return 0; }
    if (gr->G != G || gr->f0 != rd32(g + G) || gr->f24 != rd32(g + G + 0x24u) || gr->t1 != t1 || gr->P0 != P0) { NJS.g_inval++; return 0; }
    uint32_t P = P0;
    const int skipw = NJ_MUT() == 2;
    if (__builtin_expect(!skipw && gr->ntex_chk != 0xFFu, 1)) {
        for (uint8_t u = 0u; u < gr->ntex_chk; u++) {
            uint32_t X = 0u;
            const int ts = nj_tex(g, t1, gr->tc_idx[u], &X);
            if (ts != (int)gr->tc_ts[u] || (ts == 2 && X != gr->tc_X[u])) { NJS.g_inval++; return 0; }
        }
        const uint32_t *pp = &nj_P[gr->e0];
        const uint32_t ne = gr->ne;
        uint64_t h0 = UINT64_C(0x9E3779B97F4A7C15), h1 = UINT64_C(0xBF58476D1CE4E5B9);
        for (uint32_t k = 0u; k < ne; k++) {
            if (k + 16u < ne) __builtin_prefetch(&pp[k + 16u]);
            if (k + 4u < ne) {
                const u8 *p_pf = g + pp[k + 4u];
                __builtin_prefetch(p_pf);
                __builtin_prefetch(p_pf + 32u);
            }
            if (__builtin_expect(P != pp[k], 0)) { NJS.g_inval++; return 0; }
            const u8 *p = g + P;
            const uint32_t w0  = rd32(p),        w1 = rd32(p + 4u),  w2 = rd32(p + 8u),  w3 = rd32(p + 0xCu);
            const uint32_t w4  = rd32(p + 0x10u), col = rd32(p + 0x14u), w5 = rd32(p + 0x18u), w6 = rd32(p + 0x38u);
            NJ_VH_MIX(h0, h1, P, w0, w1, w2, w3, w4, col, w5, w6);
            P = rd32(p + 0x30u);
        }
        if (__builtin_expect(P != 0u || h0 != gr->vh0 || h1 != gr->vh1, 0)) { NJS.g_inval++; return 0; }
        return 1;
    }
    uint32_t tc_idx[16], tc_X[16]; uint8_t tc_ts[16];
    uint32_t tc_valid = 0u;
    uint32_t last_idx = 0xFFFFFFFFu, last_X = 0u; int last_ts = -2;
    for (uint32_t k = gr->e0, end = gr->e0 + gr->ne; k < end; k++) {
        if (k + 4u < end) {
            const u8 *ne_pf = (const u8 *)&nj_e[k + 4u];
            __builtin_prefetch(ne_pf + 32u);
            __builtin_prefetch(ne_pf + 64u);
            const u8 *p_pf = g + nj_e[k + 4u].P;
            __builtin_prefetch(p_pf);
            __builtin_prefetch(p_pf + 32u);
        }
        const nj_ent *e = &nj_e[k];
        if (P != e->P) { NJS.g_inval++; return 0; }          /* (also the list ending early: P == 0 is never a recorded particle) */
        const u8 *p = g + P;
        if (!skipw) {
            /* Wave 26: pure ARM 32-bit XOR-OR avoids 20-cycle Cortex-A9 NEON->ARM vget_lane_u32 stall on every particle */
            if (__builtin_expect(
                ((rd32(p) ^ e->w[0]) | (rd32(p + 4u) ^ e->w[1]) | (rd32(p + 8u) ^ e->w[2]) | (rd32(p + 0xCu) ^ e->w[3])
               | (rd32(p + 0x10u) ^ e->w[4]) | (rd32(p + 0x18u) ^ e->w[5]) | (rd32(p + 0x38u) ^ e->w[6]) | (rd32(p + 0x14u) ^ e->q.col)) != 0u, 0)) {
                NJS.g_inval++; return 0;
            }
        }
        if (e->tst) {
            uint32_t X; int ts;
            if (e->tst == 3u) {
                const uint32_t idx = e->q.idx;
                if (__builtin_expect(idx == last_idx, 1)) { ts = last_ts; X = last_X; }
                else {
                    const uint32_t sl = idx & 15u;
                    if (((tc_valid >> sl) & 1u) && tc_idx[sl] == idx) { ts = (int)tc_ts[sl]; X = tc_X[sl]; }
                    else { X = 0; ts = nj_tex(g, t1, idx, &X); tc_idx[sl] = idx; tc_ts[sl] = (uint8_t)ts; tc_X[sl] = X; tc_valid |= (1u << sl); }
                    last_idx = idx; last_ts = ts; last_X = X;
                }
            } else {
                X = 0; ts = nj_tex(g, t1, ne_ftol(pd_f(e->w[5])), &X);
            }
            if (ts + 1 != (int)e->tst || (ts == 2 && X != e->q.X)) { NJS.g_inval++; return 0; }
        }
        P = rd32(p + 0x30u);
    }
    if (P != 0u) { NJS.g_inval++; return 0; }                 /* the list is longer than the one the job walked */
    return 1;
}
/* main: emit group gi from its validated plan (the walk's phase 2, unchanged: setup per drawn bucket, the bucket's quads, flush) */
static void nj_emit(ne_ctx *x, uint32_t gi) {
    const nj_grp *gr = &nj_g[gi];
    x->parts += gr->parts; x->neg += gr->neg; x->notex += gr->notex; x->cull += gr->cull; x->rot += gr->rot; x->unrot += gr->unrot;
    NE.sorted_groups++; NE.sorted_parts += gr->nq; NE.s3_runs += gr->s3_runs; NE.s3_moved += gr->s3_moved;
    int ptcl_batch_ok = 1;
    for (uint32_t b = 0; b < gr->nb; b++) {
        const nj_bkt *bk = &nj_b[gr->b0 + b];
        if (!bk->drawn) continue;
        /* Wave 10 + Wave 26 fix: coalesce consecutive steady-tail placed particle buckets into ONE R_PTCL_BATCH record.
         * Previously gated on x->run.nv == 0u, which failed whenever b=0/1 left a pending segment at L867 (99.7% miss rate!).
         * Now we flush any pending x->run right before emitting the batch (exact same order as ne_setup() -> ne_flush()). */
        if (ptcl_batch_ok && nj_blk && nj_ar_live && nj_tail == 1 && x->run.nat == 1 && !x->verify && !x->run.overflow &&
            x->pbm >= 3 && pb.open && pb3.nreal >= 2u && !sa2v_fe_cap.on && bk->blk && b + 1u < gr->nb) {
            uint32_t w, decl; int cached;
            if (ne_nat_in(x->g, &w, &decl, &cached)) {
                u8 *g = x->g; const uint32_t rec = x->rec;
                sa2v_gfx_ptcl_item bit[128];
                const uint32_t w0_base = x->run.w0 + (x->run.nv ? 24u * x->run.nv : 0u);
                uint32_t nb_it = 0, b_end = b, w0_cur = w0_base;
                uint32_t tot_nq = 0, tot_ncap = 0, tot_nsolo = 0, tot_b = 0;
                ne_tail last_tl; pb_key last_k; uint32_t last_X = 0, last_idx = 0;
                memset(&last_tl, 0, sizeof last_tl); memset(&last_k, 0, sizeof last_k);
                const pb_key pb_saved = pb.key;
                uint32_t cur_T = rd32(g + w + 0xF8u);
                pb_key k2_base;
                k2_base.arg = x->arg; k2_base.m38 = rd32(g + 0x1AEFC38u); k2_base.rec = rec;
                k2_base.rc = rd32(g + rec + 0xCu); k2_base.r18 = rd32(g + rec + 0x18u);
                k2_base.gen = x->dev->res_gen; k2_base.cre = x->dev->stats.created[SA2V_T_TEXTURE];
                for (uint32_t b2 = b; b2 < gr->nb && nb_it < 128u; b2++) {
                    const nj_bkt *bk2 = &nj_b[gr->b0 + b2];
                    if (!bk2->drawn) { b_end = b2 + 1u; continue; }
                    if (!bk2->blk || nb_it + bk2->ns > 128u || w0_cur + 24u * (bk2->nv + x->run.maxv + 8u) > 0x01400000u) break;
                    const uint32_t r8 = bk2->X + 4u;
                    pb_key k2 = k2_base;
                    k2.r8 = r8;
                    k2.t0 = r8 ? rd32(g + r8) : 0; k2.t18 = r8 ? rd32(g + r8 + 0x18u) : 0; k2.t1c = r8 ? rd32(g + r8 + 0x1Cu) : 0;
                    ne_tail tl2;
                    if (!ne_tail_ok(g, &k2, &tl2)) break;
                    const int64_t tid = sa2v_d3d9_fe_tex_id(x->dev, tl2.T);
                    if (tid < 0) break;
                    int segs_ok = 1;
                    for (uint32_t k = 0; k < bk2->ns; k++) {
                        const nj_seg *sg = &nj_s[bk2->s0 + k];
                        if (sg->solo || sg->nv < 4u || sg->aoff == 0xFFFFFFFFu) { segs_ok = 0; break; }
                    }
                    if (!segs_ok) break;
                    for (uint32_t k = 0; k < bk2->ns; k++) {
                        const nj_seg *sg = &nj_s[bk2->s0 + k];
                        bit[nb_it].tex0 = (uint32_t)tid;
                        bit[nb_it].nv = sg->nv;
                        bit[nb_it].stride = 24u;
                        bit[nb_it].alias = NJ.ar + sg->aoff;
                        nb_it++;
                        w0_cur += 24u * sg->nv;
                    }
                    tot_nq += bk2->nq; tot_ncap += bk2->ncap; tot_nsolo += bk2->nsolo; tot_b++;
                    last_tl = tl2; last_k = k2; last_X = bk2->X; last_idx = bk2->idx;
                    pb.key = k2;
                    if (tl2.T != cur_T) { cur_T = tl2.T; }
                    b_end = b2 + 1u;
                }
                if (nb_it >= 2u) {
                    if (x->run.nv != 0u) {
                        pb.key = pb_saved;
                        ne_flush(x->state, &x->run);
                        pb.key = last_k;
                        cached = (rd32(g + w + 0x60u) == decl && rd32(g + w + 0x64u) == 0u);
                    }
                    if (sa2v_d3d9_ptcl_draw_batch(decl, !cached, bit, nb_it)) {
                        wr32(g + rec + 8u, last_X + 4u); wr32(g + rec + 0x28u, last_idx); wr32(g + rec + 0x14u, rd32(g + last_X));
                        wr32(g + last_tl.w + 0xF8u, last_tl.T); wr32(g + last_tl.rs + 0x63Cu, last_tl.t1c); wr32(g + 0x019341A0u, last_tl.t1c);
                        wr32(g + w + 0x60u, decl); wr32(g + w + 0x64u, 0u);
                        wr32(g + 0x01933F0Cu, w0_cur);
                        wr32(g + 0x01933EFCu, 0u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 0u);
                        wr32(g + 0x01933F08u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
                        x->run.w0 = w0_cur;
                        NE.draws += nb_it; NE.quads += tot_nq; NE.capflush += tot_ncap; NE.solo += tot_nsolo; x->solo += tot_nsolo;
                        NJS.q_plan += tot_nq; NJS.q_blk += tot_nq; NJS.b_blk += tot_b; NJS.d_nat += nb_it; NJS.d_alias += nb_it;
                        if (nj_nocopy) NJ5.b_nocopy += tot_b;
                        NT.n += tot_b; NT.call += tot_b; x->real += tot_b;
                        b = b_end - 1u;
                        continue;
                    }
                    ptcl_batch_ok = 0;   /* backend refused batch: never retry O(N^2) in this group */
                }
                pb.key = pb_saved;
            }
        }
        ne_setup(x, bk->X, bk->idx, NULL);
        ne_run *r = &x->run;
        if (nj_blk && bk->blk && r->nv == 0u && !r->overflow && r->w0 + 24u * (bk->nv + r->maxv + 8u) <= 0x01400000u) {
            /* step 2: the bucket starts on an empty run and cannot reach the buffer's end: its runs are the job's blocks, byte for byte what ne_emit would write */
            for (uint32_t k = 0; k < bk->ns; k++) {
                const nj_seg *sg = &nj_s[bk->s0 + k];
                if (nj_nocopy) { r->src = nj_vb + sg->off; NJ5.bytes_nocopy += 24u * sg->nv; }
                else memcpy(r->g + r->vb + r->w0, nj_vb + sg->off, 24u * sg->nv);
                r->nv = sg->nv; r->alias = (nj_ar_live && sg->aoff != 0xFFFFFFFFu) ? NJ.ar + sg->aoff : NULL;
                if (k + 1u < bk->ns || sg->solo) ne_flush(x->state, r);   /* the last run stays pending, as after ne_emit (a solo quad is flushed at once) */
            }
            NE.quads += bk->nq; NE.capflush += bk->ncap; NE.solo += bk->nsolo; x->solo += bk->nsolo; NJS.q_plan += bk->nq; NJS.q_blk += bk->nq; NJS.b_blk++; if (nj_nocopy) NJ5.b_nocopy++;
            continue;
        }
        if (nj_blk) { if (bk->blk) NJS.b_quad++; else NJS.b_noblk++; }
        for (uint16_t i = bk->head; i != 0xFFFFu; i = nj_e[i].next) if (nj_e[i].st == 2) { ne_emit(x, &nj_e[i].q); NJS.q_plan++; }
    }
    ne_flush(x->state, &x->run);
    NJS.g_taken++;
}
/* mt_ptcl=2: the plan of group gi against the tables the inline phase 1 just built (nq quads, nb buckets; over = it stopped early) */
static void nj_verify(const u8 *g, uint32_t gi, uint32_t G, uint32_t t1, uint32_t P0, uint32_t nq, uint32_t nb, int over) {
    if (!nj_valid(g, gi, G, t1, P0)) return;
    const nj_grp *gr = &nj_g[gi];
    int bad = over || gr->nb != nb || gr->nq != nq;
    for (uint32_t b = 0; b < nb && !bad; b++) {
        const nj_bkt *bk = &nj_b[gr->b0 + b];
        if (bk->X != ne_bX[b] || bk->idx != ne_bidx[b] || bk->drawn != ne_bdrawn[b]) { bad = 1; break; }
        uint16_t i = ne_bhead[b], j = bk->head;
        for (; i != 0xFFFFu && j != 0xFFFFu; i = ne_next[i], j = nj_e[j].next) {
            const ne_q *a = &ne_buf[i], *c = &nj_e[j].q;
            NJS.v_q++;
            if (ne_st[i] != nj_e[j].st || a->X != c->X || a->idx != c->idx || a->col != c->col || (ne_st[i] == 2 && memcmp(a->c, c->c, sizeof a->c))) { bad = 1; break; }
        }
        if (i != 0xFFFFu || j != 0xFFFFu) bad = 1;
    }
    if (bad) NJS.v_g_bad++; else NJS.v_g_ok++;
    nj_v_ok = !bad; nj_v_gi = gi;
}
/* mt_ptcl=2: the job's vertex blocks of group gi against the bytes the inline phase 2 just wrote to the game's buffer [w0, w1). Compared when the
 * group's plan was equal and the inline walk made the same runs (same total length: no run kept across a setup, no buffer end); else counted as skipped. */
static void nj_verify_blk(const u8 *g, uint32_t gi, uint32_t vb, uint32_t w0, uint32_t w1) {
    if (!nj_blk || !nj_v_ok || nj_v_gi != gi) return;
    nj_v_ok = 0;
    const nj_grp *gr = &nj_g[gi]; uint32_t tot = 0;
    for (uint32_t b = 0; b < gr->nb; b++) { const nj_bkt *bk = &nj_b[gr->b0 + b]; if (!bk->drawn) continue; if (!bk->blk) { NJS.v_b_skip++; return; } tot += 24u * bk->nv; }
    if (tot != w1 - w0) { NJS.v_b_skip++; return; }
    uint32_t o = w0; int bad = 0;
    for (uint32_t b = 0; b < gr->nb && !bad; b++) {
        const nj_bkt *bk = &nj_b[gr->b0 + b];
        if (!bk->drawn) continue;
        for (uint32_t k = 0; k < bk->ns; k++) { const nj_seg *sg = &nj_s[bk->s0 + k]; if (memcmp(g + vb + o, nj_vb + sg->off, 24u * sg->nv)) { bad = 1; break; } o += 24u * sg->nv; }
    }
    if (bad) NJS.v_b_bad++; else NJS.v_b_ok++;
}
#if !defined(__arm__)
/* Host read census of the game's UP vertex buffer (native-mt J, docs/NATIVE_MT.md s.13.1; env SA2V_NJ_VBCENSUS=1, any mt_ptcl mode): at the end of every walk
 * the bytes the walk wrote ([vb + w0, vb + w1): every run was drawn by then) are made unreadable: whole pages inside the range get PROT_NONE, the partial
 * pages at both ends are overwritten with FFh at once. The harness fault handler (tools/profile/prof_glue.c on_fault) calls sa2v_vbc_fault: a READ of a
 * protected page is counted (first 8 with pc) and the page is opened unchanged; a WRITE opens the page and fills it with FFh first (so stale bytes behind a
 * partial rewrite cannot be read back unnoticed either). "reads 0" + draw / state hashes equal to a run without the census = nothing reads the walk's bytes
 * back after its draws. */
#include <sys/mman.h>
#include <dlfcn.h>
static struct { int on; uintptr_t lo, hi; uint64_t walks, pages, edge, rd, wr, bytes; void *rpc[8]; uint32_t ra[8]; const u8 *g; } VBC = { -1 };
int sa2v_vbc_fault(uintptr_t a, int is_write, void *pc) {
    if (VBC.on <= 0 || a < VBC.lo || a >= VBC.hi) return 0;
    u8 *p = (u8 *)(a & ~(uintptr_t)4095u);
    mprotect(p, 4096, PROT_READ | PROT_WRITE);
    if (is_write) { VBC.wr++; memset(p, 0xFF, 4096); }
    else { if (VBC.rd < 8u) { VBC.rpc[VBC.rd] = pc; VBC.ra[VBC.rd] = (uint32_t)(a - (uintptr_t)VBC.g); } VBC.rd++; }
    return 1;
}
static void vbc_walk_end(u8 *g, uint32_t vb, uint32_t w0, uint32_t w1) {
    if (VBC.on < 0) VBC.on = getenv("SA2V_NJ_VBCENSUS") != NULL;
    if (!VBC.on || w1 <= w0) return;
    VBC.g = g; VBC.walks++; VBC.bytes += w1 - w0;
    const uintptr_t a = (uintptr_t)(g + vb + w0), b = (uintptr_t)(g + vb + w1), pa = (a + 4095u) & ~(uintptr_t)4095u, pb = b & ~(uintptr_t)4095u;
    if (pa >= pb) { memset((void *)a, 0xFF, b - a); VBC.edge += b - a; return; }
    memset((void *)a, 0xFF, pa - a); memset((void *)pb, 0xFF, b - pb); VBC.edge += (pa - a) + (b - pb);
    if (!VBC.lo || pa < VBC.lo) VBC.lo = pa; if (pb > VBC.hi) VBC.hi = pb;
    mprotect((void *)pa, pb - pa, PROT_NONE); VBC.pages += (pb - pa) >> 12;
}
#endif
/* the whole walk; returns 1 when handled (the return address popped, as a native function), 0 = run the generated walk */
static int neptcl_try(void *state, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    NE.walks++;
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    if ((cw & 0xF00u) != 0) NE_FB(0);
    if (!rd32(g + 0x01D19BA4u)) NE_FB(1);
    const uint32_t M = rd32(g + 0x01A557FCu), lo = rd32(g + 0x0267053Cu), hi = rd32(g + 0x02670588u);
    if (!ne_pok(M, 0x60u) || M < lo || M + 0x30u > hi) NE_FB(2);
    if (ne_event_gate(g)) NE_FB(3);
    const uint32_t vb = rd32(g + 0x01933EF8u), w0 = rd32(g + 0x01933F0Cu);
    if (!vb || w0 > 0x01400000u - 0x00200000u) NE_FB(4);
    const uint32_t rec = rd32(g + 0x02670544u);
    if (!ne_pok(rec, 0x40u)) NE_FB(5);
    if (PD.posted) { sa2v_pdraw_sync(); } pd_for_disp = 0; pd_live = 0;
    const uint64_t t_start = sa2v_plat_mono_us();
    NE.handled++;
    ne_ctx X0, *x = &X0; memset(x, 0, sizeof *x);
    x->state = state; x->g = g; x->rec = rec; x->M = M;
    x->verify = sa2v_ne_ptcl == 2;
    x->dev = sa2v_part_batch ? pb_dev() : NULL;
    x->pbm = x->dev ? sa2v_part_batch : 0;
    for (int i = 0; i < 12; i++) x->Mf[i] = pd_f(rd32(g + M + 4u * i));
    x->Nb = rd32(g + 0x008AF004u); x->nvb = pd_qbits((double)pd_f(x->Nb)); x->N = pd_f(x->Nb); x->one = 0x3F800000u;
    x->run = (ne_run){ g, vb, w0, 0, (uint32_t)(sa2v_ne_ptcl_maxv < 16 ? 16 : sa2v_ne_ptcl_maxv), 0 };
    if (__builtin_expect(sa2v_mt_ptcl != 0, 0)) nj_walk_begin(g, M, x->verify); else nj_live = 0;
    if (__builtin_expect((sa2v_mt_ptcl >= 4 || sa2v_mt_ptcl == 2) && !x->verify, 0) && ne_nat_ok(g)) x->run.nat = sa2v_mt_ptcl >= 4 ? 1 : 2;
    nj_nocopy = sa2v_mt_ptcl >= 5 && x->run.nat == 1 && NJ_MUT() != 10;
    nj_tail = sa2v_mt_ptcl == 6 ? 1 : (sa2v_mt_ptcl == 2 && !x->verify) ? 2 : 0;   /* mt_ptcl=6: the native setup tail (2: checked against the real chain) */   /* mt_ptcl=5: block runs are drawn from the job's block; the game's buffer is not written (dead bytes: docs/NATIVE_MT.md s.13) */   /* mt_ptcl=4: every run of this walk is drawn natively (2: checked against the guest chain) */   /* mt_ptcl: a finished plan for this walk? */
    const uint64_t nj_taken0 = NJS.g_taken;
#if !defined(__arm__)
    {   /* host test hook SA2V_NJ_POKE=1 (every mode, so stock and job runs see the same guest state): one bit of the first listed particle's x flips at every
           walk AFTER the plan was made: a stale plan that validation must refuse */
        static int poke = -1; if (poke < 0) poke = getenv("SA2V_NJ_POKE") != NULL;
        if (poke) for (uint32_t G = rd32(g + 0x01A5A3B4u), n = 0; G && ne_pok(G, 0x38u) && n < 1000u; G = rd32(g + G + 0x34u), n++) {
            const uint32_t P0 = rd32(g + G + 0x30u);
            if (P0 && ne_pok(P0, 0x40u)) { wr32(g + P0 + 8u, rd32(g + P0 + 8u) ^ 0x00010000u); break; }
        }
    }
#endif
    /* ---- the walk's head: 0x420510(0, [19341C4h], [19341C8h], [19341C0h]) unless [1A55808h] ---- */
    pb_break();
    if (rd32(g + 0x01A55808u) == 0) {
        const uint32_t a[4] = { 0u, rd32(g + 0x019341C4u), rd32(g + 0x019341C8u), rd32(g + 0x019341C0u) };
        gc_call(state, 0x420510u, NULL, 4, a);
    }
    g[0x025EFFCCu] = 0;   /* byte [25EFFCCh] = 0 (the walk's first store) */
    uint8_t cur_fog = 2u; /* 2 = unknown/initial so first group with fog enabled syncs 0x42A870 once */
    uint32_t loops = 0;
    for (uint32_t G = rd32(g + 0x01A5A3B4u); G; G = rd32(g + G + 0x34u)) {
        if (!ne_pok(G, 0x38u) || ++loops > 100000u) { NE.badptr++; break; }
        const uint32_t P0 = rd32(g + G + 0x30u);
        if (!P0) continue;
        const uint32_t gi = nj_gi++;   /* mt_ptcl: the job numbers the groups with particles the same way */
        uint32_t ebx = rd32(g + G);
        if (x->N >= ldf(g + G + 0x24u)) ebx |= 0x400u;
        const uint32_t mode = ebx & 3u;
        uint8_t new_fog = 0u;
        if (mode == 1u) { wr32(g + rec + 0xCu, (rd32(g + rec + 0xCu) & 0x3FFFFFFu) | 0x84000000u); g[0x025EFFCCu] = 0; new_fog = 0u; }
        else if (mode == 2u) { wr32(g + rec + 0xCu, (rd32(g + rec + 0xCu) & 0x3FFFFFFu) | 0x94000000u); g[0x025EFFCCu] = 1; new_fog = 1u; }
        else { g[0x025EFFCCu] = 0; new_fog = 0u; }
        ne_flush(state, &x->run);        /* nothing may be pending across a state call */
        if (rd32(g + 0x01A55808u) == 0u && new_fog != cur_fog) {
            pb_break(); gc_call(state, 0x42A870u, NULL, 0, NULL);
            cur_fog = new_fog;
        }
        const uint32_t t1 = rd32(g + G + 4u);
        wr32(g + rec + 0x20u, t1); NE.ngroups++;
        x->ebx = ebx; x->fl = ebx & 0x70u; x->arg = (~(ebx >> 3)) & 1u;
        x->u01 = (x->fl & 0x10u) ? x->one : x->nvb; x->u23 = (x->fl & 0x10u) ? x->nvb : x->one;
        x->qa = (x->fl & 0x20u) ? x->nvb : x->one; x->qb = (x->fl & 0x20u) ? x->one : x->nvb;
        uint32_t P = P0;
        const int sortg = !x->verify && ((sa2v_ne_ptcl_sort >= 2) || (sa2v_ne_ptcl_sort == 1 && mode == 1u));
        int planned = 0;
        if (sortg && nj_live && nj_live != 2 && nj_valid(g, gi, G, t1, P0)) { nj_emit(x, gi); planned = 1; P = 0; }   /* mt_ptcl=1: phase 1 came from the job, every input re-checked */
        if (sortg && !planned) {
            /* ---- grouped by texture (a visual compromise, see the header): collect, bucket by texture record, emit bucket by bucket ---- */
            uint32_t nq = 0, nb = 0, lastb = 0xFFFFu;
            for (; P; P = rd32(g + P + 0x30u)) {
                if (!ne_pok(P, 0x40u) || ++loops > 400000u) { NE.badptr++; goto done; }
                if (nq >= NE_MAXQ) { NE.sort_over++; break; }
                const int st = ne_prep(x, t1, P, &ne_buf[nq], 0);
                if (!st) continue;
                const uint32_t Xk = ne_buf[nq].X;
                if (sa2v_ne_ptcl_sort == 3 && mode != 1u) {
                    if (st == 1) continue;   /* culled: nothing to draw, its setup is skipped */
                    uint32_t m[8]; float bb4[4];
                    ne_qmask(ne_buf[nq].c, m, bb4);
                    { const float zz = pd_f(ne_buf[nq].c[2]); if (zz > -1.13f && zz < -1.0f) for (int i = 0; i < 8; i++) m[i] = 0xFFFFFFFFu; }   /* the solo depths block everything */
                    int tgt = -1;
                    for (int i = (int)nb - 1; i >= 0; i--) {
                        if (ne_bX[i] == Xk) { tgt = i; break; }
                        uint32_t hit = 0; for (int k = 0; k < 8; k++) hit |= ne_rmask[i][k] & m[k];
                        if (hit) break;
                    }
                    if (tgt < 0) {
                        if (nb >= NE_MAXB) { NE.sort_over++; break; }
                        tgt = (int)nb++; ne_bX[tgt] = Xk; ne_bidx[tgt] = ne_buf[nq].idx; ne_bhead[tgt] = 0xFFFFu; ne_btail[tgt] = 0xFFFFu; ne_bdrawn[tgt] = 1;
                        for (int k = 0; k < 8; k++) ne_rmask[tgt][k] = 0;
                        NE.s3_runs++;
                    } else if ((uint32_t)tgt != nb - 1u) NE.s3_moved++;
                    for (int k = 0; k < 8; k++) ne_rmask[tgt][k] |= m[k];
                    ne_st[nq] = 2; ne_next[nq] = 0xFFFFu;
                    if (ne_bhead[tgt] == 0xFFFFu) ne_bhead[tgt] = (uint16_t)nq; else ne_next[ne_btail[tgt]] = (uint16_t)nq;
                    ne_btail[tgt] = (uint16_t)nq;
#if !defined(__arm__)
                    memcpy(ne_bb[nq], bb4, sizeof bb4);
#endif
                    nq++;
                    continue;
                }
                uint32_t b = lastb;
                if (b == 0xFFFFu || ne_bX[b] != Xk) { for (b = 0; b < nb && ne_bX[b] != Xk; b++) { } }
                if (b >= nb) {
                    if (nb >= NE_MAXB) { NE.sort_over++; break; }   /* too many textures: the rest of the group goes the immediate way */
                    b = nb++; ne_bX[b] = Xk; ne_bidx[b] = ne_buf[nq].idx; ne_bhead[b] = 0xFFFFu; ne_btail[b] = 0xFFFFu; ne_bdrawn[b] = 0;
                }
                lastb = b; ne_st[nq] = (uint8_t)st;
                ne_next[nq] = 0xFFFFu;
                if (ne_bhead[b] == 0xFFFFu) ne_bhead[b] = (uint16_t)nq; else ne_next[ne_btail[b]] = (uint16_t)nq;
                ne_btail[b] = (uint16_t)nq;
                if (st == 2) ne_bdrawn[b] = 1;
                nq++;
            }
            if (__builtin_expect(nj_live == 2, 0)) nj_verify(g, gi, G, t1, P0, nq, nb, P != 0);
            const uint32_t vw0 = x->run.w0;
            NE.sorted_groups++; NE.sorted_parts += nq;
            uint32_t epos = 0; (void)epos;
            for (uint32_t b = 0; b < nb; b++) {
                if (!ne_bdrawn[b]) continue;   /* every particle of this texture was culled: its setup is not needed */
                ne_setup(x, ne_bX[b], ne_bidx[b], NULL);
                for (uint16_t i = ne_bhead[b]; i != 0xFFFFu; i = ne_next[i]) if (ne_st[i] == 2) { ne_emit(x, &ne_buf[i]);
#if !defined(__arm__)
                    ne_pos[i] = (uint16_t)epos++;
#endif
                }
            }
#if !defined(__arm__)
            if (sa2v_ne_ptcl_sort == 3 && mode != 1u) {   /* host check: every pair whose order flipped has disjoint screen boxes */
                if (ne_sortcheck < 0) ne_sortcheck = getenv("SA2V_NE_SORTCHECK") != NULL;
                if (ne_sortcheck) for (uint32_t i = 0; i < nq; i++) for (uint32_t j = i + 1; j < nq; j++) if (ne_pos[i] > ne_pos[j]) {
                    NE.s3_pairs++;
                    const float *a = ne_bb[i], *c2 = ne_bb[j];
                    if (!(a[1] < c2[0] || c2[1] < a[0] || a[3] < c2[2] || c2[3] < a[2])) NE.s3_viol++;
                }
            }
#endif
            ne_flush(state, &x->run);
            if (__builtin_expect(nj_live == 2, 0)) nj_verify_blk(g, gi, x->run.vb, vw0, x->run.w0);
            /* P (if not NULL) = the particle that did not fit: continue immediately from there (it was not stored) */
        }
        ne_q q1;
        for (; P; P = rd32(g + P + 0x30u)) {
            if (!ne_pok(P, 0x40u) || ++loops > 400000u) { NE.badptr++; goto done; }
            const int st = ne_prep(x, t1, P, &q1, 1);
            if (!st) continue;
            ne_setup(x, q1.X, q1.idx, NULL);
            if (st == 2) ne_emit(x, &q1);
        }
    }
done:
    ne_flush(state, &x->run);
    /* ---- the walk's tail: record flags, byte [25EFFCCh] = 1, 0x420510([193411Ch], ...) unless [1A55808h] ---- */
    wr32(g + rec + 0xCu, (rd32(g + rec + 0xCu) & 0x3FFFFFFu) | 0x94000000u); g[0x025EFFCCu] = 1;
    if (rd32(g + 0x01A55808u) == 0) {
        const uint32_t a[4] = { rd32(g + 0x0193411Cu), rd32(g + 0x019341C4u), rd32(g + 0x019341C8u), rd32(g + 0x019341C0u) };
        gc_call(state, 0x420510u, NULL, 4, a);
    }
    pb_break();
    if (x->have_m) for (int i = 0; i < 12; i++) wr32(g + M + 0x30u + 4u * i, x->last_m[i]);   /* the scratch slot the game's rotated path leaves (verify mode only) */
    NE.parts += x->parts; NE.thinned += x->thin; NE.neg += x->neg; NE.notex += x->notex; NE.colfn += x->col; NE.real += x->real; NE.skipped += x->skipped;
    NE.culled += x->cull; NE.culled_skip += x->cull_skip; NE.rot += x->rot; NE.unrot += x->unrot;
    { const uint64_t dt = sa2v_plat_mono_us() - t_start; NE.us += dt;
      if (sa2v_mt_ptcl) { if (NJS.g_taken != nj_taken0) { NJS.walks_plan++; NJS.us_plan += dt; } else { NJS.walks_noplan++; NJS.us_noplan += dt; } }
      else { NJS.walks_off++; NJS.us_off += dt; }
      { const unsigned m_ = (unsigned)sa2v_mt_ptcl <= 7u ? (unsigned)sa2v_mt_ptcl : 0u; NJS.walks_m[m_]++; NJS.us_m[m_] += dt; } }   /* (the live A/B's other arm: the same walk with mt_ptcl=0) */
    nj_walk_end();
#if !defined(__arm__)
    vbc_walk_end(g, vb, w0, x->run.w0);
#endif
    gc_return(state, memory, 0u);
    return 1;
}
static void ne_dump(void (*out)(const char *)) {
    if (!sa2v_ne_ptcl && !NE.walks) return;
    char b[1500]; int k = 0;
    const double nw = NE.handled ? (double)NE.handled : 1.0;
    k += snprintf(b + k, sizeof b - k, "NEPTCL mode %d sort %d maxv %d walks %llu handled %llu fallback", sa2v_ne_ptcl, sa2v_ne_ptcl_sort, sa2v_ne_ptcl_maxv, (unsigned long long)NE.walks, (unsigned long long)NE.handled);
    for (int i = 0; i < 8; i++) if (NE.fb[i]) k += snprintf(b + k, sizeof b - k, " %s %llu", ne_fbn[i], (unsigned long long)NE.fb[i]);
    k += snprintf(b + k, sizeof b - k, " | per walk: particles %.1f (thinned %.1f ftol<0 %.1f no-tex %.1f) culled %.1f quads %.1f (rot %.1f unrot %.1f solo %.2f) draws %.1f max run %llu verts | setups real %.1f skipped %.1f colfn %.2f | sorted groups %.2f parts %.1f over %llu | sort3 runs %llu moved %llu flipped-pairs %llu overlapping(viol) %llu | merge peek %llu none %llu with-calls %llu free %llu | spawns intercepted 0 (storage stays the game's) | us/walk %.1f (setup calls %.1f, draw calls %.1f) | overflow %llu badptr %llu verify ok %llu bad %llu maxerr %.3g",
                  (double)NE.parts / nw, (double)NE.thinned / nw, (double)NE.neg / nw, (double)NE.notex / nw, (double)NE.culled / nw, (double)NE.quads / nw,
                  (double)NE.rot / nw, (double)NE.unrot / nw, (double)NE.solo / nw, (double)NE.draws / nw, (unsigned long long)NE.maxrun, (double)NE.real / nw, (double)NE.skipped / nw, (double)NE.colfn / nw,
                  (double)NE.sorted_groups / nw, (double)NE.sorted_parts / nw, (unsigned long long)NE.sort_over, (unsigned long long)NE.s3_runs, (unsigned long long)NE.s3_moved, (unsigned long long)NE.s3_pairs, (unsigned long long)NE.s3_viol, (unsigned long long)NE.m_peek, (unsigned long long)NE.m_none, (unsigned long long)NE.m_calls, (unsigned long long)NE.m_free,
                  (double)NE.us / nw, (double)NE.us_setup / nw, (double)NE.us_draw / nw, (unsigned long long)NE.overflow, (unsigned long long)NE.badptr, (unsigned long long)NE.v_ok, (unsigned long long)NE.v_bad, NE.maxerr);
    out(b);
    if (sa2v_mt_ptcl || NJS.posts) {
        snprintf(b, sizeof b, "MTPTCL mode %d core %d: posts %llu busy %llu stale %llu nothread %llu | walks with plan %llu (%.1f us/walk) without %llu (%.1f us/walk) mt_ptcl=0 walks %llu (%.1f us/walk) late %llu waited %llu M/N changed %llu | groups taken %llu not-planned %llu invalid %llu short %llu quads from plan %llu | job %.1f us (%llu jobs) | verify groups ok %llu BAD %llu quads %llu",
                 sa2v_mt_ptcl, sa2v_mt_ptcl_core, (unsigned long long)NJS.posts, (unsigned long long)NJS.busy, (unsigned long long)NJS.stale, (unsigned long long)NJS.nothread,
                 (unsigned long long)NJS.walks_plan, NJS.walks_plan ? (double)NJS.us_plan / (double)NJS.walks_plan : 0.0, (unsigned long long)NJS.walks_noplan, NJS.walks_noplan ? (double)NJS.us_noplan / (double)NJS.walks_noplan : 0.0, (unsigned long long)NJS.walks_off, NJS.walks_off ? (double)NJS.us_off / (double)NJS.walks_off : 0.0,
                 (unsigned long long)NJS.late, (unsigned long long)NJS.waited, (unsigned long long)NJS.inval_m, (unsigned long long)NJS.g_taken, (unsigned long long)NJS.g_notok, (unsigned long long)NJS.g_inval, (unsigned long long)NJS.g_short,
                 (unsigned long long)NJS.q_plan, NJS.jobs ? (double)NJS.job_us / (double)NJS.jobs : 0.0, (unsigned long long)NJS.jobs, (unsigned long long)NJS.v_g_ok, (unsigned long long)NJS.v_g_bad, (unsigned long long)NJS.v_q);
        out(b);
        snprintf(b, sizeof b, "MTPTCL2 us/walk by mode 0: %.1f (%llu) 1: %.1f (%llu) 2: %.1f (%llu) 3: %.1f (%llu) 4: %.1f (%llu) | blocks: buckets from blocks %llu per-quad %llu no-block %llu quads %llu bytes/plan %.0f table-full %llu | arena posts %llu grants %llu live %llu stale %llu bytes/walk %.0f | draws native %llu (placed %llu) guest %llu | verify blocks ok %llu BAD %llu skipped %llu draws ok %llu BAD %llu",
                 NJS.walks_m[0] ? (double)NJS.us_m[0] / (double)NJS.walks_m[0] : 0.0, (unsigned long long)NJS.walks_m[0], NJS.walks_m[1] ? (double)NJS.us_m[1] / (double)NJS.walks_m[1] : 0.0, (unsigned long long)NJS.walks_m[1],
                 NJS.walks_m[2] ? (double)NJS.us_m[2] / (double)NJS.walks_m[2] : 0.0, (unsigned long long)NJS.walks_m[2], NJS.walks_m[3] ? (double)NJS.us_m[3] / (double)NJS.walks_m[3] : 0.0, (unsigned long long)NJS.walks_m[3],
                 NJS.walks_m[4] ? (double)NJS.us_m[4] / (double)NJS.walks_m[4] : 0.0, (unsigned long long)NJS.walks_m[4],
                 (unsigned long long)NJS.b_blk, (unsigned long long)NJS.b_quad, (unsigned long long)NJS.b_noblk, (unsigned long long)NJS.q_blk, NJS.jobs ? (double)NJS.vb_bytes / (double)NJS.jobs : 0.0, (unsigned long long)NJS.blk_full,
                 (unsigned long long)NJS.ar_posts, (unsigned long long)NJS.ar_grants, (unsigned long long)NJS.ar_live, (unsigned long long)NJS.ar_stale, NJS.ar_live ? (double)NJS.ar_bytes / (double)NJS.ar_live : 0.0,
                 (unsigned long long)NJS.d_nat, (unsigned long long)NJS.d_alias, (unsigned long long)NJS.d_guest, (unsigned long long)NJS.v_b_ok, (unsigned long long)NJS.v_b_bad, (unsigned long long)NJS.v_b_skip, (unsigned long long)NJS.v_d_ok, (unsigned long long)NJS.v_d_bad);
        out(b);
        if (NJS.walks_m[6] || NT.n || NT.v_n) {
            snprintf(b, sizeof b, "MTPTCL4 us/walk mode 6: %.1f (%llu) | native setup tails %llu (SetTexture calls %llu, wrapper cache hits %llu) refused %llu | verify tails ok %llu BAD %llu",
                     NJS.walks_m[6] ? (double)NJS.us_m[6] / (double)NJS.walks_m[6] : 0.0, (unsigned long long)NJS.walks_m[6], (unsigned long long)NT.n, (unsigned long long)NT.call, (unsigned long long)NT.hit, (unsigned long long)NT.fb,
                     (unsigned long long)NT.v_ok, (unsigned long long)NT.v_bad);
            out(b);
        }
        if (NJS.walks_m[5] || NJ5.b_nocopy) {
            snprintf(b, sizeof b, "MTPTCL3 us/walk mode 5: %.1f (%llu) | no-copy buckets %llu bytes/walk %.0f | runs copied to the game's buffer after all %llu",
                     NJS.walks_m[5] ? (double)NJS.us_m[5] / (double)NJS.walks_m[5] : 0.0, (unsigned long long)NJS.walks_m[5], (unsigned long long)NJ5.b_nocopy,
                     NJS.walks_m[5] ? (double)NJ5.bytes_nocopy / (double)NJS.walks_m[5] : 0.0, (unsigned long long)NJ5.d_mat);
            out(b);
        }
    }
#if !defined(__arm__)
    if (VBC.on > 0) {
        char c[900]; int k = snprintf(c, sizeof c, "VBCENSUS walks %llu bytes %llu pages protected %llu edge bytes poisoned %llu | READ faults %llu | write faults (page poisoned first) %llu",
                                      (unsigned long long)VBC.walks, (unsigned long long)VBC.bytes, (unsigned long long)VBC.pages, (unsigned long long)VBC.edge, (unsigned long long)VBC.rd, (unsigned long long)VBC.wr);
        for (unsigned i = 0; i < 8u && i < VBC.rd; i++) { Dl_info di; const char *nm = dladdr(VBC.rpc[i], &di) && di.dli_sname ? di.dli_sname : "?"; k += snprintf(c + k, sizeof c - (size_t)k, " [read guest %08x by %s]", VBC.ra[i], nm); }
        out(c);
    }
#endif
}
