/* sa2v_gxm_bcull.h: gxm_bcull (hunt-sh 2026-12-10; run.cfg gxm_bcull=0|1|2, default 0, live A/B key gxm_bcull; docs/HUNT_SH_LEVERS_20261210.md 7.6).
 * Portable C (no GXM): the backend (sa2v_gfx_gxm.c draw_core, hook next to fog_skip) calls it; tools/huntsh/bcull_proof.py runs the same code
 * through ctypes over a recorded D3D9 stream against tools/gpu2/pixcov.py's per-draw coverage.
 *
 * What it does. A draw of the stage vertex program VS 5507882cdba5 (any variant: vs_fold / near-clip siblings keep the position math) computes
 *     p = (x, y, z, 1)  (mad v0.xyzx * (1,1,1,0) + (0,0,0,1): exact)     world_j = c_j . p (j = 0..3)     clip x = c8 . world, y = c9 . world, w = c11 . world
 * (o0.z comes from c10, the depth row; it is NOT used: in gameplay the Vita does not clip at D3D's near plane, near_clip=2 only in event scenes).
 * When every corner of the position box of the vertices the draw can read is strictly beyond ONE of the planes x = w, x = -w, y = w, y = -w (with
 * a margin), every vertex is (the clip coordinates are affine in the position, so x - w over the box is maximal / minimal at a corner), so every
 * triangle lies in that open half-space of clip space; homogeneous clipping (any part with w <= 0 included: the half-space is linear in clip
 * space) leaves only points with x / w > 1 (resp. < -1, y), which the viewport maps outside [vx, vx + vw] (resp. y). The caller requires the
 * clamped GXM viewport to cover the whole target and the region clip to be off, so those points are outside the target: no fragment, no colour,
 * no depth, no stencil write. The picture is identical without the draw.
 * Margin: the GPU evaluates the dp4 chains in float; |error| <= ~4 ulp of the magnitude sum M = sum |c8_j| (sum_k |c_jk p_k| + |c_j3|) (+ the
 * w row's); a corner counts as beyond only when (x - w) > 1e-4 M + 1e-6 (resp.), in double. Any NaN / inf in a used constant or the box: no cull. */
#ifndef SA2V_GXM_BCULL_H
#define SA2V_GXM_BCULL_H
#include <math.h>
#include <stdint.h>
#include <string.h>

static inline int sa2v_bcull_finf(float v) {
    uint32_t u; memcpy(&u, &v, 4);
    return (u & 0x7F800000u) != 0x7F800000u;
}

/* vsf: the D3D VS constant file (float4 per register). mn / mx: the position box. Returns a plane mask: 1 = x > w, 2 = x < -w, 4 = y > w,
 * 8 = y < -w, 16 = w < 0 (bits for which EVERY corner is strictly beyond, with conservative float margin); 0 = keep the draw.
 * Wave 46: direct single-precision affine min/max over box center + half-extents (zero 8-corner loop, zero VFPv3-DP double math: ~16x faster). */
