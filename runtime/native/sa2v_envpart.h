/* sa2v_envpart.h: exact natives of the environmental particle QUAD BUILDERS 0x491600 (Green Forest floating particles, drawn by
 * 0x5EE710) and 0x491830 (White Jungle fireflies, drawn by 0x6308D0). Included by sa2v_partnat.c at the end of its hand-written
 * head (it uses that file's x86c macros, LEAF_* direct matrix leaves and the 0x41C070 wrapper). Lead, 2026-11-04 (overnight push).
 *
 * Why (Vita 1, rc32 non-LTO + CPUDISP, standing census start, evidence/ab-dispcensus-20261104-0031-*-s3 / -s4, VERIFIED):
 *   Green Forest: display callback 0x5EE710 = 10.2 ms/frame, 2,040 draws/frame, 52 % of the display pass.
 *   White Jungle: display callback 0x6308D0 = 17.7 ms/frame, 3,662 draws/frame, 62 % of the display pass.
 * Both callbacks do one setup (0x491160 once) and then 10 (GF) / 5 (WJ) calls of their quad builder, each of which loops over
 * ~200 / ~730 particles and draws every particle as one 4-vertex strip (0x41C070 = DrawPrimitiveUP; particle_merge already
 * merges them on the GPU side). So the per-particle cost is the translated quad builder + the (already native) draw path.
 * The Aquatic Mine quad builder 0x4911E0 became native the same way (sa2v_partnat.c, particle_nat): this is its sibling.
 *
 * What: x86c bodies (tools/partnat/gen_env.sh -> sa2v_envpart_gen.h) of 0x491600 and 0x491830, the matrix leaves 0x427470 /
 * 0x427680 as LEAF_ direct calls (as in nat_4911e0), memset 0x7ACDE0 and the draw 0x41C070 as guest calls (unchanged order).
 * Non-tail: each quad builder CALLs 0x41C070 once per particle inside its own loop.
 *
 * Key: run.cfg env_part= (host env SA2V_ENV_PART), default 0 = the translated functions, unchanged.
 *   1  the two natives.
 *   2  verify: for every call, the native runs with every 0x41C070 call SUPPRESSED (emulated as the real one ends: F00/F04/F08/
 *      F10/F14 zeroed, `ret`), recording a running hash of each draw's inputs (registers, SW, the [1933EF8h, +20h) globals and the
 *      4 vertices at [1933EF8h] + [1933F08h]); then the stack window, the matrix stack window and its pointer, the globals and the
 *      state block are restored and the TRANSLATED body runs with the same suppression; the draw hashes and counts, the end
 *      registers / SW / CW, the stack and matrix windows, the globals and the vertex bytes written are compared; everything is
 *      restored once more and the translated body runs for real (the draws reach the device). ENVPART line at stop.
 *   0/1 are identical guest state (live A/B key "env_part").
 * Not reproduced (dead after the return, as in the other x86c natives): FOP/FIP, the tag word, the integer flags and the
 * translated code's preemption checks at loop back edges. */
