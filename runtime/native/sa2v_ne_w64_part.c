/* sa2v_ne_w64_part.c (#included by sa2v_ne_obj.c, not compiled on its own): Wave 64 combat & Metal Harbor natives.
 *
 *   bit 10  0x47A560  NE_SLOT_MAIN  Scrap debris MainSub (+ inlined 0x47A1F0 physics)  [MH/RH E_KUMI explosions]
 *   bit 11  0x47A3C0  NE_SLOT_DISP  Scrap debris DisplaySub (frustum pre-cull + inline mtx + direct 0x42E6C0)
 *   bit 12  0x6F6590  NE_SLOT_DISP  KAMOME_Display (Metal Harbor seagulls: 3D frustum sphere cull + inline mtx)
 *   ARM wrap 0x6BBBD0               Chaos Drive / trail ribbon builder + draw + ring update
 *
 * Verified against unpacked sonic2app.exe disassembly (objdump 2026-12-20). */

#include <math.h>

/* Exact SA2 view-space 6-plane frustum sphere cull (matches 0x42F640 / sa2v_bfly.c rd_cull).
 * Returns 1 if sphere (vx, vy, vz, r) in view space is strictly outside the frustum, 0 if visible/undecided. */
static inline int w64_frustum_culled(const uint8_t *g, float vx, float vy, float vz, float r) {
    if (!(ne_rd32(g + 0x025F02D8u) & 0x100u)) return 0;
    if (!(r > 0.0f)) return 0;
    const float a560 = ne_rdf(g + 0x02670560u), a564 = ne_rdf(g + 0x02670564u);
    if (!(a560 > a564)) return 0;
    const float d = r - vz, t2 = (-vz) - r;
    if (a564 >= d) return 1;
    if (a560 < t2) return 1;
    const float k0 = ne_rdf(g + 0x02670300u);
    const float a568 = ne_rdf(g + 0x02670568u), a56c = ne_rdf(g + 0x0267056Cu);
    if ((vx - r) * k0 > a568 * d) return 1;
    if (a56c * d > (vx + r) * k0) return 1;
    const float k4 = ne_rdf(g + 0x02670304u);
    const float a570 = ne_rdf(g + 0x02670570u), a574 = ne_rdf(g + 0x02670574u);
    if (a570 * d < (vy + r) * k4) return 1;
    if ((vy - r) * k4 < d * a574) return 1;
    return 0;
}

/* Exact SA2 BAMS sin/cos from guest table 0x008ACF88 (matches sa2v_skelnat.c skn_sincos_l lean). */
static inline void w64_sincos(const uint8_t *g, uint32_t ang, float *sn, float *cs) {
    const uint32_t a16 = ang & 0xFFFFu;
    const uint32_t si = (a16 >> 4) & 0xFFFu;
    const uint32_t ci = ((a16 + 0x4000u) >> 4) & 0xFFFu;
    const uint32_t fr = a16 & 0xFu;
    float s, c;
    {
        const uint32_t q = si & 0xC00u;
        float a = (q == 0x000u) ? ne_rdf(g + 0x008ACF88u + 4u * si)
                : (q == 0x400u) ? ne_rdf(g + (0x008AEF88u - 4u * si))
                : (q == 0x800u) ? -ne_rdf(g + 0x008AAF88u + 4u * si)
                                : -ne_rdf(g + (0x008B0F88u - 4u * si));
        if (fr) {
            const uint32_t si1 = (si + 1u) & 0xFFFu, q1 = si1 & 0xC00u;
            float b = (q1 == 0x000u) ? ne_rdf(g + 0x008ACF88u + 4u * si1)
                    : (q1 == 0x400u) ? ne_rdf(g + (0x008AEF88u - 4u * si1))
                    : (q1 == 0x800u) ? -ne_rdf(g + 0x008AAF88u + 4u * si1)
                                     : -ne_rdf(g + (0x008B0F88u - 4u * si1));
            s = a + (b - a) * ((float)fr * 0.0625f);
        } else s = a;
    }
    {
        const uint32_t q = ci & 0xC00u;
        float a = (q == 0x000u) ? ne_rdf(g + 0x008ACF88u + 4u * ci)
                : (q == 0x400u) ? ne_rdf(g + (0x008AEF88u - 4u * ci))
                : (q == 0x800u) ? -ne_rdf(g + 0x008AAF88u + 4u * ci)
                                : -ne_rdf(g + (0x008B0F88u - 4u * ci));
        if (fr) {
            const uint32_t ci1 = (ci + 1u) & 0xFFFu, q1 = ci1 & 0xC00u;
            float b = (q1 == 0x000u) ? ne_rdf(g + 0x008ACF88u + 4u * ci1)
                    : (q1 == 0x400u) ? ne_rdf(g + (0x008AEF88u - 4u * ci1))
                    : (q1 == 0x800u) ? -ne_rdf(g + 0x008AAF88u + 4u * ci1)
                                     : -ne_rdf(g + (0x008B0F88u - 4u * ci1));
            c = a + (b - a) * ((float)fr * 0.0625f);
        } else c = a;
    }
    *sn = s; *cs = c;
}

static inline void w64_translate(float m[12], float x, float y, float z) {
    m[3]  += m[0] * x + m[1] * y + m[2]  * z;
    m[7]  += m[4] * x + m[5] * y + m[6]  * z;
    m[11] += m[8] * x + m[9] * y + m[10] * z;
}
static inline void w64_rotx(const uint8_t *g, float m[12], uint32_t ang) {
    float sn, cs; w64_sincos(g, ang, &sn, &cs); const float ns = -sn;
    const float m01 = m[1], m02 = m[2], m11 = m[5], m12 = m[6], m21 = m[9], m22 = m[10];
    m[1] = m02 * sn + m01 * cs;  m[2]  = m02 * cs + m01 * ns;
    m[5] = m11 * cs + m12 * sn;  m[6]  = m11 * ns + m12 * cs;
    m[9] = sn * m22 + m21 * cs;  m[10] = ns * m21 + m22 * cs;
}
static inline void w64_roty(const uint8_t *g, float m[12], uint32_t ang) {
    float sn, cs; w64_sincos(g, ang, &sn, &cs); const float ns = -sn;
    const float m00 = m[0], m02 = m[2], m10 = m[4], m12 = m[6], m20 = m[8], m22 = m[10];
    m[0] = m00 * cs + ns * m02;  m[2]  = m02 * cs + m00 * sn;
    m[4] = ns * m12 + m10 * cs;  m[6]  = m10 * sn + m12 * cs;
    m[8] = ns * m22 + m20 * cs;  m[10] = sn * m20 + cs * m22;
}
static inline void w64_rotz(const uint8_t *g, float m[12], uint32_t ang) {
    float sn, cs; w64_sincos(g, ang, &sn, &cs); const float ns = -sn;
    const float m00 = m[0], m01 = m[1], m10 = m[4], m11 = m[5], m20 = m[8], m21 = m[9];
    m[0] = m01 * sn + m00 * cs;  m[1] = m01 * cs + m00 * ns;
    m[4] = m10 * cs + m11 * sn;  m[5] = m10 * ns + m11 * cs;
    m[8] = sn * m21 + m20 * cs;  m[9] = ns * m20 + m21 * cs;
}

uint32_t sa2v_w64_st[18];   /* 0:47a560, 1/2:47a3c0 c/d, 3/4:6f6590 c/d, 5/6:6bbbd0 c/d, 7:fb, 8/9:47a230 c/d, 10/11:5011b0 c/d, 12:487d10 sk, 13:6f3300, 14:6f6070, 15:6c7ae0 fast, 16/17:4f9da0 c/d */

/* ---- bit 10: 0x47A560 scrap debris MainSub (+ inlined 0x47A1F0 physics) ---- */
static void nat_47a560(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    const uint32_t p = ne_rd32(g + task + 0x40u);
    if (!p) return;
    const int8_t st = (int8_t)g[p];
    if (st == 0) {
        if (g[0x0174AFF7u] != 0) return;
    } else if (st != 2) {
        return;
    }
    const uint16_t cw = ne_rd16((const uint8_t *)c->s + NE_CW);
    if (__builtin_expect((cw & 0xF00u) != 0, 0)) {
        sa2v_w64_st[7]++; c->fell_back = 1;
        ne_call_cdecl(c, 0x0047A560u, 1, &task);
        return;
    }
    sa2v_w64_st[0]++;
    const uint16_t cnt = ne_rd16(g + p + 2u);
    ne_wr16(g + p + 2u, (uint16_t)(cnt + 1u));
    if ((int16_t)cnt >= 0x78) {
        ne_wr32(g + p + 0x38u, 0u);
        ne_wr32(g + p + 0x34u, 0u);
        ne_call_cdecl(c, DELETE_OBJ, 1, &task);
        return;
    }
    /* Inlined 0x47A1F0(p) */
    const float grav = (float)ne_rdd(g + 0x00905718u);   /* 0.08999999612569809 */
    const float vy = ne_rdf(g + p + 0x20u) - grav;
    ne_wr32(g + p + 0x10u, ne_rd32(g + p + 0x10u) + ne_rd32(g + p + 0x04u));
    ne_wr32(g + p + 0x14u, ne_rd32(g + p + 0x14u) + ne_rd32(g + p + 0x08u));
    ne_wr32(g + p + 0x18u, ne_rd32(g + p + 0x18u) + ne_rd32(g + p + 0x0Cu));
    ne_wrf(g + p + 0x20u, vy);
    ne_wrf(g + p + 0x28u, ne_rdf(g + p + 0x1Cu) + ne_rdf(g + p + 0x28u));
    ne_wrf(g + p + 0x2Cu, vy + ne_rdf(g + p + 0x2Cu));
    ne_wrf(g + p + 0x30u, ne_rdf(g + p + 0x24u) + ne_rdf(g + p + 0x30u));
}

/* ---- bit 11: 0x47A3C0 scrap debris DisplaySub ---- */
#if defined(__arm__)
extern void *sub_42e6c0(void *, uint32_t, void *);
extern void *sub_7808b0(void *, uint32_t, void *);
extern void *sub_487060(void *, uint32_t, void *);
extern void *sub_780870(void *, uint32_t, void *);
extern void *sub_795790(void *, uint32_t, void *);
extern void *sub_782320(void *, uint32_t, void *);
static int w73_append_mdl29(void *state, uint8_t *g, uint32_t esp, const float M[12], uint32_t mdl, uint32_t tlist, uint32_t tint, int mode_ovr);
#endif
static void nat_47a3c0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t p = ne_rd32(g + task + 0x40u);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    const uint32_t mdl = p ? ne_rd32(g + p + 0x38u) : 0u;
    if (__builtin_expect((cw & 0xF00u) != 0 || !p || !M0 || !mdl || c->dry, 0)) {
        sa2v_w64_st[7]++; c->fell_back = 1;
        ne_call_cdecl(c, 0x0047A3C0u, 1, &task);
        return;
    }
    const float px = ne_rdf(g + p + 0x28u), py = ne_rdf(g + p + 0x2Cu), pz = ne_rdf(g + p + 0x30u);
    float m[12]; memcpy(m, g + M0, 48u);
    /* Conservative sphere pre-cull in view space BEFORE matrix push + Euler rotations + 0x42E6C0 */
    const float vx = m[0] * px + m[1] * py + m[2]  * pz + m[3];
    const float vy = m[4] * px + m[5] * py + m[6]  * pz + m[7];
    const float vz = m[8] * px + m[9] * py + m[10] * pz + m[11];
    const float mr = ne_rdf(g + mdl + 0x14u);
    if (mr > 0.0f && mr < 1000.0f) {
        const float cx = ne_rdf(g + mdl + 0x08u), cy = ne_rdf(g + mdl + 0x0Cu), cz = ne_rdf(g + mdl + 0x10u);
        const float cdist = (cx != 0.0f || cy != 0.0f || cz != 0.0f) ? __builtin_sqrtf(cx * cx + cy * cy + cz * cz) : 0.0f;
        /* Scale by upper bound of matrix row norm (usually 1.0f for view matrix) */
        const float n2 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
        const float msc = (n2 > 0.99f && n2 < 1.01f) ? 1.0f : (__builtin_sqrtf(n2) + 0.05f);
        if (w64_frustum_culled(g, vx, vy, vz, (mr + cdist) * msc + 1.0f)) {
            sa2v_w64_st[1]++;
            return;
        }
    }
    sa2v_w64_st[2]++;
    m[3] = vx; m[7] = vy; m[11] = vz;
    const uint32_t az = ne_rd32(g + p + 0x18u), ax = ne_rd32(g + p + 0x10u), ay = ne_rd32(g + p + 0x14u);
    if (az) w64_rotz(g, m, az);
    if (ax) w64_rotx(g, m, ax);
    if (ay) w64_roty(g, m, ay);
#if defined(__arm__)
    /* Wave 79: batch tiny untextured vt=0x29 scrap debris (48-150 pieces/bomb!) into 1 W71 draw instead of 48-150 sub_42e6c0 draws! */
    if (ne_rd32(g + 0x01A55798u) == 0u && w73_append_mdl29(s, g, c->sp, m, mdl, 0x00010000u, 0xFFFFFFFFu, -1))
        return;
#endif
    uint32_t M = M0;
    const uint32_t Mnext = M0 + 0x30u;
    if (Mnext <= ne_rd32(g + 0x02670588u)) {
        M = Mnext;
        ne_wr32(g + 0x01A557FCu, M);
    }
    memcpy(g + M, m, 48u);
    /* Call 0x42E6C0(EAX = mdl) */
    const uint32_t sp0 = c->sp;
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u);
    ne_wr32(s + NE_ESP, sp0 - 4u);
    ne_wr32(s + NE_EAX, mdl);
#if defined(__arm__)
    sub_42e6c0(s, 0x0042E6C0u, g);
#else
    __remill_function_call(s, 0x0042E6C0u, g);
#endif
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(s + NE_ESP, sp0);
    const uint32_t Mpop = ne_rd32(g + 0x01A557FCu) - 0x30u;
    if (Mpop >= ne_rd32(g + 0x0267053Cu)) ne_wr32(g + 0x01A557FCu, Mpop);
}

/* ---- bit 12: 0x6F6590 KAMOME_Display (Metal Harbor seagulls: Tier 2 single-draw CPU-skinned flock batch!) ---- */
typedef struct { float x, y, z; uint32_t col; uint8_t bone, p0, p1, p2; } sg_uvtx_t;
typedef struct { uint16_t vi; uint16_t pad; float u, v; } sg_corn_t;
static struct {
    int ready;
    uint32_t n_uv, n_tri;
    sg_uvtx_t uv[64];
    sg_corn_t cn[128 * 3];
    float npos[5][3];
    uint32_t rot_ptr[5];
    uint32_t rot_cnt[5];
    float max_f;
    float pose[64][64][3];
} sg_geo;

static int sg_init_geo(const uint8_t *g) {
    static const uint32_t node_va[5] = { 0x00AFADC8u, 0x00AFA9D4u, 0x00AFA868u, 0x00AFA6FCu, 0x00AFA590u };
    const uint32_t mdata = ne_rd32(g + 0x00AFAC5Cu);
    if (mdata < 0x10000u || mdata >= 0x10000000u) return 0;
    sg_geo.n_uv = 0u; sg_geo.n_tri = 0u;
    for (unsigned bi = 0u; bi < 5u; bi++) {
        const uint32_t nv = node_va[bi];
        const uint32_t mdl = ne_rd32(g + nv + 4u);
        if (mdl < 0x10000u) return 0;
        sg_geo.npos[bi][0] = ne_rdf(g + nv + 8u);
        sg_geo.npos[bi][1] = ne_rdf(g + nv + 12u);
        sg_geo.npos[bi][2] = ne_rdf(g + nv + 16u);
        sg_geo.rot_ptr[bi] = ne_rd32(g + mdata + 16u * bi + 4u);
        sg_geo.rot_cnt[bi] = ne_rd32(g + mdata + 16u * bi + 12u);
        const uint32_t vtx_desc = ne_rd32(g + mdl);
        const uint32_t opq = ne_rd32(g + mdl + 8u);
        if (!vtx_desc || !opq) return 0;
        uint32_t pos_p = 0u, col_p = 0u, uv_p = 0u, pos_n = 0u, col_n = 0u, uv_n = 0u;
        for (uint32_t vd = vtx_desc; ; vd += 16u) {
            const uint8_t attr = g[vd];
            if (attr == 0xFFu) break;
            const uint32_t cnt = ne_rd16(g + vd + 2u);
            const uint32_t ptr = ne_rd32(g + vd + 8u);
            if (attr == 1u) { pos_p = ptr; pos_n = cnt; }
            else if (attr == 3u) { col_p = ptr; col_n = cnt; }
            else if (attr == 5u) { uv_p = ptr; uv_n = cnt; }
        }
        if (!pos_p || !col_p || !uv_p || !pos_n || !col_n || !uv_n) return 0;
        const uint32_t base_uv = sg_geo.n_uv;
        if (base_uv + pos_n > 64u) return 0;
        for (uint32_t k = 0u; k < pos_n; k++) {
            sg_uvtx_t *u = &sg_geo.uv[base_uv + k];
            u->x = ne_rdf(g + pos_p + 12u * k + 0u);
            u->y = ne_rdf(g + pos_p + 12u * k + 4u);
            u->z = ne_rdf(g + pos_p + 12u * k + 8u);
            const uint32_t rawc = ne_rd32(g + col_p + 4u * (k < col_n ? k : 0u));
            u->col = (rawc >> 8) | (rawc << 24);
            u->bone = (uint8_t)bi;
        }
        sg_geo.n_uv += pos_n;
        const uint32_t prim_p = ne_rd32(g + opq + 8u);
        const uint32_t prim_sz = ne_rd32(g + opq + 12u);
        uint32_t off = 0u;
        while (off < prim_sz) {
            const uint8_t cmd = g[prim_p + off++];
            if (cmd == 0u) break;
            if (off + 2u > prim_sz) break;
            const uint16_t cnt = (uint16_t)(((uint16_t)g[prim_p + off] << 8) | (uint16_t)g[prim_p + off + 1u]);
            off += 2u;
            if (cmd != 0x98u && cmd != 0x90u) return 0;
            if (off + 3u * (uint32_t)cnt > prim_sz) return 0;
            if (cmd == 0x90u) {
                for (uint32_t t = 0u; t + 2u < cnt; t += 3u) {
                    if (sg_geo.n_tri >= 128u) return 0;
                    for (unsigned j = 0u; j < 3u; j++) {
                        const uint32_t pi = g[prim_p + off + 3u * (t + j) + 0u];
                        const uint32_t ui = g[prim_p + off + 3u * (t + j) + 2u];
                        if (pi >= pos_n || ui >= uv_n) return 0;
                        sg_corn_t *cn = &sg_geo.cn[3u * sg_geo.n_tri + j];
                        cn->vi = (uint16_t)(base_uv + pi);
                        cn->u  = (float)(int16_t)ne_rd16(g + uv_p + 4u * ui + 0u) * (1.0f / 255.0f);
                        cn->v  = (float)(int16_t)ne_rd16(g + uv_p + 4u * ui + 2u) * (1.0f / 255.0f);
                    }
                    sg_geo.n_tri++;
                }
            } else { /* 0x98 triangle strip */
                for (uint32_t t = 0u; t + 2u < cnt; t++) {
                    if (sg_geo.n_tri >= 128u) return 0;
                    const uint32_t idx3[3] = { t, (t & 1u) ? (t + 2u) : (t + 1u), (t & 1u) ? (t + 1u) : (t + 2u) };
                    for (unsigned j = 0u; j < 3u; j++) {
                        const uint32_t pi = g[prim_p + off + 3u * idx3[j] + 0u];
                        const uint32_t ui = g[prim_p + off + 3u * idx3[j] + 2u];
                        if (pi >= pos_n || ui >= uv_n) return 0;
                        sg_corn_t *cn = &sg_geo.cn[3u * sg_geo.n_tri + j];
                        cn->vi = (uint16_t)(base_uv + pi);
                        cn->u  = (float)(int16_t)ne_rd16(g + uv_p + 4u * ui + 0u) * (1.0f / 255.0f);
                        cn->v  = (float)(int16_t)ne_rd16(g + uv_p + 4u * ui + 2u) * (1.0f / 255.0f);
                    }
                    sg_geo.n_tri++;
                }
            }
            off += 3u * (uint32_t)cnt;
        }
    }
    sg_geo.ready = (sg_geo.n_uv > 0u && sg_geo.n_tri > 0u) ? 1 : -1;
    if (sg_geo.ready == 1) {
        /* Wave 71C: pre-bake 64-phase bird-local wing-pose LUT so nat_6f6590 applies only 1 root matrix B[0] per bird! */
        uint32_t max_rc = 1u;
        for (unsigned bi = 1u; bi < 5u; bi++) if (sg_geo.rot_cnt[bi] > max_rc) max_rc = sg_geo.rot_cnt[bi];
        sg_geo.max_f = (float)(max_rc > 1u ? (max_rc - 1u) : 1u);
        static const uint8_t par[5] = { 0, 0, 1, 0, 3 };
        for (unsigned ph = 0u; ph < 64u; ph++) {
            const float af = ((float)ph * sg_geo.max_f) * (1.0f / 63.0f);
            float B[5][12];
            memset(B[0], 0, 48u); B[0][0] = B[0][5] = B[0][10] = 1.0f;
            for (unsigned bi = 1u; bi < 5u; bi++) {
                memcpy(B[bi], B[par[bi]], 48u);
                w64_translate(B[bi], sg_geo.npos[bi][0], sg_geo.npos[bi][1], sg_geo.npos[bi][2]);
                uint32_t ang[3];
                const uint32_t rp = sg_geo.rot_ptr[bi], rc = sg_geo.rot_cnt[bi];
                if (!rp || !rc) { ang[0] = ang[1] = ang[2] = 0u; }
                else {
                    int32_t k = (int32_t)af; if (k < 0) k = 0;
                    if ((uint32_t)k >= rc - 1u) {
                        const uint32_t p = rp + 16u * (rc - 1u);
                        ang[0] = ne_rd32(g + p + 4u); ang[1] = ne_rd32(g + p + 8u); ang[2] = ne_rd32(g + p + 12u);
                    } else {
                        const float t = af - (float)k;
                        const uint32_t p0 = rp + 16u * (uint32_t)k, p1 = p0 + 16u;
                        for (unsigned a = 0u; a < 3u; a++) {
                            const int32_t a0 = (int32_t)ne_rd32(g + p0 + 4u + 4u * a);
                            const int32_t a1 = (int32_t)ne_rd32(g + p1 + 4u + 4u * a);
                            ang[a] = (uint32_t)(a0 + (int32_t)((float)(a1 - a0) * t));
                        }
                    }
                }
                if (ang[2]) w64_rotz(g, B[bi], ang[2]);
                if (ang[1]) w64_roty(g, B[bi], ang[1]);
                if (ang[0]) w64_rotx(g, B[bi], ang[0]);
            }
            for (uint32_t vi = 0u; vi < sg_geo.n_uv; vi++) {
                const sg_uvtx_t *u = &sg_geo.uv[vi];
                const float *m = B[u->bone];
                sg_geo.pose[ph][vi][0] = m[0] * u->x + m[1] * u->y + m[2]  * u->z + m[3];
                sg_geo.pose[ph][vi][1] = m[4] * u->x + m[5] * u->y + m[6]  * u->z + m[7];
                sg_geo.pose[ph][vi][2] = m[8] * u->x + m[9] * u->y + m[10] * u->z + m[11];
            }
        }
    }
    return sg_geo.ready == 1;
}

static inline void sg_lerp_rot(const uint8_t *g, unsigned bi, float af, uint32_t out[3]) {
    const uint32_t rp = sg_geo.rot_ptr[bi], rc = sg_geo.rot_cnt[bi];
    if (!rp || !rc) { out[0] = out[1] = out[2] = 0u; return; }
    int32_t k = (int32_t)af;
    if (k < 0) k = 0;
    if ((uint32_t)k >= rc - 1u) {
        const uint32_t p = rp + 16u * (rc - 1u);
        out[0] = ne_rd32(g + p + 4u); out[1] = ne_rd32(g + p + 8u); out[2] = ne_rd32(g + p + 12u);
        return;
    }
    const float t = af - (float)k;
    const uint32_t p0 = rp + 16u * (uint32_t)k, p1 = p0 + 16u;
    for (unsigned a = 0u; a < 3u; a++) {
        const int32_t a0 = (int32_t)ne_rd32(g + p0 + 4u + 4u * a);
        const int32_t a1 = (int32_t)ne_rd32(g + p1 + 4u + 4u * a);
        out[a] = (uint32_t)(a0 + (int32_t)((float)(a1 - a0) * t));
    }
}

static void nat_6f6590(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    const uint32_t d2 = ne_rd32(g + task + 0x38u);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect((cw & 0xF00u) != 0 || !d1 || !d2 || !M0 || c->dry, 0)) {
        sa2v_w64_st[7]++; c->fell_back = 1;
        ne_call_cdecl(c, 0x006F6590u, 1, &task);
        return;
    }
    const int32_t n = (int32_t)ne_rd32(g + d2 + 4u);
    const uint32_t arr = ne_rd32(g + d2);
    if (n <= 0 || !arr) return;

    float flock[12]; memcpy(flock, g + M0, 48u);
    w64_translate(flock, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu));
    const uint32_t fl_ry = ne_rd32(g + d1 + 0x0Cu);
    if (fl_ry) w64_roty(g, flock, fl_ry);

    const float f_n2 = flock[0] * flock[0] + flock[1] * flock[1] + flock[2] * flock[2];
    const float rad = ((f_n2 > 0.99f && f_n2 < 1.01f) ? 22.0f : (22.0f * __builtin_sqrtf(f_n2) + 4.0f));

    uint32_t vis_b[64];
    float vis_v[64][3];
    uint32_t n_vis = 0u;
    int overflow = 0;
    for (int32_t i = 0; i < n; i++) {
        const uint32_t b = arr + (uint32_t)i * 0x40u;
        const float bx = ne_rdf(g + b + 0u), by = ne_rdf(g + b + 4u), bz = ne_rdf(g + b + 8u);
        const float vx = flock[0] * bx + flock[1] * by + flock[2]  * bz + flock[3];
        const float vy = flock[4] * bx + flock[5] * by + flock[6]  * bz + flock[7];
        const float vz = flock[8] * bx + flock[9] * by + flock[10] * bz + flock[11];
        if (-vz < -25.0f || w64_frustum_culled(g, vx, vy, vz, rad)) {
            sa2v_w64_st[3]++;
            continue;
        }
        sa2v_w64_st[4]++;
        if (n_vis < 64u) {
            vis_b[n_vis] = b; vis_v[n_vis][0] = vx; vis_v[n_vis][1] = vy; vis_v[n_vis][2] = vz;
            n_vis++;
        } else {
            overflow = 1;
        }
    }
    if (!n_vis) return;

#if defined(__arm__)
    extern uint32_t sa2v_cdw_setup_gc_mat(void *state, uint8_t *g, uint32_t model) __attribute__((weak));
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    /* Wave 68B: seagulls (0x00AFAA0C) are 100% opaque (opq=1, trs=0), so deferred transparent queue 0x01934760 does NOT block Tier 2! */
    if (!overflow && &sa2v_cdw_setup_gc_mat && &sa2v_d3d9_up_trilist &&
        ne_rd32(g + 0x01A55798u) == 0u && (g[0x025EFEE0u] & 1u) &&
        ne_rd32(g + 0x01D19C48u) == 0u &&
        (sg_geo.ready == 1 || (sg_geo.ready == 0 && sg_init_geo(g)))) {
        ne_wr32(g + ne_rd32(g + 0x02670544u) + 0x20u, 0x00AFA470u);
        const uint32_t vd = sa2v_cdw_setup_gc_mat(s, g, 0x00AFAA0Cu);
        if (vd) {
            typedef struct { float x, y, z; uint32_t col; float u, v; } sg_out_v;
            static sg_out_v sg_vbuf[64u * 3u * 40u];
            const uint32_t n_uv = sg_geo.n_uv, n_cn = 3u * sg_geo.n_tri;
            sg_out_v *out = sg_vbuf;
            for (uint32_t k = 0u; k < n_vis; k++) {
                const uint32_t b = vis_b[k];
                float B0[12];
                memcpy(B0, flock, 48u);
                B0[3] = vis_v[k][0]; B0[7] = vis_v[k][1]; B0[11] = vis_v[k][2];
                const uint32_t ry = ne_rd32(g + b + 0x2Cu);
                const uint32_t rx = 0xFFFFFE00u - ne_rd32(g + b + 0x28u);
                const uint32_t rz = ne_rd32(g + b + 0x30u);
                if (ry) w64_roty(g, B0, ry);
                if (rx) w64_rotx(g, B0, rx);
                if (rz) w64_rotz(g, B0, rz);
                const float af = ne_rdf(g + b + 0x34u);
                int32_t ph = (int32_t)(af * (63.0f / sg_geo.max_f) + 0.5f);
                if (ph < 0) ph = 0; else if (ph > 63) ph = 63;
                const float (*lp)[3] = sg_geo.pose[ph];
                float tx[64], ty[64], tz[64];
                for (uint32_t vi = 0u; vi < n_uv; vi++) {
                    const float ux = lp[vi][0], uy = lp[vi][1], uz = lp[vi][2];
                    tx[vi] = B0[0] * ux + B0[1] * uy + B0[2]  * uz + B0[3];
                    ty[vi] = B0[4] * ux + B0[5] * uy + B0[6]  * uz + B0[7];
                    tz[vi] = B0[8] * ux + B0[9] * uy + B0[10] * uz + B0[11];
                }
                for (uint32_t ci = 0u; ci < n_cn; ci++) {
                    const sg_corn_t *cn = &sg_geo.cn[ci];
                    const uint32_t vi = cn->vi;
                    out->x = tx[vi]; out->y = ty[vi]; out->z = tz[vi];
                    out->col = sg_geo.uv[vi].col; out->u = cn->u; out->v = cn->v;
                    out++;
                }
            }
            if (sa2v_d3d9_up_trilist((const uint8_t *)sg_vbuf, n_vis * sg_geo.n_tri, 24u, vd)) {
                const uint32_t dev = ne_rd32(g + 0x01A557C0u);
                if (dev >= 0x10000u) { ne_wr32(g + dev + 0x60u, vd); ne_wr32(g + dev + 0x64u, 0u); }
                return;
            }
        }
    }
#else
    (void)overflow; (void)vis_b; (void)vis_v;
#endif

    const uint32_t lim = ne_rd32(g + 0x02670588u);
    uint32_t M1 = M0;
    if (M1 + 0x30u <= lim) { M1 += 0x30u; memcpy(g + M1, flock, 48u); }
    ne_wr32(g + ne_rd32(g + 0x02670544u) + 0x20u, 0x00AFA470u);
    uint32_t M2 = M1;
    if (M2 + 0x30u <= lim) { M2 += 0x30u; memcpy(g + M2, flock, 48u); }
    ne_wr32(g + 0x01A557FCu, M2);

    const uint32_t sp0 = c->sp;
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    for (int32_t i = 0; i < n; i++) {
        const uint32_t b = arr + (uint32_t)i * 0x40u;
        const float bx = ne_rdf(g + b + 0u), by = ne_rdf(g + b + 4u), bz = ne_rdf(g + b + 8u);
        const float vx = flock[0] * bx + flock[1] * by + flock[2]  * bz + flock[3];
        const float vy = flock[4] * bx + flock[5] * by + flock[6]  * bz + flock[7];
        const float vz = flock[8] * bx + flock[9] * by + flock[10] * bz + flock[11];
        if (-vz < -25.0f || w64_frustum_culled(g, vx, vy, vz, rad)) continue;
        float bm[12]; memcpy(bm, flock, 48u);
        bm[3] = vx; bm[7] = vy; bm[11] = vz;
        const uint32_t ry = ne_rd32(g + b + 0x2Cu);
        const uint32_t rx = 0xFFFFFE00u - ne_rd32(g + b + 0x28u);
        const uint32_t rz = ne_rd32(g + b + 0x30u);
        if (ry) w64_roty(g, bm, ry);
        if (rx) w64_rotx(g, bm, rx);
        if (rz) w64_rotz(g, bm, rz);
        const uint32_t curM = ne_rd32(g + 0x01A557FCu);
        memcpy(g + curM, bm, 48u);
        ne_wr32(g + sp0 - 4u, ne_rd32(g + b + 0x34u));
        ne_wr32(g + sp0 - 8u, 0x00AFADC8u);
        ne_wr32(g + sp0 - 12u, 0xFFFFFFF0u);
        ne_wr32(s + NE_ECX, 0x00AFAC5Cu);
        ne_wr32(s + NE_ESP, sp0 - 12u);
#if defined(__arm__)
        sub_7808b0(s, 0x007808B0u, g);
#else
        __remill_function_call(s, 0x007808B0u, g);
#endif
    }
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(s + NE_ESP, sp0);

    const uint32_t Mpop = ne_rd32(g + 0x01A557FCu) - 0x60u;
    if (Mpop >= ne_rd32(g + 0x0267053Cu)) ne_wr32(g + 0x01A557FCu, Mpop);
}

