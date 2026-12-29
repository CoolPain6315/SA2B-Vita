/* sa2v_ln3.inc: land-native v3 M2 (branch land-native2, 2026-10-29; design docs/LAND_NATIVE_V3.md "M2"). Included by
 * sa2v_chunkdraw.c in every build, right before cdw_42bed0.
 *
 * WHAT: a native replacement for the GC state-list apply 0x42BDB0 and its handlers (states 0..10 except 3) for the mesh
 * sets of the land table display 0x492970. The 0x42BDB0 cache / force words, the render-state struct [0x1A557BC], the
 * light-slot bytes, the device wrapper's caches and the other guest words the handlers write are written as the guest
 * writes them; the front-end calls (SetRenderState / SetSamplerState / SetTexture / Set{Vertex,Pixel}ShaderConstantF)
 * are the ones the stock wrapper would make, made straight into the D3D9 front end's method bodies (sa2v_d3d9_fe_*), so
 * the state shadow, refcounts and dirty tracking are those of the COM path. The guest's dead stack frames are not
 * written. Everything else in 0x42BED0 (mode early-outs, declaration rebuild, display-list cache lookup, draws) is
 * unchanged. Proof: the M1b/M1c comparator (sa2v_ln2.inc, SA2V_LN2_EMIT) runs THIS code in verify form (L3.live = 0:
 * front-end calls go to a predicted state P, guest writes to an overlay) against the stock state of every land draw.
 *
 * run.cfg land_nat3=0|1|2 (env SA2V_LAND_NAT3 on the host): 0 stock, 1 native, 2 verify (stock runs; the native runs in
 * verify form first and the predicted state is compared with the front end after the stock set, mismatch counters).
 * Live-switchable 0 <-> 1 at a frame boundary (no state is kept between models).
 * Preconditions per model (else the stock path for the whole model, counted): chunkdraw bits CDW_GC + CDW_DIRECT, the
 * 0x42BDB0 handler table, the device wrapper's methods, the flag-80000h function pointers (0 or 0x495D80 / 0x495E00), the
 * front end's direct-call conditions (as chunkdraw bit 4096: no trap/trace, own-core mode: unlocked methods, no hooks).
 * Per mesh set: a state type 3 or > 10 = the stock 0x42BDB0 for that set (counted). */
CDW_GLOBAL int sa2v_land_nat3;            /* run.cfg land_nat3= */
#include "sa2v_tp.h"
uintptr_t sa2v_lfa_owner;                 /* the thread of the last land_nat3 model precondition check (lst_fa, sa2v_lstfa.inc) */
CDW_GLOBAL uint32_t sa2v_ln3_n[24];
static uint32_t sa2v_ln3_modesync;     /* verify: render states the pass-mode step changed, carried into the prediction */       /* counters, see sa2v_ln3_report */
enum { L3N_MODELS, L3N_NATIVE, L3N_REFUSED, L3N_SETS, L3N_SETS_STOCK, L3N_41B1F0, L3N_TEXFAIL, L3N_VDRAWS, L3N_VBAD,
       L3N_VFIELDS, L3N_TEXAUDIT, L3N_REFUSE_WHY, L3N_DDRAWS, L3N_DSTOCK, L3N_DCHECK, L3N_DBAD };
#define L3_OV 2048u
static struct {
    u8 *g; const u8 *s; regs *r; uint32_t esp; sa2v_d3d9 *d; sa2v_rt *rt; sa2v_gfx_state *P;
    int live; uint32_t flag, ms0, nms;
    int p24, k255; double amb_k;
    uint32_t gen, oa[L3_OV], ov[L3_OV], og[L3_OV];   /* verify: overlay of the guest words written (generation-tagged) */
    uint32_t why;                                    /* last refusal reason (bitmask) */
} L3;
static sa2v_gfx_state l3_P;                          /* verify: the predicted front-end state */
static sa2v_gfx_state *l3_pred(void) { return &l3_P; }

/* ---- guest memory: live = the guest's; verify = through the overlay (neon15: cold noinline overlay helpers so live path is 1 ldr/str!) */
static inline uint32_t l3_slot(uint32_t a) { return ((a >> 2) * 2654435761u) >> 21; }   /* 11 bits */
static __attribute__((noinline)) uint32_t l3_r32_ov(uint32_t a) {
    for (uint32_t i = l3_slot(a), t = 0; t < L3_OV; t++, i = (i + 1u) & (L3_OV - 1u)) {
        if (L3.og[i] != L3.gen) break;
        if (L3.oa[i] == a) return L3.ov[i];
    }
    return rd32(L3.g + a);
}
static __attribute__((noinline)) void l3_w32_ov(uint32_t a, uint32_t v) {
    for (uint32_t i = l3_slot(a), t = 0; t < L3_OV; t++, i = (i + 1u) & (L3_OV - 1u)) {
        if (L3.og[i] != L3.gen) { L3.og[i] = L3.gen; L3.oa[i] = a; L3.ov[i] = v; return; }
        if (L3.oa[i] == a) { L3.ov[i] = v; return; }
    }
}
static inline __attribute__((always_inline)) uint32_t l3_r32(uint32_t a) {
    if (__builtin_expect(L3.live, 1)) return rd32(L3.g + a);
    return l3_r32_ov(a);
}
static inline __attribute__((always_inline)) void l3_w32(uint32_t a, uint32_t v) {
    if (__builtin_expect(L3.live, 1)) { wr32(L3.g + a, v); return; }
    l3_w32_ov(a, v);
}
static inline __attribute__((always_inline)) uint32_t l3_r8(uint32_t a) {
    if (__builtin_expect(L3.live, 1)) return rd8(L3.g + a);
    return (l3_r32_ov(a & ~3u) >> (8u * (a & 3u))) & 0xFFu;
}
static inline __attribute__((always_inline)) void l3_w8(uint32_t a, uint32_t v) {
    if (__builtin_expect(L3.live, 1)) { wr8(L3.g + a, (uint8_t)v); return; }
    const uint32_t w = l3_r32_ov(a & ~3u), sh = 8u * (a & 3u);
    l3_w32_ov(a & ~3u, (w & ~(0xFFu << sh)) | ((v & 0xFFu) << sh));
}
static inline uint32_t l3_q(uint32_t b) { return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b; }

/* ---- front-end sinks (the wrapper's calls) */
/* ln3_fc (branch native-lst, 2026-11-24; docs/NATIVE_LST.md): a constant upload whose registers already hold the data is the setter's
 * own no-change case: it writes no register, no dirty bit, no generation, only the statistics. When the front end is "quiet" for this
 * thread (sa2v_d3d9_fe_quiet: no job bound, no NCE leaf capture, no dl_obj shadow check, not nod3d) and no pending dl_obj upload
 * overlaps, the compare is made here (16 n bytes) and the statistics are bumped as the setter would; anything else = the setter.
 * run.cfg ln3_fc= (env SA2V_LN3_FC): 0 off, 1 on, 2 check (on a hit the setter is called too; dirty words + generations must not move). */
