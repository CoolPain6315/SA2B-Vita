/* sa2v_cg_nat.h: native Crazy Gadget BgCrazyGadget display callbacks 0x771DD0 & 0x772850.
 * Eliminates ~800 GetProcAddress Win32 thunks/frame in 0x772850's objLandTable0022 loop and
 * translated x86 loops in 0x771DD0's objLandTable0022_uv / lasers / objLandTable0022_x passes.
 * Included by sa2v_ne.c and dispatched from disp_cb when sa2v_cg_nat != 0. */
#ifndef SA2V_CG_NAT_H
#define SA2V_CG_NAT_H
#include <math.h>
#include "sa2v_guestcall.h"

int sa2v_cg_nat = 1;
static uint32_t cg_n_1dd0, cg_n_2850, cg_fb_4c;

static inline uint32_t cg_f32bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline float cg_rdf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
static inline void cg_wrf(uint8_t *p, float v) { memcpy(p, &v, 4); }
static inline uint32_t cg_q32(uint32_t b) { return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b; }

static inline uint32_t cg_push_mtx(uint8_t *g) {
    const uint32_t t = GM32(g, 0x01A557FCu), n = t + 0x30u;
    if (n <= GM32(g, 0x02670588u)) { memmove(g + n, g + t, 0x30); gc_wr32(g + 0x01A557FCu, n); return n; }
    return t;
}
static inline uint32_t cg_pop_mtx(uint8_t *g) {
    uint32_t b = GM32(g, 0x01A557FCu);
    if (b - 0x30u >= GM32(g, 0x0267053Cu)) { b -= 0x30u; gc_wr32(g + 0x01A557FCu, b); }
    return b;
}
static inline uint32_t cg_pop_push_mtx(uint8_t *g) {
    const uint32_t b = cg_pop_mtx(g), n = b + 0x30u;
    if (n <= GM32(g, 0x02670588u)) { memmove(g + n, g + b, 0x30); gc_wr32(g + 0x01A557FCu, n); return n; }
    return b;
}
static inline void cg_fog(void *s, uint8_t *g, uint32_t enable) {
    g[0x025EFFCCu] = (uint8_t)(enable ? 1 : 0);
    if (!GM32(g, 0x01A55808u)) {
        const uint32_t a[4] = { enable ? GM32(g, 0x0193411Cu) : 0u, cg_q32(GM32(g, 0x019341C4u)), cg_q32(GM32(g, 0x019341C8u)), GM32(g, 0x019341C0u) };
        gc_call(s, 0x00420510u, NULL, 4, a);
    }
}
static inline void cg_translate(uint8_t *g, uint32_t mtx, float tx, float ty, float tz) {
    if (!mtx) return;
    uint8_t *m = g + mtx;
    cg_wrf(m + 0x0C, cg_rdf(m + 0x00) * tx + cg_rdf(m + 0x04) * ty + cg_rdf(m + 0x08) * tz + cg_rdf(m + 0x0C));
    cg_wrf(m + 0x1C, cg_rdf(m + 0x10) * tx + cg_rdf(m + 0x14) * ty + cg_rdf(m + 0x18) * tz + cg_rdf(m + 0x1C));
    cg_wrf(m + 0x2C, cg_rdf(m + 0x20) * tx + cg_rdf(m + 0x24) * ty + cg_rdf(m + 0x28) * tz + cg_rdf(m + 0x2C));
}
static inline void cg_xform_obj(void *s, uint8_t *g, uint32_t mtx, uint32_t obj) {
    cg_translate(g, mtx, cg_rdf(g + obj + 8u), cg_rdf(g + obj + 0x0Cu), cg_rdf(g + obj + 0x10u));
    const uint32_t rz = GM32(g, obj + 0x1Cu), ry = GM32(g, obj + 0x18u), rx = GM32(g, obj + 0x14u);
    if (rz | ry | rx) {
        gc_regs r = { GC_SET_EBX, 0, 0, 0, mtx, 0, 0 };
        if (rz) gc_call(s, 0x00427680u, &r, 1, &rz);
        if (ry) gc_call(s, 0x004275B0u, &r, 1, &ry);
        if (rx) gc_call(s, 0x004274E0u, &r, 1, &rx);
    }
}
static inline float cg_neg_view_z(const uint8_t *g, uint32_t mtx, float x, float y, float z) {
    const uint8_t *m = g + mtx;
    return -((cg_rdf(m + 0x24) * y + cg_rdf(m + 0x20) * x + cg_rdf(m + 0x28) * z) + cg_rdf(m + 0x2C));
}
static inline uint32_t cg_gpa(void *s, uint8_t *g, uint32_t hmod, uint32_t name_va) {
    if (!hmod) return 0;
    const uint32_t fn = GM32(g, 0x008730D4u);
    if (!fn) return 0;
    uint8_t *sb = (uint8_t *)s;
    static const int regs[] = {GC_EAX, GC_ECX, GC_EDX, GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP};
    uint32_t saved[8];
    for (int i = 0; i < 8; i++) saved[i] = gc_rd32(sb + regs[i]);
    const uint32_t sp = ((saved[7] - 0x140u) & ~0xFu) - 12u;
    gc_wr32(g + sp, 0x00771DD0u);
    gc_wr32(g + sp + 4u, hmod);
    gc_wr32(g + sp + 8u, name_va);
    gc_wr32(sb + GC_ESP, sp);
    __remill_function_call(s, fn, g);
    const uint32_t eax = gc_rd32(sb + GC_EAX);
    for (int i = 0; i < 8; i++) gc_wr32(sb + regs[i], saved[i]);
    return eax;
}
static inline void cg_comN(void *s, uint8_t *g, uint32_t sp, uint32_t off, int n, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    const uint32_t self = GM32(g, 0x01A557C0u);
    if (!self) return;
    const uint32_t target = GM32(g, GM32(g, self) + off);
    if (!target) return;
    uint8_t *sb = (uint8_t *)s;
    static const int regs[] = {GC_EAX, GC_ECX, GC_EDX, GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP};
    uint32_t saved[8];
    for (int i = 0; i < 8; i++) saved[i] = gc_rd32(sb + regs[i]);
    gc_wr32(g + sp, 0x0077366Eu);
    gc_wr32(g + sp + 4u, a0);
    gc_wr32(g + sp + 8u, a1);
    gc_wr32(g + sp + 12u, a2);
    if (n > 3) gc_wr32(g + sp + 16u, a3);
    gc_wr32(sb + GC_ESP, sp);
    gc_wr32(sb + GC_ECX, self);
    __remill_function_call(s, target, g);
    for (int i = 0; i < 8; i++) gc_wr32(sb + regs[i], saved[i]);
}
static inline uint32_t cg_data_hmod(const uint8_t *g) {
    const uint32_t p = GM32(g, 0x01AF0220u);
    if (!p) return 0;
    const uint32_t q = GM32(g, p);
    return q ? GM32(g, q) : 0;
}

