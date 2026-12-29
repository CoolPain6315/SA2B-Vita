/* sa2v_pdrawjob.inc (included by sa2v_partnat.c after sa2v_partjob.inc): pdraw_job, the sprite-particle QUAD BUILDER 0x4911E0 of the
 * draw walk 0x492390 computed ahead on the vertex worker (sa2v_vj_aux_post), consumed by main in the walk's own order (branch pdraw,
 * 2026-11-16; host evidence tools/pdraw/, PERFORMANCE.md "pdraw_job").
 *
 * Why (Vita PC profile evidence/fps-20261115/prof-pt5-am.txt, Aquatic Mine, main thread): the particle draw is ~10 % of core 0; its pure
 * math (nat_4911e0 2.72 %, lfd_rot 2.07 %, lfd_427470 0.92 %, lfd_426cc0 part of 1.00 %, trig) is ~6 % (~2.9 ms a frame). Everything
 * else in the walk is guest calls with front-end side effects (setup 0x491160, the draw 0x41C070) and stays on main, in order.
 *
 * What the quad builder does (VERIFIED by disassembly of 0x4911E0 and the generated body; E = its entry ESP, args [E+4] = z offset
 * (the walk's size), [E+8] = [E+0Ch] = half width / height, [E+10h] = angle, [E+14h] = colour, byte [E+18h] = flags):
 *   (vx, vy, vz) = njCalcPoint(M = [1A557FCh], [ECX]); N = [8AF004h]; fcom vz : N -> C0 / C3 / unordered (FNSTSW AX);
 *   vz > N: return (EAX = (M & FFFF0000h) | AX, EDX = E-5Ch, ESP = E+4), nothing drawn;
 *   angle & FFFFh == 0: the corners (vx -/+ w, y0 / y1, (vz + zoff)) in view space (flag 40h: y0 = vy, y1 = 2h + vy);
 *   else: matrix push (M -> M+30h, [1A557FCh] = M+30h, only if M+30h <= [2670588h]), memset + identity, njTranslate(vx, vy, vz),
 *         njRotateZ(angle), the corners (-/+w, -/+h, zoff) through it, pop ([1A557FCh] = M if M >= [267053Ch]);
 *   then the 4 vertices (pos, colour, u, v; stride 18h) at [1933EF8h] + [1933F0Ch], [1933F08h] = old [1933F0Ch], [1933EFCh] = 98h,
 *   [1933F00h] = 0, [1933F04h] = 4, [1933F10h] = [1933F14h] = 0, [1933F0Ch] += 60h, EAX = vb + old + 58h, ECX = EDX = vb, ESP = E,
 *   tail jump to 0x41C070 (the DrawPrimitiveUP). SW: the FNSTSW's C0 / C2 / C3 (and the x87 flag bytes it writes), the rotated path
 *   then clears C0 / C2 / C3 (the x86c leaves' epilogue, LEAF_427470 / LEAF_427680), TOP as at entry.
 *   Not reproduced (dead): the frame below E (the saved registers, the njCalcPoint / corner / u-v cells, the leaves' and memset's
 *   frames: below ESP after the return or the tail jump, overwritten before any read, as part_batch's skip and part_job), the integer
 *   flags, the CALL protocol's preemption checks inside the memset.
 *
 * The job (worker): walks the group / particle lists as 0x492390 does (group flags: [G] | 400h when N >= [G+24h]; a particle is drawn
 * when _ftol([P+18h]) >= 0 and the texlist [[[G+4]]+8] != 0) and, for each predicted call, records the inputs it used (ECX = P+8, the
 * vector bytes, the four argument dwords, the flags byte & 70h) and the results (the C bits, the path, the 12 corner floats, the
 * rotated path's final matrix) in pd_e[], published in order (PD.done, release). It reads guest memory only (M and N once at its
 * start, snapshotted), writes none, makes no guest call. Arithmetic: the generated body's (PC24: every x87 result through r24, the
 * stores through stf; njCalcPoint as lfd_426cc0's single precision; njTranslate / njRotateZ as lfd_427470 / lfd_rot; njSin / njCos as
 * sa2v_native_trig.h without the frame writes), FP environment = main's with round-to-nearest (as part_job).
 * Main (sub_4911e0, called from the native walk at 0x49252C, return 0x492531): call k of the walk takes entry k when it is published
 * (if the worker is running and not there yet, main waits for it; if the job has not started, main builds the quad inline) and EVERY
 * input matches: ECX, the vector, the args, the flags bits, M == the snapshot's pointer and its 12 dwords == the snapshot, N == the
 * snapshot, PC24 + round-to-nearest, and (rotated) M+30h <= [2670588h] and M >= [267053Ch], and no output overlaps an input or the
 * frame (as quad_fast's QOV). Then main writes exactly the results listed above (vertices with the live colour and the u / v from the
 * flags and N, the descriptor, the write pointer, the rotated matrix), the registers / SW / x87 flag bytes, and tail-calls sub_41c070.
 * Anything else: the inline builder (nat_4911e0), unchanged. So a stale or wrong prediction can only cost time, never change state.
 *
 * Keys: run.cfg pdraw_job= (host env SA2V_PDRAW_JOB) 0 off (default), 1 the job, 2 verify (every taken entry: the job's result is
 * applied with the tail captured (no draw), state + windows recorded, restored; the inline builder runs with its tail captured and
 * forwarded (the real draw); compared: EAX..ESP, SW, CW, the x87 flag bytes, the stack window from ESP up, the quad, the descriptor,
 * the matrix stack window, [1A557FCh]). Live A/B "pdraw_job" 0/1 (between walks). PDRAWJOB line at stop.
 * Host mutants SA2V_PD_MUT: 1 one vertex bit, 2 one bit of the rotated matrix, 3 the C bits of the compare, 4 the worker's angle low bit.
 * Memory: pd_e[PD_CAP] = PD_CAP x 136 bytes (1024: 139 KB static) + PD (~100 bytes). */