CDW_GLOBAL int sa2v_ln3_fc;
CDW_GLOBAL uint32_t sa2v_ln3_fc_n[6];     /* 0 uploads seen (quiet), 1 hits (skipped), 2 registers skipped, 3 not quiet, 4 check ok, 5 check BAD */
int sa2v_d3d9_fe_quiet(void);
#if !defined(__arm__)
__attribute__((constructor)) static void l3_fc_env(void) { const char *e = getenv("SA2V_LN3_FC"); if (e) sa2v_ln3_fc = atoi(e); }
#endif
static int l3_fcq;                        /* set per state list (l3_list) */
static inline __attribute__((always_inline)) int l3_fc_hit(int ps, uint32_t reg, const void *src, uint32_t n) {
    sa2v_d3d9 *const d = L3.d;
    sa2v_ln3_fc_n[0]++;
    if (reg >= (ps ? 224u : (uint32_t)SA2V_GFX_VS_F) || n > (ps ? 224u : (uint32_t)SA2V_GFX_VS_F) - reg || !n) return 0;
    {
        const uint32_t *pa = (const uint32_t *)(const void *)(ps ? d->st.psf[reg] : d->st.vsf[reg]);
        const uint8_t *pb = (const uint8_t *)src;
        if (__builtin_expect(sa2v_ln3_fc == 9, 0)) {
            uint32_t b0; memcpy(&b0, pb, 4);
            if (pa[0] != b0) return 0;
        } else {
#if defined(__ARM_NEON)
            if (n == 4u) {
                const uint32x4_t d = vorrq_u32(
                    vorrq_u32(veorq_u32(vld1q_u32(pa),      vld1q_u32((const uint32_t *)(const void *)pb)),
                              veorq_u32(vld1q_u32(pa + 4),  vld1q_u32((const uint32_t *)(const void *)(pb + 16)))),
                    vorrq_u32(veorq_u32(vld1q_u32(pa + 8),  vld1q_u32((const uint32_t *)(const void *)(pb + 32))),
                              veorq_u32(vld1q_u32(pa + 12), vld1q_u32((const uint32_t *)(const void *)(pb + 48)))));
                const uint32x2_t d2 = vorr_u32(vget_low_u32(d), vget_high_u32(d));
                if ((vget_lane_u32(d2, 0) | vget_lane_u32(d2, 1)) != 0u) return 0;
            } else {
                for (uint32_t i = 0; i < n; i++) {
                    const uint32x4_t d = veorq_u32(vld1q_u32(pa), vld1q_u32((const uint32_t *)(const void *)pb));
                    const uint32x2_t d2 = vorr_u32(vget_low_u32(d), vget_high_u32(d));
                    if ((vget_lane_u32(d2, 0) | vget_lane_u32(d2, 1)) != 0u) return 0;
                    pa += 4; pb += 16;
                }
            }
#else
            for (uint32_t i = 0; i < n; i++) {
                uint32_t b0, b1, b2, b3;
                memcpy(&b0, pb, 4); memcpy(&b1, pb + 4, 4); memcpy(&b2, pb + 8, 4); memcpy(&b3, pb + 12, 4);
                if (((pa[0] ^ b0) | (pa[1] ^ b1) | (pa[2] ^ b2) | (pa[3] ^ b3)) != 0u) return 0;
                pa += 4; pb += 16;
            }
#endif
        }
    }
    if (__builtin_expect(sa2v_dlo_pend, 0) && sa2v_dlo_overlap(ps, reg, n)) return 0;
    if (__builtin_expect(sa2v_ln3_fc == 2, 0)) {
        uint32_t g0 = 0, g1 = 0; const uint32_t dm = d->st.dirty, dw = (ps ? d->st.psf_dirty : d->st.vsf_dirty)[reg >> 5];
        for (uint32_t i = 0; i < n; i++) g0 += d->cgen[ps][reg + i];
        const uint32_t st0 = d->stats.sets;
        sa2v_d3d9_fe_set_consts_host(d, ps, reg, src, n);
        for (uint32_t i = 0; i < n; i++) g1 += d->cgen[ps][reg + i];
        sa2v_ln3_fc_n[(g0 == g1 && dm == d->st.dirty && dw == (ps ? d->st.psf_dirty : d->st.vsf_dirty)[reg >> 5] && d->stats.sets == st0 + n) ? 4 : 5]++;
        return 1;
    }
    d->stats.sets += n; d->stats.sets_redundant += n; d->stats.setk[4][0] += n; d->stats.setk[4][1] += n; d->stats.setk[5][0]++; d->stats.setk[5][1]++;
    sa2v_ln3_fc_n[1]++; sa2v_ln3_fc_n[2] += n;
    return 1;
}
static void l3_consts(int ps, uint32_t reg, const uint32_t *src, uint32_t n) {
    if (L3.live) { if (l3_fcq && l3_fc_hit(ps, reg, src, n)) return; sa2v_d3d9_fe_set_consts_host(L3.d, ps, reg, src, n); return; }
    const uint32_t lim = ps ? 224u : 256u;
    if (reg >= lim || n > lim - reg) return;                     /* the method refuses */
    memcpy(ps ? L3.P->psf[reg] : L3.P->vsf[reg], src, 16u * n);
}
static void l3_consts_mem(int ps, uint32_t reg, uint32_t addr, uint32_t n) {   /* data from guest memory */
    if (__builtin_expect(L3.live, 1)) {
        if (l3_fcq && l3_fc_hit(ps, reg, L3.g + addr, n)) return;
        sa2v_d3d9_fe_set_consts_host(L3.d, ps, reg, L3.g + addr, n);
        return;
    }
    uint32_t b[16];
    for (uint32_t i = 0; i < 4u * n && i < 16u; i++) b[i] = l3_r32(addr + 4u * i);
    l3_consts(ps, reg, b, n);
}
static void l3_rs(uint32_t state, uint32_t value) {
    if (L3.live) sa2v_d3d9_fe_set_rs(L3.d, state, value);
    else if (state < SA2V_GFX_RS) L3.P->rs[state] = value;
}
static struct { uint32_t gen, p; int32_t id; } l3_txc[64];
static void l3_settex_fe(uint32_t stage, uint32_t p) {           /* SetTexture(stage, p) */
    if (stage >= SA2V_GFX_SAMPLERS) return;                      /* the method refuses */
    const uint32_t gen = L3.d->res_gen;
    const unsigned sl = ((p >> 4) * 2654435761u) >> 26;
    int64_t id;
    if (p && l3_txc[sl].p == p && l3_txc[sl].gen == gen) {
        id = (int64_t)l3_txc[sl].id;
    } else {
        id = sa2v_d3d9_fe_tex_id(L3.d, p);
        if (id < 0) { sa2v_ln3_n[L3N_TEXFAIL]++; return; }
        if (p) { l3_txc[sl].p = p; l3_txc[sl].gen = gen; l3_txc[sl].id = (int32_t)id; }
    }
    if (L3.live) {
        sa2v_d3d9_fe_set_texture_id(L3.d, stage, (uint32_t)id);
        if (L3.d->st.tex[stage] != (uint32_t)id) sa2v_ln3_n[L3N_TEXAUDIT]++;   /* texture audit: the bind took */
    } else L3.P->tex[stage] = (uint32_t)id;
}
static void l3_ss_fe(uint32_t stage, uint32_t type, uint32_t v) {
    if (L3.live) sa2v_d3d9_fe_set_sampler(L3.d, stage, type, v);
    else if (stage < SA2V_GFX_SAMPLERS && type && type < SA2V_GFX_SS_TYPES) L3.P->ss[stage][type] = v;
}
/* the device wrapper's 0x869070 (cdw_869070) */
static void l3_869070(uint32_t state, uint32_t value) {
    const u8 *g = L3.g;
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (l3_r8(dev + 0x374u)) {
        if (l3_r8(dev + 0x35Cu + state)) { l3_w32(dev + 0x300u + 4u * state, value); l3_w8(dev + 0x35Cu + state, 0); }
        else if (l3_r32(dev + 0x300u + 4u * state) == value) return;
        else l3_w32(dev + 0x300u + 4u * state, value);
    }
    l3_rs(rd32(g + rd32(g + 0x0174C1E4u) + 8u * state + 4u), state == 7u ? (value != 0u) : rd32(g + rd32(g + 0x0174C1D0u) + 8u * value + 4u));
}
/* the device wrapper's 0x867540 (cdw_867540): stage = a1 ? a2 : a2 + 101h; tex = the wrapper's texture object; sv = the 7
 * sampler indices (t1 for 0..2, t2 for 3..5, raw 6) */
