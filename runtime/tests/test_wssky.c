/* test_wssky.c: host unit test of runtime/native/sa2v_wssky.c (opening-event backdrop poster widened on a 16:9 screen).
 * The translated 0x780870 is a stub that plays the chunk-model draws of one tree walk through the hook that
 * sub_42d500 (sa2v_native_ninja2.c) calls, and records the matrix x row each model draw sees. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sa2v_guestcall.h"

extern int sa2v_ws_sky;
extern int sa2v_ws_sky_active;
extern unsigned sa2v_ws_sky_hits;
float sa2v_ws_sky_k(float w, float h);
void *sub_780870(void *state, uint32_t pc, void *memory);
void sa2v_ws_sky_chunk(uint8_t *g, uint32_t model, int enter);

#define GUEST_SIZE 0x01DB2000u
#define MPTR 0x01A557FCu
#define MAT  0x01C00000u
#define MOD_BACK 0x01C10000u     /* backdrop poster model (matching content) */
#define MOD_CHAR 0x01C11000u     /* character model (any other content) */
#define MOD_EYE  0x01C12000u     /* a model whose lists start like the poster's but differ later */
static uint8_t *g;
static uint8_t state[4096];
static unsigned stub_calls, stub_active; static uint32_t stub_eax = 0x1234;
static float seen_back[12], seen_char[12], seen_eye[12]; static int back_n, char_n, eye_n;
static int failed, checks;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static void wf(uint32_t va, float f) { memcpy(g + va, &f, 4); }
static void draw_model(uint32_t model, float *seen, int *n) {
    if (sa2v_ws_sky_active) sa2v_ws_sky_chunk(g, model, 1);          /* as sub_42d500 does */
    memcpy(seen, g + gc_rd32(g + MPTR), 48); (*n)++;
    if (sa2v_ws_sky_active) sa2v_ws_sky_chunk(g, model, 0);
}
void *wsk_780870(void *st, uint32_t pc, void *mem) {
    (void)pc; stub_calls++; stub_active = (unsigned)sa2v_ws_sky_active;
    draw_model(MOD_CHAR, seen_char, &char_n);
    draw_model(MOD_BACK, seen_back, &back_n);
    draw_model(MOD_EYE, seen_eye, &eye_n);
    draw_model(MOD_CHAR, seen_char, &char_n);
    gc_wr32((uint8_t *)st + GC_EAX, stub_eax); return mem;
}

static const float M0[12] = {0.5f, -0.25f, 2.0f, 10.0f,  0.1f, 0.9f, 0.3f, -7.0f,  0.2f, 0.4f, 1.5f, 3.0f};
static void make_model(uint32_t m, int poster) {
    const uint32_t vl = m + 0x100, pl = m + 0x200;
    gc_wr32(g + m, vl); gc_wr32(g + m + 4, pl);
    gc_wr32(g + vl, 0x00650023u); gc_wr32(g + vl + 4, 0x00190000u);
    gc_wr32(g + pl, 0x00042513u); gc_wr32(g + pl + 4, 0xFFFFFFFFu); gc_wr32(g + pl + 8, 0xFF7F7F7Fu);
    gc_wr32(g + pl + 12, poster ? 0x406A1408u : 0x40001408u);
}
static void setup(uint32_t ret, uint32_t mode, uint32_t ev, float w, float h) {
    memset(g, 0, GUEST_SIZE); memset(state, 0, sizeof state);
    gc_wr32(state + GC_ESP, 0x00100000u); gc_wr32(g + 0x00100000u, ret);
    gc_wr32(g + 0x0174B040u, mode); gc_wr32(g + 0x01DB0FCCu, ev);
    wf(0x0174BA64u, w); wf(0x0174BA68u, h);
    gc_wr32(g + MPTR, MAT); memcpy(g + MAT, M0, 48);
    make_model(MOD_BACK, 1); make_model(MOD_CHAR, 0); make_model(MOD_EYE, 0);
    gc_wr32(g + MOD_CHAR, 0);                                         /* character model: no lists at all */
    stub_calls = 0; stub_active = 0; back_n = char_n = eye_n = 0;
    memset(seen_back, 0, sizeof seen_back); memset(seen_char, 0, sizeof seen_char); memset(seen_eye, 0, sizeof seen_eye);
}
static int mat_is_orig(void) { return memcmp(g + MAT, M0, 48) == 0; }
static int is_orig(const float *m) { return memcmp(m, M0, 48) == 0; }

