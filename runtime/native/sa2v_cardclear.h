/* sa2v_cardclear.h: keep the Stage Select's stage card / mission panel off the HIGHLIGHTED tile (pt121, Jast: "Pumpkin Hill: mission card no longer
 * moves downward to not cover it"). Pure, header-only; host-tested in runtime/tests/test_cardclear.c.
 *
 * Why: Knuckles' Pumpkin Hill tile was moved one row down (sa2v_emeraldhud_game.c, pt84) so the emerald counter band does not cover it; the card, drawn
 * below the band (sa2v_emerald_card_shift), then covers that tile. sa2v_emeraldhud_game.c drops the card further (sa2v_emerald_card_extra, pt86) but ONLY
 * while the tile still hides an unbanked emerald (its outline must show). With every emerald banked (pt121 shot 2026-11-21-004124-8: counter 7/7) the
 * drop was 0 and the card sat on the tile. This drop is the same geometry for ANY highlighted tile, whatever its emerald state.
 *
 * Units: menu 640x480 (the anchor floats [0x1A4A968] / [0x1A4A96C] and the tile centres), K = 480 / 544 menu units per screen px. The card rectangle and
 * the tile box (x +-26, y -30 .. +34) are the ones sa2v_emeraldhud_game.c uses (pt86 / pt87). */
#ifndef SA2V_CARDCLEAR_H
#define SA2V_CARDCLEAR_H
#include "sa2v_emerald.h"

/* extra menu units to add to the card's anchor y (on top of `band_shift`, the counter-band offset already applied) so the card's top clears the tile at
 * (tx, ty); 0 when the tile is not under the card. panel 0 = stage card (stage list), 1 = mission panel (mission list). Never pushes the card's last row
 * past SA2V_EMERALD_CARD_FLOOR. */
static inline float sa2v_cardclear_drop(float ax, float ay, float band_shift, int panel, float tx, float ty) {
    const float K = 480.0f / 544.0f;
    const float cx0 = ax - 128.0f, cx1 = cx0 + 289.0f * K;
    const float top = (float)(panel ? SA2V_EMERALD_PANEL_TOP : SA2V_EMERALD_CARD_TOP), bottom = (float)(panel ? SA2V_EMERALD_PANEL_BOTTOM : SA2V_EMERALD_CARD_BOTTOM);
    const float cy0 = ay - 64.0f + band_shift + top * K, cy1 = ay - 64.0f + band_shift + bottom * K;
    if (!(tx + 26.0f > cx0 && tx - 26.0f < cx1 && ty - 30.0f < cy1 && ty + 34.0f > cy0)) return 0.0f;
    float extra = ty + 34.0f - cy0;
    const float room = (float)SA2V_EMERALD_CARD_FLOOR * K - cy1;
    if (extra > room) extra = room > 0.0f ? room : 0.0f;
    return extra;
}
#endif