/* ---- bit 13: 0x47A230 fading scrap debris DisplaySub (exact -c sphere frustum cull + inline mtx) ---- */
static void nat_47a230(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t p = ne_rd32(g + task + 0x40u);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    const uint32_t mdl = p ? ne_rd32(g + p + 0x38u) : 0u;
    if (__builtin_expect((cw & 0xF00u) != 0 || !p || !M0 || !mdl || c->dry, 0)) {
        sa2v_w64_st[7]++; c->fell_back = 1;
        ne_call_cdecl(c, 0x0047A230u, 1, &task);
        return;
    }
    const float px = ne_rdf(g + p + 0x28u), py = ne_rdf(g + p + 0x2Cu), pz = ne_rdf(g + p + 0x30u);
    float m[12]; memcpy(m, g + M0, 48u);
    const float vx = m[0] * px + m[1] * py + m[2]  * pz + m[3];
    const float vy = m[4] * px + m[5] * py + m[6]  * pz + m[7];
    const float vz = m[8] * px + m[9] * py + m[10] * pz + m[11];
    const float mr = ne_rdf(g + mdl + 0x14u);
    if (mr > 0.0f && mr < 1000.0f) {
        const float n2 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
        const float msc = (n2 > 0.99f && n2 < 1.01f) ? 1.0f : (__builtin_sqrtf(n2) + 0.05f);
        if (w64_frustum_culled(g, vx, vy, vz, mr * msc + 1.0f)) {
            sa2v_w64_st[8]++;
            return;
        }
    }
    sa2v_w64_st[9]++;
    const uint8_t st = g[p];
    const int fade = (st == 1u || st == 3u);
    uint32_t sv_2d4 = 0u, sv_268 = 0u;
    const uint32_t z0 = ne_rd32(g + 0x008AF004u);
    if (fade) {
        sv_2d4 = ne_rd32(g + 0x025F02D4u);
        sv_268 = ne_rd32(g + 0x025F0268u);
        ne_wr32(g + 0x01DEB6A0u, sv_2d4);
        ne_wr32(g + 0x025F02D4u, sv_2d4 | 0x800u);
        ne_wr32(g + 0x01DEB6A8u, sv_268);
        const float a = (float)((double)(int16_t)ne_rd16(g + p + 2u) / ne_rdd(g + 0x00905028u));
        ne_wrf(g + 0x025EFFD0u, a);
        ne_wr32(g + 0x025EFFD4u, z0); ne_wr32(g + 0x025EFFD8u, z0); ne_wr32(g + 0x025EFFDCu, z0);
    }
    ne_wr32(g + ne_rd32(g + 0x02670544u) + 0x20u, ne_rd32(g + p + 0x34u));
    uint32_t M = M0;
    const uint32_t Mnext = M0 + 0x30u;
    if (Mnext <= ne_rd32(g + 0x02670588u)) { M = Mnext; ne_wr32(g + 0x01A557FCu, M); }
    m[3] = vx; m[7] = vy; m[11] = vz;
    const uint32_t az = ne_rd32(g + p + 0x18u), ax = ne_rd32(g + p + 0x10u), ay = ne_rd32(g + p + 0x14u);
    if (az) w64_rotz(g, m, az);
    if (ax) w64_rotx(g, m, ax);
    if (ay) w64_roty(g, m, ay);
    w64_translate(m, -ne_rdf(g + mdl + 0x08u), -ne_rdf(g + mdl + 0x0Cu), -ne_rdf(g + mdl + 0x10u));
    memcpy(g + M, m, 48u);
    const uint32_t sp0 = c->sp;
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u);
    ne_wr32(s + NE_ESP, sp0 - 4u);
    ne_wr32(s + NE_EAX, mdl);
#if defined(__arm__)
    sub_42e6c0(s, 0x0042E6C0u, g);
#else
    __remill_function_call(s, 0x0042E6C0u, g);
#endif
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(s + NE_ESP, sp0);
    const uint32_t Mpop = ne_rd32(g + 0x01A557FCu) - 0x30u;
    if (Mpop >= ne_rd32(g + 0x0267053Cu)) ne_wr32(g + 0x01A557FCu, Mpop);
    if (fade) {
        ne_wr32(g + 0x025EFFD0u, z0); ne_wr32(g + 0x025EFFD4u, z0);
        ne_wr32(g + 0x025EFFD8u, z0); ne_wr32(g + 0x025EFFDCu, z0);
        ne_wr32(g + 0x025F0268u, sv_268); ne_wr32(g + 0x025F02D4u, sv_2d4);
    }
}

/* ---- bit 14: 0x5011B0 E_KUMI_Display (early state-2 skip + 6-plane frustum cull + inline mtx) ---- */
static void nat_5011b0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t esi = ne_rd32(g + task + 0x34u);
    const uint32_t edi = ne_rd32(g + task + 0x38u);
    const uint32_t M0  = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect((cw & 0xF00u) != 0 || !esi || !edi || !M0 || c->dry, 0)) {
        sa2v_w64_st[7]++; c->fell_back = 1;
        ne_call_cdecl(c, 0x005011B0u, 1, &task);
        return;
    }
    const uint8_t st = g[esi];
    /* Dormant/hidden state 2 draws nothing: skip BOTH 0x487060 light palette switches! */
    if (st == 2u) { sa2v_w64_st[10]++; return; }
    const float px = ne_rdf(g + esi + 0x14u), py = ne_rdf(g + esi + 0x18u), pz = ne_rdf(g + esi + 0x1Cu);
    float m[12]; memcpy(m, g + M0, 48u);
    const float vx = m[0] * px + m[1] * py + m[2]  * pz + m[3];
    const float vy = m[4] * px + m[5] * py + m[6]  * pz + m[7];
    const float vz = m[8] * px + m[9] * py + m[10] * pz + m[11];
    const float n2 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
    const float msc = (n2 > 0.99f && n2 < 1.01f) ? 1.0f : (__builtin_sqrtf(n2) + 0.05f);
    /* Conservative 45.0f sphere cull (game uses 0x7983F0 with 40.0f cone) */
    if (w64_frustum_culled(g, vx, vy, vz, 45.0f * msc)) {
        sa2v_w64_st[10]++;
        return;
    }
    sa2v_w64_st[11]++;
    const uint32_t sp0 = c->sp;
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    /* Call 0x487060(EAX = 8) */
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u);
    ne_wr32(s + NE_ESP, sp0 - 4u);
    ne_wr32(s + NE_EAX, 8u);
#if defined(__arm__)
    sub_487060(s, 0x00487060u, g);
#else
    __remill_function_call(s, 0x00487060u, g);
#endif
    const uint8_t kind = g[esi + 1u];
    const uint32_t tl = (kind == 4u) ? 0x014AC860u : (kind == 7u) ? 0x014AEFB8u : (kind == 6u) ? 0x014B1088u : 0x014AAC64u;
    ne_wr32(g + ne_rd32(g + 0x02670544u) + 0x20u, tl);
    const int is_fade = (st == 3u || st == 4u);
    static const uint32_t kumi_hdr[7] = { 0x014AACDCu, 0x014AAD98u, 0x014AB3C4u, 0x014AB704u, 0x014ABBECu, 0x014ABDE8u, 0x014AC530u };
    if (is_fade) {
        for (int i = 0; i < 7; i++) ne_wr16(g + kumi_hdr[i], (uint16_t)(ne_rd16(g + kumi_hdr[i]) | 0x0800u));
        memcpy(g + 0x025EFFD0u, g + edi + 0xACu, 16u);
    }
    /* Push matrix + translate + rotY(ry + 0x4000) + optional kind==5 scale(s, 1, s) */
    uint32_t M = ne_rd32(g + 0x01A557FCu);
    const uint32_t Mnext = M + 0x30u;
    if (Mnext <= ne_rd32(g + 0x02670588u)) { M = Mnext; ne_wr32(g + 0x01A557FCu, M); }
    m[3] = vx; m[7] = vy; m[11] = vz;
    const uint32_t ry = ne_rd32(g + esi + 0x0Cu) + 0x4000u;
    if (ry) w64_roty(g, m, ry);
    if (kind == 5u) {
        const float sc = ne_rdf(g + edi + 0x98u);
        m[0] *= sc; m[4] *= sc; m[8]  *= sc;
        m[2] *= sc; m[6] *= sc; m[10] *= sc;
    }
    memcpy(g + M, m, 48u);
    if (g[edi + 0x1F0u] == 2u) {
        ne_wr32(g + sp0 - 4u, 0x0042E660u);
        ne_wr32(g + sp0 - 8u, ne_rd32(g + edi + 0x1E0u));
        ne_wr32(g + sp0 - 12u, ne_rd32(g + edi + 0x1FCu));
        ne_wr32(g + sp0 - 16u, 0xFFFFFFF0u);
        ne_wr32(s + NE_ESI, edi + 0x200u);
        ne_wr32(s + NE_ESP, sp0 - 16u);
#if defined(__arm__)
        sub_782320(s, 0x00782320u, g);
#else
        __remill_function_call(s, 0x00782320u, g);
#endif
    } else if (kind != 7u || ne_rd32(g + 0x0174B03Cu) > 2u) {
        const int32_t aidx = (int8_t)g[edi + 0x1F2u];
        const uint32_t mptr = ne_rd32(g + ne_rd32(g + edi + 0x1F8u) + (uint32_t)(aidx * 16));
        ne_wr32(g + sp0 - 4u, ne_rd32(g + edi + 0x1E0u));
        ne_wr32(g + sp0 - 8u, ne_rd32(g + edi + 0x1FCu));
        ne_wr32(g + sp0 - 12u, 0xFFFFFFF0u);
        ne_wr32(s + NE_ECX, mptr);
        ne_wr32(s + NE_ESP, sp0 - 12u);
#if defined(__arm__)
        sub_780870(s, 0x00780870u, g);
#else
        __remill_function_call(s, 0x00780870u, g);
#endif
    }
    const uint32_t Mpop = ne_rd32(g + 0x01A557FCu) - 0x30u;
    if (Mpop >= ne_rd32(g + 0x0267053Cu)) ne_wr32(g + 0x01A557FCu, Mpop);
    if (is_fade) {
        const uint32_t z0 = ne_rd32(g + 0x008AF004u);
        ne_wr32(g + 0x025EFFD0u, z0); ne_wr32(g + 0x025EFFD4u, z0);
        ne_wr32(g + 0x025EFFD8u, z0); ne_wr32(g + 0x025EFFDCu, z0);
        for (int i = 0; i < 7; i++) ne_wr16(g + kumi_hdr[i], (uint16_t)(ne_rd16(g + kumi_hdr[i]) & 0xF7FFu));
    }
    /* Restore stage default light palette: 0x487060((int8_t)[0x1DE4400]) */
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u);
    ne_wr32(s + NE_ESP, sp0 - 4u);
    ne_wr32(s + NE_EAX, (uint32_t)(int32_t)(int8_t)g[0x01DE4400u]);
#if defined(__arm__)
    sub_487060(s, 0x00487060u, g);
#else
    __remill_function_call(s, 0x00487060u, g);
#endif
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(s + NE_ESP, sp0);
}

/* ---- bit 15: 0x487D10 ComboHUD_Display (zero-cost early exit when no active combo popup) ---- */
static void nat_487d10(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    if (ne_rd32(g + 0x01AEE5ACu) != 0u || g[0x0174AFCEu - 3u] == 0u || g[0x0174B002u] == 1u ||
        g[0x0174B009u] != 0u || g[0x0174AFF9u] == 1u || g[0x0174AFDEu] != 0u) {
        sa2v_w64_st[12]++; return;
    }
    if (ne_rd16(g + 0x01934BE0u) == 0x11u) {
        const uint32_t p = ne_rd32(g + 0x01DEFB60u);
        if (p && (ne_rd32(g + p + 8u) & 0x600u) == 0x600u) { sa2v_w64_st[12]++; return; }
    }
    /* Inline 0x487260(0) -> combo struct; if active item count [ebx+0xA0] <= 0, 0x4874F0 returns immediately! */
    const uint32_t cp = ne_rd32(g + 0x01DE9600u);
    uint32_t idx = 2u;
    if (cp) {
        const uint32_t ch = (uint32_t)(int32_t)(int8_t)g[cp + 1u];
        idx = (ch <= 8u && g[0x004872B0u + ch] == 0u) ? 0u : 1u;
    }
    if ((int32_t)ne_rd32(g + 0x01946EC8u + idx * 0xB4u + 0xA0u) <= 0) {
        sa2v_w64_st[12]++; return;
    }
    ne_call_cdecl(c, 0x00487D10u, 1, &task);
}

/* ---- Wave 66D helpers ---- */
#if defined(__arm__)
extern void *sub_7a89d8(void *, uint32_t, void *);
extern void *sub_4372e0(void *, uint32_t, void *);
extern void *sub_42a870(void *, uint32_t, void *);
extern void *sub_77fb00(void *, uint32_t, void *);
extern void *sub_77d0b0(void *, uint32_t, void *);
extern void *sub_420510(void *, uint32_t, void *);
extern void *sub_6c7600(void *, uint32_t, void *);
extern void *sub_42d340(void *, uint32_t, void *);
extern void *sub_42eb30(void *, uint32_t, void *);
#endif
static inline int32_t w66_guest_rand(ne_ctx *c) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint32_t sp0 = c->sp;
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u);
    ne_wr32(s + NE_ESP, sp0 - 4u);
#if defined(__arm__)
    sub_7a89d8(s, 0x007A89D8u, g);
#else
    __remill_function_call(s, 0x007A89D8u, g);
#endif
    ne_wr32(s + NE_ESP, sp0);
    return (int32_t)ne_rd32(s + NE_EAX);
}
static inline float w66_dist3(float ax, float ay, float az, float bx, float by, float bz) {
    const float dx = ax - bx, dy = ay - by, dz = az - bz;
    const float d2 = dx * dx + dy * dy + dz * dz;
    return (d2 <= 0.025f) ? 0.0f : __builtin_sqrtf(d2);
}

/* ---- bit 16: 0x6F6070 KAMOME_Main (Metal Harbor seagull flock AI/physics, inlining 6F5E50 + 6F59C0) ---- */
static void nat_6f6070(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    const uint32_t d2 = ne_rd32(g + task + 0x38u);
    if (__builtin_expect((cw & 0xF00u) != 0 || !d1 || !d2 || c->dry, 0)) {
        sa2v_w64_st[7]++; c->fell_back = 1;
        ne_call_cdecl(c, 0x006F6070u, 1, &task);
        return;
    }
    if (ne_clip_object(c, task, clip_range(g, task))) return;
    sa2v_w64_st[14]++;
    const uint32_t sp0 = c->sp;
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    int32_t v8 = (int32_t)(ne_rd32(g + d1 + 8u) & 0xFFu);
    if (v8 > 20) v8 = 20;
    ne_wr32(g + d1 + 8u, (uint32_t)v8);
    const float sx = ne_rdf(g + d1 + 0x20u), sy = ne_rdf(g + d1 + 0x24u), sz = ne_rdf(g + d1 + 0x28u);
    if ((double)w66_guest_rand(c) * 3.0517578125e-5 < 0.029999999329447746) {
        const float lx = (float)(((double)w66_guest_rand(c) * 3.0517578125e-5 - 0.5) * (double)sx * 2.0);
        const float ly = (float)(((double)w66_guest_rand(c) * 3.0517578125e-5 - 0.5) * (double)sy * 2.0);
        const float lz = (float)(((double)w66_guest_rand(c) * 3.0517578125e-5 - 0.5) * (double)sz * 2.0);
        float sn = 0.0f, cs = 1.0f;
        const uint32_t fry = ne_rd32(g + d1 + 0x0Cu);
        if (fry) w64_sincos(g, fry, &sn, &cs);
        const float wx = ne_rdf(g + d1 + 0x14u) + lx * cs + lz * sn;
        const float wy = ne_rdf(g + d1 + 0x18u) + ly;
        const float wz = ne_rdf(g + d1 + 0x1Cu) - lx * sn + lz * cs;
        const uint32_t pos_a = sp0 - 0x20u;
        ne_wrf(g + pos_a + 0u, wx); ne_wrf(g + pos_a + 4u, wy); ne_wrf(g + pos_a + 8u, wz);
        ne_wr32(g + sp0 - 0x24u, 0u); ne_wr32(g + sp0 - 0x28u, 0u); ne_wr32(g + sp0 - 0x2Cu, 0u);
        ne_wr32(g + sp0 - 0x30u, 0xFFFFFFF0u);
        ne_wr32(s + NE_EDI, 0xCu); ne_wr32(s + NE_ESI, pos_a);
        ne_wr32(s + NE_ESP, sp0 - 0x30u);
#if defined(__arm__)
        sub_4372e0(s, 0x004372E0u, g);
#else
        __remill_function_call(s, 0x004372E0u, g);
#endif
    }
    const int32_t n = (int32_t)ne_rd32(g + d2 + 4u);
    const uint32_t arr = ne_rd32(g + d2);
    for (int32_t i = 0; i < n && arr; i++) {
        const uint32_t b = arr + (uint32_t)i * 0x40u;
        float px = ne_rdf(g + b + 0x00u), py = ne_rdf(g + b + 0x04u), pz = ne_rdf(g + b + 0x08u);
        float tx = ne_rdf(g + b + 0x0Cu), ty = ne_rdf(g + b + 0x10u), tz = ne_rdf(g + b + 0x14u);
        float vx = ne_rdf(g + b + 0x18u), vy = ne_rdf(g + b + 0x1Cu), vz = ne_rdf(g + b + 0x20u);
        float fspd = ne_rdf(g + b + 0x24u);
        int32_t rx = (int32_t)ne_rd32(g + b + 0x28u), ry = (int32_t)ne_rd32(g + b + 0x2Cu), rz = (int32_t)ne_rd32(g + b + 0x30u);
        const int32_t orx = rx, ory = ry, orz = rz;
        float af = ne_rdf(g + b + 0x34u);
        int32_t rtim = (int32_t)ne_rd32(g + b + 0x38u), ftim = (int32_t)ne_rd32(g + b + 0x3Cu);
        float step = (float)((double)fspd * 5.0);
        if (step < 0.01f && af < 1.0f) step = 0.01f;
        af += step;
        if (af > 9.0f) { do { af -= 9.0f; } while (af >= 9.0f); }
        const float d_delta = w66_dist3(px, py, pz, tx, ty, tz) - w66_dist3(px + vx, py + vy, pz + vz, tx, ty, tz);
        if (ftim != 0) { ftim--; fspd = (float)((double)fspd + 0.007000000216066837); }
        if (d_delta < 0.20000000298023224f && (double)w66_guest_rand(c) * 3.0517578125e-5 < 0.10000000149011612 && ftim == 0) {
            ftim = 6 - (int32_t)((double)w66_guest_rand(c) * 3.0517578125e-5 * -12.0);
        } else {
            vx = (float)((double)vx * 0.9929999709129333);
            vy = (float)((double)vy * 0.9929999709129333);
            vz = (float)((double)vz * 0.9929999709129333);
        }
        vy = (float)((double)vy - 0.0010000000474974513);
        /* Inlined 0x6F5E50 */
        float dx = tx - px, dy = ty - py, dz = tz - pz;
        if ((double)vx * (double)vx + (double)vz * (double)vz > 9.999999747378752e-5) {
            const int32_t at = (int32_t)(atan2((double)dx, (double)dz) * 10430.38043493439);
            const int32_t av = (int32_t)(atan2((double)vx, (double)vz) * 10430.38043493439);
            int16_t df = (int16_t)(at - av);
            if (df > 0x238E || df < -0x238E) {
                const int16_t dc = (df > 0) ? 0x238E : -0x238E;
                float sn, cs; w64_sincos(g, (uint32_t)((int32_t)dc - at + av), &sn, &cs);
                const float ndx = dx * cs + dz * sn, ndz = -dx * sn + dz * cs;
                dx = ndx; dz = ndz; df = dc;
            }
            rz = -(int32_t)df;
        } else {
            rz = (int32_t)(int16_t)(int32_t)((double)(int16_t)rz * 0.9700000286102295);
        }
        const float dl = __builtin_sqrtf(dx * dx + dy * dy + dz * dz);
        if (dl > 1e-4f) {
            const float sc = fspd / dl;
            dx *= sc; dy *= sc; dz *= sc;
            dy = (float)((double)dy * (dy > 0.0f ? 0.5 : 0.7));
            vx += dx; vy += dy; vz += dz;
        }
        fspd = (float)((double)fspd * 0.9649999737739563);
        px += vx; py += vy; pz += vz;
        const float spd = __builtin_sqrtf(vx * vx + vy * vy + vz * vz);
        if (spd > 2.5f) {
            const float k = (float)(2.5 / (double)spd);
            vx *= k; vy *= k; vz *= k;
        }
        const int32_t rdec = rtim--;
        if (w66_dist3(px, py, pz, tx, ty, tz) < 70.0f || rdec <= 0) {
            /* Inlined 0x6F59C0 */
            const double r0 = (double)w66_guest_rand(c) * 3.0517578125e-5;
            const double r1 = (double)w66_guest_rand(c) * 3.0517578125e-5;
            const double r2 = (double)w66_guest_rand(c) * 3.0517578125e-5;
            const float ltz = (float)((r0 - 0.5) * 1.9);
            const float lty = (float)((r1 - 0.5) * 2.0);
            const int32_t k = (int32_t)(r2 * 16.0);
            const uint32_t ang = (uint32_t)(int32_t)((double)k * 90.0 * 182.04444885253906);
            float sn, cs; w64_sincos(g, ang, &sn, &cs);
            tx = (ltz * sn) * sx; ty = lty * sy; tz = (ltz * cs) * sz;
            fspd += (float)(((double)w66_guest_rand(c) * 3.0517578125e-5 + 1.0) * 0.003);
            rtim = 120 - (int32_t)((double)w66_guest_rand(c) * 3.0517578125e-5 * -1000.0);
            ftim = (int32_t)(int8_t)(int32_t)((double)w66_guest_rand(c) * 3.0517578125e-5 * 10.0);
        }
        const float vlen = __builtin_sqrtf(vx * vx + vy * vy + vz * vz);
        if (vlen > 0.001f) {
            const float xz2 = vx * vx + vz * vz;
            const float xz = xz2 > 0.0f ? __builtin_sqrtf(xz2) : 0.0f;
            int16_t nrx = (int16_t)(int32_t)(atan2((double)vy, (double)xz) * 10430.38043493439);
            if (nrx > 0x2AAA) nrx = 0x2AAA; else if (nrx < -0x2AAA) nrx = -0x2AAA;
            rx = (int32_t)nrx;
            ry = (int32_t)(atan2((double)vx, (double)vz) * 10430.38043493439);
        }
        {
            int16_t d;
            d = (int16_t)(rx - orx); if (d > 0x5B0) rx = orx + 0x5B0; else if (d < -0x5B0) rx = orx - 0x5B0;
            d = (int16_t)(ry - ory); if (d > 0x5B0) ry = ory + 0x5B0; else if (d < -0x5B0) ry = ory - 0x5B0;
            d = (int16_t)(rz - orz); if (d > 0x5B0) rz = orz + 0x5B0; else if (d < -0x5B0) rz = orz - 0x5B0;
        }
        ne_wrf(g + b + 0x00u, px); ne_wrf(g + b + 0x04u, py); ne_wrf(g + b + 0x08u, pz);
        ne_wrf(g + b + 0x0Cu, tx); ne_wrf(g + b + 0x10u, ty); ne_wrf(g + b + 0x14u, tz);
        ne_wrf(g + b + 0x18u, vx); ne_wrf(g + b + 0x1Cu, vy); ne_wrf(g + b + 0x20u, vz);
        ne_wrf(g + b + 0x24u, fspd);
        ne_wr32(g + b + 0x28u, (uint32_t)rx); ne_wr32(g + b + 0x2Cu, (uint32_t)ry); ne_wr32(g + b + 0x30u, (uint32_t)rz);
        ne_wrf(g + b + 0x34u, af);
        ne_wr32(g + b + 0x38u, (uint32_t)rtim); ne_wr32(g + b + 0x3Cu, (uint32_t)ftim);
    }
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(s + NE_ESP, sp0);
}

/* ---- bit 17: 0x6C7AE0 Sun / Lens Flare DisplaySub (squared-dist 6C7550 + skips 10 zero-alpha invisible ghosts when dot<=0.6) ---- */
static void nat_6c7ae0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect((cw & 0xF00u) != 0 || !d1 || c->dry, 0)) {
        sa2v_w64_st[7]++; c->fell_back = 1;
        ne_call_cdecl(c, 0x006C7AE0u, 1, &task);
        return;
    }
    const uint32_t cam_idx = ne_rd32(g + 0x01DD92A0u);
    const uint32_t cam = ne_rd32(g + 0x01DD92B0u + 4u * cam_idx);
    if (!cam) return;
    const float cx = ne_rdf(g + cam + 0u), cy = ne_rdf(g + cam + 4u), cz = ne_rdf(g + cam + 8u);
    const float sx = ne_rdf(g + d1 + 0x14u), sy = ne_rdf(g + d1 + 0x18u), sz = ne_rdf(g + d1 + 0x1Cu);
    /* Inlined 0x6C7550 nearest-sun test using squared distance (no 7x 0x77FBD0 calls!) */
    if (g[d1 + 8u] & 1u) {
        const float dx0 = sx - cx, dy0 = sy - cy, dz0 = sz - cz;
        const float d2_0 = dx0 * dx0 + dy0 * dy0 + dz0 * dz0;
        for (uint32_t k = 0; k < 6u; k++) {
            const uint32_t ot = ne_rd32(g + 0x01AEFD98u + 4u * k);
            if (!ot) continue;
            const uint32_t od1 = ne_rd32(g + ot + 0x34u);
            const float ox = ne_rdf(g + od1 + 0x14u) - cx, oy = ne_rdf(g + od1 + 0x18u) - cy, oz = ne_rdf(g + od1 + 0x1Cu) - cz;
            if (ox * ox + oy * oy + oz * oz < d2_0) { sa2v_w64_st[15]++; return; }
        }
    }
    /* Compute dot = normalize(sun - cam) . (RotY(cam_ry) * RotX(cam_rx) * (0,0,-1)) */
    float ux = sx - cx, uy = sy - cy, uz = sz - cz;
    const float ulen = __builtin_sqrtf(ux * ux + uy * uy + uz * uz);
    if (ulen > 0.0f) { const float inv = 1.0f / ulen; ux *= inv; uy *= inv; uz *= inv; }
    float fm[12] = { 1,0,0,0, 0,1,0,0, 0,0,1,0 };
    const uint32_t cry = ne_rd32(g + cam + 0x10u), crx = ne_rd32(g + cam + 0x0Cu);
    if (cry) w64_roty(g, fm, cry);
    if (crx) w64_rotx(g, fm, crx);
    /* fm * (0, 0, -1) = (-fm[2], -fm[6], -fm[10]) */
    const float dot = (-fm[2]) * ux + (-fm[6]) * uy + (-fm[10]) * uz;
    const uint32_t sp0 = c->sp;
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    if (dot > 0.6000000238418579f) {
        /* Staring into the sun: call exact stock 0x6C7600(d1 + 0x14) for glare + all 10 lens flare ghosts */
        ne_wr32(g + sp0 - 4u, d1 + 0x14u);
        ne_wr32(g + sp0 - 8u, 0xFFFFFFF0u);
        ne_wr32(s + NE_ESP, sp0 - 8u);
#if defined(__arm__)
        sub_6c7600(s, 0x006C7600u, g);
#else
        __remill_function_call(s, 0x006C7600u, g);
#endif
        ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
        ne_wr32(s + NE_ESP, sp0);
        return;
    }
    sa2v_w64_st[15]++;
    const uint32_t njctx = ne_rd32(g + 0x02670544u);
    if (dot > 0.0f) {
        /* 0 < dot <= 0.6: draw ONLY the main sun disc sprite 0 (skipping 10 invisible alpha==0.0f ghosts!) */
        ne_wr32(g + njctx + 0x20u, 0x00B4D8A8u);
        ne_wr32(g + njctx + 0x0Cu, (ne_rd32(g + njctx + 0x0Cu) & 0x03FFFFFFu) | 0x84000000u);
        g[0x025EFFCCu] = 0u;
        ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp0 - 4u);
#if defined(__arm__)
        sub_42a870(s, 0x0042A870u, g);
#else
        __remill_function_call(s, 0x0042A870u, g);
#endif
        const uint32_t scr_a = sp0 - 0x20u;
        ne_wr32(g + sp0 - 0x24u, 0xFFFFFFF0u);
        ne_wr32(s + NE_ESI, d1 + 0x14u); ne_wr32(s + NE_EBX, scr_a); ne_wr32(s + NE_ESP, sp0 - 0x24u);
#if defined(__arm__)
        sub_77fb00(s, 0x0077FB00u, g);
#else
        __remill_function_call(s, 0x0077FB00u, g);
#endif
        float scx = ne_rdf(g + scr_a), scy = ne_rdf(g + scr_a + 4u);
        const uint32_t one = 0x3F800000u;
        ne_wr32(g + 0x025EFFD0u, one); ne_wr32(g + 0x025EFFD4u, one);
        ne_wr32(g + 0x025EFFD8u, one); ne_wr32(g + 0x025EFFDCu, one);
        if ((int32_t)ne_rd32(g + 0x01DD946Cu) > 1) {
            scx = (float)((double)scx * 2.0 + ((int32_t)cam_idx > 0 ? 640.0 : 0.0));
        }
        ne_wrf(g + 0x00B4D950u, scx); ne_wrf(g + 0x00B4D954u, scy);
        ne_wr32(g + 0x00B4D95Cu, one); ne_wr32(g + 0x00B4D960u, one);
        ne_wr32(g + sp0 - 4u, 0x22u);
        ne_wr32(g + sp0 - 8u, ne_rd32(g + 0x00905D20u));
        ne_wr32(g + sp0 - 12u, 0x00B4D950u);
        ne_wr32(g + sp0 - 16u, 0xFFFFFFF0u);
        ne_wr32(s + NE_EAX, 0u); ne_wr32(s + NE_ESP, sp0 - 16u);
#if defined(__arm__)
        sub_77d0b0(s, 0x0077D0B0u, g);
#else
        __remill_function_call(s, 0x0077D0B0u, g);
#endif
    }
    /* Tail (6c7a43..6c7ad9): restore fog (Wave 71C: skip sub_420510 when fog was never turned off!), blend, acc, sprite struct */
    if (g[0x025EFFCCu] == 0u) {
        g[0x025EFFCCu] = 1u;
        if (ne_rd32(g + 0x01A55808u) == 0u) {
            ne_wr32(g + sp0 - 4u, ne_rd32(g + 0x019341C0u));
            ne_wr32(g + sp0 - 8u, ne_rd32(g + 0x019341C8u));
            ne_wr32(g + sp0 - 12u, ne_rd32(g + 0x019341C4u));
            ne_wr32(g + sp0 - 16u, ne_rd32(g + 0x0193411Cu));
            ne_wr32(g + sp0 - 20u, 0xFFFFFFF0u);
            ne_wr32(s + NE_ESP, sp0 - 20u);
#if defined(__arm__)
            sub_420510(s, 0x00420510u, g);
#else
            __remill_function_call(s, 0x00420510u, g);
#endif
        }
    }
    ne_wr32(g + njctx + 0x0Cu, (ne_rd32(g + njctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    const uint32_t z0 = ne_rd32(g + 0x008AF004u);
    ne_wr32(g + 0x025EFFD0u, z0); ne_wr32(g + 0x025EFFD4u, z0);
    ne_wr32(g + 0x025EFFD8u, z0); ne_wr32(g + 0x025EFFDCu, z0);
    ne_wr32(g + 0x00B4D950u, z0); ne_wr32(g + 0x00B4D954u, z0);
    ne_wr32(g + 0x00B4D95Cu, 0x3F800000u); ne_wr32(g + 0x00B4D960u, 0x3F800000u);
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(s + NE_ESP, sp0);
}

/* ---- bit 18: 0x4F9DA0 GUN Fighter Jet DisplaySub (early dormant + frustum cull before 487060 + drop dead 2nd mtx block) ---- */
static void nat_4f9da0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect((cw & 0xF00u) != 0 || !d1 || !M0 || c->dry, 0)) {
        sa2v_w64_st[7]++; c->fell_back = 1;
        ne_call_cdecl(c, 0x004F9DA0u, 1, &task);
        return;
    }
    if (g[d1] == 1u) { sa2v_w64_st[16]++; return; }
    const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
    float m[12]; memcpy(m, g + M0, 48u);
    const float vx = m[0] * px + m[1] * py + m[2]  * pz + m[3];
    const float vy = m[4] * px + m[5] * py + m[6]  * pz + m[7];
    const float vz = m[8] * px + m[9] * py + m[10] * pz + m[11];
    const float n2 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
    const float msc = (n2 > 0.99f && n2 < 1.01f) ? 1.0f : (__builtin_sqrtf(n2) + 0.05f);
    if (w64_frustum_culled(g, vx, vy, vz, 130.0f * msc)) {
        sa2v_w64_st[16]++; return;
    }
    sa2v_w64_st[17]++;
    const uint32_t sp0 = c->sp;
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp0 - 4u); ne_wr32(s + NE_EAX, 8u);
#if defined(__arm__)
    sub_487060(s, 0x00487060u, g);
#else
    __remill_function_call(s, 0x00487060u, g);
#endif
    uint32_t M = ne_rd32(g + 0x01A557FCu);
    if (M + 0x30u <= ne_rd32(g + 0x02670588u)) { M += 0x30u; ne_wr32(g + 0x01A557FCu, M); }
    m[3] = vx; m[7] = vy; m[11] = vz;
    const uint32_t rz = ne_rd32(g + d1 + 0x10u), rx = ne_rd32(g + d1 + 0x08u), ry = ne_rd32(g + d1 + 0x0Cu) + 0x4000u;
    if (rz) w64_rotz(g, m, rz);
    if (rx) w64_rotx(g, m, rx);
    if (ry) w64_roty(g, m, ry);
    memcpy(g + M, m, 48u);
    ne_wr32(g + ne_rd32(g + 0x02670544u) + 0x20u, 0x014CD9F0u);
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp0 - 4u);
#if defined(__arm__)
    sub_42d340(s, 0x0042D340u, g);
#else
    __remill_function_call(s, 0x0042D340u, g);
#endif
    ne_wr32(g + sp0 - 4u, 0x0042D650u); ne_wr32(g + sp0 - 8u, 0x014D05ACu); ne_wr32(g + sp0 - 12u, 0xFFFFFFF0u);
    ne_wr32(s + NE_ESP, sp0 - 12u);
#if defined(__arm__)
    sub_42eb30(s, 0x0042EB30u, g);
#else
    __remill_function_call(s, 0x0042EB30u, g);
#endif
    const uint32_t Mpop = ne_rd32(g + 0x01A557FCu) - 0x30u;
    if (Mpop >= ne_rd32(g + 0x0267053Cu)) ne_wr32(g + 0x01A557FCu, Mpop);
    ne_wr32(g + 0x025F02D8u, ne_rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp0 - 4u);
    ne_wr32(s + NE_EAX, (uint32_t)(int32_t)(int8_t)g[0x01DE4400u]);
