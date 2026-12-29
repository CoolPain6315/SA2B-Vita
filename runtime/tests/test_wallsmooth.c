/* test_wallsmooth.c: velocity maths + guest-memory decision of Smoother Wall Collisions (native/sa2v_wallsmooth.c).
 * make -C runtime test-wallsmooth */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_wallsmooth.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
static int near(float a, float b) { return fabsf(a - b) <= 1e-4f * (1.0f + fabsf(b)); }

#define TWP 0x01D00000u
#define VEL 0x01D00100u
#define PWP 0x01DE0000u
static uint8_t *g;
static void wf(uint32_t a, float v) { memcpy(g + a, &v, 4); }
static float rf(uint32_t a) { float v; memcpy(&v, g + a, 4); return v; }

/* a wall along the z axis, normal +x; the player runs mostly along +z and grazes it from +x side moving -x */
static void glancing(void) {
    const float b[3] = { -2.0f, 0.0f, 9.0f };              /* |b_h| = 9.22, cos to normal = 0.217: glancing */
    const float n[3] = { 1.0f, 0.0f, 0.0f };
    float a[3] = { 0.0f, -0.3f, 1.0f };                    /* game left almost nothing */
    CHECK(sa2v_ws_adjust(b, a, n, SA2V_WS_KEEP) == 1);
    const float sb = sqrtf(4.0f + 81.0f);
    CHECK(near(a[0], 0.0f));                               /* nothing into the wall */
    CHECK(near(a[2], sb * SA2V_WS_KEEP));                  /* speed kept along the wall, decayed */
    CHECK(a[1] == -0.3f);                                  /* vertical untouched */
    /* tilted normal (slope-ish wall, ny = 0.5): horizontal part 0.866 >= 0.8 counts as a wall */
    const float n2[3] = { 0.866f, 0.5f, 0.0f };
    float a2[3] = { 0.0f, 0.0f, 1.0f };
    CHECK(sa2v_ws_adjust(b, a2, n2, SA2V_WS_KEEP) == 1 && near(a2[2], sb * SA2V_WS_KEEP));
    /* push away from the wall is kept */
    float a3[3] = { 0.4f, 0.0f, 1.0f };
    CHECK(sa2v_ws_adjust(b, a3, n, SA2V_WS_KEEP) == 1 && near(a3[0], 0.4f) && near(a3[2], sb * SA2V_WS_KEEP));
    /* repeated contact decays: 60 ticks along the wall -> 0.98^60 */
    float v[3] = { -1.0f, 0.0f, 10.0f };
    for (int i = 0; i < 60; i++) {
        float after[3] = { 0.0f, 0.0f, v[2] * 0.2f };      /* game keeps 20 % each tick */
        CHECK(sa2v_ws_adjust(v, after, n, SA2V_WS_KEEP) == 1);
        v[0] = -0.2f; v[2] = after[2];                     /* next tick pushes slightly into the wall again */
    }
    CHECK(v[2] < 10.0f * 0.35f && v[2] > 10.0f * 0.25f);
}

