/* test_bossatk.c: pure state logic of the boss special attack (runtime/native/sa2v_bossatk.c, SA2V_BOSSATK_TEST). */
#include <stdio.h>
#include <string.h>
#include "sa2v_bossatk.h"
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
int main(void) {
    sa2v_bossatk_st S; memset(&S, 0, sizeof S);
    /* no Super / no target / no press: nothing */
    CHECK(!sa2v_bossatk_step(&S, 0, SA2V_BOSSATK_BTN, SBA_KIND_WEAK));
    CHECK(!sa2v_bossatk_step(&S, 1, SA2V_BOSSATK_BTN, SBA_KIND_NONE));
    CHECK(!sa2v_bossatk_step(&S, 1, 0x10u, SBA_KIND_WEAK));            /* D-pad Up is not ours */
    CHECK(sa2v_bossatk_ready(&S, 1, SBA_KIND_WEAK) && !sa2v_bossatk_ready(&S, 0, SBA_KIND_WEAK));
    /* a cast */
    CHECK(sa2v_bossatk_step(&S, 1, SA2V_BOSSATK_BTN, SBA_KIND_WEAK));
    CHECK(S.phase == SBA_CAST && S.kind == SBA_KIND_WEAK && S.cd == SA2V_BOSSATK_CD);
    CHECK(!sa2v_bossatk_ready(&S, 1, SBA_KIND_WEAK));
    CHECK(!sa2v_bossatk_step(&S, 1, SA2V_BOSSATK_BTN, SBA_KIND_WEAK));  /* no second cast while casting */
    /* the cast ends early when the game side marks the hit */
    S.done = 1; sa2v_bossatk_step(&S, 1, 0, SBA_KIND_WEAK);
    CHECK(S.phase == SBA_IDLE && !S.done);
    /* cooldown: no cast until it has run out */
    int ticks = 0; while (!sa2v_bossatk_ready(&S, 1, SBA_KIND_RIVAL) && ticks < 1000) { sa2v_bossatk_step(&S, 1, 0, SBA_KIND_RIVAL); ticks++; }
    CHECK(ticks == SA2V_BOSSATK_CD - 2);
    /* a cast without a hit ends at HIT_T1 */
    CHECK(sa2v_bossatk_step(&S, 1, SA2V_BOSSATK_BTN, SBA_KIND_RIVAL));
    int n = 0; while (S.phase == SBA_CAST && n < 1000) { sa2v_bossatk_step(&S, 1, 0, SBA_KIND_RIVAL); n++; }
    CHECK(n == SA2V_BOSSATK_HIT_T1 + 1);
    /* the weak-spot table */
    CHECK(sa2v_bossatk_is_weak_main(0x005D4A80u) && sa2v_bossatk_is_weak_main(0x00527D60u) && !sa2v_bossatk_is_weak_main(0x005CFE40u));
    printf("%s\n", fails ? "test_bossatk FAILED" : "test_bossatk PASS");
    return fails != 0;
}
