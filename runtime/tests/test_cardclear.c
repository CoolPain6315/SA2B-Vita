/* tests/test_cardclear.c: sa2v_cardclear.h (pt121 item 4: the Stage Select card clears the highlighted tile whatever its emerald state) */
#include <stdio.h>
#include <math.h>
#include "sa2v_cardclear.h"
static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
int main(void) {
    const float K = 480.0f / 544.0f;
    /* pt121 log (EMERALD SS line, Pumpkin Hill cur 15 col 11 row 2, xb -320 xs -215, card anchor 160,200): the tile centre (155, 150) menu units */
    const float tx = -320.0f + 60.0f * 11 + 30.0f - 215.0f, ty = 60.0f * 2 + 30.0f;
    const float sh = sa2v_emerald_card_shift(160.0f, 200.0f, 0);
    const float d = sa2v_cardclear_drop(160.0f, 200.0f, sh, 0, tx, ty);
    CHECK(d > 40.0f && d < 50.0f);                                                     /* ~44.5 units: the card's top row moves to the tile's bottom */
    CHECK(fabsf((200.0f - 64.0f + sh + d + (float)SA2V_EMERALD_CARD_TOP * K) - (ty + 34.0f)) < 0.01f);
    /* the same tile with the counter band offset (anchor y 140: the band pushes the card down first) still gets cleared from the shifted position */
    { const float s2 = sa2v_emerald_card_shift(160.0f, 140.0f, 0), d2 = sa2v_cardclear_drop(160.0f, 140.0f, s2, 0, tx, ty);
      CHECK(s2 > 0.0f);
      if (d2 > 0.0f) CHECK(fabsf((140.0f - 64.0f + s2 + d2 + (float)SA2V_EMERALD_CARD_TOP * K) - (ty + 34.0f)) < 0.01f); }
    /* a tile on the other side of the map (x 480) is not under a left card: no drop */
    CHECK(sa2v_cardclear_drop(160.0f, 200.0f, sh, 0, 480.0f, ty) == 0.0f);
    /* a tile above the card: no drop */
    CHECK(sa2v_cardclear_drop(160.0f, 200.0f, sh, 0, tx, 30.0f) == 0.0f);
    /* the floor: a tile low on the screen can only push the card until its last row reaches SA2V_EMERALD_CARD_FLOOR */
    { const float dl = sa2v_cardclear_drop(160.0f, 200.0f, 0.0f, 1, tx, 330.0f);
      const float last = 200.0f - 64.0f + dl + (float)SA2V_EMERALD_PANEL_BOTTOM * K;
      CHECK(dl >= 0.0f && last <= (float)SA2V_EMERALD_CARD_FLOOR * K + 0.01f); }
    printf("test_cardclear: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