int sa2v_pdraw_job = 1;   /* default on 2026-11-16 (Vita AM pd_early=0: +8.0 %, verify 1.65 M ok 0 bad) */ /* run.cfg pdraw_job= (main.c) / host env SA2V_PDRAW_JOB */
#define PD_CAP 1024u
typedef struct {
    uint32_t vec, v[3], a4, a8, ac, ang;   /* inputs: ECX, [ECX..+0Ch), [E+4h], [E+8h], [E+0Ch], [E+10h] */
    uint8_t fl, kind, pad[2];               /* fl = flags byte & 70h; kind 0 early-out, 1 unrotated, 2 rotated */
    uint32_t fcc;                           /* C bits of fcom vz : N (0100h less, 4000h equal, 4500h unordered, 0 greater) */
    uint32_t c[12];                         /* corner floats c0..c3 (x, y, z) as stored */
    uint32_t m[12];                         /* rotated: the matrix left at M+30h */
} pd_ent;
_Static_assert(sizeof(pd_ent) == 136, "pd_ent");
static pd_ent pd_e[PD_CAP];
static int pd_live;   /* this walk consumes (a job was posted for it) */
static struct {
    u8 *g; uint32_t M, mm[12], N, csr; uint32_t ticket; int posted;
    volatile uint32_t done, started, finished, cancel;
    uint32_t k, n_pred, stop;               /* k: main's next call index; n_pred: entries the worker made */
    uint64_t t_post, t_start, t_end;
} PD;
static struct { uint32_t walks, posts, early_posts, busy, inel, calls, taken, early, late_inline, waited, mis[12], over_cap, v_ok, v_bad, v_fields, nrot, nunrot;
                uint64_t wait_ns, job_us, lat_us, walk_us; } PDS;
