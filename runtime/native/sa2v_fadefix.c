/* sa2v_fadefix.c: the white shimmer around the stage results (Jast, reported 26 Oct; root cause 2026-11-05).
 *
 * Root cause (VERIFIED: disassembly of the fade step 0x478730, Vita trace work/jobs/gfxf-20261104-2257-192_168_0_11/run1/gxm.log):
 * 0x478730 steps the fade alpha [0x171CDA3] towards EDX by ECX (5, or 6 in one mode):
 *     if (a == t) return 1;  if (a > t + s) a -= s;  else if (a < t - s) a += s;  else a = t;
 * The compare is unsigned: with t = 0, t - s wraps to 0xFFFFFFFB, so an alpha within one step of 0 is ADDED to instead of snapped:
 * 10 -> 5 -> 10 -> 5 for as long as the caller keeps calling it (the call at 0x44F880 in the stage-clear state: 180 ticks of fade_to(0)).
 * PC, 1 tick per frame: a 60 Hz alternation of 2 % / 4 % white the eye averages away. Vita: 1, 2 or 3 ticks per drawn frame sample
 * it unevenly, so the screen shows runs of 1-4 frames of each value: a visible flicker (LUMA 86..94 of 255 on consecutive
 * frames, fade colours 05ffffff / 0affffff for ~45 frames; the dim phase after it is steady).
 *
 * Fix: the alpha logic stays exactly as it is (callers read the return value and other code reads the byte); only the drawing
 * changes. The fade quad routine 0x4785A0 returns without drawing when the alpha is 0 ([0x171CDA3] tested first), so while it runs
 * it sees alpha 0 for 1..FADE_MIN, which are the values the bug bounces between (5 / 10, or 3 / 9 with step 6). Nothing else
 * reads the byte during that call. run.cfg fade_fix=0 restores the original. */
#include <stdint.h>
int sa2v_fade_fix = 1;
#define FADE_ALPHA 0x0171CDA3u
#define FADE_MIN   10u
int sa2v_fade_hide(unsigned a) { return a != 0u && a <= FADE_MIN; }

/* Results-exit fade order (Jast pt79, 2026-11-17: "1st MISSION CLEARED!" and the results box stay drawn over the fade to black).
 * Root cause (VERIFIED: disassembly of the display walk 0x470010 + host draw lists, tools/hudhide/run_hudhide.sh with
 * SA2V_BOOT_MISSION=2 SA2V_POKE_AT=300:0174B028:6400 and A presses; all 2D draws have ZWRITEENABLE 0, so depth plays no part):
 * the walk draws DisplaySub_Delayed1 (+1Ch), then the one fade quad 0x4785A0 (call at 0x4702BB), then Delayed3 (+24h) and
 * Delayed4 (+28h); after the walk the stage HUD 0x44E9C0. The results screen uses that quad at alpha 0x80 as the dimmer behind
 * its panel (GameState 16), and the text task's display 0x450B10 sits in Delayed3 (set at 0x450805): drawn AFTER the quad.
 * Leaving the results (GameState 8) ramps the same quad 0x85 -> 0xFD over ~28 frames while the text, score digits, panel
 * labels (0x450BAA.., 0x450F14, 0x452FE4, 0x45306A) and the HUD are drawn after it at full brightness (host frame 890: alpha
 * C1, 42 2D draws after the quad). This is the game's own order, not a port reordering.
 * Fix (fade_cover, run.cfg fade_cover=0 restores the original): in a stage (GameMode 5) once GameState 8 follows a results
 * frame (GameState 16 with the quad at alpha d > 0), the walk's quad keeps the dimmer d, and after the HUD and the port's
 * overlays (sa2v_fade_cover_draw, called from the 0x44E9C0 hook) the same routine draws the quad again with
 * t = (a - d) * 255 / (255 - d): the whole results picture fades uniformly to black (scene (1-d/255)(1-t/255), text (1-t/255)),
 * reaching black when the game's alpha does. Death (9), restarts and other exits, which do not follow a results dim, are unchanged. */