/* Cached exports for Crazy Gadget Data_DLL (re-resolved whenever hmod or CurrentLandTable changes) */
static struct {
    uint32_t hmod, cur_lt;
    uint32_t lt22, lt22_uv, lt22_x, tl_uv, tl_x, m_1ti, m_2ti;
    /* Pre-indexed matching COL offsets in objLandTable0022 (speeds up 0x772850 from O(all COL) to O(matching COL)) */
    uint16_t match_idx[512];
    uint8_t match_kind[512]; /* 1 = 1ti, 2 = 2ti */
    uint32_t nmatch;
    int match_overflow;
} cg_c;

static void cg_ensure_exports(void *s, uint8_t *g) {
    const uint32_t hmod = cg_data_hmod(g);
    const uint32_t cur_lt = GM32(g, 0x019459DCu);
    if (hmod && hmod == cg_c.hmod && cur_lt == cg_c.cur_lt && cg_c.lt22) return;
    memset(&cg_c, 0, sizeof cg_c);
    cg_c.hmod = hmod; cg_c.cur_lt = cur_lt;
    if (!hmod) return;
    cg_c.lt22    = cg_gpa(s, g, hmod, 0x00901CC4u); /* objLandTable0022 */
    cg_c.lt22_uv = cg_gpa(s, g, hmod, 0x00901DA0u); /* objLandTable0022_uv */
    cg_c.lt22_x  = cg_gpa(s, g, hmod, 0x00901DB4u); /* objLandTable0022_x */
    cg_c.tl_uv   = cg_gpa(s, g, hmod, 0x00901CE4u); /* texlist_landtx22_uv */
    cg_c.tl_x    = cg_gpa(s, g, hmod, 0x00901CF8u); /* texlist_landtx22_x */
    cg_c.m_1ti   = cg_gpa(s, g, hmod, 0x00901DC8u); /* model_crazy_bk0607_nc_1ti */
    cg_c.m_2ti   = cg_gpa(s, g, hmod, 0x00901DE4u); /* model_crazy_bk0607_nc_2ti */
    if (cg_c.lt22) {
        const int16_t cnt = (int16_t)gc_rd16(g + cg_c.lt22);
        const uint32_t base = GM32(g, cg_c.lt22 + 0x10u);
        for (int32_t i = 0; i < cnt; i++) {
            const uint32_t col = base + (uint32_t)i * 0x20u;
            const uint32_t obj = GM32(g, col + 0x10u);
            if (!obj) continue;
            const uint32_t mdl = GM32(g, obj + 4u);
            uint8_t k = 0;
            if (mdl == cg_c.m_1ti) k = 1;
            else if (mdl == cg_c.m_2ti) k = 2;
            if (k) {
                if (cg_c.nmatch < 512u) { cg_c.match_idx[cg_c.nmatch] = (uint16_t)i; cg_c.match_kind[cg_c.nmatch] = k; cg_c.nmatch++; }
                else cg_c.match_overflow = 1;
            }
        }
    }
}