#ifndef SA2V_ENVPART_H
#define SA2V_ENVPART_H
gfn tsx_491600, tsx_491830;   /* the translated bodies, renamed (CMake sa2v_tsx_gen partnat) */
int sa2v_env_part;            /* run.cfg env_part= / host env SA2V_ENV_PART: 0 off, 1 natives, 2 verify */
static struct { uint32_t q600, q830, v, vbad, draws, fields; int first; unsigned off; uint32_t big, vol; } ep_cnt = { 0,0,0,0,0,0, -1, 0, 0, 0 };
#define EP_STK_LO 0x200u
#define EP_STK_N  (EP_STK_LO + 0x40u)   /* + the argument slots: both builders reuse their arguments as scratch (count / pointer) */
#define EP_MTX_N  0x90u
#define EP_VB_MAX 0x10000u
static int ep_mode;          /* 0 pass-through, 1 suppress + hash the 0x41C070 calls */
static uint32_t ep_hash, ep_ndraw;
static inline uint32_t ep_fnv(uint32_t h, const u8 *p, unsigned n) { for (unsigned i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u; return h; }
/* per-run log of the draw inputs (the first EP_LOGN draws of a call: 10 registers + hashes of the globals and the quad) */
#define EP_LOGN 1024
typedef struct { uint32_t r[10], hg, hv; } ep_dr;
static ep_dr (*ep_log)[EP_LOGN]; static int ep_run;   /* pt5-native memory: 96 KB verify log, allocated at the first captured draw (env_part verify modes), not in .bss */
static struct { uint32_t field, idx, vn, vt; int have; } ep_d1;   /* first differing draw input (diagnostic) */
/* called by sub_41c070 (sa2v_partnat.c) first: 1 = the call was suppressed (the caller returns) */
static inline __attribute__((always_inline)) int ep_capture(u8 *s, u8 *g) {
    if (__builtin_expect(ep_mode == 0, 1)) return 0;
    static const unsigned F[] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    ep_dr d;
    for (unsigned i = 0; i < 8; i++) d.r[i] = rd32(s + F[i]);
    d.r[8] = rd16z(s + N_SW); d.r[9] = rd16z(s + N_CW);
    d.hg = ep_fnv(2166136261u, g + 0x1933EF8u, 0x20u);
    const uint32_t vq = rd32(g + 0x1933EF8u) + rd32(g + 0x1933F08u);
    d.hv = rd32(g + 0x1933EF8u) ? ep_fnv(2166136261u, g + vq, 0x98u) : 0;
    /* the hash leaves out the volatile EAX / ECX / EDX and the SW condition bits (no callee reads them: 0x41C070 loads ECX / EDX
       itself and returns through EAX); they are logged and reported separately */
    uint32_t h = ep_hash; h = ep_fnv(h, (const u8 *)&d.r[3], 5 * 4); h = ep_fnv(h, (const u8 *)&d.r[9], 4); h = ep_fnv(h, (const u8 *)&d.hg, 8);
    if (!ep_log) ep_log = (ep_dr (*)[EP_LOGN])calloc(2, sizeof *ep_log);
    if (ep_ndraw < EP_LOGN && ep_log) ep_log[ep_run][ep_ndraw] = d;
    ep_hash = h; ep_ndraw++;
    wr32(g + 0x1933F00u, 0); wr32(g + 0x1933F04u, 0); wr32(g + 0x1933F08u, 0); wr32(g + 0x1933F10u, 0); wr32(g + 0x1933F14u, 0);
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);   /* `ret` */
    return 1;
}
typedef struct { uint32_t r[8], sw, cw, mptr, hash, ndraw, vb, f0c; u8 stk[EP_STK_N], glb[0x20], mtx[EP_MTX_N]; } ep_rec;
static u8 ep_s0[4096], ep_stk0[EP_STK_N], ep_glb0[0x20], ep_mtx0[EP_MTX_N], ep_vtx[EP_VB_MAX], ep_vb0[EP_VB_MAX];
static ep_rec ep_rn, ep_rt;
static void ep_take(ep_rec *e, const u8 *s, const u8 *g, uint32_t esp0, uint32_t m0) {
    static const unsigned F[] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    for (unsigned i = 0; i < 8; i++) e->r[i] = rd32(s + F[i]);
    e->sw = rd16z(s + N_SW); e->cw = rd16z(s + N_CW); e->mptr = rd32(g + 0x1A557FCu); e->hash = ep_hash; e->ndraw = ep_ndraw;
    e->vb = rd32(g + 0x1933EF8u); e->f0c = rd32(g + 0x1933F0Cu);
    memcpy(e->stk, g + (uint32_t)(esp0 - EP_STK_LO), EP_STK_N); memcpy(e->glb, g + 0x1933EF8u, 0x20u);
    if (m0) memcpy(e->mtx, g + (uint32_t)(m0 - 0x30u), EP_MTX_N); else memset(e->mtx, 0, EP_MTX_N);
}
static void ep_note(int f, unsigned off) { ep_cnt.fields |= 1u << f; if (ep_cnt.first < 0) { ep_cnt.first = f; ep_cnt.off = off; } }
static void ep_verify(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *trn) {
    const uint32_t esp0 = rd32(s + N_ESP), m0 = rd32(g + 0x1A557FCu), vb = rd32(g + 0x1933EF8u), f0 = rd32(g + 0x1933F0Cu);
    memcpy(ep_s0, s, sizeof ep_s0); memcpy(ep_stk0, g + (uint32_t)(esp0 - EP_STK_LO), EP_STK_N); memcpy(ep_glb0, g + 0x1933EF8u, 0x20u);
    if (m0) memcpy(ep_mtx0, g + (uint32_t)(m0 - 0x30u), EP_MTX_N);
    if (vb) memcpy(ep_vb0, g + (uint32_t)(vb + f0), EP_VB_MAX);   /* the vertex buffer ahead of the write pointer: the second run must see the bytes
        the first run saw beyond its current quad (the draw hash covers 98h bytes from the quad start) */
#define EP_RESTORE() do { memcpy(s, ep_s0, sizeof ep_s0); memcpy(g + (uint32_t)(esp0 - EP_STK_LO), ep_stk0, EP_STK_N); \
        memcpy(g + 0x1933EF8u, ep_glb0, 0x20u); wr32(g + 0x1A557FCu, m0); if (m0) memcpy(g + (uint32_t)(m0 - 0x30u), ep_mtx0, EP_MTX_N); \
        if (vb) memcpy(g + (uint32_t)(vb + f0), ep_vb0, EP_VB_MAX); } while (0)
    ep_mode = 1; ep_hash = 2166136261u; ep_ndraw = 0; ep_run = 0;
    nat(s, pc, g); ep_take(&ep_rn, s, g, esp0, m0);
    uint32_t vn = ep_rn.f0c - f0; const int vok = vb && ep_rn.vb == vb && vn <= EP_VB_MAX;
    if (vok) memcpy(ep_vtx, g + (uint32_t)(vb + f0), vn); else ep_cnt.big++;
    EP_RESTORE();
    ep_hash = 2166136261u; ep_ndraw = 0; ep_run = 1;
    trn(s, pc, g); ep_take(&ep_rt, s, g, esp0, m0);
    ep_mode = 0;
    int bad = 0;
    for (unsigned i = 0; i < 8; i++) if (ep_rn.r[i] != ep_rt.r[i]) { bad = 1; ep_note((int)i, 0); }
    if (ep_rn.sw != ep_rt.sw) { bad = 1; ep_note(8, 0); }
    if (ep_rn.cw != ep_rt.cw) { bad = 1; ep_note(9, 0); }
    if (ep_rn.mptr != ep_rt.mptr) { bad = 1; ep_note(10, 0); }
    if (ep_rn.hash != ep_rt.hash || ep_rn.ndraw != ep_rt.ndraw) { bad = 1; ep_note(11, ep_rn.ndraw); }
    {   /* the draw-input log: the volatile registers / SW bits are counted apart (ep_cnt.vol), the rest named for the first mismatch */
        const uint32_t n = !ep_log ? 0 : ep_rn.ndraw < ep_rt.ndraw ? ep_rn.ndraw : ep_rt.ndraw;
        for (uint32_t k = 0; k < n && k < EP_LOGN; k++) {
            const ep_dr *a = &ep_log[0][k], *b = &ep_log[1][k];
            for (unsigned f = 0; f < 12; f++) {
                const uint32_t va = f < 10 ? a->r[f] : f == 10 ? a->hg : a->hv, vb2 = f < 10 ? b->r[f] : f == 10 ? b->hg : b->hv;
                if (va == vb2) continue;
                if (f < 3 || f == 8) { ep_cnt.vol |= 1u << f; continue; }
                if (!ep_d1.have) { ep_d1.have = 1; ep_d1.field = f; ep_d1.idx = k; ep_d1.vn = va; ep_d1.vt = vb2; }
            }
        }
    }
    if (ep_rn.f0c != ep_rt.f0c) { bad = 1; ep_note(12, 0); }