#if defined(__arm__)
    sub_487060(s, 0x00487060u, g);
#else
    __remill_function_call(s, 0x00487060u, g);
#endif
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(s + NE_ESP, sp0);
}

/* ---- bit 19: 0x6CF960 Dash Panel DisplaySub (frustum cull + once-per-frame 0x795790 UV-scroll memo + inline mtx) ---- */
static void nat_6cf960(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect((cw & 0xF00u) != 0 || !d1 || !M0 || c->dry, 0)) {
        sa2v_w64_st[7]++; c->fell_back = 1;
        ne_call_cdecl(c, 0x006CF960u, 1, &task);
        return;
    }
    float m[12]; memcpy(m, g + M0, 48u);
    const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
    const float vx = m[0] * px + m[1] * py + m[2]  * pz + m[3];
    const float vy = m[4] * px + m[5] * py + m[6]  * pz + m[7];
    const float vz = m[8] * px + m[9] * py + m[10] * pz + m[11];
    if (-vz < -30.0f) return;
    ne_wr16(g + task + 0x38u, (uint16_t)(ne_rd16(g + task + 0x38u) + 0x0E38u));
    const float m_n2 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
    const float rad = (m_n2 > 0.99f && m_n2 < 1.01f) ? 20.0f : (20.0f * __builtin_sqrtf(m_n2) + 4.0f);
    if (w64_frustum_culled(g, vx, vy, vz, rad)) return;
    const uint32_t lim = ne_rd32(g + 0x02670588u);
    uint32_t M1 = M0;
    if (M1 + 0x30u <= lim) M1 += 0x30u;
    m[3] = vx; m[7] = vy; m[11] = vz;
    const uint32_t rz = ne_rd32(g + d1 + 0x10u);
    const uint32_t rx = ne_rd32(g + d1 + 0x08u);
    const uint32_t ry = ne_rd32(g + d1 + 0x0Cu) + 0x8000u;
    if (rz) w64_rotz(g, m, rz);
    if (rx) w64_rotx(g, m, rx);
    if (ry) w64_roty(g, m, ry);
    memcpy(g + M1, m, 48u);
    ne_wr32(g + 0x01A557FCu, M1);
    ne_wr32(g + 0x025F02D8u, ne_rd32(g + 0x025F02D8u) | 0x2400u);
    const uint32_t njctx = ne_rd32(g + 0x02670544u);
    ne_wr32(g + njctx + 0x20u, 0x00B4364Cu);
    const uint32_t sp0 = c->sp;
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    static uint32_t dp_last_fc = 0xFFFFFFFFu;
    const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
    if (fc != dp_last_fc) {
        dp_last_fc = fc;
        ne_wr32(g + sp0 - 4u, fc);
        ne_wr32(g + sp0 - 8u, 0x00B43E1Cu);
        ne_wr32(g + sp0 - 12u, 0xFFFFFFF0u);
        ne_wr32(s + NE_ESI, 0x00B43654u);
        ne_wr32(s + NE_ESP, sp0 - 12u);
#if defined(__arm__)
        sub_795790(s, 0x00795790u, g);
#else
        __remill_function_call(s, 0x00795790u, g);
#endif
    }
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp0 - 4u); ne_wr32(s + NE_EAX, 0x00B43E1Cu);
#if defined(__arm__)
    sub_42e6c0(s, 0x0042E6C0u, g);
#else
    __remill_function_call(s, 0x0042E6C0u, g);
#endif
    ne_wr32(g + ne_rd32(g + 0x02670544u) + 0x20u, 0x00B43638u);
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp0 - 4u); ne_wr32(s + NE_EAX, 0x00B43C54u);
#if defined(__arm__)
    sub_42e6c0(s, 0x0042E6C0u, g);
#else
    __remill_function_call(s, 0x0042E6C0u, g);
#endif
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(s + NE_ESP, sp0);
    ne_wr32(g + 0x025F02D8u, ne_rd32(g + 0x025F02D8u) & 0xFFFFDBFFu);
    const uint32_t Mpop = ne_rd32(g + 0x01A557FCu) - 0x30u;
    if (Mpop >= ne_rd32(g + 0x0267053Cu)) ne_wr32(g + 0x01A557FCu, Mpop);
}

/* ---- bit 20: 0x630C90 White Jungle lantern glow DisplaySub (frustum pre-cull before 2x fog toggle + 0x491C90) ---- */
static void nat_630c90(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect(d1 && M0 && !c->dry, 1)) {
        float m[12]; memcpy(m, g + M0, 48u);
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u) + 56.8f, pz = ne_rdf(g + d1 + 0x1Cu);
        const float vx = m[0] * px + m[1] * py + m[2]  * pz + m[3];
        const float vy = m[4] * px + m[5] * py + m[6]  * pz + m[7];
        const float vz = m[8] * px + m[9] * py + m[10] * pz + m[11];
        if (vz > 0.0f || w64_frustum_culled(g, vx, vy, vz, 22.0f)) {
            const uint32_t njctx = ne_rd32(g + 0x02670544u);
            if (njctx) {
                ne_wr32(g + njctx + 0x20u, 0x00E98728u);
                ne_wr32(g + njctx + 0x0Cu, (ne_rd32(g + njctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
            }
            g[0x025EFFCCu] = 1u;
            return;
        }
    }
    ne_call_cdecl(c, 0x00630C90u, 1, &task);
}

static inline int w67_within_player_dist2(const uint8_t *g, float px, float py, float pz, float max_d2) {
    const uint32_t p0 = ne_rd32(g + 0x01DEA6C0u);
    if (p0) {
        const float dx = px - ne_rdf(g + p0 + 0x14u), dy = py - ne_rdf(g + p0 + 0x18u), dz = pz - ne_rdf(g + p0 + 0x1Cu);
        if (dx * dx + dy * dy + dz * dz <= max_d2) return 1;
    }
    const uint32_t p1 = ne_rd32(g + 0x01DEA6C4u);
    if (p1) {
        const float dx = px - ne_rdf(g + p1 + 0x14u), dy = py - ne_rdf(g + p1 + 0x18u), dz = pz - ne_rdf(g + p1 + 0x1Cu);
        if (dx * dx + dy * dy + dz * dz <= max_d2) return 1;
    }
    return 0;
}

/* ---- bit 21: 0x630080 White Jungle Swinging Vine DisplaySub (dist2 + conservative frustum pre-cull) ---- */
static void nat_630080(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    const uint32_t p  = ne_rd32(g + task + 0x40u);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect(d1 && p && M0 && !c->dry, 1)) {
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
        if (!w67_within_player_dist2(g, px, py, pz, 4000.0f * 4000.0f)) return;
        float m[12]; memcpy(m, g + M0, 48u);
        const float cx = ne_rdf(g + p + 0u), cy = ne_rdf(g + p + 4u), cz = ne_rdf(g + p + 8u);
        const float vx = m[0] * cx + m[1] * cy + m[2]  * cz + m[3];
        const float vy = m[4] * cx + m[5] * cy + m[6]  * cz + m[7];
        const float vz = m[8] * cx + m[9] * cy + m[10] * cz + m[11];
        const float rad = __builtin_fabsf(ne_rdf(g + d1 + 0x20u)) + 180.0f;
        if (w64_frustum_culled(g, vx, vy, vz, rad)) return;
    }
    ne_call_cdecl(c, 0x00630080u, 1, &task);
}

/* ---- bit 22: 0x633F30 White Jungle Pulley Vine DisplaySub (dist2 + conservative frustum pre-cull) ---- */
static void nat_633f30(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    const uint32_t p  = ne_rd32(g + task + 0x40u);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect(d1 && p && M0 && !c->dry, 1)) {
        const float tx = ne_rdf(g + d1 + 0x14u), ty = ne_rdf(g + d1 + 0x18u), tz = ne_rdf(g + d1 + 0x1Cu);
        if (!w67_within_player_dist2(g, tx, ty, tz, 3000.0f * 3000.0f)) return;
        const float hx = ne_rdf(g + p + 0x0Cu), hy = ne_rdf(g + p + 0x10u), hz = ne_rdf(g + p + 0x14u);
        const float mx = 0.5f * (tx + hx), my = 0.5f * (ty + hy), mz = 0.5f * (tz + hz);
        const float dx = tx - hx, dy = ty - hy, dz = tz - hz;
        const float rad = 0.5f * __builtin_sqrtf(dx * dx + dy * dy + dz * dz) + 65.0f;
        float m[12]; memcpy(m, g + M0, 48u);
        const float vx = m[0] * mx + m[1] * my + m[2]  * mz + m[3];
        const float vy = m[4] * mx + m[5] * my + m[6]  * mz + m[7];
        const float vz = m[8] * mx + m[9] * my + m[10] * mz + m[11];
        if (w64_frustum_culled(g, vx, vy, vz, rad)) return;
    }
    ne_call_cdecl(c, 0x00633F30u, 1, &task);
}

/* ---- bit 23: 0x62F520 White Jungle static prop/tree DisplaySub (frustum pre-cull for off-screen unbaked trees) ---- */
static void nat_62f520(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    const uint32_t d1  = ne_rd32(g + task + 0x34u);
    const uint32_t mdl = ne_rd32(g + task + 0x38u);
    const uint32_t M0  = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect(d1 && mdl && M0 && !c->dry && ne_rd32(g + 0x01A5A3D0u) != 0u, 1)) {
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
        const float cx = ne_rdf(g + mdl + 0x14u), cy = ne_rdf(g + mdl + 0x18u), cz = ne_rdf(g + mdl + 0x1Cu);
        const float mr = ne_rdf(g + mdl + 0x20u);
        const float rad = __builtin_sqrtf(cx * cx + cy * cy + cz * cz) + mr + 8.0f;
        float m[12]; memcpy(m, g + M0, 48u);
        const float vx = m[0] * px + m[1] * py + m[2]  * pz + m[3];
        const float vy = m[4] * px + m[5] * py + m[6]  * pz + m[7];
        const float vz = m[8] * px + m[9] * py + m[10] * pz + m[11];
        if (w64_frustum_culled(g, vx, vy, vz, rad)) {
            const uint32_t njctx = ne_rd32(g + 0x02670544u);
            if (njctx) ne_wr32(g + njctx + 0x20u, ne_rd32(g + task + 0x3Cu));
            return;
        }
    }
    ne_call_cdecl(c, 0x0062F520u, 1, &task);
}

#if defined(__arm__)
/* ---- Native 0x6BBBD0: Chaos Drive / trail ribbon builder + draw + ring update ---- */
extern void *__real_sub_6bbbd0(void *, uint32_t, void *);
extern void *sub_780f60(void *, uint32_t, void *);
extern void *sub_781090(void *, uint32_t, void *);

static inline uint32_t w64_lerp_argb(uint32_t c1, uint32_t c2, float t) {
    const float a1 = (float)(c1 >> 24), r1 = (float)((c1 >> 16) & 0xFFu), g1 = (float)((c1 >> 8) & 0xFFu), b1 = (float)(c1 & 0xFFu);
    const float a2 = (float)(c2 >> 24), r2 = (float)((c2 >> 16) & 0xFFu), g2 = (float)((c2 >> 8) & 0xFFu), b2 = (float)(c2 & 0xFFu);
    const uint32_t ia = (uint32_t)(int32_t)(a1 + (a2 - a1) * t);
    const uint32_t ir = (uint32_t)(int32_t)(r1 + (r2 - r1) * t);
    const uint32_t ig = (uint32_t)(int32_t)(g1 + (g2 - g1) * t);
    const uint32_t ib = (uint32_t)(int32_t)(b1 + (b2 - b1) * t);
    return ((ia & ~0xFFu) ? 0xFF000000u : (ia << 24)) |
           ((ir & ~0xFFu) ? 0x00FF0000u : (ir << 16)) |
           ((ig & ~0xFFu) ? 0x0000FF00u : (ig <<  8)) |
           ((ib & ~0xFFu) ? 0x000000FFu :  ib);
}

void *__wrap_sub_6bbbd0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t cfg = ne_rd32(g + esp0 + 4u);
    const uint32_t rb  = ne_rd32(g + esp0 + 8u);
    const uint32_t M0  = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect((cw & 0xF00u) != 0 || !cfg || !rb || !M0, 0)) {
        sa2v_w64_st[7]++;
        return __real_sub_6bbbd0(state, 0x006BBBD0u, memory);
    }
    const int32_t cap = (int32_t)ne_rd32(g + rb + 4u);
    const uint32_t pts = ne_rd32(g + rb);
    if (__builtin_expect(cap <= 0 || !pts, 0)) {
        sa2v_w64_st[7]++;
        return __real_sub_6bbbd0(state, 0x006BBBD0u, memory);
    }
    sa2v_w64_st[5]++;
    const uint32_t flags = ne_rd32(g + cfg);
    const uint32_t ease_mode = flags & 6u;
    /* Current point in view space: 0x426CC0(M, &cur, NULL) = translation column of M */
    const float cur_x = ne_rdf(g + M0 + 0x0Cu);
    const float cur_y = ne_rdf(g + M0 + 0x1Cu);
    const float cur_z = ne_rdf(g + M0 + 0x2Cu);

    int32_t cnt = (int32_t)ne_rd32(g + rb + 0x0Cu);
    int32_t head = (int32_t)ne_rd32(g + rb + 8u);
    int32_t nv = 0;

    if (cnt - 1 >= 1) {
        const float inv_n = 1.0f / (float)(cnt - 1);
        const float w0 = ne_rdf(g + cfg + 4u), w1 = ne_rdf(g + cfg + 8u), dw = w0 - w1;
        const uint32_t c1 = ne_rd32(g + cfg + 0x0Cu), c2 = ne_rd32(g + cfg + 0x10u);
        uint32_t out = 0x01DEFE20u;
        for (int32_t k = cnt - 1; k >= 1; k--) {
            float t = (float)k * inv_n;
            if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
            float et = t;
            if (ease_mode == 2u) {
                et = t * t;
            } else if (ease_mode == 4u) {
                const uint32_t ang = (uint32_t)(int32_t)((double)t * 90.0 * 182.04444885253906);
                float sn, cs; w64_sincos(g, ang, &sn, &cs); et = sn;
            }
            const uint32_t col = w64_lerp_argb(c1, c2, 1.0f - et);
            const int32_t i1 = (head + k) % cap;
            const int32_t i0 = (head + k - 1) % cap;
            const uint32_t a1 = pts + (uint32_t)(i1 * 12);
            const uint32_t a0 = pts + (uint32_t)(i0 * 12);
            const float p1x = ne_rdf(g + a1 + 0u), p1y = ne_rdf(g + a1 + 4u), p1z = ne_rdf(g + a1 + 8u);
            const float p0x = ne_rdf(g + a0 + 0u), p0y = ne_rdf(g + a0 + 4u), p0z = ne_rdf(g + a0 + 8u);
            const float nx = p0y - p1y;
            const float ny = p1x - p0x;
            const float len = __builtin_sqrtf(nx * nx + ny * ny);
            if (len > 1.0f && nv < 252) {
                const float sc = (dw * t + w1) / len;
                const float ox = nx * sc, oy = ny * sc;
                if (nv == 0) {
                    ne_wrf(g + out + 0u, cur_x - ox); ne_wrf(g + out + 4u, cur_y - oy); ne_wrf(g + out + 8u, cur_z); ne_wr32(g + out + 12u, c1);
                    ne_wrf(g + out + 16u, cur_x + ox); ne_wrf(g + out + 20u, cur_y + oy); ne_wrf(g + out + 24u, cur_z); ne_wr32(g + out + 28u, c1);
                    out += 32u; nv = 2;
                }
                const float mx = (p0x + p1x) * 0.5f, my = (p0y + p1y) * 0.5f, mz = (p0z + p1z) * 0.5f;
                ne_wrf(g + out + 0u, mx - ox); ne_wrf(g + out + 4u, my - oy); ne_wrf(g + out + 8u, mz); ne_wr32(g + out + 12u, col);
                ne_wrf(g + out + 16u, mx + ox); ne_wrf(g + out + 20u, my + oy); ne_wrf(g + out + 24u, mz); ne_wr32(g + out + 28u, col);
                out += 32u; nv += 2;
            }
        }
        if (nv >= 3) {
            sa2v_w64_st[6]++;
            uint32_t M = ne_rd32(g + 0x01A557FCu);
            const uint32_t Mnext = M + 0x30u;
            if (Mnext <= ne_rd32(g + 0x02670588u)) { M = Mnext; ne_wr32(g + 0x01A557FCu, M); }
            if (M) {
                memset(g + M, 0, 48u);
                ne_wrf(g + M + 0x00u, 1.0f); ne_wrf(g + M + 0x14u, 1.0f); ne_wrf(g + M + 0x28u, 1.0f);
            }
            const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
            const uint32_t sp = esp0 - 0x20u;
            /* 0x780F60(1) */
            ne_wr32(g + sp - 4u, 1u);
            ne_wr32(g + sp - 8u, 0xFFFFFFF0u);
            ne_wr32(s + NE_ESP, sp - 8u);
            sub_780f60(s, 0x00780F60u, g);
            /* 0x781090(EAX=0x01DEFE20, ECX=nv) */
            ne_wr32(g + sp - 4u, 0xFFFFFFF0u);
            ne_wr32(s + NE_EAX, 0x01DEFE20u);
            ne_wr32(s + NE_ECX, (uint32_t)nv);
            ne_wr32(s + NE_ESP, sp - 4u);
            sub_781090(s, 0x00781090u, g);
            ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
            const uint32_t Mpop = ne_rd32(g + 0x01A557FCu) - 0x30u;
            if (Mpop >= ne_rd32(g + 0x0267053Cu)) ne_wr32(g + 0x01A557FCu, Mpop);
        }
    }

    /* Ring buffer update (skipped when game mode == 0x11) */
    if (ne_rd16(g + 0x01934BE0u) != 0x11u) {
        const uint32_t prev = ne_rd32(g + rb + 0x10u);
        const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
        int32_t diff = (int32_t)(fc - prev);
        if (diff < 0) diff = -diff;
        if (diff >= 5) diff = 4;
        if (diff == 0) {
            if (g[0x0174AFF7u] != 0) {
                ne_wr32(g + rb + 0x0Cu, 0u);
                ne_wr32(g + rb + 8u, 0u);
                ne_wr32(g + rb + 0x10u, fc);
                ne_wr32(s + NE_ESP, esp0 + 4u);
                return memory;
            }
        } else {
            uint32_t step = prev;
            while (diff > 0) {
                diff--;
                if (!(flags & 8u) || (step & 1u)) {
                    const int32_t idx = (head + cnt) % cap;
                    const uint32_t dst = pts + (uint32_t)(idx * 12);
                    ne_wrf(g + dst + 0u, cur_x); ne_wrf(g + dst + 4u, cur_y); ne_wrf(g + dst + 8u, cur_z);
                    if (cnt < cap) cnt++;
                    else head = (head + 1) % cap;
                }
                step++;
            }
            ne_wr32(g + rb + 0x0Cu, (uint32_t)cnt);
            ne_wr32(g + rb + 8u, (uint32_t)head);
        }
        ne_wr32(g + rb + 0x10u, fc);
    }
    ne_wr32(s + NE_ESP, esp0 + 4u);
    return memory;
}

/* ---- Native 0x6F3300: Metal Harbor ocean water mesh (exact sibling of Prison Island 0x76B310) ---- */
extern void *__real_sub_6f3300(void *, uint32_t, void *);
void *__wrap_sub_6f3300(void *state, uint32_t pc, void *memory) {
    (void)pc;
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t mdl = ne_rd32(g + 0x00EF68B0u);
    if (__builtin_expect((cw & 0xF00u) != 0 || !mdl, 0)) {
        sa2v_w64_st[7]++;
        return __real_sub_6f3300(state, 0x006F3300u, memory);
    }
    const uint32_t vlist = ne_rd32(g + mdl);
    if (!vlist) { sa2v_w64_st[7]++; return __real_sub_6f3300(state, 0x006F3300u, memory); }
    sa2v_w64_st[13]++;
    ne_wr32(g + 0x01DEFE20u, ne_rd32(g + vlist));
    const uint32_t w4 = ne_rd32(g + vlist + 4u);
    ne_wr32(g + 0x01DEFE24u, w4);
    const uint32_t nv_raw = (w4 >> 16) & 0xFFFFu;
    const int32_t grid = (int32_t)__builtin_sqrtf((float)nv_raw);
    const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
    const int32_t period = grid * 50;
    const uint32_t rem = period > 0 ? (fc % (uint32_t)period) : 0u;
    int32_t row_i = (int32_t)(rem / 50u);
    const float t_row = (float)(rem % 50u) / (float)ne_rdd(g + 0x00905048u);
    const int32_t nrip = (int32_t)ne_rd32(g + 0x01AEFFF0u);
    const float k_dist = (float)ne_rdd(g + 0x00905BE0u);
    const float k_inv = k_dist > 0.0f ? (1.0f / k_dist) : 0.0f;
    const float k_atten = (float)ne_rdd(g + 0x009055A8u);
    const float k_one = (float)ne_rdd(g + 0x00904DC0u);
    const float k_yclamp = ne_rdf(g + 0x00B04238u);
    const float k_foam = (float)ne_rdd(g + 0x00904E98u);
    struct { float rx, rz, amp, max_d2, inv_dur; int32_t freq, age, dur; } rip[32];
    int nact = 0;
    if (nrip > 0) {
        const int lim = nrip < 32 ? nrip : 32;
        for (int r = 0; r < lim; r++) {
            const uint32_t base = 0x01A51338u + 0x18u * (uint32_t)r;
            const int32_t age = (int32_t)ne_rd32(g + base + 0x10u);
            const int32_t dur = (int32_t)ne_rd32(g + base + 0x14u);
            if (age < 0 || dur <= 0) continue;
            rip[nact].rx = ne_rdf(g + base + 0u);
            rip[nact].rz = ne_rdf(g + base + 4u);
            rip[nact].amp = ne_rdf(g + base + 8u);
            rip[nact].freq = (int32_t)ne_rd32(g + base + 0x0Cu);
            rip[nact].age = age;
            rip[nact].dur = dur;
            rip[nact].inv_dur = 1.0f / (float)dur;
            const float md = (float)(age + 2) * k_inv;
            rip[nact].max_d2 = md * md;
            nact++;
        }
    }
    uint32_t src = vlist + 8u, dst = 0x01DEFE28u;
    const uint32_t col_base = vlist + 0x14u;
    for (int32_t y = 0; y < grid; y++) {
        const int32_t r0 = (row_i < grid) ? row_i : (row_i - grid);
        const int32_t r1 = (row_i + 1 < grid) ? (row_i + 1) : (row_i + 1 - grid);
        row_i++;
        uint32_t c0p = col_base + (uint32_t)(r0 * grid * 16);
        uint32_t c1p = col_base + (uint32_t)(r1 * grid * 16);
        for (int32_t x = 0; x < grid; x++) {
            const float vx = ne_rdf(g + src + 0u);
            float vy = ne_rdf(g + src + 4u);
            const float vz = ne_rdf(g + src + 8u);
            src += 16u;
            float foam = 0.0f;
            for (int r = 0; r < nact; r++) {
                const float dx = vx - rip[r].rx, dz = vz - rip[r].rz;
                const float d2 = dx * dx + dz * dz;
                if (d2 > rip[r].max_d2) continue;
                const float dist = __builtin_sqrtf(d2);
                const int32_t idx = rip[r].age - (int32_t)(dist * k_dist);
                if (idx < 0 || idx >= rip[r].dur) continue;
                const float att = 1.0f - (float)idx * rip[r].inv_dur;
                if (!(att > 0.0f)) continue;
                float sn, cs; w64_sincos(g, (uint32_t)(rip[r].freq * idx), &sn, &cs);
                const float wave = (sn * att) / (dist * k_atten + k_one);
                foam += wave;
                float yc = wave * rip[r].amp;
                if (yc > k_yclamp) yc = k_yclamp;
                vy = yc;
            }
            ne_wrf(g + dst + 0u, vx); ne_wrf(g + dst + 4u, vy); ne_wrf(g + dst + 8u, vz);
            float ft = foam * k_foam;
            if (ft > 1.0f) ft = 1.0f; else if (ft < 0.0f) ft = 0.0f;
            const uint32_t c0v = ne_rd32(g + c0p), c1v = ne_rd32(g + c1p);
            const uint32_t c_mid = (c0v == c1v) ? c0v : w64_lerp_argb(c0v, c1v, t_row);
            ne_wr32(g + dst + 12u, (ft > 0.0f) ? w64_lerp_argb(c_mid, 0xD0FFFFFFu, ft) : c_mid);
            c0p += 16u; c1p += 16u; dst += 16u;
        }
    }
    ne_wr32(g + dst, ne_rd32(g + src));
    ne_wr32(g + mdl, 0x01DEFE20u);
    ne_wr32(g + ne_rd32(g + 0x02670544u) + 0x20u, 0x00EF5B98u);
    const uint32_t plist = ne_rd32(g + mdl + 4u);
    const uint16_t tid = (uint16_t)((ne_rd16(g + plist + 0x0Eu) & 0xC000u) | ((fc >> 1) % 20u));
    ne_wr16(g + plist + 0x0Eu, tid);
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    ne_wr32(g + esp0 - 4u, 0xFFFFFFF0u);
    ne_wr32(s + NE_ESP, esp0 - 4u);
    ne_wr32(s + NE_EAX, mdl);
    sub_42e6c0(s, 0x0042E6C0u, g);
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(g + mdl, vlist);
    ne_wr32(s + NE_ESP, esp0 + 4u);
    return memory;
}
#endif

/* ---- Wave 70D: Conservative frustum pre-culls for unculled Hidden Base / Kiki / Cannon's Core display callbacks (bits 24..30) ---- */
static inline int w70_sphere_culled(const uint8_t *g, float px, float py, float pz, float rad) {
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (!M0) return 0;
    float m[12]; memcpy(m, g + M0, 48u);
    const float vx = m[0] * px + m[1] * py + m[2]  * pz + m[3];
    const float vy = m[4] * px + m[5] * py + m[6]  * pz + m[7];
    const float vz = m[8] * px + m[9] * py + m[10] * pz + m[11];
    const float n2 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
    const float sr = (n2 > 0.99f && n2 < 1.01f) ? rad : (rad * __builtin_sqrtf(n2) + 4.0f);
    return w64_frustum_culled(g, vx, vy, vz, sr);
}
/* (nat_716810 moved below W73 vt=0x29 batcher) */
static void nat_716810(ne_ctx *c, uint32_t task);
static void nat_716bd0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry && w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu), 30.0f), 0)) return;
    ne_call_cdecl(c, 0x00716BD0u, 1, &task);
}
static void nat_713890(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry, 1)) {
        const float scl = ne_rdf(g + d1 + 0x20u) + 1.0f;
        if (scl > 0.0f && scl < 50.0f && w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u) + 120.0f * scl, ne_rdf(g + d1 + 0x1Cu), 350.0f * scl)) return;
    }
    ne_call_cdecl(c, 0x00713890u, 1, &task);
}
static void nat_50e3a0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry && w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu), 55.0f), 0)) return;
    ne_call_cdecl(c, 0x0050E3A0u, 1, &task);
}
/* (nat_4cf9e0, nat_4ce9f0, nat_4d0b00 moved below W73 vt=0x29 batcher) */
static void nat_4cf9e0(ne_ctx *c, uint32_t task);
static void nat_4ce9f0(ne_ctx *c, uint32_t task);
static void nat_4d0b00(ne_ctx *c, uint32_t task);
static void nat_4cfe30(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u), p40 = ne_rd32(g + task + 0x40u);
    if (__builtin_expect(d1 && !c->dry &&
        w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu), 180.0f) &&
        (!p40 || w70_sphere_culled(g, ne_rdf(g + p40 + 0u), ne_rdf(g + p40 + 4u), ne_rdf(g + p40 + 8u), 180.0f)), 0)) return;
    ne_call_cdecl(c, 0x004CFE30u, 1, &task);
}
static void nat_4ceef0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u), p40 = ne_rd32(g + task + 0x40u);
    if (__builtin_expect(d1 && !c->dry &&
        w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu), 180.0f) &&
        (!p40 || w70_sphere_culled(g, ne_rdf(g + p40 + 0u), ne_rdf(g + p40 + 4u), ne_rdf(g + p40 + 8u), 180.0f)), 0)) return;
    ne_call_cdecl(c, 0x004CEEF0u, 1, &task);
}

/* ---- Wave 70G: Cannon's Core Knuckles Spot 6 native tick killers (bit 31): 0x660710 ambient motes & 0x661160 stream particles ---- */
extern int sa2v_randnat_ptd(void *s, void *g, uint32_t *ptd) __attribute__((weak));
static inline int32_t w70_lcg_rand(uint32_t *seed) {
    *seed = (*seed) * 0x000343FDu + 0x00269EC3u;
    return (int32_t)(((*seed) >> 16) & 0x7FFFu);
}
static void nat_660710(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    uint32_t ptd = 0u;
    if (__builtin_expect((cw & 0xF00u) != 0 || !d1 || c->dry || !sa2v_randnat_ptd || !sa2v_randnat_ptd(s, g, &ptd), 0)) {
        ne_call_cdecl(c, 0x00660710u, 1, &task);
        return;
    }
    const uint32_t pslot = (uint32_t)g[d1 + 3u];
    if (!ne_rd32(g + 0x01DEA6C0u + pslot * 4u)) {
        ne_call_cdecl(c, 0x0046F720u, 1, &task);
        return;
    }
    if (g[0x0174AFF7u] != 0) return;
    /* Inline 0x4d6300: midpoint of player0->pos and [0x1dd92b0] (or player0->pos if null) */
    const uint32_t p0 = ne_rd32(g + 0x01DEA6C0u);
    const uint32_t cam_p = ne_rd32(g + 0x01DD92B0u);
    if (!p0) { ne_call_cdecl(c, 0x00660710u, 1, &task); return; }
    float cx, cy, cz;
    if (cam_p) {
        cx = (ne_rdf(g + p0 + 0x14u) + ne_rdf(g + cam_p + 0u)) * 0.5f;
        cy = (ne_rdf(g + p0 + 0x18u) + ne_rdf(g + cam_p + 4u)) * 0.5f;
        cz = (ne_rdf(g + p0 + 0x1Cu) + ne_rdf(g + cam_p + 8u)) * 0.5f;
    } else {
        cx = ne_rdf(g + p0 + 0x14u); cy = ne_rdf(g + p0 + 0x18u); cz = ne_rdf(g + p0 + 0x1Cu);
    }
    const float dx0 = ne_rdf(g + d1 + 0x14u) - cx;
    const float dy0 = ne_rdf(g + d1 + 0x18u) - cy;
    const float dz0 = ne_rdf(g + d1 + 0x1Cu) - cz;
    ne_wrf(g + d1 + 0x14u, cx); ne_wrf(g + d1 + 0x18u, cy); ne_wrf(g + d1 + 0x1Cu, cz);
    if (g[d1] == 1) return;
    const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
    const uint32_t ang = (uint32_t)(int32_t)((double)fc * 8.0);
    /* Inline 0x660580: 3 sin terms from 0xc8a938 */
    const uint32_t fc16 = fc & 0xFFFFu;
    float ssum = 0.0f;
    for (int i = 0; i < 3; i++) {
        const uint32_t k = ne_rd32(g + 0x00C8A938u + (uint32_t)(i * 8));
        const float amp = ne_rdf(g + 0x00C8A93Cu + (uint32_t)(i * 8));
        float sn, cs; w64_sincos(g, k * fc16, &sn, &cs);
        ssum += sn * amp;
    }
    const float mag = __builtin_fabsf(ssum);
    /* Identity -> RotX(2*ang) -> RotZ(ang) applied to (0, mag, 0) */
    float sx1, cx1, sz1, cz1;
    w64_sincos(g, ang * 2u, &sx1, &cx1);
    w64_sincos(g, ang, &sz1, &cz1);
    const float vx = (-mag * sz1) + dx0;
    const float vy = (mag * cx1 * cz1) * 0.5f + dy0;
    const float vz = (mag * sx1 * cz1) + dz0;
    const uint32_t d2 = ne_rd32(g + task + 0x38u);
    if (!d2) return;
    const int32_t cnt = (int32_t)ne_rd32(g + d2 + 4u);
    uint32_t ptr = ne_rd32(g + d2);
    if (cnt <= 0 || !ptr) return;
    uint32_t seed = ne_rd32(g + ptd + 0x14u);
    const double k_r = 3.0517578125e-5;
    const double k_ang = 3.0517578125e-5 * 360.0 * 182.04444885253906;
    for (int32_t i = 0; i < cnt; i++, ptr += 12u) {
        const float qx = ne_rdf(g + ptr + 0u) + vx;
        const float qy = ne_rdf(g + ptr + 4u) + vy;
        const float qz = ne_rdf(g + ptr + 8u) + vz;
        if (qx * qx + qy * qy + qz * qz <= 10000.0f) {
            ne_wrf(g + ptr + 0u, qx); ne_wrf(g + ptr + 4u, qy); ne_wrf(g + ptr + 8u, qz);
        } else {
            /* Inline 0x644760(ptr, 100.0 - rand()*k_r, 1) */
            const float rad = (float)(100.0 - (double)w70_lcg_rand(&seed) * k_r);
            const float ry = (float)((double)rad - (double)w70_lcg_rand(&seed) * k_r * 5.0);
            const uint32_t az = (uint32_t)(int32_t)((double)w70_lcg_rand(&seed) * k_ang);
            const uint32_t ax = (uint32_t)(int32_t)((double)w70_lcg_rand(&seed) * k_ang);
            float sz, cz, sx, cx2;
            w64_sincos(g, az, &sz, &cz);
            w64_sincos(g, ax, &sx, &cx2);
            ne_wrf(g + ptr + 0u, -ry * sz * cx2);
            ne_wrf(g + ptr + 4u,  ry * cz * cx2);
            ne_wrf(g + ptr + 8u,  ry * sx);
        }
    }
    ne_wr32(g + ptd + 0x14u, seed);
}

