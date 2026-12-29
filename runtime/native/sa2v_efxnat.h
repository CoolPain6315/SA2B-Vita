/* sa2v_efxnat.h: exact native of 0x41E650, the Chao-garden "effect vertex vector" draw. Included by sa2v_partnat.c after
 * sa2v_envpart.h (it uses that file's x86c macros, the 0x41C070 capture ep_capture and the verify state ep_*); the generated body
 * is sa2v_efxnat_gen.h (tools/partnat/gen_efx.sh). chao-disp, 2026-11-06 (overnight).
 *
 * Why (VERIFIED, evidence/chaotick-1106-0140 TICKPROF cb tables, build 14): the garden display callback 0x57E060 costs 3.3 ms
 * (Neutral) / 3.6 ms (Hero) per frame for ~22 draws (150 us per draw, 3x the average); the same in Dark (host geometry trace:
 * 0x57E267 draws 4 draws / 643 triangles / 67.8 KB of vertices per frame in all three gardens, byte-identical from frame to frame).
 * 0x41E650 is the translated function behind it (host sampler: the largest translated function of the display pass, 3.9 % of the
 * host samples = 6 % of the display; host probe: 98 % of 0x57E060). It is compiled C++ of an STL vector<Vertex36>: every field
 * access of every vertex recomputes (end - begin) / 36 and range-checks the index (imul 0x38E38E39, 9 checks a vertex, ~190 x86
 * instructions for 36 bytes of copy), and the lifted ARM code of that runs at several ARM instructions per x86 one.
 * Callers: 0x57E262 (the garden sky) and 0x5414C4 (a Chao-garden effect, 10 small draws a frame in Neutral).
 *
 * What: the x86c body (tools/x87sem/x86c: integer registers as C variables, every guest memory access and every call in the guest's
 * order, indirect calls through the runtime dispatcher), the same recipe as env_part (0x491600 / 0x491830). The callees (0x41FDE0,
 * 0x41B1F0, the matrix leaves, 0x426E40, 0x424350, 0x41FA60, 0x424480, 0x4241E0, the device wrapper methods, 0x41C070) are the
 * guest's own, called with the guest's frame and registers.
 *
 * Key: run.cfg efx_nat= (host env SA2V_EFX_NAT), default 0 = the translated function, unchanged.
 *   1  native.
 *   2  verify (hardware and host): for every call the native runs with every 0x41C070 call SUPPRESSED (emulated as the real one
 *      ends: F00 / F04 / F08 / F10 / F14 zeroed, `ret`; each draw's inputs hashed and logged), then the state block, the stack
 *      window, the matrix stack window and its pointer, the globals and the vertex bytes are restored and the TRANSLATED body
 *      runs with the same suppression; the draw hashes and counts, the end registers / SW / CW, the stack and matrix windows, the
 *      globals [1933EF8h, +20h), [174F7E8h], the matrix copy [1AF1160h, +40h) and every vertex byte written are compared; then
 *      everything is restored once more and the translated body runs for real. EFXNAT line at stop: "verify N mism M".
 *   0/1 are identical guest state (live A/B key "efx_nat").
 * Not reproduced (dead after the return, as in the other x86c natives): FOP/FIP, the tag word, the integer flags, the translated
 * code's preemption checks at loop back edges. */
#ifndef SA2V_EFXNAT_H
#define SA2V_EFXNAT_H
gfn tsx_41e650;                 /* the translated body, renamed (CMake sa2v_tsx_gen partnat; host: tools/x87sem/glue/host_tsx.sh) */
gfn sub_41fde0, sub_41b1f0, sub_41fa60, sub_424350, sub_424480, sub_4241e0, sub_427470, sub_427680, sub_4275b0, sub_4274e0,
    sub_426e40, sub_7a7e65, sub_41c070;
