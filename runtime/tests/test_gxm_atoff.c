/* test_gxm_atoff.c: unit tests of runtime/gxm/sa2v_gxm_atoff.h (at_off, branch ce60-atoff 2026-12-05).
 * build: cc -O2 -I runtime/gxm runtime/tests/test_gxm_atoff.c -lm -o build/test_gxm_atoff && build/test_gxm_atoff */
#include <stdio.h>
#include <stdlib.h>
#include "sa2v_gxm_atoff.h"

static int fails, cases;
#define CHECK(c, ...) do { cases++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t rng = 12345u;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

/* reference decoders (exact texel alphas) */
static int ref_dxt1_min(const uint8_t *b) {
    const int c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8, m3 = c0 <= c1;
    int m = 255;
    for (int i = 0; i < 16; i++) { const int ix = b[4 + i / 4] >> (2 * (i % 4)) & 3; if (m3 && ix == 3) m = 0; }
    return m;
}
static int ref_dxt5_min(const uint8_t *b) {
    const int a0 = b[0], a1 = b[1]; int pal[8]; pal[0] = a0; pal[1] = a1;
    if (a0 > a1) for (int i = 1; i < 7; i++) pal[i + 1] = ((7 - i) * a0 + i * a1) / 7;
    else { for (int i = 1; i < 5; i++) pal[i + 1] = ((5 - i) * a0 + i * a1) / 5; pal[6] = 0; pal[7] = 255; }
    uint64_t idx = 0; for (int i = 0; i < 6; i++) idx |= (uint64_t)b[2 + i] << (8 * i);
    int m = 255; for (int i = 0; i < 16; i++) { const int v = pal[idx >> (3 * i) & 7]; if (v < m) m = v; }
    return m;
}
static double prog_alpha(float c0x, double t, double v) {   /* the pixel programs, written as the generated Cg (lerp by a 0/1 weight) */
    const float z = 6.0f - c0x, x = -1.0f + c0x, y = -4.0f + c0x;
    double r2 = t + v; r2 = r2 < 0 ? 0 : r2 > 1 ? 1 : r2;
    r2 = r2 + (z >= 0.0f ? 1.0 : 0.0) * (v - r2);
    const double r2b = t + (y >= 0.0f ? 1.0 : 0.0) * (r2 - t);
    const double r1 = t * v;
    return r1 + (x >= 0.0f ? 1.0 : 0.0) * (r2b - r1);
}

