/* host test of sa2v_fadefix.c: the game's fade step 0x478730 (modelled from its disassembly) bounces near 0, and every bounce value is hidden */
#include <stdio.h>
#include <stdint.h>
int sa2v_fade_hide(unsigned a);
extern int sa2v_fade_cover;
unsigned sa2v_fade_cover_alpha(unsigned dim, unsigned a);
unsigned sa2v_fade_cover_walk(uint32_t mode, uint32_t state, unsigned a);
unsigned sa2v_fade_cover_take(void);
static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static int fade_to(uint8_t *alpha, uint32_t t, uint32_t s) {   /* unsigned compares, as the original */
    uint32_t a = *alpha;
    if (a == t) return 1;
    if (a > t + s) { *alpha = (uint8_t)(a - s); return 0; }
    if (a < t - s) { *alpha = (uint8_t)(a + s); return 0; }
    *alpha = (uint8_t)t; return 0;
}
int main(void) {
    for (uint32_t s = 5; s <= 6; s++) {
        uint8_t a = 255; int done = 0;
        for (int i = 0; i < 180; i++) { done |= fade_to(&a, 0, s); }
        CHECK(!done);                                     /* the game's own fade never reaches 0 */
        for (int i = 0; i < 8; i++) { fade_to(&a, 0, s); CHECK(a != 0); CHECK(sa2v_fade_hide(a)); }   /* every bounce value hidden */
    }
    { uint8_t a = 0x40; int i = 0; while (!fade_to(&a, 0x80, 5) && i < 40) i++; CHECK(a == 0x80); }   /* other targets converge */
    CHECK(!sa2v_fade_hide(0) && !sa2v_fade_hide(11) && !sa2v_fade_hide(0x80) && !sa2v_fade_hide(255));
    /* results-exit fade order: alpha mapping */
    CHECK(sa2v_fade_cover_alpha(0x80, 0x80) == 0 && sa2v_fade_cover_alpha(0x80, 0x40) == 0 && sa2v_fade_cover_alpha(0x80, 255) == 255);
    CHECK(sa2v_fade_cover_alpha(0, 0x85) == 0x85 && sa2v_fade_cover_alpha(255, 255) == 0);
    { unsigned prev = 0; for (unsigned a = 0x81; a <= 255; a++) { unsigned t = sa2v_fade_cover_alpha(0x80, a); CHECK(t >= prev); prev = t; } }
    /* state machine, host frames 860-907: results dim 0x80 in state 16, ramp 0x85.. in state 8, then GameMode 18 */
    CHECK(sa2v_fade_cover_walk(5, 16, 0) == 0 && sa2v_fade_cover_take() == 0);            /* normal play: no quad, no cover */
    CHECK(sa2v_fade_cover_walk(5, 16, 0x80) == 0x80 && sa2v_fade_cover_take() == 0);      /* results: dimmer as the game draws it */
    CHECK(sa2v_fade_cover_walk(5, 8, 0xC1) == 0x80);                                      /* leaving: the walk's quad keeps the dim */
    CHECK(sa2v_fade_cover_take() == (0xC1 - 0x80) * 255u / 127u && sa2v_fade_cover_take() == 0);   /* once per walk */
    CHECK(sa2v_fade_cover_walk(5, 8, 0xFD) == 0x80 && sa2v_fade_cover_take() >= 0xFA);
    CHECK(sa2v_fade_cover_walk(18, 0, 0xFF) == 0xFF && sa2v_fade_cover_take() == 0);      /* left the stage: reset */
    for (unsigned m = 5; m <= 10; m += 5) { CHECK(sa2v_fade_cover_walk(m, 16, 0x80) == 0x80 && sa2v_fade_cover_walk(m, 8, 0xC1) == 0x80 && sa2v_fade_cover_take() > 0); }   /* pt1204 O9: modes 5/10 (and 6) all cover */
    CHECK(sa2v_fade_cover_walk(6, 16, 0x80) == 0x80 && sa2v_fade_cover_walk(6, 8, 0xC1) == 0x80 && sa2v_fade_cover_take() > 0);
    CHECK(sa2v_fade_cover_walk(14, 16, 0x80) == 0x80 && sa2v_fade_cover_walk(14, 8, 0xC1) == 0xC1 && sa2v_fade_cover_take() == 0);   /* menus: untouched */
    CHECK(sa2v_fade_cover_walk(5, 8, 0xC1) == 0xC1 && sa2v_fade_cover_take() == 0);       /* no results dim before: game order */
    /* death: 16 (no quad) -> 9 fade: untouched */
    CHECK(sa2v_fade_cover_walk(5, 16, 0) == 0 && sa2v_fade_cover_walk(5, 9, 0x90) == 0x90 && sa2v_fade_cover_take() == 0);
    /* a dim, then a non-8 state (pause 17 / restart): disarmed and forgotten */
    CHECK(sa2v_fade_cover_walk(5, 16, 0x80) == 0x80 && sa2v_fade_cover_walk(5, 12, 0xA0) == 0xA0 && sa2v_fade_cover_walk(5, 8, 0xC0) == 0xC0 && sa2v_fade_cover_take() == 0);
    sa2v_fade_cover = 0;                                                                  /* run.cfg fade_cover=0: the game's order */
    CHECK(sa2v_fade_cover_walk(5, 16, 0x80) == 0x80 && sa2v_fade_cover_walk(5, 8, 0xC1) == 0xC1 && sa2v_fade_cover_take() == 0);
    sa2v_fade_cover = 1;
    printf(fails ? "test_fadefix: %d FAILED\n" : "test_fadefix: all passed\n", fails);
    return fails != 0;
}