static void nat_661160(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    uint32_t ptd = 0u;
    if (__builtin_expect((cw & 0xF00u) != 0 || !d1 || c->dry || !sa2v_randnat_ptd || !sa2v_randnat_ptd(s, g, &ptd), 0)) {
        ne_call_cdecl(c, 0x00661160u, 1, &task);
        return;
    }
    if (g[0x0174AFF7u] != 0) return;
    const uint32_t d2 = ne_rd32(g + task + 0x38u);
    const uint32_t par = ne_rd32(g + task + 0x08u);
    if (!d2 || !par) return;
    const uint32_t par_d1 = ne_rd32(g + par + 0x34u);
    const int32_t cnt = (int32_t)ne_rd32(g + d2 + 4u);
    uint32_t ppos = ne_rd32(g + d2);
    const uint32_t pdist = ne_rd32(g + d2 + 0x0Cu);
    if (cnt <= 0 || !ppos || !pdist || !par_d1) return;
    /* Hoist loop-invariant njSin/njCos(d1->rot.y) out of the particle loop! */
    float sn, cs;
    w64_sincos(g, ne_rd32(g + d1 + 0x0Cu), &sn, &cs);
    const float lim = ne_rdf(g + par_d1 + 0x24u);
    const double lim25 = (double)lim + 25.0;
    uint32_t seed = ne_rd32(g + ptd + 0x14u);
    const double k_r = 3.0517578125e-5;
    for (int32_t i = 0; i < cnt; i++, ppos += 12u) {
        const float step = -(float)((double)w70_lcg_rand(&seed) * k_r + 1.0);
        const uint32_t da = pdist + (uint32_t)(i * 4);
        const float dist = ne_rdf(g + da) + step;
        ne_wrf(g + da, dist);
        float px = ne_rdf(g + ppos + 0u) + sn * step;
        float pz = ne_rdf(g + ppos + 8u) + cs * step;
        const float ad = __builtin_fabsf(dist);
        int reset = 0;
        if (ad >= lim) {
            if ((double)w70_lcg_rand(&seed) * k_r <= 0.05000000074505806) reset = 1;
        }
        if (!reset && (double)ad >= lim25) reset = 1;
        if (reset) {
            const float nd = -dist;
            px += sn * nd;
            pz += cs * nd;
            ne_wrf(g + da, 0.0f);
        }
        ne_wrf(g + ppos + 0u, px);
        ne_wrf(g + ppos + 8u, pz);
    }
    ne_wr32(g + ptd + 0x14u, seed);
}

#if defined(__arm__)
/* ---- Wave 70F/G: Cannon's Core frustum-culled prop helpers & pure-integer UV-scroll copy ---- */
static inline int w70_obj_culled(const uint8_t *g, uint32_t obj, uint32_t mdl, float pad) {
    if (!mdl) return 0;
    const float r = ne_rdf(g + mdl + 0x14u);
    if (!(r > 0.0f && r < 1.0e6f)) return 0;
    float cx = ne_rdf(g + mdl + 0x08u), cy = ne_rdf(g + mdl + 0x0Cu), cz = ne_rdf(g + mdl + 0x10u);
    if (cx != 0.0f || cy != 0.0f || cz != 0.0f) {
        const uint32_t rz = ne_rd32(g + obj + 0x1Cu), ry = ne_rd32(g + obj + 0x18u), rx = ne_rd32(g + obj + 0x14u);
        if (rz || ry || rx) {
            float rm[12] = { 1,0,0,0, 0,1,0,0, 0,0,1,0 };
            if (rz) w64_rotz(g, rm, rz);
            if (ry) w64_roty(g, rm, ry);
            if (rx) w64_rotx(g, rm, rx);
            const float tx = rm[0]*cx + rm[1]*cy + rm[2]*cz;
            const float ty = rm[4]*cx + rm[5]*cy + rm[6]*cz;
            const float tz = rm[8]*cx + rm[9]*cy + rm[10]*cz;
            cx = tx; cy = ty; cz = tz;
        }
    }
    return w70_sphere_culled(g, ne_rdf(g + obj + 0x08u) + cx, ne_rdf(g + obj + 0x0Cu) + cy, ne_rdf(g + obj + 0x10u) + cz, r + pad);
}
static inline void w70_4dbb00_draw(uint8_t *s, uint8_t *g, uint32_t esp0, uint32_t mdl, uint32_t u_off, uint32_t v_off) {
    const uint32_t orig_pl = ne_rd32(g + mdl + 4u);
    if (!orig_pl) return;
    const uint16_t *src = (const uint16_t *)(g + orig_pl);
    uint16_t *dst = (uint16_t *)(g + 0x01DEFE20u);
    memcpy(dst, src, 22u);
    src += 11; dst += 11;
    for (;;) {
        const uint16_t hdr = *src++;
        *dst++ = hdr;
        if (hdr == 0x00FFu) break;
        const int32_t sh = (int16_t)hdr;
        const int32_t cnt = sh < 0 ? -sh : sh;
        for (int32_t i = 0; i < cnt; i++) {
            *dst++ = *src++;
            const int32_t u = (int16_t)(*src++);
            const int32_t v = (int16_t)(*src++);
            *dst++ = (uint16_t)((((u + 2) / 16) * 16) + (int32_t)u_off);
            *dst++ = (uint16_t)((((v + 2) / 16) * 16) + (int32_t)v_off);
        }
    }
    ne_wr32(g + mdl + 4u, 0x01DEFE20u);
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    ne_wr32(g + esp0 - 4u, 0xFFFFFFF0u);
    ne_wr32(s + NE_ESP, esp0 - 4u);
    ne_wr32(s + NE_EAX, mdl);
    sub_42e6c0(s, 0x0042E6C0u, g);
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(g + mdl + 4u, orig_pl);
}
static inline void w70_push_xform_obj(uint8_t *g, uint32_t obj, uint32_t *out_M0) {
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    *out_M0 = M0;
    uint32_t M1 = M0;
    if (M1 + 0x30u <= ne_rd32(g + 0x02670588u)) M1 += 0x30u;
    float m[12]; memcpy(m, g + M0, 48u);
    const float px = ne_rdf(g + obj + 0x08u), py = ne_rdf(g + obj + 0x0Cu), pz = ne_rdf(g + obj + 0x10u);
    m[3]  += m[0] * px + m[1] * py + m[2]  * pz;
    m[7]  += m[4] * px + m[5] * py + m[6]  * pz;
    m[11] += m[8] * px + m[9] * py + m[10] * pz;
    const uint32_t rz = ne_rd32(g + obj + 0x1Cu), ry = ne_rd32(g + obj + 0x18u), rx = ne_rd32(g + obj + 0x14u);
    if (rz) w64_rotz(g, m, rz);
    if (ry) w64_roty(g, m, ry);
    if (rx) w64_rotx(g, m, rx);
    memcpy(g + M1, m, 48u);
    ne_wr32(g + 0x01A557FCu, M1);
}
static inline void w70_pop_mtx(uint8_t *g) {
    const uint32_t Mpop = ne_rd32(g + 0x01A557FCu) - 0x30u;
    if (Mpop >= ne_rd32(g + 0x0267053Cu)) ne_wr32(g + 0x01A557FCu, Mpop);
}

extern void *__real_sub_4dbb00(void *, uint32_t, void *);
void *__wrap_sub_4dbb00(void *state, uint32_t pc, void *memory) {
    (void)pc;
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t mdl = ne_rd32(g + esp0 + 4u);
    const uint32_t u_off = ne_rd32(g + esp0 + 8u);
    const uint32_t v_off = ne_rd32(s + NE_EBX);
    if (!mdl || !ne_rd32(g + mdl + 4u)) return __real_sub_4dbb00(state, 0x004DBB00u, memory);
    w70_4dbb00_draw(s, g, esp0, mdl, u_off, v_off);
    ne_wr32(s + NE_ESP, esp0 + 4u);
    return memory;
}

extern void *__real_sub_4dbe70(void *, uint32_t, void *);
void *__wrap_sub_4dbe70(void *state, uint32_t pc, void *memory) {
    (void)pc;
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t vmask = ne_rd32(s + NE_EAX);
    const uint32_t root = ne_rd32(s + NE_ECX);
    const uint32_t fdiv = ne_rd32(g + esp0 + 4u);
    if (!(vmask & ne_rd32(g + 0x0174B060u))) { ne_wr32(s + NE_ESP, esp0 + 4u); return memory; }
    if (!root || !fdiv || !ne_rd32(g + 0x01A557FCu)) return __real_sub_4dbe70(state, 0x004DBE70u, memory);
    const uint32_t f = ne_rd32(g + 0x0174B03Cu) / fdiv;
    const uint32_t u_off = (f & 3u) << 6;
    const uint32_t v_off = ((f >> 2) & 3u) << 6;
    for (uint32_t obj = ne_rd32(g + root + 0x2Cu); obj; obj = ne_rd32(g + obj + 0x30u)) {
        const uint32_t mdl = ne_rd32(g + obj + 4u);
        if (w70_obj_culled(g, obj, mdl, 20.0f)) continue;
        uint32_t m0; w70_push_xform_obj(g, obj, &m0);
        w70_4dbb00_draw(s, g, esp0, mdl, u_off, v_off);
        w70_pop_mtx(g);
    }
    ne_wr32(s + NE_ESP, esp0 + 4u);
    return memory;
}

extern void *__real_sub_65f2b0(void *, uint32_t, void *);
void *__wrap_sub_65f2b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t root = ne_rd32(s + NE_EAX);
    const uint32_t mdl = ne_rd32(g + esp0 + 4u);
    if (!root || !mdl || !ne_rd32(g + 0x01A557FCu)) return __real_sub_65f2b0(state, 0x0065F2B0u, memory);
    for (uint32_t obj = ne_rd32(g + root + 0x2Cu); obj; obj = ne_rd32(g + obj + 0x30u)) {
        if (w70_obj_culled(g, obj, mdl, 20.0f)) continue;
        uint32_t m0; w70_push_xform_obj(g, obj, &m0);
        const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
        ne_wr32(g + esp0 - 4u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, esp0 - 4u); ne_wr32(s + NE_EAX, mdl);
        sub_42e6c0(s, 0x0042E6C0u, g);
        ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
        w70_pop_mtx(g);
    }
    ne_wr32(s + NE_ESP, esp0 + 4u);
    return memory;
}

extern void *__real_sub_65f370(void *, uint32_t, void *);
void *__wrap_sub_65f370(void *state, uint32_t pc, void *memory) {
    (void)pc;
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t root = ne_rd32(s + NE_EAX);
    const uint16_t tid_arg = ne_rd16(g + esp0 + 4u);
    if (!root || !ne_rd32(g + 0x01A557FCu)) return __real_sub_65f370(state, 0x0065F370u, memory);
    for (uint32_t obj = ne_rd32(g + root + 0x2Cu); obj; obj = ne_rd32(g + obj + 0x30u)) {
        const uint32_t mdl = ne_rd32(g + obj + 4u);
        if (w70_obj_culled(g, obj, mdl, 20.0f)) continue;
        const uint32_t pl = ne_rd32(g + mdl + 4u);
        if (pl) ne_wr16(g + pl + 0x0Eu, (uint16_t)((ne_rd16(g + pl + 0x0Eu) & 0xC000u) | tid_arg));
        uint32_t m0; w70_push_xform_obj(g, obj, &m0);
        const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
        ne_wr32(g + esp0 - 4u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, esp0 - 4u); ne_wr32(s + NE_EAX, mdl);
        sub_42e6c0(s, 0x0042E6C0u, g);
        ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
        w70_pop_mtx(g);
    }
    ne_wr32(s + NE_ESP, esp0 + 4u);
    return memory;
}

/* (515290/515370 moved below w72_apply_obj_xform so they batch directly into W71) */
extern void *__real_sub_515520(void *, uint32_t, void *);
void *__wrap_sub_515520(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t desc = ne_rd32(g + esp0 + 4u);
    if (desc && !ne_rd32(g + desc + 0x2Cu) && w70_obj_culled(g, desc, ne_rd32(g + desc + 4u), 25.0f)) {
        ne_wr32(s + NE_ESP, esp0 + 4u);
        return memory;
    }
    return __real_sub_515520(state, pc, memory);
}

/* ---- Wave 72: Unified vt=0x23 Chunk-to-Trilist Multi-Bucket Batcher (auto-flush, live UV scroll, motion eval) ---- */
typedef struct { float x, y, z; uint32_t col; float u, v; } w71_v24;
typedef struct { float x, y, z; uint32_t col; } w71_vtx_t;
typedef struct {
    uint8_t  vi[3];
    uint8_t  _pad0;
    uint16_t tid;
    uint16_t _pad1;
    float    u[3], v[3];
    uint32_t uv_addr[3];
    float    uv_sc;
    uint32_t mat_diff;
} w71_tri_t;
typedef struct {
    uint32_t mdl_va, vl_va, pl_va;
    uint32_t uv_last_fc;
    uint16_t vtx_off, nv;
    uint16_t tri_off, n_tri;
    uint8_t  n_uniq, const_mat;
    int8_t   ok;
    uint8_t  _pad;
    uint32_t single_mat;
    uint16_t uniq_tid[16];
    uint16_t uniq_cnt[16];
} w71_mesh_t;
#define W71_MCACHE_SLOTS 512u
#define W71_VTX_POOL_MAX 16384u
#define W71_TRI_POOL_MAX 16384u
static w71_mesh_t w71_mcache[W71_MCACHE_SLOTS];
static w71_vtx_t  w71_vtx_pool[W71_VTX_POOL_MAX];
static w71_tri_t  w71_tri_pool[W71_TRI_POOL_MAX];
static uint32_t   w71_vtx_pool_used;
static uint32_t   w71_tri_pool_used;
static uint16_t   w71_mcache_lv = 0xFFFFu;

static inline uint32_t w71_mul_argb(uint32_t c, uint32_t t) {
    if (t == 0xFFFFFFFFu) return c;
    const uint32_t r0 = ((c & 0xFFu) * (t & 0xFFu)) >> 8;
    const uint32_t r1 = (((c >> 8) & 0xFFu) * ((t >> 8) & 0xFFu)) & 0xFF00u;
    const uint32_t r2 = ((((c >> 16) & 0xFFu) * ((t >> 16) & 0xFFu)) & 0xFF00u) << 8;
    const uint32_t r3 = ((((c >> 24) & 0xFFu) * ((t >> 24) & 0xFFu)) & 0xFF00u) << 16;
    return r0 | r1 | r2 | r3;
}

static w71_mesh_t *w71_cnk23_get(const uint8_t *g, uint32_t mdl) {
    if (mdl < 0x10000u) return NULL;
    const uint16_t lv = ne_rd16(g + 0x01934B70u);
    if (lv != w71_mcache_lv) {
        memset(w71_mcache, 0, sizeof w71_mcache);
        w71_vtx_pool_used = 0u;
        w71_tri_pool_used = 0u;
        w71_mcache_lv = lv;
    }
    const uint32_t vl = ne_rd32(g + mdl), pl = ne_rd32(g + mdl + 4u);
    if (vl < 0x10000u || pl < 0x10000u) return NULL;
    const uint32_t h0_idx = ((mdl >> 2) * 2654435761u) & (W71_MCACHE_SLOTS - 1u);
    uint32_t slot = W71_MCACHE_SLOTS;
    for (uint32_t probe = 0u; probe < W71_MCACHE_SLOTS; probe++) {
        const uint32_t i = (h0_idx + probe) & (W71_MCACHE_SLOTS - 1u);
        if (w71_mcache[i].mdl_va == 0u) { slot = i; break; }
        if (w71_mcache[i].mdl_va == mdl && w71_mcache[i].vl_va == vl && w71_mcache[i].pl_va == pl)
            return w71_mcache[i].ok > 0 ? &w71_mcache[i] : NULL;
    }
    if (slot >= W71_MCACHE_SLOTS) return NULL;
    w71_mesh_t *m = &w71_mcache[slot];
    m->mdl_va = mdl; m->vl_va = vl; m->pl_va = pl; m->uv_last_fc = 0xFFFFFFFFu;
    m->vtx_off = (uint16_t)w71_vtx_pool_used; m->nv = 0u;
    m->tri_off = (uint16_t)w71_tri_pool_used; m->n_tri = 0u;
    m->n_uniq = 0u; m->const_mat = 1u; m->single_mat = 0xFFFFFFFFu; m->ok = -1;
    const uint32_t h0 = ne_rd32(g + vl), h1 = ne_rd32(g + vl + 4u);
    if ((h0 & 0xFFu) != 0x23u) return NULL;
    const uint32_t nv = (h1 >> 16) & 0xFFFFu;
    if (nv == 0u || nv > 256u || w71_vtx_pool_used + nv > W71_VTX_POOL_MAX) return NULL;
    const uint32_t vbase = vl + 8u;
    const uint32_t vpool_start = w71_vtx_pool_used;
    const uint32_t pool_start = w71_tri_pool_used;
    w71_vtx_t *vp = &w71_vtx_pool[vpool_start];
    for (uint32_t vi = 0u; vi < nv; vi++) {
        vp[vi].x = ne_rdf(g + vbase + 16u * vi + 0u);
        vp[vi].y = ne_rdf(g + vbase + 16u * vi + 4u);
        vp[vi].z = ne_rdf(g + vbase + 16u * vi + 8u);
        vp[vi].col = ne_rd32(g + vbase + 16u * vi + 12u);
    }
    uint32_t p = pl;
    uint16_t cur_tid = 0u;
    uint32_t mat_diff = 0xFFFFFFFFu;
    int seen_tri = 0;
    for (unsigned guard = 0u; guard < 128u; guard++) {
        const uint16_t w = ne_rd16(g + p);
        const uint32_t op = w & 0xFFu;
        if (op == 0xFFu) break;
        if (op == 0x00u) { p += 2u; continue; }
        if (op == 0x08u || op == 0x09u) {
            cur_tid = (uint16_t)(ne_rd16(g + p + 2u) & 0x1FFFu);
            p += 4u;
            continue;
        }
        if (op >= 0x11u && op <= 0x1Fu) {
            const uint32_t sz = ne_rd16(g + p + 2u);
            if ((op & 1u) && sz >= 2u) {
                const uint32_t bg = ne_rd16(g + p + 4u), ar = ne_rd16(g + p + 6u);
                mat_diff = (ar << 16) | bg;
            }
            p += 4u + sz * 2u;
            continue;
        }
        if (op >= 0x40u && op <= 0x4Fu) {
            const uint32_t sz = ne_rd16(g + p + 2u);
            const uint32_t nstrip = ne_rd16(g + p + 4u) & 0x3FFFu;
            const int has_uv = (op == 0x41u || op == 0x42u || op == 0x44u || op == 0x45u || op == 0x47u || op == 0x48u);
            const float uv_sc = (op == 0x42u || op == 0x45u || op == 0x48u) ? (1.0f / 1023.0f) : (1.0f / 255.0f);
            uint32_t q = p + 6u;
            for (uint32_t si = 0u; si < nstrip; si++) {
                const int16_t sc = (int16_t)ne_rd16(g + q); q += 2u;
                const uint32_t ac = (uint32_t)(sc < 0 ? -sc : sc);
                const int rev = (sc < 0);
                uint16_t sv[64]; float su[64], svv[64]; uint32_t suv_a[64];
                if (ac > 64u) { w71_tri_pool_used = pool_start; return NULL; }
                for (uint32_t k = 0u; k < ac; k++) {
                    sv[k] = ne_rd16(g + q); q += 2u;
                    if (sv[k] >= nv) { w71_tri_pool_used = pool_start; return NULL; }
                    if (has_uv) {
                        suv_a[k] = q;
                        su[k]  = (float)(int16_t)ne_rd16(g + q) * uv_sc; q += 2u;
                        svv[k] = (float)(int16_t)ne_rd16(g + q) * uv_sc; q += 2u;
                    } else { suv_a[k] = 0u; su[k] = 0.0f; svv[k] = 0.0f; }
                }
                for (uint32_t t = 0u; t + 2u < ac; t++) {
                    if (m->n_tri >= 512u || w71_tri_pool_used >= W71_TRI_POOL_MAX) { w71_tri_pool_used = pool_start; return NULL; }
                    if (!seen_tri) { m->single_mat = mat_diff; seen_tri = 1; }
                    else if (mat_diff != m->single_mat) m->const_mat = 0u;
                    const int flip = ((t & 1u) != 0u) ^ rev;
                    const uint32_t idx3[3] = { t, flip ? (t + 2u) : (t + 1u), flip ? (t + 1u) : (t + 2u) };
                    w71_tri_t *tr = &w71_tri_pool[w71_tri_pool_used++];
                    m->n_tri++;
                    const uint16_t t_tid = has_uv ? cur_tid : 0xFFFFu;
                    tr->tid = t_tid;
                    tr->uv_sc = uv_sc;
                    tr->mat_diff = mat_diff;
                    for (unsigned j = 0u; j < 3u; j++) {
                        tr->vi[j] = (uint8_t)sv[idx3[j]];
                        tr->u[j] = su[idx3[j]];
                        tr->v[j] = svv[idx3[j]];
                        tr->uv_addr[j] = suv_a[idx3[j]];
                    }
                    uint8_t ui = 0u;
                    for (; ui < m->n_uniq; ui++) if (m->uniq_tid[ui] == t_tid) { m->uniq_cnt[ui]++; break; }
                    if (ui == m->n_uniq) {
                        if (m->n_uniq >= 16u) { w71_tri_pool_used = pool_start; return NULL; }
                        m->uniq_tid[m->n_uniq] = t_tid;
                        m->uniq_cnt[m->n_uniq] = 1u;
                        m->n_uniq++;
                    }
                }
            }
            p += 4u + sz * 2u;
            continue;
        }
        w71_tri_pool_used = pool_start;
        return NULL;
    }
    if (m->n_tri > 0u) {
        if (m->const_mat && m->single_mat != 0xFFFFFFFFu) {
            for (uint32_t vi = 0u; vi < nv; vi++) vp[vi].col = w71_mul_argb(vp[vi].col, m->single_mat);
        }
        m->nv = (uint16_t)nv;
        w71_vtx_pool_used = vpool_start + nv;
        m->ok = 1;
    }
    return m->ok > 0 ? m : NULL;
}

/* Wave 75: 128 buckets + 384 slabs (24,576 tris, 1.77 MB BSS) + 4096-tri flatten buffer + last_bk cache -> ZERO mid-pass flushes & 48x faster bucket lookup! */
enum { W71_MAX_BKT = 128, W71_SLAB_TRIS = 64, W71_MAX_SLABS = 384, W71_FLAT_TRIS = 4096 };
typedef struct {
    uint32_t tlist;
    uint16_t tid;
    uint8_t  mode; /* 0=opaque, 1=alpha(0x94), 2=additive(0x84), 3=ONE+ONE(0x24) */
    uint8_t  _pad;
    uint32_t n_tri;
    uint16_t head;
    uint16_t tail;
    uint16_t tail_used;
    uint16_t _p2;
} w71_bkt_t;
static w71_bkt_t w71_bkts[W71_MAX_BKT];
static uint32_t  w71_nbkt;
static w71_v24   w71_slabs[W71_MAX_SLABS][W71_SLAB_TRIS * 3];
static uint16_t  w71_slab_next[W71_MAX_SLABS];
static uint32_t  w71_nslabs;
static w71_v24   w71_flat[W71_FLAT_TRIS * 3];
uint32_t sa2v_w75_st[8]; /* 0=flushes, 1=mid_flushes, 2=max_bkt, 3=max_slabs, 4=blk_fast, 5=blk_fb_shd, 6=blk_fb_other, 7=bkt_draws */

void sa2v_w71_flush(void *state, uint8_t *g, uint32_t esp);

static inline w71_bkt_t *w71_bkt_get(uint32_t tlist, uint16_t tid, uint8_t mode) {
    for (uint32_t bi = 0u; bi < w71_nbkt; bi++) {
        if (w71_bkts[bi].tlist == tlist && w71_bkts[bi].tid == tid && w71_bkts[bi].mode == mode)
            return &w71_bkts[bi];
    }
    w71_bkt_t *bk = &w71_bkts[w71_nbkt++];
    bk->tlist = tlist; bk->tid = tid; bk->mode = mode; bk->n_tri = 0u;
    bk->head = 0xFFFFu; bk->tail = 0xFFFFu; bk->tail_used = 0u;
    return bk;
}
static inline w71_v24 *w71_bkt_push_tri(w71_bkt_t *bk) {
    if (bk->head == 0xFFFFu || bk->tail_used >= W71_SLAB_TRIS) {
        const uint16_t si = (uint16_t)w71_nslabs++;
        w71_slab_next[si] = 0xFFFFu;
        if (bk->head == 0xFFFFu) bk->head = si;
        else w71_slab_next[bk->tail] = si;
        bk->tail = si;
        bk->tail_used = 0u;
    }
    bk->n_tri++;
    return &w71_slabs[bk->tail][bk->tail_used++ * 3u];
}

static int w71_append_mdl(void *state, uint8_t *g, uint32_t esp, const float M[12], uint32_t mdl, uint32_t tlist, int32_t tid_ovr, uint32_t tint, uint8_t mode, int live_uv) {
    extern int sa2v_d3d9_lbk_dryrun __attribute__((weak));
    extern int sa2v_ow_capturing(void) __attribute__((weak));
    if (&sa2v_d3d9_lbk_dryrun && sa2v_d3d9_lbk_dryrun) return 0;
    if (&sa2v_ow_capturing && sa2v_ow_capturing()) return 0;
    if (tlist < 0x10000u) return 0;
    const w71_mesh_t *m = w71_cnk23_get(g, mdl);
    if (!m) return 0;
    /* Pre-check slab & bucket space O(n_uniq <= 8): auto-flush cleanly on full so we NEVER partially append! */
    int need_flush = 0;
    uint32_t extra_bkts = 0u, extra_slabs = 0u;
    if (tid_ovr >= 0) {
        const uint16_t tid = (uint16_t)tid_ovr;
        int found = 0;
        for (uint32_t bi = 0u; bi < w71_nbkt; bi++) {
            if (w71_bkts[bi].tlist == tlist && w71_bkts[bi].tid == tid && w71_bkts[bi].mode == mode) {
                found = 1;
                if (w71_bkts[bi].n_tri + m->n_tri > W71_FLAT_TRIS) need_flush = 1;
                const uint32_t rem = W71_SLAB_TRIS - w71_bkts[bi].tail_used;
                if (m->n_tri > rem) extra_slabs += (m->n_tri - rem + W71_SLAB_TRIS - 1u) / W71_SLAB_TRIS;
                break;
            }
        }
        if (!found) { extra_bkts = 1u; extra_slabs = (m->n_tri + W71_SLAB_TRIS - 1u) / W71_SLAB_TRIS; }
    } else {
        for (uint8_t ui = 0u; ui < m->n_uniq; ui++) {
            const uint16_t tid = m->uniq_tid[ui];
            const uint32_t add = m->uniq_cnt[ui];
            int found = 0;
            for (uint32_t bi = 0u; bi < w71_nbkt; bi++) {
                if (w71_bkts[bi].tlist == tlist && w71_bkts[bi].tid == tid && w71_bkts[bi].mode == mode) {
                    found = 1;
                    if (w71_bkts[bi].n_tri + add > W71_FLAT_TRIS) need_flush = 1;
                    const uint32_t rem = W71_SLAB_TRIS - w71_bkts[bi].tail_used;
                    if (add > rem) extra_slabs += (add - rem + W71_SLAB_TRIS - 1u) / W71_SLAB_TRIS;
                    break;
                }
            }
            if (!found) { extra_bkts++; extra_slabs += (add + W71_SLAB_TRIS - 1u) / W71_SLAB_TRIS; }
        }
    }
    if (need_flush || w71_nbkt + extra_bkts > W71_MAX_BKT || w71_nslabs + extra_slabs > W71_MAX_SLABS) {
        sa2v_w75_st[1]++;
        sa2v_w71_flush(state, g, esp);
    }
    /* Wave 78: transform nv unique vertices ONCE instead of 3*n_tri duplicated corners (2-4x fewer matmuls!) */
    const uint32_t nv = m->nv;
    const w71_vtx_t *vp = &w71_vtx_pool[m->vtx_off];
    float tx[256], ty[256], tz[256];
    uint32_t vc[256];
    const float m0 = M[0], m1 = M[1], m2 = M[2],  m3 = M[3];
    const float m4 = M[4], m5 = M[5], m6 = M[6],  m7 = M[7];
    const float m8 = M[8], m9 = M[9], m10 = M[10], m11 = M[11];
    if (m->const_mat) {
        if (tint == 0xFFFFFFFFu) {
            for (uint32_t vi = 0u; vi < nv; vi++) {
                const float lx = vp[vi].x, ly = vp[vi].y, lz = vp[vi].z;
                tx[vi] = m0*lx + m1*ly + m2*lz  + m3;
                ty[vi] = m4*lx + m5*ly + m6*lz  + m7;
                tz[vi] = m8*lx + m9*ly + m10*lz + m11;
                vc[vi] = vp[vi].col;
            }
        } else {
            for (uint32_t vi = 0u; vi < nv; vi++) {
                const float lx = vp[vi].x, ly = vp[vi].y, lz = vp[vi].z;
                tx[vi] = m0*lx + m1*ly + m2*lz  + m3;
                ty[vi] = m4*lx + m5*ly + m6*lz  + m7;
                tz[vi] = m8*lx + m9*ly + m10*lz + m11;
                vc[vi] = w71_mul_argb(vp[vi].col, tint);
            }
        }
    } else {
        for (uint32_t vi = 0u; vi < nv; vi++) {
            const float lx = vp[vi].x, ly = vp[vi].y, lz = vp[vi].z;
            tx[vi] = m0*lx + m1*ly + m2*lz  + m3;
            ty[vi] = m4*lx + m5*ly + m6*lz  + m7;
            tz[vi] = m8*lx + m9*ly + m10*lz + m11;
            vc[vi] = w71_mul_argb(vp[vi].col, tint);
        }
    }
    w71_bkt_t *last_bk = NULL;
    uint32_t last_tid = 0xFFFFFFFFu;
    const w71_tri_t *tris = &w71_tri_pool[m->tri_off];
    if (m->const_mat && !live_uv) {
        for (uint32_t ti = 0u; ti < m->n_tri; ti++) {
            const w71_tri_t *tr = &tris[ti];
            const uint16_t tid = (tid_ovr >= 0) ? (uint16_t)tid_ovr : tr->tid;
            w71_bkt_t *bk = (last_bk && (uint32_t)tid == last_tid) ? last_bk : (last_tid = (uint32_t)tid, last_bk = w71_bkt_get(tlist, tid, mode));
            w71_v24 *dst = w71_bkt_push_tri(bk);
            const uint8_t i0 = tr->vi[0], i1 = tr->vi[1], i2 = tr->vi[2];
            dst[0].x = tx[i0]; dst[0].y = ty[i0]; dst[0].z = tz[i0]; dst[0].col = vc[i0]; dst[0].u = tr->u[0]; dst[0].v = tr->v[0];
            dst[1].x = tx[i1]; dst[1].y = ty[i1]; dst[1].z = tz[i1]; dst[1].col = vc[i1]; dst[1].u = tr->u[1]; dst[1].v = tr->v[1];
            dst[2].x = tx[i2]; dst[2].y = ty[i2]; dst[2].z = tz[i2]; dst[2].col = vc[i2]; dst[2].u = tr->u[2]; dst[2].v = tr->v[2];
        }
    } else {
        for (uint32_t ti = 0u; ti < m->n_tri; ti++) {
            const w71_tri_t *tr = &tris[ti];
            const uint16_t tid = (tid_ovr >= 0) ? (uint16_t)tid_ovr : tr->tid;
            w71_bkt_t *bk = (last_bk && (uint32_t)tid == last_tid) ? last_bk : (last_tid = (uint32_t)tid, last_bk = w71_bkt_get(tlist, tid, mode));
            w71_v24 *dst = w71_bkt_push_tri(bk);
            for (unsigned j = 0u; j < 3u; j++) {
                const uint8_t vi = tr->vi[j];
                dst[j].x = tx[vi]; dst[j].y = ty[vi]; dst[j].z = tz[vi];
                dst[j].col = m->const_mat ? vc[vi] : w71_mul_argb(vc[vi], tr->mat_diff);
                if (live_uv && tr->uv_addr[j]) {
                    dst[j].u = (float)(int16_t)ne_rd16(g + tr->uv_addr[j]) * tr->uv_sc;
                    dst[j].v = (float)(int16_t)ne_rd16(g + tr->uv_addr[j] + 2u) * tr->uv_sc;
                } else {
                    dst[j].u = tr->u[j];
                    dst[j].v = tr->v[j];
                }
            }
        }
    }
    return 1;
}

extern void *sub_424350(void *, uint32_t, void *);
extern void *sub_41b1f0(void *, uint32_t, void *);
extern void *sub_4293b0(void *, uint32_t, void *);
extern void *sub_429330(void *, uint32_t, void *);
extern void *sub_429420(void *, uint32_t, void *);
extern void *sub_41fc30(void *, uint32_t, void *);
extern void *sub_420480(void *, uint32_t, void *);
extern void *sub_42c030(void *, uint32_t, void *);

