/* sa2v_hudhide_game.c: marks the draws of the trick / combo words ("GOOD!" .. "AWESOME!", Jast playtest 2026-11-14) for the pause-list
 * HUD toggle (runtime/d3d9/sa2v_hud.c, sa2v_hud_hidden).
 *
 * VERIFIED on the Mac host (tools/hudhide/run_hudhide.sh, 2026-11-14): every trick / combo word is one stride-24 quad at z -1.000 drawn by
 * DispTechniqueScore_DispDelay3 (0x44D360, the display of the task DispTechniqueScore_Load 0x44D910 creates; return address 0x44D584 on the
 * guest stack). It slides in from the right (u ~340 -> -37) at v 108..132 (stacked words 24 v lower each), 77..173 u wide, 18..24 v tall.
 * The results screen draws its labels and panel at the same depth, size and band (host: z -1.000, u 128..196 v 159..176), so geometry cannot
 * tell them apart: this wrapper sets sa2v_hud_trick_draw while the game's own trick display runs, and sa2v_hud.c hides what is drawn then.
 * The game function itself always runs (its slide counter and stacking slot live in it), so showing the HUD again mid-word is seamless.
 *
 * 0x44D360 is reached only through the display-task pointer (stored at 0x44D96A / 0x71AA6E / 0x71AC9C): Vita -Wl,--wrap=sub_44d360 (the
 * dispatch table references the symbol); host harness (tools/profile/build_mods_ss.sh) links the translated body renamed hdh_44d360. */
#include <stdint.h>

extern int sa2v_hud_trick_draw;   /* sa2v_hud.c */
extern int sa2v_hud_results_draw; /* sa2v_hud.c: set while the TIME results display 0x450B10 runs (kart race results page) */

#if defined(__arm__)
void *__real_sub_44d360(void *state, uint32_t pc, void *memory);
#define HDH_REAL __real_sub_44d360
#define HDH_WRAP __wrap_sub_44d360
void *__real_sub_450b10(void *state, uint32_t pc, void *memory);
#define HDR_REAL __real_sub_450b10
#define HDR_WRAP __wrap_sub_450b10
#else
void *hdh_44d360(void *state, uint32_t pc, void *memory);
#define HDH_REAL hdh_44d360
#define HDH_WRAP sub_44d360
void *hdh_450b10(void *state, uint32_t pc, void *memory);
#define HDR_REAL hdh_450b10
#define HDR_WRAP sub_450b10
#endif

void *HDH_WRAP(void *state, uint32_t pc, void *memory) {
    const int was = sa2v_hud_trick_draw;   /* not re-entrant in practice; restore rather than clear */
    sa2v_hud_trick_draw = 1;
    void *r = HDH_REAL(state, pc, memory);
    sa2v_hud_trick_draw = was;
    return r;
}

/* Kart race results page (Jast 2026-11-19: "1st" top left away from MISSION CLEARED, TIME label above its box, TOTAL RINGS strip and RANK badge apart).
 * The TIME results task (0x450780: missions 2 / 3 and the kart race, level 70) draws its whole page from its display 0x450B10 (Delayed3 slot, set at
 * 0x450805): headline, "1st", TIME bar, TOTAL RINGS, rank badge. The kart HUD rule that widens the left HUD cut to u 220 (sa2v_hud.c, kart_level) caught the
 * left pieces of that page (headline start, "1st", TIME label) and moved them like HUD. While this display runs, sa2v_hud.c leaves the kart widening off.
 * 0x450B10 is reached only through the task's display pointer: Vita -Wl,--wrap=sub_450b10; host harness WRAPS hdh:450b10. */
void *HDR_WRAP(void *state, uint32_t pc, void *memory) {
    const int was = sa2v_hud_results_draw;
    sa2v_hud_results_draw = 1;
    void *r = HDR_REAL(state, pc, memory);
    sa2v_hud_results_draw = was;
    return r;
}
