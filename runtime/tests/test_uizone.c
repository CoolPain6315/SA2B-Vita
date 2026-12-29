/* test_uizone.c: host test of sa2v_uizone.c (make test-uizone) */
#include <stdio.h>
#include "sa2v_uizone.h"
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
int main(void) {
    sa2v_uizone_reset();
    const sa2v_uz_rect win = { 610, 346, 250, 158 }, left = { 24, 346, 250, 158 };
    const sa2v_uz_rect cand[2] = { win, left };
    CHECK(sa2v_uizone_place(10, cand, 2) == 0, "nothing claimed: default place");
    sa2v_uizone_claim(10, 585, 303, 220, 122);          /* the Rewards card under the rank panel */
    CHECK(sa2v_uizone_blocked(10, &win), "card meets the default place");
    CHECK(sa2v_uizone_place(10, cand, 2) == 1, "moved to the left");
    CHECK(sa2v_uizone_place(11, cand, 2) == 1, "a claim lives one more frame (draw order)");
    CHECK(sa2v_uizone_place(12, cand, 2) == 0, "stale claim forgotten");
    for (unsigned f = 20; f < 60; f++) sa2v_uizone_claim(f, 585, 303, 220, 122);   /* the same card every frame: one slot */
    CHECK(sa2v_uizone_place(59, cand, 2) == 1, "steady card");
    sa2v_uizone_claim(59, 0, 300, 400, 200);
    CHECK(sa2v_uizone_place(59, cand, 2) == -1, "both blocked");
    sa2v_uizone_set_modal(70, &win);
    CHECK(sa2v_uizone_hidden(70, 585, 303, 220, 122), "a card under the modal window hides");
    CHECK(sa2v_uizone_hidden(71, 585, 303, 220, 122), "and the next frame (draw order)");
    CHECK(!sa2v_uizone_hidden(70, 10, 10, 100, 50), "a card elsewhere stays");
    CHECK(!sa2v_uizone_hidden(73, 585, 303, 220, 122), "a modal not published for two frames lapses");
    sa2v_uizone_set_modal(80, NULL);
    CHECK(!sa2v_uizone_hidden(80, 585, 303, 220, 122), "window closed: the card is back");
    /* pt53 (Jast: "music window should take priority over reward in terms of positioning"): the window opens in its default place whatever a card claimed
     * (sa2v_music_game.c choose_place no longer asks sa2v_uizone_place); the Rewards card, claiming the same screen area every frame, is the one that yields */
    sa2v_uizone_reset();
    for (unsigned f = 100; f < 110; f++) {
        sa2v_uizone_claim(f, 585, 303, 220, 122);                                    /* the card draws while no window is open */
        CHECK(!sa2v_uizone_hidden(f, 585, 303, 220, 122), "no window: the Rewards card shows");
    }
    for (unsigned f = 110; f < 130; f++) {
        sa2v_uizone_set_modal(f, &win);                                              /* the window at its default place, published every frame */
        CHECK(sa2v_uizone_hidden(f, 585, 303, 220, 122), "window open: the Rewards card yields (frame %u)", f);
    }
    sa2v_uizone_set_modal(130, NULL);
    CHECK(!sa2v_uizone_hidden(130, 585, 303, 220, 122), "window closed: the Rewards card is back");
    const sa2v_uz_rect a = { 0, 0, 10, 10 }, b = { 10, 0, 10, 10 };
    CHECK(!sa2v_uz_meet(&a, &b), "touching edges do not meet");
    printf("%d checks, %d failures\n", checks, fails);
    return fails != 0;
}