int sa2v_efx_nat;               /* run.cfg efx_nat= / host env SA2V_EFX_NAT: 0 off, 1 native, 2 verify */
static struct { uint32_t calls, v, vbad, big, draws, fields; int first; unsigned off; uint32_t vol; uint32_t logged; uint64_t vbytes; } efx_cnt = { 0, 0, 0, 0, 0, 0, -1, 0, 0, 0, 0 };
#define EFX_VB_MAX 0x20000u     /* vertex bytes ahead of the write pointer that are saved / compared (the sky writes ~70 KB a call) */
static u8 efx_vtx[EFX_VB_MAX], efx_vb0[EFX_VB_MAX];
static u8 efx_x0[4 + 0x40], efx_xn[4 + 0x40], efx_xt[4 + 0x40];   /* [174F7E8h] and the 16-dword matrix copy at [1AF1160h] */
#if !defined(__arm__)
#include <mach/mach_time.h>
static uint64_t efx_tns[3], efx_tn[3];   /* host timing of the two paths (mach clock around the call: ~0.05 us of timer cost each) */
static inline uint64_t efx_now(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb); return mach_absolute_time() * tb.numer / tb.denom; }
#endif
static int efx_mut;             /* host mutants (env SA2V_EFX_MUT): see efx_mutate (verify comparators) and efx_copy (fast loop) */
/* ---- fast vertex loops (efx_nat bit 4) ------------------------------------------------------------------------------------
 * The two vertex copy loops of 0x41E650 (L_41EAB7: the whole vector, kind 1; L_41ED14: the vertex range of one group) copy the vector's
 * 36-byte vertices { x y z nx ny nz (float, through the x87: a signalling NaN comes out quiet) | colour (dword, rotated right 8) | u v
 * (float) } to [0x1933EF8] + [0x1933F0C] (cursor += 24h each) and recompute (end - begin) / 36 for a range check before every one of
 * the nine field accesses. The hooks below run the first N-1 vertices of such a loop as a plain copy loop and leave the LAST vertex to
 * the generated code (registers, counters, dead stack cells and the x87 state are then exactly the literal loop's at its exit, because
 * every iteration writes the same cells). Taken only when every index of the N-1 vertices passes the range check (index < count,
 * the guest's unsigned compare), the destination does not overlap anything the loop reads or the frame / globals / the stack, N >= 2;
 * anything else runs the literal loop. Verify (efx_nat=6) compares the result with the translated function on every call. */