void sa2v_w71_flush(void *state, uint8_t *g, uint32_t esp) {
    if (__builtin_expect(w71_nbkt == 0u, 1)) return;
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    const uint32_t nb = w71_nbkt;
    sa2v_w75_st[0]++;
    if (nb > sa2v_w75_st[2]) sa2v_w75_st[2] = nb;
    if (w71_nslabs > sa2v_w75_st[3]) sa2v_w75_st[3] = w71_nslabs;
    sa2v_w75_st[7] += nb;
    w71_nbkt = 0u;
    w71_nslabs = 0u;
    if (!&sa2v_d3d9_up_trilist) return;
    uint8_t *s = (uint8_t *)state;
    const uint32_t ctx = ne_rd32(g + 0x02670544u);
    const uint32_t dev = ne_rd32(g + 0x01A557C0u);
    const uint32_t fmt = ne_rd32(g + 0x0174F7FCu);
    const uint32_t vd  = (fmt >= 0x10000u) ? ne_rd32(g + fmt + 0x1Cu) : 0u;
    if (ctx < 0x10000u || dev < 0x10000u || !vd) return;
    const uint32_t s_eax = ne_rd32(s + NE_EAX), s_ecx = ne_rd32(s + NE_ECX), s_edx = ne_rd32(s + NE_EDX);
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    const uint32_t saved_ctx0c = ne_rd32(g + ctx + 0x0Cu);
    const uint32_t saved_tlist = ne_rd32(g + ctx + 0x20u);
    const uint32_t sp = esp - 0x20u;
    /* Upload Identity WorldView -> WVP = Proj (vertices are already in view space) */
    static const float id4[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
    memcpy(g + 0x01AF1160u, id4, 64u);
    ne_wr32(g + sp - 4u, ne_rd32(g + 0x01A557BCu));
    ne_wr32(g + sp - 8u, 0xFFFFFFF0u);
    ne_wr32(s + NE_EAX, 0x01AF1160u); ne_wr32(s + NE_ESP, sp - 8u);
    sub_424350(s, 0x00424350u, g);
    const uint32_t one_ga  = sp - 0x0Cu;
    const uint32_t zero_ga = sp - 0x10u;
    const uint32_t four_ga = sp - 0x14u;
    ne_wrf(g + one_ga, 1.0f);
    ne_wrf(g + zero_ga, 0.0f);
    ne_wr32(g + four_ga, ne_rd32(g + 0x0104DD30u));
    const uint32_t vtbl = ne_rd32(g + dev);
    const uint32_t vfn_f8 = ne_rd32(g + vtbl + 0xF8u);
    const uint32_t vfn_5c = ne_rd32(g + vtbl + 0x5Cu);
    /* Wave 74: hoist invariant fmt/VS/PS/cull setup ONCE per flush, blend ONCE per mode, tex/untex constants ONLY on change! */
    int base_ready = 0;
    int cur_untex = -1;
    int did_any_untex = 0;
    int zwrite_off = 0;
    for (uint8_t mode = 0u; mode <= 3u; mode++) {
        int mode_ready = 0;
        const uint32_t blend_hi = (mode == 3u) ? 0x24000000u : (mode == 2u) ? 0x84000000u : 0x94000000u;
        for (uint32_t bi = 0u; bi < nb; bi++) {
            const w71_bkt_t *bk = &w71_bkts[bi];
            if (bk->mode != mode || bk->n_tri == 0u || bk->head == 0xFFFFu) continue;
            const int untex = (bk->tid == 0xFFFFu);
            if (!untex) {
                const uint32_t tarr = ne_rd32(g + bk->tlist);
                if (tarr < 0x10000u) continue;
                const uint32_t ttex = ne_rd32(g + tarr + 12u * (uint32_t)bk->tid + 8u);
                if (ttex < 0x10000u) continue;
                const uint32_t tsurf = ne_rd32(g + ttex + 0x0Cu);
                if (tsurf < 0x10000u) continue;
                ne_wr32(g + ctx + 0x20u, bk->tlist);
                ne_wr32(g + ctx + 0x28u, (uint32_t)bk->tid);
                ne_wr32(g + ctx + 0x08u, tsurf + 4u);
                ne_wr32(g + ctx + 0x14u, ne_rd32(g + tsurf));
                ne_wr32(g + sp - 0x18u, 0xFFFFFFF0u); ne_wr32(s + NE_EAX, 1u); ne_wr32(s + NE_ESP, sp - 0x18u);
                sub_41b1f0(s, 0x0041B1F0u, g);
            }
            if (!mode_ready) {
                ne_wr32(g + ctx + 0x0Cu, (saved_ctx0c & 0x03FFFFFFu) | blend_hi);
                ne_wr32(g + sp - 0x18u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp - 0x18u);
                sub_4293b0(s, 0x004293B0u, g);
                if (mode == 0u) {
                    ne_wr32(g + sp - 0x18u, 0u); ne_wr32(g + sp - 0x1Cu, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp - 0x1Cu);
                    sub_420480(s, 0x00420480u, g);
                    /* Jast 2026-12-20 (#01 MH semi-transparent rings, #24/#25 SvS1 rings behind foliage):
                     * wrapper state 6 is ALPHATESTENABLE (not ZWRITEENABLE, which is state 5)!
                     * Disable alpha-test (6 -> 0) and restore opaque depth-write via sub_42c030 (ZENABLE=1, ZFUNC=LE, ZWRITE=1, [0x025EFE50]=0). */
                    ne_wr32(g + sp - 0x18u, 0u); ne_wr32(g + sp - 0x1Cu, 6u); ne_wr32(g + sp - 0x20u, 0xFFFFFFF0u);
                    ne_wr32(s + NE_ECX, dev); ne_wr32(s + NE_ESP, sp - 0x20u);
                    __remill_function_call(s, vfn_5c, g);
                    ne_wr32(g + sp - 0x18u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp - 0x18u);
                    sub_42c030(s, 0x0042C030u, g);
                } else {
                    zwrite_off = 1;
                }
                mode_ready = 1;
            }
            if (!base_ready) {
                ne_wr32(g + 0x0174F7E8u, fmt);
                ne_wr32(g + sp - 0x18u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp - 0x18u);
                sub_429330(s, 0x00429330u, g);
                ne_wr32(g + sp - 0x18u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp - 0x18u);
                sub_429420(s, 0x00429420u, g);
                ne_wr32(g + sp - 0x18u, 0xFFFFFFF0u); ne_wr32(s + NE_EAX, 4u); ne_wr32(s + NE_ECX, 0x3Cu); ne_wr32(s + NE_ESP, sp - 0x18u);
                sub_41fc30(s, 0x0041FC30u, g);
                base_ready = 1;
            }
            if (untex != cur_untex) {
                ne_wr32(g + sp - 0x18u, 1u); ne_wr32(g + sp - 0x1Cu, untex ? zero_ga : one_ga); ne_wr32(g + sp - 0x20u, 0x9Bu); ne_wr32(g + sp - 0x24u, 0u);
                ne_wr32(g + sp - 0x28u, 0xFFFFFFF0u); ne_wr32(s + NE_ECX, dev); ne_wr32(s + NE_ESP, sp - 0x28u);
                __remill_function_call(s, vfn_f8, g);
                ne_wr32(g + sp - 0x18u, 1u); ne_wr32(g + sp - 0x1Cu, untex ? four_ga : zero_ga); ne_wr32(g + sp - 0x20u, 0u); ne_wr32(g + sp - 0x24u, 1u);
                ne_wr32(g + sp - 0x28u, 0xFFFFFFF0u); ne_wr32(s + NE_ECX, dev); ne_wr32(s + NE_ESP, sp - 0x28u);
                __remill_function_call(s, vfn_f8, g);
                cur_untex = untex;
                if (untex) did_any_untex = 1;
            }
            const w71_v24 *src_v;
            if (bk->head == bk->tail) {
                src_v = &w71_slabs[bk->head][0];
            } else {
                w71_v24 *dst_v = w71_flat;
                for (uint16_t si = bk->head; si != 0xFFFFu; si = w71_slab_next[si]) {
                    const uint32_t cnt = (si == bk->tail) ? bk->tail_used : W71_SLAB_TRIS;
                    memcpy(dst_v, &w71_slabs[si][0], cnt * 3u * sizeof(w71_v24));
                    dst_v += cnt * 3u;
                }
                src_v = w71_flat;
            }
            if (sa2v_d3d9_up_trilist((const uint8_t *)src_v, bk->n_tri, 24u, vd)) {
                ne_wr32(g + dev + 0x60u, vd); ne_wr32(g + dev + 0x64u, 0u);
            }
        }
    }
    /* Restore PS c0 = 0.0f (if changed), Z-write = 1 (if changed), and ctx state */
    if (did_any_untex && cur_untex != 0) {
        ne_wr32(g + sp - 0x18u, 1u); ne_wr32(g + sp - 0x1Cu, zero_ga); ne_wr32(g + sp - 0x20u, 0u); ne_wr32(g + sp - 0x24u, 1u);
        ne_wr32(g + sp - 0x28u, 0xFFFFFFF0u); ne_wr32(s + NE_ECX, dev); ne_wr32(s + NE_ESP, sp - 0x28u);
        __remill_function_call(s, vfn_f8, g);
    }
    if (zwrite_off) {
        ne_wr32(g + sp - 0x18u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp - 0x18u);
        sub_42c030(s, 0x0042C030u, g);
    }
    ne_wr32(g + ctx + 0x0Cu, saved_ctx0c);
    ne_wr32(g + ctx + 0x20u, saved_tlist);
    ne_wr32(s + NE_EAX, s_eax); ne_wr32(s + NE_ECX, s_ecx); ne_wr32(s + NE_EDX, s_edx);
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(s + NE_ESP, esp);
}

/* Helper: apply NJS_OBJECT local T(pos)*R_zyx(ang) to matrix m */
static inline void w72_apply_obj_xform(const uint8_t *g, float m[12], uint32_t obj) {
    const float px = ne_rdf(g + obj + 8u), py = ne_rdf(g + obj + 12u), pz = ne_rdf(g + obj + 16u);
    m[3]  += m[0]*px + m[1]*py + m[2]*pz;
    m[7]  += m[4]*px + m[5]*py + m[6]*pz;
    m[11] += m[8]*px + m[9]*py + m[10]*pz;
    const uint32_t rz = ne_rd32(g + obj + 0x1Cu), ry = ne_rd32(g + obj + 0x18u), rx = ne_rd32(g + obj + 0x14u);
    if (rz) w64_rotz(g, m, rz);
    if (ry) w64_roty(g, m, ry);
    if (rx) w64_rotx(g, m, rx);
}

/* Helper: evaluate single-node linear NJS_MDATA3 (type=0x7: POS+ANG+SCL) motion onto matrix m */
static inline void w72_eval_mkey_f(const uint8_t *g, uint32_t arr, uint32_t cnt, float frame, float out[3]) {
    if (cnt == 1u || frame <= (float)ne_rd32(g + arr)) {
        out[0] = ne_rdf(g + arr + 4u); out[1] = ne_rdf(g + arr + 8u); out[2] = ne_rdf(g + arr + 12u);
        return;
    }
    const uint32_t last = arr + (cnt - 1u) * 16u;
    if (frame >= (float)ne_rd32(g + last)) {
        out[0] = ne_rdf(g + last + 4u); out[1] = ne_rdf(g + last + 8u); out[2] = ne_rdf(g + last + 12u);
        return;
    }
    for (uint32_t i = 0u; i + 1u < cnt; i++) {
        const uint32_t a0 = arr + i * 16u, a1 = a0 + 16u;
        const float k0 = (float)ne_rd32(g + a0), k1 = (float)ne_rd32(g + a1);
        if (frame <= k1) {
            const float t = (k1 > k0) ? ((frame - k0) / (k1 - k0)) : 0.0f;
            out[0] = ne_rdf(g + a0 + 4u)  + (ne_rdf(g + a1 + 4u)  - ne_rdf(g + a0 + 4u))  * t;
            out[1] = ne_rdf(g + a0 + 8u)  + (ne_rdf(g + a1 + 8u)  - ne_rdf(g + a0 + 8u))  * t;
            out[2] = ne_rdf(g + a0 + 12u) + (ne_rdf(g + a1 + 12u) - ne_rdf(g + a0 + 12u)) * t;
            return;
        }
    }
}
static inline void w72_eval_mkey_a(const uint8_t *g, uint32_t arr, uint32_t cnt, float frame, uint32_t out[3]) {
    if (cnt == 1u || frame <= (float)ne_rd32(g + arr)) {
        out[0] = ne_rd32(g + arr + 4u); out[1] = ne_rd32(g + arr + 8u); out[2] = ne_rd32(g + arr + 12u);
        return;
    }
    const uint32_t last = arr + (cnt - 1u) * 16u;
    if (frame >= (float)ne_rd32(g + last)) {
        out[0] = ne_rd32(g + last + 4u); out[1] = ne_rd32(g + last + 8u); out[2] = ne_rd32(g + last + 12u);
        return;
    }
    for (uint32_t i = 0u; i + 1u < cnt; i++) {
        const uint32_t a0 = arr + i * 16u, a1 = a0 + 16u;
        const float k0 = (float)ne_rd32(g + a0), k1 = (float)ne_rd32(g + a1);
        if (frame <= k1) {
            const float t = (k1 > k0) ? ((frame - k0) / (k1 - k0)) : 0.0f;
            for (int c = 0; c < 3; c++) {
                const int32_t v0 = (int32_t)ne_rd32(g + a0 + 4u + (uint32_t)c * 4u);
                const int32_t v1 = (int32_t)ne_rd32(g + a1 + 4u + (uint32_t)c * 4u);
                out[c] = (uint32_t)(v0 + (int32_t)((float)(v1 - v0) * t));
            }
            return;
        }
    }
}
static int w72_eval_motion_node(const uint8_t *g, float m[12], uint32_t obj, uint32_t mot, float frame) {
    if (mot < 0x10000u) return 0;
    const uint32_t mdata = ne_rd32(g + mot);
    const uint32_t nb = ne_rd32(g + mot + 4u);
    const uint16_t mtype = ne_rd16(g + mot + 8u);
    if (mdata < 0x10000u || mtype != 7u) return 0;
    if (nb > 0u) {
        const float fn = (float)nb;
        if (frame >= fn) frame -= fn * (float)(int)(frame / fn);
        if (frame < 0.0f) frame = 0.0f;
    }
    const uint32_t p0 = ne_rd32(g + mdata + 0u), p1 = ne_rd32(g + mdata + 4u), p2 = ne_rd32(g + mdata + 8u);
    const uint32_t c0 = ne_rd32(g + mdata + 12u), c1 = ne_rd32(g + mdata + 16u), c2 = ne_rd32(g + mdata + 20u);
    float pos[3] = { ne_rdf(g + obj + 8u), ne_rdf(g + obj + 12u), ne_rdf(g + obj + 16u) };
    uint32_t ang[3] = { ne_rd32(g + obj + 0x14u), ne_rd32(g + obj + 0x18u), ne_rd32(g + obj + 0x1Cu) };
    float scl[3] = { ne_rdf(g + obj + 0x20u), ne_rdf(g + obj + 0x24u), ne_rdf(g + obj + 0x28u) };
    if (p0 >= 0x10000u && c0 > 0u) w72_eval_mkey_f(g, p0, c0, frame, pos);
    if (p1 >= 0x10000u && c1 > 0u) w72_eval_mkey_a(g, p1, c1, frame, ang);
    if (p2 >= 0x10000u && c2 > 0u) w72_eval_mkey_f(g, p2, c2, frame, scl);
    m[3]  += m[0]*pos[0] + m[1]*pos[1] + m[2]*pos[2];
    m[7]  += m[4]*pos[0] + m[5]*pos[1] + m[6]*pos[2];
    m[11] += m[8]*pos[0] + m[9]*pos[1] + m[10]*pos[2];
    if (ang[2]) w64_rotz(g, m, ang[2]);
    if (ang[1]) w64_roty(g, m, ang[1]);
    if (ang[0]) w64_rotx(g, m, ang[0]);
    m[0] *= scl[0]; m[4] *= scl[0]; m[8]  *= scl[0];
    m[1] *= scl[1]; m[5] *= scl[1]; m[9]  *= scl[1];
    m[2] *= scl[2]; m[6] *= scl[2]; m[10] *= scl[2];
    return 1;
}

/* Wave 72D: Batched 0x515290 (61 pipes in cc_e Sec A) + 0x515370 (4 panels in Sec B) directly into W71! */
extern void *__real_sub_515290(void *, uint32_t, void *);
void *__wrap_sub_515290(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    if (!(ne_rd32(s + NE_EAX) & ne_rd32(g + 0x0174B060u))) { ne_wr32(s + NE_ESP, esp0 + 4u); return memory; }
    const uint32_t obj = ne_rd32(g + esp0 + 4u);
    if (obj >= 0x10000u && !ne_rd32(g + obj + 0x2Cu)) {
        const uint32_t mdl = ne_rd32(g + obj + 4u);
        if (w70_obj_culled(g, obj, mdl, 25.0f)) {
            ne_wr32(s + NE_ESP, esp0 + 4u);
            return memory;
        }
        const uint32_t M0 = ne_rd32(g + 0x01A557FCu), ctx = ne_rd32(g + 0x02670544u);
        w71_mesh_t *wm = (M0 && ctx) ? w71_cnk23_get(g, mdl) : NULL;
        if (wm) {
            const uint32_t uv_anim = ne_rd32(g + esp0 + 8u);
            const int32_t tid_ovr = (int32_t)(ne_rd16(g + esp0 + 12u) & 0x1FFFu);
            const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
            if (uv_anim >= 0x10000u && wm->uv_last_fc != fc) {
                wm->uv_last_fc = fc;
                const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
                ne_wr32(g + esp0 - 4u, fc * 2u);
                ne_wr32(g + esp0 - 8u, mdl);
                ne_wr32(g + esp0 - 12u, 0xFFFFFFF0u);
                ne_wr32(s + NE_ESI, uv_anim); ne_wr32(s + NE_ESP, esp0 - 12u);
                sub_795790(s, 0x00795790u, g);
                ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
                ne_wr32(s + NE_ESP, esp0);
            }
            float m[12]; memcpy(m, g + M0, 48u);
            w72_apply_obj_xform(g, m, obj);
            const uint32_t tlist = ne_rd32(g + ctx + 0x20u);
            if (w71_append_mdl(state, g, esp0, m, mdl, tlist, tid_ovr, 0xFFFFFFFFu, 0u, 1)) {
                ne_wr32(s + NE_ESP, esp0 + 4u);
                return memory;
            }
        }
    }
    return __real_sub_515290(state, pc, memory);
}

extern void *__real_sub_515370(void *, uint32_t, void *);
void *__wrap_sub_515370(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t obj = ne_rd32(g + esp0 + 4u);
    if (obj >= 0x10000u && !ne_rd32(g + obj + 0x2Cu)) {
        const uint32_t mdl = ne_rd32(g + obj + 4u);
        if (w70_obj_culled(g, obj, mdl, 25.0f)) {
            ne_wr32(s + NE_ESP, esp0 + 4u);
            return memory;
        }
        const uint32_t M0 = ne_rd32(g + 0x01A557FCu), ctx = ne_rd32(g + 0x02670544u);
        if (M0 && ctx) {
            const int32_t tid_ovr = (int32_t)(ne_rd16(g + esp0 + 8u) & 0x1FFFu);
            float m[12]; memcpy(m, g + M0, 48u);
            w72_apply_obj_xform(g, m, obj);
            const uint32_t tlist = ne_rd32(g + ctx + 0x20u);
            if (w71_append_mdl(state, g, esp0, m, mdl, tlist, tid_ovr, 0x80FFFFFFu, 2u, 0)) {
                ne_wr32(s + NE_ESP, esp0 + 4u);
                return memory;
            }
        }
    }
    return __real_sub_515370(state, pc, memory);
}

extern void *__real_sub_4d0110(void *, uint32_t, void *);
void *__wrap_sub_4d0110(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t mdl = ne_rd32(s + NE_EDI), M0 = ne_rd32(g + 0x01A557FCu);
    if (mdl && M0) {
        float m[12]; memcpy(m, g + M0, 48u);
        const int32_t tid = (int32_t)(ne_rd32(g + 0x0174B03Cu) % 13u);
        if (w71_append_mdl(state, g, esp0, m, mdl, 0x0164A3F4u, tid, 0xFFFFFFFFu, 1u, 0)) {
            ne_wr32(s + NE_ESP, esp0 + 4u);
            return memory;
        }
    }
    return __real_sub_4d0110(state, pc, memory);
}

extern void *__real_sub_4cf320(void *, uint32_t, void *);
void *__wrap_sub_4cf320(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (M0) {
        float m[12]; memcpy(m, g + M0, 48u);
        const int32_t tid = (int32_t)(ne_rd32(g + 0x0174B03Cu) % 13u);
        if (w71_append_mdl(state, g, esp0, m, 0x0164561Cu, 0x0164A3F4u, tid, 0xFFFFFFFFu, 1u, 0)) {
            ne_wr32(s + NE_ESP, esp0 + 4u);
            return memory;
        }
    }
    return __real_sub_4cf320(state, pc, memory);
}

extern void *__real_sub_716520(void *, uint32_t, void *);
void *__wrap_sub_716520(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t mdl = ne_rd32(s + NE_ESI);
    if (mdl == 0x01643AFCu || mdl == 0x016441C4u || mdl == 0x01645D2Cu || mdl == 0x016454DCu ||
        mdl == 0x00A7E82Cu || mdl == 0x00A3C03Cu || mdl == 0x00A40724u || mdl == 0x00A40564u || mdl == 0x00A403BCu) {
        const uint32_t esp0 = ne_rd32(s + NE_ESP);
        const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
        const uint32_t ctx = ne_rd32(g + 0x02670544u);
        if (M0 && ctx) {
            const float sc = ne_rdf(g + esp0 + 4u);
            float m[12]; memcpy(m, g + M0, 48u);
            m[0] *= sc; m[1] *= sc; m[2]  *= sc;
            m[4] *= sc; m[5] *= sc; m[6]  *= sc;
            m[8] *= sc; m[9] *= sc; m[10] *= sc;
            const uint32_t tlist = ne_rd32(g + ctx + 0x20u);
            if (w71_append_mdl(state, g, esp0, m, mdl, tlist, -1, 0xFFFFFFFFu, 0u, 0)) {
                ne_wr32(s + NE_ESP, esp0 + 4u);
                return memory;
            }
        }
    }
    return __real_sub_716520(state, pc, memory);
}

extern void *__real_sub_6bb450(void *, uint32_t, void *);
void *__wrap_sub_6bb450(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t mdl = ne_rd32(s + NE_ESI);
    if (mdl == 0x0164249Cu || mdl == 0x0164208Cu) {
        const uint32_t esp0 = ne_rd32(s + NE_ESP);
        const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
        const uint32_t ctx = ne_rd32(g + 0x02670544u);
        const uint32_t tint = ne_rd32(s + NE_EAX);
        if (M0 && ctx) {
            float m[12]; memcpy(m, g + M0, 48u);
            const uint32_t tlist = ne_rd32(g + ctx + 0x20u);
            if (w71_append_mdl(state, g, esp0, m, mdl, tlist, -1, tint, 1u, 0)) {
                ne_wr32(s + NE_ESP, esp0 + 4u);
                return memory;
            }
        }
    }
    return __real_sub_6bb450(state, pc, memory);
}

extern void *__real_sub_4d4110(void *, uint32_t, void *);
void *__wrap_sub_4d4110(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    if (ne_rd16(g + 0x01934B70u) == 35u) {
        const uint32_t esp0 = ne_rd32(s + NE_ESP);
        const uint32_t mdl = ne_rd32(s + NE_ESI), M0 = ne_rd32(g + 0x01A557FCu), ctx = ne_rd32(g + 0x02670544u);
        if (mdl && M0 && ctx) {
            float m[12]; memcpy(m, g + M0, 48u);
            const uint32_t tlist = ne_rd32(g + ctx + 0x20u);
            if (w71_append_mdl(state, g, esp0, m, mdl, tlist, -1, ne_rd32(s + NE_EAX), 2u, 0)) {
                ne_wr32(s + NE_ESP, esp0 + 4u);
                return memory;
            }
        }
    }
    return __real_sub_4d4110(state, pc, memory);
}

extern void *__real_sub_4d4210(void *, uint32_t, void *);
void *__wrap_sub_4d4210(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t obj = ne_rd32(s + NE_EDX);
    if (obj == 0x01457CFCu || obj == 0x01457584u || obj == 0x014577ECu) {
        const uint32_t esp0 = ne_rd32(s + NE_ESP);
        const uint32_t mdl = ne_rd32(g + obj + 4u), M0 = ne_rd32(g + 0x01A557FCu), ctx = ne_rd32(g + 0x02670544u);
        const uint32_t mot = ne_rd32(g + esp0 + 4u);
        const float frame = ne_rdf(g + esp0 + 8u);
        if (mdl && M0 && ctx) {
            float m[12]; memcpy(m, g + M0, 48u);
            if (w72_eval_motion_node(g, m, obj, mot, frame)) {
                const uint32_t tlist = ne_rd32(g + ctx + 0x20u);
                if (w71_append_mdl(state, g, esp0, m, mdl, tlist, -1, ne_rd32(s + NE_EAX), 2u, 0)) {
                    ne_wr32(s + NE_ESP, esp0 + 4u);
                    return memory;
                }
            }
        }
    }
    return __real_sub_4d4210(state, pc, memory);
}

/* Wave 72B: Native 0x515070 (66 wall lights in cc_e) directly into W71 batcher — zero translated x86 or _ftol! */
extern void *__real_sub_515070(void *, uint32_t, void *);
void *__wrap_sub_515070(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t arr = ne_rd32(g + esp0 + 4u);
    const int32_t cnt = (int32_t)ne_rd32(g + esp0 + 8u);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu), ctx = ne_rd32(g + 0x02670544u);
    if (arr >= 0x10000u && cnt > 0 && cnt <= 32 && M0 && ctx) {
        const uint32_t o0 = ne_rd32(g + arr), o1 = ne_rd32(g + arr + (uint32_t)((cnt - 1) * 4));
        if (o0 >= 0x10000u && o1 >= 0x10000u) {
            const float x0 = ne_rdf(g + o0 + 8u), y0 = ne_rdf(g + o0 + 12u), z0 = ne_rdf(g + o0 + 16u);
            const float x1 = ne_rdf(g + o1 + 8u), y1 = ne_rdf(g + o1 + 12u), z1 = ne_rdf(g + o1 + 16u);
            const float dx = x1 - x0, dy = y1 - y0, dz = z1 - z0;
            const float rad = 0.5f * __builtin_sqrtf(dx*dx + dy*dy + dz*dz) + 45.0f;
            if (w70_sphere_culled(g, 0.5f * (x0 + x1), 0.5f * (y0 + y1), 0.5f * (z0 + z1), rad)) {
                ne_wr32(s + NE_ESP, esp0 + 4u);
                return memory;
            }
            const uint32_t tlist = ne_rd32(g + ctx + 0x20u);
            const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
            const uint32_t period = (uint32_t)(12 * cnt + 48);
            const int32_t t = (int32_t)(fc % period);
            const float gf = ne_rdf(g + 0x01A5AE24u);
            float base_m[12]; memcpy(base_m, g + M0, 48u);
            for (int32_t i = 0; i < cnt; i++) {
                const int32_t off = t - 12 * i;
                if (off < 0 || off >= 60) continue;
                const uint32_t obj = ne_rd32(g + arr + (uint32_t)i * 4u);
                if (obj < 0x10000u) continue;
                const uint32_t mdl = ne_rd32(g + obj + 4u);
                if (mdl < 0x10000u) continue;
                const int32_t a = (off < 15) ? (int32_t)((double)off * (255.0 / 14.0)) : (int32_t)((double)(59 - off) * (255.0 / 44.0));
                const uint32_t ca = (uint32_t)(a < 0 ? 0 : (a > 255 ? 255 : a));
                const uint32_t cg = (uint32_t)(int32_t)((float)ca * gf);
                const uint32_t cb = (uint32_t)(int32_t)((double)ca * 0.25);
                const uint32_t col = (ca << 24) | (ca << 16) | ((cg & 0xFFu) << 8) | (cb & 0xFFu);
                float m[12]; memcpy(m, base_m, 48u);
                w72_apply_obj_xform(g, m, obj);
                if (!w71_append_mdl(state, g, esp0, m, mdl, tlist, -1, col, 2u, 0))
                    return __real_sub_515070(state, pc, memory);
            }
            ne_wr32(s + NE_ESP, esp0 + 4u);
            return memory;
        }
    }
    return __real_sub_515070(state, pc, memory);
}

/* Wave 72C: Native 0x514E80 (3x48 = 144 wall lights in cc_e Sec H) with frustum cull + W71 batcher! */
extern void *__real_sub_514e80(void *, uint32_t, void *);
void *__wrap_sub_514e80(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu), ctx = ne_rd32(g + 0x02670544u);
    if (w70_sphere_culled(g, 0.0f, 0.0f, 0.0f, 220.0f)) {
        ne_wr32(s + NE_ESP, esp0 + 4u);
        return memory;
    }
    if (M0 && ctx) {
        const uint32_t tlist = ne_rd32(g + ctx + 0x20u);
        const int32_t t = (int32_t)(ne_rd32(g + 0x0174B03Cu) % 120u);
        float base_m[12]; memcpy(base_m, g + M0, 48u);
        for (int32_t i = 0; i < 6; i++) {
            const int32_t off = t - 12 * i;
            if (off < 0 || off >= 60) continue;
            const int32_t a = (off < 15) ? (int32_t)((double)off * (255.0 / 14.0)) : (int32_t)((double)(59 - off) * (255.0 / 44.0));
            const uint32_t ca = (uint32_t)(a < 0 ? 0 : (a > 255 ? 255 : a));
            const uint32_t cg = (uint32_t)(int32_t)((double)ca * 0.30000001192092896);
            const uint32_t col = (ca << 24) | (ca << 16) | ((cg & 0xFFu) << 8) | (cg & 0xFFu);
            for (uint32_t k = 0u; k < 4u; k++) {
                const uint32_t tbl = ne_rd32(g + 0x0145D464u + k * 4u);
                if (tbl < 0x10000u) continue;
                const uint32_t o_pair[2] = { ne_rd32(g + tbl + (uint32_t)i * 4u), ne_rd32(g + tbl + (uint32_t)(5 - i) * 4u) };
                for (int p = 0; p < 2; p++) {
                    if (o_pair[p] < 0x10000u) continue;
                    float m[12]; memcpy(m, base_m, 48u);
                    w72_apply_obj_xform(g, m, o_pair[p]);
                    if (!w71_append_mdl(state, g, esp0, m, 0x01458514u, tlist, -1, col, 2u, 0))
                        return __real_sub_514e80(state, pc, memory);
                }
            }
        }
        ne_wr32(s + NE_ESP, esp0 + 4u);
        return memory;
    }
    return __real_sub_514e80(state, pc, memory);
}

/* Wave 76: exported helpers for nh_42e6c0 (cc_e Sec C gears) & sa2v_ringdraw.c (1-draw 3D rings inside W71!) */
int sa2v_w71_append_42e6c0(void *state, uint8_t *g, uint32_t esp, uint32_t mdl, uint32_t tlist) {
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (M0 < 0x10000u) return 0;
    float m[12]; memcpy(m, g + M0, 48u);
    return w71_append_mdl(state, g, esp, m, mdl, tlist, -1, 0xFFFFFFFFu, 0u, 0);
}
int sa2v_w71_append_raw_tris(void *state, uint8_t *g, uint32_t esp, uint32_t tlist, uint16_t tid, uint8_t mode, const void *tris_v24, uint32_t ntri) {
    extern int sa2v_d3d9_lbk_dryrun __attribute__((weak));
    extern int sa2v_ow_capturing(void) __attribute__((weak));
    if (&sa2v_d3d9_lbk_dryrun && sa2v_d3d9_lbk_dryrun) return 0;
    if (&sa2v_ow_capturing && sa2v_ow_capturing()) return 0;
    if (tlist < 0x10000u || ntri == 0u || ntri > W71_FLAT_TRIS) return 0;
    int need_flush = 0;
    uint32_t extra_bkts = 0u, extra_slabs = 0u;
    int found = 0;
    for (uint32_t bi = 0u; bi < w71_nbkt; bi++) {
        if (w71_bkts[bi].tlist == tlist && w71_bkts[bi].tid == tid && w71_bkts[bi].mode == mode) {
            found = 1;
            if (w71_bkts[bi].n_tri + ntri > W71_FLAT_TRIS) need_flush = 1;
            const uint32_t rem = W71_SLAB_TRIS - w71_bkts[bi].tail_used;
            if (ntri > rem) extra_slabs = (ntri - rem + W71_SLAB_TRIS - 1u) / W71_SLAB_TRIS;
            break;
        }
    }
    if (!found) { extra_bkts = 1u; extra_slabs = (ntri + W71_SLAB_TRIS - 1u) / W71_SLAB_TRIS; }
    if (need_flush || w71_nbkt + extra_bkts > W71_MAX_BKT || w71_nslabs + extra_slabs > W71_MAX_SLABS) {
        sa2v_w75_st[1]++;
        sa2v_w71_flush(state, g, esp);
    }
    w71_bkt_t *bk = w71_bkt_get(tlist, tid, mode);
    const w71_v24 *src = (const w71_v24 *)tris_v24;
    uint32_t left = ntri;
    while (left > 0u) {
        if (bk->head == 0xFFFFu || bk->tail_used >= W71_SLAB_TRIS) {
            const uint16_t si = (uint16_t)w71_nslabs++;
            w71_slab_next[si] = 0xFFFFu;
            if (bk->head == 0xFFFFu) bk->head = si;
            else w71_slab_next[bk->tail] = si;
            bk->tail = si;
            bk->tail_used = 0u;
        }
        uint32_t take = W71_SLAB_TRIS - bk->tail_used;
        if (take > left) take = left;
        memcpy(&w71_slabs[bk->tail][bk->tail_used * 3u], src, take * 3u * sizeof(w71_v24));
        bk->tail_used = (uint16_t)(bk->tail_used + take);
        bk->n_tri += take;
        src += take * 3u;
        left -= take;
    }
    return 1;
}

