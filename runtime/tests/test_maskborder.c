/* test_maskborder.c: shadow-mask BORDER emulation (run.cfg mask_border, sa2v_gxm_util.h; the GXM sampling itself is Vita-only).
 * The game samples its projected-shadow masks with D3DTADDRESS_BORDER, border colour 0; GXM rejects the border modes there, so
 * the backend samples with CLAMP. Modelled here:
 *  (1) the mechanism: a mask whose shadow touches the top edge; CLAMP returns the edge texel (shadow) for receivers above the
 *      top edge, where BORDER returns 0: a dark band over everything beyond that edge (the Chao Karate "two black squares"
 *      HYPOTHESIS: two fighters, two masks);
 *  (2) the fix: the ring rectangles of sa2v_gxm_border_ring, rasterised as the backend's clear quads (pixel centres), cover
 *      exactly the outermost texel ring for the 512 / 384 / 256 / 64 surfaces (mask_res) of a 512x512 D3D texture;
 *  (3) after the ring clear, CLAMP == BORDER(0) for every outside coordinate (nearest and bilinear), inside texels other than
 *      the ring are unchanged;
 *  (4) sa2v_gxm_edge_count (mask_border=2 readback) counts the shadow texels on the ring (ABGR8 and U8 layouts), 0 after the fix. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "../gxm/sa2v_gxm_util.h"

static unsigned fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

enum { MAXW = 512 };
static uint8_t mask[MAXW * MAXW], orig[MAXW * MAXW];

/* D3D sampling of an n x n single-channel mask at (u, v) */
static float texel(const uint8_t *m, int n, int x, int y, int border) {
    if (x < 0 || y < 0 || x >= n || y >= n) {
        if (border) return 0.0f;
        x = x < 0 ? 0 : x >= n ? n - 1 : x; y = y < 0 ? 0 : y >= n ? n - 1 : y;
    }
    return m[y * n + x] / 255.0f;
}
static float sample(const uint8_t *m, int n, float u, float v, int border, int bilinear) {
    if (!bilinear) return texel(m, n, (int)floorf(u * n), (int)floorf(v * n), border);
    const float x = u * n - 0.5f, y = v * n - 0.5f; const int x0 = (int)floorf(x), y0 = (int)floorf(y); const float fx = x - x0, fy = y - y0;
    return (texel(m, n, x0, y0, border) * (1 - fx) + texel(m, n, x0 + 1, y0, border) * fx) * (1 - fy) +
           (texel(m, n, x0, y0 + 1, border) * (1 - fx) + texel(m, n, x0 + 1, y0 + 1, border) * fx) * fy;
}
/* the backend's clear quad for D3D rect r on a gw x gh surface shown as dw x dh: texels whose centre lies inside */
static void raster(uint8_t *m, uint32_t gw, uint32_t gh, uint32_t dw, uint32_t dh, const sa2v_gxm_irect *r, uint8_t val) {
    for (uint32_t y = 0; y < gh; y++)
        for (uint32_t x = 0; x < gw; x++) {
            const float cx = (x + 0.5f) * dw / gw, cy = (y + 0.5f) * dh / gh;
            if (cx >= r->left && cx < r->right && cy >= r->top && cy < r->bottom) m[y * gw + x] = val;
        }
}
static int on_ring(uint32_t x, uint32_t y, uint32_t w, uint32_t h) { return x == 0 || y == 0 || x + 1 == w || y + 1 == h; }

