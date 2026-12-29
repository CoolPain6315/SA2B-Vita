/* sa2v_lighttrail.c: street-light trails drop the points of a HUD mini-event's last frame (2026-11-14, Big Foot intro streak).
 *
 * Jast (rel71, photo IMG_5972): right before Big Foot's title card, one quick frame shows a thin white / pink diagonal streak from the
 * sky above the palm down to the street lamp, default Sonic too. What it is (VERIFIED, host story route + Steam exe disassembly):
 *   - the lamps' light objects of src/stg17_Mission/o_ms_light.c (loaders 0x5B3D60 / 0x5B3E00, displays 0x5B3F00 = GLIGHT and
 *     0x5B4090) draw their glow through the light module 0x6BC450 with a 9-point trail record (0x6BBAE0; +0 points, +4 capacity,
 *     +8 head, +0xC count, +0x10 FrameCount of the last update). The draw (0x6BBFB0, tail 0x6BC394..) appends one point per
 *     FrameCount tick since the last update (at most 4) and draws a ribbon through all of them. The point is placed from the
 *     current camera, so a camera cut leaves a ribbon from the old point to the new one. The game empties a trail (+0xC = 0)
 *     only when the light is out of range (0x6BC450 called with NULL).
 *   - Both displays skip the light module while the HUD mini-event byte 0x174AFF9 is set (0x5B4017 / 0x5B41CA): during Big Foot's
 *     mini-event the trails stay empty. The mini-event ends in the object pass of fc 599, so fc 599 is drawn with the game's
 *     default stage camera (the camera-reset frame, sa2v_skins.c sa2v_present_hold) and its display appends 4 points for that
 *     camera (host trace: fc 600 entry rec0 count 4 last 599). fc 600 has the boss-intro camera: the ribbon from the fc 599 points
 *     to the new ones is one additive quad (blend 5/2, colour 50FFFFE5), 253 x 7 px from (761,208) to (520,134) on 960x544,
 *     fc 601-608, fading as the fc 599 points leave the ring. Host (natives off): this draw at fc 601-608 (LONGTRI, render
 *     build/bf/h0_3151.png); Vita playtest-1113k bfflash1 burst_02 (fc 610) and Jast's photo: the same streak at the same place.
 *     It is the game's own behaviour (the PC code on the host), not a port artefact.
 * Fix (run.cfg light_trail_fix, default 1; 0 = stock; host env SA2V_LIGHT_TRAIL_FIX): wrappers of the two displays. The first
 * display call after the mini-event byte went 1 -> 0 marks that FrameCount (the camera-reset frame); every display call of the
 * NEXT FrameCount that reaches a display empties that light's two trail records (+0xC = 0, the game's own reset) before the
 * original runs, so the trail restarts from the real camera. Outside that one frame the wrapper reads two bytes and FrameCount. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "sa2v_guestcall.h"

#if defined(__arm__) || defined(SA2V_LT_WRAPNAMES)   /* Vita (-Wl,--wrap=sub_X) and the unit test */
#  define LT_WRAP(va) __wrap_sub_##va
#  define LT_REAL(va) __real_sub_##va
#else   /* host harness: tools/profile/build_mods_ss.sh renames the translated bodies to ltr_5b3f00 / ltr_5b4090 */
#  define LT_WRAP(va) sub_##va
#  define LT_REAL(va) ltr_##va
#endif
#define LT_DEF(va) void *LT_REAL(va)(void *state, uint32_t pc, void *memory); \
    __attribute__((used, retain)) void *LT_WRAP(va)(void *state, uint32_t pc, void *memory)

#define LT_MINI   0x0174AFF9u   /* u8: HUD mini-event running */
#define LT_FC     0x0174B03Cu   /* u32 FrameCount */
#define LT_LO     0x00400000u
#define LT_HI     0x0A000000u

int sa2v_lighttrail_fix = 1;     /* run.cfg light_trail_fix */
unsigned sa2v_lighttrail_resets; /* trail records emptied */
static void (*lt_log)(const char *line);
/* state machine over display calls: 0 idle, 1 a display saw the mini byte set, 2 armed (end_fc = the camera-reset frame),
 * 3 resetting (every call of reset_fc) */
static int lt_st;
static uint32_t lt_end_fc, lt_reset_fc;

