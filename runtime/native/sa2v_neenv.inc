/* sa2v_neenv.inc (included by sa2v_partnat.c before the generated env_part natives): ne_env, draw coalescing inside the environment
 * particle quad builders 0x491600 (Green Forest cloud, and 10 more callers: 0x49F3F2 0x644CE5 0x645115 0x660A15 0x660EF5 0x692A91 0x692C55
 * 0x694425 0x6F146A 0x791D28) and 0x491830 (White Jungle fireflies, 0x630A05).
 * Branch native-ptcl, 2026-11-21; docs/NATIVE_PARTICLES.md section 7.
 *
 * Each builder loops over its points and, per visible point, writes a 4-vertex strip at the vertex-buffer cursor and calls the draw 0x41C070
 * (GF 2,040 / WJ 3,662 draws a frame, docs: sa2v_envpart.h). No device state changes between those draws (the caller's setup comes before the
 * call; the builder calls nothing else), so the draws can be issued together. While a builder runs under this key every 0x41C070 call that
 * is a plain 4-vertex strip (descriptor EFC = 98h, F04 = 4, F00 = F10 = F14 = 0) is recorded instead of drawn and its completion is emulated
 * exactly as env_part's suppressed draw does (descriptor words zeroed, `ret`, EAX = 0); at the builder's exit the recorded quads are copied
 * as ONE stitched strip (last vertex repeated, first vertex of the next repeated: the stitching particle_merge does) behind the cursor and
 * drawn by one real 0x41C070 call per <= 2640 vertices. Any other draw while recording flushes first, so the order is the game's.
 * Exact: the same triangles in the same order with the same state, so the backend stream is identical (proof: tools/ptcl/prove.sh, GF stage 3
 * and WJ stage 4). Only the vertex-buffer cursor differs afterwards (the original quads stay behind as dead bytes).
 * env_fast (sa2v_envfast.inc, 2026-12-05): a fast exact twin of the two builders that records its quads here without the guest draw call.
 * Key: run.cfg ne_env= (host env SA2V_NE_ENV), default 0; 1 = on (needs env_part=1); live ab_live=ne_env 0/1. NEENV line at stop. */