static void l3_867540(uint32_t a1, uint32_t a2, uint32_t tex, const uint32_t sv[7]) {
    u8 *g = L3.g;
    const uint32_t dev = rd32(g + 0x01A557C0u), stage = a1 ? a2 : a2 + 0x101u;
    const uint32_t ca = dev + 4u * stage + (stage >= 0x101u ? 0xFFFFFC74u : 0xF8u);
    if (!tex) { l3_settex_fe(stage, 0); l3_w32(ca, 0); return; }
    const uint32_t p = rd32(g + tex + 0x0Cu), cache = l3_r8(dev + 0x374u);
    static const uint32_t type[7] = {6, 5, 7, 1, 2, 3, 4};
    const u8 *t1 = g + rd32(g + 0x0174C1CCu), *t2 = g + rd32(g + 0x0174C1C0u);
    if (__builtin_expect(L3.live && cache, 1)) {
        if (rd32(g + ca) != p) { l3_settex_fe(stage, p); wr32(g + ca, p); }
        u8 *cp = g + dev + (7u * stage) * 4u + 0x138u;
        const uint32_t v0 = rd32(t1 + 8u * sv[0] + 4u); if (rd32(cp)      != v0) { sa2v_d3d9_fe_set_sampler(L3.d, stage, 6u, v0); wr32(cp, v0); }
        const uint32_t v1 = rd32(t1 + 8u * sv[1] + 4u); if (rd32(cp + 4)  != v1) { sa2v_d3d9_fe_set_sampler(L3.d, stage, 5u, v1); wr32(cp + 4, v1); }
        const uint32_t v2 = rd32(t1 + 8u * sv[2] + 4u); if (rd32(cp + 8)  != v2) { sa2v_d3d9_fe_set_sampler(L3.d, stage, 7u, v2); wr32(cp + 8, v2); }
        const uint32_t v3 = rd32(t2 + 8u * sv[3] + 4u); if (rd32(cp + 12) != v3) { sa2v_d3d9_fe_set_sampler(L3.d, stage, 1u, v3); wr32(cp + 12, v3); }
        const uint32_t v4 = rd32(t2 + 8u * sv[4] + 4u); if (rd32(cp + 16) != v4) { sa2v_d3d9_fe_set_sampler(L3.d, stage, 2u, v4); wr32(cp + 16, v4); }
        const uint32_t v5 = rd32(t2 + 8u * sv[5] + 4u); if (rd32(cp + 20) != v5) { sa2v_d3d9_fe_set_sampler(L3.d, stage, 3u, v5); wr32(cp + 20, v5); }
        const uint32_t v6 = sv[6];                       if (rd32(cp + 24) != v6) { sa2v_d3d9_fe_set_sampler(L3.d, stage, 4u, v6); wr32(cp + 24, v6); }
        return;
    }
    if (!(cache && l3_r32(ca) == p)) l3_settex_fe(stage, p);
    l3_w32(ca, p);
    for (uint32_t i = 0; i < 7; i++) {
        const uint32_t v = i < 3 ? rd32(t1 + 8u * sv[i] + 4u) : i < 6 ? rd32(t2 + 8u * sv[i] + 4u) : sv[i];
        const uint32_t c2 = dev + (7u * stage + i) * 4u + 0x138u;
        if (!(cache && l3_r32(c2) == v)) l3_ss_fe(stage, type[i], v);
        l3_w32(c2, v);
    }
}
/* 0x41B1F0 twice (the shader selection after bit 4 of [0x1AF1960] changed): live only (verify counts it) */
static void l3_41b1f0_pair(uint32_t old79c, uint32_t ret2) {
    sa2v_ln3_n[L3N_41B1F0]++;
    if (!L3.live) return;
    regs *r = L3.r;
    r->eax = 1;      dcall((u8 *)L3.s, L3.g, r, L3.esp, 0x00424467u, sub_41b1f0, 0x41B1F0u);
    r->eax = old79c; dcall((u8 *)L3.s, L3.g, r, L3.esp, ret2, sub_41b1f0, 0x41B1F0u);
}

/* ---- handlers (semantics: the cdw_* natives / the disassembly cited there; field-exact per the M1b comparator) */
static void l3_424480(uint32_t arg, uint32_t slot, uint32_t m) {   /* cdw_424480 */
    u8 *const g = L3.g;
    uint32_t T[16];
    for (uint32_t k = 0; k < 4; k++) for (uint32_t j = 0; j < 4; j++) T[4u * k + j] = l3_q(rd32(g + m + 16u * j + 4u * k));
    const uint32_t dst = rd32(g + 0x01A557BCu) + 0x3E8u + (slot << 6);
    if (__builtin_expect(L3.live, 1)) memcpy(g + dst, T, 64);
    else for (uint32_t i = 0; i < 16; i++) l3_w32(dst + 4u * i, T[i]);
    l3_consts(0, 4u * slot + 0xA0u, T, 4); l3_consts(1, 4u * slot + 0xA0u, T, 4);
    if (slot == 0) { const float f = (float)((double)(int32_t)arg + 0.5); uint32_t c[4]; memcpy(&c[0], &f, 4); c[1] = T[0]; c[2] = T[1]; c[3] = T[2]; l3_consts(0, 0x8Cu, c, 1); }
}
static void l3_4241e0(uint32_t s, const uint32_t F[11]) {   /* cdw_4241e0; F: [0] F+0, [1] F+4, [2..5] F+8..14h, [7] F+1Ch, [8] F+20h, [10] F+28h */
    const uint32_t rs = rd32(L3.g + 0x01A557BCu);
    l3_w32(rs + 0x258u + 4u * s, l3_q(F[8])); l3_w32(rs + 0x288u + 4u * s, l3_q(F[1]));
    l3_consts_mem(0, s + 0x28u, rs + 0x258u + 4u * s, 1); l3_consts_mem(0, s + 0x34u, rs + 0x288u + 4u * s, 1);
    float x, y; const uint32_t xb = rd32(L3.g + 0x0165DFD4u); memcpy(&x, &xb, 4); memcpy(&y, &F[1], 4);
    if (!(x < y)) return;
    l3_w32(rs + 0x268u + 4u * s, l3_q(F[0])); l3_w32(rs + 0x278u + 4u * s, l3_q(F[7])); l3_w32(rs + 0x298u + 4u * s, l3_q(F[10]));
    for (uint32_t k = 0; k < 4; k++) l3_w32(rs + 0x2A8u + 16u * s + 4u * k, l3_q(F[2 + k]));
    l3_consts_mem(0, s + 0x2Cu, rs + 0x268u + 4u * s, 1); l3_consts_mem(0, s + 0x30u, rs + 0x278u + 4u * s, 1);
    l3_consts_mem(0, s + 0x38u, rs + 0x298u + 4u * s, 1);
    for (uint32_t k = 0; k < 4; k++) l3_consts_mem(0, 4u * s + 0x46u + k, rs + 0x2A8u + 16u * s + 4u * k, 1);
}
static void l3_41f620(uint32_t eax, uint32_t edx, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, uint32_t a5) {   /* cdw_41f620 */
    const uint32_t Z = l3_q(rd32(L3.g + 0x008AF004u)), ONE = 0x3F800000u;
    const uint8_t cl = (uint8_t)a4;
    uint32_t F[11] = {0};
    F[1] = a1 == 1u ? ONE : Z; F[0] = a2 == 0u ? ONE : Z; F[8] = a3 == 0u ? ONE : Z; F[7] = a5 == 0u ? Z : ONE;
    F[10] = edx == 0u ? Z : edx == 1u ? l3_q(rd32(L3.g + 0x0165DFD4u)) : ONE;
    F[2] = (cl & 1u) ? ONE : Z; F[3] = (cl & 2u) ? ONE : Z; F[4] = (cl & 4u) ? ONE : Z; F[5] = (cl & 8u) ? ONE : Z;
    if (eax == 4u || eax == 5u) { l3_4241e0(eax - 4u, F); l3_4241e0(eax - 2u, F); }
    else l3_4241e0(eax, F);
}
static void l3_42b780(uint32_t v, uint32_t slot) {          /* 0x42B780: 0x41F620 for slot and slot + 2 */
    const uint32_t e11 = (v >> 11) & 1u, e12 = (v >> 12) & 1u, n8 = (~(v >> 8)) & 1u;
    l3_41f620(slot, rd32(L3.g + 0x0174B360u), n8, e12, e11, rd32(L3.g + 0x026702E0u), 2);
    l3_41f620(slot + 2u, rd32(L3.g + 0x0174B360u), 0, e12, e11, rd32(L3.g + 0x026702E0u), 2);
}
static void l3_st10(uint32_t v, int fl) {                   /* 0x42BD50 -> 0x41FC30 -> 0x424480 */
    const u8 *g = L3.g;
    const uint32_t six = ((v >> 16) & 0x0Fu) + (fl ? l3_r8(0x01934754u) : 0u);
    const uint32_t slot = rd32(g + 0x0174B3A0u + 4u * six), src = rd32(g + 0x0174B438u + 4u * (v & 0x0Fu)), kind = (v >> 4) & 0xFFu;
    uint32_t arg;
    if (kind == 4) arg = 2; else if (kind == 1) arg = 1; else if (kind == 0) arg = 0; else return;
    l3_424480(arg, slot, (kind == 4 && src == 0x3Cu) ? 0x01AF1A10u : 0x01AF1160u + ((uint32_t)(((uint64_t)src * 0xAAAAAAABu) >> 33) << 6));
}
static int l3_rom_ok;
static uint32_t l3_div255[256];
static int l3_div255_ok;
static void l3_init_luts(const u8 *g) {
    if (!l3_div255_ok) {
        for (unsigned i = 0; i < 256u; i++) {
            const float x = (float)((double)i / 255.0);
            memcpy(&l3_div255[i], &x, 4);
        }
        l3_div255_ok = 1;
    }
    static const uint32_t t1[3][2] = {{0,2},{1,0},{2,1}};
    static const uint32_t t2[6][2] = {{0,1},{1,2},{2,2},{3,2},{4,2},{5,2}};
    static const uint32_t t3[10][2] = {{0,0},{1,1},{9,2},{3,3},{4,4},{5,5},{6,6},{7,7},{8,8},{2,9}};
    int ok = 1;
    for (unsigned i = 0; i < 3u && ok; i++) if (rd32(g + 0x0174BC40u + 8u * i) != t1[i][0] || rd32(g + 0x0174BC44u + 8u * i) != t1[i][1]) ok = 0;
    for (unsigned i = 0; i < 6u && ok; i++) if (rd32(g + 0x0174BC58u + 8u * i) != t2[i][0] || rd32(g + 0x0174BC5Cu + 8u * i) != t2[i][1]) ok = 0;
    for (unsigned i = 0; i < 10u && ok; i++) if (rd32(g + 0x0174BBF0u + 8u * i) != t3[i][0] || rd32(g + 0x0174BBF4u + 8u * i) != t3[i][1]) ok = 0;
    l3_rom_ok = ok;
}
static uint32_t l3_map(uint32_t tab, unsigned n, uint32_t k) { for (unsigned i = 0; i < n; i++) if (rd32(L3.g + tab + 8u * i) == k) return rd32(L3.g + tab + 4u + 8u * i); return 0; }
static inline __attribute__((always_inline)) uint32_t l3_map_bc40(uint32_t k) {
    if (__builtin_expect(l3_rom_ok, 1)) { static const uint8_t m[3] = {2, 0, 1}; return k < 3u ? m[k] : 0u; }
    return l3_map(0x0174BC40u, 3, k);
}
static inline __attribute__((always_inline)) uint32_t l3_map_bc58(uint32_t k) {
    if (__builtin_expect(l3_rom_ok, 1)) return k == 0u ? 1u : (k < 6u ? 2u : 0u);
    return l3_map(0x0174BC58u, 6, k);
}
static inline __attribute__((always_inline)) uint32_t l3_map_bbf0(uint32_t k) {
    if (__builtin_expect(l3_rom_ok, 1)) { static const uint8_t m[10] = {0, 1, 9, 3, 4, 5, 6, 7, 8, 2}; return k < 10u ? m[k] : 0u; }
    return l3_map(0x0174BBF0u, 10, k);
}
/* 0x41FA60 on a material record {w = texture wrapper, k1m, k2m, k3m, k4m, ti = second-texture index} with the stage argument (cdw_41fa60 -> the wrapper's
 * 0x867540, then 0x4243F0); shared by state 8 below and by lst_fa (sa2v_lstfa.inc: the game's 0x41FA60 for every caller). Returns 0, or the return address
 * of the second 0x41B1F0 call when bit 4 of [0x1AF1960] changed (the caller makes the pair: l3_41b1f0_pair), with [0x1A5579C] as read before in *old79c. */