static void run(uint32_t n) {
    /* a shadow blob (1.0) reaching the top edge and the left edge (a pose that leaves the projector's footprint), the rest clear */
    memset(mask, 0, sizeof mask);
    for (uint32_t y = 0; y < n / 4; y++) for (uint32_t x = n * 3 / 10; x < n / 2; x++) mask[y * n + x] = 255;
    for (uint32_t y = n / 3; y < n / 2; y++) for (uint32_t x = 0; x < n / 5; x++) mask[y * n + x] = 255;
    memcpy(orig, mask, sizeof mask);
    /* (1) the bug: above the top edge, in the blob's columns */
    const float ub = 0.4f;
    CHECK(sample(mask, (int)n, ub, -0.3f, 0, 0) == 1.0f && sample(mask, (int)n, ub, -0.3f, 1, 0) == 0.0f,
          "n=%u: CLAMP should smear the edge shadow above the mask (got %.2f) while BORDER gives 0", n, sample(mask, (int)n, ub, -0.3f, 0, 0));
    uint32_t edge0 = sa2v_gxm_edge_count(mask, n, n, n, 1);
    uint32_t ring_shadow = 0; for (uint32_t y = 0; y < n; y++) for (uint32_t x = 0; x < n; x++) ring_shadow += on_ring(x, y, n, n) && mask[y * n + x];
    CHECK(edge0 == ring_shadow && edge0 > 0, "n=%u: edge_count %u, ring shadow texels %u", n, edge0, ring_shadow);
    /* the ABGR8 layout (4 bytes, .x first) gives the same count */
    static uint8_t abgr[MAXW * MAXW * 4];
    for (uint32_t i = 0; i < n * n; i++) { abgr[4 * i] = mask[i]; abgr[4 * i + 1] = 7; abgr[4 * i + 2] = 9; abgr[4 * i + 3] = 255; }
    CHECK(sa2v_gxm_edge_count(abgr, n, n, n, 4) == edge0, "n=%u: ABGR8 edge count %u, want %u", n, sa2v_gxm_edge_count(abgr, n, n, n, 4), edge0);
    /* (2) the ring rectangles, as the backend draws them: GXM surface pixels (the target's scale forced to 1), n x n surface */
    sa2v_gxm_irect r[4];
    const int th = sa2v_gxm_border_ring(n, n, r);
    CHECK(th == 1, "n=%u: ring helper returned %d", n, th);
    static uint8_t cov[MAXW * MAXW];
    memset(cov, 0, sizeof cov);
    for (int i = 0; i < 4; i++) raster(cov, n, n, n, n, &r[i], 1);
    uint32_t miss = 0, extra = 0;
    for (uint32_t y = 0; y < n; y++) for (uint32_t x = 0; x < n; x++) { if (on_ring(x, y, n, n) && !cov[y * n + x]) miss++; if (!on_ring(x, y, n, n) && cov[y * n + x]) extra++; }
    CHECK(miss == 0 && extra == 0, "n=%u: ring rects miss %u ring texels, cover %u interior texels", n, miss, extra);
    /* (3) after the ring clear: CLAMP == BORDER(0) outside [0,1], interior unchanged */
    for (int i = 0; i < 4; i++) raster(mask, n, n, n, n, &r[i], 0);
    uint32_t bad = 0, inside_changed = 0;
    for (int bl = 0; bl < 2; bl++)
        for (int k = -40; k <= 140; k++)
            for (int j = -40; j <= 140; j++) {
                const float u = k / 100.0f, v = j / 100.0f;
                if (u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f) continue;
                if (fabsf(sample(mask, (int)n, u, v, 0, bl) - sample(mask, (int)n, u, v, 1, bl)) > 1e-6f) bad++;
            }
    for (uint32_t y = 1; y + 1 < n; y++) for (uint32_t x = 1; x + 1 < n; x++) inside_changed += mask[y * n + x] != orig[y * n + x];
    CHECK(bad == 0, "n=%u: %u outside samples still differ from BORDER(0) after the ring clear", n, bad);
    CHECK(inside_changed == 0, "n=%u: %u interior texels changed", n, inside_changed);
    /* (4) readback after the fix */
    CHECK(sa2v_gxm_edge_count(mask, n, n, n, 1) == 0, "n=%u: edge count after the ring clear %u", n, sa2v_gxm_edge_count(mask, n, n, n, 1));
    printf("n=%u: edge shadow texels before %u, outside samples differing from BORDER(0) after the ring clear: %u\n", n, edge0, bad);
}

int main(void) {
    run(512); run(384); run(256); run(64);   /* mask_res surfaces of the 512x512 masks */
    /* degenerate input */
    sa2v_gxm_irect r[4];
    CHECK(sa2v_gxm_border_ring(0, 512, r) == 0 && sa2v_gxm_border_ring(2, 2, r) == 0, "degenerate surfaces must give no ring");
    CHECK(sa2v_gxm_edge_count(NULL, 8, 8, 8, 1) == 0, "NULL memory");
    printf("test_maskborder: %u checks, %u failed\n", checks, fails);
    return fails != 0;
}