static inline uint32_t w76_5156a0(const uint8_t *g, float a, int32_t deg) {
    const int32_t dm = (deg < 0 ? -deg : deg) % 360;
    const int32_t idx = dm >> 2;
    const float frac = (float)dm * 0.25f - (float)idx;
    const uint16_t w0 = ne_rd16(g + 0x0145D2B0u + (uint32_t)idx * 2u);
    const uint32_t ca = (uint32_t)(uint8_t)(int32_t)(255.0f * a);
    const uint32_t r0 = (uint32_t)(uint8_t)(int32_t)((float)((w0 & 0x1Fu) << 2) * a);
    const uint32_t g0 = (uint32_t)(uint8_t)(int32_t)((float)((w0 >> 3) & 0x7Cu) * a);
    const uint32_t b0 = (uint32_t)(uint8_t)(int32_t)((float)((w0 >> 8) & 0x7Cu) * a);
    if (frac == 0.0f) return (ca << 24) | (r0 << 16) | (g0 << 8) | b0;
    const int32_t idx2 = (idx + 1 < 360) ? (idx + 1) : 0;
    const uint16_t w1 = ne_rd16(g + 0x0145D2B0u + (uint32_t)idx2 * 2u);
    const uint32_t r1 = (uint32_t)(uint8_t)(int32_t)((float)((w1 & 0x1Fu) << 2) * a);
    const uint32_t g1 = (uint32_t)(uint8_t)(int32_t)((float)((w1 >> 3) & 0x7Cu) * a);
    const uint32_t b1 = (uint32_t)(uint8_t)(int32_t)((float)((w1 >> 8) & 0x7Cu) * a);
    const float omf = 1.0f - frac;
    const uint32_t r  = (uint32_t)(uint8_t)((int32_t)((float)r1 * frac) + (int32_t)((float)r0 * omf));
    const uint32_t gr = (uint32_t)(uint8_t)((int32_t)((float)g1 * frac) + (int32_t)((float)g0 * omf));
    const uint32_t b  = (uint32_t)(uint8_t)((int32_t)((float)b1 * frac) + (int32_t)((float)b0 * omf));
    return (ca << 24) | (r << 16) | (gr << 8) | b;
}

/* Wave 76/77: Pure-native 0x515A10 core (Sec F vortex halos + 18 opaque pipe walls 0x145843C -> 3 W71 draws) */
static int w76_run_515a10(void *state, uint8_t *g, uint32_t esp0, const float in_m[12], int32_t angle_deg) {
    const uint32_t nb = ne_rd32(g + 0x01457C00u);
    if (nb == 0u || ne_rd32(g + 0x01A55798u) != 0u ||
        !w71_cnk23_get(g, 0x01457CE4u) || !w71_cnk23_get(g, 0x0145828Cu) || !w71_cnk23_get(g, 0x0145843Cu))
        return 0;
    float base_m[12]; memcpy(base_m, in_m, 48u);
    if (angle_deg > 0) w64_roty(g, base_m, 0x71Cu);
    int32_t nseg = (angle_deg < 0 ? -angle_deg : angle_deg) / 10;
    if (nseg > 18) nseg = 18;
    const int32_t step_deg = (angle_deg >= 0) ? 10 : -10;
    const int32_t step_f = (nseg * (int32_t)nb) / 4;
    int32_t cnt[18]; memset(cnt, 0, sizeof cnt);
    float sum_a[18], sum_r[18], sum_g[18], sum_b[18];
    memset(sum_a, 0, sizeof sum_a); memset(sum_r, 0, sizeof sum_r);
    memset(sum_g, 0, sizeof sum_g); memset(sum_b, 0, sizeof sum_b);
    const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
    const float inv_nb = 1.0f / (float)nb;
    for (int32_t grp = 0, base_t = 0; grp < 4; grp++, base_t += step_f) {
        for (int32_t k = 0, t_off = base_t; k < 8; k++, t_off += 5) {
            const int32_t t_raw = t_off + (int32_t)fc;
            const int32_t f_int = t_raw % (int32_t)nb;
            const int32_t seg = (nseg > 0) ? ((t_raw / (int32_t)nb) % nseg) : 0;
            float frame = (float)f_int;
            const float u = frame * inv_nb;
            const uint32_t c_ang = (uint32_t)(int32_t)((double)u * 65536.0 - 32768.0);
            float sn, cs; w64_sincos(g, c_ang, &sn, &cs);
            const float w = 0.5f + 0.25f * (cs + 1.0f);
            const uint32_t col = w76_5156a0(g, w, (t_raw * 4) % 360);
            sum_a[seg] += w; cnt[seg]++;
            sum_r[seg] += (float)((col >> 16) & 0xFFu) * (1.0f / 255.0f);
            sum_g[seg] += (float)((col >> 8) & 0xFFu) * (1.0f / 255.0f);
            sum_b[seg] += (float)(col & 0xFFu) * (1.0f / 255.0f);
            if (step_deg > 0) frame = (float)(nb - 1u) - frame;
            float m[12]; memcpy(m, base_m, 48u);
            const uint32_t ry = (uint32_t)(int32_t)((double)(seg * step_deg) * 182.04444885253906);
            if (ry) w64_roty(g, m, ry);
            if (!w72_eval_motion_node(g, m, 0x01457CFCu, 0x01457BFCu, frame) ||
                !w71_append_mdl(state, g, esp0, m, 0x01457CE4u, 0x01457BF4u, -1, col, 2u, 0))
                return 0;
        }
    }
    for (int32_t seg = 0, deg_acc = 0; seg < nseg; seg++, deg_acc += step_deg) {
        float a = sum_a[seg] * 0.1f;
        float r = sum_r[seg], gr = sum_g[seg], b = sum_b[seg];
        const uint32_t ry = (uint32_t)(int32_t)((double)deg_acc * 182.04444885253906);
        float m[12]; memcpy(m, base_m, 48u);
        if (ry) w64_roty(g, m, ry);
        if (cnt[seg] != 0) {
            if (a > 1.0f) a = 1.0f;
            const float inv_n = a / (float)cnt[seg];
            r *= inv_n; gr *= inv_n; b *= inv_n;
            const uint32_t col1 = ((uint32_t)(uint8_t)(int32_t)(a * 255.0f) << 24)
                                | ((uint32_t)(uint8_t)(int32_t)(r * 255.0f) << 16)
                                | ((uint32_t)(uint8_t)(int32_t)(gr * 255.0f) << 8)
                                |  (uint32_t)(uint8_t)(int32_t)(b * 255.0f);
            if (!w71_append_mdl(state, g, esp0, m, 0x0145828Cu, 0x01458034u, -1, col1, 2u, 0))
                return 0;
        }
        float r2 = r * 2.0f + 0.2f; if (r2 > 1.0f) r2 = 1.0f;
        float g2 = gr * 2.0f + 0.2f; if (g2 > 1.0f) g2 = 1.0f;
        float b2 = b * 2.0f + 0.2f; if (b2 > 1.0f) b2 = 1.0f;
        const uint32_t col2 = ((uint32_t)(uint8_t)(int32_t)(a * 255.0f) << 24)
                            | ((uint32_t)(uint8_t)(int32_t)(r2 * 255.0f) << 16)
                            | ((uint32_t)(uint8_t)(int32_t)(g2 * 255.0f) << 8)
                            |  (uint32_t)(uint8_t)(int32_t)(b2 * 255.0f);
        if (!w71_append_mdl(state, g, esp0, m, 0x0145843Cu, 0x014582F4u, -1, col2, 0u, 0))
            return 0;
    }
    return 1;
}

extern void *__real_sub_515a10(void *, uint32_t, void *);
void *__wrap_sub_515a10(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP);
    const int32_t angle_deg = (int32_t)ne_rd32(g + esp0 + 4u);
    const uint32_t vis_mask = ne_rd32(g + esp0 + 8u);
    if ((vis_mask && !(ne_rd32(g + 0x0174B060u) & vis_mask)) || w70_sphere_culled(g, 0.0f, 0.0f, 0.0f, 355.0f)) {
        ne_wr32(s + NE_ESP, esp0 + 4u);
        return memory;
    }
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (M0 >= 0x10000u) {
        float base_m[12]; memcpy(base_m, g + M0, 48u);
        if (w76_run_515a10(state, g, esp0, base_m, angle_deg)) {
            ne_wr32(s + NE_ESP, esp0 + 4u);
            return memory;
        }
    }
    return __real_sub_515a10(state, pc, memory);
}


/* ---- Wave 73/78: Indexed vt=0x29 CPU-lit W71 batcher (local-space L=M^T*L + unique-vtx xform -> 3-6x faster BLOCK/BLOCK2/SHUTTER!) ---- */
typedef struct { float x, y, z, nx, ny, nz; } w73_vtx29_t;
typedef struct {
    uint8_t  vi[3];
    uint8_t  sfl; /* strip flags: bit0=IL(unlit), bit3=UA(alpha), bit4=DB(double-sided) */
    uint16_t tid;
    uint16_t _pad;
    float    u[3], v[3];
    uint32_t mat_diff;
} w73_tri29_t;
typedef struct {
    uint32_t mdl_va, vl_va, pl_va;
    uint16_t vtx_off, nv;
    uint16_t tri_off, n_tri;
    uint8_t  n_uniq, has_dbl;
    int8_t   ok;
    uint8_t  _pad;
    uint16_t uniq_tid[8];
    uint16_t uniq_cnt[8];
    uint8_t  uniq_alpha[8];
} w73_mesh29_t;
#define W73_MCACHE_SLOTS 64u
#define W73_VTX_POOL_MAX 4096u
#define W73_TRI_POOL_MAX 4096u
static w73_mesh29_t w73_mcache29[W73_MCACHE_SLOTS];
static w73_vtx29_t  w73_vtx_pool[W73_VTX_POOL_MAX];
static w73_tri29_t  w73_tri_pool[W73_TRI_POOL_MAX];
static uint32_t     w73_vtx_pool_used;
static uint32_t     w73_tri_pool_used;
static uint16_t     w73_mcache_lv = 0xFFFFu;

static const w73_mesh29_t *w73_cnk29_get(const uint8_t *g, uint32_t mdl) {
    if (mdl < 0x10000u) return NULL;
    const uint16_t lv = ne_rd16(g + 0x01934B70u);
    if (lv != w73_mcache_lv) {
        memset(w73_mcache29, 0, sizeof w73_mcache29);
        w73_vtx_pool_used = 0u;
        w73_tri_pool_used = 0u;
        w73_mcache_lv = lv;
    }
    const uint32_t vl = ne_rd32(g + mdl), pl = ne_rd32(g + mdl + 4u);
    if (vl < 0x10000u || pl < 0x10000u) return NULL;
    for (unsigned i = 0u; i < W73_MCACHE_SLOTS; i++) {
        if (w73_mcache29[i].mdl_va == mdl && w73_mcache29[i].vl_va == vl && w73_mcache29[i].pl_va == pl)
            return w73_mcache29[i].ok > 0 ? &w73_mcache29[i] : NULL;
    }
    unsigned slot = 0u;
    for (; slot < W73_MCACHE_SLOTS; slot++) if (w73_mcache29[slot].mdl_va == 0u) break;
    if (slot >= W73_MCACHE_SLOTS) return NULL;
    w73_mesh29_t *m = &w73_mcache29[slot];
    m->mdl_va = mdl; m->vl_va = vl; m->pl_va = pl;
    m->vtx_off = (uint16_t)w73_vtx_pool_used; m->nv = 0u;
    m->tri_off = (uint16_t)w73_tri_pool_used; m->n_tri = 0u;
    m->n_uniq = 0u; m->has_dbl = 0u; m->ok = -1;
    const uint32_t h0 = ne_rd32(g + vl), h1 = ne_rd32(g + vl + 4u);
    if ((h0 & 0xFFu) != 0x29u) return NULL;
    const uint32_t nv = (h1 >> 16) & 0xFFFFu;
    if (nv == 0u || nv > 256u || w73_vtx_pool_used + nv > W73_VTX_POOL_MAX) return NULL;
    const uint32_t vbase = vl + 8u;
    const uint32_t vstart = w73_vtx_pool_used;
    const uint32_t tstart = w73_tri_pool_used;
    w73_vtx29_t *vp = &w73_vtx_pool[vstart];
    for (uint32_t vi = 0u; vi < nv; vi++) {
        const uint32_t va = vbase + 24u * vi;
        vp[vi].x  = ne_rdf(g + va + 0u);  vp[vi].y  = ne_rdf(g + va + 4u);  vp[vi].z  = ne_rdf(g + va + 8u);
        vp[vi].nx = ne_rdf(g + va + 12u); vp[vi].ny = ne_rdf(g + va + 16u); vp[vi].nz = ne_rdf(g + va + 20u);
    }
    uint32_t p = pl;
    uint16_t cur_tid = 0u;
    uint32_t mat_diff = 0xFFFFFFFFu;
    for (unsigned guard = 0u; guard < 128u; guard++) {
        const uint16_t w = ne_rd16(g + p);
        const uint32_t op = w & 0xFFu;
        if (op == 0xFFu) break;
        if (op == 0x00u) { p += 2u; continue; }
        if (op < 0x08u) { p += 2u; continue; }
        if (op == 0x08u || op == 0x09u) {
            cur_tid = (uint16_t)(ne_rd16(g + p + 2u) & 0x1FFFu);
            p += 4u; continue;
        }
        if (op >= 0x11u && op <= 0x3Fu) {
            const uint32_t sz = ne_rd16(g + p + 2u);
            if ((op & 1u) && sz >= 2u) {
                const uint32_t bg = ne_rd16(g + p + 4u), ar = ne_rd16(g + p + 6u);
                mat_diff = (ar << 16) | bg;
            }
            p += 4u + sz * 2u; continue;
        }
        if (op >= 0x40u && op <= 0x4Fu) {
            const uint32_t sz = ne_rd16(g + p + 2u);
            const uint32_t nstrip = ne_rd16(g + p + 4u) & 0x3FFFu;
            const uint8_t sfl = (uint8_t)((w >> 8) & 0xFFu);
            if (sfl & 0x40u) { w73_tri_pool_used = tstart; return NULL; }
            const int has_uv = (op == 0x41u || op == 0x42u || op == 0x44u || op == 0x45u || op == 0x47u || op == 0x48u);
            const float uv_sc = (op == 0x42u || op == 0x45u || op == 0x48u) ? (1.0f / 1023.0f) : (1.0f / 255.0f);
            const uint16_t t_tid = has_uv ? cur_tid : 0xFFFFu;
            const uint8_t is_a = (sfl & 0x08u) ? 1u : 0u;
            const uint16_t mult = (sfl & 0x10u) ? 2u : 1u;
            if (sfl & 0x10u) m->has_dbl = 1u;
            uint32_t q = p + 6u;
            for (uint32_t si = 0u; si < nstrip; si++) {
                const int16_t sc = (int16_t)ne_rd16(g + q); q += 2u;
                const uint32_t ac = (uint32_t)(sc < 0 ? -sc : sc);
                const int rev = (sc < 0);
                uint16_t sv[64]; float su[64], svv[64];
                if (ac > 64u) { w73_tri_pool_used = tstart; return NULL; }
                for (uint32_t k = 0u; k < ac; k++) {
                    sv[k] = ne_rd16(g + q); q += 2u;
                    if (sv[k] >= nv) { w73_tri_pool_used = tstart; return NULL; }
                    if (has_uv) {
                        su[k]  = (float)(int16_t)ne_rd16(g + q) * uv_sc; q += 2u;
                        svv[k] = (float)(int16_t)ne_rd16(g + q) * uv_sc; q += 2u;
                    } else { su[k] = 0.0f; svv[k] = 0.0f; }
                }
                for (uint32_t t = 0u; t + 2u < ac; t++) {
                    if (m->n_tri >= 128u || w73_tri_pool_used >= W73_TRI_POOL_MAX) { w73_tri_pool_used = tstart; return NULL; }
                    const int flip = ((t & 1u) != 0u) ^ rev;
                    const uint32_t idx3[3] = { t, flip ? (t + 2u) : (t + 1u), flip ? (t + 1u) : (t + 2u) };
                    w73_tri29_t *tr = &w73_tri_pool[w73_tri_pool_used++];
                    m->n_tri++;
                    tr->tid = t_tid; tr->sfl = sfl; tr->mat_diff = mat_diff;
                    for (unsigned j = 0u; j < 3u; j++) {
                        tr->vi[j] = (uint8_t)sv[idx3[j]];
                        tr->u[j]  = su[idx3[j]];
                        tr->v[j]  = svv[idx3[j]];
                    }
                    uint8_t ui = 0u;
                    for (; ui < m->n_uniq; ui++)
                        if (m->uniq_tid[ui] == t_tid && m->uniq_alpha[ui] == is_a) { m->uniq_cnt[ui] += mult; break; }
                    if (ui == m->n_uniq) {
                        if (m->n_uniq >= 8u) { w73_tri_pool_used = tstart; return NULL; }
                        m->uniq_tid[m->n_uniq] = t_tid; m->uniq_alpha[m->n_uniq] = is_a; m->uniq_cnt[m->n_uniq] = mult;
                        m->n_uniq++;
                    }
                }
            }
            p += 4u + sz * 2u; continue;
        }
        w73_tri_pool_used = tstart;
        return NULL;
    }
    if (m->n_tri > 0u) {
        m->nv = (uint16_t)nv;
        w73_vtx_pool_used = vstart + nv;
        m->ok = 1;
    }
    return m->ok > 0 ? m : NULL;
}

static inline uint32_t w73_light_pack(float ndl, float dr, float dg, float db, float ar, float ag, float ab) {
    if (ndl < 0.0f) ndl = 0.0f;
    float r = ar + dr * ndl, gv = ag + dg * ndl, b = ab + db * ndl;
    if (r > 1.0f) r = 1.0f; if (gv > 1.0f) gv = 1.0f; if (b > 1.0f) b = 1.0f;
    return 0xFF000000u | ((uint32_t)(r * 255.0f) << 16) | ((uint32_t)(gv * 255.0f) << 8) | (uint32_t)(b * 255.0f);
}

static int w73_append_mdl29(void *state, uint8_t *g, uint32_t esp, const float M[12], uint32_t mdl, uint32_t tlist, uint32_t tint, int mode_ovr) {
    extern int sa2v_d3d9_lbk_dryrun __attribute__((weak));
    extern int sa2v_ow_capturing(void) __attribute__((weak));
    if (&sa2v_d3d9_lbk_dryrun && sa2v_d3d9_lbk_dryrun) return 0;
    if (&sa2v_ow_capturing && sa2v_ow_capturing()) return 0;
    if (tlist < 0x10000u) return 0;
    const w73_mesh29_t *m = w73_cnk29_get(g, mdl);
    if (!m) return 0;
    /* Pre-check slab & bucket space O(n_uniq <= 8) and auto-flush only if slab pool truly full */
    int need_flush = 0;
    uint32_t extra_bkts = 0u, extra_slabs = 0u;
    for (uint8_t ui = 0u; ui < m->n_uniq; ui++) {
        const uint16_t tid = m->uniq_tid[ui];
        const uint8_t md = (mode_ovr >= 0) ? (uint8_t)mode_ovr : m->uniq_alpha[ui];
        const uint32_t add = m->uniq_cnt[ui];
        int found = 0;
        for (uint32_t bi = 0u; bi < w71_nbkt; bi++) {
            if (w71_bkts[bi].tlist == tlist && w71_bkts[bi].tid == tid && w71_bkts[bi].mode == md) {
                found = 1;
                if (w71_bkts[bi].n_tri + add > W71_FLAT_TRIS) need_flush = 1;
                const uint32_t rem = W71_SLAB_TRIS - w71_bkts[bi].tail_used;
                if (add > rem) extra_slabs += (add - rem + W71_SLAB_TRIS - 1u) / W71_SLAB_TRIS;
                break;
            }
        }
        if (!found) { extra_bkts++; extra_slabs += (add + W71_SLAB_TRIS - 1u) / W71_SLAB_TRIS; }
    }
    if (need_flush || w71_nbkt + extra_bkts > W71_MAX_BKT || w71_nslabs + extra_slabs > W71_MAX_SLABS) {
        sa2v_w75_st[1]++;
        sa2v_w71_flush(state, g, esp);
    }
    /* Read active GX view-space light 0 + ambient once per model, transform L into local space: dot(M*n, L) == dot(n, M^T*L)! */
    float lx = 0.0f, ly = 1.0f, lz = 0.0f, dr = 0.7f, dg = 0.7f, db = 0.7f, ar = 0.35f, ag = 0.35f, ab = 0.35f;
    const uint32_t pL0 = ne_rd32(g + 0x025F0120u);
    if (pL0 >= 0x10000u) {
        lx = ne_rdf(g + pL0 + 0u); ly = ne_rdf(g + pL0 + 4u); lz = ne_rdf(g + pL0 + 8u);
        const float ll2 = lx*lx + ly*ly + lz*lz;
        if (ll2 > 1e-8f && (ll2 < 0.99f || ll2 > 1.01f)) { const float il = 1.0f / __builtin_sqrtf(ll2); lx *= il; ly *= il; lz *= il; }
        dr = ne_rdf(g + pL0 + 0x18u); dg = ne_rdf(g + pL0 + 0x1Cu); db = ne_rdf(g + pL0 + 0x20u);
    }
    const uint32_t rs = ne_rd32(g + 0x01A557BCu);
    if (rs >= 0x10000u) {
        ar = ne_rdf(g + rs + 0x2E8u); ag = ne_rdf(g + rs + 0x2ECu); ab = ne_rdf(g + rs + 0x2F0u);
    }
    const float m0 = M[0], m1 = M[1], m2 = M[2],  m3 = M[3];
    const float m4 = M[4], m5 = M[5], m6 = M[6],  m7 = M[7];
    const float m8 = M[8], m9 = M[9], m10 = M[10], m11 = M[11];
    const float sc2 = m0*m0 + m4*m4 + m8*m8;
    const float inv_n = (sc2 > 0.99f && sc2 < 1.01f) ? 1.0f : ((sc2 > 1e-8f) ? (1.0f / __builtin_sqrtf(sc2)) : 1.0f);
    const float llx = (m0*lx + m4*ly + m8*lz)  * inv_n;
    const float lly = (m1*lx + m5*ly + m9*lz)  * inv_n;
    const float llz = (m2*lx + m6*ly + m10*lz) * inv_n;

    const uint32_t nv = m->nv;
    const w73_vtx29_t *vp = &w73_vtx_pool[m->vtx_off];
    float tx[256], ty[256], tz[256];
    uint32_t lc_f[256], lc_b[256];
    if (m->has_dbl) {
        for (uint32_t vi = 0u; vi < nv; vi++) {
            const float px = vp[vi].x, py = vp[vi].y, pz = vp[vi].z;
            tx[vi] = m0*px + m1*py + m2*pz  + m3;
            ty[vi] = m4*px + m5*py + m6*pz  + m7;
            tz[vi] = m8*px + m9*py + m10*pz + m11;
            const float ndl = vp[vi].nx * llx + vp[vi].ny * lly + vp[vi].nz * llz;
            lc_f[vi] = w73_light_pack( ndl, dr, dg, db, ar, ag, ab);
            lc_b[vi] = w73_light_pack(-ndl, dr, dg, db, ar, ag, ab);
        }
    } else {
        for (uint32_t vi = 0u; vi < nv; vi++) {
            const float px = vp[vi].x, py = vp[vi].y, pz = vp[vi].z;
            tx[vi] = m0*px + m1*py + m2*pz  + m3;
            ty[vi] = m4*px + m5*py + m6*pz  + m7;
            tz[vi] = m8*px + m9*py + m10*pz + m11;
            const float ndl = vp[vi].nx * llx + vp[vi].ny * lly + vp[vi].nz * llz;
            lc_f[vi] = w73_light_pack(ndl, dr, dg, db, ar, ag, ab);
        }
    }

    w71_bkt_t *last_bk = NULL;
    uint32_t last_key = 0xFFFFFFFFu;
    uint32_t last_mat = 0xDEADBEEFu, mat_tint = 0xFFFFFFFFu;
    const w73_tri29_t *tris = &w73_tri_pool[m->tri_off];
    for (uint32_t ti = 0u; ti < m->n_tri; ti++) {
        const w73_tri29_t *tr = &tris[ti];
        const uint8_t md = (mode_ovr >= 0) ? (uint8_t)mode_ovr : ((tr->sfl & 0x08u) ? 1u : 0u);
        const uint32_t key = ((uint32_t)md << 16) | (uint32_t)tr->tid;
        w71_bkt_t *bk = (last_bk && key == last_key) ? last_bk : (last_key = key, last_bk = w71_bkt_get(tlist, tr->tid, md));
        if (tr->mat_diff != last_mat) { last_mat = tr->mat_diff; mat_tint = w71_mul_argb(last_mat, tint); }
        const int unlit = (tr->sfl & 0x01u) != 0;
        const int dbl   = (tr->sfl & 0x10u) != 0;
        w71_v24 *dst = w71_bkt_push_tri(bk);
        const uint8_t i0 = tr->vi[0], i1 = tr->vi[1], i2 = tr->vi[2];
        dst[0].x = tx[i0]; dst[0].y = ty[i0]; dst[0].z = tz[i0]; dst[0].u = tr->u[0]; dst[0].v = tr->v[0];
        dst[1].x = tx[i1]; dst[1].y = ty[i1]; dst[1].z = tz[i1]; dst[1].u = tr->u[1]; dst[1].v = tr->v[1];
        dst[2].x = tx[i2]; dst[2].y = ty[i2]; dst[2].z = tz[i2]; dst[2].u = tr->u[2]; dst[2].v = tr->v[2];
        if (unlit) {
            dst[0].col = mat_tint; dst[1].col = mat_tint; dst[2].col = mat_tint;
        } else {
            dst[0].col = w71_mul_argb(lc_f[i0], mat_tint);
            dst[1].col = w71_mul_argb(lc_f[i1], mat_tint);
            dst[2].col = w71_mul_argb(lc_f[i2], mat_tint);
        }
        if (dbl) {
            w71_v24 *bd = w71_bkt_push_tri(bk);
            bd[0] = dst[0]; bd[1] = dst[2]; bd[2] = dst[1];
            if (!unlit) {
                bd[0].col = w71_mul_argb(lc_b[i0], mat_tint);
                bd[1].col = w71_mul_argb(lc_b[i2], mat_tint);
                bd[2].col = w71_mul_argb(lc_b[i1], mat_tint);
            }
        }
    }
    return 1;
}

int sa2v_w73_append_lit_mdl(void *state, uint8_t *g, uint32_t esp, const float M[12], uint32_t mdl, uint32_t tlist) {
    return w73_append_mdl29(state, g, esp, M, mdl, tlist, 0xFFFFFFFFu, -1);
}

static inline float w73_pulse(uint32_t fc, uint32_t period, uint32_t ramp, uint32_t hold) {
    const uint32_t m = fc % period;
    float v = (m < ramp) ? (1.0f - (float)m / (float)ramp)
            : (m > hold) ? ((m - hold < ramp) ? (float)(m - hold) / (float)ramp : 1.0f)
            : 0.0f;
    if (v < 0.0f) v = 0.0f; else if (v > 1.0f) v = 1.0f;
    return v;
}
static inline uint32_t w73_lerp_argb(uint32_t c0, uint32_t c1, float t) {
    uint32_t out = 0u;
    for (unsigned s = 0u; s < 32u; s += 8u) {
        const int a = (int)((c0 >> s) & 0xFFu), b = (int)((c1 >> s) & 0xFFu);
        int v = a + (int)((float)(b - a) * t);
        if (v < 0) v = 0; else if (v > 255) v = 255;
        out |= ((uint32_t)v << s);
    }
    return out;
}
static inline void w73_scale_mtx(float m[12], float sc) {
    m[0] *= sc; m[1] *= sc; m[2]  *= sc;
    m[4] *= sc; m[5] *= sc; m[6]  *= sc;
    m[8] *= sc; m[9] *= sc; m[10] *= sc;
}
static inline void w73_trans_mtx(float m[12], float dx, float dy, float dz) {
    m[3]  += m[0]*dx + m[1]*dy + m[2]*dz;
    m[7]  += m[4]*dx + m[5]*dy + m[6]*dz;
    m[11] += m[8]*dx + m[9]*dy + m[10]*dz;
}
static void w73_append_quad(void *state, uint8_t *g, uint32_t esp, float vx, float vy, float vz, float r, uint32_t tlist, uint16_t tid, uint32_t col, uint8_t mode) {
    w71_bkt_t *bk = NULL;
    for (uint32_t bi = 0u; bi < w71_nbkt; bi++) {
        if (w71_bkts[bi].tlist == tlist && w71_bkts[bi].tid == tid && w71_bkts[bi].mode == mode) { bk = &w71_bkts[bi]; break; }
    }
    if ((bk && bk->n_tri + 2u > W71_FLAT_TRIS) || (!bk && w71_nbkt >= W71_MAX_BKT) || w71_nslabs + 2u > W71_MAX_SLABS) {
        sa2v_w71_flush(state, g, esp);
        bk = NULL;
    }
    if (!bk) bk = w71_bkt_get(tlist, tid, mode);
    const w71_v24 c0 = { vx - r, vy + r, vz, col, 0.0f, 0.0f };
    const w71_v24 c1 = { vx + r, vy + r, vz, col, 1.0f, 0.0f };
    const w71_v24 c2 = { vx - r, vy - r, vz, col, 0.0f, 1.0f };
    const w71_v24 c3 = { vx + r, vy - r, vz, col, 1.0f, 1.0f };
    w71_v24 *v0 = w71_bkt_push_tri(bk); v0[0] = c0; v0[1] = c2; v0[2] = c1;
    w71_v24 *v1 = w71_bkt_push_tri(bk); v1[0] = c1; v1[1] = c2; v1[2] = c3;
}
#endif

/* ---- Wave 71C/D: MH Jump Panel (0x6D7490) + MH/CC frustum pre-culls (bit 31) ---- */
static void nat_6d7490(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint16_t cw = ne_rd16(s + NE_CW);
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect((cw & 0xF00u) != 0 || !d1 || !M0 || c->dry, 0)) {
        ne_call_cdecl(c, 0x006D7490u, 1, &task);
        return;
    }
    float m[12]; memcpy(m, g + M0, 48u);
    const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
    const float vx = m[0]*px + m[1]*py + m[2]*pz  + m[3];
    const float vy = m[4]*px + m[5]*py + m[6]*pz  + m[7];
    const float vz = m[8]*px + m[9]*py + m[10]*pz + m[11];
    const float m_n2 = m[0]*m[0] + m[1]*m[1] + m[2]*m[2];
    const float rad = (m_n2 > 0.99f && m_n2 < 1.01f) ? 40.0f : (40.0f * __builtin_sqrtf(m_n2) + 4.0f);
    if (w64_frustum_culled(g, vx, vy, vz, rad)) return;
    const uint32_t lim = ne_rd32(g + 0x02670588u);
    uint32_t M1 = M0;
    if (M1 + 0x30u <= lim) M1 += 0x30u;
    m[3] = vx; m[7] = vy; m[11] = vz;
    const uint32_t rz = ne_rd32(g + d1 + 0x10u), ry = ne_rd32(g + d1 + 0x0Cu), rx = ne_rd32(g + d1 + 0x08u);
    if (rz) w64_rotz(g, m, rz);
    if (ry) w64_roty(g, m, ry);
    if (rx) w64_rotx(g, m, rx);
    memcpy(g + M1, m, 48u);
    ne_wr32(g + 0x01A557FCu, M1);
    const uint32_t sp0 = c->sp;
    const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
    ne_wr32(g + ne_rd32(g + 0x02670544u) + 0x20u, 0x00B357A0u);
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp0 - 4u); ne_wr32(s + NE_EAX, 0x00B35DC4u);
#if defined(__arm__)
    sub_42e6c0(s, 0x0042E6C0u, g);
#else
    __remill_function_call(s, 0x0042E6C0u, g);
#endif
    ne_wr32(g + ne_rd32(g + 0x02670544u) + 0x20u, 0x00B35780u);
    static uint32_t jp_last_fc = 0xFFFFFFFFu;
    const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
    if (fc != jp_last_fc) {
        jp_last_fc = fc;
        ne_wr32(g + sp0 - 4u, fc); ne_wr32(g + sp0 - 8u, 0x00B3589Cu); ne_wr32(g + sp0 - 12u, 0xFFFFFFF0u);
        ne_wr32(s + NE_ESI, 0x00B352FCu); ne_wr32(s + NE_ESP, sp0 - 12u);
#if defined(__arm__)
        sub_795790(s, 0x00795790u, g);
#else
        __remill_function_call(s, 0x00795790u, g);
#endif
    }
    ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp0 - 4u); ne_wr32(s + NE_EAX, 0x00B3589Cu);
#if defined(__arm__)
    sub_42e6c0(s, 0x0042E6C0u, g);
#else
    __remill_function_call(s, 0x0042E6C0u, g);