/* Native 0x771DD0 (BgCrazyGadget DisplaySub) */
static void cg_run_771dd0(ne_ctx *c, uint32_t esp, uint32_t task) {
    void *s = c->s; uint8_t *g = c->g;
    const uint32_t esp_save = gc_rd32((uint8_t *)s + GC_ESP);
    gc_wr32((uint8_t *)s + GC_ESP, esp);
    cg_n_1dd0++;
    cg_ensure_exports(s, g);
    const uint32_t d1 = GM32(g, task + 0x34u);
    const uint32_t mask = GM32(g, 0x01DD92A0u) ? GM32(g, 0x0174B06Cu) : GM32(g, 0x0174B068u);

    /* Part 1: objLandTable0022_uv */
    if (cg_c.lt22_uv && cg_c.tl_uv) {
        const int16_t cnt = (int16_t)gc_rd16(g + cg_c.lt22_uv);
        uint32_t col = GM32(g, cg_c.lt22_uv + 0x10u);
        uint32_t mtx = cg_push_mtx(g);
        const uint32_t texs = GM32(g, cg_c.tl_uv);
        uint32_t idx = (GM32(g, 0x0174B03Cu) >> 1) % 9u;
        if (idx >= 5u) idx = 9u - idx;
        const uint32_t tl_va = (esp - 0x60u) & ~0xFu;
        gc_wr32(g + tl_va, texs + idx * 12u);
        gc_wr32(g + tl_va + 4u, 1u);
        gc_wr32(g + GM32(g, 0x02670544u) + 0x20u, tl_va);
        cg_fog(s, g, 0);
        mtx = GM32(g, 0x01A557FCu);
        for (int32_t i = 0; i < cnt; i++, col += 0x20u) {
            const uint32_t blk = GM32(g, col + 0x18u);
            if (blk && !(blk & mask)) continue;
            const float z = cg_neg_view_z(g, mtx, cg_rdf(g + col), cg_rdf(g + col + 4u), cg_rdf(g + col + 8u));
            const float neg_r = -cg_rdf(g + col + 0x0Cu);
            if (!(z < 2000.0f) || !(neg_r < z)) continue;
            const uint32_t obj = GM32(g, col + 0x10u);
            cg_xform_obj(s, g, mtx, obj);
            gc_call_eax(s, 0x0042E6C0u, GM32(g, obj + 4u));
            mtx = cg_pop_push_mtx(g);
        }
        cg_fog(s, g, 1);
        cg_pop_mtx(g);
    }

    /* Part 2: 4 moving laser beams (0x9CACFC, stride 0x1C) */
    {
        const uint32_t fc = GM32(g, 0x0174B03Cu);
        const float t = (float)(fc % 300u) / 300.0f;
        const double base_off = 100.0 - (double)t * 200.0;
        uint32_t mtx = cg_push_mtx(g);
        gc_wr32(g + GM32(g, 0x02670544u) + 0x20u, 0x009C45D4u);
        const uint32_t beam_mdl = GM32(g, 0x009C4A88u);
        for (int k = 0; k < 4; k++) {
            const uint32_t p = 0x009CACFCu + (uint32_t)k * 0x1Cu;
            const float x0 = cg_rdf(g + p - 4u), y0 = cg_rdf(g + p), z0 = cg_rdf(g + p + 4u);
            const float x1 = cg_rdf(g + p + 8u), y1 = cg_rdf(g + p + 0x0Cu), z1 = cg_rdf(g + p + 0x10u);
            const uint32_t angy = GM32(g, p + 0x14u);
            const float mx = (x0 + x1) * 0.5f, my = (y0 + y1) * 0.5f, mz = (z0 + z1) * 0.5f;
            const float dir = angy ? 1.0f : -1.0f;
            const float dx = x1 - x0, dy = y1 - y0, dz = z1 - z0;
            const float d2 = dx * dx + dy * dy + dz * dz;
            const float len = ((double)d2 <= 0.02500000037252903 ? 0.0f : sqrtf(d2)) + 400.0f;
            float cur_x = (float)((double)dir * base_off - (double)len * 0.5);
            const float z_mid = cg_neg_view_z(g, mtx, mx, my, mz);
            if (!(-len < z_mid) || !(z_mid < 2000.0f)) continue;
            cg_translate(g, mtx, mx, my, mz);
            if (angy) { gc_regs r = { GC_SET_EBX, 0, 0, 0, mtx, 0, 0 }; gc_call(s, 0x004275B0u, &r, 1, &angy); }
            mtx = cg_push_mtx(g);
            if (len > 0.0f) {
                for (float acc = 0.0f; acc < len; acc += 200.0f, cur_x += 200.0f) {
                    cg_translate(g, mtx, cur_x, 0.0f, 0.0f);
                    gc_call_eax(s, 0x0042E6C0u, beam_mdl);
                    mtx = cg_pop_push_mtx(g);
                }
            }
            cg_pop_mtx(g);
            cg_pop_mtx(g);
            mtx = cg_push_mtx(g);
        }
        cg_pop_mtx(g);
    }

    /* Part 3: Skybox */
    if (GM32(g, 0x0174B068u) & 0x36C30u) {
        cg_fog(s, g, 0);
        gc_wr32(g + GM32(g, 0x02670544u) + 0x20u, 0x009C3700u);
        const uint32_t mtx = cg_push_mtx(g);
        const uint32_t cam = GM32(g, 0x01DD92B0u + GM32(g, 0x01DD92A0u) * 4u);
        if (cam) cg_translate(g, mtx, cg_rdf(g + cam), cg_rdf(g + cam + 4u), cg_rdf(g + cam + 8u));
        gc_call(s, 0x0042D340u, NULL, 0, NULL);
        const uint32_t a2[2] = { 0x009C459Cu, 0x0042D650u };
        gc_call(s, 0x0042EB30u, NULL, 2, a2);
        cg_pop_mtx(g);
        cg_fog(s, g, 1);
    }

    /* Part 4: objLandTable0022_x */
    cg_fog(s, g, 0);
    if (cg_c.lt22_x && cg_c.tl_x) {
        const uint32_t mask2 = GM32(g, 0x01DD92A0u) ? GM32(g, 0x0174B06Cu) : GM32(g, 0x0174B068u);
        const int16_t cnt = (int16_t)gc_rd16(g + cg_c.lt22_x);
        uint32_t col = GM32(g, cg_c.lt22_x + 0x10u);
        uint32_t mtx = cg_push_mtx(g);
        gc_wr32(g + GM32(g, 0x02670544u) + 0x20u, cg_c.tl_x);
        const uint16_t d1_t = d1 ? gc_rd16(g + d1 + 6u) : 0u;
        for (int32_t i = 0; i < cnt; i++, col += 0x20u) {
            const uint32_t blk = GM32(g, col + 0x18u);
            if (blk && !(blk & mask2)) continue;
            const float cx = cg_rdf(g + col), cy = cg_rdf(g + col + 4u), cz = cg_rdf(g + col + 8u);
            const float z = cg_neg_view_z(g, mtx, cx, cy, cz);
            const float neg_r = -cg_rdf(g + col + 0x0Cu);
            if (!(z < 2000.0f) || !(neg_r < z)) continue;
            const uint32_t obj = GM32(g, col + 0x10u);
            cg_xform_obj(s, g, mtx, obj);
            const int32_t phase = (int32_t)((double)(fabsf(cx) + fabsf(cy) + fabsf(cz)) * (-15.0));
            const int32_t ang = (int32_t)(uint32_t)d1_t * 0x320 - phase;
            const float alpha = sinf((float)(ang & 0xFFFF) * (6.2831853071795864769f / 65536.0f)) * 0.5f + 0.5f;
            const uint32_t ab = cg_f32bits(alpha);
            gc_regs rc = { GC_SET_EAX | GC_SET_EBX, 0xFF202020u, 0, 0, 0xFFFFFFFFu, 0, 0 };
            const uint32_t argb = gc_call(s, 0x00491D00u, &rc, 1, &ab);
            const uint32_t mdl = GM32(g, obj + 4u);
            const uint32_t vlist = GM32(g, mdl);
            if (argb != 0xFFFFFFFFu && vlist && (GM32(g, vlist) & 0xFFFFu) == 0x23u) {
                gc_regs rb = { GC_SET_EAX | GC_SET_EDX, argb, 0, vlist, 0, 0, 0 };
                gc_call(s, 0x006BB280u, &rb, 0, NULL);
                gc_wr32(g + mdl, 0x01DEFE20u);
                int skip = 0;
                if ((GM32(g, 0x025F02D8u) & 0x100u) && 0.0f < cg_rdf(g + mdl + 0x14u)) {
                    gc_regs rf = { GC_SET_ESI, 0, 0, 0, 0, mdl, 0 };
                    if (gc_call(s, 0x0042F640u, &rf, 0, NULL)) skip = 1;
                }
                if (!skip) {
                    gc_call(s, 0x0042D340u, NULL, 0, NULL);
                    gc_call1(s, 0x0042D500u, mdl);
                }
                gc_wr32(g + mdl, vlist);
            } else {
                gc_call_eax(s, 0x0042E6C0u, mdl);
            }
            mtx = cg_pop_push_mtx(g);
        }
        cg_pop_mtx(g);
    }
    gc_wr32((uint8_t *)s + GC_ESP, esp_save);
}