static inline __attribute__((always_inline)) uint32_t l3_fa(uint32_t w, uint32_t k1m, uint32_t k2m, uint32_t k3m, uint32_t k4m, uint32_t ti, uint32_t arg, uint32_t *old79c) {
    const u8 *g = L3.g;
    const uint8_t ov = rd8(g + 0x01A557A4u);
    const uint32_t k1 = (ov & 1) ? rd32(g + 0x01A557A8u) : k1m, k2 = (ov & 2) ? rd32(g + 0x01A557ACu) : k2m;
    const uint32_t k3 = (ov & 4) ? rd32(g + 0x01A557B0u) : k3m, k4 = (ov & 8) ? rd32(g + 0x01A557B4u) : k4m;
    const uint32_t rs = rd32(g + 0x01A557BCu);
    const uint32_t sv0 = l3_map_bc58(k3), sv1 = l3_map_bc58(k4);
    uint32_t sv3, sv4, sv6;
    if ((int32_t)arg > 1) { sv3 = 3u; sv4 = 3u; sv6 = 0u; l3_w32(rs + 0x62Cu, 3); l3_w32(rs + 0x638u, 0); l3_w32(rs + 0x630u, 3); }
    else { sv3 = l3_map_bc40(k1); sv4 = l3_map_bc40(k2); sv6 = l3_r32(rs + 0x638u); l3_w32(rs + 0x62Cu, sv3); l3_w32(rs + 0x630u, sv4); }
    l3_w32(rs + 0x620u, sv0); l3_w32(rs + 0x624u, sv1); l3_w32(rs + 0x63Cu, w);
    const uint32_t sv[7] = { sv0, sv1, l3_r32(rs + 0x628u), sv3, sv4, l3_r32(rs + 0x634u), sv6 };
    l3_867540(1, arg, w, sv);
    const uint32_t o = l3_r32(0x01AF1960u);
    *old79c = rd32(g + 0x01A5579Cu);
    if (ti == 0xFFFFFFFFu) {
        const uint32_t n = o & ~4u;
        l3_w32(0x01AF1960u, n);
        return o != n ? 0x0041FBECu : 0u;
    }
    const uint32_t tl = rd32(g + 0x01A55790u), t2 = tl ? rd32(g + tl + 4u * ti) : 0u;   /* 0x4243F0 */
    uint32_t n = o;
    if (t2) { static const uint32_t s2[7] = {2, 2, 2, 2, 2, 2, 0}; l3_867540(1, 1, t2, s2); n = l3_r32(0x01AF1960u) | 4u; }
    else n &= ~4u;
    l3_w32(0x01AF1960u, n);
    return o != n ? (tl ? 0x0041FB82u : 0x0041FBBDu) : 0u;
}
static void l3_st8(uint32_t v) {                            /* cdw_texture -> cdw_41fa60 -> 0x867540, 0x4243F0 */
    const u8 *g = L3.g;
    const uint32_t a = (v >> 13) & 3u, k2m = (v >> 16) & 3u, k1m = (v >> 18) & 3u, idx = v & 0x1FFFu;
    const uint32_t ent = rd32(g + rd32(g + rd32(g + 0x02670544u) + 0x20u)) + 12u * idx, tex = rd32(g + ent + 8u);
    const uint32_t tx = rd32(g + tex + 0x0Cu), f = rd32(g + tx + 0x1Cu), w = rd32(g + tx + 0x20u);
    const uint32_t ti = (f & 0x8000u) ? rd32(g + tex + 8u) : 0xFFFFFFFFu;
    l3_w32(0x01A55840u, tx + 4u); l3_w32(0x01934880u, ti);
    l3_w32(0x01934874u, 1); l3_w32(0x01934878u, 1); l3_w32(0x01934868u, w); l3_w32(0x01934870u, k2m); l3_w32(0x0193486Cu, k1m);
    l3_w32(0x0193487Cu, (f >> 31) ? 1u : 0u);
    uint32_t old79c;
    const uint32_t ret2 = l3_fa(w, k1m, k2m, 1u, 1u, ti, rd32(g + 0x0174B310u + 4u * a), &old79c);   /* 0x41FA60 on the material record 0x1934868 */
    if (ret2) l3_41b1f0_pair(old79c, ret2);
}
static void l3_st9(uint32_t v, uint32_t diff, uint32_t ms, uint32_t off) {   /* cdw_cb9 (+ the flag-set register offset) */
    const u8 *g = L3.g;
    const uint32_t reg = ((v >> 12) & 0x0Fu) + off, k = rd32(g + 0x0174B3A0u + 4u * ((v >> 8) & 0x0Fu));
    const int ff = rd32(g + 0x0174B3C4u + 4u * ((v >> 4) & 0x0Fu)) == 0xFFu;
    uint32_t c[4]; c[0] = rd32(g + (ff ? 0x0104DD30u : 0x008AF004u));
    if (ff) { c[1] = diff; c[2] = L3.nms - (ms - L3.ms0) / 16u; c[3] = ms; } else { c[1] = 0x0042BDF5u; c[2] = v; c[3] = diff; }
    l3_consts(1, reg, c, 1);
    if (k != 0xFFu) {
        const uint32_t rs = rd32(g + 0x01A557BCu);
        l3_w32(rs + 4u * reg + 0x5E8u, k);
        l3_consts_mem(0, 4u * reg + 0xA0u, rs + (k << 6) + 0x3E8u, 4);
    }
}
static void l3_st5(uint32_t v) {                            /* cdw_ambient (all three branches) -> 0x41F4E0 slot 0 */
    u8 *const g = L3.g;
    const int p24 = L3.p24;
    const double k = L3.amb_k;
    uint32_t c = (v >> 24) | (((v >> 16) & 0xFFu) << 8) | (((v >> 8) & 0xFFu) << 16) | ((v & 0xFFu) << 24);
    if (__builtin_expect(L3.live, 1)) wr32(g + 0x01934740u, c);
    else { l3_w8(0x01934740u, v >> 24); l3_w8(0x01934743u, v); l3_w8(0x01934741u, v >> 16); l3_w8(0x01934742u, v >> 8); }
    const uint8_t al = rd8(g + 0x025F02D8u);
    const int k255 = L3.k255;
    if (al & 0x30u) {
        float in[4];
        const int clamp_mem = (al & 0x10u) != 0;            /* 0x42DA00 clamps the floats at 0x25EFFD0 in place */
        if (clamp_mem) for (int i = 0; i < 4; i++) { const uint32_t b = l3_r32(0x025EFFD0u + 4u * i); memcpy(&in[i], &b, 4); }
        else {
            const uint8_t ord[4] = {(uint8_t)v, (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8)};   /* S[3], S[0], S[1], S[2] */
            for (int i = 0; i < 4; i++) {
                float q;
                if (__builtin_expect(k255, 1)) memcpy(&q, &l3_div255[ord[i]], 4);
                else q = (float)CDWA_R((double)(int32_t)ord[i] / k);
                const uint32_t b = l3_r32(0x025EFFD0u + 4u * i); float m; memcpy(&m, &b, 4);
                const double sum = (double)m + (double)q;
                in[i] = (float)(p24 ? cdwa_r24(sum) : sum);
            }
        }
        const float zero = cdwa_ldf(g + 0x008AF004u);
        static const uint32_t pos[4] = {3, 0, 1, 2};
        uint8_t D[4] = {0, 0, 0, 0};
        for (int i = 0; i < 4; i++) {
            uint32_t b; float x;
            if (1.0f < in[i]) b = 0x3F800000u; else if (0.0f > in[i]) b = cdwa_quiet(cdwa_fbits(zero)); else b = cdwa_quiet(cdwa_fbits(in[i]));
            if (clamp_mem) l3_w32(0x025EFFD0u + 4u * (uint32_t)i, b);
            memcpy(&x, &b, 4);
            D[pos[i]] = (uint8_t)(cdwa_fist_trunc(CDWA_R((double)x * k)) & 0xFFu);
        }
        c = (uint32_t)D[0] | ((uint32_t)D[1] << 8) | ((uint32_t)D[2] << 16) | ((uint32_t)D[3] << 24);
    }
    uint32_t fl4[4];
    if (__builtin_expect(k255, 1)) {
        fl4[0] = l3_div255[c & 0xFFu];
        fl4[1] = l3_div255[(c >> 8) & 0xFFu];
        fl4[2] = l3_div255[(c >> 16) & 0xFFu];
        fl4[3] = l3_div255[c >> 24];
    } else {
        for (int i = 0; i < 4; i++) { const double q = (double)((c >> (8 * i)) & 0xFFu) / k; const float x = (float)(p24 ? cdwa_r24(q) : q); memcpy(&fl4[i], &x, 4); }
    }
    const uint32_t rs = rd32(g + 0x01A557BCu);
    if (__builtin_expect(L3.live, 1)) memcpy(g + rs + 0x308u, fl4, 16);
    else for (uint32_t i = 0; i < 4; i++) l3_w32(rs + 0x308u + 4u * i, fl4[i]);
    l3_consts(0, 0x42u, fl4, 1);
}
static void l3_st4(uint32_t v) {                            /* cdw_blend -> 0x420480 */
    l3_w32(0x019346D8u, v);
    l3_869070(7, ((v >> 14) & 3u) == 1u);
    l3_869070(8, l3_map_bbf0((v >> 11) & 7u));
    l3_869070(9, l3_map_bbf0((v >> 8) & 7u));
}
static void l3_st2(uint32_t v, uint32_t diff, int fl) {     /* 0x42B7E0 (cdw_lighting; flag-set branch by disassembly) */
    const u8 *g = L3.g;
    if (diff & 0x1903u) {
        const uint32_t cnt = v & 3u;
        if (fl) {
            const uint32_t b3 = l3_r8(0x01934753u), b6 = l3_r8(0x01934756u);
            l3_w8(0x01934750u, cnt); l3_w8(0x01934759u, b3 + b6 + cnt);
            for (uint32_t i = 0; i < cnt; i++) l3_42b780(v, i + b3);
        } else for (uint32_t i = 0; i < cnt; i++) l3_42b780(v, i);
    }
    if (diff & 0xF0u) {
        const uint32_t bl = (v >> 4) & 0x0Fu;
        uint32_t n = bl;
        if (fl) { n = (l3_r8(0x01934754u) + l3_r8(0x01934757u) + bl) & 0xFFu; l3_w8(0x0193475Au, n); l3_w8(0x01934751u, bl); }
        const float f = (float)(int32_t)n; uint32_t c[4]; memcpy(&c[0], &f, 4); c[1] = 0x0042BDF5u; c[2] = v; c[3] = diff;
        l3_consts(0, 155u, c, 1);
        if (fl) {
            const uint32_t b4 = l3_r8(0x01934754u), b7 = l3_r8(0x01934757u);
            if (b7 && rd32(g + 0x01A55828u) == 0x00495D80u) {   /* 0x495D80(b4 + bl) */
                const int32_t nm = (int16_t)rd16(g + 0x01A5A3F0u);
                uint32_t slot = (b4 + bl) & 0xFFu;
                for (int32_t i = 0; i < nm; i++, slot = (slot + 1u) & 0xFFu) {
                    const uint32_t src = (uint32_t)(int32_t)(int16_t)rd16(g + 0x017144F4u + 2u * (uint32_t)i);
                    l3_424480(0, slot, 0x01AF1160u + ((uint32_t)(((uint64_t)src * 0xAAAAAAABu) >> 33) << 6));
                }
            }
        }
        l3_w32(0x0193473Cu, 0xFFFFFFFFu);
    }
    if (fl) {
        if (diff & 0xF0000u) { const uint32_t al = (v >> 16) & 0x0Fu; l3_w8(0x01934752u, al); l3_w8(0x0193475Bu, l3_r8(0x01934755u) + l3_r8(0x01934758u) + al); l3_w32(0x01934738u, 0xFFFFFFFFu); }
        if ((diff & 0xF00F3u) && l3_r8(0x01934758u) && rd32(g + 0x01A5582Cu) == 0x00495E00u) {   /* 0x495E00(b5 + ((v >> 16) & 15)) */
            const int32_t nm = (int16_t)rd16(g + 0x01A5A3F0u);
            const uint32_t rs = rd32(g + 0x01A557BCu);
            uint32_t r = (l3_r8(0x01934755u) + ((v >> 16) & 0x0Fu)) & 0xFFu, k = (l3_r8(0x01934754u) + l3_r8(0x01934751u)) & 0xFFu;
            for (int32_t i = 0; i < nm; i++, r = (r + 1u) & 0xFFu, k = (k + 1u) & 0xFFu) {
                const uint32_t c[4] = {0x3F800000u, 0x0042BA3Eu, (uint32_t)i, 0x0193471Cu};
                l3_consts(1, r, c, 1);
                if (k != 0xFFu) { l3_w32(rs + 4u * r + 0x5E8u, k); l3_consts_mem(0, 4u * r + 0xA0u, rs + (k << 6) + 0x3E8u, 4); }
            }
        }
    } else if (diff & 0xF0000u) l3_w32(0x01934738u, 0xFFFFFFFFu);
}
/* the memory-only handlers 0, 1, 6, 7 (cdw_handler_native), through the accessors */
static inline __attribute__((always_inline)) void l3_mem_handler(uint32_t st, uint32_t v) {
    const u8 *g = L3.g;
    switch (st) {
    case 0: {
        const uint32_t idx = rd32(g + 0x0174B368u + 4u * ((v >> 16) & 0xFFu)), k = (idx * 5u - 0x2Du) * 2u * 2u;
        l3_w32(0x0174F608u + k, idx); l3_w32(0x0174F60Cu + k, rd32(g + 0x0174B3E8u + 4u * ((v >> 12) & 0xFu)));
        l3_w32(0x0174F604u + k, 0); l3_w32(0x0174F610u + k, rd32(g + 0x0174B40Cu + 4u * ((v >> 8) & 0xFu)));
        l3_w8(0x0174F614u + k, v);
        break;
    }
    case 1:
        for (uint32_t a = 0x0174F5D0u; a <= 0x0174F5FCu; a += 4) l3_w32(a, 0);
        l3_w32(0x0174F5D0u, (v >> 2) & 3u); l3_w32(0x0174F5D4u, (v >> 4) & 3u); l3_w32(0x0174F5D8u, (v >> 6) & 3u); l3_w32(0x0174F5E0u, (v >> 10) & 3u);
        l3_w8(0x0174F818u, 1);
        break;
    case 6: l3_w8(0x01934744u, v >> 24); l3_w8(0x01934745u, v >> 16); l3_w8(0x01934746u, v >> 8); l3_w8(0x01934747u, v); break;
    case 7: l3_w8(0x01934748u, v >> 24); l3_w8(0x01934749u, v >> 16); l3_w8(0x0193474Au, v >> 8); l3_w8(0x0193474Bu, v); break;
    default: break;
    }
}
/* the state list of one mesh set (0x42BDB0's loop): fast single-pass live path (no double walk via l3_set_ok!) */
static __attribute__((noinline, hot)) void l3_list_live(uint32_t ms) {
    u8 *const g = L3.g;
    u8 *const ca_base = g + 0x019346E8u;
    u8 *const fa_base = g + 0x01934714u;
    uint32_t ents = rd32(g + ms), cnt = rd32(g + ms + 4u);
    const int fl = (L3.flag & 0x80000u) != 0;
    for (; (int32_t)cnt > 0; cnt--, ents += 8u) {
        const uint32_t st = rd8(g + ents), v = rd32(g + ents + 4u);
        if (st == 8u && (((v >> 13) & 3u) == 0u)) sa2v_cdw_st8_addr = ents + 4u;
        u8 *const cap = ca_base + 4u * st, *const fap = fa_base + 4u * st;
        const uint32_t diff = (rd32(cap) ^ v) | rd32(fap);
        if (!diff) continue;
        wr32(cap, v); wr32(fap, 0);
        if (__builtin_expect(st == 3u || st > 10u, 0)) {
            const uint32_t fa = 0x01934714u + 4u * st;
            sa2v_ln3_n[L3N_SETS_STOCK]++;
            regs *r = L3.r;
            const uint32_t h = rd32(g + 0x0174B334u + 4u * st);
            r->eax = h; r->ecx = st; r->edx = v; r->ebx = cnt; r->esi = ents; r->edi = fa;
            wr32(g + L3.esp - 4u, diff); wr32(g + L3.esp - 8u, v);
            icall((u8 *)L3.s, g, r, L3.esp - 8u, 0x0042BDF5u, h, CDW_SELF);
            continue;
        }
#if !defined(__arm__)
        { extern uint32_t sa2v_lf_redund[11][3]; extern uint32_t sa2v_lf_lastv[11];
          const uint32_t ca = 0x019346E8u + 4u * st, fa = 0x01934714u + 4u * st;
          if (st < 11u) { sa2v_lf_redund[st][0]++; if (sa2v_lf_lastv[st] == v) { sa2v_lf_redund[st][1]++; if (!(rd32(g + ca) ^ v) || (rd32(g + ca) == v && diff == rd32(g + fa))) sa2v_lf_redund[st][2]++; } sa2v_lf_lastv[st] = v; } }
#endif
        NLT_T0();
        switch (st) {
        case 0: case 1: case 6: case 7: l3_mem_handler(st, v); break;
        case 2: l3_st2(v, diff, fl); break;
        case 4: l3_st4(v); break;
        case 5: l3_st5(v); break;
        case 8: l3_st8(v); break;
        case 9: l3_st9(v, diff, ms, fl ? rd8(g + 0x01934755u) : 0u); break;
        case 10: l3_st10(v, fl); break;
        default: break;
        }
        NLT_T1(st == 8u ? NLT_ST8 : st == 10u ? NLT_ST10 : (st == 2u || st == 5u || st == 9u) ? NLT_ST259 : NLT_STX);
    }
}
static void l3_list(uint32_t ms) {
    const u8 *g = L3.g;
    uint32_t ents = rd32(g + ms), cnt = rd32(g + ms + 4u);
    const int fl = (L3.flag & 0x80000u) != 0;
    for (; (int32_t)cnt > 0; cnt--, ents += 8u) {
        const uint32_t st = rd8(g + ents), v = rd32(g + ents + 4u);
        if (st == 8u && (((v >> 13) & 3u) == 0u)) sa2v_cdw_st8_addr = ents + 4u;
        const uint32_t ca = 0x019346E8u + 4u * st, fa = 0x01934714u + 4u * st;
        const uint32_t diff = (l3_r32(ca) ^ v) | l3_r32(fa);
        if (!diff) continue;
        l3_w32(ca, v); l3_w32(fa, 0);
#if !defined(__arm__)
        { extern uint32_t sa2v_lf_redund[11][3]; extern uint32_t sa2v_lf_lastv[11];   /* land-elim census: re-applications of an unchanged value */
          if (st < 11u) { sa2v_lf_redund[st][0]++; if (sa2v_lf_lastv[st] == v) { sa2v_lf_redund[st][1]++; if (!(l3_r32(ca) ^ v) || (l3_r32(ca) == v && diff == l3_r32(fa))) sa2v_lf_redund[st][2]++; } sa2v_lf_lastv[st] = v; } }
#endif
        NLT_T0();   /* nl_time: per state type (sa2v_nltime.h NLT_ST*) */
        switch (st) {
        case 0: case 1: case 6: case 7: l3_mem_handler(st, v); break;
        case 2: l3_st2(v, diff, fl); break;
        case 4: l3_st4(v); break;
        case 5: l3_st5(v); break;
        case 8: l3_st8(v); break;
        case 9: l3_st9(v, diff, ms, fl ? l3_r8(0x01934755u) : 0u); break;
        case 10: l3_st10(v, fl); break;
        default: break;                                   /* excluded by l3_set_ok */
        }
        NLT_T1(st == 8u ? NLT_ST8 : st == 10u ? NLT_ST10 : (st == 2u || st == 5u || st == 9u) ? NLT_ST259 : NLT_STX);
    }
}
static int l3_set_ok(uint32_t ms) {                      /* every state type handled */
    const u8 *g = L3.g;
    uint32_t ents = rd32(g + ms), cnt = rd32(g + ms + 4u);
    for (; (int32_t)cnt > 0; cnt--, ents += 8u) { const uint32_t st = rd8(g + ents); if (st == 3u || st > 10u) return 0; }
    return 1;
}
/* the per-model preconditions; 0 = refused (reason bits in L3.why) */
static int l3_model_ok(u8 *g) {
    /* Wave 13: per-frame-pass fast cache for invariant vtables/handlers (still checks mutable hooks 0x01A5580C..2C every call!) */
    static uint32_t s_ok_pass; static sa2v_rt *s_ok_rt; static sa2v_d3d9 *s_ok_d; static int s_ok_valid;
    const uint32_t pass = rd32(g + 0x0174B03Cu);
    if (__builtin_expect(s_ok_valid && s_ok_pass == pass && !cdw_nolight && !cdw_noamb && !sa2v_glue_clock &&
        (sa2v_chunkdraw_mode & (CDW_GC | CDW_DIRECT)) == (CDW_GC | CDW_DIRECT) &&
        s_ok_rt && !(s_ok_rt->trapped | s_ok_rt->trace) && s_ok_d, 1)) {
        const uint32_t f28 = rd32(g + 0x01A55828u), f2c = rd32(g + 0x01A5582Cu);
        if ((rd32(g + 0x01A5580Cu) | rd32(g + 0x01A55810u) | rd32(g + 0x01A55814u) | rd32(g + 0x01A55818u) |
             rd32(g + 0x01A5581Cu) | rd32(g + 0x01A55820u) | rd32(g + 0x01A55824u)) == 0u &&
            (!f28 || f28 == 0x00495D80u) && (!f2c || f2c == 0x00495E00u)) {
            L3.why = 0; L3.rt = s_ok_rt; L3.d = s_ok_d;
            sa2v_lfa_owner = sa2v_self_tp();
            return 1;
        }
    }
    static const uint32_t hva[11] = {0x42BBE0u, 0x42B700u, 0x42B7E0u, 0, 0x42BBB0u, 0x42BA60u, 0x42BB50u, 0x42BB80u, 0x42BC40u, 0x42BC70u, 0x42BD50u};
    uint32_t why = 0;
    if ((sa2v_chunkdraw_mode & (CDW_GC | CDW_DIRECT)) != (CDW_GC | CDW_DIRECT) || cdw_nolight || cdw_noamb) why |= 1;
    for (int st = 0; st < 11; st++) if (hva[st] && rd32(g + 0x0174B334u + 4u * (uint32_t)st) != hva[st]) why |= 2;
    if (!cdw_dev_is(g, 0xF8u, 0x00866E80u) || !cdw_dev_is(g, 0xF0u, 0x00866DE0u) || !cdw_dev_is(g, 0xF4u, 0x00866E30u) ||
        !cdw_dev_is(g, 0xECu, 0x00867540u) || !cdw_dev_is(g, 0x5Cu, 0x00869070u) || !cdw_dev_is(g, 0x40u, 0x00867FB0u)) why |= 4;
    for (uint32_t a = 0x01A5580Cu; a < 0x01A55828u; a += 4) if (rd32(g + a)) why |= 8;
    { const uint32_t f28 = rd32(g + 0x01A55828u), f2c = rd32(g + 0x01A5582Cu);
      if ((f28 && f28 != 0x00495D80u) || (f2c && f2c != 0x00495E00u)) why |= 8; }
    if (!rd32(g + 0x0174C1E4u) || !rd32(g + 0x0174C1D0u) || !rd32(g + 0x0174C1CCu) || !rd32(g + 0x0174C1C0u)) why |= 16;
    /* the front end's direct-call conditions (as cdw_fe_call: chunkdraw bit 4096) */
    sa2v_rt *rt = cdw_rt;
    if (!rt) { rt = sa2v_rt_current();
#if defined(CDW_RESEARCH) || defined(CDW_CAPTURE_HOSTRT)
               if (!rt) { extern sa2v_rt *g_rtp; rt = g_rtp; }
#endif
             }
#if !defined(__arm__)
    if (!rt) rt = cdw_rt_of();   /* host harness (ne_glue): the runtime outside COM calls via SA2V_CG_HOSTRT, as chunkdraw's other direct paths */
#endif
    sa2v_com *c = rt ? (sa2v_com *)rt->com : NULL;
    sa2v_d3d9 *d = c ? (sa2v_d3d9 *)c->d3d9 : NULL;
    if (!d || (rt->trapped | rt->trace) || sa2v_glue_clock) why |= 32;
    else if (rt->hooks.rt_enter) {   /* own-core mode: the five methods must be unlocked-eligible (as their COM route) */
        const int ty = d->ty[SA2V_T_DEVICE];
        static const uint16_t vo[8] = {0xE4u, 0x114u, 0x104u, 0x178u, 0x1B4u, 0x190u, 0x15Cu, 0x144u};
        if (sa2v_com_unlocked_off || ty < 0 || c->after[ty]) why |= 64;
        else for (int i = 0; i < 8; i++) if (!c->unlocked_ok[ty][vo[i] >> 2]) why |= 64;
    }
    L3.why = why; L3.rt = rt; L3.d = d;
    if (__builtin_expect(!l3_div255_ok, 0)) l3_init_luts(g);
    sa2v_lfa_owner = sa2v_self_tp();   /* lst_fa (sa2v_lstfa.inc): the thread whose context L3 is */
    s_ok_valid = (why == 0);
    if (s_ok_valid) { s_ok_pass = pass; s_ok_rt = rt; s_ok_d = d; }
    return why == 0;
}
/* the model entry (cdw_42bed0, after its 80000h cache reset): live (mode 1) or verify (mode 2 / the host comparator) */
static void l3_model_begin(u8 *s, u8 *g, uint32_t model, int live) {
    (void)model;
    L3.g = g; L3.s = s; L3.live = live; L3.flag = rd32(g + 0x025F02D8u);
    { uint16_t cw; memcpy(&cw, s + N_CW, 2); L3.p24 = (cw & 0x300u) == 0; }
    memcpy(&L3.amb_k, g + 0x00905028u, 8);
    L3.k255 = (L3.amb_k == 255.0) && l3_div255_ok;
    l3_fcq = 0;
    if (__builtin_expect(sa2v_ln3_fc != 0, 0) && live) { l3_fcq = sa2v_d3d9_fe_quiet(); if (!l3_fcq) sa2v_ln3_fc_n[3]++; }
    if (__builtin_expect(!live, 0)) {
        L3.gen++;
        if (!L3.gen) { memset(L3.og, 0, sizeof L3.og); L3.gen = 1; }
        SA2V_DLO_FLUSH(__LINE__);   /* dl_obj: live mode lets R_DRAW_S_MTX expand matrices on Core 2; overlapping writes flush via SA2V_DLO_FLUSH_OV */
        if (L3.d) { l3_P = L3.d->st; L3.P = &l3_P; }
    }
}
static inline void l3_pass(u8 *g, uint32_t model, int pass) { L3.ms0 = rd32(g + model + 8u + 4u * (uint32_t)pass); L3.nms = rd16(g + model + 0x10u + 2u * (uint32_t)pass); }
/* the verify compare after the stock set (mode 2): every field but the stream / declaration */
/* verify (mode 2): the pass-mode step 0x42C030 / 0x42C0A0 / 0x42C170 runs after the state list and before the draw, as stock code in every mode; it sets the Z-write,
 * alpha-test and Z-function render states (14, 15, 23). The prediction only holds what the native LIST would set, so every set whose mode step changed one of them was
 * counted as a mismatch (DL 2,509 land sets + 2,271 object sets of 122,871; NATIVE_LAND.md s.9.4 "verify-mode artefact"). The mode step's own changes are now carried into
 * the prediction: l3_mode_pre before it, l3_mode_post after it. */
