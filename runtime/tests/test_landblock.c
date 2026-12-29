/* test_landblock.c: sa2v_landblock.c on a fake guest memory image (make -C runtime test-landblock).
 * The cell lookup is checked against an independent reference (double maths, per-pixel unpacking written the other way
 * round) at 200k random points for 1 / 4 / 8-bit maps, plus hand cases (edges, outside, NaN, no map) and the union rules.
 * Mutants (SA2V_LBK_MUTANT=n in the reference) must fail, so the comparison has teeth. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_landblock.h"

#define MEM 0x02000000u
static uint8_t *g;
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static void w32(uint32_t va, uint32_t v) { memcpy(g + va, &v, 4); }
static void wf(uint32_t va, float v) { memcpy(g + va, &v, 4); }

#define DATA 0x00100000u
#define TAB  0x00200000u
#define CAMD 0x00300000u
#define PLYR 0x00300100u
static const float X0 = -2625.0f, Z0 = 17298.43359375f, CX = 34.3283576965332f, CZ = 34.41295623779297f;
static int W, H, BPP;
static uint32_t masks[256];

static void setup(int w, int h, int bpp, unsigned seed) {
    memset(g, 0, MEM); W = w; H = h; BPP = bpp;
    g[LBK_GRID_ON] = 1; w32(LBK_GRID_DATA, DATA); w32(LBK_GRID_TABLE, TAB);
    wf(LBK_GRID_X0, X0); wf(LBK_GRID_Z0, Z0); wf(LBK_GRID_CX, CX); wf(LBK_GRID_CZ, CZ);
    w32(LBK_GRID_W, (uint32_t)w); w32(LBK_GRID_H, (uint32_t)h); w32(LBK_GRID_BPP, (uint32_t)bpp);
    srand(seed);
    const int ncol = 1 << bpp;
    for (int i = 0; i < ncol; i++) { masks[i] = ((uint32_t)rand() << 16) ^ (uint32_t)rand(); w32(TAB + 8u * (uint32_t)i, 0xFF000000u | (uint32_t)i); w32(TAB + 8u * (uint32_t)i + 4u, masks[i]); }
    const int bytes = w * h * bpp / 8;
    for (int i = 0; i < bytes + 64; i++) g[DATA + (uint32_t)i] = (uint8_t)rand();
}
/* reference: pixel index of column c in row r, unpacked MSB-first */
static int ref_pixel(int c, int r, int mutant) {
    const long bit = ((long)r * W + c) * BPP;                 /* rows are packed, no padding */
    const uint8_t byte = g[DATA + (uint32_t)(bit / 8)];
    const int shift = 8 - BPP - (int)(bit % 8);
    int v = (byte >> shift) & ((1 << BPP) - 1);
    if (mutant == 1 && BPP == 4) v = byte & 0xF;              /* nibble order swapped */
    return v;
}
static uint32_t ref_cell(float x, float z, int *inside, int mutant) {
    *inside = 0;
    const float fx = (x - X0) / CX, fz = (z - Z0) / (mutant == 2 ? CZ : -CZ);
    if (!(fx >= 0 && fz >= 0 && fx <= W && fz <= H)) return 0;
    const int c = (int)floor((double)fx), r = (int)floor((double)fz);
    if (c >= W || r >= H) return 0;
    *inside = 1;
    return masks[ref_pixel(mutant == 3 ? c + 1 : c, r, mutant)];
}
static int compare_random(int n, int mutant) {
    int bad = 0;
    for (int i = 0; i < n; i++) {
        const float x = X0 - 100.0f + (float)rand() / RAND_MAX * (W * CX + 200.0f);
        const float z = Z0 + 100.0f - (float)rand() / RAND_MAX * (H * CZ + 200.0f);
        int a, b; const uint32_t m = sa2v_lbk_cell(g, x, z, &a), e = ref_cell(x, z, &b, mutant);
        if (m != e || a != b) bad++;
    }
    return bad;
}