/* Native 0x772850 (BgCrazyGadget Delayed2): returns 1 if handled, 0 to fall back to guest */
static int cg_run_772850(ne_ctx *c, uint32_t esp, uint32_t task) {
    void *s = c->s; uint8_t *g = c->g;
    const uint32_t esp_save = gc_rd32((uint8_t *)s + GC_ESP);
    gc_wr32((uint8_t *)s + GC_ESP, esp);
    cg_n_2850++;
    cg_ensure_exports(s, g);
    cg_fog(s, g, 0);

    /* Part 1: 0x26 shadow/light quads when [0x174AFC3] != 0 */
    if (g[0x0174AFC3u]) {
        uint32_t mtx = cg_push_mtx(g);
        const uint32_t sm_va = (esp - 0x60u) & ~0xFu;
        for (uint32_t i = 0; i < 0x26u; i++) {
            mtx = GM32(g, 0x01A557FCu);
            if (mtx) {
                memset(g + mtx, 0, 0x30);
                cg_wrf(g + mtx + 0x00, 1.0f); cg_wrf(g + mtx + 0x14, 1.0f); cg_wrf(g + mtx + 0x28, 1.0f);
            }
            const uint32_t obj = GM32(g, 0x009CA8A8u + i * 0x1Cu);
            cg_xform_obj(s, g, mtx, obj);
            memset(g + sm_va, 0, 0x30);
            cg_wrf(g + sm_va + 0x00, cg_rdf(g + obj + 0x20u));
            cg_wrf(g + sm_va + 0x14, 1.0f);
            cg_wrf(g + sm_va + 0x28, cg_rdf(g + obj + 0x28u));
            gc_regs rm = { GC_SET_EAX | GC_SET_ECX | GC_SET_EDX, mtx, sm_va, mtx, 0, 0, 0 };
            gc_call(s, 0x00426E40u, &rm, 0, NULL);
            const uint32_t a3[3] = { 0u, 0x009CAD70u, 1u };
            gc_regs r7 = { GC_SET_EDX, 0, 0, 0x01AF020Cu, 0, 0, 0 };
            gc_call(s, 0x00497350u, &r7, 3, a3);
        }
        cg_pop_mtx(g);
    }

    /* Part 2: 4-step pulsing vertex colors on 0x9C6D9C / 0x9C786C chains */
    {
        const uint32_t fc = GM32(g, 0x0174B03Cu) % 152u;
        const int32_t q = (int32_t)(fc / 38u), rem = (int32_t)(fc % 38u);
        const int32_t active = 3 - q;
        uint32_t o1 = 0x009C6D9Cu, o2 = 0x009C786Cu;
        for (int32_t i = 0; i < 4; i++) {
            float t;
            if (i == active) {
                if (rem < 10) { float v = ((float)rem / 10.0f) * 2.0f; t = v > 1.0f ? 1.0f : v; }
                else t = 1.0f;
            } else if (i == ((active + 1) & 3) && rem < 10) {
                t = (float)(10 - rem) / 10.0f;
            } else {
                t = 0.0f;
            }
            const uint32_t tb = cg_f32bits(t);
            gc_regs rc = { GC_SET_EAX | GC_SET_EBX, 0xFF000000u, 0, 0, 0xFFFFFFFFu, 0, 0 };
            const uint32_t argb = gc_call(s, 0x00491D00u, &rc, 1, &tb);
            const uint32_t vl1 = GM32(g, GM32(g, o1 + 4u));
            const uint16_t n1 = gc_rd16(g + vl1 + 6u);
            for (uint32_t k = 0; k < n1; k++) gc_wr32(g + vl1 + 0x14u + k * 0x10u, argb);
            const uint32_t vl2 = GM32(g, GM32(g, o2 + 4u));
            const uint16_t n2 = gc_rd16(g + vl2 + 6u);
            for (uint32_t k = 0; k < n2; k++) gc_wr32(g + vl2 + 0x14u + k * 0x10u, argb);
            o1 = GM32(g, o1 + 0x30u);
            o2 = GM32(g, o2 + 0x30u);
        }
    }

    /* Part 3: objLandTable0022 matching model_crazy_bk0607_nc_1ti / _2ti (hoisted GetProcAddress + pre-indexed!) */
    if (cg_c.lt22) {
        gc_wr32(g + GM32(g, 0x02670544u) + 0x20u, 0x009C5EF0u);
        const uint32_t base = GM32(g, cg_c.lt22 + 0x10u);
        const uint32_t mask = GM32(g, 0x0174B068u);
        uint32_t mtx = cg_push_mtx(g);
        if (!cg_c.match_overflow) {
            for (uint32_t m = 0; m < cg_c.nmatch; m++) {
                const uint32_t col = base + (uint32_t)cg_c.match_idx[m] * 0x20u;
                if (!(GM32(g, col + 0x1Cu) & 0x80000000u)) continue;
                const uint32_t blk = GM32(g, col + 0x18u);
                if (blk && !(blk & mask)) continue;
                const uint32_t obj = GM32(g, col + 0x10u);
                const float z = cg_neg_view_z(g, mtx, cg_rdf(g + col), cg_rdf(g + col + 4u), cg_rdf(g + col + 8u));
                if (!(z > -50.0f) || !(z < 800.0f)) continue;
                cg_xform_obj(s, g, mtx, obj);
                gc_call(s, 0x0042D340u, NULL, 0, NULL);
                const uint32_t a2[2] = { cg_c.match_kind[m] == 1 ? 0x009C6D9Cu : 0x009C786Cu, 0x0042D650u };
                gc_call(s, 0x0042EB30u, NULL, 2, a2);
                mtx = cg_pop_push_mtx(g);
            }
        } else {
            const int16_t cnt = (int16_t)gc_rd16(g + cg_c.lt22);
            for (int32_t i = 0; i < cnt; i++) {
                const uint32_t col = base + (uint32_t)i * 0x20u;
                if (!(GM32(g, col + 0x1Cu) & 0x80000000u)) continue;
                const uint32_t blk = GM32(g, col + 0x18u);
                if (blk && !(blk & mask)) continue;
                const uint32_t obj = GM32(g, col + 0x10u);
                const uint32_t mdl = GM32(g, obj + 4u);
                uint32_t draw_obj = 0;
                if (mdl == cg_c.m_1ti) draw_obj = 0x009C6D9Cu;
                else if (mdl == cg_c.m_2ti) draw_obj = 0x009C786Cu;
                else continue;
                const float z = cg_neg_view_z(g, mtx, cg_rdf(g + col), cg_rdf(g + col + 4u), cg_rdf(g + col + 8u));
                if (!(z > -50.0f) || !(z < 800.0f)) continue;
                cg_xform_obj(s, g, mtx, obj);
                gc_call(s, 0x0042D340u, NULL, 0, NULL);
                const uint32_t a2[2] = { draw_obj, 0x0042D650u };
                gc_call(s, 0x0042EB30u, NULL, 2, a2);
                mtx = cg_pop_push_mtx(g);
            }
        }
        cg_pop_mtx(g);
    }

    /* Part 4: 22 animated texture panels (0x9CADE0 / 0x9CAD88) */
    {
        const uint16_t tid = (uint16_t)((GM32(g, 0x0174B03Cu) >> 1) % 13u);
        gc_wr32(g + GM32(g, 0x02670544u) + 0x20u, 0x009C4B64u);
        uint32_t mtx = cg_push_mtx(g);
        const uint32_t mask = GM32(g, 0x0174B068u);
        const float far_z = cg_rdf(g + 0x01650F3Cu);
        for (uint32_t off = 0; off < 0x58u; off += 4u) {
            if (!(GM32(g, 0x009CADE0u + off) & mask)) continue;
            const uint32_t obj = GM32(g, 0x009CAD88u + off);
            const uint32_t mdl = GM32(g, obj + 4u);
            const uint32_t plist = GM32(g, mdl + 4u);
            gc_wr16(g + plist + 0x0Eu, (uint16_t)((gc_rd16(g + plist + 0x0Eu) & 0xC000u) | tid));
            cg_xform_obj(s, g, mtx, obj);
            const float z = cg_neg_view_z(g, mtx, cg_rdf(g + mdl + 8u), cg_rdf(g + mdl + 0x0Cu), cg_rdf(g + mdl + 0x10u));
            if (z > -1000.0f && z < far_z) {
                gc_call_eax(s, 0x0042E6C0u, mdl);
                mtx = GM32(g, 0x01A557FCu);
            }
            mtx = cg_pop_push_mtx(g);
        }
        cg_pop_mtx(g);
    }

    /* Part 5: gravity-switch glowing aura disk when task+0x4C && [0x1DEA6C0] != 0 */
    {
        const uint32_t gsw = GM32(g, task + 0x4Cu);
        if (gsw && GM32(g, 0x01DEA6C0u)) {
            float gx = cg_rdf(g + gsw + 0u), gy = cg_rdf(g + gsw + 4u), gz = cg_rdf(g + gsw + 8u);
            const uint32_t kind = GM32(g, gsw + 0x0Cu);
            float u_base = 0.0f, v_base = 0.0f;
            if (kind <= 1u) { gx = cg_rdf(g + gsw + 0x1Cu); u_base = gy; v_base = gz; }
            else if (kind <= 3u) { gy = cg_rdf(g + gsw + 0x1Cu); u_base = gx; v_base = gz; }
            else if (kind <= 5u) { gz = cg_rdf(g + gsw + 0x1Cu); u_base = gx; v_base = gy; }
            const uint32_t d1 = GM32(g, task + 0x34u);
            int32_t ia = (int32_t)((double)cg_rdf(g + d1 + 0x20u) * 255.0);
            if (ia > 255) ia = 255; else if (ia < 0) ia = 0;
            const uint32_t col_base = ((uint32_t)ia << 24) | 0x00FFFFFFu;
            uint32_t tex_idx = 0u;
            if ((double)gx > -3960.0 && (double)gx < -3700.0 && gy > -17.0f && gy < 587.0f && gz > -1485.0f && gz < -1225.0f)
                tex_idx = 1u;
            const uint32_t rot_z = GM32(g, gsw + 0x18u), rot_x = GM32(g, gsw + 0x14u);
            gc_regs rc0 = { GC_SET_EAX | GC_SET_ECX, col_base, 0xFFFFFFFFu, 0, 0, 0, 0 };
            const uint32_t c0 = gc_call(s, 0x00491E70u, &rc0, 0, NULL);
            gc_regs rc1 = { GC_SET_EAX | GC_SET_ECX, col_base, 0x10FFFFFFu, 0, 0, 0, 0 };
            const uint32_t c1 = gc_call(s, 0x00491E70u, &rc1, 0, NULL);
            const float u0 = (float)((double)u_base * 0.20000000298023224);
            const float v0 = (float)((double)v_base * 0.20000000298023224);
            const uint32_t vbuf = (esp - 0xA80u) & ~0xFu;
            const uint32_t mat44 = vbuf - 0x60u;
            const uint32_t tmpf = mat44 - 0x20u;
            const uint32_t call_sp = tmpf - 0x40u;
            gc_wr32((uint8_t *)s + GC_ESP, call_sp);
            float px = 0.0f, pz = 9.0f;
            float pu = (float)((double)(px + u_base) * 0.20000000298023224);
            float pv = (float)((double)(pz + v_base) * 0.20000000298023224);
            for (uint32_t k = 0; k < 32u; k++) {
                uint8_t *v0p = g + vbuf + (k * 3u) * 24u;
                cg_wrf(v0p + 0, 0.0f); cg_wrf(v0p + 4, 0.0f); cg_wrf(v0p + 8, 0.0f);
                cg_wrf(v0p + 12, u0); cg_wrf(v0p + 16, v0); gc_wr32(v0p + 20, c0);
                uint8_t *v1p = v0p + 24u;
                cg_wrf(v1p + 0, px); cg_wrf(v1p + 4, 0.0f); cg_wrf(v1p + 8, pz);
                cg_wrf(v1p + 12, pu); cg_wrf(v1p + 16, pv); gc_wr32(v1p + 20, c1);
                const float rad = (float)(((k + 1u) * 0x800u) & 0xFFFFu) * (6.2831853071795864769f / 65536.0f);
                px = (float)((double)(sinf(rad) * 0.8999999761581421f) * 9.0);
                pz = (float)((double)cosf(rad) * 9.0);
                pu = (float)((double)(px + u_base) * 0.20000000298023224);
                pv = (float)((double)(pz + v_base) * 0.20000000298023224);
                uint8_t *v2p = v1p + 24u;
                cg_wrf(v2p + 0, px); cg_wrf(v2p + 4, 0.0f); cg_wrf(v2p + 8, pz);
                cg_wrf(v2p + 12, pu); cg_wrf(v2p + 16, pv); gc_wr32(v2p + 20, c1);
            }
            {
                uint8_t *vl = g + vbuf + 96u * 24u;
                cg_wrf(vl + 0, 0.0f); cg_wrf(vl + 4, 0.0f); cg_wrf(vl + 8, 0.0f);
                cg_wrf(vl + 12, u0); cg_wrf(vl + 16, v0); gc_wr32(vl + 20, c0);
            }
            const uint32_t P = GM32(g, 0x02670544u);
            gc_wr32(g + 0x025F02D8u, GM32(g, 0x025F02D8u) | 0x2400u);
            gc_wr32(g + P + 0x0Cu, (GM32(g, P + 0x0Cu) & 0x03FFFFFFu) | 0x84000000u);
            gc_wr32(g + P + 0x20u, 0x009C78F4u);
            const uint32_t mtx = cg_push_mtx(g);
            cg_translate(g, mtx, gx + cg_rdf(g + 0x01DE94A0u), gy + cg_rdf(g + 0x01DE94A4u), gz + cg_rdf(g + 0x01DE94A8u));
            if (rot_z) { gc_regs r = { GC_SET_EBX, 0, 0, 0, mtx, 0, 0 }; gc_call(s, 0x00427680u, &r, 1, &rot_z); }
            if (rot_x) { gc_regs r = { GC_SET_EBX, 0, 0, 0, mtx, 0, 0 }; gc_call(s, 0x004274E0u, &r, 1, &rot_x); }
            gc_wr32(g + P + 0x0Cu, (GM32(g, P + 0x0Cu) & 0xFFFE7FFFu) | 0x60000u);
            const uint32_t tl = GM32(g, GM32(g, P + 0x20u));
            const uint32_t tex = GM32(g, tl + tex_idx * 12u + 8u);
            const uint32_t tc = GM32(g, tex + 0x0Cu);
            gc_wr32(g + P + 0x08u, tc + 4u);
            gc_wr32(g + P + 0x28u, tex_idx);
            gc_wr32(g + P + 0x14u, GM32(g, tc));
            if (mtx) {
                const uint8_t *m = g + mtx;
                uint8_t *o = g + mat44;
                cg_wrf(o + 0x00, cg_rdf(m + 0x00)); cg_wrf(o + 0x04, cg_rdf(m + 0x10)); cg_wrf(o + 0x08, cg_rdf(m + 0x20)); cg_wrf(o + 0x0C, 0.0f);
                cg_wrf(o + 0x10, cg_rdf(m + 0x04)); cg_wrf(o + 0x14, cg_rdf(m + 0x14)); cg_wrf(o + 0x18, cg_rdf(m + 0x24)); cg_wrf(o + 0x1C, 0.0f);
                cg_wrf(o + 0x20, cg_rdf(m + 0x08)); cg_wrf(o + 0x24, cg_rdf(m + 0x18)); cg_wrf(o + 0x28, cg_rdf(m + 0x28)); cg_wrf(o + 0x2C, 0.0f);
                cg_wrf(o + 0x30, cg_rdf(m + 0x0C)); cg_wrf(o + 0x34, cg_rdf(m + 0x1C)); cg_wrf(o + 0x38, cg_rdf(m + 0x2C)); cg_wrf(o + 0x3C, 1.0f);
            }
            memcpy(g + 0x01AF1160u, g + mat44, 64);
            { const uint32_t a1 = GM32(g, 0x01A557BCu); gc_regs r = { GC_SET_EAX, mat44, 0, 0, 0, 0, 0 }; gc_call(s, 0x00424350u, &r, 1, &a1); }
            gc_call_eax(s, 0x0041B1F0u, 1u);
            gc_call(s, 0x004293B0u, NULL, 0, NULL);
            gc_wr32(g + 0x0174F7E8u, GM32(g, 0x0174F7FCu));
            gc_call(s, 0x00429330u, NULL, 0, NULL);
            cg_wrf(g + tmpf, 0.0f);
            cg_comN(s, g, call_sp, 0xF8u, 4, 1u, 0u, tmpf, 1u);
            { const uint32_t A = GM32(g, 0x01A557BCu); gc_wr32(g + A + 0x5E8u, 0u); cg_comN(s, g, call_sp, 0xF0u, 3, 0u, 0xA0u, A + 0x3E8u, 0u); }
            gc_call(s, 0x004291B0u, NULL, 0, NULL);
            cg_wrf(g + tmpf, 1.0f);
            cg_comN(s, g, call_sp, 0xF8u, 4, 0u, 0x9Bu, tmpf, 1u);
            { gc_regs r = { GC_SET_EAX | GC_SET_ECX | GC_SET_EDX, 4u, 0x3Cu, 0u, 0, 0, 0 }; gc_call(s, 0x0041FC30u, &r, 0, NULL); }
            { gc_regs r = { GC_SET_EAX | GC_SET_ECX, vbuf, 0x61u, 0, 0, 0, 0 }; gc_call(s, 0x00781370u, &r, 0, NULL); }
            cg_pop_mtx(g);
            gc_wr32(g + 0x025F02D8u, GM32(g, 0x025F02D8u) & ~0x2400u);
            { uint32_t f = (GM32(g, P + 0x0Cu) & 0xFFF9FFFFu) | 0x18000u; f = (f & 0x03FFFFFFu) | 0x94000000u; gc_wr32(g + P + 0x0Cu, f); }
            gc_wr32((uint8_t *)s + GC_ESP, esp);
        }
    }

    cg_fog(s, g, 1);
    gc_wr32((uint8_t *)s + GC_ESP, esp_save);
    return 1;
}