static const char *const pd_misn[12] = { "ecx", "vec", "args", "flags", "mptr", "mat", "n", "fpu", "bounds", "overlap", "site", "pred" };
#if !defined(__arm__)
static int pd_mut;
int pd_mut_set(int v) { pd_mut = v; return v; }
#else
#define pd_mut 0
#endif
static inline int pd_ok(uint32_t a, uint32_t n) { return a >= 0x10000u && a + n > a && a + n <= 0x0A000000u; }
static inline uint32_t pd_qbits(double v) { float f = (float)v; uint32_t u; memcpy(&u, &f, 4); if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u; return u; }   /* stf */
static inline float pd_f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
/* njSin / njCos values (sa2v_native_trig.h's arithmetic, no frame writes, no registers) */
static float pd_trig(const u8 *g, uint32_t ang, int cosine) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b = 0;
    if (!cosine) {
        switch (q) {
        case 0x000: a = ldf(g + 0x008ACF88u + 4 * idx); b = ldf(g + 0x008ACF8Cu + 4 * idx); break;
        case 0x400: a = ldf(g + 0x008AEF88u - 4 * idx); b = ldf(g + 0x008AEF88u - (4 * idx + 4)); break;
        case 0x800: a = -ldf(g + 0x008AAF88u + 4 * idx); b = -ldf(g + 0x008AAF8Cu + 4 * idx); break;
        default: a = -ldf(g + 0x008B0F88u - 4 * idx); b = -ldf(g + 0x008B0F88u - (4 * idx + 4)); break;
        }
    } else {
        switch (q) {
        case 0x000: a = ldf(g + 0x008ADF88u - 4 * idx); b = ldf(g + 0x008ADF88u - (4 * idx + 4)); break;
        case 0x400: a = -ldf(g + 0x008ABF88u + 4 * idx); b = -ldf(g + 0x008ABF8Cu + 4 * idx); break;
        case 0x800: a = -ldf(g + 0x008AFF88u - 4 * idx); b = -ldf(g + 0x008AFF88u - (4 * idx + 4)); break;
        default: a = ldf(g + 0x008A9F88u + 4 * idx); b = ldf(g + 0x008A9F8Cu + 4 * idx); break;
        }
    }
    if (fr == 0) return trig_quiet(a);
    return trig_quiet(trig_lerp(a, b - a, fr, 1));
}
/* njCalcPoint (lfd_426cc0's PC24 path, point): m 12 floats, v 3 floats -> o */
static inline void pd_calc(const float *m, float v0, float v1, float v2, float *o) {
    float x = m[1] * v1 + m[0] * v0; x = x + m[2] * v2;
    float y = m[4] * v0 + m[5] * v1; y = y + m[6] * v2;
    float z = m[8] * v0 + m[9] * v1; z = z + m[10] * v2;
    o[0] = m[3] + x; o[1] = m[7] + y; o[2] = m[11] + z;
}
static inline uint32_t pd_fb(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
/* the quad of one call (the worker) */
static void pd_quad(const u8 *g, pd_ent *e, const float *M, uint32_t Nb) {
    const float N = pd_f(Nb), zoff = pd_f(e->a4), w = pd_f(e->a8), h = pd_f(e->ac);
    float p[3]; pd_calc(M, pd_f(e->v[0]), pd_f(e->v[1]), pd_f(e->v[2]), p);
    const float vx = p[0], vy = p[1], vz = p[2];   /* stored to the frame as floats (njCalcPoint's own stores: no quieting) */
    e->fcc = cmpcc((double)vz, (double)N);
    if (e->fcc == 0u) { e->kind = 0; return; }      /* vz > N: the early-out */
    if ((e->ang & 0xFFFFu) == 0u) {                  /* 491376: the unrotated quad */
        e->kind = 1;
        const uint32_t xm = pd_qbits(r24((double)vx - (double)w)), xp = pd_qbits(r24((double)w + (double)vx));
        const uint32_t zz = pd_qbits(r24((double)vz + (double)zoff));
        uint32_t y0, y1;
        if (e->fl & 0x40u) { y0 = pd_qbits((double)vy); y1 = pd_qbits(r24(r24((double)h + (double)h) + (double)vy)); }
        else { y0 = pd_qbits(r24((double)vy - (double)h)); y1 = pd_qbits(r24((double)h + (double)vy)); }
        const uint32_t c[12] = { xm, y0, zz, xm, y1, zz, xp, y0, zz, xp, y1, zz };
        memcpy(e->c, c, sizeof c);
        return;
    }
    e->kind = 2;                                      /* 491279: the rotated quad */
    double m[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };   /* memset + fld1 x 3: the identity */
    {   /* njTranslate(vx, vy, vz): lfd_427470 (PC24), stores through lfd_st */
        const double x = vx, y = vy, z = vz;
        m[3] = pd_f(pd_qbits(r24(r24(r24(m[2] * z) + r24(r24(m[0] * x) + r24(m[1] * y))) + m[3])));
        m[7] = pd_f(pd_qbits(r24(r24(r24(r24(m[4] * x) + r24(m[5] * y)) + r24(m[6] * z)) + m[7])));
        m[11] = pd_f(pd_qbits(r24(r24(r24(m[10] * z) + r24(r24(y * m[9]) + r24(x * m[8]))) + m[11])));
    }
    {   /* njRotateZ(angle): lfd_rot kind 2 (the angle is nonzero here) */
        const uint32_t ang = e->ang ^ (pd_mut == 4 ? 1u : 0u);
        const double sn = pd_trig(g, ang, 0), cn = pd_trig(g, ang, 1);
        const double ns = pd_f(pd_qbits(-sn));
        double C[12]; memcpy(C, m, sizeof C);
        m[0] = pd_f(pd_qbits(r24(r24(C[1] * sn) + r24(C[0] * cn))));
        m[1] = pd_f(pd_qbits(r24(r24(C[1] * cn) + r24(C[0] * ns))));
        m[4] = pd_f(pd_qbits(r24(r24(C[4] * cn) + r24(C[5] * sn))));
        m[5] = pd_f(pd_qbits(r24(r24(C[4] * ns) + r24(C[5] * cn))));
        m[8] = pd_f(pd_qbits(r24(r24(sn * C[9]) + r24(C[8] * cn))));
        m[9] = pd_f(pd_qbits(r24(r24(ns * C[8]) + r24(C[9] * cn))));
    }
    float mf[12]; for (int i = 0; i < 12; i++) { mf[i] = (float)m[i]; e->m[i] = pd_fb(mf[i]); }
    /* the corners (-w, -h, z) (-w, h, z) (w, -h, z) (w, h, z): fchs + stf, then njCalcPoint in place (its stores: no quieting) */
    const float nw = pd_f(pd_qbits(-(double)w)), nh = pd_f(pd_qbits(-(double)h)), pw = pd_f(pd_qbits((double)w)), ph = pd_f(pd_qbits((double)h)), pz = pd_f(pd_qbits((double)zoff));
    const float cs[4][2] = { { nw, nh }, { nw, ph }, { pw, nh }, { pw, ph } };
    for (int i = 0; i < 4; i++) { float o[3]; pd_calc(mf, cs[i][0], cs[i][1], pz, o); e->c[3 * i] = pd_fb(o[0]); e->c[3 * i + 1] = pd_fb(o[1]); e->c[3 * i + 2] = pd_fb(o[2]); }
}
/* the worker: the walk's call sequence */
static void pd_run(void *arg) {
    (void)arg;
    PD.t_start = sa2v_plat_mono_us(); __atomic_store_n(&PD.started, 1u, __ATOMIC_RELEASE);
    const uint32_t csr0 = pj_csr(); pj_setcsr(PD.csr);
    const u8 *g = PD.g; uint32_t n = 0, stop = 0, loops = 0;
    float M[12]; for (int i = 0; i < 12; i++) { PD.mm[i] = rd32(g + PD.M + 4u * i); M[i] = pd_f(PD.mm[i]); }
    const uint32_t Nb = rd32(g + 0x008AF004u); PD.N = Nb;
    const float N = pd_f(Nb); const double K = ldd(g + 0x00904E98u);
    for (uint32_t G = rd32(g + 0x1A5A3B4u); G && !stop; G = rd32(g + G + 0x34u)) {
        if (!pd_ok(G, 0x38u) || ++loops > 100000u) { stop = 1; break; }
        uint32_t ebx = rd32(g + G);
        if (N >= ldf(g + G + 0x24u)) ebx |= 0x400u;
        const uint32_t t1 = rd32(g + G + 4u);
        for (uint32_t P = rd32(g + G + 0x30u); P; P = rd32(g + P + 0x30u)) {
            if (__atomic_load_n(&PD.cancel, __ATOMIC_RELAXED) || n >= PD_CAP || !pd_ok(P, 0x40u) || ++loops > 100000u) { stop = 1; break; }
            const double fi = (double)ldf(g + P + 0x18u);
            const int32_t idx = (fi > -2147483649.0 && fi < 2147483648.0) ? (int32_t)fi : (int32_t)0x80000000u;   /* _ftol (SSE2 path) */
            if (idx < 0) continue;
            if (sa2v_relax_ptcl_pick(P)) continue;   /* relax_ptcl: the walk skips this particle too, so call k keeps matching entry k */
            if (!pd_ok(t1, 4u)) { stop = 1; break; }
            const uint32_t t2 = rd32(g + t1);
            if (!pd_ok(t2 + 8u, 4u)) { stop = 1; break; }
            if (rd32(g + t2 + 8u) == 0u) continue;
            pd_ent *e = &pd_e[n];
            const float p38 = ldf(g + P + 0x38u);
            e->a4 = pd_qbits((double)(((ebx & 0x100u) && !(N == p38)) ? p38 : N));
            e->a8 = e->ac = pd_qbits(r24((double)ldf(g + P + 4u) * K));
            e->ang = rd32(g + P); e->fl = (uint8_t)(ebx & 0x70u);
            e->vec = P + 8u; e->v[0] = rd32(g + P + 8u); e->v[1] = rd32(g + P + 0xCu); e->v[2] = rd32(g + P + 0x10u);
            pd_quad(g, e, M, Nb);
            n++;
            __atomic_store_n(&PD.done, n, __ATOMIC_RELEASE);
        }
    }
    PD.n_pred = n; PD.stop = stop;
    pj_setcsr(csr0);
    PD.t_end = sa2v_plat_mono_us();
    __atomic_store_n(&PD.finished, 1u, __ATOMIC_RELEASE);
}
/* x86c's FNSTSW on the state (the flag bytes, swbase); returns AX with TOP - d */
static inline uint32_t pd_fnstsw(u8 *s, uint32_t *swbase, unsigned fcc, unsigned top0, unsigned d) {
    u8 *f_ = s + N_SWF;
    f_[1] = (u8)((fcc >> 8) & 1u); f_[5] = (u8)((fcc >> 10) & 1u); f_[7] = (u8)((fcc >> 14) & 1u);
    const uint32_t i_ = (*swbase & 0x80C0u) | fcc | (f_[3] & 1u) << 9 | (f_[9] & 1u) << 5 | (f_[11] & 1u) << 4 | (f_[13] & 1u) << 3 | (f_[15] & 1u) << 2 | (f_[17] & 1u) << 1 | (f_[19] & 1u);
    *swbase = i_;
    return i_ | (((top0 - d) & 7u) << 11);
}
#define PD_OV(a, al, b, bl) ((uint32_t)((a) - (b)) < (uint32_t)(bl) || (uint32_t)((b) - (a)) < (uint32_t)(al))
/* main: entry k against the live inputs; returns -1 = take, else the mismatch index */
static int pd_check(const u8 *s, const u8 *g, const pd_ent *e) {
    const uint32_t E = rd32(s + N_ESP), ecx = rd32(s + N_ECX);
    if (rd32(g + E) != 0x492531u) return 10;
    if (ecx != e->vec) return 0;
    if (rd32(g + ecx) != e->v[0] || rd32(g + ecx + 4u) != e->v[1] || rd32(g + ecx + 8u) != e->v[2]) return 1;
    if (rd32(g + E + 4u) != e->a4 || rd32(g + E + 8u) != e->a8 || rd32(g + E + 0xCu) != e->ac || rd32(g + E + 0x10u) != e->ang) return 2;
    if ((g[E + 0x18u] & 0x70u) != e->fl) return 3;
    const uint32_t M = rd32(g + 0x01A557FCu);
    if (M != PD.M) return 4;
    for (int i = 0; i < 12; i++) if (rd32(g + M + 4u * i) != PD.mm[i]) return 5;
    if (rd32(g + 0x008AF004u) != PD.N) return 6;
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    if ((cw & 0x300u) != 0 || (cw & 0xC00u) != 0) return 7;
    if (e->kind == 2 && (M + 0x30u > rd32(g + 0x02670588u) || M < rd32(g + 0x0267053Cu))) return 8;
    if (e->kind) {
        const uint32_t O = rd32(g + 0x01933EF8u) + rd32(g + 0x01933F0Cu), F = E - 0x200u;
        if (PD_OV(O, 0x60, F, 0x220) || PD_OV(O, 0x60, 0x01933EF8u, 0x20) || PD_OV(O, 0x60, ecx, 12) || PD_OV(O, 0x60, M, 0x60) ||
            PD_OV(M, 0x60, F, 0x220) || PD_OV(M, 0x60, 0x01933EF8u, 0x20) || PD_OV(M, 0x60, ecx, 12) || PD_OV(M, 0x60, 0x01A557FCu, 4) || PD_OV(O, 0x60, 0x01A557FCu, 4)) return 9;
    }
    return -1;
}
/* main: the builder's results from entry e (all checks passed); the draw is the caller's (sub_41c070) unless early-out */
static int pd_apply(u8 *s, u8 *g, const pd_ent *e) {
    const uint32_t E = rd32(s + N_ESP), M = PD.M;
    uint16_t sw0; memcpy(&sw0, s + N_SW, 2);
    const unsigned top0 = ((unsigned)sw0 >> 11) & 7u;
    uint32_t swbase = sw0 & ~0x3800u;
    const uint32_t fcc = e->fcc ^ (pd_mut == 3 ? 0x0100u : 0u);
    const uint32_t ax = pd_fnstsw(s, &swbase, fcc, top0, 2u);
    if (e->kind == 0) {
        wr32(s + N_EAX, (M & 0xFFFF0000u) | (ax & 0xFFFFu)); wr32(s + N_EDX, E - 0x5Cu); wr32(s + N_ESP, E + 4u);
        const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2);
        return 0;
    }
    if (e->kind == 2) {
        swbase &= ~0x4500u;
        for (int i = 0; i < 12; i++) wr32(g + M + 0x30u + 4u * i, e->m[i] ^ (pd_mut == 2 && i == 3 ? 1u : 0u));
    }
    const uint32_t vb = rd32(g + 0x01933EF8u), W0 = rd32(g + 0x01933F0Cu), col = rd32(g + E + 0x14u), fl = g[E + 0x18u];
    const uint32_t Nq = pd_qbits((double)pd_f(PD.N)), one = 0x3F800000u;
    const uint32_t u01 = (fl & 0x10u) ? one : Nq, u23 = (fl & 0x10u) ? Nq : one, qa = (fl & 0x20u) ? Nq : one, qb = (fl & 0x20u) ? one : Nq;
    wr32(g + 0x01933F08u, W0); wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 4u);
    wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
    u8 *q = g + vb + W0;
    const uint32_t uu[4] = { u01, u01, u23, u23 }, vv[4] = { qa, qb, qa, qb };
    for (int i = 0; i < 4; i++) {
        wr32(q + 0x18 * i, e->c[3 * i] ^ (pd_mut == 1 && i == 2 ? 1u : 0u)); wr32(q + 0x18 * i + 4, e->c[3 * i + 1]); wr32(q + 0x18 * i + 8, e->c[3 * i + 2]);
        wr32(q + 0x18 * i + 0xC, col); wr32(q + 0x18 * i + 0x10, uu[i]); wr32(q + 0x18 * i + 0x14, vv[i]);
    }
    wr32(g + 0x01933F0Cu, W0 + 0x60u);
    wr32(s + N_EAX, vb + W0 + 0x58u); wr32(s + N_ECX, vb); wr32(s + N_EDX, vb); wr32(s + N_ESP, E);
    const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2);
    return 1;
}
static uint64_t pd_ns(void) { return sa2v_plat_mono_us() * 1000u; }
/* verify (pdraw_job=2): the job's result vs the inline builder (both with the tail captured; the inline one forwarded) */
static int pd_cmp(const pn_rec *a, const pn_rec *b, const u8 *swf_a, const u8 *swf_b) {
    int bad = 0;
    for (unsigned i = 0; i < 8; i++) if (a->r[i] != b->r[i]) bad |= 1;
    if (a->sw != b->sw || a->cw != b->cw || a->early != b->early) bad |= 2;
    if (a->mptr != b->mptr) bad |= 4;
    if (memcmp(swf_a, swf_b, 20)) bad |= 8;
    if (memcmp(a->stk + PN_STK_LO, b->stk + PN_STK_LO, 8)) bad |= 16;   /* [ESP, ESP+8) (the return address, the first argument) */
    if (!a->nowin && !b->nowin) { if (memcmp(a->vtx, b->vtx, 0x60)) bad |= 32; if (memcmp(a->glb, b->glb, PN_GLB_N)) bad |= 64; if (memcmp(a->mtx, b->mtx, PN_MTX_N)) bad |= 128; }
    return bad;
}
static void pd_verify(u8 *s, uint32_t pc, u8 *g, const pd_ent *e) {
    static u8 s0[PN_SBYTES], swf_j[20], swf_i[20]; static pn_rec w0, rj, ri;
    pn_cap.va = 0x41C070u; pn_cap.esp0 = rd32(s + N_ESP); pn_cap.vb = rd32(g + 0x1933EF8u); pn_cap.f0c0 = rd32(g + 0x1933F0Cu); pn_cap.m0 = rd32(g + 0x1A557FCu);
    memcpy(s0, s, PN_SBYTES); pn_record(&w0, s, g);
    pn_cap.mode = 1; pn_cap.hit = 0;
    if (pd_apply(s, g, e)) sub_41c070(s, 0x41C070u, g);
    if (pn_cap.hit) rj = pn_cap.rec; else { pn_record(&rj, s, g); rj.early = 1; }
    memcpy(swf_j, s + N_SWF, 20);
    memcpy(s, s0, PN_SBYTES); pn_win_copy(w0.stk, w0.vtx, w0.glb, w0.mtx, g, 1); wr32(g + 0x1A557FCu, w0.mptr);
    pn_cap.mode = 2; pn_cap.hit = 0;
    nat_4911e0(s, pc, g);
    if (pn_cap.hit) ri = pn_cap.rec; else { pn_record(&ri, s, g); ri.early = 1; }
    memcpy(swf_i, s + N_SWF, 20);
    pn_cap.mode = 0;
    const int bad = pd_cmp(&rj, &ri, swf_j, swf_i);
    if (bad) { PDS.v_bad++; PDS.v_fields |= (uint32_t)bad; } else PDS.v_ok++;
}
/* sub_4911e0 (particle_nat on): 1 = handled */
static int pd_quad_main(u8 *s, uint32_t pc, u8 *g) {
    if (!pd_live) return 0;
    if (rd32(g + rd32(s + N_ESP)) != 0x492531u) return 0;   /* not the draw walk's call site */
    PDS.calls++;
    const uint32_t k = PD.k++;
    uint32_t d = __atomic_load_n(&PD.done, __ATOMIC_ACQUIRE);
    if (k >= d) {
        if (!__atomic_load_n(&PD.started, __ATOMIC_ACQUIRE) || __atomic_load_n(&PD.finished, __ATOMIC_ACQUIRE)) { PDS.late_inline++; return 0; }
        const uint64_t t0 = pd_ns(); PDS.waited++;
        while (k >= (d = __atomic_load_n(&PD.done, __ATOMIC_ACQUIRE)) && !__atomic_load_n(&PD.finished, __ATOMIC_ACQUIRE)) { }
        PDS.wait_ns += pd_ns() - t0;
        if (k >= __atomic_load_n(&PD.done, __ATOMIC_ACQUIRE)) { PDS.mis[11]++; return 0; }
    }
    const pd_ent *e = &pd_e[k];
    const int why = pd_check(s, g, e);
    if (why >= 0) { PDS.mis[why]++; return 0; }
    PDS.taken++; if (e->kind == 0) PDS.early++; else if (e->kind == 2) PDS.nrot++; else PDS.nunrot++;
    if (sa2v_pdraw_job == 2) { pd_verify(s, pc, g, e); return 1; }
    if (pd_apply(s, g, e)) sub_41c070(s, 0x41C070u, g);
    return 1;
}
static uint64_t pd_t_walk;
/* host research: the display pass entry (tools/pdraw/census.c): when it comes, and whether the walk later sees the same M */
static uint64_t pd_t_disp; static uint32_t pd_disp_M, pd_disp_mm[12]; static struct { uint32_t n, same_ptr, same_mat; uint64_t us; } PDD;
static void pd_job_stats(void) {
    PD.posted = 0; PDS.job_us += PD.t_end - PD.t_start; PDS.lat_us += PD.t_start - PD.t_post;
    if (PD.n_pred >= PD_CAP) PDS.over_cap++;
}
/* post a job for the next walk (M = the matrix-stack top now: the walk's, VERIFIED host: identical at the display entry on every walk) */
static int pd_post(const u8 *s, u8 *g) {
    if (PD.posted) {   /* the previous job: done, or still queued / running (it only reads guest memory and writes PD / pd_e) */
        if (!sa2v_vj_aux_done(PD.ticket)) { PDS.busy++; return 0; }
        pd_job_stats();
    }
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    const uint32_t M = rd32(g + 0x01A557FCu);
    if (!sa2v_vj_worker_alive() || (cw & 0xF00u) != 0 || !pd_ok(M, 0x60u)) { PDS.inel++; return 0; }
    PD.g = g; PD.M = M; PD.csr = pj_csr_nearest(); PD.done = 0; PD.started = 0; PD.finished = 0; PD.cancel = 0; PD.n_pred = 0; PD.stop = 0;
    PD.t_post = sa2v_plat_mono_us();
    const uint32_t t = sa2v_vj_aux_post(pd_run, NULL);
    if (!t) { PDS.inel++; return 0; }
    PD.ticket = t; PD.posted = 1; PDS.posts++;
    return 1;
}
/* pd_early=1: the display pass entry (sa2v_cpu_sections.c after the J_DISP joins; host tools/pdraw/census.c) posts the job for the pass's
 * walk, so the worker has the display time before the walk (host: ~2 ms) instead of racing main through it */
