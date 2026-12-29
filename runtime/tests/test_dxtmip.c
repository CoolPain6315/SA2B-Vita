/* test_dxtmip: sa2v_dxt_mip_next (d3d9/sa2v_dxtmip.c) on hand-built DXT1/DXT3/DXT5 blocks: flat blocks, two-colour block, alpha,
 * transparent DXT1 texels, 1x1 tail. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
int sa2v_dxt_mip_next(uint32_t fmt, const uint8_t *src, uint32_t sw, uint32_t sh, uint8_t *dst, uint32_t dw, uint32_t dh);
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define D1 0x31545844u
#define D3 0x33545844u
#define D5 0x35545844u
static void col(uint16_t v, int *r, int *g, int *b) { *r = ((v >> 11) & 31) * 255 / 31; *g = ((v >> 5) & 63) * 255 / 63; *b = (v & 31) * 255 / 31; }
static void blk1(uint8_t *o, uint16_t c0, uint16_t c1, uint32_t idx) { o[0] = c0; o[1] = c0 >> 8; o[2] = c1; o[3] = c1 >> 8; memcpy(o + 4, &idx, 4); }
/* decode texel 0,0 + basic accessors (DXT1 colour block at p) */
static void px1(const uint8_t *p, int i, int rgba[4]) {
    uint16_t c0 = p[0] | p[1] << 8, c1 = p[2] | p[3] << 8; int a[3], b[3]; col(c0, a, a + 1, a + 2); col(c1, b, b + 1, b + 2);
    uint32_t idx; memcpy(&idx, p + 4, 4); unsigned k = (idx >> (2 * i)) & 3; rgba[3] = 255;
    for (int c = 0; c < 3; c++) {
        if (c0 > c1) rgba[c] = k == 0 ? a[c] : k == 1 ? b[c] : k == 2 ? (2 * a[c] + b[c]) / 3 : (a[c] + 2 * b[c]) / 3;
        else { rgba[c] = k == 0 ? a[c] : k == 1 ? b[c] : k == 2 ? (a[c] + b[c]) / 2 : 0; if (k == 3) rgba[3] = 0; }
    }
}
static int near(int a, int b, int t) { return abs(a - b) <= t; }
int main(void) {
    uint8_t s[4 * 16], d[4 * 16]; int p[4];
    /* DXT1 8x8 -> 4x4: top blocks red, bottom blocks blue */
    blk1(s, 0xF800, 0xF800, 0); blk1(s + 8, 0xF800, 0xF800, 0); blk1(s + 16, 0x001F, 0x001F, 0); blk1(s + 24, 0x001F, 0x001F, 0);
    CHECK(sa2v_dxt_mip_next(D1, s, 8, 8, d, 4, 4) == 1);
    px1(d, 0, p); CHECK(near(p[0], 255, 8) && near(p[2], 0, 8));
    px1(d, 15, p); CHECK(near(p[0], 0, 8) && near(p[2], 255, 8));   /* bottom rows come from the blue blocks */
    /* 8x4 -> 4x2 (height 2 level: padding rows) */
    CHECK(sa2v_dxt_mip_next(D1, s, 8, 4, d, 4, 2) == 1);
    px1(d, 0, p); CHECK(near(p[0], 255, 8) && p[3] == 255);
    /* two-colour 4x4 -> 2x2: left red, right blue */
    uint32_t idx = 0; for (int i = 0; i < 16; i++) if ((i & 3) >= 2) idx |= 1u << (2 * i);
    blk1(s, 0xF800, 0x001F, idx);
    CHECK(sa2v_dxt_mip_next(D1, s, 4, 4, d, 2, 2) == 1);
    px1(d, 0, p); CHECK(near(p[0], 255, 12) && near(p[2], 0, 12));
    px1(d, 1, p); CHECK(near(p[0], 0, 12) && near(p[2], 255, 12));
    px1(d, 4, p); CHECK(near(p[0], 255, 12));            /* second row of the 2x2 */
    /* 2x2 -> 1x1: red + blue average */
    uint8_t d2[8]; CHECK(sa2v_dxt_mip_next(D1, d, 2, 2, d2, 1, 1) == 1);
    px1(d2, 0, p); CHECK(near(p[0], 128, 24) && near(p[2], 128, 24));
    /* DXT1 with a transparent texel: a 4x4 block, bottom half transparent -> 2x2 keeps transparency in the lower row */
    uint32_t it = 0; for (int i = 8; i < 16; i++) it |= 3u << (2 * i);
    blk1(s, 0x07E0, 0xFFFF, 0); /* c0 < c1: 3-colour mode, index 3 transparent */
    memcpy(s + 4, &it, 4);
    CHECK(sa2v_dxt_mip_next(D1, s, 4, 4, d, 2, 2) == 1);
    px1(d, 0, p); CHECK(p[3] == 255);
    px1(d, 2 * 4 + 0, p); CHECK(p[3] == 0);
    /* DXT5: alpha 255 top half, 0 bottom half (8-value mode), flat colour */
    uint8_t s5[16], d5[16]; memset(s5, 0, 16); s5[0] = 255; s5[1] = 0;
    uint64_t bits = 0; for (int i = 8; i < 16; i++) bits |= (uint64_t)1 << (3 * i);   /* index 1 = a1 = 0 */
    for (int i = 0; i < 6; i++) s5[2 + i] = (uint8_t)(bits >> (8 * i));
    blk1(s5 + 8, 0x07E0, 0x07E0, 0);
    CHECK(sa2v_dxt_mip_next(D5, s5, 4, 4, d5, 2, 2) == 1);
    CHECK(d5[0] > d5[1]);                                 /* 8-value mode */
    { uint64_t b2 = 0; for (int i = 0; i < 6; i++) b2 |= (uint64_t)d5[2 + i] << (8 * i); unsigned k0 = b2 & 7, k2 = (b2 >> 12) & 7; CHECK(k0 == 0 && k2 == 1); }
    px1(d5 + 8, 0, p); CHECK(near(p[1], 255, 8) && p[0] < 12);
    /* DXT3 alpha nibbles survive */
    uint8_t s3[16], d3[16]; memset(s3, 0xFF, 8); blk1(s3 + 8, 0xF800, 0xF800, 0);
    CHECK(sa2v_dxt_mip_next(D3, s3, 4, 4, d3, 2, 2) == 1);
    CHECK(d3[0] == 0xFF && d3[7] == 0xFF);
    /* unsupported format */
    CHECK(sa2v_dxt_mip_next(21, s, 4, 4, d, 2, 2) == 0);
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
