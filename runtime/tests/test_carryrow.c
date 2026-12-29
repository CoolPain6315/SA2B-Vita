/* test_carryrow.c: sa2v_carryrow.c on a synthetic guest image (no game data).
 * A small model of the stock exec 0x487390 (the slide/timer part, from the disassembly quoted in sa2v_carryrow.c) shows the
 * symptom (NaN slide phase -> the newest timer stays 30 -> the live row 0x4876B7 skips it) and that the guard ends it. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_carryrow.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint8_t *g;
static uint32_t B(int k) { return SA2V_CARRYROW_BLOCK0 + (uint32_t)k * SA2V_CARRYROW_STRIDE; }
static void wf(uint32_t va, float f) { memcpy(g + va, &f, 4); }
static float rf(uint32_t va) { float f; memcpy(&f, g + va, 4); return f; }
static void wi(uint32_t va, int32_t v) { memcpy(g + va, &v, 4); }
static int32_t ri(uint32_t va) { int32_t v; memcpy(&v, g + va, 4); return v; }
static void append(int k, int32_t id) {             /* 0x4872F0 for count < 10 */
    const int32_t c = ri(B(k) + 0xA0u);
    wi(B(k) + 0x50u + (uint32_t)c * 8u, id); wi(B(k) + 0x54u + (uint32_t)c * 8u, 30); wi(B(k) + 0xA0u, c + 1); wf(B(k) + 0xACu, 0.0f);
}
static void exec_tick(int k) {                       /* 0x487390, animate branch only (newest timer > 0) */
    const int32_t c = ri(B(k) + 0xA0u);
    if (c <= 0 || ri(B(k) + 0x4Cu + (uint32_t)c * 8u) <= 0) return;
    float x = rf(B(k) + 0xA4u) + 0.1f; wf(B(k) + 0xA4u, x);
    if (!(x >= 1.0f)) return;                        /* fcomp + testb $1,%ah: NaN takes this exit too */
    wf(B(k) + 0xA4u, 0.04f);
    for (int32_t i = 0; i < c; i++) { const uint32_t t = B(k) + 0x54u + (uint32_t)i * 8u; if (ri(t) > 0) wi(t, ri(t) - 1); }
}
static int live_drawn(int k) {                       /* 0x4876B7 loop: entries with timer < 30 */
    int n = 0; const int32_t c = ri(B(k) + 0xA0u);
    for (int32_t i = 0; i < c; i++) if (ri(B(k) + 0x54u + (uint32_t)i * 8u) < 30) n++;
    return n;
}
static void reset_stage(void) { memset(g + B(0), 0, 2 * SA2V_CARRYROW_STRIDE); }
static char last[256];
static void logf_(const char *l) { snprintf(last, sizeof last, "%s", l); }

int main(void) {
    g = calloc(1, 0x02000000u);
    if (!g) return 2;
    sa2v_carryrow_set_log(logf_);

    /* 1. float classification */
    CHECK(sa2v_carryrow_bad_float(NAN)); CHECK(sa2v_carryrow_bad_float(INFINITY)); CHECK(sa2v_carryrow_bad_float(-1e30f));
    CHECK(!sa2v_carryrow_bad_float(0.0f)); CHECK(!sa2v_carryrow_bad_float(0.94f)); CHECK(!sa2v_carryrow_bad_float(-0.3f));

    /* 2. healthy row: nothing changed, nothing logged, the drive shows after its slide */
    reset_stage(); append(0, 0x15);
    for (int f = 0; f < 400; f++) { sa2v_carryrow_frame(g, 1); exec_tick(0); }
    CHECK(live_drawn(0) == 1); CHECK(last[0] == 0);

    /* 3. the symptom without the guard: NaN slide phase -> the drive never shows (pause would still list it) */
    sa2v_carryrow_frame(g, 0); reset_stage(); wf(B(0) + 0xA4u, NAN); append(0, 0x16);
    sa2v_carry_row = 0;
    for (int f = 0; f < 400; f++) { sa2v_carryrow_frame(g, 1); exec_tick(0); }
    CHECK(live_drawn(0) == 0); CHECK(ri(B(0) + 0xA0u) == 1);
    CHECK(strstr(last, "stuck") != NULL);           /* diagnostic still reports it, once */
    CHECK(isnan(rf(B(0) + 0xA4u)));                 /* repair off: untouched */

    /* 4. with the guard: repaired on the next frame, logged once with the old bits, the drive shows */
    last[0] = 0; sa2v_carry_row = 1;
    for (int f = 0; f < 400; f++) { sa2v_carryrow_frame(g, 1); exec_tick(0); }
    CHECK(live_drawn(0) == 1); CHECK(!isnan(rf(B(0) + 0xA4u)));
    CHECK(strstr(last, "reset non-finite") != NULL && strstr(last, "7fc00000") != NULL);

    /* 5. dark-side block (Eggman / Shadow / Rouge) and +A8 / +AC are covered too; legit values are left alone */
    sa2v_carryrow_frame(g, 0); reset_stage(); last[0] = 0;
    wf(B(1) + 0xA8u, INFINITY); wf(B(1) + 0xACu, -1e20f); wf(B(1) + 0xA4u, 0.5f); append(1, 0x17);
    sa2v_carryrow_frame(g, 1);
    CHECK(rf(B(1) + 0xA8u) == 0.0f && rf(B(1) + 0xACu) == 0.0f && rf(B(1) + 0xA4u) == 0.5f);
    CHECK(strstr(last, "block 1") != NULL);

    /* 6. outside a stage nothing is touched */
    wf(B(0) + 0xA4u, NAN); sa2v_carryrow_frame(g, 0); CHECK(isnan(rf(B(0) + 0xA4u)));

    printf("test_carryrow: %d checks, %d failed\n", checks, fails);
    free(g);
    return fails != 0;
}