int main(void) {
    g = calloc(1, GUEST_SIZE);
    /* k */
    CHECK(fabsf(sa2v_ws_sky_k(960, 544) - (960.0f / 544.0f) * 0.75f / 1.10f) < 1e-5f);
    CHECK(sa2v_ws_sky_k(960, 544) > 1.19f && sa2v_ws_sky_k(960, 544) < 1.21f);
    CHECK(sa2v_ws_sky_k(640, 480) == 1.0f);          /* 4:3: untouched */
    CHECK(sa2v_ws_sky_k(0, 544) == 1.0f && sa2v_ws_sky_k(960, 0) == 1.0f);
    CHECK(sa2v_ws_sky_k(10000, 100) == 1.0f);        /* absurd aspect: untouched */

    sa2v_ws_sky = 1;
    /* the backdrop call: ONLY the poster model's draw sees the widened x row; everything else is as unpatched */
    setup(0x005F9CBCu, 8, 0x169, 960, 544);
    unsigned h0 = sa2v_ws_sky_hits;
    void *r = sub_780870(state, 0x780870u, g);
    const float k = sa2v_ws_sky_k(960, 544);
    CHECK(r == g && stub_calls == 1 && stub_active == 1 && sa2v_ws_sky_active == 0 && sa2v_ws_sky_hits == h0 + 1);
    CHECK(back_n == 1 && char_n == 2 && eye_n == 1);
    for (int i = 0; i < 4; i++) CHECK(fabsf(seen_back[i] - M0[i] * k) < 1e-5f);
    for (int i = 4; i < 12; i++) CHECK(seen_back[i] == M0[i]);        /* y and z rows untouched */
    CHECK(is_orig(seen_char) && is_orig(seen_eye));                   /* characters, eyes, moon: exactly as unpatched */
    CHECK(mat_is_orig());                                             /* restored after the poster */
    CHECK(gc_rd32(state + GC_EAX) == 0x1234u);
    CHECK(gc_rd32(state + GC_ESP) == 0x00100000u);                    /* the wrapper leaves the stack alone */

    /* every other case: nothing is scaled */
    struct { uint32_t ret, mode, ev; float w, h; const char *why; } no[] = {
        {0x005F9CBCu, 7, 0x169, 960, 544, "not the event game state"},
        {0x005F9CBCu, 8, 0x168, 960, 544, "other event"},
        {0x005F9CBCu, 8, 0xCF, 960, 544, "event 0xCF"},
        {0x005F9CBCu, 8, 0x169, 640, 480, "4:3 screen"},
        {0x005F9CBCu, 8, 0x169, 0, 0, "no screen size"},
    };
    for (unsigned i = 0; i < sizeof no / sizeof no[0]; i++) {
        setup(no[i].ret, no[i].mode, no[i].ev, no[i].w, no[i].h);
        h0 = sa2v_ws_sky_hits;
        sub_780870(state, 0x780870u, g);
        const int ok = stub_calls == 1 && stub_active == 0 && is_orig(seen_back) && is_orig(seen_char) && is_orig(seen_eye) &&
                       mat_is_orig() && sa2v_ws_sky_hits == h0;
        CHECK(ok);
        if (!ok) printf("  (case: %s)\n", no[i].why);
    }
    /* the call site no longer matters (Vita: the return address may not be the host's): any site widens only the poster */
    { const uint32_t rets[] = {0x005F9C7Fu, 0x005F9EA0u, 0x00123456u};
      for (unsigned i = 0; i < 3; i++) {
        setup(rets[i], 8, 0x169, 960, 544);
        sub_780870(state, 0x780870u, g);
        CHECK(back_n == 1 && fabsf(seen_back[0] - M0[0] * k) < 1e-5f && is_orig(seen_char) && is_orig(seen_eye) && mat_is_orig());
      } }
    /* switch off */
    sa2v_ws_sky = 0;
    setup(0x005F9CBCu, 8, 0x169, 960, 544);
    sub_780870(state, 0x780870u, g);
    CHECK(stub_calls == 1 && is_orig(seen_back));
    sa2v_ws_sky = 1;
    /* matrix pointer garbage: the poster draw is left alone */
    setup(0x005F9CBCu, 8, 0x169, 960, 544); gc_wr32(g + MPTR, 0);
    sa2v_ws_sky_chunk(g, MOD_BACK, 1); sa2v_ws_sky_chunk(g, MOD_BACK, 0);
    CHECK(gc_rd32(g + MPTR) == 0);
    /* outside the wrapped call (not active) the real hook is never reached: the exit call without a scale is a no-op */
    setup(0x005F9CBCu, 8, 0x169, 960, 544);
    sa2v_ws_sky_chunk(g, MOD_CHAR, 0);
    CHECK(mat_is_orig());
    printf("test_wssky: %d checks, %d failed\n", checks, failed);
    free(g);
    return failed != 0;
}