static uint32_t l3_mode_rs[SA2V_GFX_RS];
static void l3_mode_pre(void) { if (L3.d) memcpy(l3_mode_rs, L3.d->st.rs, sizeof l3_mode_rs); }
static void l3_mode_post(void) { if (!L3.d || !L3.P) return; for (unsigned i = 0; i < SA2V_GFX_RS; i++) if (L3.d->st.rs[i] != l3_mode_rs[i]) { L3.P->rs[i] = L3.d->st.rs[i]; sa2v_ln3_modesync++; } }
static void l3_verify_draw(void) {
    const sa2v_gfx_state *a = &L3.d->st, *b = L3.P;
    sa2v_ln3_n[L3N_VDRAWS]++;
    uint32_t bad = 0, k[6];
    bad += k[0] = memcmp(a->rs, b->rs, sizeof a->rs) != 0;
    bad += k[1] = memcmp(a->tex, b->tex, sizeof a->tex) != 0;
    k[2] = 0; for (int i = 0; i < SA2V_GFX_SAMPLERS; i++) k[2] += memcmp(&a->ss[i][1], &b->ss[i][1], 4u * (SA2V_GFX_SS_TYPES - 1u)) != 0;
    bad += k[2];
    bad += k[3] = a->vs != b->vs || a->ps != b->ps;
    bad += k[4] = memcmp(a->vsf, b->vsf, sizeof a->vsf) != 0;
    bad += k[5] = memcmp(a->psf, b->psf, 16u * 224u) != 0;
#ifndef __vita__
    if (k[0]) { static unsigned hist[256], nlog; static int dbg = -1; if (dbg < 0) dbg = getenv("SA2V_LN3_VDBG") != NULL;
        if (dbg) { for (unsigned i = 0; i < 256; i++) if (a->rs[i] != b->rs[i]) { hist[i]++; if (nlog < 12) { nlog++; fprintf(stderr, "LN3VDBG land %d rs[%u] stock %08x predicted %08x (model flag %08x)\n", sa2v_cdw_land > 0, i, a->rs[i], b->rs[i], L3.flag); } }
            if (!(sa2v_ln3_n[L3N_VBAD] & 0x3FFu)) { fprintf(stderr, "LN3VHIST"); for (unsigned i = 0; i < 256; i++) if (hist[i]) fprintf(stderr, " rs%u:%u", i, hist[i]); fprintf(stderr, "\n"); } } }
#endif
    if (bad) { sa2v_ln3_n[L3N_VBAD]++; sa2v_ln3_n[L3N_VFIELDS] += bad;
        if (sa2v_cdw_land <= 0) { extern uint32_t sa2v_ln3_objv[8]; for (int i = 0; i < 6; i++) sa2v_ln3_objv[i] += k[i] != 0; sa2v_ln3_objv[6]++;   /* ln3_obj: which part, and the first differing VS register */
            if (k[4] && !sa2v_ln3_objv[7]) for (unsigned r = 0; r < 256; r++) if (memcmp(a->vsf[r], b->vsf[r], 16)) { sa2v_ln3_objv[7] = 0x100u | r; break; } } }
}
/* M4 (land_nat3=3): the device wrapper's 0x867FB0 non-indexed draw (cdw_draw_vb) straight into the FE bodies: stream
 * source 0 and declaration with the wrapper's caches [dev+64h] / [dev+60h], then DrawPrimitive. The handles are resolved
 * first: one the COM method would refuse sends the whole draw the stock way, before any side effect (0). */
