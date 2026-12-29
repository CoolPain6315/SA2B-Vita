/* sa2v_ringdraw.c: native ARM replacement for RingDisplay (0x006C2AF0).
 *
 * Original 0x6C2AF0 (107 x86 insns) walks the stage ring list [0x1AEFD80] in translated x86,
 * calling 0x426CC0 + 0x427470 + 0x4275B0 + 0x42B5A0 + matrix stack push/pop for every ring
 * including rings behind the camera (zneg < 0 passed zneg <= far_clip and chose the highest LOD!).
 *
 * This native computes view-space (vx, vy, vz) directly from camV, performs exact far-clip plus
 * conservative behind-camera/frustum culling, builds M = camV * Translate(pos) * RotY(ang) directly
 * into the matrix stack slot without per-ring matrix calls or push/pop, and invokes native sub_42b5a0.
 * Gated on (sa2v_obj_nat & 1) != 0 (active under obj_nat=7). */
#include <stdint.h>
#include <string.h>
#include <math.h>

#if defined(__arm__)
#  include "offsets_vita.h"
#  define RD_EAX VITA_EAX
#  define RD_ECX VITA_ECX
#  define RD_EDX VITA_EDX
#  define RD_EBX VITA_EBX
#  define RD_EBP VITA_EBP
#  define RD_ESI VITA_ESI
#  define RD_EDI VITA_EDI
#  define RD_ESP VITA_ESP
#else
#  include "offsets_host.h"
#  define RD_EAX HOST_EAX
#  define RD_ECX HOST_ECX
#  define RD_EDX HOST_EDX
#  define RD_EBX HOST_EBX
#  define RD_EBP HOST_EBP
#  define RD_ESI HOST_ESI
#  define RD_EDI HOST_EDI
#  define RD_ESP HOST_ESP
#endif

typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;

static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) { *(f32a *)p = v; }

extern volatile uint32_t sa2v_cur_fn;
extern int sa2v_obj_nat __attribute__((weak));
void *__real_sub_6c2af0(void *state, uint32_t pc, void *memory);
void *sub_42a870(void *state, uint32_t pc, void *memory);
void *sub_42b5a0(void *state, uint32_t pc, void *memory);
#if defined(__arm__)
extern int sa2v_w71_append_raw_tris(void *state, uint8_t *g, uint32_t esp, uint32_t tlist, uint16_t tid, uint8_t mode, const void *tris_v24, uint32_t ntri) __attribute__((weak));
extern int sa2v_d3d9_lbk_dryrun __attribute__((weak));
extern int sa2v_ow_capturing(void) __attribute__((weak));

typedef struct { float x, y, z; uint32_t col; float u, v; } rd_v24;
typedef struct {
    uint8_t ready;
    uint8_t nv;
    uint8_t ntri;
    uint8_t _pad;
    float   px[48], py[48], pz[48];
    float   nx[48], ny[48], nz[48];
    uint8_t pi[64 * 3];
    uint8_t ni[64 * 3];
} rd_lod_t;
static rd_lod_t rd_lods[3];
static int rd_lods_init_done;
static rd_v24 rd_vbuf[1024 * 3];