int main(void) {
    static float vsf[256][4], psf[256][4];
    uint8_t b[16];
    /* DXT1 */
    b[0] = 0x00; b[1] = 0xF8; b[2] = 0x1F; b[3] = 0x00; memset(b + 4, 0xFF, 4);          /* c0 > c1: 4-colour, index 3 = colour */
    CHECK(sa2v_atoff_dxt_amin(b, 1) == 255, "4-colour block is opaque");
    b[0] = 0x1F; b[1] = 0x00; b[2] = 0x00; b[3] = 0xF8; memset(b + 4, 0xAA, 4);          /* c0 <= c1, indices 2 */
    CHECK(sa2v_atoff_dxt_amin(b, 1) == 255, "3-colour block without index 3 is opaque");
    b[7] = 0x2A | 0xC0;                                                                    /* one texel index 3 */
    CHECK(sa2v_atoff_dxt_amin(b, 1) == 0, "3-colour block with index 3 is transparent");
    memset(b, 0, 8);
    CHECK(sa2v_atoff_dxt_amin(b, 1) == 255, "all-zero DXT1 block (c0 == c1, index 0) is opaque black");
    memset(b, 0, 8); b[4] = 3;
    CHECK(sa2v_atoff_dxt_amin(b, 1) == 0, "c0 == c1 with index 3: transparent");
    /* DXT3 */
    memset(b, 0xFF, 16); b[5] = 0x7F;
    CHECK(sa2v_atoff_dxt_amin(b, 3) == 7 * 17, "DXT3 minimum nibble");
    /* DXT5 */
    memset(b, 0, 16); b[0] = 200; b[1] = 100;
    CHECK(sa2v_atoff_dxt_amin(b, 5) == 100, "DXT5 8-code block: min endpoint");
    b[0] = 100; b[1] = 200; memset(b + 2, 0, 6);
    CHECK(sa2v_atoff_dxt_amin(b, 5) == 100, "DXT5 6-code block without code 6");
    b[2] = 6;
    CHECK(sa2v_atoff_dxt_amin(b, 5) == 0, "DXT5 code 6 = 0");
    /* randomised: DXT1 exact, DXT5 conservative */
    int bad1 = 0, bad5 = 0;
    for (int it = 0; it < 200000; it++) {
        for (int i = 0; i < 16; i++) b[i] = (uint8_t)rnd();
        if (it & 1) { b[0] = b[2]; b[1] = b[3]; }
        if (sa2v_atoff_dxt_amin(b, 1) != ref_dxt1_min(b)) bad1++;
        if (sa2v_atoff_dxt_amin(b, 5) > ref_dxt5_min(b)) bad5++;
    }
    CHECK(!bad1, "DXT1 exact vs reference (%d wrong)", bad1);
    CHECK(!bad5, "DXT5 never above the reference minimum (%d wrong)", bad5);
    /* rectangle / ARGB / A8 / colour scans */
    uint8_t blocks[4 * 8]; memset(blocks, 0, sizeof blocks);   /* 2x2 DXT1 blocks, opaque */
    CHECK(sa2v_atoff_dxt_rect_amin(blocks, 16, 8, 1, 0, 2, 0, 2) == 255, "opaque rect");
    blocks[16 + 8 + 4] = 3;                                     /* block (1,1) texel index 3 */
    CHECK(sa2v_atoff_dxt_rect_amin(blocks, 16, 8, 1, 0, 2, 0, 2) == 0, "rect with a transparent block");
    CHECK(sa2v_atoff_dxt_rect_amin(blocks, 16, 8, 1, 0, 1, 0, 2) == 255, "sub-rect excluding it");
    uint8_t argb[4 * 4 * 3]; memset(argb, 255, sizeof argb); argb[4 * 4 + 4 * 2 + 3] = 77;   /* pitch 16: (2,1) alpha 77 */
    CHECK(sa2v_atoff_argb_amin(argb, 16, 0, 4, 0, 3) == 77, "argb min");
    CHECK(sa2v_atoff_argb_amin(argb, 16, 0, 2, 0, 3) == 255, "argb sub-rect");
    uint8_t a8[3 * 5]; memset(a8, 200, sizeof a8); a8[2 * 5 + 4] = 9;
    CHECK(sa2v_atoff_a8_amin(a8, 5, 0, 5, 0, 3) == 9, "a8 min");
    uint8_t vtx[5 * 20]; memset(vtx, 0xFF, sizeof vtx); vtx[3 * 20 + 12 + 3] = 30; vtx[3 * 20 + 12 + 2] = 0;
    CHECK(sa2v_atoff_col_amin(vtx, 20, 12, 5) == 30, "colour alpha min (byte 3 of the D3DCOLOR)");
    CHECK(sa2v_atoff_col_amin(vtx, 20, 12, 3) == 255, "range excluding it");
    /* the decision: Radical Highway land (c0.x 0, GREATER 64, opaque DXT1, colour alpha 255, f42 = f54 = 0) */
    vsf[4][2] = 0.5f;
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, 255) == 1, "RH land passes");
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 7, 64, 255, 255) == 1, "GREATEREQUAL passes");
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 4, 64, 255, 255) == 0, "LESSEQUAL: never");
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 0, 255) == 0, "texture with transparent texels");
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, 64) == 0, "colour alpha 64 vs GREATER 64");
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, 67) == 1, "colour alpha 67 > 64.5 + 2");
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, 66) == 0, "colour alpha 66 inside the margin");
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, -1) == 0, "no COLOR0, c66 not selected");
    vsf[54][0] = 1.0f;
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, 255) == 0, "light term on r5.w (f54)");
    vsf[54][0] = 0.0f; vsf[42][0] = 1.0f; vsf[66][3] = 1.0f;
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, -1) == 1, "f42: c66.w = 1");
    vsf[66][3] = 0.2f;
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, 255) == 0, "f42: c66.w = 0.2");
    vsf[66][3] = NAN;
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, 255) == 0, "c66.w NaN");
    vsf[42][0] = NAN;
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, 255) == 0, "c42.x NaN");
    vsf[42][0] = 0.0f; psf[0][0] = NAN;
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, 255) == 0, "c0.x NaN");
    psf[0][0] = 4.0f;   /* mode V only: the texture does not matter */
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 0, 255) == 1, "mode 4 (vertex alpha only), transparent texture");
    psf[0][0] = 1.0f;   /* mode T only */
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 255, 0) == 1, "mode 1 (texture alpha only), colour alpha 0");
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 0, 255) == 0, "mode 1, transparent texture");
    psf[0][0] = 7.0f;   /* saturate(T + V) */
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 40, 40) == 1, "mode 7: 80/255 > 64.5/255 + 2/255");
    CHECK(sa2v_atoff_pass((const float (*)[4])vsf, (const float (*)[4])psf, 5, 64, 30, 30) == 0, "mode 7: 60/255");
    /* soundness: alpha at any (t, v) >= (tmin, vmin) is >= the bound, for every mode value around the thresholds */
    int bads = 0;
    for (int it = 0; it < 1000000; it++) {
        const float c0x = (float)((int)(rnd() % 2000) - 500) / 100.0f;
        const double tm = (rnd() % 256) / 255.0, vm = (rnd() % 256) / 255.0;
        const double t = tm + (1.0 - tm) * (rnd() % 1001) / 1000.0, v = vm + (1.0 - vm) * (rnd() % 1001) / 1000.0;
        if (prog_alpha(c0x, t, v) < sa2v_atoff_alpha_lo(c0x, tm, vm) - 1e-12) bads++;
    }
    CHECK(!bads, "bound below the program's alpha for every sample (%d violations)", bads);
    printf("%s: %d cases, %d failed\n", fails ? "FAIL" : "ALL PASS", cases, fails);
    return fails != 0;
}
