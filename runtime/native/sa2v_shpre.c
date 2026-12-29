/* sa2v_shpre.c: sh_pre (hunt-sh 2026-12-11, docs/HUNT_SH_LEVERS_20261210.md s.8): an exact skip of object display callbacks that would
 * draw nothing, taken BEFORE the callback (display walk disp_cb, sa2v_ne.c), with the callback's lasting writes replayed.
 *
 * v1 families (shapes VERIFIED from the disassembly of the unpacked exe, s.8.3):
 *   0x636FD0  push, T(Data1 pos), 3 rotations, T(0,0,task+4C), push; part A / B each drawn only when 0x6BB550 (squared distance of
 *             Data2+54 / Data2+60 to the player [[1DD92B0 + 4 [1DD92A0]]] <= [E0493C]) passes. Skip when both gates fail (margin 1e-5 rel).
 *             Lasting: texlist [ctx+20] = E7CE54 (written first); matrix slots top+30 / top+60 = scratch above the restored top.
 *   0x6E7340  texlist B11D48, push, T(P), Ry(Data1+C), flags |= 2400, 0x42E6C0(B11ECC), flags &= ~2400, pop. Skip when 0x42F640 culls for
 *             certain (flag 0x100 set, [8AF004] = 0, radius > 0, cu_key0 so 0x421320 is a pure read). Lasting: texlist, flags &= ~2400,
 *             [1A55844] = 0 (0x42E6C0 writes 1 then 0).
 *   0x638440  byte Data1+3 = 0 -> ret (no write). Else texlist E75FF8, push, T, Ry, flags |= 2400, 0x4932C0(E76708), flags &= ~2400, pop.
 *   0x6377E0  byte Data1+3 = 0 -> ret. Else e = [[task+38]] + 2C ftol(Data1+20); texlist = [e+4]; model = [[e+8]+4]; push, T, Ry, or, 0x4932C0, and, pop.
 *   0x638980  push, T, Ry; k = ((v>>4)&F)%3, k1 = (k + (v&F)%3)%3 (v = Data1+8); texlist = [E735D4+4 k1]; model = [[E73F1C+4 k]+4];
 *             flags |= 2400, 0x4932C0, flags &= ~2400, pop.
 *   0x4932C0: see chunk_culled (the 0x42B400 early-out, or with the deferred translucent list on, the 0x4926D0 sphere test before any write).
 *   Past those 0x42B5A0 writes matrix caches / resets the material cache and the opaque deferred path runs the shadow-light selection: not skipped.
 * Centre bound: the callbacks apply only rotations after T(P), so the model centre c lands at P + R c with |R c| = |c|: view-space
 * centre = base . P +- |base row| (|c| (1 + 1e-4)) + 1e-5 rounding margins (sh_cull's sc_pre with the real |c| slack). Any NaN / inf,
 * matrix stack without room for the callback's pushes, or a precondition not met -> the stock callback runs.
 * run.cfg / ab_live sh_pre: 0 off (default), 1 on, 2 verify (prediction, then the stock call: bad = predicted skip but the front-end
 * draw count moved, or a lasting word differs from the replay; SHPRE line at shutdown). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

typedef uint8_t u8;
static inline uint32_t rd32(const u8 *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline void wr32(u8 *p, uint32_t v) { memcpy(p, &v, 4); }
static inline float ldf(const u8 *p) { float v; memcpy(&v, p, 4); return v; }

#define A_MSTOP  0x01A557FCu
#define A_MSLIM  0x02670588u
#define A_MSBASE 0x0267053Cu
#define A_CTX    0x02670544u
#define A_FLAGS  0x025F02D8u
#define A_DEFER  0x01A5A3D0u
#define A_1844   0x01A55844u

int sa2v_sh_pre;
uint32_t sa2v_d3d9_nce_draw_count(void) __attribute__((weak));

enum { F_636FD0, F_6E7340, F_638440, F_6377E0, F_638980, F_640730, F_6475A0, F_6458A0, F_569B80, F_6BF610, F_48A390, F_48A4F0,
       F_658050, F_657F60, F_65CC00, F_65AF90, F_65C2A0, F_6CE100, F_5B4090,
       F_4D8910, F_4D9AD0, F_4DA260, F_4D6B10, F_4AFBD0, F_4B24B0, F_6414D0, NF };
static const uint32_t fva[NF] = { 0x636FD0u, 0x6E7340u, 0x638440u, 0x6377E0u, 0x638980u, 0x640730u, 0x6475A0u, 0x6458A0u, 0x569B80u, 0x6BF610u, 0x48A390u, 0x48A4F0u,
                                  0x658050u, 0x657F60u, 0x65CC00u, 0x65AF90u, 0x65C2A0u, 0x6CE100u, 0x5B4090u,
                                  0x4D8910u, 0x4D9AD0u, 0x4DA260u, 0x4D6B10u, 0x4AFBD0u, 0x4B24B0u, 0x6414D0u };
static uint64_t st_calls[NF], st_skip[NF], st_v[NF], st_vpred[NF], st_vbad[NF], st_vnodraw[NF], st_vmiss[NF];

static inline int finf(float v) { uint32_t u; memcpy(&u, &v, 4); return (u & 0x7FFFFFFFu) < 0x5D5E0B6Bu; }
static inline void pmulf(float a, float lo, float hi, float *o_lo, float *o_hi) { const float x = a * lo, y = a * hi; *o_lo = x < y ? x : y; *o_hi = x < y ? y : x; }
static inline int cu_key0(const u8 *g) { const uint32_t head = rd32(g + 0x01AF10FCu); if (!head) return 0; const uint32_t lm = rd32(g + head); return lm && lm != head && !g[lm + 0x11u] && rd32(g + lm + 0x0Cu) == 0u; }

/* 1 = the six plane tests of 0x42F640 / 0x42B400 reject a sphere of radius rf whose model-space centre lies within cn of the world point P,
 * under the matrix base (3 rows of 4 floats) for certain (every value in the bounds fails one test, with conservative float margin) */