#endif
    ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
    ne_wr32(s + NE_ESP, sp0);
    const uint32_t Mpop = ne_rd32(g + 0x01A557FCu) - 0x30u;
    if (Mpop >= ne_rd32(g + 0x0267053Cu)) ne_wr32(g + 0x01A557FCu, Mpop);
}
static void nat_6f8b70(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry && w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu), 85.0f), 0)) return;
    ne_call_cdecl(c, 0x006F8B70u, 1, &task);
}
static void nat_6f96d0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry && w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu), 85.0f), 0)) return;
    ne_call_cdecl(c, 0x006F96D0u, 1, &task);
}
static void nat_509db0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry && w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu), 70.0f), 0)) return;
    ne_call_cdecl(c, 0x00509DB0u, 1, &task);
}
/* Wave 79: Pure-native CC Switch 1 (0x4D23D0) — 400u dist cull + frustum cull + all 5 vt=0x23 models batched into W71 (zero fog toggles!) */
static void nat_4d23d0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry, 1)) {
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
        const uint32_t p0 = ne_rd32(g + 0x01DEA6C0u);
        if (p0 >= 0x10000u) {
            const float dx = ne_rdf(g + p0 + 0x14u) - px;
            const float dy = ne_rdf(g + p0 + 0x18u) - py;
            const float dz = ne_rdf(g + p0 + 0x1Cu) - pz;
            if (dx * dx + dy * dy + dz * dz > 160000.0f) return;
        }
        if (w70_sphere_culled(g, px, py, pz, 50.0f)) return;
#if defined(__arm__)
        const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
        const uint32_t p40 = ne_rd32(g + task + 0x40u);
        extern int sa2v_ow_capturing(void) __attribute__((weak));
        if (M0 >= 0x10000u && p40 >= 0x10000u && ne_rd32(g + 0x01A55798u) == 0u &&
            (!&sa2v_ow_capturing || !sa2v_ow_capturing())) {
            /* Normalize 0x0163EDF4's 162 ROM vertex colors to white once per level before W71 caches it, then tint dynamically! */
            static uint16_t sw1_norm_lv = 0xFFFFu;
            const uint16_t lv = ne_rd16(g + 0x01934B70u);
            if (lv != sw1_norm_lv) {
                sw1_norm_lv = lv;
                for (uint32_t vi = 0u; vi < 162u; vi++) ne_wr32(g + 0x0163E3DCu + 16u * vi, 0xFFFFFFFFu);
            }
            if (w71_cnk23_get(g, 0x0163DB8Cu) && w71_cnk23_get(g, 0x0163EDF4u) &&
                w71_cnk23_get(g, 0x0163EF3Cu) && w71_cnk23_get(g, 0x0163EE94u) && w71_cnk23_get(g, 0x0163EFE4u)) {
                void *s = c->s; const uint32_t sp = c->sp;
                const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
                float bm[12]; memcpy(bm, g + M0, 48u);
                w64_translate(bm, px, py, pz);
                const uint32_t rz = ne_rd32(g + d1 + 0x10u), rx = ne_rd32(g + d1 + 0x08u), ry = ne_rd32(g + d1 + 0x0Cu);
                if (rz) w64_rotz(g, bm, rz);
                if (rx) w64_rotx(g, bm, rx);
                if (ry) w64_roty(g, bm, ry);
                if (!w71_append_mdl(s, g, sp, bm, 0x0163DB8Cu, 0x0163D354u, -1, 0xFFFFFFFFu, 0u, 0)) goto fb_4d23d0;
                float sn_bob, cs_bob; w64_sincos(g, fc << 9, &sn_bob, &cs_bob);
                const float bob = (sn_bob + 1.0f) * 1.5f + ne_rdf(g + p40 + 0x10u);
                float cm[12]; memcpy(cm, bm, 48u);
                w64_translate(cm, 0.0f, bob, 0.0f);
                const uint32_t crz = ne_rd32(g + p40 + 0x08u), crx = ne_rd32(g + p40 + 0x00u), cry = fc << 8;
                if (crz) w64_rotz(g, cm, crz);
                if (crx) w64_rotx(g, cm, crx);
                if (cry) w64_roty(g, cm, cry);
                w64_translate(cm, 0.0f, 1.659999966621399f, 0.0f);
                const float glow_t = (float)g[0x0093AFEAu] * (1.0f / 255.0f);
                const uint32_t col = w73_lerp_argb(0xFFEEEEDDu, 0xFF30304Fu, glow_t);
                float m1[12]; memcpy(m1, cm, 48u);
                w64_translate(m1, 0.00813500024f, 8.340025902f, 0.0f);
                if (!w71_append_mdl(s, g, sp, m1, 0x0163EDF4u, 0x0163D34Cu, -1, col, 0u, 0)) goto fb_4d23d0;
                float m2[12]; memcpy(m2, cm, 48u);
                w64_translate(m2, 0.0f, 9.689997673f, 0.0f);
                if (!w71_append_mdl(s, g, sp, m2, 0x0163EF3Cu, 0x0163D34Cu, -1, 0xFFFFFFFFu, 1u, 0)) goto fb_4d23d0;
                float m3[12]; memcpy(m3, cm, 48u);
                const uint32_t ry3 = (uint32_t)((int32_t)fc * -240);
                if (ry3) w64_roty(g, m3, ry3);
                w64_translate(m3, 0.0f, 9.680002213f, 0.0f);
                if (!w71_append_mdl(s, g, sp, m3, 0x0163EE94u, 0x0163D34Cu, -1, 0xFFFFFFFFu, 2u, 0)) goto fb_4d23d0;
                float m4[12]; memcpy(m4, cm, 48u);
                w64_translate(m4, 0.0f, 0.00999999978f, 0.0f);
                const uint32_t ry4 = (uint32_t)(-(int32_t)fc * 2);
                if (ry4) w64_roty(g, m4, ry4);
                w64_translate(m4, 0.0f, 9.680002213f, 0.0f);
                if (!w71_append_mdl(s, g, sp, m4, 0x0163EFE4u, 0x0163D34Cu, -1, 0xFFFFFFFFu, 2u, 0)) goto fb_4d23d0;
                return;
            }
        }
fb_4d23d0:
#endif
    }
    ne_call_cdecl(c, 0x004D23D0u, 1, &task);
}
/* Wave 79: Pure-native CC Laser End-Caps (0x4D3690) — exact twin of nat_4d38f0, frustum cull + both vt=0x23 caps batched into W71! */
static void nat_4d3690(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry, 1)) {
        extern int sa2v_ow_capturing(void) __attribute__((weak));
        const int ow_cap = (&sa2v_ow_capturing && sa2v_ow_capturing());
        const float L = ne_rdf(g + d1 + 0x20u);
        const float spacing = ne_rdf(g + d1 + 0x24u) + 10.0f;
        int32_t count = (int32_t)ne_rdf(g + d1 + 0x28u);
        if (count < 1) count = 1;
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
        const float cull_r = __builtin_fabsf(L) + 0.5f * (float)(count - 1) * __builtin_fabsf(spacing) + 10.0f;
        if (!ow_cap && cull_r < 2500.0f && w70_sphere_culled(g, px, py, pz, cull_r)) return;
#if defined(__arm__)
        const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
        const uint32_t mdl_R = ne_rd32(g + 0x0163CDF8u), mdl_L = ne_rd32(g + 0x0163D158u);
        if (!ow_cap && M0 >= 0x10000u && mdl_R >= 0x10000u && mdl_L >= 0x10000u && count <= 32 &&
            ne_rd32(g + 0x01A55798u) == 0u && w71_cnk23_get(g, mdl_R) && w71_cnk23_get(g, mdl_L)) {
            float bm[12]; memcpy(bm, g + M0, 48u);
            w64_translate(bm, px, py, pz);
            const uint32_t ry = ne_rd32(g + d1 + 0x0Cu), rz = ne_rd32(g + d1 + 0x10u);
            if (ry) w64_roty(g, bm, ry);
            if (rz) w64_rotz(g, bm, rz);
            w64_translate(bm, 0.0f, -0.5f * (float)(count - 1) * spacing, 0.0f);
            for (int32_t i = 0; i < count; i++) {
                float m[12]; memcpy(m, bm, 48u);
                w64_translate(m, L, 0.0f, 0.0f);
                if (!w71_append_mdl(c->s, g, c->sp, m, mdl_R, 0x0163CABCu, -1, 0xFFFFFFFFu, 0u, 0)) goto fb_4d3690;
                w64_translate(m, -2.0f * L, 0.0f, 0.0f);
                if (!w71_append_mdl(c->s, g, c->sp, m, mdl_L, 0x0163CABCu, -1, 0xFFFFFFFFu, 0u, 0)) goto fb_4d3690;
                w64_translate(bm, 0.0f, spacing, 0.0f);
            }
            return;
        }
fb_4d3690:
#endif
    }
    ne_call_cdecl(c, 0x004D3690u, 1, &task);
}
/* Wave 79: Pure-native Explosion Spark Main (0x50FD10) & Vita Point-List Display No-op (0x50FDC0) — eliminates 160 remill calls/f per Kiki bomb! */
static void nat_50fd10(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    if (g[0x0174AFF7u] != 0u) return;
    const uint32_t p = ne_rd32(g + task + 0x40u);
    if (__builtin_expect(p < 0x10000u, 0)) { ne_call_cdecl(c, 0x0050FD10u, 1, &task); return; }
    const int16_t life = (int16_t)ne_rd16(g + p + 2u);
    ne_wr16(g + p + 2u, (uint16_t)(life - 1));
    if (life <= 0) { ne_wr32(g + task + 0x10u, 0x0046F720u); return; }
    const float vx = ne_rdf(g + p + 0x14u), vy = ne_rdf(g + p + 0x18u), vz = ne_rdf(g + p + 0x1Cu);
    ne_wrf(g + p + 0x08u, ne_rdf(g + p + 0x08u) + vx);
    ne_wrf(g + p + 0x0Cu, ne_rdf(g + p + 0x0Cu) + vy);
    ne_wrf(g + p + 0x10u, ne_rdf(g + p + 0x10u) + vz);
    ne_wrf(g + p + 0x14u, vx + ne_rdf(g + 0x01DE94A0u) * 0.02f);
    ne_wrf(g + p + 0x18u, vy + ne_rdf(g + 0x01DE94A4u) * 0.02f);
    ne_wrf(g + p + 0x1Cu, vz + ne_rdf(g + 0x01DE94A8u) * 0.02f);
}
static void nat_50fdc0(ne_ctx *c, uint32_t task) {
#if defined(__arm__)
    /* Vita GXM skips D3DPT_POINTLIST (draw_points=0); 0x50FDC0 pushes type-5 points into 0x44B770 -> 0x7801A0 (0 pixels drawn). */
    return;
#else
    ne_call_cdecl(c, 0x0050FDC0u, 1, &task);
#endif
}
static void nat_4d27a0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry, 1)) {
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
        const uint32_t p0 = ne_rd32(g + 0x01DEA6C0u);
        if (p0 >= 0x10000u) {
            const float dx = ne_rdf(g + p0 + 0x14u) - px;
            const float dy = ne_rdf(g + p0 + 0x18u) - py;
            const float dz = ne_rdf(g + p0 + 0x1Cu) - pz;
            if (dx * dx + dy * dy + dz * dz > 160000.0f) return;
        }
        if (w70_sphere_culled(g, px, py, pz, 50.0f)) return;
    }
    ne_call_cdecl(c, 0x004D27A0u, 1, &task);
}
/* Wave 78: 0x4CE070 frustum cull only (186-tri mesh draws faster on GPU via ANIMRP than CPU W71!) */
static void nat_4ce070(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u), d2 = ne_rd32(g + task + 0x38u);
    if (__builtin_expect(d1 && d2 && !c->dry, 1)) {
        extern int sa2v_ow_capturing(void) __attribute__((weak));
        if ((!&sa2v_ow_capturing || !sa2v_ow_capturing()) &&
            w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u) + ne_rdf(g + d2 + 0x54u), ne_rdf(g + d1 + 0x1Cu), 110.0f))
            return;
    }
    ne_call_cdecl(c, 0x004CE070u, 1, &task);
}
/* Wave 77: Pure-native 0x516210 (CC Eggman stage display Sec A/B/C/D/E/F/H -> eliminates 160 KB translated monster + 164x round24_wide!) */
static void nat_516210(ne_ctx *c, uint32_t task) {
#if defined(__arm__)
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint32_t vis = ne_rd32(g + 0x0174B060u);
    const uint32_t M0  = ne_rd32(g + 0x01A557FCu);
    const uint32_t ctx = ne_rd32(g + 0x02670544u);
    extern int sa2v_ow_capturing(void) __attribute__((weak));
    const int need_sec_g = ((vis & 0x000C0702u) != 0u && ne_rd32(g + task + 0x4Cu) != 0u && ne_rd32(g + 0x01DEA6C0u) != 0u);
    if (__builtin_expect(!c->dry && !need_sec_g && M0 >= 0x10000u && ctx >= 0x10000u &&
                         ne_rd32(g + 0x01A55798u) == 0u && (!&sa2v_ow_capturing || !sa2v_ow_capturing()), 1)) {
        const uint32_t sp0 = c->sp;
        const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
        const uint32_t half = fc >> 1;
        const int32_t tid_a = (int32_t)((half & 7u) >= 5u ? (8u - (half & 7u)) : (half & 7u));
        const int32_t tid_b = (int32_t)(half % 13u);
        float base_m[12]; memcpy(base_m, g + M0, 48u);
        const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
        int ok = 1;

        /* Sec A: 61 UV-scrolled pipes (0x515290, tlist=0x01445970) */
        static const struct { uint32_t vis, obj, uv; } sec_a[61] = {
            {0x000008u, 0x01446164u, 0x01443FACu}, {0x00001Cu, 0x0144634Cu, 0x01446014u}, {0x000008u, 0x01446534u, 0x014461FCu},
            {0x00001Eu, 0x0144671Cu, 0x014463E4u}, {0x000018u, 0x01446904u, 0x014465CCu}, {0x000030u, 0x01446AECu, 0x014467B4u},
            {0x000060u, 0x01446CD4u, 0x0144699Cu}, {0x0000C0u, 0x01446EBCu, 0x01446B84u}, {0x0001C0u, 0x014470A4u, 0x01446D6Cu},
            {0x0000C0u, 0x0144728Cu, 0x01446F54u}, {0x0000C0u, 0x01447474u, 0x0144713Cu}, {0x0001C0u, 0x0144765Cu, 0x01447324u},
            {0x00001Eu, 0x0144788Cu, 0x0144750Cu}, {0x000070u, 0x01447B04u, 0x014478C4u}, {0x000070u, 0x01447D34u, 0x0144795Cu},
            {0x0003C0u, 0x01447FACu, 0x01447D6Cu}, {0x000006u, 0x014480D4u, 0x01447E04u}, {0x000006u, 0x01448224u, 0x0144812Cu},
            {0x00000Eu, 0x01448374u, 0x0144827Cu}, {0x00000Eu, 0x014484C4u, 0x014483CCu}, {0x00000Eu, 0x01448614u, 0x0144851Cu},
            {0x00000Eu, 0x01448764u, 0x0144866Cu}, {0x000380u, 0x014488B4u, 0x014487BCu}, {0x000380u, 0x01448A04u, 0x0144890Cu},
            {0x000F00u, 0x01448B54u, 0x01448A5Cu}, {0x000F00u, 0x01448CA4u, 0x01448BACu}, {0x010000u, 0x01448DF4u, 0x01448CFCu},
            {0x010000u, 0x01448F44u, 0x01448E4Cu}, {0x0E0000u, 0x01449094u, 0x01448F9Cu}, {0x0E0000u, 0x014491E4u, 0x014490ECu},
            {0x010000u, 0x01449594u, 0x0144921Cu}, {0x00000Eu, 0x01449724u, 0x014495CCu}, {0x00000Eu, 0x014498B4u, 0x0144975Cu},
            {0x000070u, 0x01449A44u, 0x014498ECu}, {0x000070u, 0x01449BD4u, 0x01449A7Cu}, {0x01C000u, 0x01449D64u, 0x01449C0Cu},
            {0x01C000u, 0x01449EF4u, 0x01449D9Cu}, {0x00000Cu, 0x0144A314u, 0x01449F2Cu}, {0x000070u, 0x0144A734u, 0x0144A34Cu},
            {0x008000u, 0x0144AB54u, 0x0144A76Cu}, {0x000006u, 0x0144AD3Cu, 0x0144AB8Cu}, {0x00000Eu, 0x0144AF24u, 0x0144AD74u},
            {0x000070u, 0x0144B10Cu, 0x0144AF5Cu}, {0x000070u, 0x0144B2F4u, 0x0144B144u}, {0x000380u, 0x0144B4DCu, 0x0144B32Cu},
            {0x000E00u, 0x0144B6C4u, 0x0144B514u}, {0x007000u, 0x0144B8ACu, 0x0144B6FCu}, {0x01C000u, 0x0144BA94u, 0x0144B8E4u},
            {0x01C000u, 0x0144BC7Cu, 0x0144BACCu}, {0x018000u, 0x0144BE64u, 0x0144BCB4u}, {0x010000u, 0x0144C04Cu, 0x0144BE9Cu},
            {0x0C0000u, 0x0144C234u, 0x0144C084u}, {0x060000u, 0x0144C41Cu, 0x0144C26Cu}, {0x080000u, 0x0144C8F4u, 0x0144C454u},
            {0x0C0000u, 0x0144CCFCu, 0x0144C92Cu}, {0x078000u, 0x0144D304u, 0x0144CD34u}, {0x001E00u, 0x0144D544u, 0x0144CE84u},
            {0x001C00u, 0x0144D79Cu, 0x0144D3A4u}, {0x003C00u, 0x0144D9F4u, 0x0144D5D4u}, {0x003800u, 0x0144DC4Cu, 0x0144D82Cu},
            {0x001C00u, 0x0144DDDCu, 0x0144DA84u},
        };
        for (unsigned i = 0u; i < 61u && ok; i++) {
            if (!(vis & sec_a[i].vis)) continue;
            const uint32_t obj = sec_a[i].obj;
            const uint32_t mdl = ne_rd32(g + obj + 4u);
            if (w70_obj_culled(g, obj, mdl, 25.0f)) continue;
            w71_mesh_t *wm = w71_cnk23_get(g, mdl);
            if (!wm) { ok = 0; break; }
            if (sec_a[i].uv >= 0x10000u && wm->uv_last_fc != fc) {
                wm->uv_last_fc = fc;
                ne_wr32(g + sp0 - 4u, fc * 2u); ne_wr32(g + sp0 - 8u, mdl); ne_wr32(g + sp0 - 12u, 0xFFFFFFF0u);
                ne_wr32(s + NE_ESI, sec_a[i].uv); ne_wr32(s + NE_ESP, sp0 - 12u);
                sub_795790(s, 0x00795790u, g);
                ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
                ne_wr32(s + NE_ESP, sp0);
            }
            float m[12]; memcpy(m, base_m, 48u);
            w72_apply_obj_xform(g, m, obj);
            if (!w71_append_mdl(s, g, sp0, m, mdl, 0x01445970u, tid_a, 0xFFFFFFFFu, 0u, 1)) { ok = 0; break; }
        }

        /* Sec B: 4 additive glass panels (0x515370, tlist=0x0164A3F4) */
        static const struct { uint32_t vis, obj; } sec_b[4] = {
            {0x003E00u, 0x014570CCu}, {0x003800u, 0x0145719Cu},
            {0x060000u, 0x0145742Cu}, {0x0C0000u, 0x014574D4u},
        };
        for (unsigned i = 0u; i < 4u && ok; i++) {
            if (!(vis & sec_b[i].vis)) continue;
            const uint32_t obj = sec_b[i].obj, mdl = ne_rd32(g + obj + 4u);
            if (w70_obj_culled(g, obj, mdl, 25.0f)) continue;
            float m[12]; memcpy(m, base_m, 48u);
            w72_apply_obj_xform(g, m, obj);
            if (!w71_append_mdl(s, g, sp0, m, mdl, 0x0164A3F4u, tid_b, 0x80FFFFFFu, 2u, 0)) { ok = 0; break; }
        }

        /* Sec C: 11 rotating gears (tlist=0x0144DE38, opaque mode=0) */
        if (ok && (vis & 0x078000u)) {
            static const struct { uint32_t vis, obj; int32_t spd; } sec_c[11] = {
                {0x070000u, 0x01456FECu,  +64}, {0x078000u, 0x014563CCu, +128},
                {0x070000u, 0x01455694u, -112}, {0x078000u, 0x01454934u, +128},
                {0x070000u, 0x01453AECu, -112}, {0x070000u, 0x01452D8Cu,  +96},
                {0x070000u, 0x01452054u,  -80}, {0x070000u, 0x01451304u,  +64},
                {0x070000u, 0x014505CCu, -112}, {0x070000u, 0x0144F86Cu,  +96},
                {0x070000u, 0x0144EB34u,  -80},
            };
            for (unsigned i = 0u; i < 11u; i++) {
                if (!(vis & sec_c[i].vis)) continue;
                const uint32_t obj = sec_c[i].obj, mdl = ne_rd32(g + obj + 4u);
                const float px = ne_rdf(g + obj + 8u), py = ne_rdf(g + obj + 12u), pz = ne_rdf(g + obj + 16u);
                const float r = ne_rdf(g + mdl + 0x14u) + 25.0f;
                if (w70_sphere_culled(g, px, py, pz, r)) continue;
                float m[12]; memcpy(m, base_m, 48u);
                w64_translate(m, px, py, pz);
                const uint32_t ang_y = ne_rd32(g + obj + 0x18u) + (uint32_t)((int32_t)fc * sec_c[i].spd);
                if (ang_y) w64_roty(g, m, ang_y);
                if (!w71_append_mdl(s, g, sp0, m, mdl, 0x0144DE38u, -1, 0xFFFFFFFFu, 0u, 0)) { ok = 0; break; }
            }
        }

        /* Sec D: 7x4 additive animated streams (obj=0x01457584, mdl=0x0145756C, mot=0x01457464, tlist=0x0145750C) */
        if (ok && (vis & 0x0E0F8Eu)) {
            static const struct { uint32_t vis; float tx, y0, tz; uint32_t ry; uint8_t fi; } sec_d[7] = {
                {0x000006u,    0.0f,   -31.0f,     0.0f, 0x00000000u, 0},
                {0x000006u,    0.0f,   -31.0f,  -200.0f, 0x00000000u, 1},
                {0x00000Eu,    0.0f,   -31.0f,  -400.0f, 0x00000000u, 2},
                {0x000380u, -500.0f,   -31.0f, -1100.0f, 0x00000000u, 0},
                {0x000E00u, -230.0f,   -31.0f, -1570.0f, 0xFFFFC000u, 0},
                {0x0E0000u,  570.0f,   120.0f, -2595.0f, 0x00000000u, 0},
                {0x0E0000u,  570.0f, -2710.0f, -2845.0f, 0x00000000u, 0},
            };
            const uint32_t nb_d_u = ne_rd32(g + 0x01457468u);
            if (nb_d_u > 0u) {
                ne_wrf(g + 0x0145756Cu + 0x14u, 300.0f);
                const double inv_spd = (double)(int32_t)nb_d_u / 0.375;
                const int32_t period = (int32_t)inv_spd;
                for (unsigned ei = 0u; ei < 7u && ok; ei++) {
                    if (!(vis & sec_d[ei].vis)) continue;
                    const float cx = sec_d[ei].tx + ((sec_d[ei].ry == 0xFFFFC000u) ? 200.0f : 0.0f);
                    const float cz = sec_d[ei].tz + ((sec_d[ei].ry == 0xFFFFC000u) ? 0.0f : -200.0f);
                    if (w70_sphere_culled(g, cx, sec_d[ei].y0 + 31.0f, cz, 360.0f)) continue;
                    for (int ii = 0; ii < 2 && ok; ii++) {
                        for (int jj = 0; jj < 2; jj++) {
                            const int kk = ii + 2 * jj;
                            const double ph = inv_spd * (double)kk * 0.25 + (double)fc +
                                              (sec_d[ei].fi == 1 ? 53.333333333333336 : (sec_d[ei].fi == 2 ? 106.66666666666667 : 0.0));
                            const float fr = (period > 0) ? (float)(((int32_t)ph % period) * 0.375) : 0.0f;
                            float m[12]; memcpy(m, base_m, 48u);
                            w64_translate(m, sec_d[ei].tx, sec_d[ei].y0 + 62.0f * (float)ii, sec_d[ei].tz);
                            if (sec_d[ei].ry) w64_roty(g, m, sec_d[ei].ry);
                            if (!w72_eval_motion_node(g, m, 0x01457584u, 0x01457464u, fr) ||
                                !w71_append_mdl(s, g, sp0, m, 0x0145756Cu, 0x0145750Cu, -1, 0x60606060u, 2u, 0)) {
                                ok = 0; break;
                            }
                        }
                    }
                }
            }
        }

        /* Sec E: 7 additive stream caps (obj=0x014577EC, mdl=0x014577D4, mot=0x014576EC, tlist=0x014576E4) */
        if (ok && (vis & 0x0E0F8Eu)) {
            static const struct { uint32_t vis; float tx, ty, tz; uint32_t ry; } sec_e[7] = {
                {0x000006u,    0.0f,     0.0f,  -100.2f, 0x00000000u},
                {0x000006u,    0.0f,     0.0f,  -300.2f, 0x00000000u},
                {0x00000Eu,    0.0f,     0.0f,  -500.2f, 0x00000000u},
                {0x000380u, -500.0f,     0.0f, -1200.2f, 0x00000000u},
                {0x000E00u, -129.8f,     0.0f, -1569.5f, 0xFFFFC000u},
                {0x0E0000u,  570.0f,   150.0f, -2695.2f, 0x00000000u},
                {0x0E0000u,  570.0f, -2680.0f, -2945.2f, 0x00000000u},
            };
            const uint32_t nb_e = ne_rd32(g + 0x014576F0u);
            const float fr_e = (nb_e > 0u) ? ((float)(fc % (nb_e * 2u)) * 0.5f) : 0.0f;
            for (unsigned ei = 0u; ei < 7u; ei++) {
                if (!(vis & sec_e[ei].vis)) continue;
                if (w70_sphere_culled(g, sec_e[ei].tx, sec_e[ei].ty - 27.83f, sec_e[ei].tz, 155.0f)) continue;
                float m[12]; memcpy(m, base_m, 48u);
                w64_translate(m, sec_e[ei].tx, sec_e[ei].ty, sec_e[ei].tz);
                if (sec_e[ei].ry) w64_roty(g, m, sec_e[ei].ry);
                w64_roty(g, m, 0x00004000u); /* 0x515520 applies obj->rot.y = 0x4000 before motion eval */
                if (!w72_eval_motion_node(g, m, 0x014577ECu, 0x014576ECu, fr_e) ||
                    !w71_append_mdl(s, g, sp0, m, 0x014577D4u, 0x014576E4u, -1, 0x60606060u, 2u, 0)) {
                    ok = 0; break;
                }
            }
        }

        /* Sec F: 2 vortex tunnels (0x515A10) */
        if (ok && (vis & 0x00F780u)) {
            static const struct { uint32_t vis; float tx, ty, tz; uint32_t ry; int32_t ang; } sec_f[2] = {
                {0x000780u, -230.0f, -30.0f, -1300.0f, 0xFFFFC000u,  180},
                {0x00F000u,  720.0f, 120.0f, -1839.5f, 0xFFFFC000u, -180},
            };
            for (unsigned fi = 0u; fi < 2u; fi++) {
                if (!(vis & sec_f[fi].vis)) continue;
                if (w70_sphere_culled(g, sec_f[fi].tx, sec_f[fi].ty, sec_f[fi].tz, 355.0f)) continue;
                float m[12]; memcpy(m, base_m, 48u);
                w64_translate(m, sec_f[fi].tx, sec_f[fi].ty, sec_f[fi].tz);
                w64_roty(g, m, sec_f[fi].ry);
                if (!w76_run_515a10(s, g, sp0, m, sec_f[fi].ang)) { ok = 0; break; }
            }
        }

        /* Sec H1: 3x 0x514E80 (wall light strips, tlist=0x0145848C, mdl=0x01458514) */
        if (ok && (vis & 0x01C07Eu)) {
            static const struct { uint32_t vis; float tx, ty, tz; } sec_h1[3] = {
                {0x00000Eu,   -0.004f,  46.0f,  -699.999f},
                {0x000070u, -500.004f, 654.0f,  -699.999f},
                {0x01C000u,  569.996f, 196.0f, -2109.999f},
            };
            const int32_t t_h1 = (int32_t)(fc % 120u);
            for (unsigned hi = 0u; hi < 3u && ok; hi++) {
                if (!(vis & sec_h1[hi].vis)) continue;
                if (w70_sphere_culled(g, sec_h1[hi].tx, sec_h1[hi].ty, sec_h1[hi].tz, 220.0f)) continue;
                float hm[12]; memcpy(hm, base_m, 48u);
                w64_translate(hm, sec_h1[hi].tx, sec_h1[hi].ty, sec_h1[hi].tz);
                for (int32_t i = 0; i < 6 && ok; i++) {
                    const int32_t off = t_h1 - 12 * i;
                    if (off < 0 || off >= 60) continue;
                    const int32_t a = (off < 15) ? (int32_t)((double)off * (255.0 / 14.0)) : (int32_t)((double)(59 - off) * (255.0 / 44.0));
                    const uint32_t ca = (uint32_t)(a < 0 ? 0 : (a > 255 ? 255 : a));
                    const uint32_t cg = (uint32_t)(int32_t)((double)ca * 0.30000001192092896);
                    const uint32_t col = (ca << 24) | (ca << 16) | ((cg & 0xFFu) << 8) | (cg & 0xFFu);
                    for (uint32_t k = 0u; k < 4u && ok; k++) {
                        const uint32_t tbl = ne_rd32(g + 0x0145D464u + k * 4u);
                        if (tbl < 0x10000u) continue;
                        const uint32_t o_pair[2] = { ne_rd32(g + tbl + (uint32_t)i * 4u), ne_rd32(g + tbl + (uint32_t)(5 - i) * 4u) };
                        for (int p = 0; p < 2; p++) {
                            if (o_pair[p] < 0x10000u) continue;
                            float m[12]; memcpy(m, hm, 48u);
                            w72_apply_obj_xform(g, m, o_pair[p]);
                            if (!w71_append_mdl(s, g, sp0, m, 0x01458514u, 0x0145848Cu, -1, col, 2u, 0)) { ok = 0; break; }
                        }
                    }
                }
            }
        }

        /* Sec H2: 6x 0x515070 (66 Spot-3 wall lights, vis & 0x001C00u) */
        if (ok && (vis & 0x001C00u)) {
            static const struct { uint32_t tlist, arr; int32_t cnt; float tx, ty, tz; } sec_h2[6] = {
                {0x01459FD8u, 0x0145D198u, 15, 669.687317f, 40.00f, -1569.5f},
                {0x01459FD8u, 0x0145D1D4u, 12, 669.687317f, 40.00f, -1569.5f},
                {0x01459FD8u, 0x0145D204u, 12, 669.687317f, 40.00f, -1569.5f},
                {0x01459FD8u, 0x0145D234u, 15, 669.687317f, 40.00f, -1569.5f},
                {0x014595C8u, 0x0145D168u,  6, 669.858093f, 36.75f, -1569.5f},
                {0x014595C8u, 0x0145D180u,  6, 669.858093f, 36.75f, -1569.5f},
            };
            const float gf = ne_rdf(g + 0x01A5AE24u);
            for (unsigned hi = 0u; hi < 6u && ok; hi++) {
                const uint32_t arr = sec_h2[hi].arr;
                const int32_t cnt = sec_h2[hi].cnt;
                const uint32_t o0 = ne_rd32(g + arr), o1 = ne_rd32(g + arr + (uint32_t)((cnt - 1) * 4));
                if (o0 < 0x10000u || o1 < 0x10000u) continue;
                const float x0 = ne_rdf(g + o0 + 8u) + sec_h2[hi].tx, y0 = ne_rdf(g + o0 + 12u) + sec_h2[hi].ty, z0 = ne_rdf(g + o0 + 16u) + sec_h2[hi].tz;
                const float x1 = ne_rdf(g + o1 + 8u) + sec_h2[hi].tx, y1 = ne_rdf(g + o1 + 12u) + sec_h2[hi].ty, z1 = ne_rdf(g + o1 + 16u) + sec_h2[hi].tz;
                const float dx = x1 - x0, dy = y1 - y0, dz = z1 - z0;
                const float rad = 0.5f * __builtin_sqrtf(dx*dx + dy*dy + dz*dz) + 45.0f;
                if (w70_sphere_culled(g, 0.5f * (x0 + x1), 0.5f * (y0 + y1), 0.5f * (z0 + z1), rad)) continue;
                float hm[12]; memcpy(hm, base_m, 48u);
                w64_translate(hm, sec_h2[hi].tx, sec_h2[hi].ty, sec_h2[hi].tz);
                const uint32_t period = (uint32_t)(12 * cnt + 48);
                const int32_t t = (int32_t)(fc % period);
                for (int32_t i = 0; i < cnt; i++) {
                    const int32_t off = t - 12 * i;
                    if (off < 0 || off >= 60) continue;
                    const uint32_t obj = ne_rd32(g + arr + (uint32_t)i * 4u);
                    if (obj < 0x10000u) continue;
                    const uint32_t mdl = ne_rd32(g + obj + 4u);
                    if (mdl < 0x10000u) continue;
                    const int32_t a = (off < 15) ? (int32_t)((double)off * (255.0 / 14.0)) : (int32_t)((double)(59 - off) * (255.0 / 44.0));
                    const uint32_t ca = (uint32_t)(a < 0 ? 0 : (a > 255 ? 255 : a));
                    const uint32_t cg = (uint32_t)(int32_t)((float)ca * gf);
                    const uint32_t cb = (uint32_t)(int32_t)((double)ca * 0.25);
                    const uint32_t col = (ca << 24) | (ca << 16) | ((cg & 0xFFu) << 8) | (cb & 0xFFu);
                    float m[12]; memcpy(m, hm, 48u);
                    w72_apply_obj_xform(g, m, obj);
                    if (!w71_append_mdl(s, g, sp0, m, mdl, sec_h2[hi].tlist, -1, col, 2u, 0)) { ok = 0; break; }
                }
            }
        }

        ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
        ne_wr32(s + NE_ESP, sp0);
        if (ok) return;
    }
#endif
    ne_call_cdecl(c, 0x00516210u, 1, &task);
}
/* Wave 76: Pure-native CC Laser Beam Display (0x4D38F0) -> batched into W71 untex additive! */
static void nat_4d38f0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry, 1)) {
        const float L = ne_rdf(g + d1 + 0x20u);
        const float spacing = ne_rdf(g + d1 + 0x24u) + 10.0f;
        int32_t count = (int32_t)ne_rdf(g + d1 + 0x28u);
        if (count < 1) count = 1;
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
        const float cull_r = __builtin_fabsf(L) + 0.5f * (float)(count - 1) * __builtin_fabsf(spacing) + 10.0f;
        if (cull_r < 2500.0f && w70_sphere_culled(g, px, py, pz, cull_r)) return;
#if defined(__arm__)
        const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
        const uint32_t mdl = ne_rd32(g + 0x0163D288u);
        extern int sa2v_ow_capturing(void) __attribute__((weak));
        if (M0 >= 0x10000u && mdl >= 0x10000u && count <= 32 && ne_rd32(g + 0x01A55798u) == 0u &&
            (!&sa2v_ow_capturing || !sa2v_ow_capturing()) && w71_cnk23_get(g, mdl)) {
            float bm[12]; memcpy(bm, g + M0, 48u);
            w64_translate(bm, px, py, pz);
            const uint32_t ry = ne_rd32(g + d1 + 0x0Cu), rz = ne_rd32(g + d1 + 0x10u);
            if (ry) w64_roty(g, bm, ry);
            if (rz) w64_rotz(g, bm, rz);
            w64_translate(bm, 0.0f, -(float)(count - 1) * spacing * 0.5f, 0.0f);
            const int paused = (g[0x0174AFF7u] != 0u);
            int32_t period = (int32_t)((double)L * 4.0);
            if (period < 1) period = 1;
            uint32_t t = ne_rd32(g + 0x0174B03Cu);
            for (int32_t i = 0; i < count; i++, t += 20u) {
                float center, half;
                if (paused) {
                    center = 2.0f * L - 10.0f; half = L - 12.0f;
                } else if (t & 1u) {
                    center = 2.0f * L - (float)((int32_t)(t * 5u) % period); half = L - 10.0f;
                } else {
                    center = 2.0f * L - (float)(((int32_t)(t * 5u) + (period / 2)) % period); half = L - 12.0f;
                }
                float hi = center + half, lo = center - half;
                if (hi >  L) hi =  L; if (hi < -L) hi = -L;
                if (lo >  L) lo =  L; if (lo < -L) lo = -L;
                const float tx = (lo + hi) * 0.5f;
                const float sx = (hi - lo) * 0.10000000149011612f;
                float m[12]; memcpy(m, bm, 48u);
                w64_translate(m, tx, 0.0f, 0.0f);
                m[0] *= sx; m[4] *= sx; m[8] *= sx;
                if (!w71_append_mdl(c->s, g, c->sp, m, mdl, 0x0163CABCu, -1, 0xFFFFFFFFu, 2u, 0))
                    goto fb_4d38f0;
                w64_translate(bm, 0.0f, spacing, 0.0f);
            }
            return;
        }
fb_4d38f0:
#endif
    }
    ne_call_cdecl(c, 0x004D38F0u, 1, &task);
}
/* Wave 72F: Hidden Base frustum pre-culls (0x7135D0 pillar+shadow, 0x713F00 statue/brazier, 0x711330 bobbing jar) */
static void nat_7135d0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry, 1)) {
        const float scl = ne_rdf(g + d1 + 0x20u) + 1.0f;
        const uint32_t p40 = ne_rd32(g + task + 0x40u);
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
        if (scl > 0.0f && scl < 50.0f &&
            w70_sphere_culled(g, px, py, pz, 105.0f * scl) &&
            (!p40 || w70_sphere_culled(g, px, ne_rdf(g + p40 + 4u), pz, 90.0f * scl)))
            return;
    }
    ne_call_cdecl(c, 0x007135D0u, 1, &task);
}
static void nat_713f00(ne_ctx *c, uint32_t task);
static void nat_713b00(ne_ctx *c, uint32_t task);
static void nat_711330(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry, 1)) {
        const uint32_t d2 = ne_rd32(g + task + 0x38u);
        const float dy = d2 ? ne_rdf(g + d2 + 0x10u) : 0.0f;
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
        if (w70_sphere_culled(g, px, py + dy + 20.0f, pz, 40.0f))
            return;
    }
    ne_call_cdecl(c, 0x00711330u, 1, &task);
}
/* Wave 72E/78: Hidden Base indoor zones (0x40..0x2000, blocks <= 80 tris) skybox + quicksand W71 batcher; outdoor 292-tri ocean stays on GPU ANIMRP! */
static void nat_710870(ne_ctx *c, uint32_t task) {
#if defined(__arm__)
    uint8_t *g = c->g, *s = (uint8_t *)c->s;
    const uint32_t vis = ne_rd32(g + 0x0174B060u);
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu), ctx = ne_rd32(g + 0x02670544u);
    if (__builtin_expect(!c->dry && (vis & 0x3FC0u) != 0u && M0 >= 0x10000u && ctx >= 0x10000u && ne_rd32(g + 0x01A55798u) == 0u, 1)) {
        extern void *sub_420510(void *, uint32_t, void *);
        const uint32_t sp0 = c->sp;
        const uint32_t s_ebx = ne_rd32(s + NE_EBX), s_esi = ne_rd32(s + NE_ESI), s_edi = ne_rd32(s + NE_EDI), s_ebp = ne_rd32(s + NE_EBP);
        /* 1. Fog OFF + matching skyboxes (all 3 masks: 0x0002, 0x003E, 0x3FC0) + Fog restore */
        g[0x025EFFCCu] = 0u;
        if (ne_rd32(g + 0x01A55808u) == 0u) {
            ne_wr32(g + sp0 - 4u, ne_rd32(g + 0x019341C0u));
            ne_wr32(g + sp0 - 8u, ne_rd32(g + 0x019341C8u));
            ne_wr32(g + sp0 - 12u, ne_rd32(g + 0x019341C4u));
            ne_wr32(g + sp0 - 16u, 0u);
            ne_wr32(g + sp0 - 20u, 0xFFFFFFF0u);
            ne_wr32(s + NE_ESP, sp0 - 20u);
            sub_420510(s, 0x00420510u, g);
        }
        float base_m[12]; memcpy(base_m, g + M0, 48u);
        uint32_t M1 = M0;
        if (M1 + 0x30u <= ne_rd32(g + 0x02670588u)) M1 += 0x30u;
        static const struct { uint32_t vis_mask, tlist, mdl; float tx, ty, tz; } hb_sky[3] = {
            { 0x0002u, 0x00A96750u, 0x00A96894u,     0.0f, 0.0f, -4700.0f },
            { 0x003Eu, 0x00A968FCu, 0x00A96FDCu,     0.0f, 0.0f, -2250.0f },
            { 0x3FC0u, 0x00A9702Cu, 0x00A97E8Cu, -3000.0f, 0.0f, -5000.0f },
        };
        for (unsigned si = 0u; si < 3u; si++) {
            if (!(vis & hb_sky[si].vis_mask)) continue;
            float sm[12]; memcpy(sm, base_m, 48u);
            sm[3]  += sm[0]*hb_sky[si].tx + sm[1]*hb_sky[si].ty + sm[2]*hb_sky[si].tz;
            sm[7]  += sm[4]*hb_sky[si].tx + sm[5]*hb_sky[si].ty + sm[6]*hb_sky[si].tz;
            sm[11] += sm[8]*hb_sky[si].tx + sm[9]*hb_sky[si].ty + sm[10]*hb_sky[si].tz;
            memcpy(g + M1, sm, 48u); ne_wr32(g + 0x01A557FCu, M1);
            ne_wr32(g + ctx + 0x20u, hb_sky[si].tlist);
            ne_wr32(g + sp0 - 4u, 0xFFFFFFF0u); ne_wr32(s + NE_ESP, sp0 - 4u); ne_wr32(s + NE_EAX, hb_sky[si].mdl);
            sub_42e6c0(s, 0x0042E6C0u, g);
        }
        ne_wr32(g + 0x01A557FCu, M0);
        g[0x025EFFCCu] = 1u;
        if (ne_rd32(g + 0x01A55808u) == 0u) {
            ne_wr32(g + sp0 - 4u, ne_rd32(g + 0x019341C0u));
            ne_wr32(g + sp0 - 8u, ne_rd32(g + 0x019341C8u));
            ne_wr32(g + sp0 - 12u, ne_rd32(g + 0x019341C4u));
            ne_wr32(g + sp0 - 16u, ne_rd32(g + 0x0193411Cu));
            ne_wr32(g + sp0 - 20u, 0xFFFFFFF0u);
            ne_wr32(s + NE_ESP, sp0 - 20u);
            sub_420510(s, 0x00420510u, g);
        }
        /* 2. All 9 quicksand/water blocks across all 13 zones (0x2..0x2000) -> batched into W71! */
        static const struct {
            uint32_t zone_mask;
            float    px, py, pz;
            uint32_t rot_y_ang;
            float    cx, cy, cz, cr;
            uint32_t mdl1_ptr, uv1_va;
            uint8_t  uv_neg;
            uint32_t mdl2_ptr, uv2_va, tl2_va;
            uint32_t extra_mdl3_ptr, extra_tl3_va;
        } hb_b[9] = {
            { 0x0400u, -3830.0f, 900.0f, -5310.0f, 0x00000000u, -3860.0f, 900.0f, -5310.0f,  325.0f,
              0x00A1C290u, 0x00A1BABCu, 1, 0x00A20D38u, 0x00A20144u, 0x00A1BA10u, 0u, 0u },
            { 0x0C00u, -3580.0f, 900.0f, -5785.0f, 0x00000000u, -3580.0f, 900.0f, -5795.0f,  190.0f,
              0x00A1CAF8u, 0x00A1CB2Cu, 0, 0x00A21588u, 0x00A20D6Cu, 0x00A1BA24u, 0u, 0u },
            { 0x0070u, -4095.0f, 220.0f, -3085.0f, 0x00000000u, -4095.0f, 220.0f, -3085.0f,  215.0f,
              0x00A1CE90u, 0x00A1CCE4u, 0, 0x00A218F0u, 0x00A215BCu, 0x00A1BA38u, 0u, 0u },
            { 0x0380u, -4085.0f, 580.0f, -4745.0f, 0xFFFFC000u, -4085.0f, 580.0f, -4745.0f,  215.0f,
              0x00A1CE90u, 0x00A1CCE4u, 0, 0x00A218F0u, 0x00A215BCu, 0x00A1BA38u, 0u, 0u },
            { 0x1C00u, -3025.0f, 940.0f, -5785.0f, 0x00008000u, -3025.0f, 940.0f, -5785.0f,  215.0f,
              0x00A1CE90u, 0x00A1CCE4u, 0, 0x00A218F0u, 0x00A215BCu, 0x00A1BA38u, 0u, 0u },
            { 0x2000u, -3625.0f, 580.0f, -4640.0f, 0xFFFFC000u, -3625.0f, 580.0f, -4640.0f,  215.0f,
              0x00A1CE90u, 0x00A1CCE4u, 0, 0x00A218F0u, 0x00A215BCu, 0x00A1BA38u, 0u, 0u },
            { 0x2000u, -3625.0f, 580.0f, -4940.0f, 0xFFFFC000u, -3625.0f, 580.0f, -4940.0f,  215.0f,
              0x00A1CE90u, 0x00A1CCE4u, 0, 0x00A218F0u, 0x00A215BCu, 0x00A1BA38u, 0u, 0u },
            { 0x0002u,     0.0f,   0.1f, -1000.0f, 0x00000000u,     0.0f,   3.0f,  -580.0f, 2710.0f,
              0x00A1E880u, 0x00A1E8B4u, 0, 0x00A232F8u, 0x00A21924u, 0x00A1BA4Cu, 0x00A26828u, 0x00A1BA74u },
            { 0x003Cu, -2000.0f,   0.1f, -1500.0f, 0x00000000u, -1800.0f,   3.0f, -1850.0f, 3360.0f,
              0x00A20110u, 0x00A1F0FCu, 0, 0x00A24A30u, 0x00A2332Cu, 0x00A1BA60u, 0x00A27F68u, 0x00A1BA88u },
        };
        const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
        const int32_t tid1 = (int32_t)((fc >> 1) & 0x1Fu);
        int ok = 1;
        for (int bi = 0; bi < 9; bi++) {
            if (!(vis & hb_b[bi].zone_mask)) continue;
            if (hb_b[bi].cr < 2500.0f && w70_sphere_culled(g, hb_b[bi].cx, hb_b[bi].cy, hb_b[bi].cz, hb_b[bi].cr)) continue;
            const uint32_t mdl1 = ne_rd32(g + hb_b[bi].mdl1_ptr);
            const uint32_t mdl2 = ne_rd32(g + hb_b[bi].mdl2_ptr);
            w71_mesh_t *wm1 = w71_cnk23_get(g, mdl1);
            w71_mesh_t *wm2 = w71_cnk23_get(g, mdl2);
            if (!wm1 || !wm2) { ok = 0; break; }
            const uint32_t uv_fc = hb_b[bi].uv_neg ? (uint32_t)(-(int32_t)fc) : fc;
            if (wm1->uv_last_fc != fc) {
                wm1->uv_last_fc = fc;
                ne_wr32(g + sp0 - 4u, uv_fc >> 1); ne_wr32(g + sp0 - 8u, mdl1); ne_wr32(g + sp0 - 12u, 0xFFFFFFF0u);
                ne_wr32(s + NE_ESI, hb_b[bi].uv1_va); ne_wr32(s + NE_ESP, sp0 - 12u);
                sub_795790(s, 0x00795790u, g);
            }
            if (wm2->uv_last_fc != fc) {
                wm2->uv_last_fc = fc;
                ne_wr32(g + sp0 - 4u, uv_fc); ne_wr32(g + sp0 - 8u, mdl2); ne_wr32(g + sp0 - 12u, 0xFFFFFFF0u);
                ne_wr32(s + NE_ESI, hb_b[bi].uv2_va); ne_wr32(s + NE_ESP, sp0 - 12u);
                sub_795790(s, 0x00795790u, g);
            }
            float m[12]; memcpy(m, base_m, 48u);
            const float px = hb_b[bi].px, py = hb_b[bi].py, pz = hb_b[bi].pz;
            m[3]  += m[0]*px + m[1]*py + m[2]*pz;
            m[7]  += m[4]*px + m[5]*py + m[6]*pz;
            m[11] += m[8]*px + m[9]*py + m[10]*pz;
            if (hb_b[bi].rot_y_ang == 0x00008000u) {
                m[0] = -m[0]; m[4] = -m[4]; m[8]  = -m[8];
                m[2] = -m[2]; m[6] = -m[6]; m[10] = -m[10];
            } else if (hb_b[bi].rot_y_ang == 0xFFFFC000u) {
                const float t0 = m[0], t4 = m[4], t8 = m[8];
                m[0] = m[2]; m[4] = m[6]; m[8]  = m[10];
                m[2] = -t0;  m[6] = -t4;  m[10] = -t8;
            }
            if (!w71_append_mdl(s, g, sp0, m, mdl1, 0x00D008CCu, tid1, 0xFFFFFFFFu, 0u, 1) ||
                !w71_append_mdl(s, g, sp0, m, mdl2, hb_b[bi].tl2_va, -1, 0xFFFFFFFFu, 1u, 1)) {
                ok = 0; break;
            }
            if (hb_b[bi].extra_mdl3_ptr != 0u) {
                const uint32_t mdl3 = ne_rd32(g + hb_b[bi].extra_mdl3_ptr);
                if (!w71_append_mdl(s, g, sp0, base_m, mdl3, hb_b[bi].extra_tl3_va, -1, 0xFFFFFFFFu, 1u, 0)) {
                    ok = 0; break;
                }
            }
        }
        ne_wr32(s + NE_EBX, s_ebx); ne_wr32(s + NE_ESI, s_esi); ne_wr32(s + NE_EDI, s_edi); ne_wr32(s + NE_EBP, s_ebp);
        ne_wr32(s + NE_ESP, sp0);
        if (ok) return;
    }