int main(void) {
    g = calloc(1, MEM);
    if (!g) return 2;
    int in;
    /* 1. lookup vs the reference, three depths, + mutants */
    const int depths[3] = { 8, 4, 1 };
    for (int k = 0; k < 3; k++) {
        setup(64, 48, depths[k], 7u + (unsigned)k);
        const int bad = compare_random(200000, 0);
        CHECK(bad == 0, "%d-bit map: %d of 200000 random points differ from the reference", depths[k], bad);
        for (int mu = 1; mu <= 3; mu++) {
            if (mu == 1 && depths[k] != 4) continue;
            const int mb = compare_random(20000, mu);
            CHECK(mb > 0, "%d-bit map: mutant %d not detected", depths[k], mu);
        }
    }
    /* 2. hand cases on an 8-bit map */
    setup(64, 48, 8, 99u);
    g[DATA + 0] = 3; g[DATA + 5 * 64 + 7] = 9;
    CHECK(sa2v_lbk_cell(g, X0 + 0.5f * CX, Z0 - 0.5f * CZ, &in) == masks[3] && in, "first cell");
    CHECK(sa2v_lbk_cell(g, X0 + 7.5f * CX, Z0 - 5.5f * CZ, &in) == masks[9] && in, "cell (7, 5): rows run towards -z");
    CHECK(sa2v_lbk_cell(g, X0 - 1.0f, Z0 - 1.0f, &in) == 0 && !in, "left of the map: no extra blocks");
    CHECK(sa2v_lbk_cell(g, X0 + 1.0f, Z0 + 1.0f, &in) == 0 && !in, "above row 0 (z > origin): outside");
    CHECK(sa2v_lbk_cell(g, X0 + 64.0f * CX + 1.0f, Z0 - 1.0f, &in) == 0 && !in, "right of the map: outside");
    CHECK(sa2v_lbk_cell(g, X0 + 64.0f * CX, Z0 - 1.0f, &in) == 0 && !in, "x exactly at the width (stock reads the next row): outside here");
    CHECK(sa2v_lbk_cell(g, NAN, Z0 - 1.0f, &in) == 0 && !in, "NaN: outside");
    CHECK(sa2v_lbk_cell(g, INFINITY, Z0 - 1.0f, &in) == 0 && !in, "inf: outside");
    w32(LBK_GRID_BPP, 2);
    CHECK(sa2v_lbk_cell(g, X0 + 0.5f * CX, Z0 - 0.5f * CZ, &in) == 0 && in, "unsupported depth: mask 0 inside (0x47CA76)");
    w32(LBK_GRID_BPP, 8);
    g[LBK_GRID_ON] = 0;
    CHECK(sa2v_lbk_cell(g, X0 + 0.5f * CX, Z0 - 0.5f * CZ, &in) == 0 && !in, "no map loaded");
    g[LBK_GRID_ON] = 1; w32(LBK_GRID_TABLE, 0);
    CHECK(sa2v_lbk_cell(g, X0 + 0.5f * CX, Z0 - 0.5f * CZ, &in) == 0 && !in, "no colour table");
    w32(LBK_GRID_TABLE, TAB);
    /* 3. union: stock | the cell under that camera's player (the stock result is the camera's own cell) */
    for (int i = 0; i < 8; i++) w32(TAB + 8u * (uint32_t)i + 4u, 1u << (4 * i)), masks[i] = 1u << (4 * i);
    g[DATA + 1] = 1; g[DATA + 2] = 2; g[DATA + 64 + 3] = 5;
    w32(LBK_CAM_POS, CAMD); wf(CAMD, X0 + 1.5f * CX); wf(CAMD + 4, 999.0f); wf(CAMD + 8, Z0 - 0.5f * CZ);              /* cell (1, 0): not read */
    w32(LBK_PLAYERS, PLYR); wf(PLYR + 0x14, X0 + 2.5f * CX); wf(PLYR + 0x18, -5.0f); wf(PLYR + 0x1C, Z0 - 0.5f * CZ); /* cell (2, 0) */
    uint32_t cells;
    CHECK(sa2v_lbk_union(g, 0x80000000u, 0, &cells) == (0x80000000u | 0x100u) && cells == 0x100u, "stock | player cell (got cells %08x)", cells);
    CHECK(sa2v_lbk_union(g, 0x100u, 0, &cells) == 0x100u, "player in the camera's cell: unchanged");
    CHECK(sa2v_lbk_union(g, 0xFFFFFFFFu, 0, NULL) == 0xFFFFFFFFu, "all blocks stays all blocks");
    CHECK(sa2v_lbk_union(g, 0x5u, 1, &cells) == 0x5u && cells == 0, "camera 1 has no player: stock");
    w32(LBK_PLAYERS + 4, PLYR + 0x40); wf(PLYR + 0x40 + 0x14, X0 + 3.5f * CX); wf(PLYR + 0x40 + 0x1C, Z0 - 1.5f * CZ);   /* cell (3, 1) */
    CHECK(sa2v_lbk_union(g, 0x2u, 1, &cells) == (0x2u | 0x100000u) && cells == 0x100000u, "camera 1: player 1's cell (got %08x)", cells);
    CHECK(sa2v_lbk_union(g, 0x2u, 7, &cells) == 0x2u && cells == 0, "camera index out of range: stock");
    wf(PLYR + 0x14, X0 - 500.0f);
    CHECK(sa2v_lbk_union(g, 0x2u, 0, &cells) == 0x2u && cells == 0, "player outside the map adds nothing");
    wf(PLYR + 0x14, NAN);
    CHECK(sa2v_lbk_union(g, 0x2u, 0, &cells) == 0x2u && cells == 0, "player position NaN adds nothing");
    wf(PLYR + 0x14, X0 + 2.5f * CX);
    g[LBK_GRID_ON] = 0;
    CHECK(sa2v_lbk_union(g, 0x2u, 0, &cells) == 0x2u && cells == 0, "no map: stock");
    printf("test_landblock: %d checks, %d failed\n", checks, fails);
    free(g);
    return fails != 0;
}