static struct { uint32_t gen, p; uint32_t id; } l3_vbc[1024], l3_declc[32];
static int l3_draw_vb(u8 *g, uint32_t dev, uint32_t a1, uint32_t fmt, uint32_t vbp, uint32_t stride, int32_t pc, uint32_t a3) {
    sa2v_d3d9 *d = L3.d;
    const uint32_t gen = d->res_gen;
    const uint32_t cache = rd8(g + dev + 0x374u);
    const int sv = !(cache && rd32(g + dev + 0x64u) == vbp);
    const uint32_t decl = a1 ? rd32(g + a1 + 0x1Cu) : 0u;
    const int sd = !a1 || !(cache && rd32(g + dev + 0x60u) == decl);
    int64_t vid = 0, did = 0;
    if (sv) {
        const unsigned sl = ((vbp >> 4) * 2654435761u) >> 22;
        if (__builtin_expect(vbp && l3_vbc[sl].p == vbp && l3_vbc[sl].gen == gen, 1)) vid = (int64_t)l3_vbc[sl].id;
        else {
            if ((vid = sa2v_d3d9_fe_vb_id(d, vbp)) < 0) { sa2v_ln3_n[L3N_DSTOCK]++; return 0; }
            if (vbp) { l3_vbc[sl].p = vbp; l3_vbc[sl].gen = gen; l3_vbc[sl].id = (uint32_t)vid; }
        }
    }
    if (sd) {
        const unsigned sl = ((decl >> 4) * 2654435761u) >> 27;
        if (__builtin_expect(decl && l3_declc[sl].p == decl && l3_declc[sl].gen == gen, 1)) did = (int64_t)l3_declc[sl].id;
        else {
            if ((did = sa2v_d3d9_fe_decl_id(d, decl)) < 0) { sa2v_ln3_n[L3N_DSTOCK]++; return 0; }
            if (decl) { l3_declc[sl].p = decl; l3_declc[sl].gen = gen; l3_declc[sl].id = (uint32_t)did; }
        }
    }
    if (sv) sa2v_d3d9_fe_set_stream_id(d, 0, (uint32_t)vid, 0, stride);
    wr32(g + dev + 0x64u, vbp);
    if (sd) sa2v_d3d9_fe_set_decl_id(d, (uint32_t)did);
    wr32(g + dev + 0x60u, decl);
    const uint32_t prim = rd32(g + rd32(g + 0x0174C1D4u) + 8u * fmt + 4u);
    /* CDW_CULL (sa2v_cull.h; mdraw 12-12: no longer turns M4 off): the same exact test as cdw_draw_vb's COM route, after
     * the stream / declaration are bound; a proved-invisible draw enters the FE body armed, which skips it */
    extern void (*sa2v_d3d9_lbk_tap)(int, const sa2v_gfx_state *, const sa2v_gfx_draw *) __attribute__((weak));
    const int tst = __builtin_expect((sa2v_chunkdraw_mode & CDW_CULL) && !d->cull_req && !(&sa2v_d3d9_lbk_tap && sa2v_d3d9_lbk_tap), 0);
    const int cul = tst && sa2v_cull_test(d, prim, a3, (uint32_t)pc);
    const uint64_t ct0 = tst ? sa2v_cull_clock() : 0;
    if (cul) d->cull_req = 1u;
    sa2v_d3d9_fe_draw(L3.rt, d, prim, a3, (uint32_t)pc);
    if (cul) d->cull_req = 0;
    if (tst) sa2v_cull_site(2, cul, ct0);
    sa2v_ln3_n[L3N_DDRAWS]++;
    return 1;
}
/* verify (land_nat3=2): after the stock draw calls, the FE's stream 0 / declaration = what M4 would have bound */
static void l3_draw_check(u8 *g, uint32_t a1, uint32_t vbp, uint32_t stride) {
    sa2v_d3d9 *d = L3.d;
    const int64_t vid = sa2v_d3d9_fe_vb_id(d, vbp), did = sa2v_d3d9_fe_decl_id(d, a1 ? rd32(g + a1 + 0x1Cu) : 0u);
    sa2v_ln3_n[L3N_DCHECK]++;
    if (vid < 0 || did < 0 || d->st.stream[0].vb != (uint32_t)vid || d->st.stream[0].stride != stride || d->st.stream[0].offset != 0 || d->st.decl != (uint32_t)did) sa2v_ln3_n[L3N_DBAD]++;
}
uint32_t sa2v_ln3_objv[8];
void sa2v_ln3_report(void (*sink)(const char *)) {
    char l[520]; const uint32_t *n = sa2v_ln3_n;
    snprintf(l, sizeof l, "LN3 (land_nat3=%d): models %u native %u refused %u (last why %x) | sets %u stock-sets %u | 41B1F0 pairs %u | "
             "texture audit: resolve failures %u, binds not taken %u | verify: compared %u mismatching %u (field groups %u) | "
             "M4 draws direct %u stock %u, draw check %u mismatching %u",
             sa2v_land_nat3, n[L3N_MODELS], n[L3N_NATIVE], n[L3N_REFUSED], L3.why, n[L3N_SETS], n[L3N_SETS_STOCK], n[L3N_41B1F0],
             n[L3N_TEXFAIL], n[L3N_TEXAUDIT], n[L3N_VDRAWS], n[L3N_VBAD], n[L3N_VFIELDS], n[L3N_DDRAWS], n[L3N_DSTOCK], n[L3N_DCHECK], n[L3N_DBAD]);
    sink(l);
    { extern int sa2v_ln3_obj; extern uint32_t sa2v_ln3_objn[2]; if (sa2v_ln3_obj || sa2v_ln3_objn[0]) { snprintf(l, sizeof l, "LN3OBJ ln3_obj %d: GC models outside a land pass %u | verify mismatches there %u: rs %u tex %u sampler %u shader %u VS consts %u PS consts %u (first VS register %d) | verify: mode-step render states carried into the prediction %u",
        sa2v_ln3_obj, sa2v_ln3_objn[0], sa2v_ln3_objv[6], sa2v_ln3_objv[0], sa2v_ln3_objv[1], sa2v_ln3_objv[2], sa2v_ln3_objv[3], sa2v_ln3_objv[4], sa2v_ln3_objv[5], sa2v_ln3_objv[7] ? (int)(sa2v_ln3_objv[7] & 255u) : -1, sa2v_ln3_modesync); sink(l); } }
    snprintf(l, sizeof l, "LN3FC (ln3_fc=%d): uploads %u skipped %u (%u registers) | lists not quiet %u | check ok %u BAD %u",
             sa2v_ln3_fc, sa2v_ln3_fc_n[0], sa2v_ln3_fc_n[1], sa2v_ln3_fc_n[2], sa2v_ln3_fc_n[3], sa2v_ln3_fc_n[4], sa2v_ln3_fc_n[5]);
    sink(l);
}