extern int sa2v_mt_ptcl, sa2v_ne_ptcl; static void nj_post(const u8 *g);   /* sa2v_neptcl.inc (included after this file) */
int sa2v_pd_early;   /* run.cfg pd_early= (host env SA2V_PD_EARLY): 0 = post at the walk's entry (default), 1 = at the display pass entry */
static int pd_for_disp;
void sa2v_pdraw_disp_entry(void *state, void *memory) {
    u8 *g = (u8 *)memory;
#if !defined(__arm__)
    pd_t_disp = sa2v_plat_mono_us(); pd_disp_M = rd32(g + 0x01A557FCu);
    if (pd_ok(pd_disp_M, 0x30u)) for (int i = 0; i < 12; i++) pd_disp_mm[i] = rd32(g + pd_disp_M + 4u * i);
#endif
    pd_for_disp = 0;
    if (sa2v_mt_ptcl) { if (sa2v_ne_ptcl == 1 && (sa2v_particle_nat & 3) == 1) nj_post(g); if (!sa2v_pd_early) return; }   /* mt_ptcl (sa2v_neptcl.inc): the walk's plan job */
    if (!sa2v_pdraw_job || !sa2v_pd_early || (sa2v_particle_nat & 3) != 1) return;
    if (pd_post((const u8 *)state, g)) { pd_for_disp = 1; PDS.early_posts++; }
}
/* the walk's entry (sub_491bf0, after part_job's join): consume the display entry's job, or post one now */
static void pd_walk_begin(u8 *s, u8 *g) {
    PDS.walks++; PD.k = 0; pd_t_walk = sa2v_plat_mono_us(); pd_live = 0;
    if (pd_t_disp) { const uint32_t M_ = rd32(g + 0x01A557FCu); PDD.n++; PDD.us += pd_t_walk - pd_t_disp; PDD.same_ptr += M_ == pd_disp_M;
        if (M_ == pd_disp_M) { int k_ = 1; for (int i = 0; i < 12; i++) k_ &= rd32(g + M_ + 4u * i) == pd_disp_mm[i]; PDD.same_mat += (uint32_t)k_; } pd_t_disp = 0; }
    if (pd_for_disp) { pd_for_disp = 0; pd_live = PD.posted; return; }
    pd_live = pd_post(s, g);
}
static void pd_walk_end(void) {
    __atomic_store_n(&PD.cancel, 1u, __ATOMIC_RELAXED);
    PDS.walk_us += sa2v_plat_mono_us() - pd_t_walk;
    pd_live = 0;
    if (PD.posted && sa2v_vj_aux_done(PD.ticket)) pd_job_stats();
}
void sa2v_pdraw_sync(void) { if (PD.posted) { __atomic_store_n(&PD.cancel, 1u, __ATOMIC_RELAXED); sa2v_vj_aux_wait(PD.ticket); pd_job_stats(); } pd_live = 0; }   /* live A/B switch, shutdown */
static void pd_dump(void (*out)(const char *)) {
    if (!sa2v_pdraw_job && !PDS.posts && !PDS.walks) return;
    char b[900]; int k = 0;
    const double nw = PDS.walks ? (double)PDS.walks : 1.0, np = PDS.posts ? (double)PDS.posts : 1.0;
    k += snprintf(b + k, sizeof b - k, "PDRAWJOB mode %d early %d walks %u posts %u (display entry %u) busy %u inel %u | calls %u taken %u (early %u unrot %u rot %u) inline: late %u waited %u (%.1f us/walk)",
                  sa2v_pdraw_job, sa2v_pd_early, PDS.walks, PDS.posts, PDS.early_posts, PDS.busy, PDS.inel, PDS.calls, PDS.taken, PDS.early, PDS.nunrot, PDS.nrot, PDS.late_inline, PDS.waited, (double)PDS.wait_ns / 1000.0 / nw);
    k += snprintf(b + k, sizeof b - k, " mismatch");
    for (int i = 0; i < 12; i++) k += snprintf(b + k, sizeof b - k, " %s %u", pd_misn[i], PDS.mis[i]);
    k += snprintf(b + k, sizeof b - k, " | per walk us: walk %.1f, job %.1f (queue %.1f) over_cap %u | verify ok %u bad %u fields 0x%x",
                  (double)PDS.walk_us / nw, (double)PDS.job_us / np, (double)PDS.lat_us / np, PDS.over_cap, PDS.v_ok, PDS.v_bad, PDS.v_fields);
    if (PDD.n) k += snprintf(b + k, sizeof b - k, " | display entry -> walk: %u, %.1f us, same M pointer %u matrix %u", PDD.n, (double)PDD.us / PDD.n, PDD.same_ptr, PDD.same_mat);
    out(b);
}
