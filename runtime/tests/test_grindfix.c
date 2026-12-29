/* test_grindfix.c: Grind Input Fix (native/sa2v_grindfix.c): the vanilla stroke model, the fixed ramp, and the guest
 * memory rewrite after a model of GetPlayersInputData 0x441EF0 (addresses in sa2v_grindfix.c).
 * make -C runtime test-grindfix */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_grindfix.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define NEAR(a, b, e) (fabs((double)(a) - (double)(b)) <= (e))

#define PER    0x01DEFC1Cu
#define INP    0x01DEFAC0u
#define INPG   0x01DEFBA0u
#define STAT   0x0174AFFEu
#define THR    0x01DEFDA0u
#define THRV   0x0165DFD4u
#define GSIZE  0x01E00000u
static uint8_t *g;
static float rf(uint32_t a) { float f; memcpy(&f, g + a, 4); return f; }
static void wf(uint32_t a, float f) { memcpy(g + a, &f, 4); }
static void w16(uint32_t a, int v) { g[a] = (uint8_t)v; g[a + 1] = (uint8_t)((unsigned)v >> 8); }

/* model of 0x441EF0's outputs for players 0..7 (angle written as a marker, stroke = vanilla), then the wrapper */
static void frame(int opt, const int xy[2][2], int status, const int pstat[2]) {
    const float prev[2] = { rf(INPG + 4), rf(INPG + 12) };
    g[STAT] = (uint8_t)status; g[STAT + 1] = (uint8_t)pstat[0]; g[STAT + 2] = (uint8_t)pstat[1];
    for (uint32_t i = 0; i < 8; i++) {
        const int x = i < 2 ? xy[i][0] : 0, y = i < 2 ? xy[i][1] : 0;
        if (i < 2) { w16(PER + i * 0x34, x); w16(PER + i * 0x34 + 2, y); }
        const float s = sa2v_gf_stroke_vanilla(x, y);
        const uint32_t ang = 0x1234u + i;
        memcpy(g + INP + i * 8, &ang, 4); wf(INP + i * 8 + 4, s);
        const int on = status == 1 && g[STAT + 1 + i] == 1;
        const uint32_t ga = on ? ang : 0;
        const float old = rf(INPG + i * 8 + 4);
        memcpy(g + INPG + i * 8, &ga, 4); wf(INPG + i * 8 + 4, on ? s : 0.0f);
        g[THR + i] = (uint8_t)(rf(INPG + i * 8 + 4) >= rf(THRV) && old < rf(THRV));
    }
    sa2v_gf_after(g, prev, opt);
}