static int rd_parse_gc_ring(const u8 *g, uint32_t mdl, rd_lod_t *o) {
    const uint32_t vset = rd32(g + mdl), opq = rd32(g + mdl + 8u);
    if (vset < 0x10000u || opq < 0x10000u) return 0;
    uint32_t pos_p = 0u, nrm_p = 0u, pos_n = 0u, nrm_n = 0u;
    for (uint32_t vd = vset; ; vd += 16u) {
        const uint8_t attr = g[vd];
        if (attr == 0xFFu) break;
        const uint32_t cnt = (uint32_t)g[vd + 2u] | ((uint32_t)g[vd + 3u] << 8);
        const uint32_t ptr = rd32(g + vd + 8u);
        if (attr == 1u) { pos_p = ptr; pos_n = cnt; }
        else if (attr == 2u) { nrm_p = ptr; nrm_n = cnt; }
    }
    if (!pos_p || !nrm_p || !pos_n || !nrm_n || pos_n > 48u || nrm_n > 48u) return 0;
    const uint32_t nv = (pos_n > nrm_n) ? pos_n : nrm_n;
    o->nv = (uint8_t)nv;
    for (uint32_t i = 0u; i < pos_n; i++) {
        o->px[i] = ldf(g + pos_p + 12u * i + 0u);
        o->py[i] = ldf(g + pos_p + 12u * i + 4u);
        o->pz[i] = ldf(g + pos_p + 12u * i + 8u);
    }
    for (uint32_t i = 0u; i < nrm_n; i++) {
        o->nx[i] = ldf(g + nrm_p + 12u * i + 0u);
        o->ny[i] = ldf(g + nrm_p + 12u * i + 4u);
        o->nz[i] = ldf(g + nrm_p + 12u * i + 8u);
    }
    const uint32_t dp = rd32(g + opq + 8u), nd = rd32(g + opq + 12u);
    if (dp < 0x10000u || nd == 0u) return 0;
    uint32_t off = 0u, nt = 0u;
    while (off < nd) {
        const uint8_t cmd = g[dp + off++];
        if (cmd == 0u) break;
        if (off + 2u > nd) break;
        const uint16_t cnt = (uint16_t)(((uint16_t)g[dp + off] << 8) | (uint16_t)g[dp + off + 1u]);
        off += 2u;
        if ((cmd != 0x98u && cmd != 0x90u) || off + 2u * (uint32_t)cnt > nd) return 0;
        if (cmd == 0x90u) {
            for (uint32_t t = 0u; t + 2u < cnt; t += 3u) {
                if (nt >= 64u) return 0;
                for (unsigned j = 0u; j < 3u; j++) {
                    const uint8_t p_i = g[dp + off + 2u * (t + j) + 0u];
                    const uint8_t n_i = g[dp + off + 2u * (t + j) + 1u];
                    if (p_i >= pos_n || n_i >= nrm_n) return 0;
                    o->pi[nt * 3u + j] = p_i;
                    o->ni[nt * 3u + j] = n_i;
                }
                nt++;
            }
        } else {
            for (uint32_t t = 0u; t + 2u < cnt; t++) {
                if (nt >= 64u) return 0;
                const uint32_t idx3[3] = { t, (t & 1u) ? (t + 2u) : (t + 1u), (t & 1u) ? (t + 1u) : (t + 2u) };
                for (unsigned j = 0u; j < 3u; j++) {
                    const uint8_t p_i = g[dp + off + 2u * idx3[j] + 0u];
                    const uint8_t n_i = g[dp + off + 2u * idx3[j] + 1u];
                    if (p_i >= pos_n || n_i >= nrm_n) return 0;
                    o->pi[nt * 3u + j] = p_i;
                    o->ni[nt * 3u + j] = n_i;
                }
                nt++;
            }
        }
        off += 2u * (uint32_t)cnt;
    }
    if (nt == 0u) return 0;
    o->ntri = (uint8_t)nt;
    o->ready = 1u;
    return 1;
}

static int rd_ensure_lods(const u8 *g) {
    if (rd_lods_init_done) return rd_lods_init_done > 0;
    const int ok = rd_parse_gc_ring(g, 0x00B57AD4u, &rd_lods[0]) &&
                   rd_parse_gc_ring(g, 0x00B575C4u, &rd_lods[1]) &&
                   rd_parse_gc_ring(g, 0x00B57134u, &rd_lods[2]);
    rd_lods_init_done = ok ? 1 : -1;
    return ok;
}
#endif

/* Exact SA2 4096-entry quadrant sine/cosine LUT (0x008ACF88) with 1/16 linear interpolation. */
static inline float rd_sin(const u8 *g, uint32_t ang) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu;
    const uint32_t q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b;
    switch (q) {
    case 0x000u: a =  ldf(g + 0x008ACF88u + 4u * idx); b = fr ?  ldf(g + 0x008ACF8Cu + 4u * idx) : 0.0f; break;
    case 0x400u: a =  ldf(g + 0x008AEF88u - 4u * idx); b = fr ?  ldf(g + 0x008AEF84u - 4u * idx) : 0.0f; break;
    case 0x800u: a = -ldf(g + 0x008AAF88u + 4u * idx); b = fr ? -ldf(g + 0x008AAF8Cu + 4u * idx) : 0.0f; break;
    default:     a = -ldf(g + 0x008B0F88u - 4u * idx); b = fr ? -ldf(g + 0x008B0F84u - 4u * idx) : 0.0f; break;
    }
    return fr ? ((b - a) * ((float)fr * 0.0625f) + a) : a;
}