/* a float moved by fld / fstp: the x87 quiets a signalling NaN (sets the quiet bit, keeps the payload) */
static inline __attribute__((always_inline)) uint32_t efx_q(uint32_t u) { return ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) ? (u | 0x00400000u) : u; }
static struct { uint64_t a_hit, b_hit, a_rej, b_rej, verts, vc_hit, vc_bake, vc_miss; } efx_f = { 0, 0, 0, 0, 0, 0, 0, 0 };
/* rv1215a: EFXVC static GPU VB cache for byte-identical 0x41E650 draws (e.g. Chao Garden sky 67.8 KB/f -> 0 copy) */
extern uint32_t sa2v_d3d9_lbk_devgen(void) __attribute__((weak));
extern uint32_t sa2v_d3d9_lbk_vb_new(uint32_t bytes) __attribute__((weak));
extern void sa2v_d3d9_lbk_vb_put(uint32_t id, uint32_t off, const void *data, uint32_t n) __attribute__((weak));
extern int sa2v_d3d9_efx_draw_vb(uint32_t vb_id, uint32_t decl_addr, int set_decl, uint32_t prim, uint32_t count, uint32_t nv) __attribute__((weak));
enum { EFXVC_N = 32 };
typedef struct { uint32_t src, nv, vb_id, spot[8]; uint64_t hash; uint8_t state; } efx_vc_t;
static efx_vc_t efx_vc[EFXVC_N];
static uint32_t efx_vc_dg, efx_vc_cur_vb, efx_vc_cur_nv, efx_vc_cur_prim, efx_vc_cur_cnt, efx_vc_cur_w, efx_vc_cur_decl;
static int efx_vc_cur_cached;
static inline uint64_t efx_vc_hash(const u8 *p, uint32_t nbytes) {
    uint64_t h = UINT64_C(14695981039346656037);
    const uint32_t nw = nbytes >> 2;
    for (uint32_t i = 0; i < nw; i++) { h ^= rd32(p + 4u * i); h *= UINT64_C(1099511628211); }
    return h ? h : 1u;
}
static inline void efx_vc_spot(const u8 *p, uint32_t nv, uint32_t out[8]) {
    const uint32_t step = nv > 8u ? (nv - 1u) / 7u : 1u;
    for (uint32_t k = 0; k < 8u; k++) {
        const uint32_t idx = (k == 7u) ? (nv - 1u) : (k * step < nv ? k * step : nv - 1u);
        out[k] = rd32(p + idx * 36u) ^ (rd32(p + idx * 36u + 24u) << 1) ^ rd32(p + idx * 36u + 28u);
    }
}
static int efx_vc_prep_draw(const u8 *g, uint32_t nv, uint32_t *po, uint32_t *co, uint32_t *wo, uint32_t *declo, int *cachedo) {
    if (!sa2v_d3d9_efx_draw_vb || !sa2v_d3d9_lbk_vb_new || !sa2v_d3d9_lbk_vb_put || !sa2v_d3d9_lbk_devgen) return 0;
    const uint32_t gx_tok = rd32(g + 0x01933EFCu);
    const uint32_t f04 = rd32(g + 0x01933F04u);
    if (f04 != nv || nv < 16u || nv > 8192u) return 0;
    uint32_t esi = 0u;
    for (uint32_t k = 0; k < 7u; k++) if (rd32(g + 0x0174BB60u + 8u * k) == gx_tok) { esi = rd32(g + 0x0174BB64u + 8u * k); break; }
    if (esi > 5u) return 0;
    const uint32_t jt = rd32(g + 0x0041C130u + 4u * esi);
    uint32_t cnt = 0u;
    if (jt == 0x0041C0CAu) cnt = nv / 3u;
    else if (jt == 0x0041C0DAu) cnt = nv - 2u;
    else return 0;
    if (!cnt) return 0;
    const uint32_t pt = rd32(g + 0x0174C1D4u);
    if (pt < 0x10000u) return 0;
    const uint32_t d3dp = rd32(g + pt + 8u * esi + 4u);
    if (d3dp != 4u && d3dp != 5u && d3dp != 6u) return 0;
    const uint32_t w = rd32(g + 0x01A557C0u), fmt = rd32(g + 0x0174F7E8u);
    if (w < 0x10000u || fmt < 0x10000u) return 0;
    const uint32_t vt = rd32(g + w);
    if (vt < 0x10000u || rd32(g + vt + 0x54u) != 0x00867D60u) return 0;
    const uint32_t decl = rd32(g + fmt + 0x1Cu);
    if (!decl || rd32(g + fmt + 0x24u) != 36u) return 0;
    *po = d3dp; *co = cnt; *wo = w; *declo = decl;
    *cachedo = g[w + 0x374u] && rd32(g + w + 0x60u) == decl;
    return 1;
}
static void efx_copy(u8 *g, uint32_t src, uint32_t dst, uint32_t n);
static inline void efx_copy_buf(const u8 *src, u8 *dst, uint32_t n) {
    for (uint32_t j = 0; j < n; j++, src += 36, dst += 36) {
        const uint32_t w0 = rd32(src), w1 = rd32(src + 4), w2 = rd32(src + 8),
                       w3 = rd32(src + 12), w4 = rd32(src + 16), w5 = rd32(src + 20),
                       w6 = rd32(src + 24), w7 = rd32(src + 28), w8 = rd32(src + 32);
        wr32(dst, efx_q(w0)); wr32(dst + 4, efx_q(w1)); wr32(dst + 8, efx_q(w2));
        wr32(dst + 12, efx_q(w3)); wr32(dst + 16, efx_q(w4)); wr32(dst + 20, efx_q(w5));
        wr32(dst + 24, (w6 >> 8) | (w6 << 24));
        wr32(dst + 28, efx_q(w7)); wr32(dst + 32, efx_q(w8));
    }
}
static int efx_vc_try(const u8 *g, uint32_t src, uint32_t nv) {
    if (ep_mode || !(sa2v_efx_nat & 4) || nv < 16u || nv > 8192u || !src) return 0;
    uint32_t prim = 0, cnt = 0, w = 0, decl = 0; int cached = 0;
    if (!efx_vc_prep_draw(g, nv, &prim, &cnt, &w, &decl, &cached)) return 0;
    const uint32_t dg = sa2v_d3d9_lbk_devgen();
    if (dg != efx_vc_dg) { memset(efx_vc, 0, sizeof efx_vc); efx_vc_dg = dg; }
    efx_vc_t *e = NULL, *empty = NULL;
    for (unsigned i = 0; i < EFXVC_N; i++) {
        if (efx_vc[i].state && efx_vc[i].src == src && efx_vc[i].nv == nv) { e = &efx_vc[i]; break; }
        if (!efx_vc[i].state && !empty) empty = &efx_vc[i];
    }
    if (!e) {
        if (!empty) return 0;
        empty->src = src; empty->nv = nv; empty->vb_id = 0u;
        empty->hash = efx_vc_hash(g + src, nv * 36u);
        empty->state = 1u;
        efx_f.vc_miss++;
        return 0;
    }
    if (e->state == 3u) return 0;   /* dynamic */
    if (e->state == 2u && e->vb_id) {
        uint32_t sp[8]; efx_vc_spot(g + src, nv, sp);
        if (!memcmp(sp, e->spot, sizeof sp)) {
            efx_vc_cur_vb = e->vb_id; efx_vc_cur_nv = nv; efx_vc_cur_prim = prim; efx_vc_cur_cnt = cnt;
            efx_vc_cur_w = w; efx_vc_cur_decl = decl; efx_vc_cur_cached = cached;
            efx_f.vc_hit++;
            return 1;
        }
        e->state = 3u; efx_f.vc_miss++; return 0;
    }
    const uint64_t h = efx_vc_hash(g + src, nv * 36u);
    if (h != e->hash) { e->state = 3u; efx_f.vc_miss++; return 0; }
    const uint32_t bytes = nv * 36u;
    const uint32_t vbid = sa2v_d3d9_lbk_vb_new(bytes);
    if (!vbid) { e->state = 3u; return 0; }
    u8 *tmp = (u8 *)malloc(bytes);
    if (!tmp) { e->state = 3u; return 0; }
    efx_copy_buf(g + src, tmp, nv);
    sa2v_d3d9_lbk_vb_put(vbid, 0u, tmp, bytes);
    free(tmp);
    e->vb_id = vbid; efx_vc_spot(g + src, nv, e->spot); e->state = 2u; efx_f.vc_bake++;
    efx_vc_cur_vb = vbid; efx_vc_cur_nv = nv; efx_vc_cur_prim = prim; efx_vc_cur_cnt = cnt;
    efx_vc_cur_w = w; efx_vc_cur_decl = decl; efx_vc_cur_cached = cached;
    efx_f.vc_hit++;
    return 1;
}
static inline __attribute__((always_inline)) uint32_t efx_nverts(const u8 *g, uint32_t ebx);
static int efx_vc_try_b(const u8 *g, uint32_t esp, uint32_t ebx, uint32_t start, uint32_t *tot_o) {
    const uint32_t kk = rd32(g + esp + 0x1Cu), gb = rd32(g + ebx + 0x28u), ge = rd32(g + ebx + 0x2Cu);
    if (!(kk < (uint32_t)((int32_t)(ge - gb) >> 2))) return 0;
    const uint32_t gp = rd32(g + gb + 4u * kk), total = rd32(g + gp + 0x1Cu), nv = efx_nverts(g, ebx);
    if (total < 16u || (uint64_t)start + total > nv) return 0;
    const uint32_t vb = rd32(g + ebx + 0x10u);
    if (!vb || !efx_vc_try(g, vb + start * 36u, total)) return 0;
    *tot_o = total;
    return 1;
}
static int efx_vc_flush_draw(u8 *g) {
    if (!efx_vc_cur_vb) return 0;
    const uint32_t vbid = efx_vc_cur_vb, nv = efx_vc_cur_nv, prim = efx_vc_cur_prim, cnt = efx_vc_cur_cnt, w = efx_vc_cur_w, decl = efx_vc_cur_decl;
    const int cached = efx_vc_cur_cached;
    efx_vc_cur_vb = 0u;
    if (!sa2v_d3d9_efx_draw_vb(vbid, decl, !cached, prim, cnt, nv)) return 0;
    wr32(g + w + 0x60u, decl); wr32(g + w + 0x64u, 0u);
    wr32(g + 0x01933EFCu, 0u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 0u);
    wr32(g + 0x01933F08u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
    return 1;
}
static inline __attribute__((always_inline)) uint32_t efx_nverts(const u8 *g, uint32_t ebx) {   /* the guest's (end - begin) / 36: imul 0x38E38E39, sar 3, + sign */
    const int32_t d = (int32_t)(rd32(g + ebx + 0x14u) - rd32(g + ebx + 0x10u));
    int32_t h = (int32_t)(((int64_t)d * (int64_t)0x38E38E39) >> 32); h >>= 3;
    return (uint32_t)(h + (int32_t)((uint32_t)h >> 31));
}
static inline __attribute__((always_inline)) int efx_disjoint(uint32_t a, uint32_t an, uint32_t b, uint32_t bn) {   /* [a,a+an) and [b,b+bn) share no byte (no wrap) */
    return (uint64_t)a + an <= b || (uint64_t)b + bn <= a;
}
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
static inline __attribute__((always_inline)) void efx_copy(u8 *g, uint32_t src, uint32_t dst, uint32_t n) {
    const u8 *p = g + src; u8 *d = g + dst;
#if defined(__ARM_NEON)
    const uint32x4_t vff = vdupq_n_u32(0xFF000000u), vq = vdupq_n_u32(0x00400000u);
    for (uint32_t j = 0; j < n; j++, p += 36, d += 36) {
        if (j + 4u < n) __builtin_prefetch(p + 144, 0, 1);
        uint32x4_t a = vld1q_u32((const uint32_t *)p);
        uint32x2_t b0 = vld1_u32((const uint32_t *)(p + 16));
        const uint32_t w6 = rd32(p + 24);
        uint32x2_t b1 = vld1_u32((const uint32_t *)(p + 28));
        uint32x4_t b = vcombine_u32(b0, b1);
        a = vorrq_u32(a, vandq_u32(vcgtq_u32(vshlq_n_u32(a, 1), vff), vq));
        b = vorrq_u32(b, vandq_u32(vcgtq_u32(vshlq_n_u32(b, 1), vff), vq));
        vst1q_u32((uint32_t *)d, a);
        vst1_u32((uint32_t *)(d + 16), vget_low_u32(b));
        wr32(d + 24, (w6 >> 8) | (w6 << 24));
        vst1_u32((uint32_t *)(d + 28), vget_high_u32(b));
    }
#else
    for (uint32_t j = 0; j < n; j++, p += 36, d += 36) {
        const uint32_t w0 = rd32(p), w1 = rd32(p + 4), w2 = rd32(p + 8),
                       w3 = rd32(p + 12), w4 = rd32(p + 16), w5 = rd32(p + 20),
                       w6 = rd32(p + 24), w7 = rd32(p + 28), w8 = rd32(p + 32);
        const uint32_t m = 0x7F800000u;
        if (__builtin_expect(((w0 & m) == m) | ((w1 & m) == m) | ((w2 & m) == m) | ((w3 & m) == m) |
                             ((w4 & m) == m) | ((w5 & m) == m) | ((w7 & m) == m) | ((w8 & m) == m), 0)) {
            wr32(d, efx_q(w0)); wr32(d + 4, efx_q(w1)); wr32(d + 8, efx_q(w2));
            wr32(d + 12, efx_q(w3)); wr32(d + 16, efx_q(w4)); wr32(d + 20, efx_q(w5));
            wr32(d + 24, (w6 >> 8) | (w6 << 24));
            wr32(d + 28, efx_q(w7)); wr32(d + 32, efx_q(w8));
        } else {
            wr32(d, w0); wr32(d + 4, w1); wr32(d + 8, w2);
            wr32(d + 12, w3); wr32(d + 16, w4); wr32(d + 20, w5);
            wr32(d + 24, (w6 >> 8) | (w6 << 24));
            wr32(d + 28, w7); wr32(d + 32, w8);
        }
#if !defined(__arm__)
        if (efx_mut == 20) wr32(d + 24, w6);                      /* colour not rotated */
        if (efx_mut == 21) wr32(d + 28, w8), wr32(d + 32, w7);  /* u / v swapped */
        if (efx_mut == 22 && (w1 & 0x7F800000u) == 0x7F800000u) wr32(d + 4, w1);   /* no quiet (only differs for a NaN: caught if one occurs) */
        if (efx_mut == 23 && j == 0) wr32(d + 12, w4);            /* normal x from y, first vertex */
#endif
    }
#endif
}
/* guard + copy for N-1 vertices starting at vertex index `start` of a vector with `nv` vertices; returns N-1 (0 = literal loop) */
static inline __attribute__((always_inline)) uint32_t efx_fast_run(u8 *g, uint32_t esp, uint32_t ebx, uint32_t start, uint32_t total, uint32_t extra_lo, uint32_t extra_n, uint32_t extra2_lo, uint32_t extra2_n, int *rej) {
    const uint32_t nv = efx_nverts(g, ebx);
    if (total < 2u || (uint64_t)start + total - 1u >= nv) { (*rej)++; return 0; }
    const uint32_t m = total - 1u, vb = rd32(g + ebx + 0x10u), base = rd32(g + 0x1933EF8u), f0c = rd32(g + 0x1933F0Cu);
    const uint32_t bytes = m * 36u, dst = base + f0c, src = vb + start * 36u;
    if (!base || (uint64_t)bytes != (uint64_t)m * 36u || m > 0x10000u) { (*rej)++; return 0; }
    if (!efx_disjoint(dst, bytes, vb, nv * 36u) || !efx_disjoint(dst, bytes, esp - 0x100u, 0x180u) || !efx_disjoint(dst, bytes, 0x1933EF0u, 0x40u) ||
        !efx_disjoint(dst, bytes, ebx, 0x40u) || !efx_disjoint(dst, bytes, extra_lo, extra_n) || !efx_disjoint(dst, bytes, extra2_lo, extra2_n) || !efx_disjoint(dst, bytes, 0x174F7E0u, 0x10u) ||
        !efx_disjoint(dst, bytes, 0x1AF1150u, 0x60u) || !efx_disjoint(dst, bytes, rd32(g + 0x1A557FCu) - 0x40u, 0x100u)) { (*rej)++; return 0; }
#if !defined(__arm__)
    if (efx_mut == 24) { efx_copy(g, src + 36u, dst + 36u, m - 1u); efx_f.verts += m - 1u; wr32(g + 0x1933F0Cu, f0c + bytes); return m; }   /* the first vertex is skipped */
#endif
    efx_copy(g, src, dst, m);
    wr32(g + 0x1933F0Cu, f0c + bytes);
    efx_f.verts += m;
    return m;
}
static inline __attribute__((always_inline)) uint32_t efx_fast_b(u8 *g, uint32_t esp, uint32_t ebx, uint32_t start) {   /* the range loop of one group */
    const uint32_t kk = rd32(g + esp + 0x1Cu), gb = rd32(g + ebx + 0x28u), ge = rd32(g + ebx + 0x2Cu);
    int rej = 0;
    if (!(kk < (uint32_t)((int32_t)(ge - gb) >> 2))) { efx_f.b_rej++; return 0; }
    const uint32_t gp = rd32(g + gb + 4u * kk), total = rd32(g + gp + 0x1Cu);
    const uint32_t r = efx_fast_run(g, esp, ebx, start, total, gb, ge - gb > 0x10000u ? 0x10000u : ge - gb, gp, 0x40u, &rej);
    if (r) efx_f.b_hit++; else efx_f.b_rej++;
    return r;
}
static inline __attribute__((always_inline)) uint32_t efx_fast_a(u8 *g, uint32_t esp, uint32_t ebx) {   /* the whole-vector loop */
    int rej = 0;
    const uint32_t r = efx_fast_run(g, esp, ebx, 0, efx_nverts(g, ebx), 0, 0, 0, 0, &rej);
    if (r) efx_f.a_hit++; else efx_f.a_rej++;
    return r;
}
#define EFX_FAST_B() do { if (sa2v_efx_nat & 4) { uint32_t tot_ = 0; if (efx_vc_try_b(g, esp, ebx, esi, &tot_)) { wr32(g + (uint32_t)(esp + 0x20u), rd32(g + (uint32_t)(esp + 0x20u)) + tot_); goto L_41ef93; } const uint32_t c_ = efx_fast_b(g, esp, ebx, esi); if (c_) { esi += c_; edi = esi * 36u; wr32(g + (uint32_t)(esp + 0x14u), c_); } } } while (0)
#define EFX_FAST_A() do { if (sa2v_efx_nat & 4) { if (efx_vc_try(g, rd32(g + ebx + 0x10u), efx_nverts(g, ebx))) goto L_41ef93; const uint32_t c_ = efx_fast_a(g, esp, ebx); if (c_) { edi = c_; esi = c_ * 36u; } } } while (0)
#if defined(__arm__)
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));
#define EFXLOG(...) do { char b_[300]; snprintf(b_, sizeof b_, __VA_ARGS__); if (sa2v_d3d9_diag_log) sa2v_d3d9_diag_log(b_); } while (0)
#else
#define EFXLOG(...) do { fprintf(stderr, __VA_ARGS__); fputc(10, stderr); } while (0)
#endif
static void efx_note(int f, unsigned off) {
    efx_cnt.fields |= 1u << f;
    if (efx_cnt.first < 0) { efx_cnt.first = f; efx_cnt.off = off; }
    if (efx_cnt.logged < 8) { efx_cnt.logged++; EFXLOG("EFXNAT MISMATCH field %d offset %u (call %u)", f, off, (unsigned)efx_cnt.calls); }
}
#if !defined(__arm__)
/* host mutants of the NATIVE's result (applied after the native ran, before it is recorded): each stands for a wrong native in one
 * comparator class; verify has to flag it */