static void unchanged_cases(void) {
    const float n[3] = { 1.0f, 0.0f, 0.0f };
    float a[3] = { 0.1f, 0.0f, 0.2f };
    const float headon[3] = { -9.0f, 0.0f, 2.0f };          /* cos 0.976: head-on */
    CHECK(sa2v_ws_adjust(headon, a, n, SA2V_WS_KEEP) == 0 && a[0] == 0.1f && a[2] == 0.2f);
    const float b45[3] = { -5.0f, 0.0f, 5.0f };             /* 45 deg: still head-on by our rule (cos .707 > .5) */
    CHECK(sa2v_ws_adjust(b45, a, n, SA2V_WS_KEEP) == 0);
    const float away[3] = { 2.0f, 0.0f, 9.0f };             /* moving away from the wall */
    CHECK(sa2v_ws_adjust(away, a, n, SA2V_WS_KEEP) == 0);
    const float slow[3] = { -0.1f, 0.0f, 0.3f };            /* standing still */
    CHECK(sa2v_ws_adjust(slow, a, n, SA2V_WS_KEEP) == 0);
    const float floorn[3] = { 0.0f, 1.0f, 0.0f }, b[3] = { -2.0f, 0.0f, 9.0f };
    CHECK(sa2v_ws_adjust(b, a, floorn, SA2V_WS_KEEP) == 0);   /* floor normal: not a wall */
    const float zero[3] = { 0, 0, 0 };
    CHECK(sa2v_ws_adjust(b, a, zero, SA2V_WS_KEEP) == 0);     /* no wall this tick */
    float kept[3] = { 0.0f, 0.0f, 9.2f };                       /* game kept the speed: never lowered */
    CHECK(sa2v_ws_adjust(b, kept, n, SA2V_WS_KEEP) == 0 && kept[2] == 9.2f);
    const float nanb[3] = { NAN, 0.0f, 1.0f };
    CHECK(sa2v_ws_adjust(nanb, a, n, SA2V_WS_KEEP) == 0);
}

static void setup(int charid, int ground) {
    memset(g + TWP, 0, 0x40); memset(g + VEL, 0, 0x10); memset(g + PWP, 0, 0x100);
    g[PWP + 1] = (uint8_t)charid;
    g[TWP + 4] = ground ? 1 : 0;
    wf(PWP + 0x70, 1.0f);                                   /* wall normal +x */
    wf(VEL, 0.0f); wf(VEL + 4, 0.0f); wf(VEL + 8, 1.0f);    /* game's result */
}

static void guest(void) {
    const float before[3] = { -2.0f, 0.0f, 9.0f };
    /* off = identity */
    setup(0, 1);
    CHECK(sa2v_ws_after(0, g, TWP, VEL, PWP, before, 1) == 0 && rf(VEL + 8) == 1.0f && rf(VEL) == 0.0f);
    /* on: Sonic(0) Shadow(1) Knuckles(4) Rouge(5) changed; Tails 2, Eggman 3, mechs 6/7 not */
    for (int id = 0; id < 8; id++) {
        setup(id, 1);
        const int want = id == 0 || id == 1 || id == 4 || id == 5;
        CHECK(sa2v_ws_after(1, g, TWP, VEL, PWP, before, 1) == want);
        CHECK(want ? near(rf(VEL + 8), sqrtf(85.0f) * SA2V_WS_KEEP) : rf(VEL + 8) == 1.0f);
    }
    setup(0, 0);                                            /* airborne: unchanged */
    CHECK(sa2v_ws_after(1, g, TWP, VEL, PWP, before, 1) == 0 && rf(VEL + 8) == 1.0f);
    setup(0, 1);                                            /* game bump result 2: unchanged */
    CHECK(sa2v_ws_after(1, g, TWP, VEL, PWP, before, 2) == 0 && rf(VEL + 8) == 1.0f);
    setup(0, 1);
    CHECK(sa2v_ws_after(1, g, TWP, 0, PWP, before, 1) == 0);
    /* only vel x / z written: nothing else in the image changes */
    setup(4, 1);
    uint8_t *copy = malloc(0x02000000u); memcpy(copy, g, 0x02000000u);
    CHECK(sa2v_ws_after(1, g, TWP, VEL, PWP, before, 1) == 1);
    size_t diffs = 0;
    for (uint32_t i = 0; i < 0x02000000u; i++)
        if (g[i] != copy[i] && !(i >= VEL && i < VEL + 4) && !(i >= VEL + 8 && i < VEL + 12)) diffs++;
    CHECK(diffs == 0);
    free(copy);
}

int main(void) {
    g = calloc(1, 0x02000000u);
    if (!g) return 2;
    glancing();
    unchanged_cases();
    guest();
    free(g);
    printf(fails ? "test_wallsmooth: %d FAIL\n" : "test_wallsmooth: all passed%.0d\n", fails);
    return fails != 0;
}