#include "sa2v_guestcall.h"
int sa2v_ne_env;
static int ne_env_scope;
#define NEE_CAP 440u
static struct { uint32_t n, start[NEE_CAP]; } nee_p;
#if !defined(__arm__)
static uint32_t nee_cap_v = NEE_CAP;   /* host: SA2V_NEE_CAP lowers the flush threshold (tests of the mid-call flush) */
#define nee_cap nee_cap_v
#else
#define nee_cap NEE_CAP
#endif
static struct { uint64_t calls, quads, draws, single, pass, nofit, maxrun; } NEE;
/* env_fast verify (sa2v_envfast.inc): "dry" flushes do everything but the device call and hash what that call would see */
static int nee_dry; static uint32_t nee_dryh, nee_dryn, nee_dryv, nee_dryb;
static inline uint32_t nee_fnv(uint32_t h, const u8 *p, unsigned n) { for (unsigned i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u; return h; }
static __attribute__((noinline)) void nee_draw_dry(void *state, u8 *g) {
    const u8 *s = (const u8 *)state; uint32_t h = nee_dryh;
    static const unsigned RF[8] = { N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP };
    for (int i = 0; i < 8; i++) h = nee_fnv(h, s + RF[i], 4);
    h = nee_fnv(h, s + N_SW, 2); h = nee_fnv(h, s + N_SWF, 20);
    h = nee_fnv(h, g + rd32(s + N_ESP), 0xA0u); h = nee_fnv(h, g + 0x01933EF8u, 0x20u);
    h = nee_fnv(h, g + rd32(g + 0x01933EF8u) + rd32(g + 0x01933F08u), 24u * rd32(g + 0x01933F04u));
    nee_dryh = h; nee_dryn++;
    {   /* the drawn bytes alone (env_fast=4: strips at another cursor must carry the same vertices) */
        const uint32_t nv = rd32(g + 0x01933F04u); uint32_t hv = nee_fnv(nee_dryv, (const u8 *)&nv, 4);
        nee_dryv = nee_fnv(hv, g + rd32(g + 0x01933EF8u) + rd32(g + 0x01933F08u), 24u * nv); nee_dryb += 24u * nv;
    }
}
static inline void nee_draw(void *state, u8 *g) {
    if (__builtin_expect(nee_dry, 0)) { nee_draw_dry(state, g); return; }
    gc_call(state, 0x41C070u, NULL, 0, NULL);
}
static void nee_flush(void *state, u8 *g) {
    const uint32_t n = nee_p.n;
    if (!n) return;
    nee_p.n = 0;
    uint32_t sv[6]; static const uint32_t DA[6] = { 0x01933EFCu, 0x01933F00u, 0x01933F04u, 0x01933F08u, 0x01933F10u, 0x01933F14u };
    for (int i = 0; i < 6; i++) sv[i] = rd32(g + DA[i]);   /* the pending call's descriptor (a flush inside the hook must not lose it: 0x41C070 zeroes the words) */
    const uint32_t vb = rd32(g + 0x01933EF8u), c0 = rd32(g + 0x01933F0Cu);
    const int saved = ne_env_scope; ne_env_scope = 0;
    if (n == 1u || c0 + 24u * (6u * n) > 0x01400000u) {   /* one quad (or no room): the game's own draws, one per quad */
        if (n > 1u) NEE.nofit++;
        for (uint32_t i = 0; i < n; i++) {
            wr32(g + 0x01933F08u, nee_p.start[i]); wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 4u);
            wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
            nee_draw(state, g); NEE.draws++;
        }
        for (int i = 0; i < 6; i++) wr32(g + DA[i], sv[i]);
        ne_env_scope = saved; return;
    }
    u8 *o = g + vb + c0; uint32_t nv = 0;
    for (uint32_t i = 0; i < n; i++) {
        const u8 *q = g + vb + nee_p.start[i];
        if (i) { memcpy(o + 24u * nv, o + 24u * (nv - 1u), 24); memcpy(o + 24u * (nv + 1u), q, 24); nv += 2u; }
        memcpy(o + 24u * nv, q, 96); nv += 4u;
    }
    wr32(g + 0x01933F0Cu, c0 + 24u * nv);
    wr32(g + 0x01933F08u, c0); wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, nv);
    wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
    nee_draw(state, g);
    NEE.draws++; if (nv > NEE.maxrun) NEE.maxrun = nv;
    for (int i = 0; i < 6; i++) wr32(g + DA[i], sv[i]);
    ne_env_scope = saved;
}
/* called first by sub_41c070 while a builder runs under ne_env: 1 = recorded (the caller returns) */
static inline int ne_env_take(u8 *s, u8 *g) {
    if (rd32(g + 0x01933F04u) == 4u && rd32(g + 0x01933EFCu) == 0x98u && rd32(g + 0x01933F00u) == 0u && rd32(g + 0x01933F10u) == 0u && rd32(g + 0x01933F14u) == 0u) {
        const uint32_t st = rd32(g + 0x01933F08u);
        if (nee_p.n >= nee_cap) nee_flush(s, g);
        nee_p.start[nee_p.n++] = st; NEE.quads++;
        wr32(g + 0x01933EFCu, 0u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 0u); wr32(g + 0x01933F08u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
        wr32(s + N_EAX, 0u); wr32(s + N_ESP, rd32(s + N_ESP) + 4u);   /* `ret` */
        return 1;
    }
    NEE.pass++; nee_flush(s, g);   /* another kind of draw: the recorded ones go first */
    return 0;
}
#include "sa2v_envfast.inc"   /* env_fast: the fast exact twin of the two builders (run.cfg env_fast=) */
static void *nat_491600(void *state, uint32_t pc, void *memory);
static void *nat_491830(void *state, uint32_t pc, void *memory);
static void *ne_env_run(gfn *nat, void *state, uint32_t pc, void *memory) {
    u8 *g = (u8 *)memory;
    const int ef = sa2v_env_fast, wj = nat == nat_491830;
    NEE.calls++;
    ne_env_scope = 1; nee_p.n = 0;
#if !defined(__arm__)
    const uint64_t t0 = ef_now(), q0 = NEE.quads;
#endif
    void *r = memory;
    if (ef == 1 || ef == 3) { if (!ef_run(wj, ef == 3, (u8 *)state, g)) r = nat(state, pc, memory); }
    else if (ef) r = ef_verify(wj, ef == 4, nat, state, pc, memory);
    else r = nat(state, pc, memory);
#if !defined(__arm__)
    const uint64_t t1 = ef_now();
#endif
    ne_env_scope = 0;
    nee_flush(state, g);
#if !defined(__arm__)
    EF.ns_body[wj] += t1 - t0; EF.ns_flush[wj] += ef_now() - t1; EF.calls[wj]++; EF.ns_quads[wj] += NEE.quads - q0;
    if ((NEE.calls & 511u) == 0) sa2v_partnat_dump(pn_host_line);   /* the host harness ends with _exit */
#endif
    return r;
}
static void nee_dump(void (*out)(const char *)) {
    if (!sa2v_ne_env && !NEE.calls) return;
    char b[300];
    snprintf(b, sizeof b, "NEENV mode %d builder calls %llu quads %llu (%.1f/call) draws %llu max run %llu verts pass-through %llu no-room %llu",
             sa2v_ne_env, (unsigned long long)NEE.calls, (unsigned long long)NEE.quads, NEE.calls ? (double)NEE.quads / (double)NEE.calls : 0.0, (unsigned long long)NEE.draws,
             (unsigned long long)NEE.maxrun, (unsigned long long)NEE.pass, (unsigned long long)NEE.nofit);
    out(b);
}