static void efx_mutate(u8 *s, u8 *g, uint32_t esp0, uint32_t vb, uint32_t f0) {
    switch (efx_mut) {
    case 1: if (vb && rd32(g + 0x1933F0Cu) > f0 + 12u) g[vb + f0 + 9u] ^= 1; break;          /* a vertex byte */
    case 2: wr32(g + 0x1933F0Cu, rd32(g + 0x1933F0Cu) + 4u); break;                          /* the write cursor */
    case 3: wr32(g + 0x1A557FCu, rd32(g + 0x1A557FCu) + 0x30u); break;                       /* the matrix stack pointer */
    case 4: g[esp0 - 0x20u] ^= 1; break;                                                     /* a dead stack temporary */
    case 5: wr32(s + N_EBX, rd32(s + N_EBX) ^ 1u); break;                                    /* a register */
    case 6: wr32(g + 0x174F7E8u, rd32(g + 0x174F7E8u) ^ 4u); break;                          /* the vertex-format global */
    case 7: g[0x1AF1160u + 5u] ^= 1; break;                                                  /* the matrix copy */
    case 8: ep_ndraw -= ep_ndraw ? 1u : 0u; break;                                           /* one draw fewer */
    case 9: ep_hash ^= 1u; break;                                                            /* a draw input */
    case 10: wr32(g + 0x1933EFCu, rd32(g + 0x1933EFCu) ^ 8u); break;                         /* the vertex declaration word */
    case 11: { uint16_t sw; memcpy(&sw, s + N_SW, 2); sw ^= 0x0200u; memcpy(s + N_SW, &sw, 2); } break;   /* the status word */
    default: break;
    }
}
#else
#define efx_mutate(s, g, e, v, f) ((void)0)
#endif
static void efx_verify(u8 *s, uint32_t pc, u8 *g, gfn *nat, gfn *trn) {
    const uint32_t esp0 = rd32(s + N_ESP), m0 = rd32(g + 0x1A557FCu), vb = rd32(g + 0x1933EF8u), f0 = rd32(g + 0x1933F0Cu);
    memcpy(ep_s0, s, sizeof ep_s0); memcpy(ep_stk0, g + (uint32_t)(esp0 - EP_STK_LO), EP_STK_N); memcpy(ep_glb0, g + 0x1933EF8u, 0x20u);
    if (m0) memcpy(ep_mtx0, g + (uint32_t)(m0 - 0x30u), EP_MTX_N);
    memcpy(efx_x0, g + 0x174F7E8u, 4); memcpy(efx_x0 + 4, g + 0x1AF1160u, 0x40);
    if (vb) memcpy(efx_vb0, g + (uint32_t)(vb + f0), EFX_VB_MAX);
#define EFX_RESTORE() do { memcpy(s, ep_s0, sizeof ep_s0); memcpy(g + (uint32_t)(esp0 - EP_STK_LO), ep_stk0, EP_STK_N); \
        memcpy(g + 0x1933EF8u, ep_glb0, 0x20u); wr32(g + 0x1A557FCu, m0); if (m0) memcpy(g + (uint32_t)(m0 - 0x30u), ep_mtx0, EP_MTX_N); \
        memcpy(g + 0x174F7E8u, efx_x0, 4); memcpy(g + 0x1AF1160u, efx_x0 + 4, 0x40); \
        if (vb) memcpy(g + (uint32_t)(vb + f0), efx_vb0, EFX_VB_MAX); } while (0)
    ep_mode = 1; ep_hash = 2166136261u; ep_ndraw = 0; ep_run = 0;
    nat(s, pc, g);
    efx_mutate(s, g, esp0, vb, f0);
    ep_take(&ep_rn, s, g, esp0, m0);
    memcpy(efx_xn, g + 0x174F7E8u, 4); memcpy(efx_xn + 4, g + 0x1AF1160u, 0x40);
    const uint32_t vn = ep_rn.f0c - f0; const int vok = vb && ep_rn.vb == vb && ep_rn.f0c >= f0 && vn <= EFX_VB_MAX;
    if (vok) memcpy(efx_vtx, g + (uint32_t)(vb + f0), vn); else efx_cnt.big++;
    EFX_RESTORE();
    ep_hash = 2166136261u; ep_ndraw = 0; ep_run = 1;
    trn(s, pc, g);
    ep_take(&ep_rt, s, g, esp0, m0);
    memcpy(efx_xt, g + 0x174F7E8u, 4); memcpy(efx_xt + 4, g + 0x1AF1160u, 0x40);
    ep_mode = 0;
    int bad = 0;
    for (unsigned i = 0; i < 8; i++) if (ep_rn.r[i] != ep_rt.r[i]) { bad = 1; efx_note((int)i, 0); }
    if (ep_rn.sw != ep_rt.sw) { bad = 1; efx_note(8, 0); }
    if (ep_rn.cw != ep_rt.cw) { bad = 1; efx_note(9, 0); }
    if (ep_rn.mptr != ep_rt.mptr) { bad = 1; efx_note(10, 0); }
    if (ep_rn.hash != ep_rt.hash || ep_rn.ndraw != ep_rt.ndraw) { bad = 1; efx_note(11, ep_rn.ndraw); }
    {   /* the draw-input log: the volatile registers / SW bits (EAX ECX EDX, SW) are counted apart, the rest names the first mismatch */
        const uint32_t n = !ep_log ? 0 : ep_rn.ndraw < ep_rt.ndraw ? ep_rn.ndraw : ep_rt.ndraw;
        for (uint32_t k = 0; k < n && k < EP_LOGN; k++) {
            const ep_dr *a = &ep_log[0][k], *b = &ep_log[1][k];
            for (unsigned f = 0; f < 12; f++) {
                const uint32_t va = f < 10 ? a->r[f] : f == 10 ? a->hg : a->hv, vb2 = f < 10 ? b->r[f] : f == 10 ? b->hg : b->hv;
                if (va == vb2) continue;
                if (f < 3 || f == 8) { efx_cnt.vol |= 1u << f; continue; }
                efx_note(17 + (int)f, k);
            }
        }
    }
    if (ep_rn.f0c != ep_rt.f0c) { bad = 1; efx_note(12, 0); }