static inline int sh_eq48(const void *a_, const void *b_) {
    typedef uint32_t __attribute__((may_alias, aligned(1))) sh_u32u;
    const sh_u32u *a = (const sh_u32u *)a_, *b = (const sh_u32u *)b_;
    /* Wave 33: pure-ARM 12-word compare (zero NEON->ARM stall, 100% exact on every pass/camera) */
    uint32_t d = (a[0] ^ b[0]) | (a[1] ^ b[1]) | (a[2] ^ b[2]) | (a[3] ^ b[3]);
    if (__builtin_expect(d != 0u, 0)) return 0;
    d = (a[4] ^ b[4]) | (a[5] ^ b[5]) | (a[6] ^ b[6]) | (a[7] ^ b[7]) |
        (a[8] ^ b[8]) | (a[9] ^ b[9]) | (a[10] ^ b[10]) | (a[11] ^ b[11]);
    return d == 0u;
}
static inline int sh_eq32_g(const uint32_t *a, const u8 *g) {
    typedef uint32_t __attribute__((may_alias, aligned(1))) sh_u32u;
    const sh_u32u *b0 = (const sh_u32u *)(g + 0x02670560u);
    const sh_u32u *b1 = (const sh_u32u *)(g + 0x02670300u);
    return (((a[0] ^ b0[0]) | (a[1] ^ b0[1]) | (a[2] ^ b0[2]) | (a[3] ^ b0[3]) |
             (a[4] ^ b0[4]) | (a[5] ^ b0[5]) | (a[6] ^ b1[0]) | (a[7] ^ b1[1])) == 0u);
}
uint8_t sa2v_shpre_clean;   /* Wave 34A: cleared by disp_cb/pass boundaries whenever a real callback runs; skips 95-insn sh_eq48/sh_eq32_g on consecutive skips */
static int sphere_culled_ex(const u8 *g, const float P[3], float cn, float rf, const u8 *basep, int use_clean) {
    if (!(rf > 0.0f) || !finf(rf) || !finf(cn)) return 0;
    static struct { uint32_t raw[12], fraw[8]; float b[3][4], rn_b[3], fr[8]; const u8 *last_bp; int valid, ok, fvalid, fok; } bc;
    if (__builtin_expect(use_clean && sa2v_shpre_clean && bc.valid && bc.fvalid && bc.last_bp == basep, 1)) {
        if (!bc.ok || !bc.fok) return 0;
    } else {
        if (__builtin_expect(!bc.valid || !sh_eq48(bc.raw, basep), 0)) {
            memcpy(bc.raw, basep, 48);
            bc.valid = 1; bc.ok = 1;
            for (int i = 0; i < 3; i++) {
                const float b0 = ldf(basep + 16 * i), b1 = ldf(basep + 16 * i + 4), b2 = ldf(basep + 16 * i + 8), b3 = ldf(basep + 16 * i + 12);
                if (!finf(b0) || !finf(b1) || !finf(b2) || !finf(b3)) { bc.ok = 0; break; }
                bc.b[i][0] = b0; bc.b[i][1] = b1; bc.b[i][2] = b2; bc.b[i][3] = b3;
                bc.rn_b[i] = __builtin_sqrtf(b0 * b0 + b1 * b1 + b2 * b2) * 1.0005f;
            }
        }
        bc.last_bp = basep;
        if (!bc.ok) return 0;
        if (__builtin_expect(!bc.fvalid || !sh_eq32_g(bc.fraw, g), 0)) {
            memcpy(bc.fraw, g + 0x02670560u, 24);
            memcpy(bc.fraw + 6, g + 0x02670300u, 8);
            bc.fvalid = 1; bc.fok = 1;
            for (int i = 0; i < 8; i++) {
                float v; memcpy(&v, &bc.fraw[i], 4);
                if (!finf(v)) { bc.fok = 0; break; }
                bc.fr[i] = v;
            }
        }
        if (!bc.fok) return 0;
        if (use_clean) sa2v_shpre_clean = 1u;
    }
    const float R = rf;
    const float A560 = bc.fr[0], A564 = bc.fr[1], A568 = bc.fr[2], A56C = bc.fr[3];
    const float A570 = bc.fr[4], A574 = bc.fr[5], K0 = bc.fr[6], K4 = bc.fr[7];
#define PR_GT(a_lo, b_hi, ma, mb) ((a_lo) - (b_hi) > 1e-4f * ((ma) + (mb)) + 1e-5f)
    /* Wave 17: Z planes FIRST (early-outs behind-camera/far objects without computing X/Y) */
    const float zp0 = bc.b[2][0] * P[0], zp1 = bc.b[2][1] * P[1], zp2 = bc.b[2][2] * P[2], zb3 = bc.b[2][3];
    const float zt = zp0 + zp1 + zp2 + zb3;
    const float zB = bc.rn_b[2] * cn;
    const float zm = 1e-4f * (__builtin_fabsf(zp0) + __builtin_fabsf(zp1) + __builtin_fabsf(zp2) + __builtin_fabsf(zb3) + zB) + 1e-5f;
    const float zlo = zt - zB - zm, zhi = zt + zB + zm;
    const float md = 1e-4f * (R + __builtin_fabsf(zlo) + __builtin_fabsf(zhi)) + 1e-5f;
    const float dl = R - zhi - md, dh = R - zlo + md;
    const float tl = -zhi - R - md;
    if (PR_GT(A564, dh, __builtin_fabsf(A564), __builtin_fabsf(dh))) return 1;
    if (PR_GT(tl, A560, __builtin_fabsf(tl), __builtin_fabsf(A560))) return 1;
    /* X planes SECOND */
    const float xp0 = bc.b[0][0] * P[0], xp1 = bc.b[0][1] * P[1], xp2 = bc.b[0][2] * P[2], xb3 = bc.b[0][3];
    const float xt = xp0 + xp1 + xp2 + xb3;
    const float xB = bc.rn_b[0] * cn;
    const float xm = 1e-4f * (__builtin_fabsf(xp0) + __builtin_fabsf(xp1) + __builtin_fabsf(xp2) + __builtin_fabsf(xb3) + xB) + 1e-5f;
    const float xlo = xt - xB - xm, xhi = xt + xB + xm;
    float pl, ph, al, ah, ql, qh, bl, bh;
    pmulf(K0, xlo - R, xhi - R, &pl, &ph); pmulf(A568, dl, dh, &al, &ah);
    if (PR_GT(pl, ah, __builtin_fabsf(pl), __builtin_fabsf(ah))) return 1;
    pmulf(K0, xlo + R, xhi + R, &ql, &qh); pmulf(A56C, dl, dh, &bl, &bh);
    if (PR_GT(bl, qh, __builtin_fabsf(bl), __builtin_fabsf(qh))) return 1;
    /* Y planes THIRD */
    const float yp0 = bc.b[1][0] * P[0], yp1 = bc.b[1][1] * P[1], yp2 = bc.b[1][2] * P[2], yb3 = bc.b[1][3];
    const float yt = yp0 + yp1 + yp2 + yb3;
    const float yB = bc.rn_b[1] * cn;
    const float ym = 1e-4f * (__builtin_fabsf(yp0) + __builtin_fabsf(yp1) + __builtin_fabsf(yp2) + __builtin_fabsf(yb3) + yB) + 1e-5f;
    const float ylo = yt - yB - ym, yhi = yt + yB + ym;
    float ul, uh, cl, ch, wl, wh, el, eh;
    pmulf(K4, ylo + R, yhi + R, &ul, &uh); pmulf(A570, dl, dh, &cl, &ch);
    if (PR_GT(ul, ch, __builtin_fabsf(ul), __builtin_fabsf(ch))) return 1;
    pmulf(K4, ylo - R, yhi - R, &wl, &wh); pmulf(A574, dl, dh, &el, &eh);
    if (PR_GT(el, wh, __builtin_fabsf(el), __builtin_fabsf(wh))) return 1;
#undef PR_GT
    (void)ph; (void)al; (void)ql; (void)bh; (void)uh; (void)cl; (void)wl; (void)eh;
    return 0;
}

static inline int sphere_culled(const u8 *g, const float P[3], float cn, float rf, const u8 *basep) {
    return sphere_culled_ex(g, P, cn, rf, basep, 1);
}
int sa2v_shpre_cu_key0(const uint8_t *g) { return cu_key0(g); }
int sa2v_shpre_sphere_culled(const uint8_t *g, const float P[3], float cn, float rf, const uint8_t *basep) {
    return sphere_culled_ex(g, P, cn, rf, basep, 0);
}
static int view_sphere_culled(const u8 *g, float vx, float vy, float vz, float R) {
    if (!(R > 0.0f) || !finf(R) || !finf(vx) || !finf(vy) || !finf(vz)) return 0;
    const float A560 = ldf(g + 0x02670560u), A564 = ldf(g + 0x02670564u);
    const float A568 = ldf(g + 0x02670568u), A56C = ldf(g + 0x0267056Cu);
    const float A570 = ldf(g + 0x02670570u), A574 = ldf(g + 0x02670574u);
    const float K0   = ldf(g + 0x02670300u), K4   = ldf(g + 0x02670304u);
    if (!finf(A560) || !finf(A564) || !finf(A568) || !finf(A56C) || !finf(A570) || !finf(A574) || !finf(K0) || !finf(K4)) return 0;
    const float m = 1e-4f * (R + __builtin_fabsf(vx) + __builtin_fabsf(vy) + __builtin_fabsf(vz)) + 1e-4f;
    const float d = R - vz;
    if (A564 - (d + m) > 1e-4f * (__builtin_fabsf(A564) + __builtin_fabsf(d)) + 1e-5f) return 1;
    const float t = -vz - R;
    if ((t - m) - A560 > 1e-4f * (__builtin_fabsf(t) + __builtin_fabsf(A560)) + 1e-5f) return 1;
    const float dh = d + m, dl = d - m;
    float pl, ph, al, ah, ql, qh, bl, bh;
    pmulf(K0, vx - R - m, vx - R + m, &pl, &ph); pmulf(A568, dl, dh, &al, &ah);
    if (pl - ah > 1e-4f * (__builtin_fabsf(pl) + __builtin_fabsf(ah)) + 1e-5f) return 1;
    pmulf(K0, vx + R - m, vx + R + m, &ql, &qh); pmulf(A56C, dl, dh, &bl, &bh);
    if (bl - qh > 1e-4f * (__builtin_fabsf(bl) + __builtin_fabsf(qh)) + 1e-5f) return 1;
    float ul, uh, cl, ch, wl, wh, el, eh;
    pmulf(K4, vy + R - m, vy + R + m, &ul, &uh); pmulf(A570, dl, dh, &cl, &ch);
    if (ul - ch > 1e-4f * (__builtin_fabsf(ul) + __builtin_fabsf(ch)) + 1e-5f) return 1;
    pmulf(K4, vy - R - m, vy - R + m, &wl, &wh); pmulf(A574, dl, dh, &el, &eh);
    if (el - wh > 1e-4f * (__builtin_fabsf(el) + __builtin_fabsf(wh)) + 1e-5f) return 1;
    (void)ph; (void)al; (void)ql; (void)bh; (void)uh; (void)cl; (void)wl; (void)eh;
    return 0;
}

/* the Data1 position as floats (0 = NaN / inf) */
static inline int d1_pos(const u8 *g, uint32_t d1, float P[3]) {
    for (int k = 0; k < 3; k++) { P[k] = ldf(g + d1 + 0x14u + 4u * (uint32_t)k); if (!finf(P[k])) return 0; }
    return 1;
}
static inline int gptr(uint32_t p) { return p >= 0x10000u && p < 0x7FFF0000u; }

