/* test_gxm_fogskip.c: unit cases for runtime/gxm/sa2v_gxm_fogskip.h (fog_skip). cc -O2 -I runtime/gxm runtime/tests/test_gxm_fogskip.c -lm && ./a.out
 * The stream-level proof (picture identity over recorded stages) is tools/gpu2/fogskip_proof.py. */
#include <stdio.h>
#include "sa2v_gxm_fogskip.h"
static float vsf[256][4], psf[256][4];
static int fails;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL %s\n", msg); fails++; } else printf("ok   %s\n", msg); } while (0)
static void setup(float mode, float start, float end, float fa) {
    memset(vsf, 0, sizeof vsf); memset(psf, 0, sizeof psf);
    for (int i = 0; i < 4; i++) vsf[i][i] = 1.0f;          /* world = identity */
    vsf[10][2] = 1.0f;                                     /* depth = world z */
    vsf[66][3] = 1.0f;
    psf[50][0] = mode; psf[50][1] = start; psf[50][2] = end; psf[51][3] = fa;
}
static int box(float z0, float z1, uint32_t func, uint32_t ref) {
    float mn[3] = {-5, -5, z0}, mx[3] = {5, 5, z1};
    return sa2v_fogskip_fail((const float (*)[4])vsf, (const float (*)[4])psf, func, ref, mn, mx);
}
int main(void) {
    setup(4, -10, 9000, 0);                                /* Sky Rail's fog: exp, alpha 1 - (1 - 2^-8t) = 2^-8t */
    CHECK(box(9190, 9470, 5, 64) == 1, "far land (t > 1): every fragment alpha ~0 -> dead");
    CHECK(box(1400, 1600, 5, 64) == 0, "near land: alpha ~0.3 -> kept");
    CHECK(box(1500, 9400, 5, 64) == 0, "straddles the cut -> kept");
    /* the cut: 2^-8t = (64.5 / 255) at t = 0.2483 (depth ~2227); margin 2/255 */
    CHECK(box(2240, 2250, 5, 64) == 0, "just past the cut but inside the margin -> kept");
    CHECK(box(2600, 2700, 5, 64) == 1, "well past the cut -> dead");
    CHECK(box(2600, 2700, 7, 64) == 1, "GREATEREQUAL far -> dead");
    CHECK(box(2600, 2700, 4, 64) == 0, "LESSEQUAL is never skipped");
    CHECK(box(2600, 2700, 5, 0) == 0, "ref 0: alpha 0.002 > 0.5/255 margin cannot be proven -> kept");
    vsf[66][3] = 1.5f; CHECK(box(9190, 9470, 5, 64) == 0, "material alpha c66.w > 1 -> kept"); vsf[66][3] = 1.0f;
    vsf[2][2] = NAN; CHECK(box(9190, 9470, 5, 64) == 0, "NaN in the world matrix -> kept"); vsf[2][2] = 1.0f;
    psf[51][3] = 1.0f; CHECK(box(9190, 9470, 5, 64) == 0, "fog alpha 1 (no cut) -> kept"); psf[51][3] = 0.0f;
    CHECK(box(9190, 900000, 5, 64) == 0, "t beyond 64 (exp2 range guard) -> kept");
    setup(1, 0, 1000, 0);                                  /* linear fog */
    CHECK(box(900, 990, 5, 64) == 1, "linear: alpha <= 0.1 -> dead");
    CHECK(box(700, 740, 5, 64) == 0, "linear: alpha 0.26 -> kept");
    setup(6, 0, 1000, 0);                                  /* exp2 squared: symmetric in t */
    CHECK(box(-200, 1200, 5, 64) == 0, "squared mode spanning t = 0 -> kept (fog 0 at t 0)");
    CHECK(box(-1200, -900, 5, 64) == 1, "squared mode, t <= -0.9 -> fog ~1 -> dead");
    setup(4, -10, 9000, 0);
    vsf[0][3] = 100.0f; vsf[10][0] = 0.5f;                 /* depth = 0.5 * (x + 100) + z: affine bound over the box */
    CHECK(box(2600, 2700, 5, 64) == 1, "affine depth with x term, still far -> dead");
    CHECK(box(2180, 2200, 5, 64) == 0, "affine depth: the x term puts the box at the cut (2227.5..2252.5) -> kept");
    /* aabb */
    float v[4][5] = {{1, 2, 3, 9, 9}, {-1, 5, 0, 9, 9}, {4, -2, 7, 9, 9}, {0, 0, 0, 9, 9}}; float mn[3], mx[3];
    CHECK(sa2v_fogskip_aabb((const uint8_t *)v, 20, 0, 4, mn, mx) && mn[0] == -1 && mx[0] == 4 && mn[1] == -2 && mx[1] == 5 && mn[2] == 0 && mx[2] == 7, "aabb");
    v[2][1] = INFINITY; CHECK(!sa2v_fogskip_aabb((const uint8_t *)v, 20, 0, 4, mn, mx), "aabb with inf -> unusable");
    printf("%s (%d failures)\n", fails ? "FAILED" : "ALL PASS", fails);
    return fails != 0;
}