#define EP_CMPW(fld, n, k) do { unsigned o_ = 0; while (o_ < (n) && ep_rn.fld[o_] == ep_rt.fld[o_]) o_++; if (o_ < (n)) { bad = 1; ep_note(k, o_); } } while (0)
    EP_CMPW(stk, EP_STK_N, 13); EP_CMPW(glb, 0x20u, 14); EP_CMPW(mtx, EP_MTX_N, 15);
#undef EP_CMPW
    if (vok && ep_rn.f0c == ep_rt.f0c) { const u8 *v = g + (uint32_t)(vb + f0); unsigned o = 0; while (o < vn && v[o] == ep_vtx[o]) o++; if (o < vn) { bad = 1; ep_note(16, o); } }
    ep_cnt.v++; ep_cnt.vbad += (uint32_t)bad; ep_cnt.draws += ep_rt.ndraw;
    EP_RESTORE();
#undef EP_RESTORE
    trn(s, pc, g);   /* the real run: the draws reach the device */
}
static void sa2v_envpart_dump(void (*out)(const char *)) {
    if (!sa2v_env_part && !ep_cnt.q600 && !ep_cnt.q830) return;
    char b[400];
    snprintf(b, sizeof b, "ENVPART mode %d q491600 %u q491830 %u verify %u mism %u draws %u fields 0x%x first %d+%u vbig %u vol 0x%x d1 %d f%u k%u nat %08x trn %08x",
             sa2v_env_part, (unsigned)ep_cnt.q600, (unsigned)ep_cnt.q830, (unsigned)ep_cnt.v, (unsigned)ep_cnt.vbad, (unsigned)ep_cnt.draws,
             (unsigned)ep_cnt.fields, ep_cnt.first, ep_cnt.off, (unsigned)ep_cnt.big, (unsigned)ep_cnt.vol, ep_d1.have, (unsigned)ep_d1.field,
             (unsigned)ep_d1.idx, (unsigned)ep_d1.vn, (unsigned)ep_d1.vt);
    out(b);
}
#endif
