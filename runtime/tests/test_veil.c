/* test_veil.c: the picker veil's pure parts (runtime/native/sa2v_veil.h): the marker, the PAK bytes, the blur + tint, and what the capture costs on the host.
 *   test_veil                       checks + timing
 *   test_veil PY.pak                also: the C PAK is byte-identical to tools/ui/make_veil_pak.py's
 *   test_veil PY.pak IN.rgb OUT.rgb also: IN = 960 x 544 raw RGB (a screenshot) -> OUT = 240 x 136 raw RGB veil (compared with PIL by the caller) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "sa2v_veil.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }

static uint32_t out[SA2V_VEIL_W * SA2V_VEIL_H], tmp[SA2V_VEIL_W * SA2V_VEIL_H];
static uint32_t fb[SA2V_VEIL_SRC_W * SA2V_VEIL_SRC_H];

static uint32_t abgr(uint32_t r, uint32_t g, uint32_t b) { return 0xFF000000u | b << 16 | g << 8 | r; }

int main(int argc, char **argv) {
    /* marker */
    const uint32_t m[2] = { SA2V_VEIL_MAGIC0, SA2V_VEIL_MAGIC1 };
    CHECK(sa2v_veil_is_marker(m, 8), "marker not recognised");
    CHECK(!sa2v_veil_is_marker(m, 4) && !sa2v_veil_is_marker(NULL, 8), "short / NULL data accepted");
    const uint32_t z[2] = { 0, 0 };
    CHECK(!sa2v_veil_is_marker(z, 8), "zero texels accepted as the marker");

    /* PAK */
    const size_t need = sa2v_veil_pak_make(NULL, 0);
    uint8_t *pak = malloc(need);
    CHECK(need == 131003u, "pak size %zu", need);
    CHECK(sa2v_veil_pak_make(pak, need - 1) == 0, "too-small buffer accepted");
    CHECK(sa2v_veil_pak_make(pak, need) == need, "pak written");
    CHECK(sa2v_veil_is_marker(pak + need - SA2V_VEIL_W * SA2V_VEIL_H * 4u, 8), "the pak's first texel is not the marker");
    if (argc > 1) {
        FILE *f = fopen(argv[1], "rb");
        if (!f) { printf("FAIL cannot open %s\n", argv[1]); fails++; }
        else {
            uint8_t *py = malloc(need + 1); const size_t n = fread(py, 1, need + 1, f); fclose(f);
            CHECK(n == need && !memcmp(py, pak, need), "the C pak differs from tools/ui/make_veil_pak.py (size %zu vs %zu)", n, need);
            if (n == need && memcmp(py, pak, need)) { for (size_t i = 0; i < need; i++) if (py[i] != pak[i]) { printf("  first difference at byte %zu: py %02x c %02x\n", i, py[i], pak[i]); break; } }
            free(py);
        }
    }
    free(pak);

    /* a flat screen stays flat: 0.38 x colour + 0.62 x tint (rounded) */
    for (size_t i = 0; i < SA2V_VEIL_SRC_W * SA2V_VEIL_SRC_H; i++) fb[i] = abgr(200, 40, 100);
    sa2v_veil_build(fb, SA2V_VEIL_SRC_W, out, tmp);
    const uint32_t er = (200u * 97u + 20u * 159u + 128u) >> 8, eg = (40u * 97u + 80u * 159u + 128u) >> 8, eb = (100u * 97u + 170u * 159u + 128u) >> 8;
    const uint32_t want = 0xFF000000u | er << 16 | eg << 8 | eb;
    int bad = 0; for (size_t i = 0; i < SA2V_VEIL_W * SA2V_VEIL_H; i++) bad += out[i] != want;
    CHECK(!bad, "%d texels of a flat screen differ from %08x (first %08x)", bad, want, out[0]);

    /* a white / black split: monotone across the edge, symmetric about it, no ringing, and about sigma 22 px wide */
    for (uint32_t y = 0; y < SA2V_VEIL_SRC_H; y++) for (uint32_t x = 0; x < SA2V_VEIL_SRC_W; x++) fb[y * SA2V_VEIL_SRC_W + x] = x < 480 ? abgr(255, 255, 255) : abgr(0, 0, 0);
    sa2v_veil_build(fb, SA2V_VEIL_SRC_W, out, tmp);
    {   /* pt1205j CW veil grab: sample + finish gives exactly the same picture as build */
        static uint32_t o2[SA2V_VEIL_W * SA2V_VEIL_H];
        sa2v_veil_sample(fb, SA2V_VEIL_SRC_W, o2); sa2v_veil_finish(o2, tmp);
        CHECK(!memcmp(o2, out, sizeof o2), "sa2v_veil_sample + sa2v_veil_finish differ from sa2v_veil_build");
        sa2v_veil_sample(fb, SA2V_VEIL_SRC_W, o2); sa2v_veil_finish_k(o2, tmp, SA2V_VEIL_TINT_A, 256u);
        CHECK(!memcmp(o2, out, sizeof o2), "sa2v_veil_finish_k(stock alpha, gain 1) differs from sa2v_veil_finish");
    }
    const uint32_t row = 68u * SA2V_VEIL_W;
    int mono = 1; for (uint32_t x = 1; x < SA2V_VEIL_W; x++) if ((out[row + x] & 255u) > (out[row + x - 1] & 255u)) mono = 0;
    CHECK(mono, "the blurred edge is not monotone");
    CHECK((out[row + 5] & 255u) == (out[row + 2] & 255u) || (out[row + 5] & 255u) <= (255u * 97u + 170u * 159u + 128u) >> 8, "left plateau above the white mix");
    const int lo = (int)(out[row + 120 - 8] & 255u), hi = (int)(out[row + 120 + 7] & 255u), mid = (int)(out[row + 119] & 255u);
    int w10 = 0, w90 = 0;   /* 10-90 % width of the edge in texels (a Gaussian of sigma s is 2.563 s wide: 14 texels for s = 5.48) */
    const int top = (int)(out[row] & 255u), bot = (int)(out[row + SA2V_VEIL_W - 1] & 255u);
    for (uint32_t x = 0; x < SA2V_VEIL_W; x++) { const int v = (int)(out[row + x] & 255u); if (v >= bot + (top - bot) * 9 / 10) w90 = (int)x; if (v >= bot + (top - bot) / 10) w10 = (int)x; }
    printf("edge: plateau %d / %d, middle %d, 10-90 %% width %d texels (a sigma 22 px blur: 14), lo %d hi %d\n", top, bot, mid, w10 - w90, lo, hi);
    CHECK(w10 - w90 >= 12 && w10 - w90 <= 16, "edge width %d texels", w10 - w90);
    const int mid2 = (mid + (int)(out[row + 120] & 255u)) / 2;
    CHECK(abs((top - mid2) - (mid2 - bot)) <= 3, "the edge is not centred (%d %d %d)", top, mid2, bot);

    /* what the capture costs on this host (the Vita is slower: UNVERIFIED, see the report) */
    const double t0 = now_ms(); const int N = 50;
    for (int i = 0; i < N; i++) sa2v_veil_build(fb, SA2V_VEIL_SRC_W, out, tmp);
    printf("build: %.3f ms per capture (sample + 3 x 2 box passes + tint) on this host\n", (now_ms() - t0) / N);

    if (argc > 3) {
        FILE *f = fopen(argv[2], "rb"); uint8_t *rgb = malloc(SA2V_VEIL_SRC_W * SA2V_VEIL_SRC_H * 3u);
        if (!f || fread(rgb, 3, SA2V_VEIL_SRC_W * SA2V_VEIL_SRC_H, f) != SA2V_VEIL_SRC_W * SA2V_VEIL_SRC_H) { printf("FAIL cannot read %s\n", argv[2]); fails++; }
        else {
            fclose(f);
            for (size_t i = 0; i < SA2V_VEIL_SRC_W * SA2V_VEIL_SRC_H; i++) fb[i] = abgr(rgb[3 * i], rgb[3 * i + 1], rgb[3 * i + 2]);
            sa2v_veil_build(fb, SA2V_VEIL_SRC_W, out, tmp);
            FILE *o = fopen(argv[3], "wb");
            for (size_t i = 0; i < SA2V_VEIL_W * SA2V_VEIL_H; i++) { const uint8_t px[3] = { (uint8_t)(out[i] >> 16), (uint8_t)(out[i] >> 8), (uint8_t)out[i] }; fwrite(px, 1, 3, o); }
            fclose(o);
        }
        free(rgb);
    }
    printf(fails ? "test_veil: %d FAILED\n" : "test_veil: all checks passed\n", fails);
    return fails != 0;
}