static int lt_ok(uint32_t p, uint32_t n) { return p >= LT_LO && p < LT_HI - n; }
/* empty the two trail records of a light object (task +0x38 -> { record P1, record P2 }); returns how many held points */
unsigned sa2v_lighttrail_reset(uint8_t *g, uint32_t task) {
    unsigned n = 0;
    if (!lt_ok(task, 0x40)) return 0;
    const uint32_t blk = gc_rd32(g + task + 0x38u);
    if (!lt_ok(blk, 8)) return 0;
    for (uint32_t k = 0; k < 2u; k++) {
        const uint32_t rec = gc_rd32(g + blk + 4u * k);
        if (!lt_ok(rec, 0x14) || !gc_rd32(g + rec + 0xCu)) continue;
        gc_wr32(g + rec + 0xCu, 0u);
        n++;
    }
    return n;
}
/* the decision for one display call (exposed for the unit test): 1 = empty this light's trails before the original runs */
int sa2v_lighttrail_step(int mini, uint32_t fc) {
    if (mini) { lt_st = 1; return 0; }
    if (lt_st == 1) { lt_st = 2; lt_end_fc = fc; return 0; }          /* the first call after the mini-event: the camera-reset frame */
    if (lt_st == 2) { if (fc == lt_end_fc) return 0; lt_st = 3; lt_reset_fc = fc; return 1; }   /* the next frame: the real camera */
    if (lt_st == 3) { if (fc == lt_reset_fc) return 1; lt_st = 0; }
    return 0;
}
void sa2v_lighttrail_forget(void) { lt_st = 0; lt_end_fc = lt_reset_fc = 0; }

static void lt_pre(void *state, void *memory, unsigned which) {
    uint8_t *g = (uint8_t *)memory;
    if (!sa2v_lighttrail_fix) return;
    const uint32_t fc = gc_rd32(g + LT_FC);
    const uint32_t task = gc_rd32(g + gc_rd32((uint8_t *)state + GC_ESP) + 4u);   /* cdecl arg 1: the light's task */
#if !defined(__arm__)
    {   /* host SA2V_LIGHT_TRAIL_TRACE=N: the first N display calls (FrameCount, mini byte, task, both records' head / count / last) */
        static int tr = -1; if (tr < 0) { const char *e = getenv("SA2V_LIGHT_TRAIL_TRACE"); tr = e ? atoi(e) : 0; }
        if (tr > 0 && lt_log) {
            const uint32_t blk = lt_ok(task, 0x40) ? gc_rd32(g + task + 0x38u) : 0u;
            uint32_t r[2][3] = {{0}};
            for (uint32_t k = 0; k < 2u && lt_ok(blk, 8); k++) { const uint32_t rec = gc_rd32(g + blk + 4u * k);
                if (lt_ok(rec, 0x14)) { r[k][0] = gc_rd32(g + rec + 8u); r[k][1] = gc_rd32(g + rec + 0xCu); r[k][2] = gc_rd32(g + rec + 0x10u); } }
            char line[200]; tr--;
            snprintf(line, sizeof line, "LIGHTTRAIL trace fc %u disp %u mini %u task 0x%08x rec0 head %u count %u last %u rec1 head %u count %u last %u",
                     fc, which, g[LT_MINI], task, r[0][0], r[0][1], r[0][2], r[1][0], r[1][1], r[1][2]);
            lt_log(line);
        }
    }
#endif
    if (!sa2v_lighttrail_step(g[LT_MINI] != 0, fc)) return;
    const unsigned n = sa2v_lighttrail_reset(g, task);
    if (n && sa2v_lighttrail_resets++ < 8u && lt_log) {
        char line[200];
        snprintf(line, sizeof line, "LIGHTTRAIL fc %u (mini-event ended at fc %u): light display 0x%s task 0x%08x: %u trail record(s) emptied (camera-reset frame points dropped)",
                 fc, lt_end_fc, which ? "5B4090" : "5B3F00", task, n);
        lt_log(line);
    }
}
LT_DEF(5b3f00) { lt_pre(state, memory, 0); return LT_REAL(5b3f00)(state, pc, memory); }
LT_DEF(5b4090) { lt_pre(state, memory, 1); return LT_REAL(5b4090)(state, pc, memory); }

void sa2v_lighttrail_init(void (*log)(const char *line)) {
    lt_log = log;
#if !defined(__arm__)
    { const char *e = getenv("SA2V_LIGHT_TRAIL_FIX"); if (e) sa2v_lighttrail_fix = atoi(e); }   /* host: the run.cfg key */
#endif
    if (log) log(sa2v_lighttrail_fix ? "LIGHTTRAIL on: street-light trails drop the points of a HUD mini-event's last frame (no streak after it)"
                                      : "LIGHTTRAIL off (light_trail_fix=0): stock street-light trails");
}