/* Wave 7: Native Crazy Gadget E CHAOS liquid blobs (0x50A9C0/0x50AB50 DispSub + 0x50ACE0/0x50AF10 MainSub) */
static inline void cg_rot_y(uint8_t *g, uint32_t mtx, int32_t bams) {
    const float a = (float)(bams & 0xFFFF) * (6.2831853071795864769f / 65536.0f);
    const float s = sinf(a), c = cosf(a);
    uint8_t *m = g + mtx;
    for (int r = 0; r < 3; r++) {
        const float m0 = cg_rdf(m + r * 16), m2 = cg_rdf(m + r * 16 + 8);
        cg_wrf(m + r * 16,     m0 * c - m2 * s);
        cg_wrf(m + r * 16 + 8, m0 * s + m2 * c);
    }
}
static inline void cg_rot_x(uint8_t *g, uint32_t mtx, int32_t bams) {
    const float a = (float)(bams & 0xFFFF) * (6.2831853071795864769f / 65536.0f);
    const float s = sinf(a), c = cosf(a);
    uint8_t *m = g + mtx;
    for (int r = 0; r < 3; r++) {
        const float m1 = cg_rdf(m + r * 16 + 4), m2 = cg_rdf(m + r * 16 + 8);
        cg_wrf(m + r * 16 + 4,  m1 * c + m2 * s);
        cg_wrf(m + r * 16 + 8, -m1 * s + m2 * c);
    }
}
static inline int cg_sphere_culled(const uint8_t *g, uint32_t mtx, uint32_t mdl) {
    if (!(GM32(g, 0x025F02D8u) & 0x100u)) return 0;
    const float r = cg_rdf(g + mdl + 0x14u);
    if (!(r > 0.0f)) return 0;
    const float cx = cg_rdf(g + mdl + 0x08u), cy = cg_rdf(g + mdl + 0x0Cu), cz = cg_rdf(g + mdl + 0x10u);
    const uint8_t *m = g + mtx;
    const float vz = cg_rdf(m + 0x20) * cx + cg_rdf(m + 0x24) * cy + cg_rdf(m + 0x28) * cz + cg_rdf(m + 0x2C);
    const float d = r - vz;
    if (cg_rdf(g + 0x02670564u) >= d) return 1;
    if (-vz - r > cg_rdf(g + 0x02670560u)) return 1;
    const float vx = cg_rdf(m + 0x00) * cx + cg_rdf(m + 0x04) * cy + cg_rdf(m + 0x08) * cz + cg_rdf(m + 0x0C);
    const float k0 = cg_rdf(g + 0x02670300u);
    if ((vx - r) * k0 > cg_rdf(g + 0x02670568u) * d) return 1;
    if (cg_rdf(g + 0x0267056Cu) * d > k0 * (vx + r)) return 1;
    const float vy = cg_rdf(m + 0x10) * cx + cg_rdf(m + 0x14) * cy + cg_rdf(m + 0x18) * cz + cg_rdf(m + 0x1C);
    const float k4 = cg_rdf(g + 0x02670304u);
    if (cg_rdf(g + 0x02670570u) * d < (vy + r) * k4) return 1;
    if ((vy - r) * k4 < d * cg_rdf(g + 0x02670574u)) return 1;
    return 0;
}
static inline void cg_wr16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2); }
typedef struct { uint32_t mdl, patch_va; uint16_t tid; uint8_t is_hit; float m[12]; } cg_ec_ent;
static cg_ec_ent cg_ec_q[128];
static uint32_t cg_ec_n;
static void cg_ec_flush(void *s, uint8_t *g, uint32_t mtx) {
    if (!cg_ec_n) return;
    /* Insertion sort by (mdl, tid) so patch_va only mutates once per distinct texture frame (<=7 vs 85) */
    for (uint32_t i = 1; i < cg_ec_n; i++) {
        cg_ec_ent key = cg_ec_q[i];
        uint32_t j = i;
        while (j > 0 && (cg_ec_q[j - 1].mdl > key.mdl || (cg_ec_q[j - 1].mdl == key.mdl && cg_ec_q[j - 1].tid > key.tid))) {
            cg_ec_q[j] = cg_ec_q[j - 1];
            j--;
        }
        cg_ec_q[j] = key;
    }
    uint32_t cur_patch = 0; uint16_t cur_tid = 0xFFFFu;
    for (uint32_t i = 0; i < cg_ec_n; i++) {
        const cg_ec_ent *e = &cg_ec_q[i];
        memcpy(g + mtx, e->m, 48);
        if (e->patch_va != cur_patch || e->tid != cur_tid) {
            const uint16_t old_w = gc_rd16(g + e->patch_va);
            const uint16_t new_w = (uint16_t)((old_w & 0xC000u) | (e->tid & 0x3FFFu));
            if (new_w != old_w) cg_wr16(g + e->patch_va, new_w);
            cur_patch = e->patch_va; cur_tid = e->tid;
        }
        gc_call_eax(s, 0x0042E6C0u, e->mdl);
        if (e->is_hit && i + 1u < cg_ec_n) {
            gc_regs r9 = { GC_SET_EAX, 9u, 0, 0, 0, 0, 0 };
            gc_call(s, 0x00487060u, &r9, 0, NULL);
        }
    }
    cg_ec_n = 0;
}
static void cg_run_echaos_disp(ne_ctx *c, uint32_t esp, uint32_t task, uint32_t target) {
    void *s = c->s; uint8_t *g = c->g;
    const uint32_t esp_save = gc_rd32((uint8_t *)s + GC_ESP);
    gc_wr32((uint8_t *)s + GC_ESP, esp);
    const uint32_t parent = GM32(g, task + 0x08u);
    const uint32_t ew = GM32(g, task + 0x40u);
    const uint32_t first_child = GM32(g, parent + 0x0Cu);
    const int is_first = (first_child == task) || (GM32(g, GM32(g, task + 0x04u) + 0x14u) != target);
    uint32_t mtx;
    if (is_first) {
        cg_ec_n = 0;
        gc_regs r9 = { GC_SET_EAX, 9u, 0, 0, 0, 0, 0 };
        gc_call(s, 0x00487060u, &r9, 0, NULL);
        gc_wr32(g + GM32(g, 0x02670544u) + 0x20u, 0x0146E374u);
        mtx = cg_push_mtx(g);
    } else {
        mtx = GM32(g, 0x01A557FCu);
    }
    cg_translate(g, mtx, cg_rdf(g + ew + 0x0Cu), cg_rdf(g + ew + 0x10u), cg_rdf(g + ew + 0x14u));
    const int32_t ry = (int32_t)GM32(g, ew + 0x1Cu), rx = (int32_t)GM32(g, ew + 0x18u);
    if (ry) cg_rot_y(g, mtx, ry);
    if (rx) cg_rot_x(g, mtx, rx);

    const uint32_t d1 = GM32(g, task + 0x34u);
    const int is_hit = (g[d1 + 3u] != 0u);
    const uint32_t mdl = is_hit ? 0x01484F6Cu : (target == 0x50A9C0u ? 0x01483F6Cu : 0x014847D4u);
    if (!cg_sphere_culled(g, mtx, mdl)) {
        const uint16_t tid = (uint16_t)(((int16_t)gc_rd16(g + ew) >> 1) + 4);
        const uint32_t patch_va = is_hit ? 0x01484A06u : (target == 0x50A9C0u ? 0x01483922u : 0x0148417Au);
        if (cg_ec_n < 128u) {
            cg_ec_ent *e = &cg_ec_q[cg_ec_n++];
            e->mdl = mdl; e->patch_va = patch_va; e->tid = tid; e->is_hit = (uint8_t)is_hit;
            memcpy(e->m, g + mtx, 48);
        } else {
            const uint16_t old_w = gc_rd16(g + patch_va);
            const uint16_t new_w = (uint16_t)((old_w & 0xC000u) | (tid & 0x3FFFu));
            if (new_w != old_w) cg_wr16(g + patch_va, new_w);
            gc_call_eax(s, 0x0042E6C0u, mdl);
        }
    }
    mtx = cg_pop_push_mtx(g);

    const int is_last = (GM32(g, first_child + 0x04u) == task) || (GM32(g, GM32(g, task + 0x00u) + 0x14u) != target);
    if (is_last) {
        cg_ec_flush(s, g, mtx);
        gc_regs rl = { GC_SET_EAX, (uint32_t)(int32_t)(int8_t)g[0x01DE4400u], 0, 0, 0, 0, 0 };
        gc_call(s, 0x00487060u, &rl, 0, NULL);
        cg_pop_mtx(g);
    }
    gc_wr32((uint8_t *)s + GC_ESP, esp_save);
}
static void cg_echaos_guest(ne_ctx *c, uint32_t esp, uint32_t task, uint32_t target) {
    uint8_t *s = (uint8_t *)c->s, *g = c->g;
    gc_wr32(g + esp - 4u, task); gc_wr32(g + esp - 8u, 0x470CE2u);
    gc_wr32(s + GC_ESP, esp - 8u); gc_wr32(s + GC_ESI, task);
    __remill_function_call(s, target, g);
}
static void cg_run_50ace0(ne_ctx *c, uint32_t esp, uint32_t task) {
    void *s = c->s; uint8_t *g = c->g;
    const uint32_t parent = GM32(g, task + 0x08u);
    const uint32_t d1 = GM32(g, task + 0x34u);
    const uint32_t ew = GM32(g, task + 0x40u);
    const uint32_t pd1 = GM32(g, parent + 0x34u);
    if ((g[d1 + 4u] & 4u) || g[pd1] == 0x0Au) { cg_echaos_guest(c, esp, task, 0x50ACE0u); return; }
    if (g[0x0174AFF7u] == 0u) {
        int16_t anim = (int16_t)(gc_rd16(g + ew) + 1u);
        if (anim > 12) anim = 0;
        cg_wr16(g + ew, (uint16_t)anim);
        float px = cg_rdf(g + d1 + 0x14u) + cg_rdf(g + ew + 0x3Cu);
        float py = cg_rdf(g + d1 + 0x18u) + cg_rdf(g + ew + 0x40u);
        float pz = cg_rdf(g + d1 + 0x1Cu) + cg_rdf(g + ew + 0x44u);
        cg_wrf(g + d1 + 0x14u, px); cg_wrf(g + d1 + 0x18u, py); cg_wrf(g + d1 + 0x1Cu, pz);
        const float floor_y = (float)((double)cg_rdf(g + GM32(g, parent + 0x38u) + 0x5Cu) + 6.0);
        if (py <= floor_y) {
            py = floor_y;
            cg_wrf(g + d1 + 0x18u, py);
            cg_wrf(g + ew + 0x40u, 0.0f);
            const float vx = cg_rdf(g + ew + 0x3Cu), vz = cg_rdf(g + ew + 0x44u);
            const float len = sqrtf(vx * vx + vz * vz);
            if (len > 0.0f) { cg_wrf(g + ew + 0x3Cu, (vx / len) * 0.35f); cg_wrf(g + ew + 0x44u, (vz / len) * 0.35f); }
            else { cg_wrf(g + ew + 0x3Cu, 0.0f); cg_wrf(g + ew + 0x44u, 0.0f); }
            gc_wr32(g + task + 0x10u, 0x0050AF10u);
        } else {
            float vy = (float)((double)cg_rdf(g + ew + 0x40u) - 0.07999999821186066);
            if (vy < -2.0f) vy = -2.0f;
            cg_wrf(g + ew + 0x40u, vy);
        }
        const uint32_t pew = GM32(g, parent + 0x40u);
        const float minX = cg_rdf(g + pew + 4u), maxX = cg_rdf(g + pew + 8u);
        const float minZ = cg_rdf(g + pew + 0x0Cu), maxZ = cg_rdf(g + pew + 0x10u);
        if (px < minX) px = minX; else if (px > maxX) px = maxX;
        if (pz < minZ) pz = minZ; else if (pz > maxZ) pz = maxZ;
        cg_wrf(g + d1 + 0x14u, px); cg_wrf(g + d1 + 0x1Cu, pz);
        cg_wrf(g + ew + 0x0Cu, px);
        cg_wrf(g + ew + 0x10u, (float)((double)py - 6.0));
        cg_wrf(g + ew + 0x14u, pz);
        gc_wr32(g + ew + 0x1Cu, GM32(g, d1 + 0x0Cu));
    }
    const uint32_t esp_save = gc_rd32((uint8_t *)s + GC_ESP);
    gc_wr32((uint8_t *)s + GC_ESP, esp);
    gc_regs r = { GC_SET_ESI, 0, 0, 0, 0, task, 0 };
    gc_call(s, 0x0047E750u, &r, 0, NULL);
    gc_wr32((uint8_t *)s + GC_ESP, esp_save);
}
static void cg_run_50af10(ne_ctx *c, uint32_t esp, uint32_t task) {
    void *s = c->s; uint8_t *g = c->g;
    const uint32_t parent = GM32(g, task + 0x08u);
    const uint32_t d1 = GM32(g, task + 0x34u);
    const uint32_t ew = GM32(g, task + 0x40u);
    const uint32_t pd1 = GM32(g, parent + 0x34u);
    if ((g[d1 + 4u] & 4u) || g[pd1] == 0x0Au) { cg_echaos_guest(c, esp, task, 0x50AF10u); return; }
    if (g[0x0174AFF7u] == 0u) {
        const float mt_prev = cg_rdf(g + ew + 0x4Cu);
        const float mt = (float)((double)mt_prev + 0.20000000298023224);
        if (mt >= 8.0f) { cg_echaos_guest(c, esp, task, 0x50AF10u); return; }   /* rare retarget/lunge once every 40 ticks */
        int16_t anim = (int16_t)(gc_rd16(g + ew) + 1u);
        if (anim > 12) anim = 0;
        cg_wr16(g + ew, (uint16_t)anim);
        if (mt_prev < 6.0f) {
            cg_wrf(g + d1 + 0x14u, cg_rdf(g + d1 + 0x14u) + cg_rdf(g + ew + 0x3Cu));
            cg_wrf(g + d1 + 0x18u, cg_rdf(g + d1 + 0x18u) + cg_rdf(g + ew + 0x40u));
            cg_wrf(g + d1 + 0x1Cu, cg_rdf(g + d1 + 0x1Cu) + cg_rdf(g + ew + 0x44u));
        } else {
            int32_t cur = (int32_t)GM32(g, d1 + 0x0Cu), tgt = (int32_t)GM32(g, ew + 0x48u);
            int16_t diff = (int16_t)(tgt - cur);
            if (diff > 0x300) cur += 0x300; else if (diff < -0x300) cur -= 0x300; else cur = tgt;
            gc_wr32(g + d1 + 0x0Cu, (uint32_t)cur);
            const float rad = (float)(cur & 0xFFFF) * (6.2831853071795864769f / 65536.0f);
            cg_wrf(g + ew + 0x3Cu, sinf(rad) * 0.35f);
            cg_wrf(g + ew + 0x44u, cosf(rad) * 0.35f);
        }
        cg_wrf(g + ew + 0x4Cu, mt);
        int32_t rx = (int32_t)GM32(g, ew + 0x18u);
        if (mt > 6.0f) rx += 0x100;
        else if (mt > 2.0f) rx -= 0x80;
        else rx = 0;
        gc_wr32(g + ew + 0x18u, (uint32_t)rx);
        const uint32_t pew = GM32(g, parent + 0x40u);
        float px = cg_rdf(g + d1 + 0x14u), py = cg_rdf(g + d1 + 0x18u), pz = cg_rdf(g + d1 + 0x1Cu);
        const float minX = cg_rdf(g + pew + 4u), maxX = cg_rdf(g + pew + 8u);
        const float minZ = cg_rdf(g + pew + 0x0Cu), maxZ = cg_rdf(g + pew + 0x10u);
        if (px < minX) px = minX; else if (px > maxX) px = maxX;
        if (pz < minZ) pz = minZ; else if (pz > maxZ) pz = maxZ;
        cg_wrf(g + d1 + 0x14u, px); cg_wrf(g + d1 + 0x1Cu, pz);
        cg_wrf(g + ew + 0x0Cu, px);
        cg_wrf(g + ew + 0x10u, (float)((double)py - 6.0));
        cg_wrf(g + ew + 0x14u, pz);
        gc_wr32(g + ew + 0x1Cu, GM32(g, d1 + 0x0Cu));
    }
    const uint32_t esp_save = gc_rd32((uint8_t *)s + GC_ESP);
    gc_wr32((uint8_t *)s + GC_ESP, esp);
    gc_regs r = { GC_SET_ESI, 0, 0, 0, 0, task, 0 };
    gc_call(s, 0x0047E750u, &r, 0, NULL);
    gc_wr32((uint8_t *)s + GC_ESP, esp_save);
}
#endif