static inline float rd_cos(const u8 *g, uint32_t ang) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu;
    const uint32_t q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b;
    switch (q) {
    case 0x000u: a =  ldf(g + 0x008ADF88u - 4u * idx); b = fr ?  ldf(g + 0x008ADF84u - 4u * idx) : 0.0f; break;
    case 0x400u: a = -ldf(g + 0x008ABF88u + 4u * idx); b = fr ? -ldf(g + 0x008ABF8Cu + 4u * idx) : 0.0f; break;
    case 0x800u: a = -ldf(g + 0x008AFF88u - 4u * idx); b = fr ? -ldf(g + 0x008AFF84u - 4u * idx) : 0.0f; break;
    default:     a =  ldf(g + 0x008A9F88u + 4u * idx); b = fr ?  ldf(g + 0x008A9F8Cu + 4u * idx) : 0.0f; break;
    }
    return fr ? ((b - a) * ((float)fr * 0.0625f) + a) : a;
}

void *__wrap_sub_6c2af0(void *state, uint32_t pc, void *memory) {
    if (!&sa2v_obj_nat || !(sa2v_obj_nat & 1)) return __real_sub_6c2af0(state, pc, memory);
    (void)pc;
    u8 *s = (u8 *)state;
    u8 *g = (u8 *)memory;
    sa2v_cur_fn = 0x006C2AF0u;

    const uint32_t esp0 = rd32(s + RD_ESP);
    if (g[0x0174AFFDu] != 0u) {
        wr32(s + RD_ESP, esp0 + 4u);
        return memory;
    }

    const uint32_t saved_ebx = rd32(s + RD_EBX);
    const uint32_t saved_ebp = rd32(s + RD_EBP);
    const uint32_t saved_esi = rd32(s + RD_ESI);
    const uint32_t saved_edi = rd32(s + RD_EDI);
    const uint32_t call_esp = esp0 - 0x20u;

    if (rd32(g + 0x01AEFE64u) != 0u) {
        g[0x025EFFCCu] = 0u;
        wr32(g + call_esp, 0x006C2B15u);
        wr32(s + RD_ESP, call_esp);
        sub_42a870(state, 0x0042A870u, memory);
        sa2v_cur_fn = 0x006C2AF0u;
    }

    const uint32_t ctx = rd32(g + 0x02670544u);
    wr32(g + ctx + 0x20u, 0x00B56360u);

    uint32_t mtop = rd32(g + 0x01A557FCu);
    float V[12];
    memcpy(V, g + mtop, 48);

    const float near_clip = ldf(g + 0x01657CECu); /* -10.0f: stock 0x6C2B7C..0x6C2B8B draws iff zneg > -10.0f */
    const float lod0 = ldf(g + 0x008AE6DCu);      /* 65.0f */
    const float lod1 = ldf(g + 0x00975570u);      /* 130.0f */
    const int do_cull = (rd32(g + 0x025F02D8u) & 0x100u) != 0u;
    const float f564 = ldf(g + 0x02670564u), f560 = ldf(g + 0x02670560u);
    const float f568 = ldf(g + 0x02670568u), f56C = ldf(g + 0x0267056Cu);
    const float f570 = ldf(g + 0x02670570u), f574 = ldf(g + 0x02670574u);
    const float fk0  = ldf(g + 0x02670300u), fk4  = ldf(g + 0x02670304u);
    const int cull_ok = do_cull && f564 > 0.0f && f560 > f564;

#if defined(__arm__)
    /* Wave 76: append 3D rings directly into W71 (zero remill setup calls & zero mid-pass blend/state mutation -> fixes OBJWORLD alpha rejections!) */
    const uint8_t c3d_m = g[0x025F02D8u] & 0x30u;
    const int mat_ok = (c3d_m == 0u) ||
        (c3d_m == 0x20u && (((rd32(g + 0x025EFFD0u) | rd32(g + 0x025EFFD4u) |
                              rd32(g + 0x025EFFD8u) | rd32(g + 0x025EFFDCu)) & 0x7FFFFFFFu) == 0u));
    const int batch_ok = (&sa2v_w71_append_raw_tris != NULL) &&
                         (rd32(g + 0x01AEFE64u) == 0u) &&
                         (!&sa2v_d3d9_lbk_dryrun || !sa2v_d3d9_lbk_dryrun) &&
                         (!&sa2v_ow_capturing || !sa2v_ow_capturing()) &&
                         (rd32(g + 0x01A55798u) == 0u) && (g[0x025EFEE0u] & 1u) &&
                         (g[0x01A55709u] == 0u) && mat_ok && rd_ensure_lods(g);
    if (batch_ok) {
        const float sc2 = V[0]*V[0] + V[4]*V[4] + V[8]*V[8];
        const float inv_n = (sc2 > 0.99f && sc2 < 1.01f) ? 1.0f : ((sc2 > 1e-8f) ? (1.0f / __builtin_sqrtf(sc2)) : 1.0f);
        const float h = 0.5f * inv_n;
        /* Wave 78/79/80: 1-slot per-LOD template (13.8 KB, fits in L1D) populated only on repeated angles (static rings);
         * unique angles (dropped bouncing rings from 0x6C1D20) emit directly into rd_vbuf with +v baked into the 32-40 unique verts! */
        typedef struct { uint32_t ang; uint8_t valid; rd_v24 bv[64 * 3]; } rd_rot_ce;
        static rd_rot_ce rcache[3];
        uint32_t seen_ang[3] = { 0u, 0u, 0u };
        uint8_t  has_seen[3] = { 0u, 0u, 0u };
        for (int li = 0; li < 3; li++) rcache[li].valid = 0;
        uint32_t ntri = 0u;
        const uint32_t ring_col = 0xFFB2B2B2u;
        uint32_t ebp = rd32(g + 0x01AEFD80u);
        while (ebp != 0u) {
            const uint32_t next_ebp = rd32(g + ebp + 0x30u);
            if (next_ebp) __builtin_prefetch(g + next_ebp, 0, 0);
            if ((g[ebp] & 8u) == 0u) {
                const float px = ldf(g + ebp + 8u);
                const float py = ldf(g + ebp + 12u);
                const float pz = ldf(g + ebp + 16u);
                const float vz = V[8] * px + V[9] * py + V[10] * pz + V[11];
                const float zneg = -vz;
                if (zneg > near_clip) {
                    const float r_ring = 3.2f, d = r_ring - vz;
                    if (!cull_ok || (d >= f564 && zneg - r_ring <= f560)) {
                        const float vx = V[0] * px + V[1] * py + V[2] * pz + V[3];
                        const float vy = V[4] * px + V[5] * py + V[6] * pz + V[7];
                        if (!cull_ok || (fk0 * (vx - r_ring) <= f568 * d && fk0 * (vx + r_ring) >= f56C * d &&
                                         fk4 * (vy + r_ring) <= f570 * d && fk4 * (vy - r_ring) >= f574 * d)) {
                            const int li = (zneg < lod0) ? 0 : ((zneg < lod1) ? 1 : 2);
                            const rd_lod_t *L = &rd_lods[li];
                            const uint32_t nc = (uint32_t)L->ntri * 3u;
                            if (ntri + (uint32_t)L->ntri > 1024u) {
                                sa2v_w71_append_raw_tris(state, g, call_esp, 0x00B56360u, 0u, 0u, rd_vbuf, ntri);
                                ntri = 0u;
                            }
                            const uint32_t ang = rd32(g + ebp + 0x18u);
                            rd_rot_ce *ce = &rcache[li];
                            rd_v24 *dst = &rd_vbuf[ntri * 3u];
                            if (__builtin_expect(ce->valid && ce->ang == ang, 1)) {
                                const rd_v24 *bv = ce->bv;
                                for (uint32_t ci = 0u; ci < nc; ci++) {
                                    dst[ci].x = bv[ci].x + vx;
                                    dst[ci].y = bv[ci].y + vy;
                                    dst[ci].z = bv[ci].z + vz;
                                    dst[ci].col = ring_col;
                                    dst[ci].u = bv[ci].u;
                                    dst[ci].v = bv[ci].v;
                                }
                            } else {
                                float m0, m1, m2, m4, m5, m6, m8, m9, m10;
                                if (ang != 0u) {
                                    const float sn = rd_sin(g, ang), cs = rd_cos(g, ang), ns = -sn;
                                    m0 = V[0]*cs + ns*V[2]; m1 = V[1]; m2  = V[2]*cs + V[0]*sn;
                                    m4 = ns*V[6] + V[4]*cs; m5 = V[5]; m6  = V[4]*sn + V[6]*cs;
                                    m8 = ns*V[10]+ V[8]*cs; m9 = V[9]; m10 = sn*V[8] + cs*V[10];
                                } else {
                                    m0 = V[0]; m1 = V[1]; m2  = V[2];
                                    m4 = V[4]; m5 = V[5]; m6  = V[6];
                                    m8 = V[8]; m9 = V[9]; m10 = V[10];
                                }
                                float rx[48], ry[48], rz[48], tu[48], tv[48];
                                const uint32_t nv = L->nv;
                                if (has_seen[li] && seen_ang[li] == ang) {
                                    ce->ang = ang; ce->valid = 1;
                                    for (uint32_t vi = 0u; vi < nv; vi++) {
                                        const float lx = L->px[vi], ly = L->py[vi], lz = L->pz[vi];
                                        rx[vi] = m0*lx + m1*ly + m2*lz;
                                        ry[vi] = m4*lx + m5*ly + m6*lz;
                                        rz[vi] = m8*lx + m9*ly + m10*lz;
                                        const float lnx = L->nx[vi], lny = L->ny[vi], lnz = L->nz[vi];
                                        tu[vi] = 0.5f + h * (m0*lnx + m1*lny + m2*lnz);
                                        tv[vi] = 0.5f - h * (m4*lnx + m5*lny + m6*lnz);
                                    }
                                    rd_v24 *bv = ce->bv;
                                    for (uint32_t ci = 0u; ci < nc; ci++) {
                                        const uint32_t p_i = L->pi[ci], n_i = L->ni[ci];
                                        const float bx = rx[p_i], by = ry[p_i], bz = rz[p_i];
                                        const float bu = tu[n_i], btv = tv[n_i];
                                        bv[ci].x = bx; bv[ci].y = by; bv[ci].z = bz;
                                        bv[ci].col = ring_col; bv[ci].u = bu; bv[ci].v = btv;
                                        dst[ci].x = bx + vx; dst[ci].y = by + vy; dst[ci].z = bz + vz;
                                        dst[ci].col = ring_col; dst[ci].u = bu; dst[ci].v = btv;
                                    }
                                } else {
                                    seen_ang[li] = ang; has_seen[li] = 1;
                                    for (uint32_t vi = 0u; vi < nv; vi++) {
                                        const float lx = L->px[vi], ly = L->py[vi], lz = L->pz[vi];
                                        rx[vi] = m0*lx + m1*ly + m2*lz + vx;
                                        ry[vi] = m4*lx + m5*ly + m6*lz + vy;
                                        rz[vi] = m8*lx + m9*ly + m10*lz + vz;
                                        const float lnx = L->nx[vi], lny = L->ny[vi], lnz = L->nz[vi];
                                        tu[vi] = 0.5f + h * (m0*lnx + m1*lny + m2*lnz);
                                        tv[vi] = 0.5f - h * (m4*lnx + m5*lny + m6*lnz);
                                    }
                                    for (uint32_t ci = 0u; ci < nc; ci++) {
                                        const uint32_t p_i = L->pi[ci], n_i = L->ni[ci];
                                        dst[ci].x = rx[p_i]; dst[ci].y = ry[p_i]; dst[ci].z = rz[p_i];
                                        dst[ci].col = ring_col; dst[ci].u = tu[n_i]; dst[ci].v = tv[n_i];
                                    }
                                }
                            }
                            ntri += L->ntri;
                        }
                    }
                }
            }
            ebp = next_ebp;
        }
        if (ntri > 0u) sa2v_w71_append_raw_tris(state, g, call_esp, 0x00B56360u, 0u, 0u, rd_vbuf, ntri);
        wr32(s + RD_EBX, saved_ebx);
        wr32(s + RD_EBP, saved_ebp);
        wr32(s + RD_ESI, saved_esi);
        wr32(s + RD_EDI, saved_edi);
        wr32(s + RD_ESP, esp0 + 4u);
        return memory;
    }
#endif

    const uint32_t next_top = mtop + 0x30u;
    if (next_top <= rd32(g + 0x02670588u)) {
        memcpy(g + next_top, V, 48);
        mtop = next_top;
        wr32(g + 0x01A557FCu, mtop);
    }

    uint32_t ebp = rd32(g + 0x01AEFD80u);
    while (ebp != 0u) {
        if ((g[ebp] & 8u) == 0u) {
            const float px = ldf(g + ebp + 8u);
            const float py = ldf(g + ebp + 12u);
            const float pz = ldf(g + ebp + 16u);
            const float vz = V[8] * px + V[9] * py + V[10] * pz + V[11];
            const float zneg = -vz;

            /* Exact stock near check (zneg > -10.0f) + SA2 0x42B400 frustum sphere cull (ring max radius 3.12 -> 3.2f). */
            if (zneg > near_clip) {
                const float r_ring = 3.2f;
                const float d = r_ring - vz;
                if (cull_ok && (d < f564 || zneg - r_ring > f560)) {
                    ebp = rd32(g + ebp + 0x30u);
                    continue;
                }
                const float vx = V[0] * px + V[1] * py + V[2] * pz + V[3];
                const float vy = V[4] * px + V[5] * py + V[6] * pz + V[7];
                if (!cull_ok || (fk0 * (vx - r_ring) <= f568 * d && fk0 * (vx + r_ring) >= f56C * d &&
                                 fk4 * (vy + r_ring) <= f570 * d && fk4 * (vy - r_ring) >= f574 * d)) {
                    float M[12];
                    const uint32_t ang = rd32(g + ebp + 0x18u);
                    if (ang != 0u) {
                        const float sn = rd_sin(g, ang);
                        const float cs = rd_cos(g, ang);
                        const float ns = -sn;
                        M[0]  = V[0] * cs + ns * V[2];
                        M[1]  = V[1];
                        M[2]  = V[2] * cs + V[0] * sn;
                        M[3]  = vx;
                        M[4]  = ns * V[6] + V[4] * cs;
                        M[5]  = V[5];
                        M[6]  = V[4] * sn + V[6] * cs;
                        M[7]  = vy;
                        M[8]  = ns * V[10] + V[8] * cs;
                        M[9]  = V[9];
                        M[10] = sn * V[8] + cs * V[10];
                        M[11] = vz;
                    } else {
                        memcpy(M, V, 48);
                        M[3]  = vx;
                        M[7]  = vy;
                        M[11] = vz;
                    }
                    memcpy(g + mtop, M, 48);

                    const uint32_t mdl = (zneg < lod0) ? 0x00B57AD4u : ((zneg < lod1) ? 0x00B575C4u : 0x00B57134u);
                    wr32(s + RD_EBX, mdl);
                    wr32(g + call_esp, 0x006C2BFDu);
                    wr32(s + RD_ESP, call_esp);
                    sub_42b5a0(state, 0x0042B5A0u, memory);
                    sa2v_cur_fn = 0x006C2AF0u;
                    mtop = rd32(g + 0x01A557FCu);
                }
            }
        }
        ebp = rd32(g + ebp + 0x30u);
    }

    const uint32_t prev_top = mtop - 0x30u;
    if (prev_top >= rd32(g + 0x0267053Cu)) {
        wr32(g + 0x01A557FCu, prev_top);
    }

    if (rd32(g + 0x01AEFE64u) != 0u) {
        g[0x025EFFCCu] = 1u;
        wr32(g + call_esp, 0x006C2C69u);
        wr32(s + RD_ESP, call_esp);
        sub_42a870(state, 0x0042A870u, memory);
        sa2v_cur_fn = 0x006C2AF0u;
    }

    wr32(s + RD_EBX, saved_ebx);
    wr32(s + RD_EBP, saved_ebp);
    wr32(s + RD_ESI, saved_esi);
    wr32(s + RD_EDI, saved_edi);
    wr32(s + RD_ESP, esp0 + 4u);
    return memory;
}