#define EFX_CMPW(a, b, n, k) do { unsigned o_ = 0; while (o_ < (n) && (a)[o_] == (b)[o_]) o_++; if (o_ < (n)) { bad = 1; efx_note(k, o_); } } while (0)
    EFX_CMPW(ep_rn.stk, ep_rt.stk, EP_STK_N, 13); EFX_CMPW(ep_rn.glb, ep_rt.glb, 0x20u, 14); EFX_CMPW(ep_rn.mtx, ep_rt.mtx, EP_MTX_N, 15);
    EFX_CMPW(efx_xn, efx_xt, 4u + 0x40u, 16);
#undef EFX_CMPW
    if (vok && ep_rn.f0c == ep_rt.f0c) { const u8 *v = g + (uint32_t)(vb + f0); unsigned o = 0; while (o < vn && v[o] == efx_vtx[o]) o++; if (o < vn) { bad = 1; efx_note(29, o); } efx_cnt.vbytes += vn; }
    efx_cnt.v++; efx_cnt.vbad += (uint32_t)bad; efx_cnt.draws += ep_rt.ndraw;
    EFX_RESTORE();
#undef EFX_RESTORE
    trn(s, pc, g);   /* the real run: the draws reach the device */
}
static void sa2v_efxnat_dump(void (*out)(const char *)) {
    if (!sa2v_efx_nat && !efx_cnt.calls) return;
    char b[360];
    snprintf(b, sizeof b, "EFXNAT mode %d calls %u verify %u mism %u draws %u vertex bytes %llu fields 0x%x first %d+%u big %u vol 0x%x",
             sa2v_efx_nat, (unsigned)efx_cnt.calls, (unsigned)efx_cnt.v, (unsigned)efx_cnt.vbad, (unsigned)efx_cnt.draws, (unsigned long long)efx_cnt.vbytes,
             (unsigned)efx_cnt.fields, efx_cnt.first, efx_cnt.off, (unsigned)efx_cnt.big, (unsigned)efx_cnt.vol);
    out(b);
    snprintf(b, sizeof b, "EFXNAT fast loops: vector loop hit %llu rej %llu, group loop hit %llu rej %llu, vertices copied %llu, vc hit %llu bake %llu miss %llu",
             (unsigned long long)efx_f.a_hit, (unsigned long long)efx_f.a_rej, (unsigned long long)efx_f.b_hit, (unsigned long long)efx_f.b_rej, (unsigned long long)efx_f.verts,
             (unsigned long long)efx_f.vc_hit, (unsigned long long)efx_f.vc_bake, (unsigned long long)efx_f.vc_miss);
    out(b);
#if !defined(__arm__)
    snprintf(b, sizeof b, "EFXNAT host timing: translated %llu calls %.2f us/call, native %llu calls %.2f us/call, native+fast %llu calls %.2f us/call", (unsigned long long)efx_tn[0], efx_tn[0] ? efx_tns[0] / 1000.0 / efx_tn[0] : 0.0,
             (unsigned long long)efx_tn[1], efx_tn[1] ? efx_tns[1] / 1000.0 / efx_tn[1] : 0.0, (unsigned long long)efx_tn[2], efx_tn[2] ? efx_tns[2] / 1000.0 / efx_tn[2] : 0.0);
    out(b);
#endif
}
#if !defined(__arm__)
static void efx_out_host(const char *l) { printf("%s\n", l); fflush(stdout); }
static void efx_dump_host(void) { sa2v_efxnat_dump(efx_out_host); }   /* host: the harness leaves with _exit, so sub_41e650 prints the EFXNAT line every 1024 calls (the Vita prints it from finish()) */
#endif
__attribute__((constructor)) static void efx_env(void) {
    const char *e = getenv("SA2V_EFX_NAT"); if (e) sa2v_efx_nat = atoi(e);
    e = getenv("SA2V_EFX_MUT"); if (e) efx_mut = atoi(e);
}
#endif