int main(void) {
    g = calloc(1, GSIZE);
    if (!g) return 1;
    wf(THRV, 0.5f);

    /* vanilla model: 125000 = 50^3 -> full at 14 + 50 = 64 of ~225 */
    CHECK(sa2v_gf_stroke_vanilla(0, 0) == 0.0f);
    CHECK(sa2v_gf_stroke_vanilla(14, -14) == 0.0f);
    CHECK(sa2v_gf_stroke_vanilla(64, 0) == 1.0f);
    CHECK(sa2v_gf_stroke_vanilla(0, -64) == 1.0f);
    CHECK(NEAR(sa2v_gf_stroke_vanilla(30, 0), 4096.0 / 125000.0, 1e-6));
    CHECK(NEAR(sa2v_gf_stroke_vanilla(15, 0), 1.0 / 125000.0, 1e-9));

    /* fixed ramp */
    CHECK(sa2v_gf_stroke(0, 0) == 0.0f && sa2v_gf_stroke(14, 14) == 0.0f && sa2v_gf_stroke(-14, 3) == 0.0f);
    CHECK(sa2v_gf_stroke(224, 0) == 1.0f && sa2v_gf_stroke(-225, 0) == 1.0f && sa2v_gf_stroke(0, 224) == 1.0f);
    CHECK(sa2v_gf_stroke(159, 159) == 1.0f && sa2v_gf_stroke(-159, 159) == 1.0f);           /* full diagonal */
    CHECK(NEAR(sa2v_gf_stroke(119, 0), 0.125, 1e-5));                                        /* half travel */
    CHECK(sa2v_gf_stroke(15, 0) > 0.0f && sa2v_gf_stroke(15, 0) < 1e-6f);
    float last = 0.0f; int mono = 1, below = 1;
    for (int v = 15; v <= 224; v++) {
        const float s = sa2v_gf_stroke(v, 0);
        if (s < last) mono = 0;
        if (s > sa2v_gf_stroke_vanilla(v, 0)) below = 0;
        last = s;
    }
    CHECK(mono && below);
    CHECK(NEAR(sa2v_gf_stroke(64, 0), pow(50.0 / 210.0, 3), 1e-6));   /* vanilla's "full" point: ~1.3 % now */
    printf("stroke at 25/50/75/100%% tilt: vanilla %.3f %.3f %.3f %.3f  fixed %.3f %.3f %.3f %.3f\n",
           sa2v_gf_stroke_vanilla(56, 0), sa2v_gf_stroke_vanilla(112, 0), sa2v_gf_stroke_vanilla(168, 0),
           sa2v_gf_stroke_vanilla(224, 0), sa2v_gf_stroke(56, 0), sa2v_gf_stroke(112, 0), sa2v_gf_stroke(168, 0),
           sa2v_gf_stroke(224, 0));

    /* guest memory: option off changes nothing */
    const int on2[2] = { 1, 1 };
    {
        const int xy[2][2] = { { 100, 0 }, { 0, -60 } };
        frame(0, xy, 1, on2);
        uint8_t *snap = malloc(0x80);
        memcpy(snap, g + INP, 0x40); memcpy(snap + 0x40, g + INPG, 0x40);
        const int xy2[2][2] = { { 100, 0 }, { 0, -60 } };
        frame(0, xy2, 1, on2);
        CHECK(memcmp(snap, g + INP, 0x40) == 0 && memcmp(snap + 0x40, g + INPG, 0x40) == 0);
        CHECK(rf(INPG + 4) == 1.0f && rf(INP + 4) == 1.0f);                 /* vanilla: 86 past the deadzone = full */
        free(snap);
    }
    /* option on: strokes rewritten, angles kept, players 2..7 untouched */
    {
        const int xy[2][2] = { { 119, 0 }, { 0, 0 } };
        wf(INPG + 4, 0.0f); wf(INPG + 12, 0.0f);
        frame(1, xy, 1, on2);
        uint32_t ang; memcpy(&ang, g + INPG, 4);
        CHECK(ang == 0x1234u);
        CHECK(NEAR(rf(INP + 4), 0.125, 1e-5) && NEAR(rf(INPG + 4), 0.125, 1e-5));
        CHECK(rf(INP + 12) == 0.0f && rf(INPG + 12) == 0.0f);
        CHECK(g[THR] == 0);                                                  /* vanilla would have thrust here */
        for (uint32_t i = 2; i < 8; i++) CHECK(rf(INP + i * 8 + 4) == 0.0f);
    }
    /* thrust: crossing 0.5 sets it once, staying above clears it */
    {
        const int full[2][2] = { { 224, 0 }, { 0, 0 } };
        frame(1, full, 1, on2);
        CHECK(rf(INPG + 4) == 1.0f && g[THR] == 1);
        frame(1, full, 1, on2);
        CHECK(g[THR] == 0);
        const int mid[2][2] = { { 150, 0 }, { 0, 0 } };                     /* (136/210)^3 = 0.27 */
        frame(1, mid, 1, on2);
        CHECK(rf(INPG + 4) < 0.5f && g[THR] == 0);
        frame(1, full, 1, on2);
        CHECK(g[THR] == 1);
    }
    /* input disabled (global or per player): input_data gets the fixed stroke, input_dataG stays 0, no thrust */
    {
        const int xy[2][2] = { { 224, 0 }, { 0, 200 } };
        const int p01[2] = { 1, 0 };
        frame(1, xy, 1, p01);
        CHECK(rf(INPG + 4) == 1.0f && rf(INPG + 12) == 0.0f && NEAR(rf(INP + 12), pow(186.0 / 210.0, 3), 1e-5) && g[THR + 1] == 0);
        frame(1, xy, 0, on2);
        CHECK(rf(INPG + 4) == 0.0f && rf(INPG + 12) == 0.0f && rf(INP + 4) == 1.0f && g[THR] == 0);
    }
    /* deadzone: nothing written (the game's zeros stay) */
    {
        const int xy[2][2] = { { 10, -12 }, { 0, 0 } };
        frame(1, xy, 1, on2);
        CHECK(rf(INP + 4) == 0.0f && rf(INPG + 4) == 0.0f);
        CHECK(sa2v_gf_after(g, (const float[2]){ 0, 0 }, 1) == 0);
    }
    free(g);
    printf(fails ? "test_grindfix: %d FAILED\n" : "test_grindfix: all passed\n", fails);
    return fails != 0;
}