static inline unsigned sa2v_bcull_planes(const float (*vsf)[4], const float mn[3], const float mx[3]) {
    if (!sa2v_bcull_finf(mn[0]) || !sa2v_bcull_finf(mn[1]) || !sa2v_bcull_finf(mn[2]) ||
        !sa2v_bcull_finf(mx[0]) || !sa2v_bcull_finf(mx[1]) || !sa2v_bcull_finf(mx[2]) ||
        mn[0] > mx[0] || mn[1] > mx[1] || mn[2] > mx[2]) return 0u;
    const float *c0 = vsf[0], *c1 = vsf[1], *c2 = vsf[2], *c3 = vsf[3];
    const float *r8 = vsf[8], *r9 = vsf[9], *r11 = vsf[11];
    for (int k = 0; k < 4; k++) {
        if (!sa2v_bcull_finf(c0[k]) || !sa2v_bcull_finf(c1[k]) || !sa2v_bcull_finf(c2[k]) || !sa2v_bcull_finf(c3[k]) ||
            !sa2v_bcull_finf(r8[k]) || !sa2v_bcull_finf(r9[k]) || !sa2v_bcull_finf(r11[k])) return 0u;
    }
    float mxr[4], myr[4], mwr[4];
    for (int k = 0; k < 4; k++) {
        mxr[k] = r8[0]*c0[k]  + r8[1]*c1[k]  + r8[2]*c2[k]  + r8[3]*c3[k];
        myr[k] = r9[0]*c0[k]  + r9[1]*c1[k]  + r9[2]*c2[k]  + r9[3]*c3[k];
        mwr[k] = r11[0]*c0[k] + r11[1]*c1[k] + r11[2]*c2[k] + r11[3]*c3[k];
    }
    const float cx = 0.5f * (mn[0] + mx[0]), cy = 0.5f * (mn[1] + mx[1]), cz = 0.5f * (mn[2] + mx[2]);
    const float hx = 0.5f * (mx[0] - mn[0]), hy = 0.5f * (mx[1] - mn[1]), hz = 0.5f * (mx[2] - mn[2]);
    const float px = fabsf(mn[0]) > fabsf(mx[0]) ? fabsf(mn[0]) : fabsf(mx[0]);
    const float py = fabsf(mn[1]) > fabsf(mx[1]) ? fabsf(mn[1]) : fabsf(mx[1]);
    const float pz = fabsf(mn[2]) > fabsf(mx[2]) ? fabsf(mn[2]) : fabsf(mx[2]);
    float wm[4];
    for (int j = 0; j < 4; j++)
        wm[j] = fabsf(vsf[j][0])*px + fabsf(vsf[j][1])*py + fabsf(vsf[j][2])*pz + fabsf(vsf[j][3]);
    const float MX = fabsf(r8[0])*wm[0]  + fabsf(r8[1])*wm[1]  + fabsf(r8[2])*wm[2]  + fabsf(r8[3])*wm[3];
    const float MY = fabsf(r9[0])*wm[0]  + fabsf(r9[1])*wm[1]  + fabsf(r9[2])*wm[2]  + fabsf(r9[3])*wm[3];
    const float MW = fabsf(r11[0])*wm[0] + fabsf(r11[1])*wm[1] + fabsf(r11[2])*wm[2] + fabsf(r11[3])*wm[3];
    if (!sa2v_bcull_finf(MX + MY + MW)) return 0u;
    const float ex = 1e-4f * (MX + MW) + 1e-6f;
    const float ey = 1e-4f * (MY + MW) + 1e-6f;
    const float ew = 1e-4f * MW + 1e-6f;
    unsigned all = 0u;
    { float a0 = mxr[0]-mwr[0], a1 = mxr[1]-mwr[1], a2 = mxr[2]-mwr[2], a3 = mxr[3]-mwr[3];
      if ((a0*cx + a1*cy + a2*cz + a3) - (fabsf(a0)*hx + fabsf(a1)*hy + fabsf(a2)*hz) > ex) all |= 1u; }
    { float a0 = -mxr[0]-mwr[0], a1 = -mxr[1]-mwr[1], a2 = -mxr[2]-mwr[2], a3 = -mxr[3]-mwr[3];
      if ((a0*cx + a1*cy + a2*cz + a3) - (fabsf(a0)*hx + fabsf(a1)*hy + fabsf(a2)*hz) > ex) all |= 2u; }
    { float a0 = myr[0]-mwr[0], a1 = myr[1]-mwr[1], a2 = myr[2]-mwr[2], a3 = myr[3]-mwr[3];
      if ((a0*cx + a1*cy + a2*cz + a3) - (fabsf(a0)*hx + fabsf(a1)*hy + fabsf(a2)*hz) > ey) all |= 4u; }
    { float a0 = -myr[0]-mwr[0], a1 = -myr[1]-mwr[1], a2 = -myr[2]-mwr[2], a3 = -myr[3]-mwr[3];
      if ((a0*cx + a1*cy + a2*cz + a3) - (fabsf(a0)*hx + fabsf(a1)*hy + fabsf(a2)*hz) > ey) all |= 8u; }
    { if ((mwr[0]*cx + mwr[1]*cy + mwr[2]*cz + mwr[3]) + (fabsf(mwr[0])*hx + fabsf(mwr[1])*hy + fabsf(mwr[2])*hz) < -ew) all |= 16u; }
    return all;
}

/* one vertex (verify mode: every real vertex of a predicted draw must be beyond the predicted plane too, float math as the VS) */
static inline int sa2v_bcull_vertex_beyond(const float (*vsf)[4], const float pos[3], unsigned plane) {
    float wv[4];
    for (int j = 0; j < 4; j++) wv[j] = vsf[j][0] * pos[0] + vsf[j][1] * pos[1] + vsf[j][2] * pos[2] + vsf[j][3];
    float X = 0, Y = 0, W = 0;
    for (int j = 0; j < 4; j++) { X += vsf[8][j] * wv[j]; Y += vsf[9][j] * wv[j]; W += vsf[11][j] * wv[j]; }
    if (plane & 1u) return X > W;
    if (plane & 2u) return -X > W;
    if (plane & 4u) return Y > W;
    if (plane & 8u) return -Y > W;
    if (plane & 16u) return W < 0.0f;
    return 0;
}
#endif