/* 0x4932C0(model) culled by 0x42B400 for certain under the callback's matrix (base at entry, then T(P) and rotations only) */
static uint64_t cc_why[6];   /* chunk_culled: refused model / deferred opaque path (light selection) / flag-constant; tests: direct, deferred list */
/* 0x4932C0(model) draws nothing and writes nothing for certain:
 *  [1A5A3D0] = 0: 0x42B5A0 at once; its early-out 0x42B400 (flag 0x100, radius > [8AF004] = 0) culls the sphere -> no write at all.
 *  [1A5A3D0] != 0 (deferred translucent list, the SH / DL case): model+0C != 0 and [1A5A3CC] < [1A5A3D0] -> 0x4926D0 tests the same sphere
 *    (centre model+14, radius model+20, the same six plane tests) and returns 1 = culled -> ret, only a local written. Otherwise the opaque
 *    path 0x493428 runs the shadow-light selection (flag 0x400 is set by every caller here): refused. */
static int chunk_culled_ex(const u8 *g, uint32_t model, const float P[3], const u8 *basep, float cn_scale, float cn_extra, int sets_400) {
    if (!gptr(model)) { cc_why[0]++; return 0; }
    int need_sh_chk = 0;
    if (rd32(g + A_DEFER)) {
        if (!rd32(g + model + 0x0Cu) || (int32_t)rd32(g + 0x01A5A3CCu) >= (int32_t)rd32(g + A_DEFER)) {
            /* Wave 20/23: opaque path. If 0x400 is set, 0x495EB0 only mutates state if an active shadow sphere overlaps (P, reach+r). */
            if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f) { cc_why[1]++; return 0; }
            if (sets_400 || (rd32(g + A_FLAGS) & 0x400u)) {
                if (sa2v_sh_pre != 1) { cc_why[1]++; return 0; }
                need_sh_chk = 1;
            }
            cc_why[3]++;
        } else {
            cc_why[4]++;
        }
    } else {
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f) { cc_why[2]++; return 0; }   /* no early cull in 0x42B5A0 */
        cc_why[3]++;
    }
    const uint32_t raw0 = rd32(g + model + 0x14u), raw1 = rd32(g + model + 0x18u), raw2 = rd32(g + model + 0x1Cu), rawr = rd32(g + model + 0x20u);
    static struct { uint32_t r0, r1, r2; float cn; } cn_c[64];
    const uint32_t slot = ((model >> 4) ^ (model >> 10)) & 63u;
    float cn;
    if (__builtin_expect(cn_c[slot].r0 == raw0 && cn_c[slot].r1 == raw1 && cn_c[slot].r2 == raw2, 1)) {
        cn = cn_c[slot].cn;
    } else {
        float c0, c1, c2;
        memcpy(&c0, &raw0, 4); memcpy(&c1, &raw1, 4); memcpy(&c2, &raw2, 4);
        if (!finf(c0) || !finf(c1) || !finf(c2)) return 0;
        cn = __builtin_sqrtf(c0 * c0 + c1 * c1 + c2 * c2);
        cn_c[slot].r0 = raw0; cn_c[slot].r1 = raw1; cn_c[slot].r2 = raw2; cn_c[slot].cn = cn;
    }
    float rf; memcpy(&rf, &rawr, 4);
    const float cns = cn * cn_scale + cn_extra;
    if (!sphere_culled(g, P, cns, rf, basep)) return 0;
    if (need_sh_chk) {
        uint16_t nsh_u; memcpy(&nsh_u, g + 0x01A5A3ECu, 2);
        const int nsh = (int)(int16_t)nsh_u;
        if (nsh > 0) {
            if (nsh > 32) { cc_why[1]++; return 0; }
            const float rad = (cns + (rf > 0.0f ? rf : 0.0f)) * 1.02f + 1.0f;
            for (int k = 0; k < nsh; k++) {
                const uint32_t sh = 0x019ED3F8u + 0x20u * (uint32_t)k;
                if (!g[sh]) continue;
                const float dx = P[0] - ldf(g + sh + 4u), dy = P[1] - ldf(g + sh + 8u), dz = P[2] - ldf(g + sh + 0x0Cu);
                const float sr = ldf(g + sh + 0x10u) + rad;
                if (!finf(sr) || dx * dx + dy * dy + dz * dz <= sr * sr) { cc_why[1]++; return 0; }
            }
        }
    }
    return 1;
}
static inline int chunk_culled(const u8 *g, uint32_t model, const float P[3], const u8 *basep) {
    return chunk_culled_ex(g, model, P, basep, 1.0f, 0.0f, 1);
}

/* 0x6BB550(point) returns 0 for certain: the player is farther than sqrt([E0493C]) from the point (relative margin 1e-4) */
static int far_gate(const u8 *g, uint32_t pt, uint32_t pp, float thr) {
    float d2 = 0.0f;
    for (int k = 0; k < 3; k++) {
        const float a = ldf(g + pp + 4u * (uint32_t)k), b = ldf(g + pt + 4u * (uint32_t)k);
        if (!finf(a) || !finf(b)) return 0;
        const float d = a - b; d2 += d * d;
    }
    return finf(d2) && d2 > thr * 1.0002f + 1e-4f;
}

typedef struct { int fam; uint32_t tex, w_efee0, w16_addr; uint16_t w16_val; int clr2400, w1844, blend_rst; } plan;

static float animal_reach_walk(const u8 *g, uint32_t obj, float px, float py, float pz, int depth) {
    float best = 0.0f;
    while (gptr(obj) && depth < 16) {
        const float nx = px + ldf(g + obj + 0x08u), ny = py + ldf(g + obj + 0x0Cu), nz = pz + ldf(g + obj + 0x10u);
        const float dist = __builtin_sqrtf(nx * nx + ny * ny + nz * nz);
        const uint32_t mdl = rd32(g + obj + 4u);
        float r = 0.0f;
        if (gptr(mdl)) {
            const float r20 = ldf(g + mdl + 0x20u), r14 = ldf(g + mdl + 0x14u);
            if (finf(r20) && r20 > 0.0f && r20 < 200.0f) r = r20;
            if (finf(r14) && r14 > r && r14 < 200.0f) r = r14;
        }
        if (finf(dist) && dist + r > best) best = dist + r;
        const uint32_t ch = rd32(g + obj + 0x2Cu);
        if (gptr(ch)) {
            const float cr = animal_reach_walk(g, ch, nx, ny, nz, depth + 1);
            if (cr > best) best = cr;
        }
        obj = rd32(g + obj + 0x30u);
    }
    return best;
}
static float animal_reach_cached(const u8 *g, uint32_t obj) {
    static struct { uint32_t obj; float rad; } ac[32];
    const unsigned sl = ((obj >> 4) ^ (obj >> 9)) & 31u;
    if (__builtin_expect(ac[sl].obj == obj && obj != 0u, 1)) return ac[sl].rad;
    float r = animal_reach_walk(g, obj, 0.0f, 0.0f, 0.0f, 0);
    if (!(r > 0.0f) || r > 200.0f) r = 16.0f;
    r = r * 1.85f + 4.0f; /* 1.4x scale * 1.32x motion margin + 4u pad */
    ac[sl].obj = obj; ac[sl].rad = r;
    return r;
}