int sa2v_fade_cover = 1;
unsigned sa2v_fade_cover_alpha(unsigned dim, unsigned a) {
    if (dim >= 255u || a <= dim) return 0u;
    if (a >= 255u) return 255u;
    return (a - dim) * 255u / (255u - dim);
}
/* the state machine, separate from the guest so the host test can drive it: returns the alpha the walk's quad draws with */
static uint8_t fc_dim, fc_alpha, fc_armed;
/* pt1204 O9: the stage modes (the set sa2v_cutsweep.c uses: 5 stage, 6 and 10 the other stage-engine modes) - HYPOTHESIS that Boss Attack / Kart / hunt results share GameState 16 -> 8; the cover still only arms after a results dimmer was seen */
static int fc_stage_mode(uint32_t m) { return m == 5u || m == 6u || m == 10u; }
unsigned sa2v_fade_cover_walk(uint32_t mode, uint32_t state, unsigned a) {
    if (!sa2v_fade_cover || !fc_stage_mode(mode)) { fc_dim = 0; fc_armed = 0; return a; }
    if (state == 16u) { fc_dim = (uint8_t)a; fc_armed = 0; return a; }   /* results dimmer (0 in normal play) */
    if (state != 8u || !fc_dim || a <= fc_dim) { if (state != 8u) fc_dim = 0; fc_armed = 0; return a; }
    fc_alpha = (uint8_t)a; fc_armed = 1;
    return fc_dim;
}
/* after the HUD: the cover alpha for this frame (0 = nothing to draw); disarms until the next walk */
unsigned sa2v_fade_cover_take(void) {
    if (!fc_armed) return 0u;
    fc_armed = 0;
    return sa2v_fade_cover_alpha(fc_dim, fc_alpha);
}
#ifdef SA2V_FADEFIX_HOOK
#include "sa2v_guestcall.h"
#define FC_GAMEMODE  0x0174B040u
#define FC_GAMESTATE 0x01934BE0u
#define FC_2DFLAG    0x025EFFCCu   /* set to 0 / 1 by the quad routine; restored around the cover call */
typedef void *gfn(void *, uint32_t, void *);
gfn tsx_4785a0;
__attribute__((weak)) void sa2v_chaoprize_fade_display(void *state, void *memory) { (void)state; (void)memory; }
static int fc_in_cover;
extern int sa2v_ne_shadow;
extern void sa2v_ne_shadow_late(void *state, uint8_t *g) __attribute__((weak));
void *sub_4785a0(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory, *p = g + FADE_ALPHA;
    if (__builtin_expect(sa2v_ne_shadow, 0) && &sa2v_ne_shadow_late) sa2v_ne_shadow_late(state, g);   /* ne_shadow fallback for stages without a draw queue (sa2v_nshadow.c) */
    if (!fc_in_cover) sa2v_chaoprize_fade_display(state, memory);
    const uint8_t a = *p;
    uint8_t draw = a;
    if (!fc_in_cover) draw = (uint8_t)sa2v_fade_cover_walk(GM32(g, FC_GAMEMODE), gc_rd16(g + FC_GAMESTATE), a);
    if (sa2v_fade_fix && sa2v_fade_hide(draw)) draw = 0;
    if (draw == a) return tsx_4785a0(state, pc, memory);
    *p = draw;
    void *r = tsx_4785a0(state, pc, memory);
    *p = a;
    return r;
}
/* called from sub_44e9c0 (sa2v_skinmenu.c) after the HUD and the port's results overlays (reward popup) */
void sa2v_fade_cover_draw(void *state, void *memory) {
    const unsigned t = sa2v_fade_cover_take();
    if (!t) return;
    uint8_t *g = (uint8_t *)memory, *p = g + FADE_ALPHA;
    const uint8_t a = *p, flag = g[FC_2DFLAG];
    *p = (uint8_t)t; fc_in_cover = 1;
    gc_call(state, 0x004785A0u, NULL, 0, NULL);
    fc_in_cover = 0; *p = a; g[FC_2DFLAG] = flag;
}
#endif