#endif
    ne_call_cdecl(c, 0x00710870u, 1, &task);
}
/* ---- Wave 73 Native Displays: SHUTTER (0x4D0B00), BLOCK2 (0x4CF9E0), BLOCK (0x4CE9F0), Chaos (0x4FF840), HB Switch (0x716810) ---- */
static void nat_4d0b00(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry && w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u) + 30.0f, ne_rdf(g + d1 + 0x1Cu), 95.0f), 0)) return;
#if defined(__arm__)
    const uint32_t d2 = ne_rd32(g + task + 0x38u), M0 = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect(d1 && d2 && M0 && !c->dry && ne_rd32(g + 0x01A55798u) == 0u, 1)) {
        uint8_t *s = (uint8_t *)c->s;
        const uint32_t sp = c->sp;
        float bm[12]; memcpy(bm, g + M0, 48u);
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
        const uint32_t pi = ne_rd32(g + 0x01DD92A0u);
        const uint32_t p0 = (pi < 8u) ? ne_rd32(g + 0x01DEA6C0u + 4u * pi) : 0u;
        int xray = 0;
        if (p0 >= 0x10000u && g[0x0174AFC0u] == 0u && (((ne_rd32(g + d1 + 0x10u) & 0xFFu) % 4u) == 3u)) {
            const float vpz = bm[8]*ne_rdf(g + p0 + 0x14u) + bm[9]*ne_rdf(g + p0 + 0x18u) + bm[10]*ne_rdf(g + p0 + 0x1Cu) + bm[11];
            const float vsz = bm[8]*px + bm[9]*py + bm[10]*pz + bm[11];
            if (vsz > vpz) xray = 1;
        }
        w73_trans_mtx(bm, px, py, pz);
        const uint32_t ay = ne_rd32(g + d1 + 0x0Cu);
        if (ay) w64_roty(g, bm, ay);
        const float f00 = ne_rdf(g + d2 + 0x00u), f04 = ne_rdf(g + d2 + 0x04u);
        const float f08 = ne_rdf(g + d2 + 0x08u), f0c = ne_rdf(g + d2 + 0x0Cu);
        const float f10 = ne_rdf(g + d2 + 0x10u), f14 = ne_rdf(g + d2 + 0x14u), f18 = ne_rdf(g + d2 + 0x18u);
        const float x_big = f08 * 95.0f - f14, y_top = f08 * 55.0f - f18;
        const float x_p1  = f10 - f08 * 30.5f, x_lock = x_big + f0c * 20.0f;
        const uint32_t tl = 0x016419D4u;
        float m[12];
        if (xray) {
            memcpy(m, bm, 48u); w73_trans_mtx(m, -50.0f + x_p1, 0.0f, 0.0f);
            if (!w71_append_mdl(s, g, sp, m, 0x0164249Cu, tl, -1, 0x70FFFFFFu, 1u, 0)) goto fb_4d0b00;
            memcpy(m, bm, 48u); w73_trans_mtx(m, 20.0f + x_big, 0.0f, 0.0f);
            if (!w71_append_mdl(s, g, sp, m, 0x0164208Cu, tl, -1, 0x70FFFFFFu, 1u, 0)) goto fb_4d0b00;
            return;
        }
        const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
        const uint32_t col1 = w73_lerp_argb(0xFF101010u, 0xFFFFFFFFu, w73_pulse(fc, 38u, 6u, 20u) * f00);
        const uint32_t col2 = w73_lerp_argb(0xFF101010u, 0xFFFFFFFFu, w73_pulse(fc, 14u, 3u, 10u) * f04);
        const uint32_t col3 = (g[d1] == 0u) ? w73_lerp_argb(0xFF101010u, 0xFFFFFFFFu, w73_pulse(fc, 30u, 5u, 15u)) : 0xFFFFFFFFu;
        memcpy(m, bm, 48u); w73_trans_mtx(m, -50.0f + x_p1, 0.0f, 0.0f);
        if (!w71_append_mdl(s, g, sp, m, 0x0164249Cu, tl, -1, 0xFFFFFFFFu, 0u, 0)) goto fb_4d0b00;
        memcpy(m, bm, 48u); w73_trans_mtx(m, -18.5f + x_lock, 30.0f, 12.0f);
        if (!w71_append_mdl(s, g, sp, m, 0x01643154u, tl, -1, 0xFFFFFFFFu, 0u, 0)) goto fb_4d0b00;
        if (((ne_rd32(g + d1 + 0x10u) & 0xFFu) % 4u) != 3u) {
            if (!w71_append_mdl(s, g, sp, m, 0x0164255Cu, tl, -1, col1, 1u, 0)) goto fb_4d0b00;
        }
        if (!w71_append_mdl(s, g, sp, m, 0x016432ACu, tl, -1, col2, 1u, 0)) goto fb_4d0b00;
        memcpy(m, bm, 48u); w73_trans_mtx(m, 9.75f + x_big, 7.5f, 15.1f);
        if (!w71_append_mdl(s, g, sp, m, 0x01641A3Cu, tl, -1, col3, 0u, 0)) goto fb_4d0b00;
        memcpy(m, bm, 48u); w73_trans_mtx(m, 20.0f + x_big, 0.0f, 0.0f);
        if (!w71_append_mdl(s, g, sp, m, 0x0164208Cu, tl, -1, 0xFFFFFFFFu, 0u, 0)) goto fb_4d0b00;
        memcpy(m, bm, 48u); w73_trans_mtx(m, 0.0f, y_top, -12.0f);
        if (!w71_append_mdl(s, g, sp, m, 0x01642D0Cu, tl, -1, 0xFFFFFFFFu, 0u, 0)) goto fb_4d0b00;
        return;
    }
fb_4d0b00:
#endif
    ne_call_cdecl(c, 0x004D0B00u, 1, &task);
}

#if defined(__arm__)
static inline uint32_t w73_blk_glow_col(uint32_t fc, uint32_t period, uint32_t phase) {
    const uint32_t t = fc % period;
    uint32_t r = (uint32_t)((float)period * 0.1f); if (r < 1u) r = 1u;
    uint32_t h = (uint32_t)((float)period * 0.3f); if (h < 1u) h = 1u;
    float a = -1.0f;
    if (t >= phase && t < phase + r) a = ((float)(t - phase) / (float)r) * 0.9f;
    else if (t >= phase + r && t < phase + r + h) a = 1.0f;
    else if (t >= phase + r + h && t < phase + 2u * r + h) a = ((float)(phase + 2u * r + h - t) / (float)r) * 0.9f;
    if (a <= 0.0f) return 0u;
    uint32_t a8 = (uint32_t)(a * 255.0f); if (a8 > 255u) a8 = 255u;
    return a8 * 0x01010101u;
}
#endif

static void nat_4cf9e0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u), p40 = ne_rd32(g + task + 0x40u);
    if (__builtin_expect(d1 && !c->dry &&
        w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu), 180.0f) &&
        (!p40 || w70_sphere_culled(g, ne_rdf(g + p40 + 0u), ne_rdf(g + p40 + 4u), ne_rdf(g + p40 + 8u), 180.0f)), 0)) return;
#if defined(__arm__)
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect(d1 && p40 && M0 && !c->dry && ne_rd32(g + 0x01A55798u) == 0u, 1)) {
        uint8_t *s = (uint8_t *)c->s;
        const uint32_t sp = c->sp;
        const float sc = ne_rdf(g + d1 + 0x20u) + 1.0f;
        const float f24 = ne_rdf(g + d1 + 0x24u), f28 = ne_rdf(g + d1 + 0x28u);
        const uint32_t ay = ne_rd32(g + d1 + 0x0Cu) & 0xFF00u, az = ne_rd32(g + d1 + 0x10u);
        float base_m[12], m[12]; memcpy(base_m, g + M0, 48u);
        if (!((az >> 12) & 1u)) {
            memcpy(m, base_m, 48u);
            w73_trans_mtx(m, ne_rdf(g + p40 + 0u), ne_rdf(g + p40 + 4u), ne_rdf(g + p40 + 8u));
            if (ay) w64_roty(g, m, ay);
            w73_trans_mtx(m, 0.0f, -f28 * 0.5f, 0.0f);
            w73_scale_mtx(m, sc);
            if (!w71_append_mdl(s, g, sp, m, 0x01643AFCu, 0x01643460u, -1, 0xFFFFFFFFu, 0u, 0)) goto fb_4cf9e0;
        }
        if (!((az >> 8) & 1u)) {
            memcpy(m, base_m, 48u);
            w73_trans_mtx(m, ne_rdf(g + p40 + 0u), ne_rdf(g + p40 + 4u), ne_rdf(g + p40 + 8u));
            if (ay) w64_roty(g, m, ay);
            w73_trans_mtx(m, 0.0f, f28 * 0.5f, 0.0f);
            w73_scale_mtx(m, sc);
            if (!w71_append_mdl(s, g, sp, m, 0x016441C4u, 0x01643428u, -1, 0xFFFFFFFFu, 0u, 0)) goto fb_4cf9e0;
        }
        float mb[12]; memcpy(mb, base_m, 48u);
        w73_trans_mtx(mb, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu));
        if (ay) w64_roty(g, mb, ay);
        if (((int)__builtin_fabsf(f24)) & 1) w64_rotz(g, mb, 0x8000u);
        memcpy(m, mb, 48u); w73_scale_mtx(m, sc);
        if (!w73_append_mdl29(s, g, sp, m, 0x01644E24u, 0x01644AB8u, 0xFFFFFFFFu, 0)) goto fb_4cf9e0;
        const float af28 = __builtin_fabsf(f28);
        if (af28 > 1e-4f) {
            const uint32_t mx = (ne_rd32(g + d1 + 0x08u) >> 6) & 0x3FCu;
            uint32_t per = (uint32_t)(((float)mx / af28) * 30.0f * __builtin_fabsf(sc));
            if (per < 1u) per = 1u;
            const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
            const uint32_t c1 = w73_blk_glow_col(fc, per, 0u);
            if (c1) w73_append_mdl29(s, g, sp, mb, 0x01645404u, 0x01644AB8u, c1, 3);
            const uint32_t c2 = w73_blk_glow_col(fc, per, (uint32_t)((float)per * 0.4f));
            if (c2) w73_append_mdl29(s, g, sp, mb, 0x01645114u, 0x01644AB8u, c2, 3);
        }
        sa2v_w75_st[4]++;
        return;
    } else if (ne_rd32(g + 0x01A55798u) != 0u) { sa2v_w75_st[5]++; } else { sa2v_w75_st[6]++; }
fb_4cf9e0:
#endif
    ne_call_cdecl(c, 0x004CF9E0u, 1, &task);
}

static void nat_4ce9f0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u), p40 = ne_rd32(g + task + 0x40u);
    if (__builtin_expect(d1 && !c->dry &&
        w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu), 180.0f) &&
        (!p40 || w70_sphere_culled(g, ne_rdf(g + p40 + 0u), ne_rdf(g + p40 + 4u), ne_rdf(g + p40 + 8u), 180.0f)), 0)) return;
#if defined(__arm__)
    const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
    if (__builtin_expect(d1 && p40 && M0 && !c->dry && ne_rd32(g + 0x01A55798u) == 0u, 1)) {
        const uint32_t az = ne_rd32(g + d1 + 0x10u);
        if (((az & 0xFu) % 3u) == 1u && ne_rdf(g + task + 0x4Cu) == -1000000.0f) {
            ne_call_cdecl(c, 0x004CE9F0u, 1, &task); /* one-time shadow floor raycast init */
            return;
        }
        uint8_t *s = (uint8_t *)c->s;
        const uint32_t sp = c->sp;
        const float sc = ne_rdf(g + d1 + 0x20u) + 1.0f;
        const float f24 = ne_rdf(g + d1 + 0x24u), f28 = ne_rdf(g + d1 + 0x28u);
        const uint32_t ay = ne_rd32(g + d1 + 0x0Cu) & 0xFF00u;
        float base_m[12], m[12]; memcpy(base_m, g + M0, 48u);
        if (!((az >> 12) & 1u)) {
            memcpy(m, base_m, 48u);
            w73_trans_mtx(m, ne_rdf(g + p40 + 0u), ne_rdf(g + p40 + 4u), ne_rdf(g + p40 + 8u));
            if (ay) w64_roty(g, m, ay);
            w73_trans_mtx(m, 0.0f, 0.0f, f28 * 0.5f);
            w64_roty(g, m, 0x8000u);
            w73_scale_mtx(m, sc);
            if (!w71_append_mdl(s, g, sp, m, 0x01645D2Cu, 0x01644AF8u, -1, 0xFFFFFFFFu, 0u, 0)) goto fb_4ce9f0;
        }
        if (!((az >> 8) & 1u)) {
            memcpy(m, base_m, 48u);
            w73_trans_mtx(m, ne_rdf(g + p40 + 0u), ne_rdf(g + p40 + 4u), ne_rdf(g + p40 + 8u));
            if (ay) w64_roty(g, m, ay);
            w73_trans_mtx(m, 0.0f, 0.0f, -f28 * 0.5f);
            w73_scale_mtx(m, sc);
            if (!w71_append_mdl(s, g, sp, m, 0x01645D2Cu, 0x01644AF8u, -1, 0xFFFFFFFFu, 0u, 0)) goto fb_4ce9f0;
        }
        float mb[12]; memcpy(mb, base_m, 48u);
        w73_trans_mtx(mb, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu));
        if (ay) w64_roty(g, mb, ay);
        w64_rotz(g, mb, (((int)__builtin_fabsf(f24)) & 1) ? 0x4000u : 0xFFFFC000u);
        memcpy(m, mb, 48u); w73_scale_mtx(m, sc);
        if (!w73_append_mdl29(s, g, sp, m, 0x01644E24u, 0x01644AB8u, 0xFFFFFFFFu, 0)) goto fb_4ce9f0;
        const float af28 = __builtin_fabsf(f28);
        if (af28 > 1e-4f) {
            const uint32_t mx = (ne_rd32(g + d1 + 0x08u) >> 6) & 0x3FCu;
            uint32_t per = (uint32_t)(((float)mx / af28) * 30.0f * __builtin_fabsf(sc));
            if (per < 1u) per = 1u;
            const uint32_t fc = ne_rd32(g + 0x0174B03Cu);
            const uint32_t c1 = w73_blk_glow_col(fc, per, 0u);
            if (c1) w73_append_mdl29(s, g, sp, mb, 0x01645404u, 0x01644AB8u, c1, 3);
            const uint32_t c2 = w73_blk_glow_col(fc, per, (uint32_t)((float)per * 0.4f));
            if (c2) w73_append_mdl29(s, g, sp, mb, 0x01645114u, 0x01644AB8u, c2, 3);
        }
        if (((az & 0xFu) % 3u) == 1u) {
            memcpy(m, base_m, 48u);
            w73_trans_mtx(m, ne_rdf(g + d1 + 0x14u), ne_rdf(g + task + 0x4Cu) + 0.01f, ne_rdf(g + d1 + 0x1Cu));
            if (ay) w64_roty(g, m, ay);
            w73_scale_mtx(m, sc);
            w71_append_mdl(s, g, sp, m, 0x016454DCu, 0x01644AC0u, 0, 0xFFFFFFFFu, 1u, 0);
        } else if (((az & 0xFu) % 3u) == 2u) {
            ne_wrf(g + 0x01645E90u, sc);
        }
        return;
    }
fb_4ce9f0:
#endif
    ne_call_cdecl(c, 0x004CE9F0u, 1, &task);
}

static void nat_4ff840(ne_ctx *c, uint32_t task) {
    extern int sa2v_ow_capturing(void) __attribute__((weak));
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry, 1)) {
        if (g[d1] == 6u) return;
        if ((!(&sa2v_ow_capturing) || !sa2v_ow_capturing()) &&
            w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u) + 12.0f, ne_rdf(g + d1 + 0x1Cu), 45.0f)) return;
    }
    ne_call_cdecl(c, 0x004FF840u, 1, &task);
}

static void nat_716810(ne_ctx *c, uint32_t task) {
    /* Wave 75: keep fast frustum cull-only on hb_sw1_disp (avoids Pass-0 W71 flush overhead in hb Spot 5) */
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry && w70_sphere_culled(g, ne_rdf(g + d1 + 0x14u), ne_rdf(g + d1 + 0x18u), ne_rdf(g + d1 + 0x1Cu), 30.0f), 0)) return;
    ne_call_cdecl(c, 0x00716810u, 1, &task);
}

/* Wave 80: Hidden Base HATA (0x713F00, 17 at Spot 5) — W71 batch type-0 vt=0x23 waving flag (11t) + pole (10t) */
static void nat_713f00(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry, 1)) {
        const float scl = ne_rdf(g + d1 + 0x20u) + 1.0f;
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
        if (scl > 0.0f && scl < 50.0f && w70_sphere_culled(g, px, py + 45.0f * scl, pz, 75.0f * scl))
            return;
#if defined(__arm__)
        extern int sa2v_ow_capturing(void) __attribute__((weak));
        const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
        const int tp = ((int)__builtin_fabsf(ne_rdf(g + d1 + 0x28u))) & 1;
        if (tp == 0 && scl > 0.0f && scl < 50.0f && M0 >= 0x10000u &&
            ne_rd32(g + 0x01A55798u) == 0u && (!(&sa2v_ow_capturing) || !sa2v_ow_capturing())) {
            const uint32_t fidx = (ne_rd32(g + task + 0x4Cu) + ne_rd32(g + 0x0174B03Cu)) % 90u;
            const uint32_t fmdl = ne_rd32(g + 0x00A7E888u + 4u * fidx);
            if (fmdl >= 0x10000u) {
                float m[12]; memcpy(m, g + M0, 48u);
                w73_trans_mtx(m, px, py, pz);
                const uint32_t ry = ne_rd32(g + d1 + 0x0Cu);
                if (ry) w64_roty(g, m, ry);
                w73_scale_mtx(m, scl);
                uint8_t *s = (uint8_t *)c->s;
                const uint32_t sp = c->sp;
                if (w71_append_mdl(s, g, sp, m, fmdl, 0x00A37200u, -1, 0xFFFFFFFFu, 0u, 0) &&
                    w71_append_mdl(s, g, sp, m, 0x00A7E82Cu, 0x00A37208u, -1, 0xFFFFFFFFu, 0u, 0))
                    return;
            }
        }
#endif
    }
    ne_call_cdecl(c, 0x00713F00u, 1, &task);
}

/* Wave 80: Hidden Base STAFF (0x713B00, 69.5 us/f) — frustum cull + W71 batch static vt=0x23 branch (g[d1]==0) */
static void nat_713b00(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g; const uint32_t d1 = ne_rd32(g + task + 0x34u);
    if (__builtin_expect(d1 && !c->dry, 1)) {
        const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
        if (w70_sphere_culled(g, px, py, pz, 35.0f)) return;
#if defined(__arm__)
        extern int sa2v_ow_capturing(void) __attribute__((weak));
        const uint32_t M0 = ne_rd32(g + 0x01A557FCu);
        if (g[d1] == 0u && M0 >= 0x10000u &&
            ne_rd32(g + 0x01A55798u) == 0u && (!(&sa2v_ow_capturing) || !sa2v_ow_capturing())) {
            const int odd = ((int)__builtin_fabsf(ne_rdf(g + d1 + 0x28u))) & 1;
            const uint32_t tl  = odd ? 0x00A7EB30u : 0x00A7EB18u;
            const uint32_t mdl = odd ? 0x00A8036Cu : 0x00A7F18Cu;
            float m[12]; memcpy(m, g + M0, 48u);
            w73_trans_mtx(m, px, py, pz);
            const uint32_t ry = ne_rd32(g + d1 + 0x0Cu);
            if (ry) w64_roty(g, m, ry);
            if (w71_append_mdl((uint8_t *)c->s, g, c->sp, m, mdl, tl, -1, 0xFFFFFFFFu, 0u, 0))
                return;
        }
#endif
    }
    ne_call_cdecl(c, 0x00713B00u, 1, &task);
}