/* the prediction: 1 = the stock call draws nothing; pl = the lasting writes to replay */
static int predict(const u8 *g, uint32_t target, uint32_t task, plan *pl) {
    int f;
    switch (target) {
    case 0x636FD0u: f = F_636FD0; break;
    case 0x6E7340u: f = F_6E7340; break;
    case 0x638440u: f = F_638440; break;
    case 0x6377E0u: f = F_6377E0; break;
    case 0x638980u: f = F_638980; break;
    case 0x640730u: f = F_640730; break;
    case 0x6475A0u: f = F_6475A0; break;
    case 0x6458A0u: f = F_6458A0; break;
    case 0x569B80u: f = F_569B80; break;
    case 0x6BF610u: f = F_6BF610; break;
    case 0x48A390u: f = F_48A390; break;
    case 0x48A4F0u: f = F_48A4F0; break;
    case 0x658050u: f = F_658050; break;
    case 0x657F60u: f = F_657F60; break;
    case 0x65CC00u: f = F_65CC00; break;
    case 0x65AF90u: f = F_65AF90; break;
    case 0x65C2A0u: f = F_65C2A0; break;
    case 0x6CE100u: f = F_6CE100; break;
    case 0x5B4090u: f = F_5B4090; break;
    case 0x4D8910u: f = F_4D8910; break;
    case 0x4D9AD0u: f = F_4D9AD0; break;
    case 0x4DA260u: f = F_4DA260; break;
    case 0x4D6B10u: f = F_4D6B10; break;
    case 0x4AFBD0u: f = F_4AFBD0; break;
    case 0x4B24B0u: f = F_4B24B0; break;
    case 0x6414D0u: f = F_6414D0; break;
    default: return -1;
    }
    st_calls[f]++;
    pl->fam = f; pl->tex = 0; pl->w_efee0 = 0; pl->w16_addr = 0; pl->w16_val = 0; pl->clr2400 = 0; pl->w1844 = 0; pl->blend_rst = 0;
    if (!gptr(task)) return 0;
    const uint32_t d1 = rd32(g + task + 0x34u);
    if (!gptr(d1)) return 0;
    const uint32_t top = rd32(g + A_MSTOP), lim = rd32(g + A_MSLIM), ctx = rd32(g + A_CTX);
    if (top < rd32(g + A_MSBASE) || !gptr(ctx)) return 0;
    float P[3];
    switch (f) {
    case F_636FD0: {
        if (top + 0x60u > lim) return 0;                                                   /* both pushes must fit */
        const uint32_t d2 = rd32(g + task + 0x38u);
        if (!gptr(d2)) return 0;
        const uint32_t pp = rd32(g + 0x01DD92B0u + 4u * rd32(g + 0x01DD92A0u));
        if (rd32(g + 0x01DD92A0u) > 7u || !gptr(pp)) return 0;
        const float thr = ldf(g + 0x00E0493Cu);
        if (!finf(thr)) return 0;
        if (!far_gate(g, d2 + 0x54u, pp, thr) || !far_gate(g, d2 + 0x60u, pp, thr)) return 0;
        pl->tex = 0x00E7CE54u;
        return 1;
    }
    case F_6E7340: {
        if (top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f || !cu_key0(g)) return 0;
        const uint32_t m = 0x00B11ECCu;
        static uint32_t c_r0, c_r1, c_r2; static float c_cn; static int c_ok;
        const uint32_t r0 = rd32(g + m + 8u), r1 = rd32(g + m + 0x0Cu), r2 = rd32(g + m + 0x10u);
        if (__builtin_expect(!c_ok || c_r0 != r0 || c_r1 != r1 || c_r2 != r2, 0)) {
            const float c0 = ldf(g + m + 8u), c1 = ldf(g + m + 0x0Cu), c2 = ldf(g + m + 0x10u);
            if (!finf(c0) || !finf(c1) || !finf(c2)) return 0;
            c_r0 = r0; c_r1 = r1; c_r2 = r2; c_cn = __builtin_sqrtf(c0 * c0 + c1 * c1 + c2 * c2); c_ok = 1;
        }
        if (!sphere_culled(g, P, c_cn, ldf(g + m + 0x14u), g + top)) return 0;
        pl->tex = 0x00B11D48u; pl->clr2400 = 1; pl->w1844 = 1;
        return 1;
    }
    case F_638440:
        if (!g[d1 + 3u]) return 1;                                                            /* stock returns at once: nothing written */
        if (top + 0x30u > lim || !d1_pos(g, d1, P) || !chunk_culled(g, 0x00E76708u, P, g + top)) return 0;
        pl->tex = 0x00E75FF8u; pl->clr2400 = 1;
        return 1;
    case F_6377E0: {
        if (!g[d1 + 3u]) return 1;
        if (top + 0x30u > lim || !d1_pos(g, d1, P) || !rd32(g + 0x01D19BA4u)) return 0;     /* SSE2 _ftol path only (truncation) */
        const float sx = ldf(g + d1 + 0x20u);
        if (!(sx > -2147483648.0f && sx < 2147483648.0f)) return 0;
        const int32_t idx = (int32_t)(double)sx;
        const uint32_t tp = rd32(g + task + 0x38u);
        if (!gptr(tp) || !gptr(rd32(g + tp))) return 0;
        const uint32_t e = rd32(g + tp) + (uint32_t)idx * 0x2Cu;
        if (!gptr(e) || !gptr(rd32(g + e + 8u))) return 0;
        const uint32_t model = rd32(g + rd32(g + e + 8u) + 4u);
        if (!chunk_culled(g, model, P, g + top)) return 0;
        pl->tex = rd32(g + e + 4u); pl->clr2400 = 1;
        return 1;
    }
    case F_638980: {
        if (top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        const int32_t v = (int32_t)rd32(g + d1 + 8u);
        const int32_t k = ((v >> 4) & 15) % 3, k1 = (k + (v & 15) % 3) % 3;
        const uint32_t mt = rd32(g + 0x00E73F1Cu + 4u * (uint32_t)k);
        if (!gptr(mt)) return 0;
        if (!chunk_culled(g, rd32(g + mt + 4u), P, g + top)) return 0;
        pl->tex = rd32(g + 0x00E735D4u + 4u * (uint32_t)k1); pl->clr2400 = 1;
        return 1;
    }
    case F_640730: {
        /* Dry Lagoon SASA (0x640730 -> 0x6937E0 -> 0x42B5A0): when [task+4Ch] == 0, push, T(P), Rz/Rx/Ry, tex = [E26CF4+4*idx],
         * scale matrix by sc = Data1->Scale.x + 1.0, model->rad *= sc, 0x42B5A0(model), restore rad, pop. */
        if (rd32(g + task + 0x4Cu) != 0u || top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f) return 0;
        if (!rd32(g + 0x01D19BA4u)) return 0;
        const float sz = ldf(g + d1 + 0x28u);
        const float asz = __builtin_fabsf(sz);
        if (!(asz < 2147483648.0f)) return 0;
        const uint32_t idx = (uint32_t)((int32_t)asz) & 1u;
        const float sc = ldf(g + d1 + 0x20u) + 1.0f;
        if (!(sc > 0.0f) || !finf(sc)) return 0;
        const uint32_t m = rd32(g + 0x00E34768u + 4u * idx);
        if (!gptr(m)) return 0;
        static struct { uint32_t r0, r1, r2; float cn; int ok; } sc640[2];
        const uint32_t r0 = rd32(g + m + 0x14u), r1 = rd32(g + m + 0x18u), r2 = rd32(g + m + 0x1Cu);
        if (__builtin_expect(!sc640[idx].ok || sc640[idx].r0 != r0 || sc640[idx].r1 != r1 || sc640[idx].r2 != r2, 0)) {
            const float c0 = ldf(g + m + 0x14u), c1 = ldf(g + m + 0x18u), c2 = ldf(g + m + 0x1Cu);
            if (!finf(c0) || !finf(c1) || !finf(c2)) return 0;
            sc640[idx].r0 = r0; sc640[idx].r1 = r1; sc640[idx].r2 = r2;
            sc640[idx].cn = __builtin_sqrtf(c0 * c0 + c1 * c1 + c2 * c2); sc640[idx].ok = 1;
        }
        const float rf = ldf(g + m + 0x20u) * sc;
        if (!sphere_culled(g, P, sc640[idx].cn * sc, rf, g + top)) return 0;
        pl->tex = rd32(g + 0x00E26CF4u + 4u * idx);
        return 1;
    }
    case F_6475A0: {
        /* Dry Lagoon LEAF (0x6475A0 -> 0x716520 -> 0x42E6C0): when [task+4Ch] == 0, push, T(P), Rz/Rx/Ry, tex = [DEB444+4*idx],
         * scale matrix by sc = Data1->Scale.x + 1.0, model->rad *= sc, 0x42E6C0(model), restore rad, pop. */
        if (rd32(g + task + 0x4Cu) != 0u || top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f || !cu_key0(g)) return 0;
        if (!rd32(g + 0x01D19BA4u)) return 0;
        const float sz = ldf(g + d1 + 0x28u);
        const float asz = __builtin_fabsf(sz);
        if (!(asz < 2147483648.0f)) return 0;
        const uint32_t idx = (uint32_t)((int32_t)asz) & 1u;
        const float sc = ldf(g + d1 + 0x20u) + 1.0f;
        if (!(sc > 0.0f) || !finf(sc)) return 0;
        const uint32_t obj = rd32(g + 0x00DEE538u + 4u * idx);
        if (!gptr(obj)) return 0;
        const uint32_t m = rd32(g + obj + 4u);
        if (!gptr(m)) return 0;
        static struct { uint32_t r0, r1, r2; float cn; int ok; } sc647[2];
        const uint32_t r0 = rd32(g + m + 8u), r1 = rd32(g + m + 0x0Cu), r2 = rd32(g + m + 0x10u);
        if (__builtin_expect(!sc647[idx].ok || sc647[idx].r0 != r0 || sc647[idx].r1 != r1 || sc647[idx].r2 != r2, 0)) {
            const float c0 = ldf(g + m + 8u), c1 = ldf(g + m + 0x0Cu), c2 = ldf(g + m + 0x10u);
            if (!finf(c0) || !finf(c1) || !finf(c2)) return 0;
            sc647[idx].r0 = r0; sc647[idx].r1 = r1; sc647[idx].r2 = r2;
            sc647[idx].cn = __builtin_sqrtf(c0 * c0 + c1 * c1 + c2 * c2); sc647[idx].ok = 1;
        }
        const float rf = ldf(g + m + 0x14u) * sc;
        if (!sphere_culled(g, P, sc647[idx].cn * sc, rf, g + top)) return 0;
        pl->tex = rd32(g + 0x00DEB444u + 4u * idx); pl->w1844 = 1;
        return 1;
    }
    case F_6458A0: {
        /* Dry Lagoon FLOWER (0x6458A0 -> 0x716520 -> 0x42E6C0): byte-identical to 0x6475A0 with tex_tbl 0xDF299C, obj_tbl 0xE020B0 */
        if (rd32(g + task + 0x4Cu) != 0u || top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f || !cu_key0(g)) return 0;
        if (!rd32(g + 0x01D19BA4u)) return 0;
        const float sz = ldf(g + d1 + 0x28u);
        const float asz = __builtin_fabsf(sz);
        if (!(asz < 2147483648.0f)) return 0;
        const uint32_t idx = (uint32_t)((int32_t)asz) & 1u;
        const float sc = ldf(g + d1 + 0x20u) + 1.0f;
        if (!(sc > 0.0f) || !finf(sc)) return 0;
        const uint32_t obj = rd32(g + 0x00E020B0u + 4u * idx);
        if (!gptr(obj)) return 0;
        const uint32_t m = rd32(g + obj + 4u);
        if (!gptr(m)) return 0;
        static struct { uint32_t r0, r1, r2; float cn; int ok; } sc645[2];
        const uint32_t r0 = rd32(g + m + 8u), r1 = rd32(g + m + 0x0Cu), r2 = rd32(g + m + 0x10u);
        if (__builtin_expect(!sc645[idx].ok || sc645[idx].r0 != r0 || sc645[idx].r1 != r1 || sc645[idx].r2 != r2, 0)) {
            const float c0 = ldf(g + m + 8u), c1 = ldf(g + m + 0x0Cu), c2 = ldf(g + m + 0x10u);
            if (!finf(c0) || !finf(c1) || !finf(c2)) return 0;
            sc645[idx].r0 = r0; sc645[idx].r1 = r1; sc645[idx].r2 = r2;
            sc645[idx].cn = __builtin_sqrtf(c0 * c0 + c1 * c1 + c2 * c2); sc645[idx].ok = 1;
        }
        const float rf = ldf(g + m + 0x14u) * sc;
        if (!sphere_culled(g, P, sc645[idx].cn * sc, rf, g + top)) return 0;
        pl->tex = rd32(g + 0x00DF299Cu + 4u * idx); pl->w1844 = 1;
        return 1;
    }
    case F_569B80: {
        /* Chao Race swaying-leaves pass (0x569B80): draws ONLY when course==0 && rotX%14==0, OR course==1 && rotX%11==0.
         * All other instances (~85/93 calls/frame, ~1.5 ms/f) push/rotate/scale/pop and draw NOTHING.
         * Exact skip requires [task+0x3C]==0 (so 0x54AC70 writes no distance) and ctx+0x20 already equals the course texlist (so both 0x54AC70 pass/fail leave identical ctx+0x20). */
        if (rd32(g + task + 0x3Cu) != 0u || top + 0x30u > lim) return 0;
        const int32_t mode = (int8_t)g[0x01A0FBD3u];
        const int32_t c4 = (int8_t)g[0x01A0FBD4u], c5 = (int8_t)g[0x01A0FBD5u];
        uint32_t rec = 0;
        switch (mode) {
        case 0: rec = 0x01354828u + (uint32_t)((c4 * 3 + c5) * 20); break;
        case 1: rec = 0x01354918u + (uint32_t)(((c4 - 4) * 5 + c5) * 20); break;
        case 2: rec = 0x01354B70u + (uint32_t)(c5 * 20); break;
        case 3: rec = 0x01354C60u + (uint32_t)(c5 * 20); break;
        case 4: rec = 0x01354CB0u + (uint32_t)(c5 * 20); break;
        case 5: rec = c4 < 4 ? (0x01354828u + (uint32_t)(c4 * 60)) : (0x01354918u + (uint32_t)((c4 - 4) * 100)); break;
        default: return 0;
        }
        if (!gptr(rec)) return 0;
        const uint32_t course = rd32(g + rec + 4u);
        const int32_t rotX = (int32_t)rd32(g + d1 + 8u);
        if (course == 0u || course == 1u) {
            if (course == 0u ? ((rotX % 14) == 0) : ((rotX % 11) == 0)) return 0;
            const uint32_t exp_tex = course == 0u ? 0x01361D10u : 0x01361D18u;
            if (rd32(g + ctx + 0x20u) == exp_tex) return 1;
            /* Check 0x54AC70 behind-camera early reject: -dot(pos - cam, cam_fwd) > 50.0 -> returns 0 with ZERO writes */
            const uint32_t cam_idx = rd32(g + 0x01DD92A0u);
            if (cam_idx < 8u && d1_pos(g, d1, P)) {
                const uint32_t cam = rd32(g + 0x01DD92B0u + 4u * cam_idx);
                if (gptr(cam)) {
                    const float cx = ldf(g + cam), cy = ldf(g + cam + 4u), cz = ldf(g + cam + 8u);
                    const float fx = ldf(g + cam + 0x18u), fy = ldf(g + cam + 0x1Cu), fz = ldf(g + cam + 0x20u);
                    if (finf(cx) && finf(cy) && finf(cz) && finf(fx) && finf(fy) && finf(fz)) {
                        const float dx = P[0] - cx, dy = P[1] - cy, dz = P[2] - cz;
                        const float dot = dx * fx + dy * fy + dz * fz;
                        const float mag = __builtin_fabsf(dx * fx) + __builtin_fabsf(dy * fy) + __builtin_fabsf(dz * fz);
                        if (-dot > 50.0f + 2e-4f * mag + 1e-2f) return 1;
                    }
                }
            }
            return 0;
        }
        return 1;
    }
    case F_6BF610: {
        /* Omochao display (0x6BF610): computes out = mat_top * d1->Pos; if (-out.z < -100.0) returns immediately with ZERO writes. */
        if (!d1_pos(g, d1, P)) return 0;
        const u8 *m = g + top;
        const float b0 = ldf(m + 32), b1 = ldf(m + 36), b2 = ldf(m + 40), b3 = ldf(m + 44);
        if (!finf(b0) || !finf(b1) || !finf(b2) || !finf(b3)) return 0;
        const float oz = b0 * P[0] + b1 * P[1] + b2 * P[2] + b3;
        const float S = __builtin_fabsf(b0 * P[0]) + __builtin_fabsf(b1 * P[1]) + __builtin_fabsf(b2 * P[2]) + __builtin_fabsf(b3);
        if (oz > 100.0f + 2e-4f * S + 1e-3f) return 1;
        return 0;
    }
    case F_48A390: {
        /* Wave 18: animal_draw opaque pass (0x48A390) pre-cull */
        const uint32_t ua = rd32(g + task + 0x40u);
        if (!gptr(ua)) return 0;
        const uint32_t st = rd32(g + ua);
        if (st == 2u || (st != 0u && (g[ua + 0x14u] & 1u))) { pl->w_efee0 = 3u; return 1; }
        if (top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f) return 0;
        const uint32_t idx = rd32(g + ua + 4u);
        if (idx > 63u) return 0;
        const uint32_t ent = 0x01947160u + (idx << 4);
        const uint32_t obj = rd32(g + ent + 4u);
        if (!gptr(obj)) return 0;
        const float r_orb = (st == 0u) ? __builtin_fabsf(ldf(g + d1 + 0x20u)) : 0.0f;
        if (!finf(r_orb)) return 0;
        const float rf = r_orb + animal_reach_cached(g, obj);
        if (!sphere_culled(g, P, 0.0f, rf, g + top)) return 0;
        pl->tex = rd32(g + ent); pl->w_efee0 = 3u;
        return 1;
    }
    case F_48A4F0: {
        /* Wave 18: animal_draw delayed translucent pass (0x48A4F0) pre-cull */
        const uint32_t ua = rd32(g + task + 0x40u);
        if (!gptr(ua)) return 0;
        const uint32_t st = rd32(g + ua);
        if (st == 2u) return 1;
        if (st == 3u) return 0; /* rare bubbled animal: keep stock */
        if (st != 0u && (g[ua + 0x14u] & 1u)) return 1;
        if (top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f) return 0;
        const uint32_t idx = rd32(g + ua + 4u);
        if (idx > 63u) return 0;
        const uint32_t ent = 0x01947160u + (idx << 4);
        const uint32_t obj = rd32(g + ent + 4u);
        if (!gptr(obj)) return 0;
        const float r_orb = (st == 0u) ? __builtin_fabsf(ldf(g + d1 + 0x20u)) : 0.0f;
        if (!finf(r_orb)) return 0;
        const float rf = r_orb + animal_reach_cached(g, obj);
        if (!sphere_culled(g, P, 0.0f, rf, g + top)) return 0;
        pl->tex = rd32(g + ent);
        return 1;
    }
    case F_658050: {
        /* Wave 36: Sand Ocean pillar flame (0x658050): unlit -> zero-write skip; lit -> exact billboard view-space sphere cull */
        if (g[d1] != 1u) return 1;
        if (g[0x025EFFCCu] != 1u || top + 0x60u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f || !cu_key0(g)) return 0;
        const uint32_t idx = rd32(g + task + 0x4Cu);
        if (idx >= 10u) return 0;
        const float sc = ldf(g + d1 + 0x20u) + 1.0f;
        if (!(sc > 0.0f) || !finf(sc)) return 0;
        const uint32_t m = rd32(g + 0x00CFC20Cu + 4u * idx);
        if (!gptr(m)) return 0;
        const float py = P[1] + sc * 300.0f;
        const u8 *bm = g + top;
        const float vx = ldf(bm +  0) * P[0] + ldf(bm +  4) * py + ldf(bm +  8) * P[2] + ldf(bm + 12) + sc * ldf(g + m +  8u);
        const float vy = ldf(bm + 16) * P[0] + ldf(bm + 20) * py + ldf(bm + 24) * P[2] + ldf(bm + 28) + sc * ldf(g + m + 12u);
        const float vz = ldf(bm + 32) * P[0] + ldf(bm + 36) * py + ldf(bm + 40) * P[2] + ldf(bm + 44) + sc * ldf(g + m + 16u);
        if (!view_sphere_culled(g, vx, vy, vz, ldf(g + m + 0x14u) * sc)) return 0;
        pl->tex = rd32(g + 0x00CFACA0u + 4u * idx); pl->w1844 = 1; pl->blend_rst = 1;
        return 1;
    }
    case F_657F60: {
        /* Wave 36: Sand Ocean pyramid pillar (0x657F60): Y-only rotation, model center=(0,150,0) -> shift P.y by cy*sc, cn=0 (2x tighter!) */
        if (top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f || !cu_key0(g)) return 0;
        const float sc = ldf(g + d1 + 0x20u) + 1.0f;
        if (!(sc > 0.0f) || !finf(sc)) return 0;
        uint32_t m, tx;
        if (g[d1] == 1u) {
            const uint32_t idx = rd32(g + task + 0x4Cu);
            if (idx >= 10u) return 0;
            tx = rd32(g + 0x00CFAC24u + 4u * idx);
            m = rd32(g + 0x00CF0F48u + 4u * idx);
        } else {
            tx = rd32(g + 0x00CFAC20u);
            m = rd32(g + 0x00CF0F44u);
        }
        if (!gptr(m)) return 0;
        const float c0 = ldf(g + m + 8u), c1 = ldf(g + m + 0x0Cu), c2 = ldf(g + m + 0x10u);
        if (!finf(c0) || !finf(c1) || !finf(c2)) return 0;
        const float Py[3] = { P[0], P[1] + c1 * sc, P[2] };
        const float cn = (c0 != 0.0f || c2 != 0.0f) ? __builtin_sqrtf(c0 * c0 + c2 * c2) * sc : 0.0f;
        if (!sphere_culled(g, Py, cn, ldf(g + m + 0x14u) * sc, g + top)) return 0;
        pl->tex = tx; pl->w1844 = 1;
        return 1;
    }
    case F_65CC00: {
        /* Wave 36: Sand Ocean animated statue (0x65CC00): Y-only rotation -> shift P.y by cy*sc (base cn=0 -> 2x tighter, top 1.5x tighter!) */
        if (top + 0x60u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f || !cu_key0(g)) return 0;
        const float sc = ldf(g + d1 + 0x20u) + 1.0f;
        if (!(sc > 0.0f) || !finf(sc)) return 0;
        const uint32_t idx = (rd32(g + task + 0x4Cu) + rd32(g + 0x0174B03Cu)) % 90u;
        const uint32_t m1 = rd32(g + 0x00CDE5B0u + 4u * idx), m2 = 0x00CD4E8Cu;
        if (!gptr(m1)) return 0;
        const float c1x = ldf(g + m1 + 8u), c1y = ldf(g + m1 + 0x0Cu), c1z = ldf(g + m1 + 0x10u), r1 = ldf(g + m1 + 0x14u) * sc;
        const float c2y = ldf(g + m2 + 0x0Cu), r2 = ldf(g + m2 + 0x14u) * sc;
        if (!finf(c1x) || !finf(c1y) || !finf(c1z) || !finf(c2y)) return 0;
        const float P2[3] = { P[0], P[1] + c2y * sc, P[2] };
        if (!sphere_culled(g, P2, 0.0f, r2, g + top)) return 0;
        const float P1[3] = { P[0], P[1] + c1y * sc, P[2] };
        const float cn1 = __builtin_sqrtf(c1x * c1x + c1z * c1z) * sc;
        if (!sphere_culled(g, P1, cn1, r1, g + top)) return 0;
        pl->tex = 0x00CD4C08u; pl->w1844 = 1;
        return 1;
    }
    case F_65C2A0: {
        /* Wave 36: Sand Ocean billboard torch flame (0x65C2A0): tiny 10.8*sc view-space sphere */
        if (g[0x025EFFCCu] != 1u || top + 0x60u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f || !cu_key0(g)) return 0;
        const float sc = ldf(g + d1 + 0x20u) + 1.0f;
        if (!(sc > 0.0f) || !finf(sc)) return 0;
        const uint32_t pl_ptr = rd32(g + 0x00CE1630u);
        if (!gptr(pl_ptr)) return 0;
        const float sc2 = sc * 0.5f;
        const float py = P[1] + 35.0f * sc;
        const u8 *bm = g + top;
        const float vx = ldf(bm +  0) * P[0] + ldf(bm +  4) * py + ldf(bm +  8) * P[2] + ldf(bm + 12);
        const float vy = ldf(bm + 16) * P[0] + ldf(bm + 20) * py + ldf(bm + 24) * P[2] + ldf(bm + 28) + 6.0f * sc2;
        const float vz = ldf(bm + 32) * P[0] + ldf(bm + 36) * py + ldf(bm + 40) * P[2] + ldf(bm + 44);
        if (!view_sphere_culled(g, vx, vy, vz, 21.63f * sc2)) return 0;
        uint16_t oldw; memcpy(&oldw, g + pl_ptr + 0x0Eu, 2);
        pl->w16_addr = pl_ptr + 0x0Eu;
        pl->w16_val = (uint16_t)((oldw & 0xC000u) | (uint16_t)rd32(g + task + 0x4Cu));
        pl->tex = 0x00D009C8u; pl->w1844 = 1; pl->blend_rst = 1;
        return 1;
    }
    case F_65AF90: {
        /* Wave 19: Sand Ocean glowing lamp (0x65AF90, 5.7/f): exact sphere_culled when unlit (d1+3 == 0) */
        if (g[d1 + 3u] != 0u || top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f || !cu_key0(g)) return 0;
        const uint32_t m1 = rd32(g + 0x00B1A3F0u), m2 = 0x00B1AC94u;
        if (rd32(g + 0x01AEE2A0u) == 0u) {
            if (!gptr(m1)) return 0;
            const float c0 = ldf(g + m1 + 8u), c1 = ldf(g + m1 + 0x0Cu), c2 = ldf(g + m1 + 0x10u), rf = ldf(g + m1 + 0x14u);
            if (!finf(c0) || !finf(c1) || !finf(c2)) return 0;
            if (!sphere_culled(g, P, __builtin_sqrtf(c0 * c0 + c1 * c1 + c2 * c2), rf, g + top)) return 0;
        }
        {
            const float c0 = ldf(g + m2 + 8u), c1 = ldf(g + m2 + 0x0Cu), c2 = ldf(g + m2 + 0x10u), rf = ldf(g + m2 + 0x14u);
            if (!finf(c0) || !finf(c1) || !finf(c2)) return 0;
            if (!sphere_culled(g, P, __builtin_sqrtf(c0 * c0 + c1 * c1 + c2 * c2), rf, g + top)) return 0;
        }
        pl->tex = 0x00B19A2Cu; pl->w1844 = 1;
        return 1;
    }
    case F_6CE100: {
        /* Wave 19: Big Foot / Hot Shot / Flying Dog crate sort (0x6CE100, 16.05/f): eliminate 15/16 O(N^2) 256-slot scans! */
        const int16_t lv = (int16_t)(rd32(g + 0x01934B70u) & 0xFFFFu);
        if ((uint32_t)(lv - 0x3C) > 2u) return 0;
        const uint32_t cidx = rd32(g + 0x01DD92A0u);
        if (cidx >= 8u || !d1_pos(g, d1, P)) return 0;
        const uint32_t cam = rd32(g + 0x01DD92B0u + 4u * cidx);
        if (!gptr(cam)) return 0;
        double thr_d; memcpy(&thr_d, g + 0x009051B8u, 8);
        const float thr = (float)thr_d;
        const float cx = ldf(g + cam), cy = ldf(g + cam + 4u), cz = ldf(g + cam + 8u);
        const float dx = P[0] - cx, dy = P[1] - cy, dz = P[2] - cz;
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (!(d2 <= thr * 0.999f)) return 0;
        static struct { uint32_t fc, cidx, best; int valid; } c6ce;
        const uint32_t fc = rd32(g + 0x0174B03Cu);
        if (!c6ce.valid || c6ce.fc != fc || c6ce.cidx != cidx) {
            const float lx = ldf(g + cam + 0x24u), ly = ldf(g + cam + 0x28u), lz = ldf(g + cam + 0x2Cu);
            float best_d2 = 1e30f;
            uint32_t best_t = 0u;
            for (uint32_t a = 0x01D1A380u; a < 0x01D1A780u; a += 4u) {
                const uint32_t t = rd32(g + a);
                if (!gptr(t) || rd32(g + t + 0x10u) != 0x006CD890u) continue;
                const uint32_t td1 = rd32(g + t + 0x34u);
                if (!gptr(td1)) continue;
                const float px = ldf(g + td1 + 0x14u), py = ldf(g + td1 + 0x18u), pz = ldf(g + td1 + 0x1Cu);
                const float vx = px - cx, vy = py - cy, vz = pz - cz;
                if (vx * vx + vy * vy + vz * vz > thr) continue;
                const float ux = lx - px, uy = ly - py, uz = lz - pz;
                const float u2 = ux * ux + uy * uy + uz * uz;
                if (u2 < best_d2) { best_d2 = u2; best_t = t; }
            }
            c6ce.fc = fc; c6ce.cidx = cidx; c6ce.best = best_t; c6ce.valid = 1;
        }
        return (c6ce.best != 0u && c6ce.best != task) ? 1 : 0;
    }
    case F_5B4090: {
        /* Wave 19: Big Foot light trail (0x5B4090, 2.89/f): behind-camera early reject (-oz <= [0x905340]) with ZERO writes */
        if (!d1_pos(g, d1, P)) return 0;
        const u8 *m = g + top;
        const float b0 = ldf(m + 32), b1 = ldf(m + 36), b2 = ldf(m + 40), b3 = ldf(m + 44);
        if (!finf(b0) || !finf(b1) || !finf(b2) || !finf(b3)) return 0;
        double thr_d; memcpy(&thr_d, g + 0x00905340u, 8);
        const float thr = (float)thr_d;
        const float oz = b0 * P[0] + b1 * P[1] + b2 * P[2] + b3;
        const float S = __builtin_fabsf(b0 * P[0]) + __builtin_fabsf(b1 * P[1]) + __builtin_fabsf(b2 * P[2]) + __builtin_fabsf(b3);
        if (-oz <= thr - 2e-4f * S - 1e-3f) return 1;
        return 0;
    }
    case F_4D8910: {
        /* Wave 20: Aquatic Mine static prop (0x4D8910, 5.05/f, 290 us/f): split-screen early-out or chunk_culled */
        if (g[0x0174AFFDu] && rd32(g + 0x01DD92A0u) == 0u) return 1;
        if (top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        const uint32_t d2 = rd32(g + task + 0x38u);
        if (!gptr(d2)) return 0;
        const uint32_t mdl = rd32(g + d2 + 0x48u);
        if (!chunk_culled(g, mdl, P, g + top)) return 0;
        pl->tex = rd32(g + d2 + 0x44u); pl->clr2400 = 1;
        return 1;
    }
    case F_4D9AD0: {
        /* Wave 20: Aquatic Mine switch/wheel (0x4D9AD0, 5.00/f, 283 us/f): 2 non-0x400 models */
        if (top + 0x60u > lim || !d1_pos(g, d1, P)) return 0;
        const uint32_t m1 = rd32(g + 0x0161867Cu), obj2 = rd32(g + 0x016186A4u);
        if (!gptr(m1) || !gptr(obj2)) return 0;
        const uint32_t m2 = rd32(g + obj2 + 4u);
        if (!gptr(m2)) return 0;
        if (!chunk_culled_ex(g, m1, P, g + top, 1.0f, 0.0f, 0)) return 0;
        const float ox = ldf(g + obj2 + 8u), oy = ldf(g + obj2 + 0x0Cu), oz = ldf(g + obj2 + 0x10u);
        if (!finf(ox) || !finf(oy) || !finf(oz)) return 0;
        const float off_len = __builtin_sqrtf(ox * ox + oy * oy + oz * oz);
        if (!chunk_culled_ex(g, m2, P, g + top, 1.0f, off_len, 0)) return 0;
        pl->tex = 0x016175F4u;
        return 1;
    }
    case F_4DA260: {
        /* Wave 20: Aquatic Mine level sign (0x4DA260, 7.50/f, 242 us/f): m1 (0x42E6C0) + m2 (0x42B5A0) */
        if (top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f || !cu_key0(g) || !rd32(g + 0x01D19BA4u)) return 0;
        const uint32_t m1 = rd32(g + 0x01616710u), m2 = rd32(g + 0x0161641Cu);
        if (!gptr(m1) || !gptr(m2)) return 0;
        const uint32_t pl1 = rd32(g + m1 + 4u);
        if (!gptr(pl1)) return 0;
        {
            const float c0 = ldf(g + m1 + 8u), c1 = ldf(g + m1 + 0x0Cu), c2 = ldf(g + m1 + 0x10u), rf = ldf(g + m1 + 0x14u);
            if (!finf(c0) || !finf(c1) || !finf(c2)) return 0;
            if (!sphere_culled(g, P, __builtin_sqrtf(c0 * c0 + c1 * c1 + c2 * c2), rf, g + top)) return 0;
        }
        {
            const float c0 = ldf(g + m2 + 0x14u), c1 = ldf(g + m2 + 0x18u), c2 = ldf(g + m2 + 0x1Cu), rf = ldf(g + m2 + 0x20u);
            if (!finf(c0) || !finf(c1) || !finf(c2)) return 0;
            if (!sphere_culled(g, P, __builtin_sqrtf(c0 * c0 + c1 * c1 + c2 * c2), rf, g + top)) return 0;
        }
        const float sx = __builtin_fabsf(ldf(g + d1 + 0x20u));
        if (!(sx < 2147483648.0f)) return 0;
        const uint16_t tid = (uint16_t)((int32_t)sx % 3);
        uint16_t oldw; memcpy(&oldw, g + pl1 + 0x0Eu, 2);
        pl->w16_addr = pl1 + 0x0Eu;
        pl->w16_val = (uint16_t)((oldw & 0xC000u) | (tid & 0x3FFFu));
        pl->tex = 0x01615BC0u; pl->w1844 = 1;
        return 1;
    }
    case F_4D6B10: {
        /* Wave 20: Aquatic Mine swaying/static prop (0x4D6B10, 19.04/f, 146 us/f): non-0x400, sway scale <= 1.05 */
        if (top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        const uint32_t mdl = rd32(g + task + 0x38u);
        const uint8_t act = g[d1];
        const float sc = (act == 1u || act == 2u) ? 1.051f : 1.0f;
        if (!chunk_culled_ex(g, mdl, P, g + top, sc, 0.0f, 0)) return 0;
        pl->tex = rd32(g + task + 0x3Cu);
        return 1;
    }
    case F_4AFBD0: {
        /* Wave 20: Final Rush falling meteors (0x4AFBD0, 8.65/f, 154 us/f): pure T+R + 0x42E6C0([0x16A3938]) */
        if (top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        if (!(rd32(g + A_FLAGS) & 0x100u) || ldf(g + 0x008AF004u) != 0.0f || !cu_key0(g)) return 0;
        const uint32_t m = rd32(g + 0x016A3938u);
        if (!gptr(m)) return 0;
        const float c0 = ldf(g + m + 8u), c1 = ldf(g + m + 0x0Cu), c2 = ldf(g + m + 0x10u), rf = ldf(g + m + 0x14u);
        if (!finf(c0) || !finf(c1) || !finf(c2)) return 0;
        if (!sphere_culled(g, P, __builtin_sqrtf(c0 * c0 + c1 * c1 + c2 * c2), rf, g + top)) return 0;
        pl->tex = 0x016A1B80u; pl->w1844 = 1;
        return 1;
    }
    case F_4B24B0: {
        /* Wave 20: Final Rush spinning booster rings (0x4B24B0, 15.85/f, 449 us/f): 0x4932C0(mA) + 0x493660(mB) */
        if (top + 0x30u > lim || !d1_pos(g, d1, P)) return 0;
        if (!rd32(g + A_DEFER) || (int32_t)rd32(g + 0x01A5A3CCu) >= (int32_t)rd32(g + A_DEFER)) return 0;
        const uint32_t mA = rd32(g + 0x01699914u), objB = rd32(g + 0x0169993Cu);
        if (!gptr(mA) || !gptr(objB)) return 0;
        const uint32_t mB = rd32(g + objB + 4u);
        if (!gptr(mB) || rd32(g + mA + 0x0Cu) != 0u || rd32(g + mB + 0x08u) != 0u || rd32(g + mB + 0x0Cu) == 0u) return 0;
        if (!chunk_culled_ex(g, mA, P, g + top, 1.0f, 0.0f, 0)) return 0;
        if (!chunk_culled_ex(g, mB, P, g + top, 1.0f, 0.0f, 0)) return 0;
        pl->tex = 0x01698210u;
        return 1;
    }
    case F_6414D0: {
        /* Wave 33B: Dry Lagoon TSUBO (breakable pots, 0x6414D0): broken (g[d1]!=0) draws nothing; intact draws 0xE05BDC via 0x42B5A0 */
        if (top + 0x30u > lim) return 0;
        if (g[d1] != 0u) return 1;
        if (!d1_pos(g, d1, P)) return 0;
        if (!chunk_culled_ex(g, 0x00E05BDCu, P, g + top, 1.0f, 0.0f, 0)) return 0;
        pl->tex = 0x00E24DCCu;
        return 1;
    }
    }
    return 0;
}

static inline void replay(u8 *g, const plan *pl) {
    if (pl->tex) wr32(g + rd32(g + A_CTX) + 0x20u, pl->tex);
    if (pl->clr2400) wr32(g + A_FLAGS, rd32(g + A_FLAGS) & ~0x2400u);
    if (pl->w1844) wr32(g + A_1844, 0u);
    if (pl->w_efee0) wr32(g + 0x025EFEE0u, pl->w_efee0);
    if (pl->w16_addr) memcpy(g + pl->w16_addr, &pl->w16_val, 2);
    if (pl->blend_rst) {
        const uint32_t ctx = rd32(g + A_CTX);
        wr32(g + 0x01DEB6A4u, rd32(g + 0x025F02D8u));
        wr32(g + 0x01DEB6A8u, rd32(g + 0x025F0268u));
        wr32(g + 0x01DEB6A0u, rd32(g + 0x025F02D4u));
        wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8u);
        wr32(g + ctx + 0x0Cu, (rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
        wr32(g + 0x025F0264u, 0x2500u);
    }
}

/* sh_pre=1: 1 = skipped (lasting writes done), 0 = run the stock callback */
int sa2v_shpre_try(u8 *g, uint32_t target, uint32_t task) {
    plan pl;
    if (predict(g, target, task, &pl) != 1) return 0;
    replay(g, &pl);
    st_skip[pl.fam]++;
    return 1;
}

/* sh_pre=2 (verify): before / after the stock call */
typedef struct { int fam, pred; plan pl; uint32_t d0, top0, ctx, tex_exp, flags_exp, w1844_exp, dcnt0; } shpre_v;
static shpre_v vs[16]; static unsigned vdepth;
int sa2v_shpre_vpre(u8 *g, uint32_t target, uint32_t task) {
    plan pl;
    const int p = predict(g, target, task, &pl);
    if (p < 0) return 0;
    if (vdepth >= 16) return 0;
    shpre_v *v = &vs[vdepth++];
    v->fam = pl.fam; v->pred = p; v->pl = pl;
    v->d0 = sa2v_d3d9_nce_draw_count ? sa2v_d3d9_nce_draw_count() : 0u;
    v->top0 = rd32(g + A_MSTOP); v->ctx = rd32(g + A_CTX);
    v->tex_exp = pl.tex ? pl.tex : (gptr(v->ctx) ? rd32(g + v->ctx + 0x20u) : 0u);
    v->flags_exp = pl.clr2400 ? (rd32(g + A_FLAGS) & ~0x2400u) : rd32(g + A_FLAGS);
    v->w1844_exp = pl.w1844 ? 0u : rd32(g + A_1844);
    v->dcnt0 = rd32(g + 0x01A5A3CCu);   /* the deferred list's count: a skipped call must not have appended */
    return 1;
}
void sa2v_shpre_vpost(u8 *g) {
    if (!vdepth) return;
    shpre_v *v = &vs[--vdepth];
    const uint32_t d1 = sa2v_d3d9_nce_draw_count ? sa2v_d3d9_nce_draw_count() : 0u;
    st_v[v->fam]++;
    if (d1 == v->d0) st_vnodraw[v->fam]++;
    if (!v->pred) { if (d1 == v->d0) st_vmiss[v->fam]++; return; }
    st_vpred[v->fam]++;
    int bad = d1 != v->d0 || rd32(g + A_MSTOP) != v->top0 || rd32(g + A_FLAGS) != v->flags_exp || rd32(g + A_1844) != v->w1844_exp || rd32(g + 0x01A5A3CCu) != v->dcnt0;
    if (gptr(v->ctx) && rd32(g + v->ctx + 0x20u) != v->tex_exp) bad = 1;
    if (bad) {
        st_vbad[v->fam]++;
#if !defined(__arm__)
        static int shown; if (shown < 8) { shown++; fprintf(stderr, "SHPRE BAD %06x draws %u->%u top %08x/%08x flags %08x/%08x tex %08x/%08x 1844 %u/%u\n", fva[v->fam], v->d0, d1,
            rd32(g + A_MSTOP), v->top0, rd32(g + A_FLAGS), v->flags_exp, gptr(v->ctx) ? rd32(g + v->ctx + 0x20u) : 0u, v->tex_exp, rd32(g + A_1844), v->w1844_exp); }
#endif
    }
}

#if !defined(__arm__)
#include <stdlib.h>
__attribute__((constructor)) static void sp_env(void) { const char *e = getenv("SA2V_SH_PRE"); if (e) sa2v_sh_pre = atoi(e); }
#endif

void sa2v_shpre_report(void (*sink)(const char *), double nf) {
    if (!sa2v_sh_pre) return;
    char b[512]; uint64_t c = 0, s = 0, v = 0, vp = 0, vb = 0, vn = 0, vm = 0;
    for (int f = 0; f < NF; f++) { c += st_calls[f]; s += st_skip[f]; v += st_v[f]; vp += st_vpred[f]; vb += st_vbad[f]; vn += st_vnodraw[f]; vm += st_vmiss[f]; }
    snprintf(b, sizeof b, "SHPRE mode %d: calls %llu (%.1f/frame), skipped %llu (%.1f/frame); verify calls %llu, predicted %llu, bad %llu, drew nothing %llu (not predicted %llu)",
             sa2v_sh_pre, (unsigned long long)c, nf > 0 ? c / nf : 0.0, (unsigned long long)s, nf > 0 ? s / nf : 0.0, (unsigned long long)v, (unsigned long long)vp,
             (unsigned long long)vb, (unsigned long long)vn, (unsigned long long)vm);
    sink(b);
    snprintf(b, sizeof b, "SHPRE chunk test: refused model %llu opaque-path %llu flag-0x100-off %llu; sphere tests direct %llu deferred-list %llu", (unsigned long long)cc_why[0], (unsigned long long)cc_why[1],
             (unsigned long long)cc_why[2], (unsigned long long)cc_why[3], (unsigned long long)cc_why[4]);
    sink(b);
    for (int f = 0; f < NF; f++) {
        if (!st_calls[f]) continue;
        snprintf(b, sizeof b, "SHPRE %06x calls %llu skipped %llu verify %llu predicted %llu bad %llu nodraw %llu missed %llu", fva[f], (unsigned long long)st_calls[f],
                 (unsigned long long)st_skip[f], (unsigned long long)st_v[f], (unsigned long long)st_vpred[f], (unsigned long long)st_vbad[f], (unsigned long long)st_vnodraw[f],
                 (unsigned long long)st_vmiss[f]);
        sink(b);
    }
}
