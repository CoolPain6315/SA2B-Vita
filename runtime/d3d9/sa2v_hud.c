/* sa2v_hud.c: "hud_corners": moves the screen-edge HUD of SA2 (stage HUD: time / score / rings / lives on the left, button
 * prompts and gauges on the right) closer to the corners of a widescreen display.
 *
 * What the game does (VERIFIED on the Mac, see the report): the 2D layer is built in a 640x480 space "u" (u = x / z; z = -1 for fades/bars, -1.1 for the HUD sprites, so u = -x or -x/1.1) and the 2D vertex shader (67664a33293a.vs) maps u in [0,640] to the 4:3 area; the screen shows
 * u in [-E, 640+E] with E = (r-1)*320, r = (W/H)/(4/3) = 1/vsf[104].w (the shader's only constant). For 960x544: r = 1.3235,
 * E = 103.5. The game already shifts every left-anchored HUD item by -98.2 and every right-anchored one by +98 compared with its
 * 4:3 position, so the HUD keeps the 4:3 safe-area margin (about 57 u = 65 px) from the SCREEN edge. The shift is computed inline
 * at ~48 call sites from FPU constants shared with centred UI, so there is no single constant to poke. This module therefore
 * adjusts the finished vertices of the 2D draws instead.
 *
 * Rule: for a 2D sprite draw (UP draw, stride 24 or 16, all z equal in -2..-0.5, VS const c104.w = 1/r present) in a frame that
 * already drew 3D while GameMode=5 and GameState 7..19 (stage loaded, playing, pausing, dying, restarting or leaving;
 * checked by the D3D caller, sa2v_hud_gameplay):
 *   - only sprites wholly in the top band (v_max < top_max) or bottom band (v_min > bottom_min) are eligible for corner
 *     movement; middle-band UI (including results panels) stays in place. A narrow centered-bottom mech gauge rule is
 *     applied separately so its bar can align with the collected Chaos Drive row.
 *   - within those bands, u < LEFT_MAX (default 120) is left HUD -> u -= delta (vertex.x += delta); u > RIGHT_MIN (520),
 *     or u > 440 in the top band, is right HUD -> u += delta (vertex.x -= delta); the wider top band includes timer digits.
 *   - centred text, panels and full-screen fades that span both sides are left alone.
 *   An opaque (blending off) full-screen quad on the 2D layer clears "drew 3D" for the rest of the frame (is_wipe: the
 *   stage title card hides the running stage behind one).
 * delta defaults to 36 u (about 41 px at 960x544), limited to E-8.
 * Vertical (user request 2026-10-24: "HUD top left up more, life counter down more, action command more to the top right,
 * all equally up there"): v = y / z is the same 640x480 space vertically (v = 0 top, 480 bottom, the whole screen height:
 * 1 v = 1.133 px at 544). Of the sprites moved sideways above:
 *   - LEFT  and v_max < top_max    (default 200): top-left cluster (score, time, rings)  -> v -= up        (default 22)
 *   - LEFT  and v_min > bottom_min (default 280): life counter                         -> v += life_down (default 22)
 *   - RIGHT and v_max < top_max:  action prompt ("Brake (B)" window), boss gauges   -> v -= up + action, u += action
 *                                                                                       (action default 12)
 *   - RIGHT and v_min > bottom_min: collected animals/drives -> v += life_down (align with lives)
 * Measured in City Escape (host, frame 600, before any shift): score/time/rings v 35..103, u -33..95; life counter v 380..446;
 * action window v 47..79, u 587..680. With the defaults the top-left and the action window both start at v 13 (15 px from
 * the top), the life counter ends at v 468 (14 px from the bottom), the action window's right edge 15 u (18 px) from the
 * screen edge. Amounts are clamped to 0..40 v (up/life_down) and 0..30 (action) so items stay on screen.
 * Even margins (Jast 2026-11-06, mockup evidence/user_shots/2026-10-27-154523.png): the action prompt keeps its place and
 * sets the margin, the other corners match it. Measured px on that shot -> target: rings/score/time left 35 -> 18, top
 * 18 -> 16; lives left 39 -> 18; collected row right 13 -> 16, bottom 20 -> 16. Vita shots evidence/hud-margins-20261106-2218:
 * the current life icons reach 11 px from the bottom at life_down 22, so life_down is now 17.6. On top of the above:
 * left_out 15 u + left_up 1.8 v (top-left), life_out 18.5 u (lives), row_in 2.6 u + row_down 7.9 v (the whole collected
 * row, live and pause share one branch, so all ten slots keep one offset). Only the amounts differ: the gates decide
 * when the HUD moves (stage entry, death, results, title card) and are untouched. The paused row is drawn by its own game
 * code with its own spacing and ended 10 px from the right, 18 px from the bottom (Vita shot inv_12 in
 * evidence/hud-margins3-20261106-2316): pause_in 5.5 u + pause_down 1.8 v bring all ten slots to the live row's margins.
 * The middle band (v between top_max and bottom_min) and centred items do not move vertically, except the mech health
 * gauge identified by its distinctive bottom-centre -1.0 draw bounds (H1, 2026-11-08).
 * Whole sprites move, so digit strings and icons stay together. Vertex data is never modified in place by the front end: the
 * function copies into the caller's scratch buffer when it changes anything (the game may reuse its array next frame).
 *
 * Wiring (runtime/d3d9/sa2v_d3d9.c, where DrawPrimitiveUP calls BE(d, draw_up, &d->st, &g, v, bytes, NULL, 0)):
 *   static uint8_t hud_scratch[4096];
 *   if (d->cfg.hud_corners) v = sa2v_hud_adjust(&d->st, &g, v, (uint32_t)bytes, d->frames, hud_scratch, sizeof hud_scratch);
 *   then pass v to the backend (the recording backend stays unchanged: it records the original game call).
 * run.cfg key: hud_corners=1 (optionally hud_delta=36, hud_up=22, hud_life_down=22, hud_action=12; 0 = old placement).
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include "sa2v_d3d9.h"

#if defined(__arm__)
extern void sa2v_gfxdiag_log_line(const char *line);
#endif
static uint32_t hud_trace_mode;
static uint16_t hud_trace_state;
static int16_t hud_trace_level = -1;
static int hud_trace_context_ready, hud_trace_wipe_open;
static void hud_trace_log(const char *line) {
#if defined(__arm__)
    sa2v_gfxdiag_log_line(line);
#else
    (void)line;
#endif
}

/* the first three fields are also declared (as a 3-float struct) by poc/sa2v-vita/src/main.c and the host glues: append only */
typedef struct { float delta, left_max, right_min, up, life_down, action, top_max, bottom_min,
                       left_out, left_up, life_out, row_in, row_down, pause_in, pause_down; } sa2v_hud_cfg;
sa2v_hud_cfg sa2v_hud_cfg_g = {36.0f, 120.0f, 520.0f, 22.0f, 17.6f, 12.0f, 200.0f, 280.0f,
                               15.0f, 1.8f, 18.5f, 2.6f, 7.9f, 5.5f, 1.8f};
int sa2v_hud_corners;   /* set from run.cfg hud_corners= (Vita main.c); 0 = off (host tests, recordings) */

/* Corner placement belongs to the stage HUD, not every 2D draw over a 3D scene.
 * Title cards, cutscenes and Chao World also draw small tiles at the screen edges. Moving those
 * individually tears their windows apart (user results shot 2026-10-24-160329.png).
 * GameMode 5 = level. GameState (OpenSA2 SA2Enums.h GameStates): 0 inactive, 1..6 loading / return to menu (no stage
 * drawn), 7 LoadFinished, 8 Exit_1, 9 RestartLevel, 10/11 Exit_2/3 (Chao World route), 12/13 RestartLevel/NormalRestart,
 * 14 NormalExit, 15 ReturnRing, 16 Ingame, 17 Pause, 18 MemoryCard, 19 GoToNextLevel. The stage keeps drawing its HUD
 * through every state from 7 on (VERIFIED host 2026-10-27, tools/profile/prof_glue.c SA2V_HUD_GATE=1 SA2V_HUD_TRACE):
 *   - 7: City Escape draws the full HUD (23 sprites at z -1.1) from the first state-7 frame; with frameskip (the Vita's
 *     auto mode) the title card leaves on the tick clock while 7 -> 16 is on the drawn-frame clock, so with only 16/17
 *     admitted the HUD stood alone at the inward 4:3 position (user shot evidence/user_shots/2026-10-27-112111.png).
 *   - 9: a death (fall, SA2V_POKE_AT y = -24000) goes 16 -> 9 (53 drawn frames of fade with the HUD still drawn) -> 7
 *     -> 16; with 9 refused the HUD jumped inward for the whole fade (user shots 2026-10-27-115736 / -120049,
 *     host renders build/hud-host/death_268.png corners vs death_290.png inset).
 *   - 8: leaving the results screen goes 16 -> 8 (28 drawn frames of fade with the results and the HUD drawn) -> mode
 *     18; with 8 refused the HUD jumped inward at the end of every results screen (host render results_446.png).
 *   12..15 and 18/19 are the other restart/exit variants (HYPOTHESIS: same fade with the HUD drawn; admitted so no
 *   restart path is left out). The mover's own rules (bands, centred/mid-band UI, rails, corner caps) still apply. */
int sa2v_hud_gameplay(uint32_t mode, uint16_t state, int16_t level, uint32_t title_texture) {
    if (!hud_trace_context_ready || hud_trace_mode != mode || hud_trace_state != state || hud_trace_level != level) {
        char line[144];
        snprintf(line, sizeof line, "HUDTRACE mode %u state %u level %d", mode, state, level);
        hud_trace_log(line);
        hud_trace_mode = mode; hud_trace_state = state; hud_trace_level = level; hud_trace_context_ready = 1;
    }
    /* Chao World (level 90) uses the stage renderer for its garden/race/karate
     * screens, but their edge sprites are decorative UI rather than gameplay
     * HUD. Moving those pieces apart breaks the Karate title strip and clips
     * the right-hand prompts. The title-card snapshot stays live through its animation;
     * exclude the entire card rather than guessing its strip tiles from draw order
     * (sa2v_hud_gameplay_draw admits the z -1.1 HUD sprites while it is live). */
    return title_texture == 0 && mode == 5u && level != 90 && state >= 7u && state <= 19u;
}

/* The two HUD depths: around -1.1 (digits, icons, prompts at -1.1; the pickup icon's stride-16 square at -1.099; the
 * action window's parts at -1.111 / -1.101 / -1.088), -1.0 exactly (Sonic's lives icon, tex 248) and -2.0 exactly
 * (Shadow's lives icon zanki_shadow, VERIFIED from the host stream by the title-card helper 2026-10-27: with only -1.0
 * admitted it stayed inset under the live card while its digits moved). The title card's tiles and opaque quad are at
 * -1.001, outside every window. */
static int hud_depth(float z) {
    return (z > -1.12f && z < -1.08f) || (z > -1.0005f && z < -0.9995f) || (z > -2.0005f && z < -1.9995f);
}

/* pt53 (Jast: "sometimes in the mech title cards it flashes their health bar briefly at the start"): 1 while the stage's title card object is alive
 * (the caller passes its texture word every 2D draw); the mech health gauge is collapsed until the card is gone (sa2v_hud_adjust_state). */
static int hud_title_live;
/* Issue L / 27 (Jast pt118 2026-11-19: mech gauge and Knuckles / Rouge radar arrive piece by piece and flash on the title card). Host capture
 * (tools/hudhide/run_hudhide.sh, Mission Street 17 + Security Hall 8, fast_load 0, frameskip 2; VERIFIED build/hudhide/ms17.log, sh8.log):
 *   1. GameState 1 (title card intro + 91-tick hold BEFORE the stage loads, fast_load=0): the display pass 0x4704B0 already runs the gauge task
 *      (0x75F7xx) and the radar task (0x73A7xx), created with the player in state 0, so all four gauge pieces / three radar icons draw at z -1.1
 *      over the card (frames 41..152). sa2v_hud_gameplay admits only states 7..19, so the title hold never saw them (gate=0).
 *   2. States 7 / 16 under the live card: the two stride-16 gauge pieces (black bar background, yellow empty-bar line) were not held: the
 *      D3D caller passed z = 0 for stride 16 (it read z only for stride 24), so the stride-16 branch below always refused them (gate=0 in the
 *      capture while the stride-24 frame / fill were held): a thin bar stayed on the card, then the rest of the gauge came in.
 * Fix: while the card is live in states 1..6, admit only the -1.1 HUD-depth quads, and sa2v_hud_adjust_state holds back the gauge / radar ones
 * (nothing else is moved: hud_title_pre); the caller now passes z for stride 16 too. Every piece then appears in the first frame the card is gone. */
static int hud_title_pre;
int sa2v_hud_gameplay_draw(uint32_t mode, uint16_t state, int16_t level, uint32_t title_texture,
                           uint32_t stride, uint32_t bytes, float z) {
    hud_title_live = title_texture != 0;
    hud_title_pre = 0;
    /* ov1203f (Jast: thin hairline between the spikes on the left of the Stage Title card): admit the card's own textured quads (z -1.001) so
     * sa2v_hud_adjust_state can overlap its 32 v spike tiles; that function returns every other -1.001 quad unchanged. */
    if (title_texture && mode == 5u && level != 90 && stride == 24u && bytes >= 72u && bytes <= 144u && z > -1.0015f && z < -1.0005f) return 1;
    if (title_texture && mode == 5u && level != 90 && state >= 1u && state <= 6u) {
        hud_title_pre = 1;
        return ((stride == 24u && bytes >= 72u) || (stride == 16u && bytes >= 48u)) && z > -1.12f && z < -1.08f;
    }
    if (sa2v_hud_gameplay(mode, state, level, title_texture)) return 1;
    /* The title-card snapshot stays live while the card slides out over the running stage with the HUD already
     * drawn (host 1x: state 7 from frame 184, state 16 from 236, snapshot freed at 338). Its strip and snapshot
     * tiles are at z=-1.001; the HUD digits and prompts are at z=-1.1 and the lives icon (tex 248, u -33, bottom
     * band) at z=-1.0 exactly. Admit both HUD depths, never -1.001, until the snapshot is freed (with only -1.1 the
     * icon stayed inset while its digits moved: host render build/hud-host/fsk4_after_200.png, 2026-10-27).
     * Stride-16 quads (no texcoord) are admitted at -1.1 only: the pickup icon's square (Vita PICKUPDRAW, 27 Oct);
     * the card's opaque black quad is stride 16 at -1.001. */
    if (!title_texture || !sa2v_hud_gameplay(mode, state, level, 0)) return 0;
    if (stride == 24u) return bytes >= 72u && hud_depth(z);
    return stride == 16u && bytes >= 48u && z > -1.12f && z < -1.08f;
}

extern int sa2v_hud_dump;   /* defined below with sa2v_hud_chao */
/* PT5c item 3 (Jast, known issue: "in mech stages and Knuckles / Rouge stages the health bar and radar arrive in pieces a few seconds late"). The PT5c log
 * has no per-piece evidence (only HUDTRACE state lines), so run.cfg hud_dump=2 (TEST ONLY) logs, per stage, one HUDPIECE line when the title card is gone
 * and one line per HUD piece (2D sprite keyed by stride, depth band and its box rounded to 4 u) the first frame it is drawn VISIBLY (not collapsed by the
 * title hold), with that frame's distance from the card's end. A piece of the game's own gauge / radar that shows up seconds after the card has a large
 * "+N frames" here; pieces drawn outside the HUD gate (sa2v_hud_dump_gate_miss) are tagged "ungated". At most HP_LINES lines per stage, 30 s window.
 * The bookkeeping is pure (host test: test_hud_h1). */
#define HP_MAX 64
#define HP_LINES 60u
#define HP_WINDOW 1800u
static struct { uint32_t key, first, shown; } hp[HP_MAX];
static unsigned hp_n, hp_lines, hp_held;
static int hp_level = -1000, hp_card, hp_card_gone;
static uint32_t hp_card_end, hp_last_frame;
static void hp_reset(void) { hp_n = 0; hp_lines = 0; hp_held = 0; hp_card = 0; hp_card_gone = 0; hp_card_end = 0; }
/* the card state for this stage draw; 1 = out holds a "card gone" line */
int sa2v_hud_piece_card(int level, uint32_t frame, int card_live, char *out, unsigned cap) {
    hp_last_frame = frame;
    if (level != hp_level) { hp_reset(); hp_level = level; }
    if (card_live) { if (hp_card_gone) hp_reset(); hp_card = 1; return 0; }   /* a card again after it was gone: a restart, a new count */
    if (!hp_card || hp_card_gone) return 0;
    hp_card_gone = 1; hp_card_end = frame;
    snprintf(out, cap, "HUDPIECE level %d: title card gone at frame %u (%u pieces seen, %u of them held under it)", level, frame, hp_n, hp_held);
    return 1;
}
/* one HUD-depth 2D sprite; held = collapsed by the title hold this frame; gated = it went through sa2v_hud_adjust_state. 1 = out holds a line */
int sa2v_hud_piece_step(int level, uint16_t state, uint32_t frame, uint32_t stride, uint32_t n, float z0, float umin, float umax, float vmin, float vmax,
                        int held, int gated, char *out, unsigned cap) {
    if (level != hp_level) { hp_reset(); hp_level = level; }
    if (hp_lines >= HP_LINES || (hp_card_gone && frame - hp_card_end > HP_WINDOW)) return 0;
    const uint32_t key = ((uint32_t)(int)(umin / 4.0f + 512.0f) << 20) ^ ((uint32_t)(int)(vmin / 4.0f + 512.0f) << 9) ^ ((uint32_t)(int)(-z0 * 100.0f) & 0x1FFu) ^
                         (stride << 29) ^ ((uint32_t)(gated != 0) << 31);
    unsigned i = 0;
    while (i < hp_n && hp[i].key != key) i++;
    if (i == hp_n) {
        if (hp_n >= HP_MAX) return 0;
        hp[i].key = key; hp[i].first = frame; hp[i].shown = ~0u; hp_n++;
        if (held) hp_held++;
    }
    if (held || hp[i].shown != ~0u) return 0;
    hp[i].shown = frame; hp_lines++;
    char when[64];
    if (hp_card_gone) snprintf(when, sizeof when, "%+d frames after the card", (int)(frame - hp_card_end));
    else snprintf(when, sizeof when, hp_card ? "card still up" : "no card seen");
    snprintf(out, cap, "HUDPIECE level %d state %u: %s s%u n%u z %.3f u %.0f..%.0f v %.0f..%.0f first drawn f%u visible f%u (%s)", level, state,
             gated ? "piece" : "ungated piece", stride, n, (double)z0, (double)umin, (double)umax, (double)vmin, (double)vmax, hp[i].first, frame, when);
    return 1;
}
extern int sa2v_skinmenu_open __attribute__((weak));   /* sa2v_skinmenu.c: 1 while the pause Costumes screen is shown */
extern int sa2v_skinmenu_drawing __attribute__((weak));   /* sa2v_skinmenu.c: 1 only while the Costumes menu's own sprites are being drawn */
extern int sa2v_hud_hide_life_digits __attribute__((weak));   /* sa2v_cheats.c (ov1203 #14): Infinite Lives on: drop the life counter's digits, keep its icon */
extern int sa2v_hud_hidden __attribute__((weak));      /* sa2v_skinmenu.c: Triangle on the pause list hides the whole gameplay HUD (Jast 2026-11-14) */
static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

/* Gate helper for sa2v_d3d9.c m_DrawPrimitiveUP: the 2D-matrix test there (posters, 7fb72ae) reads c0-c2, which the 2D
 * sprite shader never uses; if the game draws part of the pickup row with a translated matrix (its slide animation:
 * HYPOTHESIS for slots 6-10 staying put in s_2026-10-27-163700.png) the row split. A stride-16/24 quad of 4..8 vertices
 * with one z at the HUD depth (-1.12..-1.08) whose first vertex sits in the bottom band right of the left HUD (v > 280,
 * u > 120) is admitted anyway; posters are at local z -0.5 and stay out. sa2v_hud_adjust still applies its own rules. */
/* Original 4874F0's pause branch (487514..4876B6) draws ten 32x32 icons without
 * backing squares. Its slots10..19 use input depth .98 + slot*.001; 77F510
 * converts that to z=-1/depth. Thus paused icons are -1.010101..-1.001001,
 * outside the live collector's -1.1 band. Bounds are in the original640x480 space. */
static int pause_collector_bounds(uint16_t state, uint32_t stride, uint32_t n, float z,
                                  float umin, float umax, float vmin, float vmax) {
    return state == 17u && stride == 24u && n == 4u && z > -1.0102f && z < -1.0009f &&
           umin > 120.0f && vmin > 400.0f && vmax < 448.0f &&
           umax - umin > 31.5f && umax - umin < 32.5f &&
           vmax - vmin > 31.5f && vmax - vmin < 32.5f;
}
int sa2v_hud_row_candidate_state(const void *v, uint32_t stride, uint32_t bytes, uint16_t state) {
    if (!v || (stride != 16u && stride != 24u) || bytes < 4u * stride || bytes > 8u * stride) return 0;
    float x, y, z; const uint8_t *p = (const uint8_t *)v;
    memcpy(&x, p, 4); memcpy(&y, p + 4, 4); memcpy(&z, p + 8, 4);
    const int live_depth = z > -1.12f && z < -1.08f;
    if (!live_depth && !(state == 17u && z > -1.0102f && z < -1.0009f)) return 0;
    if (live_depth) {
        for (uint32_t i = 1; i < bytes / stride; i++) {
            float zi; memcpy(&zi, p + i * stride + 8, 4); if (zi != z) return 0;
        }
        return y / z > 280.0f && x / z > 120.0f;
    }
    float umin = x / z, umax = umin, vmin = y / z, vmax = vmin;
    for (uint32_t i = 1; i < bytes / stride; i++) {
        float xi, yi, zi; memcpy(&xi, p + i * stride, 4); memcpy(&yi, p + i * stride + 4, 4);
        memcpy(&zi, p + i * stride + 8, 4); if (zi != z) return 0;
        float u = xi / z, w = yi / z;
        if (u < umin) umin = u;
        if (u > umax) umax = u;
        if (w < vmin) vmin = w;
        if (w > vmax) vmax = w;
    }
    return pause_collector_bounds(state, stride, bytes / stride, z, umin, umax, vmin, vmax);
}
int sa2v_hud_row_candidate(const void *v, uint32_t stride, uint32_t bytes) {
    return sa2v_hud_row_candidate_state(v, stride, bytes, 16u);
}

/* A "wipe": an UP quad on the 2D layer (one z in -2..-0.5, any stride) covering the whole 640x480 2D space with alpha
 * blending off. It paints over everything drawn before it, so the frame is a 2D screen from here on and the HUD rule
 * must not fire for the sprites that follow. The stage title card (shown at a stage start while the stage already runs
 * behind it) draws the player model, then an opaque black stride-16 quad (u -103.5..960, v 0..544, z -1.001), then its
 * left blue strip as 15 spike tiles of 32 v: without this the tiles counted as left HUD, moved 36 u left and the top
 * six 22 v up / bottom six 22 v down, leaving two black notches (host recording build/tc2, frame 149, 2026-10-24;
 * user shot evidence/user_shots/2026-10-24-132042.png). Gameplay frames draw no such quad (fades blend). */
static int is_wipe(const sa2v_gfx_state *st, const uint8_t *p, uint32_t stride, uint32_t n) {
    if (st->rs[27] || stride < 12 || n < 3 || n > 8) return 0;   /* rs[27] = ALPHABLENDENABLE */
    float z0, umin = 1e9f, umax = -1e9f, vmin = 1e9f, vmax = -1e9f;
    memcpy(&z0, p + 8, 4);
    if (!(z0 <= -0.5f && z0 >= -2.0f)) return 0;
    for (uint32_t i = 0; i < n; i++) {
        float x, y, z; memcpy(&x, p + i * stride, 4); memcpy(&y, p + i * stride + 4, 4); memcpy(&z, p + i * stride + 8, 4);
        if (z != z0) return 0;
        const float u = x / z0, w = y / z0;
        umin = u < umin ? u : umin; umax = u > umax ? u : umax;
        vmin = w < vmin ? w : vmin; vmax = w > vmax ? w : vmax;
    }
    return umin <= 0.0f && umax >= 640.0f && vmin <= 0.0f && vmax >= 480.0f;
}

/* While the Costumes screen is open every 2D gameplay sprite behind it is hidden (Jast 2026-11-13 shots 094616 / 100442: rings,
 * timer, score, lives, Chaos Drive slots, mech gauge showed faintly through the panel). All HUD depths qualify: -1.12..-0.9995
 * (digits, icons, action window, pause row, mech gauge), -2.0 exactly (Shadow's lives icon) and anything between. Only
 * near-full-screen sprites (fades, dimmers: >= 560 u wide and >= 300 v tall) are kept so the scene behind looks the same. */
int sa2v_hud_skinmenu_hides(float z0, float w, float h) {
    if (!((z0 > -1.12f && z0 < -0.9f) || (z0 > -2.0005f && z0 < -1.9995f))) return 0;
    return !(w >= 560.0f && h >= 300.0f);
}
#define skinmenu_hides_hud sa2v_hud_skinmenu_hides
/* HUD toggle (pause list Triangle): which HUD-depth sprites go. The same depth rule as the Costumes screen (every HUD depth, never a full-screen
 * fade / dimmer), but only the HUD classes the mover knows: left cluster (score / time / rings / lives), the right cluster (action window, timer
 * digits, boss gauges), the collected-item row (live and paused, plus an icon flying to it), the mech gauge, and the Knuckles / Rouge radar
 * (32 u icons, bottom centre, u 264..376 v 408..440). Centred middle-band UI (subtitles, message windows, results panels, title / intro cards,
 * menu art) is not in any class and is never hidden. */
int sa2v_hud_toggle_hides(float z0, float w, float h, int left_hud, int right_hud, int row_or_pickup, int mech, float umin, float umax, float vmin, float vmax) {
    if (!sa2v_hud_skinmenu_hides(z0, w, h)) return 0;
    const int radar = w <= 66.0f && h <= 66.0f && umin >= 244.0f && umax <= 400.0f && vmin >= 388.0f && vmax <= 460.0f && z0 > -1.12f && z0 < -1.08f;
    return left_hud || right_hud || row_or_pickup || mech || radar;
}
/* Mech health gauge (Tails / Eggman mech stages), measured on the host with the real draw stream (Iron Gate as Eggman, Prison Lane as
 * Tails, 2026-11-13, frame 320..328; identical in both): four pieces, ALL at z -1.1 exactly (not -1.0 as first assumed from the Vita
 * shots, which is why neither the first lift nor its relaxed version of dac865e5 ever moved it on the Vita): a stride-16 bar
 * background u 244..396 v 419..424, a degenerate stride-16 quad at u 244 (empty bar), the stride-24 frame with 18 vertices
 * u 240..400 v 418..440 and the stride-24 fill u 244..396 v 426..436. Anchored at the bar's left end (u 238..262), so the thin fill
 * of a nearly empty bar still matches; the Knuckles / Rouge hunting radar (32 x 32 icons at z -1.1, u 264..376, v 408..440) is taller
 * than 30 v and never matches. Depth -1.12..-0.99 covers -1.1 and the -1.0 variant. */
/* Lift of the mech gauge in v (Jast 2026-11-13, Vita rel56 shots playtest-1113g 14/22: the lift of 26 put the gauge, v 392..414, under the
 * subtitle band, which ends at v ~406 (px 460)). Frame v 418..440 - 10 = 408..430: just below the band and above the Chaos Drive row
 * (top v 432 after its own move). Host check: tools/hud_mech_geom_test.c */
#define SA2V_MECH_GAUGE_LIFT 10.0f
static int mech_gauge_bounds(float z0, float umin, float umax, float vmin, float vmax) {
    const float w = umax - umin, h = vmax - vmin;
    return z0 > -1.12f && z0 < -0.99f && umin >= 238.0f && umin <= 262.0f && umax <= 402.0f &&
           vmin >= 416.0f && vmax <= 442.0f && w >= 0.0f && w <= 170.0f && h >= 4.0f && h <= 30.0f;
}
/* HUD hidden (Jast playtest 2026-11-14): top-band corner / top-centre HUD that the mover's corner rules do not cover.
 *  - boss health bars ("Enemy:" gauge, top right in the Vita shot 2026-11-14-204037-1.png: frame u ~580..723, v ~3..18) are multi-vertex strips
 *    (rounded frame, more than 8 vertices) which the 2D filter dropped, so they were never classified;
 *  - the checkpoint time (HYPOTHESIS: a centred top-band text task, glyph quads at the HUD depth, v < 64, u 150..490). Host 2026-11-14: wrong, the
 *    checkpoint time is bottom right (sa2v_hud_toggle_popup_hides below); this top-centre rule is kept for any other top-centre HUD text.
 * A top-band sprite (v < 64) wholly inside u 150..490 at a HUD depth is hidden with the toggle (subtitles are low (v ~380), results / cards / message
 * windows are in the middle band: v >= 64). Test: tests/test_hud_h1.c. */
int sa2v_hud_toggle_top_hides(float z0, float umin, float umax, float vmin, float vmax) {
    (void)vmin;
    return ((z0 > -1.12f && z0 < -0.99f) || (z0 > -2.0005f && z0 < -1.9995f)) && vmax < 64.0f && umin >= 150.0f && umax <= 490.0f;
}
/* HUD hidden: the pop-ups measured with the host harness (tools/hudhide/run_hudhide.sh, 2026-11-14; HUDALL draw streams, guest return addresses):
 *  - trick / combo words ("GOOD!" .. "AWESOME!"): drawn by DispTechniqueScore_DispDelay3 0x44D360 as one z -1.000 quad each (v 108..132, sliding in
 *    from u ~340 to -37). The results screen draws labels of the same depth / size / band, so they are recognised by the game function instead:
 *    runtime/native/sa2v_hudhide_game.c sets sa2v_hud_trick_draw while 0x44D360 runs (trick = 1 below);
 *  - boss health gauge (Big Foot; BossPowerGauge 0x761D80..0x7622C0): 16 x 16 u tiles at z -1.500 (frame, "Enemy" label row v 37..69) and
 *    -1.490 (red fill, v 40..50), u 524..685: the HUD-depth window (-1.12..-0.99) never saw them, so they stayed. Top band, right of u 400, depth
 *    -1.55..-1.45. The Big Foot intro card's text at the same depth is in the middle / bottom band (v 280..413) and stays;
 *  - checkpoint time (Checkpoint display 0x6D9DA0 -> 0x6D9B50 -> number renderer 0x44EB00): 22.4 x 22.4 u digit quads at z -1.100, u 574..683,
 *    v 425.8..448.2 (bottom right, x = 640 - 135 + digits at 0.7 scale). They are glyph sized, so the bottom_glyph rule (boss intro text) kept them;
 *    glyphs that low (v >= 418) are below every intro card piece (vmax <= 416). Not the top-centre band the first HYPOTHESIS assumed.
 * glyph = the sprite is a small bottom-band glyph (bottom_glyph in sa2v_hud_adjust_state). Test: tests/test_hud_h1.c. */
int sa2v_hud_results_draw; /* set by sa2v_hudhide_game.c while the TIME results display (0x450B10, kart race results page) runs: the kart left-cut widening is off for its sprites */
int sa2v_hud_trick_draw;   /* set by sa2v_hudhide_game.c while the game's trick-word display (0x44D360) runs */
int sa2v_hud_toggle_popup_hides(float z0, float umin, float umax, float vmin, float vmax, int glyph, int trick) {
    if (trick) return !(umax - umin >= 560.0f && vmax - vmin >= 300.0f);   /* never a full-screen fade (the trick display draws none) */
    const int boss_gauge = vmax < 100.0f && umin > 400.0f && z0 > -1.55f && z0 < -1.45f;
    const int checkpoint_time = glyph && vmin >= 418.0f && vmax <= 456.0f && umin >= 400.0f && z0 > -1.12f && z0 < -1.08f;
    return boss_gauge || checkpoint_time;
}
/* HUD hidden: the whole mech gauge area, any height (thin shadow / outline lines included), before or after its lift (v 408..440; vmin >= 408 keeps subtitle glyphs, which end at v ~406). */
int sa2v_hud_toggle_mech_area(float z0, float umin, float umax, float vmin, float vmax) {
    return z0 > -1.12f && z0 < -0.99f && umin >= 236.0f && umax <= 404.0f && vmin >= 408.0f && vmax <= 446.0f && umax - umin <= 170.0f;
}
/* A long (>8 vertices) strip is admitted as a 2D sprite while hidden when it sits wholly in the top band at a screen corner or top centre. */
static int hidden_strip_bounds(float z0, float umin, float umax, float vmax) {
    return hud_depth(z0) && vmax < 100.0f && (umin > 400.0f || umax < 120.0f || (umin >= 150.0f && umax <= 490.0f));
}
static __attribute__((noinline, cold)) void hud_trace_wipe_start_log(uint16_t state, uint32_t frame, uint32_t stride, uint32_t n, float z0) {
    char line[176];
    snprintf(line, sizeof line, "HUDTRACE wipe start mode %u state %u level %d frame %u stride %u vertices %u z %.3f",
             hud_trace_mode, state, hud_trace_level, frame, stride, n, (double)z0);
    hud_trace_log(line);
}
static __attribute__((noinline, cold)) void hud_trace_wipe_end_log(uint16_t state, uint32_t frame) {
    char line[144];
    snprintf(line, sizeof line, "HUDTRACE wipe end mode %u state %u level %d frame %u",
             hud_trace_mode, state, hud_trace_level, frame);
    hud_trace_log(line);
}
int sa2v_hud_sq_pend;   /* Wave 32B: exported square_pending so d3d9 can fast-skip non-2D UP draws */
int sa2v_hud_seen3d;    /* Wave 34A: exported so d3d9 vs_3d_bm fast-skip maintains seen3d=1 across skipped 3D UP draws */
__attribute__((hot))
const void *sa2v_hud_adjust_state(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, uint32_t frame,
                                  uint16_t state, void *scratch, uint32_t scratch_bytes) {
    static uint32_t cur_frame = ~0u;
    /* This function is called only while the game is in stage play/pause, after
     * sa2v_hud_gameplay() has excluded menus, title cards and Chao UI. Do not
     * wait for a 3D draw before translating eligible sprites: some transition
     * frames submit the HUD first, leaving it briefly at the inward 4:3 layout. */
    if (frame != cur_frame) { cur_frame = frame; sa2v_hud_seen3d = 1; sa2v_hud_sq_pend = 0; }
    const int after_square = sa2v_hud_sq_pend;           /* the previous admitted draw was a pickup-row square */
    sa2v_hud_sq_pend = 0;
    if (!d->up || d->indexed || !v || d->stride < 12) return v;
    const uint32_t stride = d->stride;
    const uint32_t n = (d->vertices && d->vertices * stride == bytes) ? d->vertices : (stride ? bytes / stride : 0);
    const uint8_t *p = (const uint8_t *)v;
    /* 2D sprites: stride 24 (x y z colour u v) or stride 16 (x y z colour: the square drawn with each collected-animal /
     * Chaos Drive icon at z -1.099, Vita PICKUPDRAW frame 1524 in work/user-test-20261027/gxm.log; it stayed at the
     * 4:3 position while its stride-24 icon moved, so it showed above the icons: user shots work/vita-pickup-*.png). */
    const int hud_off = &sa2v_hud_hidden && sa2v_hud_hidden && !(&sa2v_skinmenu_open && sa2v_skinmenu_open);
    int is2d = (stride == 24 || stride == 16) && n >= 3 && n <= 192u &&   /* > 8 vertices: mech gauge (18), hidden strip, or Wave 23 batched boss bar (z in [-1.52,-1.48]), checked below */
                st->vsf[104][3] > 0.2f && st->vsf[104][3] <= 1.0f;
    float z0 = 0.0f, umin = 1e9f, umax = -1e9f, vmin = 1e9f, vmax = -1e9f;
    if (is2d) {
        static uint32_t last_z0b = 0u; static float last_iz0 = 0.0f;
        uint32_t z0b; memcpy(&z0b, p + 8, 4); memcpy(&z0, &z0b, 4);
        /* Wave 34A: exact integer range check for z0 in [-2.0f, -0.5f]: IEEE-754 bits [0xBF000000, 0xC0000000] */
        if ((uint32_t)(z0b - 0xBF000000u) > (0xC0000000u - 0xBF000000u)) is2d = 0;
        else {
            float xmin, xmax, ymin, ymax;
            memcpy(&xmin, p, 4); memcpy(&ymin, p + 4, 4);
            xmax = xmin; ymax = ymin;
            const uint8_t *vp = p + stride;
            for (uint32_t i = 1; i < n; i++, vp += stride) {
                uint32_t zb; memcpy(&zb, vp + 8, 4);
                if (zb != z0b) { is2d = 0; break; }
                float x, y; memcpy(&x, vp, 4); memcpy(&y, vp + 4, 4);
                if (x < xmin) xmin = x; else if (x > xmax) xmax = x;
                if (y < ymin) ymin = y; else if (y > ymax) ymax = y;
            }
            if (is2d) {
                float iz0;
                if (__builtin_expect(z0b == last_z0b, 1)) iz0 = last_iz0;
                else { iz0 = 1.0f / z0; last_z0b = z0b; last_iz0 = iz0; }
                /* z0 < 0 flips order: xmax*iz0 <= xmin*iz0 */
                umin = xmax * iz0; umax = xmin * iz0;
                vmin = ymax * iz0; vmax = ymin * iz0;
            }
        }
    }
    if (is2d && n > 8) {   /* a long strip at 2D depth is a HUD sprite only if it is the mech gauge frame; anything else stays "not 2D" as before */
        const int boss_bar = (stride == 24 && z0 <= -1.48f && z0 >= -1.52f && vmax < 240.0f);
        if (!boss_bar && (n > (hud_off ? 64u : 24u) || (!mech_gauge_bounds(z0, umin, umax, vmin, vmax) && !(hud_off && hidden_strip_bounds(z0, umin, umax, vmax))))) is2d = 0;
    }
    if (__builtin_expect(!st->rs[27] && n >= 3u && n <= 8u, 0) && is_wipe(st, p, stride, n)) {
        if (!hud_trace_wipe_open) {
            hud_trace_wipe_start_log(state, frame, stride, n, z0);
            hud_trace_wipe_open = 1;
        }
        sa2v_hud_seen3d = 0; return v;
    }                                                               /* opaque full-screen quad (any stride) */
    if (__builtin_expect(hud_trace_wipe_open, 0)) {
        hud_trace_wipe_end_log(state, frame);
        hud_trace_wipe_open = 0;
    }
    if (!is2d) { sa2v_hud_seen3d = 1; return v; }            /* 3D (or other) draw: this frame has a 3D scene */
    if (z0 > -1.0015f && z0 < -1.0005f) {   /* the title card's own quads (admitted only for this, sa2v_hud_gameplay_draw): never moved */
        const float a = umin, b = umax, c = vmin, e = vmax;
        /* O12 (Jast 2026-12-05 pause inventory): the paused Chaos Drive row's FIRST slot is at z -1.001001, inside this card band, so it was taken for a
         * card quad and stayed at the 4:3 place (u 348, under the mech gauge) while slots 2..10 (z -1.002..-1.0101) moved. Not a card quad: fall through. */
        if (!pause_collector_bounds(state, stride, n, z0, a, b, c, e)) {
        static unsigned said;
        if (said < 4u) { said++; char line[160]; snprintf(line, sizeof line, "HUDTRACE card quad stride %u n %u u %.1f %.1f v %.1f %.1f", stride, n, (double)a, (double)b, (double)c, (double)e); hud_trace_log(line); }
        /* spike tiles: 32 v tall, left part of the screen (15 tiles: v 0..32, 32..64, ..., 416..448, 448..480).
         * Inset each tile's texture v edge by 1 texel (1/32) and overlap adjacent tiles by 0.5 v (~0.56 px) so bilinear
         * filtering never leaves dark horizontal seam lines across the fractional 544/480 row boundaries without creating
         * visible notches along the sawtooth diagonal. Only the true bottom tile (e > 470 v, i.e. 448..480 — NEVER tile 13
         * at 416..448!) extends its lower edge 4.75 v off-screen so the strip always reaches past the bottom of 544 px. */
        if (stride == 24 && e - c > 31.0f && e - c < 33.0f && b < 260.0f && bytes <= scratch_bytes) {
            uint8_t *o = (uint8_t *)scratch;
            if (o != p) memcpy(o, p, bytes);
            const float mid = 0.5f * (c + e);
            float t0 = 1e9f, t1 = -1e9f;
            for (uint32_t i = 0; i < n; i++) { float t; memcpy(&t, o + i * stride + 20, 4); t0 = t < t0 ? t : t0; t1 = t > t1 ? t : t1; }
            const float tin = (t1 - t0) / 32.0f, tmid = 0.5f * (t0 + t1);
            const int w0_bottom = e > 470.0f && e < 500.0f;
            for (uint32_t i = 0; i < n; i++) {
                float y, t; memcpy(&y, o + i * stride + 4, 4); memcpy(&t, o + i * stride + 20, 4);
                const float w = y / z0;
                const float grow = (w0_bottom && w >= mid) ? 4.75f : 0.5f;
                const float y2 = (w < mid ? w - 0.5f : w + grow) * z0;
                t = t < tmid ? t + tin : t - tin;
                memcpy(o + i * stride + 4, &y2, 4); memcpy(o + i * stride + 20, &t, 4);
            }
            return o;
        }
        /* Solid left backing strip of the title card (tall left quad ending at screen bottom): ensure it reaches v >= 486. */
        if (b < 260.0f && e > 470.0f && e < 486.0f && e - c > 120.0f && bytes <= scratch_bytes) {
            uint8_t *o = (uint8_t *)scratch;
            if (o != p) memcpy(o, p, bytes);
            const float mid = 0.5f * (c + e);
            for (uint32_t i = 0; i < n; i++) {
                float y; memcpy(&y, o + i * stride + 4, 4);
                if (y / z0 >= mid) { const float y2 = 486.0f * z0; memcpy(o + i * stride + 4, &y2, 4); }
            }
            return o;
        }
        return v;
        }
    }
    /* After a wipe only the stage HUD itself still moves: the results screen opens with one frame of opaque white
     * (stride-16 quad, tex 999) with the HUD drawn over it, so the lives/ring icons flashed at the 4:3 position for
     * that frame (host 2026-10-27, build/hud-host/results_314.png); the title card's tiles (-1.001) stay excluded. */
    if ((!sa2v_hud_seen3d && !hud_depth(z0)) || bytes > scratch_bytes) return v;
    /* The pause Costumes screen (sa2v_skinmenu.c, z -5..-2) covers the paused scene, but HUD sprites the game draws later
     * (mech health gauge, empty Chaos Drive slots, lives) showed through below its panel (Jast 2026-11-13). While it is
     * open, the HUD-depth sprites (-1.0 / -1.1 live, -1.0101..-1.001 paused row) are collapsed to zero area; full-width
     * fades and dimmers (wider than 320 u or taller than 120 v) are kept so the scene behind looks the same. */
    if (&sa2v_skinmenu_open && sa2v_skinmenu_open && skinmenu_hides_hud(z0, umax - umin, vmax - vmin)) {
        uint8_t *o = (uint8_t *)scratch;
        memcpy(o, v, bytes);
        for (uint32_t i = 1; i < n; i++) memcpy(o + i * stride, p, 8);   /* every vertex at the first one's x, y: nothing drawn */
        return o;
    }
    /* Pause dimmer (Jast 2026-11-13: "pause menu still not big enough to fill entire screen on right and bottom"): the game's dimmer is an
     * untextured (stride 16) blended quad authored for 640 x 480; on the widened 2D layer it stops short of the right and bottom edges. While
     * the game is paused (state 17), any such near-full-size blended colour quad is stretched over the whole layer (u -120..760, v -8..500;
     * the layer is u -103.5..743.5 and v 0..480 at 960 x 544). Textured quads (the panel, movie / title art) are never touched.
     * HYPOTHESIS: this is the quad that leaves the strips; the HUDTRACE "pause dimmer" line logs its measured bounds once. */
    if (state == 17u && stride == 16u && st->rs[27] && n >= 4 && n <= 6 && umax - umin >= 560.0f && vmax - vmin >= 380.0f &&
        (umax < 760.0f || vmax < 500.0f || umin > -120.0f || vmin > -8.0f)) {
        static int logged;
        if (!logged) {
            char line[160];
            snprintf(line, sizeof line, "HUDTRACE pause dimmer widened: z %.4f u %.1f %.1f v %.1f %.1f", (double)z0, (double)umin, (double)umax, (double)vmin, (double)vmax);
            hud_trace_log(line); logged = 1;
        }
        const float um = 0.5f * (umin + umax), vm = 0.5f * (vmin + vmax);
        if (scratch != v) memcpy(scratch, v, bytes);
        uint8_t *o = (uint8_t *)scratch;
        for (uint32_t i = 0; i < n; i++) {
            float x, y; memcpy(&x, o + i * stride, 4); memcpy(&y, o + i * stride + 4, 4);
            x = ((x / z0 < um) ? -120.0f : 760.0f) * z0; y = ((y / z0 < vm) ? -8.0f : 500.0f) * z0;
            memcpy(o + i * stride, &x, 4); memcpy(o + i * stride + 4, &y, 4);
        }
        return scratch;
    }
    /* Results windows are centred, but their small corner caps land close enough
     * to the HUD cutoffs to look like edge UI. Keep those pieces fixed so they
     * stay attached to the panel through totals and rank transitions. The real
     * HUD clusters are wider (score/time/rings, action prompts) or at the extreme
     * bottom (lives and pickups), so this narrow middle-edge guard leaves them alone. */
    const float sprite_w = umax - umin;
    const int result_corner = sprite_w < 32.0f && vmin > 90.0f && vmax < 370.0f &&
        ((umin > 80.0f && umax < 140.0f) || (umin > 500.0f && umax < 560.0f));
    if (result_corner) return v;
    /* Results panels use narrow, tall side rails outside the central box. They
     * look like edge HUD by position alone, but must stay attached to the panel. */
    if (umax - umin < 16.0f && vmax - vmin > 80.0f) return v;
    const sa2v_hud_cfg *c = &sa2v_hud_cfg_g;
    const int top_hud = vmax < c->top_max;
    /* Kart races (Kart Race 70/71, Route 101 / Route 280 33; tester report 2026-11-16): the kart timer row is drawn digit by digit
     * at u 35..141 ("00:00:" then the two ms digits at u 109..141) with the "sec." label under it at u 106..157 (v 80..91, next to
     * the big seconds digits at u 26..98). With the normal left cut (u < 120) the ms digits and "sec." stayed at the 4:3 place while
     * the rest of their rows moved left and up, so they floated apart (host HUDALL capture, boot_stage 70, frame 1499). In kart levels
     * the left top cluster reaches u 220 (slide-in u 156..207 at its widest); nothing else in the kart top band lies in u 120..400. */
    const int kart_level = hud_trace_level == 70 || hud_trace_level == 71 || hud_trace_level == 33;
    const float left_max = (kart_level && top_hud && !sa2v_hud_results_draw) ? 220.0f : c->left_max;   /* not for the results page (sa2v_hudhide_game.c, 0x450B10) */
    /* Kart HUD (Jast pt53: "the place you are in is too close to the ring counter, maybe that should be at the bottom right. also lap could do with moving a little
     * bit to the left so the 1/3 is aligned a bit better with the rest of the hud"). Host HUDALL capture (boot_stage 71, frames 1500..2300, tex 605, z -1.0 exactly):
     *   - the place ("6th"): three pieces u -23..65, v 110..146 (digit u -23..21 v 110..145, "th" u 26..60 v 126..144, underline u -23..65 v 136..146), directly under the
     *     ring counter (z -1.1, v 96..128) which it crowded: the whole group goes to the bottom right corner (right edge u 667 like the timer's, bottom v 446 like the lives);
     *   - "LAP n / N": three pieces u 586..679, v 88..117; its right edge (679) stuck 12 u out past the lap times above it (right edge 667): -12 u. */
    const int kart_z1 = stride == 24 && z0 > -1.0005f && z0 < -0.9995f;
    const int kart_place = kart_level && top_hud && kart_z1 && umin >= -30.0f && umax <= 70.0f && vmin >= 105.0f && vmax <= 150.0f;
    const int kart_lap = kart_level && top_hud && kart_z1 && umin >= 580.0f && umax <= 690.0f && vmin >= 85.0f && vmax <= 120.0f;
    const int bottom_hud = vmin > c->bottom_min;
    const float sh = vmax - vmin;
    /* Mech health gauge observed in the Vita H1 capture: centered above the bottom-right Chaos Drive row at z=-1.0,
     * u~240..400, v~420..440. Keep this narrow bounds check to avoid moving other centered stage UI; the bar is made
     * of multiple quads whose width changes with remaining health. -18 v (about 20 screen pixels up at 960x544; Jast 2026-11-12:
     * the old +18 pushed it into the Chaos Drive row, which grows left under the bar once it holds 6+ items) lifts it clear of
     * the row's top (v ~432) without changing the existing edge-HUD offsets. */
    /* Jast 2026-11-13 (Vita shot 125211-10, mech stage, gauge still touching the first Chaos Drive): see mech_gauge_bounds. Lift 26 v (~29 px) clears the row
     * (row top v 432 after its own move; gauge v 418..440 -> 392..414). */
    const int mech_health = mech_gauge_bounds(z0, umin, umax, vmin, vmax);
    /* Issue 27 (Jast 2026-11-19): the mech gauge and the Knuckles / Rouge radar still flashed on the title card, and the gauge showed a thin grey line before it
     * appeared. Cause (HYPOTHESIS, matches the pause-list HUD fix of 2026-11-14): only the pieces that pass mech_gauge_bounds (h >= 4 v) were held back; the
     * gauge's thin shadow / empty-bar line and the radar's 32 u icons were not classed, so they drew at once. While the card is live (only HUD-depth sprites
     * reach this function then; the card's own tiles at z -1.001 are never admitted) hold back the whole gauge area and the radar area. */
    const int title_hold = hud_title_live && (mech_health || sa2v_hud_toggle_mech_area(z0, umin, umax, vmin, vmax) ||
        (sprite_w <= 66.0f && sh <= 66.0f && umin >= 244.0f && umax <= 400.0f && vmin >= 388.0f && vmax <= 460.0f && z0 > -1.12f && z0 < -1.08f));
    if (sa2v_hud_dump >= 2 && hud_trace_mode == 5u && hud_trace_level != 90) {   /* TEST ONLY (run.cfg hud_dump=2): HUDPIECE lines (see sa2v_hud_piece_step) */
        char line[240];
        if (sa2v_hud_piece_card(hud_trace_level, frame, hud_title_live, line, sizeof line)) hud_trace_log(line);
        if (sa2v_hud_piece_step(hud_trace_level, state, frame, stride, n, z0, umin, umax, vmin, vmax, title_hold, 1, line, sizeof line)) hud_trace_log(line);
    }
    if (title_hold) {                  /* the title card is still up: no gauge / radar (it flashed at the start of the mech and hunting stages) */
        uint8_t *o = (uint8_t *)scratch;
        if (o != v) memcpy(o, v, bytes);
        for (uint32_t i = 1; i < n; i++) memcpy(o + i * stride, o, 8);   /* every vertex at the first one's x, y: nothing drawn */
        return o;
    }
    /* ov1203 #14 (Jast: Infinite Lives should hide the number and keep the character icon): the 0x44EB00 wrap in sa2v_cheats.c did not take the
     * Vita draw (Vita CE shots ov1203a: "99" still drawn). The life digits are the only bottom-left HUD pieces at the digit depth -1.1 (the icon is at
     * -1.0 / -2.0 exactly, see the top of this file); collapse them like the hidden-HUD path does. */
    if (&sa2v_hud_hide_life_digits && sa2v_hud_hide_life_digits && bottom_hud && umax < c->left_max && z0 > -1.104f && z0 < -1.096f &&
        sprite_w < 40.0f && sh < 48.0f && !sa2v_hud_results_draw) {
        uint8_t *o = (uint8_t *)scratch;
        if (o != v) memcpy(o, v, bytes);
        for (uint32_t i = 1; i < n; i++) memcpy(o + i * stride, o, 8);   /* every vertex at the first one's x, y: nothing drawn */
        return o;
    }
    if (hud_title_pre) return v;       /* card before the stage load (states 1..6): only the hold above applies, nothing moves */
    /* The collected-item row (animals / Chaos Drives, bottom right): every icon and the square drawn under it are at
     * z -1.099 exactly (Vita PICKUPDRAW, work/user-test-20261027/gxm.log: square stride 16 and icon stride 24 both
     * -1.099; the rest of the HUD is at -1.1 / -1.0 / -2.0). The row grows leftwards one ~38 u slot per item from
     * u 658, so from the sixth item on its icons start left of right_min (520) and stayed at the 4:3 place while the
     * five right-hand ones moved: user shot evidence/user_shots/s_2026-10-27-154523.png (two icons up and left of the
     * other five). The whole row is one group: any bottom-band pickup sprite right of the left HUD moves with it. */
    const int pickup = z0 > -1.0994f && z0 < -1.0986f;
    /* Row membership must not depend on u or on the exact depth: with 10 items (user shot s_2026-10-27-163700.png, build
     * with the -1.099 rule) slots 6-10 (u ~316..514) still stayed at the 4:3 place, so those icons are not all at -1.099.
     * What every item has (Vita PICKUPDRAW): a small stride-16 square (28x28 u) at the HUD depth drawn right before its
     * stride-24 icon (32x32). So: a bottom-band stride-16 square of 16..48 u at the HUD depth right of the left HUD is a
     * row square; the draw right after it is its icon; both move with the row. Plus any -1.099 sprite (as before). */
    const int row_square = stride == 16 && bottom_hud && z0 > -1.12f && z0 < -1.08f && umin > c->left_max &&
                           sprite_w >= 16.0f && sprite_w <= 48.0f && sh >= 16.0f && sh <= 48.0f;
    if (row_square) sa2v_hud_sq_pend = 1;
    const int row_member = bottom_hud && umin > c->left_max && (pickup || row_square || (stride == 24 && after_square));
    const int pause_member = pause_collector_bounds(state, stride, n, z0, umin, umax, vmin, vmax);
    /* Boss intro info text (Big Foot "F-6t BIG FOOT / Ground/Air Combat Walker / spec lines", Jast playtest 2026-11-13 shots 234440..234443):
     * the game draws it glyph by glyph in the middle of the screen (u ~368..640, v ~290..400, bottom band). The glyphs right of right_min (520)
     * were taken for the collected-item row and moved right and down (+row_down +life_down, ~29 px), so "Walkers" lost its tail
     * ('Walke' + a displaced 'rs') and moved glyphs landed on the next spec line. The real bottom-right HUD is the pickup row: 28 u squares, 32 u
     * icons and -1.099 / row members (checked first); a small bottom-band sprite (under 24 u wide and tall) that is none of them is text. */
    /* rel67 (Jast 2026-11-14: the title card's "rs" and its underline still sat apart from "Walke"): the card also has pieces 24+ u wide (the
     * underline, wider glyph pieces; shots 234440..234443 put them at u ~370..650, v ~320..350). Everything in the right half above v 416 is the card,
     * not the item row (row v >= 432) or the mech gauge (handled above). */
    const int intro_card = umin >= 360.0f && vmax <= 416.0f && !mech_health;
    const int bottom_glyph = bottom_hud && !row_member && !pause_member && !pickup && !row_square &&
                             ((umax - umin < 24.0f && vmax - vmin < 24.0f) || intro_card);
    /* The square under each pickup icon (stride 16, z -1.099) is drawn first with z write on and ZFUNC LESS, the icon
     * (stride 24, z -1.099) after it with LESSEQUAL, no z write, through another vertex program (Vita PICKUPDRAW). Both
     * land on the same depth, so the icon shows only if the two programs produce bit-equal depth; when the square wins,
     * the icon is lost and the square is all that shows (user: icons "sometimes black", once a white square). Pull the
     * icon forward a hair: x, y and z scaled by 0.999 keep its screen position (u = x/z, v = y/z) and, in the 2D sprite
     * shader (67664a33293a: depth = 1 + 1/z, w = 1), move its depth from 0.09008 to 0.08917, ~1 % in front of the square
     * whatever that program rounds; the icon writes no depth, so nothing drawn later sees a difference. Applied in every
     * band (the icon flies in from the item through the middle of the screen with its square). */
    const float k = (stride == 24 && !pause_member && (pickup || row_member)) ? 0.999f : 1.0f;
    if (&sa2v_hud_hidden && sa2v_hud_hidden && !(&sa2v_skinmenu_open && sa2v_skinmenu_open)) {
        const int left_cls = (top_hud || bottom_hud) && umax < left_max;
        const int right_cls = (top_hud || bottom_hud) && !left_cls && ((umin > c->right_min && !bottom_glyph) || (umin > 400.0f && vmax < 100.0f));
        const int top_ctr = sa2v_hud_toggle_top_hides(z0, umin, umax, vmin, vmax);
        const int popup = sa2v_hud_toggle_popup_hides(z0, umin, umax, vmin, vmax, bottom_glyph, sa2v_hud_trick_draw);
        /* Jast 2026-11-14: a thin "shadow line" of the mech health bar stayed while hidden: pieces under 4 v tall (the bar's shadow / damage
         * pop-up line) fail mech_gauge_bounds' h >= 4, so they were never classed as the gauge. While hidden, any HUD-depth piece inside the
         * gauge's area (u 236..404, v 412..446, either side of the lift) counts as the gauge. */
        const int mech_any = sa2v_hud_toggle_mech_area(z0, umin, umax, vmin, vmax);
        if (top_ctr || popup || sa2v_hud_toggle_hides(z0, sprite_w, sh, left_cls, right_cls, row_member || pause_member || pickup, mech_health || mech_any, umin, umax, vmin, vmax)) {
            uint8_t *o = (uint8_t *)scratch;
            if (o != v) memcpy(o, v, bytes);
            for (uint32_t i = 1; i < n; i++) memcpy(o + i * stride, o, 8);   /* every vertex at the first one's x, y: nothing drawn */
            return o;
        }
        if (sa2v_hud_dump) {   /* TEST ONLY (run.cfg hud_dump=1): each distinct 2D sprite still drawn while the HUD is hidden (what a missing rule leaves) */
            static uint32_t seen[256]; static unsigned nseen;
            const uint32_t key = ((uint32_t)(int)(umin / 8.0f + 64.0f) << 22) ^ ((uint32_t)(int)(vmin / 8.0f + 64.0f) << 13) ^ (uint32_t)(int)(-z0 * 1000.0f) ^
                                 (stride << 27) ^ ((uint32_t)(n & 63u) << 7);
            unsigned i = 0;
            while (i < nseen && seen[i] != key) i++;
            if (i == nseen && nseen < 256u) {
                seen[nseen++] = key;
                char line[200];
                snprintf(line, sizeof line, "HUDSHOW level %d state %u stride %u n %u z %.4f u %.1f %.1f v %.1f %.1f glyph %d trick %d",
                         (int)hud_trace_level, state, stride, n, (double)z0, (double)umin, (double)umax, (double)vmin, (double)vmax, bottom_glyph, sa2v_hud_trick_draw);
                hud_trace_log(line);
            }
        }
    }
    if (!top_hud && !bottom_hud && k == 1.0f) return v;   /* middle-band UI is never screen-corner HUD */
    static float last_c104w = 0.0f, last_extra = 0.0f;
    float extra;
    const float c104w = st->vsf[104][3];
    if (__builtin_expect(c104w == last_c104w, 1)) extra = last_extra;
    else { extra = (1.0f / c104w - 1.0f) * 320.0f; last_c104w = c104w; last_extra = extra; }
    float delta = c->delta;
    if (delta > extra - 8.0f) delta = extra - 8.0f;      /* same delta for every sprite so clusters stay together */
    if (delta < 0.0f) delta = 0.0f;
    const float up = clampf(c->up, 0.0f, 40.0f), down = clampf(c->life_down, 0.0f, 40.0f);
    float act = clampf(c->action, 0.0f, 30.0f);
    if (delta + act > extra - 4.0f) act = extra - 4.0f - delta > 0.0f ? extra - 4.0f - delta : 0.0f;
    float du = 0.0f, dv = mech_health ? -SA2V_MECH_GAUGE_LIFT : 0.0f;    /* shift in u/v units (+u right, +v down) */
    if (!top_hud && !bottom_hud) {
        /* middle band: no corner move (only the pickup icon's depth nudge below) */
    } else if (kart_place) {                             /* kart place: the bottom right corner, the collected-item row's margins */
        du = (667.0f - 65.0f) + delta - clampf(c->row_in, 0.0f, delta);
        dv = (446.0f - 146.0f) + down + clampf(c->row_down, 0.0f, 8.0f);
    } else if (umax < left_max) {                        /* left HUD (kart: wider top cluster) */
        const float out = clampf(top_hud ? c->left_out : c->life_out, 0.0f, 40.0f);
        du = -clampf(delta + out, 0.0f, extra - 4.0f > delta ? extra - 4.0f : delta);
        if (top_hud) dv = -(up + clampf(c->left_up, 0.0f, 8.0f));
        else dv = down;
    } else if ((umin > c->right_min && !bottom_glyph) || (umin > 400.0f && vmax < 100.0f) ||
               row_member || pause_member) {                                     /* right HUD (full timer group; whole pickup row) */
        du = delta;
        /* Timed stages put the countdown's first digits left of right_min. Include
         * the leftmost timer sprites (u > 400) so every digit shares one offset rather
         * than splitting at either threshold (Green Forest shot 2026-10-24-153149.png). */
        if (top_hud) { du += act; dv = -(up + act); if (kart_lap) du -= 12.0f; }
        else { du -= clampf(c->row_in, 0.0f, delta); dv = down + clampf(c->row_down, 0.0f, 8.0f); /* collected animals/drives: one group, even margins */
            if (pause_member) { du -= clampf(c->pause_in, 0.0f, 12.0f); dv += clampf(c->pause_down, 0.0f, 6.0f); } }
    }
    if (sa2v_hud_dump && vmax > 280.0f && umin > c->left_max) {   /* TEST ONLY (run.cfg hud_dump=1): each distinct bottom-right 2D sprite once, with what the mover did (Iron Gate / Eggman pickup row, 2026-11-13) */
        static uint32_t seen[256]; static unsigned nseen;
        const uint32_t key = ((uint32_t)(uint16_t)hud_trace_level << 20) ^ ((uint32_t)(int)(umin + 200.0f) << 9) ^ ((uint32_t)(int)(vmin + 200.0f) << 3) ^
                             (uint32_t)(int)(-z0 * 1000.0f) ^ (stride << 29) ^ ((uint32_t)state << 24);
        unsigned i = 0;
        while (i < nseen && seen[i] != key) i++;
        if (i == nseen && nseen < 256u) {
            seen[nseen++] = key;
            char line[200];
            snprintf(line, sizeof line, "HUDROW level %d state %u stride %u n %u z %.4f u %.1f %.1f v %.1f %.1f move %.1f %.1f pickup %d sq %d member %d aftersq %d",
                     (int)hud_trace_level, state, stride, n, (double)z0, (double)umin, (double)umax, (double)vmin, (double)vmax, (double)du, (double)dv,
                     pickup, row_square, row_member, after_square);
            hud_trace_log(line);
        }
    }
    if (sa2v_hud_dump && !top_hud && !bottom_hud && hud_depth(z0) && !(umin <= 0.0f && umax >= 640.0f)) {   /* TEST ONLY: mid-band HUD-depth sprites (trick words, score pop-ups, checkpoint time) */
        static uint32_t seen[256]; static unsigned nseen;
        const uint32_t key = ((uint32_t)(int)(umin + 200.0f) << 17) ^ ((uint32_t)(int)(vmin + 200.0f) << 6) ^ (uint32_t)(int)(-z0 * 1000.0f) ^ (stride << 29) ^ ((uint32_t)n << 24);
        unsigned i = 0;
        while (i < nseen && seen[i] != key) i++;
        if (i == nseen && nseen < 256u) {
            seen[nseen++] = key;
            char line[200];
            snprintf(line, sizeof line, "HUDMID level %d state %u stride %u n %u z %.4f u %.1f %.1f v %.1f %.1f", (int)hud_trace_level, state, stride, n, (double)z0, (double)umin, (double)umax, (double)vmin, (double)vmax);
            hud_trace_log(line);
        }
    }
    if (du == 0.0f && dv == 0.0f && k == 1.0f) return v;
    const float dx = du * z0, dy = dv * z0;             /* vertex = u*z, v*z */
    uint8_t *o = (uint8_t *)scratch;
    if (scratch != v) {
#if defined(__ARM_NEON)
        if (__builtin_expect(bytes == 96u, 1)) {
            const uint8_t *s_ = (const uint8_t *)v;
            vst1q_u8(o,       vld1q_u8(s_));       vst1q_u8(o + 16u, vld1q_u8(s_ + 16u));
            vst1q_u8(o + 32u, vld1q_u8(s_ + 32u)); vst1q_u8(o + 48u, vld1q_u8(s_ + 48u));
            vst1q_u8(o + 64u, vld1q_u8(s_ + 64u)); vst1q_u8(o + 80u, vld1q_u8(s_ + 80u));
        } else if (bytes == 64u) {
            const uint8_t *s_ = (const uint8_t *)v;
            vst1q_u8(o,       vld1q_u8(s_));       vst1q_u8(o + 16u, vld1q_u8(s_ + 16u));
            vst1q_u8(o + 32u, vld1q_u8(s_ + 32u)); vst1q_u8(o + 48u, vld1q_u8(s_ + 48u));
        } else
#endif
        memcpy(o, v, bytes);
    }
    if (__builtin_expect(k == 1.0f, 1)) {
        for (uint32_t i = 0; i < n; i++, o += stride) {
            float x, y; memcpy(&x, o, 4); memcpy(&y, o + 4, 4);
            x += dx; y += dy;
            memcpy(o, &x, 4); memcpy(o + 4, &y, 4);
        }
    } else {
        for (uint32_t i = 0; i < n; i++, o += stride) {
            float x, y, z; memcpy(&x, o, 4); memcpy(&y, o + 4, 4); memcpy(&z, o + 8, 4);
            x = (x + dx) * k; y = (y + dy) * k; z *= k;
            memcpy(o, &x, 4); memcpy(o + 4, &y, 4); memcpy(o + 8, &z, 4);
        }
    }
    return scratch;
}

/* Chao World, a Costumes menu open (compact panel OR full screen): every other 2D sprite of the game goes (Jast pt48: "Chao stat HUD still overlaps both costume
 * menus": the Swim / Fly / Run / Power / Stamina bars drew over the compact panel and over the full screen's portraits although c846d518 collapses z -1.2..-0.5 in
 * sa2v_hud_chao). Called by m_DrawPrimitiveUP BEFORE the HUD gates (matrix test, colour-alpha test of sa2v_hud_chao), so a panel drawn with a slide matrix or
 * fading alpha is covered too. The menu's own sprites are told apart by sa2v_skinmenu_drawing (set only around its draw loop), not by depth, so the widened band
 * -5.0..-0.5 cannot touch them. Only equal-z 2D quads / strips are collapsed; full-screen fades and dimmers (>= 560 u x 300 v) are kept, as are 3D draws (vertex
 * z differs). Nothing is stored: the sprites return the frame the menu closes. UNVERIFIED on a Vita (the stat panel's real z / matrix are not measured:
 * HUDCHAOMENU lines name the first 24 distinct sprites it collapsed, so a Vita log shows what the panel really is). */
const void *sa2v_hud_chao_menu(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, void *scratch, uint32_t scratch_bytes) {
    if (!(&sa2v_skinmenu_open && sa2v_skinmenu_open) || (&sa2v_skinmenu_drawing && sa2v_skinmenu_drawing)) return v;
    if (!d->up || d->indexed || !v || (d->stride != 24 && d->stride != 16)) return v;
    const uint32_t stride = d->stride, n = bytes / stride;
    if (n < 3 || bytes > scratch_bytes) return v;
    const uint8_t *p = (const uint8_t *)v;
    float z0; memcpy(&z0, p + 8, 4);
    if (!(z0 <= -0.5f && z0 >= -5.0f)) return v;
    float umin = 1e9f, umax = -1e9f, vmin = 1e9f, vmax = -1e9f;
    for (uint32_t i = 0; i < n; i++) {
        float x, y, z; memcpy(&x, p + i * stride, 4); memcpy(&y, p + i * stride + 4, 4); memcpy(&z, p + i * stride + 8, 4);
        if (z != z0) return v;
        const float u = x / z0, w = y / z0;
        umin = u < umin ? u : umin; umax = u > umax ? u : umax;
        vmin = w < vmin ? w : vmin; vmax = w > vmax ? w : vmax;
    }
    if (umax - umin >= 560.0f && vmax - vmin >= 300.0f) return v;          /* a fade / dimmer */
    {
        static uint32_t seen[24]; static unsigned nseen;
        const uint32_t key = ((uint32_t)(int)(umin + 200.0f) << 17) ^ ((uint32_t)(int)(vmin + 200.0f) << 6) ^ (uint32_t)(int)(-z0 * 1000.0f) ^ (stride << 29);
        unsigned i = 0;
        while (i < nseen && seen[i] != key) i++;
        if (i == nseen && nseen < 24u) {
            seen[nseen++] = key;
            char line[200];
            snprintf(line, sizeof line, "HUDCHAOMENU collapsed stride %u n %u z %.4f u %.1f %.1f v %.1f %.1f vsf104a %.2f c0w %.3f", stride, n, (double)z0, (double)umin, (double)umax, (double)vmin, (double)vmax,
                     (double)(st ? st->vsf[104][3] : 0.0f), (double)(st ? st->vsf[0][3] : 0.0f));
            hud_trace_log(line);
        }
    }
    uint8_t *o = (uint8_t *)scratch;
    if (o != v) memcpy(o, v, bytes);
    for (uint32_t i = 1; i < n; i++) memcpy(o + i * stride, o, 8);
    return o;
}

/* Chao World (level 90) stays out of the corner mover (its edge sprites are decorative, see sa2v_hud_gameplay);
 * sa2v_hud_chao places only named items, with the positions measured on the Vita (hud_dump, evidence/hud-chao2-20261107-0855):
 *   - gardens, Kindergarten, lobby (areas 1 2 3 6 7): the action prompt, same window as in a stage, same offset (+48 u, -34 v);
 *   - race course (area 4): the TIME / C.R. rows (z -1.15, u 396..552), at v 40 / 58 in the race and v 66 / 84 on the podium,
 *     go to the top right corner with the prompt's margins. The chao's name is not an UP sprite, so it cannot move here;
 *     the name and the stamina bar under it stay together in the game's place.
 * run.cfg hud_dump=1 (TEST ONLY) logs each distinct 2D sprite position once. */
int sa2v_hud_dump;
/* H1 (Jast 2026-11-28: "in Chao Race the stamina meter and other HUD elements aren't configured for the Vita's longer screen"). run.cfg chao_race_hud= bit mask,
 * race course (area 4) only, same window and Jast-approved margins as the stage HUD (screen window u -103.5..742, v 0..480; 18 px / 16 px = 15.9 u / 14.1 v):
 *   bit 1 (default ON): the minimap (frame / background z -1.5 / -1.4 at u 20..148, v 30..158 and the racer dots z -1.1 .. -1.37 on it, measured on the Vita, evidence
 *         r10c-chaorace2 HUDDUMP) goes to the top left corner. It sat at u 20, i.e. 140 px from the left edge, in the 4:3 place.
 *   bit 2 (default ON since 2026-12-03, Jast approved; was OFF until the name could move with it, see sa2v_hud_chao_race_block): the chao's name + "stamina" label + bar (u 396..556, name v ~88..100, label v 104..116, bar v 117..130; z -1.0
 *         and the stride-16 gradient at z -1.163 / -1.164) go to the top right UNDER the TIME / C.R. rows, right edge aligned with them (u 728.5). The NAME was not seen
 *         in the HUDDUMP (not a stride 24 / 16 flat UP quad that passes the gate), so moving the bar alone would split the pair: hence off by default.
 *         Vita check: chao_race_hud=3 hud_dump=1, one race: HUDRACE lines name what the name's draw is; the screenshot must show name + bar together under C.R. */
int sa2v_hud_chao_race = 3;
#define CHAO_RACE_MAP_DU (-116.0f)
#define CHAO_RACE_MAP_DV (-18.0f)
#define CHAO_RACE_STAM_DU (172.5f)
#define CHAO_RACE_STAM_DV (-30.0f)
int sa2v_hud_chao_race_map(float z0, float umin, float umax, float vmin, float vmax) {   /* minimap piece? (area 4) */
    return z0 <= -1.09f && z0 >= -1.52f && umin >= -5.0f && umax <= 175.0f && vmin >= 5.0f && vmax <= 185.0f;
}
int sa2v_hud_chao_race_stamina(float z0, float umin, float umax, float vmin, float vmax) {   /* name / stamina label / bar piece? (area 4) */
    const int z_ok = (z0 <= -0.999f && z0 >= -1.001f) || (z0 <= -1.162f && z0 >= -1.165f);
    return z_ok && umin >= 385.0f && umax <= 565.0f && vmin >= 80.0f && vmax <= 135.0f;
}
/* pt1205j 8e / 8f (Jast-approved mock-ups mockups_pt1205j/inventory/8e_shop_icons.png, 8f_pause_inventory.png): the Chao World carried items (up to 5 stars / seeds / hats,
 * 32x32 quads, 40 u apart, stride 24, n 4) go to the bottom left, first icon at screen x 48 (u -61.17 in the 16:9 window; 960 px = 847.06 u, 1.1333 px per u).
 *   8f pause (MEASURED on the Vita, evidence/playtest-final1205j/logs/log_prev.txt HUDCHAOMENU): z -1.5, u 48 + 40 i, v 408..440 -> same row, first icon at u -61.17 (du -109.17).
 *   8e shop (position MEASURED from shot 2026-12-05-203534-39.png: icon 1 at screen x 534 / y 36 = u 368, v 32, pitch 45 px = 40 u; the DEPTH is UNVERIFIED, assumed the same
 *         sprite code as the pause row, so z -1.6..-1.4 is accepted): -> first icon u -61.17, v 440 (screen y 499, under the message box).
 * Returns 1 (pause) / 2 (shop) and the shift, else 0. Not applied in the race course (area 4). */
#define CHAO_INV_U0 (48.0f * 480.0f / 544.0f - 103.53f)
int sa2v_hud_chao_inv_shift(float z0, float umin, float umax, float vmin, float vmax, float *du, float *dv) {
    const float w = umax - umin, h = vmax - vmin;
    if (w < 31.5f || w > 32.5f || h < 31.5f || h > 32.5f) return 0;
    if (z0 > -1.51f && z0 < -1.49f && vmin > 407.5f && vmin < 408.5f && umin > 47.5f && umin < 210.5f) {
        *du = CHAO_INV_U0 - 48.0f; *dv = 0.0f; return 1;
    }
    if (z0 > -1.6f && z0 < -1.4f && vmin > 30.0f && vmin < 34.0f && umin > 367.0f && umin < 530.0f) {
        *du = CHAO_INV_U0 - 368.0f; *dv = 440.0f - 32.0f; return 2;
    }
    return 0;
}
/* TEST ONLY (hud_dump >= 1): what arrives in the race name's place, whatever the stride / depth, once per distinct draw */
static void chao_race_probe(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes) {
    const uint32_t stride = d->stride;
    if (!sa2v_hud_dump || !d->up || !v || stride < 12u || stride > 64u || bytes < stride) return;
    const uint32_t n = bytes / stride;
    const uint8_t *p = (const uint8_t *)v;
    float z0; memcpy(&z0, p + 8, 4);
    if (z0 > -0.5f || z0 < -2.0f) return;
    float umin = 1e9f, umax = -1e9f, vmin = 1e9f, vmax = -1e9f; int flat = 1;
    for (uint32_t i = 0; i < n; i++) {
        float x, y, z; memcpy(&x, p + i * stride, 4); memcpy(&y, p + i * stride + 4, 4); memcpy(&z, p + i * stride + 8, 4);
        if (z != z0) flat = 0;
        const float u = x / z, w = y / z;
        umin = u < umin ? u : umin; umax = u > umax ? u : umax; vmin = w < vmin ? w : vmin; vmax = w > vmax ? w : vmax;
    }
    if (!(umax >= 380.0f && umin <= 575.0f && vmax >= 78.0f && vmin <= 104.0f)) return;   /* the name's box */
    static uint32_t seen[64]; static unsigned nseen;
    const uint32_t key = ((uint32_t)(int)(umin + 200.0f) << 17) ^ ((uint32_t)(int)(vmin + 200.0f) << 6) ^ (uint32_t)(int)(-z0 * 1000.0f) ^ (stride << 26) ^ ((uint32_t)flat << 25) ^ (d->indexed ? 1u << 24 : 0u);
    unsigned i = 0;
    while (i < nseen && seen[i] != key) i++;
    if (i < nseen || nseen >= 64u) return;
    seen[nseen++] = key;
    char line[200];
    snprintf(line, sizeof line, "HUDRACE name-box draw stride %u n %u idx %d flat %d z %.3f u %.1f %.1f v %.1f %.1f vsf104w %.3f", stride, n, d->indexed ? 1 : 0, flat,
             (double)z0, (double)umin, (double)umax, (double)vmin, (double)vmax, (double)st->vsf[104][3]);
    hud_trace_log(line);
}

const void *sa2v_hud_chao(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, int32_t area, uint16_t state,
                          void *scratch, uint32_t scratch_bytes) {
    if (area == 4 && sa2v_hud_dump) chao_race_probe(st, d, v, bytes);
    if (!d->up || d->indexed || !v || !(st->vsf[104][3] > 0.2f && st->vsf[104][3] <= 1.0f)) return v;
    /* strides 24 / 16 everywhere; in the race (stamina bit) also 20 / 28 / 32 for the name's draw (position first, z at +8 in all of them) */
    if (d->stride != 24 && d->stride != 16 && !(area == 4 && (sa2v_hud_chao_race & 2) && (d->stride == 20 || d->stride == 28 || d->stride == 32))) return v;
    const uint32_t stride = d->stride, n = bytes / stride;
    if (n < 3 || bytes > scratch_bytes) return v;   /* the chao name is one long strip, not a quad */
    const uint8_t *p = (const uint8_t *)v;
    float z0; memcpy(&z0, p + 8, 4);
    if (!(z0 <= -0.5f && z0 >= -2.0f)) return v;
    float umin = 1e9f, umax = -1e9f, vmin = 1e9f, vmax = -1e9f;
    for (uint32_t i = 0; i < n; i++) {
        float x, y, z; memcpy(&x, p + i * stride, 4); memcpy(&y, p + i * stride + 4, 4); memcpy(&z, p + i * stride + 8, 4);
        if (z != z0) return v;
        const float u = x / z0, w = y / z0;
        umin = u < umin ? u : umin; umax = u > umax ? u : umax;
        vmin = w < vmin ? w : vmin; vmax = w > vmax ? w : vmax;
    }
    if (sa2v_hud_dump && (vmax < 200.0f || sa2v_hud_dump >= 3)) {   /* hud_dump=3: also the lower screen (course list, help box, panels) */
        static uint32_t seen[512]; static unsigned nseen;
        const uint32_t key = ((uint32_t)(area & 15) << 28) ^ ((uint32_t)(int)(umin + 200.0f) << 17) ^ ((uint32_t)(int)(vmin + 200.0f) << 6) ^ (uint32_t)(int)(z0 * -40.0f) ^ (stride << 26);
        unsigned i = 0;
        while (i < nseen && seen[i] != key) i++;
        if (i == nseen && nseen < 512u) {
            seen[nseen++] = key;
            char line[144];
            snprintf(line, sizeof line, "HUDDUMP area %d state %u stride %u z %.3f u %.1f %.1f v %.1f %.1f", (int)area, state, stride, (double)z0, (double)umin, (double)umax, (double)vmin, (double)vmax);
            hud_trace_log(line);
        }
    }
    /* Jast 2026-11-16: the Chao stat panel (five bars on the right) drew over the open Costumes menu in Chao World. While the menu is open every Chao World
     * HUD sprite of this pass goes (collapsed like the HUD toggle); the menu's own sprites are at z <= -2.0 (sa2v_skinmenu.c: -5 .. -2) and never reach
     * here. They come back by themselves when the menu closes (nothing is stored). Same depth rule as the in-stage Costumes screen (skinmenu_hides_hud), widened to
     * -1.2 for the Chao World items (the race rows sit at -1.15). Full-screen fades are kept. UNVERIFIED on a Vita: the panel's z is not measured. */
    if (&sa2v_skinmenu_open && sa2v_skinmenu_open &&
        (skinmenu_hides_hud(z0, umax - umin, vmax - vmin) || (z0 > -1.2f && z0 <= -0.5f && !(umax - umin >= 560.0f && vmax - vmin >= 300.0f)))) {
        uint8_t *o = (uint8_t *)scratch;
        if (o != v) memcpy(o, v, bytes);
        for (uint32_t i = 1; i < n; i++) memcpy(o + i * stride, o, 8);
        return o;
    }
    float du = 0.0f, dv = 0.0f;
    if (area == 4) {
        if (umin >= 390.0f && vmin >= 36.0f && vmax <= 105.0f && z0 < -1.145f && z0 > -1.155f) {
            du = 176.5f;
            dv = vmin >= 65.0f ? -52.0f : -26.0f;
        } else if ((sa2v_hud_chao_race & 1) && sa2v_hud_chao_race_map(z0, umin, umax, vmin, vmax)) {
            du = CHAO_RACE_MAP_DU; dv = CHAO_RACE_MAP_DV;
        } else if ((sa2v_hud_chao_race & 2) && sa2v_hud_chao_race_stamina(z0, umin, umax, vmin, vmax)) {
            du = CHAO_RACE_STAM_DU; dv = CHAO_RACE_STAM_DV;
        }
    } else if (area == 1 || area == 2 || area == 3 || area == 6 || area == 7) {
        if (umin >= 420.0f && vmin >= 40.0f && vmax < 84.0f && z0 > -1.12f && z0 < -1.08f) { du = 48.0f; dv = -34.0f; }
    }
    int inv_move = 0;   /* pt1205j 8e / 8f: carried items bottom left; they keep drawing when the HUD is hidden, as before */
    if (area != 4 && du == 0.0f && dv == 0.0f) inv_move = sa2v_hud_chao_inv_shift(z0, umin, umax, vmin, vmax, &du, &dv) != 0;
    if (!inv_move && (du != 0.0f || dv != 0.0f) && &sa2v_hud_hidden && sa2v_hud_hidden) {   /* HUD hidden: the named Chao World items (race rows, action prompt) go too */
        uint8_t *o = (uint8_t *)scratch;
        if (o != v) memcpy(o, v, bytes);
        for (uint32_t i = 1; i < n; i++) memcpy(o + i * stride, o, 8);
        return o;
    }
    if (du == 0.0f && dv == 0.0f) return v;
    if (scratch != v) memcpy(scratch, v, bytes);
    uint8_t *o = (uint8_t *)scratch;
    const float dx = du * z0, dy = dv * z0;
    for (uint32_t i = 0; i < n; i++) {
        float x, y; memcpy(&x, o + i * stride, 4); memcpy(&y, o + i * stride + 4, 4);
        x += dx; y += dy;
        memcpy(o + i * stride, &x, 4); memcpy(o + i * stride + 4, &y, 4);
    }
    return scratch;
}

/* H1 bit 2 (Jast 2026-12-03: name + stamina right-aligned under TIME / C.R.): the race block mover for the draws sa2v_hud_chao cannot see. On the Vita the chao's NAME
 * never showed up as a flat stride 24 / 16 UP quad (r10d-chaorace2d HUDRACE: only the "stamina" label and the bar did), so it is either at another depth, another
 * stride, batched with other glyphs, or an indexed UP draw. This mover takes any 2D-layer draw of the race course (area 4) and moves what lies INSIDE the block's box
 * (u 385..565, v 80..135: name v ~88..100, label 104..116, bar 117..130) by the same offset as the bar (+172.5 u, -30 v):
 *   - a draw that lies wholly in the box moves whole (any flat depth, any stride with the position first);
 *   - a triangle list (prim 4): each triangle whose three vertices are all in the box and at the draw's depth;
 *   - a strip / fan / indexed vertex array whose vertices are all at one depth (a glyph batch): each vertex in the box.
 * Kept out: the TIME / C.R. rows (z -1.145..-1.155, own rule; on the podium they reach v 84..100), 3D draws (vertices at different depths are only moved
 * per triangle when that triangle is flat), anything outside the box. per_vertex = 1 for an indexed vertex array (its triangles are not known here).
 * Returns v, or scratch with the moved copy. */
/* The NAME (Vita run crh1203d, RACESEQ: the five draws right before the "stamina" label, caller 0x7C5472): one stride-20 fan quad per letter, tex 1237, drawn
 * with the 3D vertex shader in VIEW space at z -2.21 (letter x 0.41 .. 0.74 step 0.0825, y 0.74), not with the 2D sprite matrix, which is why no u/v test
 * ever matched it. On screen (ov1203-crh-race5/shot-170) the letters start at px 580, 599, 619, 639, 657: 19.25 px per 0.0825 = 0.004286 view units per px
 * at z -2.21. The block moves +172.5 u / -30 v = +195.9 px / -34.0 px (960 x 544 for u -103.5..742, v 0..480), so the letters move +0.8396 / +0.1457
 * (view y up), kept proportional to depth: per unit of -z, +0.3799 x and +0.0659 y. */
#define CHAO_RACE_NAME_DX (0.3799f)
#define CHAO_RACE_NAME_DY (0.0659f)
static int race_in_box(float u, float w) { return u >= 385.0f && u <= 565.0f && w >= 80.0f && w <= 135.0f; }
const void *sa2v_hud_chao_race_block(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, int per_vertex,
                                     void *scratch, uint32_t scratch_bytes) {
    (void)st;
    if (!(sa2v_hud_chao_race & 2) || !v || d->stride < 12u || d->stride > 64u || (d->stride & 3u) || bytes > scratch_bytes) return v;
    const uint32_t stride = d->stride, n = bytes / stride;
    if (n < 3u) return v;
    const uint8_t *p = (const uint8_t *)v;
    float z0; memcpy(&z0, p + 8, 4);
    if (stride == 20u && d->prim == 6u && n == 4u && !per_vertex && z0 <= -1.6f && z0 >= -2.8f) {   /* the NAME glyph (see CHAO_RACE_NAME_*) */
        int glyph = 1;
        for (uint32_t i = 0; i < n; i++) {
            float x, y, z; memcpy(&x, p + i * stride, 4); memcpy(&y, p + i * stride + 4, 4); memcpy(&z, p + i * stride + 8, 4);
            const float sx = x / -z0, sy = y / -z0;
            if (z != z0 || !(sx >= 0.12f && sx <= 0.45f && sy >= 0.24f && sy <= 0.42f)) glyph = 0;
        }
        if (!glyph) return v;
        uint8_t *o = (uint8_t *)scratch;
        if (o != v) memcpy(o, v, bytes);
        if (&sa2v_hud_hidden && sa2v_hud_hidden) { for (uint32_t i = 1; i < n; i++) memcpy(o + i * stride, o, 8); return o; }
        for (uint32_t i = 0; i < n; i++) {
            float x, y; memcpy(&x, o + i * stride, 4); memcpy(&y, o + i * stride + 4, 4);
            x += CHAO_RACE_NAME_DX * -z0; y += CHAO_RACE_NAME_DY * -z0;
            memcpy(o + i * stride, &x, 4); memcpy(o + i * stride + 4, &y, 4);
        }
        return o;
    }
    int flat = 1, all_in = 1, any_in = 0;
    for (uint32_t i = 0; i < n; i++) {
        float x, y, z; memcpy(&x, p + i * stride, 4); memcpy(&y, p + i * stride + 4, 4); memcpy(&z, p + i * stride + 8, 4);
        if (z != z0) flat = 0;
        if (!(z <= -0.01f && z >= -100.0f)) { all_in = 0; continue; }
        const int in = race_in_box(x / z, y / z);
        all_in &= in; any_in |= in;
    }
    if (!any_in) return v;
    if (z0 <= -1.145f && z0 >= -1.155f) return v;   /* TIME / C.R. rows */
    const int whole = all_in && flat;
    if (!whole && per_vertex && !flat) return v;
    if (!whole && !per_vertex && d->prim != 4u && !flat) return v;
    if (whole && &sa2v_hud_hidden && sa2v_hud_hidden) {   /* HUD hidden: the block goes like the other named race items */
        uint8_t *o = (uint8_t *)scratch;
        if (o != v) memcpy(o, v, bytes);
        for (uint32_t i = 1; i < n; i++) memcpy(o + i * stride, o, 8);
        return o;
    }
    uint8_t *o = (uint8_t *)scratch;
    if (o != v) memcpy(o, v, bytes);
    int moved = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (!whole && !per_vertex && d->prim == 4u) {   /* triangle list: whole flat triangles in the box */
            if (i % 3u || i + 2u >= n) continue;
            int tri_in = 1; float zt; memcpy(&zt, p + i * stride + 8, 4);
            for (uint32_t k = 0; k < 3u; k++) {
                float x, y, z; memcpy(&x, p + (i + k) * stride, 4); memcpy(&y, p + (i + k) * stride + 4, 4); memcpy(&z, p + (i + k) * stride + 8, 4);
                if (z != zt || !(z <= -0.01f && z >= -100.0f) || (z <= -1.145f && z >= -1.155f) || !race_in_box(x / z, y / z)) tri_in = 0;
            }
            if (!tri_in) continue;
            for (uint32_t k = 0; k < 3u; k++) {
                float x, y; memcpy(&x, o + (i + k) * stride, 4); memcpy(&y, o + (i + k) * stride + 4, 4);
                x += CHAO_RACE_STAM_DU * zt; y += CHAO_RACE_STAM_DV * zt;
                memcpy(o + (i + k) * stride, &x, 4); memcpy(o + (i + k) * stride + 4, &y, 4);
            }
            moved = 1;
            continue;
        }
        float x, y, z; memcpy(&x, o + i * stride, 4); memcpy(&y, o + i * stride + 4, 4); memcpy(&z, o + i * stride + 8, 4);
        if (!whole && !race_in_box(x / z, y / z)) continue;
        x += CHAO_RACE_STAM_DU * z; y += CHAO_RACE_STAM_DV * z;
        memcpy(o + i * stride, &x, 4); memcpy(o + i * stride + 4, &y, 4);
        moved = 1;
    }
    return moved ? (const void *)o : v;
}
/* TEST ONLY (hud_dump >= 1, area 4): small FLAT draws (n <= 64, one depth) that land in the top-right part of the screen, before any HUD gate, once per kind,
 * per path (0 = UP, 1 = indexed UP). Run crh1203a showed the name is NOT a 2D-matrix draw in the name's u/v box, and a probe keyed on u/v filled with 3D
 * strips. So the box is tested in clip space with the bound matrix (VS c0..c3): ndc x 0.05..0.95, |ndc y| 0.30..0.95 (the TIME / name / stamina area),
 * whatever the matrix. Logs the ndc and u/v bounds, the matrix translation column and the texture, so one race names the draw (and its matrix). */
void sa2v_hud_chao_race_probe2(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, int path, int m2d, int moved) {
    if (!sa2v_hud_dump || !v || d->stride < 12u || d->stride > 64u || bytes < d->stride) return;
    const uint32_t stride = d->stride, n = bytes / stride;
    if (n < 3u || n > 64u) return;
    const uint8_t *p = (const uint8_t *)v;
    float z0; memcpy(&z0, p + 8, 4);
    float xmin = 1e9f, xmax = -1e9f, ymin = 1e9f, ymax = -1e9f, umin = 1e9f, umax = -1e9f, vmin = 1e9f, vmax = -1e9f;
    for (uint32_t i = 0; i < n; i++) {
        float x, y, z; memcpy(&x, p + i * stride, 4); memcpy(&y, p + i * stride + 4, 4); memcpy(&z, p + i * stride + 8, 4);
        if (z != z0) return;
        const float cx = st->vsf[0][0] * x + st->vsf[0][1] * y + st->vsf[0][2] * z + st->vsf[0][3];
        const float cy = st->vsf[1][0] * x + st->vsf[1][1] * y + st->vsf[1][2] * z + st->vsf[1][3];
        const float cw = st->vsf[3][0] * x + st->vsf[3][1] * y + st->vsf[3][2] * z + st->vsf[3][3];
        if (!(cw > 1e-6f || cw < -1e-6f)) return;
        const float nx = cx / cw, ny = cy / cw;
        xmin = nx < xmin ? nx : xmin; xmax = nx > xmax ? nx : xmax; ymin = ny < ymin ? ny : ymin; ymax = ny > ymax ? ny : ymax;
        if (z <= -0.01f || z >= 0.01f) { const float u = x / z, w = y / z; umin = u < umin ? u : umin; umax = u > umax ? u : umax; vmin = w < vmin ? w : vmin; vmax = w > vmax ? w : vmax; }
    }
    const float ay0 = ymin < 0.0f ? -ymax : ymin, ay1 = ymin < 0.0f ? -ymin : ymax;
    const int ndc_in = xmin >= 0.05f && xmax <= 0.95f && ay0 >= 0.30f && ay1 <= 0.95f;
    const int uv_in = umax >= 380.0f && umin <= 600.0f && vmax >= 70.0f && vmin <= 140.0f && umin >= 300.0f && vmax <= 200.0f;
    if (!ndc_in && !uv_in) return;
    static uint32_t seen[4][40]; static unsigned nseen[4];
    const int pa = path & 3;
    const uint32_t key = ((uint32_t)m2d << 31) ^ (d->prim << 27) ^ (stride << 20) ^ (n << 13) ^ (st->tex[0] * 2654435761u >> 19) ^ ((uint32_t)moved << 12) ^ ((uint32_t)(int)(xmin * 20.0f + 64.0f) & 127u) ^ (((uint32_t)(int)(ay0 * 20.0f + 64.0f) & 127u) << 5);
    unsigned i = 0;
    while (i < nseen[pa] && seen[pa][i] != key) i++;
    if (i < nseen[pa] || nseen[pa] >= 40u) return;
    seen[pa][nseen[pa]++] = key;
    char line[300];
    snprintf(line, sizeof line, "HUDRACE2 path %d m2d %d prim %u stride %u n %u moved %d z %.3f ndc x %.3f %.3f y %.3f %.3f uv %.1f %.1f %.1f %.1f tr %.2f %.2f %.2f w %.3f %.3f %.3f %.3f tex %u",
             path, m2d, d->prim, stride, n, moved, (double)z0, (double)xmin, (double)xmax, (double)ymin, (double)ymax, (double)umin, (double)umax, (double)vmin, (double)vmax,
             (double)st->vsf[0][3], (double)st->vsf[1][3], (double)st->vsf[2][3], (double)st->vsf[3][0], (double)st->vsf[3][1], (double)st->vsf[3][2], (double)st->vsf[3][3], st->tex[0]);
    hud_trace_log(line);
}

/* TEST ONLY (run.cfg hud_dump=1, called by sa2v_d3d9.c m_DrawPrimitiveUP): a 2D-layer sprite the front end's HUD gate refused (c0-c2 not a 2D
 * matrix and not a collected-row candidate), so neither the mover nor the HUD toggle saw it. HYPOTHESIS for Jast's "mech health bar shows when
 * taking damage" (2026-11-14): on the host every gauge piece passes the matrix test, also on real hits (Status Hurt, HP 10 -> 1) and AddHP
 * changes, and is hidden; a Vita-only refusal of the 18-vertex frame (the row candidate takes 4..8 vertices only) would leave it drawn. Each
 * distinct sprite is logged once as HUDGATE with its bounds, so one Vita capture tells whether this happens. */
void sa2v_hud_dump_gate_miss(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes) {
    if (!sa2v_hud_dump || !v || !d->up || d->indexed || (d->stride != 24u && d->stride != 16u) || !(st->vsf[104][3] > 0.2f && st->vsf[104][3] <= 1.0f)) return;
    const uint32_t stride = d->stride, n = bytes / stride;
    if (sa2v_hud_dump >= 2 && n >= 3u && n <= 64u && hud_trace_mode == 5u && hud_trace_level != 90) {   /* HUDPIECE (hud_dump=2): a HUD-depth sprite drawn outside the gate */
        const uint8_t *q = (const uint8_t *)v; float zq; memcpy(&zq, q + 8, 4);
        if (hud_depth(zq)) {
            float a = 1e9f, b = -1e9f, c = 1e9f, e = -1e9f;
            for (uint32_t i = 0; i < n; i++) {
                float x, y; memcpy(&x, q + i * stride, 4); memcpy(&y, q + i * stride + 4, 4);
                const float u = x / zq, w = y / zq;
                a = u < a ? u : a; b = u > b ? u : b; c = w < c ? w : c; e = w > e ? w : e;
            }
            char line[240];
            if (sa2v_hud_piece_step(hud_trace_level, hud_trace_state, hp_last_frame, stride, n, zq, a, b, c, e, 0, 0, line, sizeof line)) hud_trace_log(line);
        }
    }
    if (n < 3u || n > 64u || hud_trace_mode != 5u || hud_trace_state < 7u || hud_trace_state > 19u) return;
    const uint8_t *p = (const uint8_t *)v; float z0; memcpy(&z0, p + 8, 4);
    if (!(z0 <= -0.5f && z0 >= -2.0f)) return;
    float umin = 1e9f, umax = -1e9f, vmin = 1e9f, vmax = -1e9f;
    for (uint32_t i = 0; i < n; i++) {
        float x, y, z; memcpy(&x, p + i * stride, 4); memcpy(&y, p + i * stride + 4, 4); memcpy(&z, p + i * stride + 8, 4);
        if (z != z0) return;
        const float u = x / z0, w = y / z0;
        umin = u < umin ? u : umin; umax = u > umax ? u : umax; vmin = w < vmin ? w : vmin; vmax = w > vmax ? w : vmax;
    }
    static uint32_t seen[128]; static unsigned nseen;
    const uint32_t key = ((uint32_t)(int)(umin / 8.0f + 64.0f) << 22) ^ ((uint32_t)(int)(vmin / 8.0f + 64.0f) << 13) ^ (uint32_t)(int)(-z0 * 1000.0f) ^ (stride << 27) ^ ((n & 63u) << 7);
    unsigned i = 0;
    while (i < nseen && seen[i] != key) i++;
    if (i < nseen || nseen >= 128u) return;
    seen[nseen++] = key;
    char line[220];
    snprintf(line, sizeof line, "HUDGATE miss level %d state %u hidden %d stride %u n %u z %.4f u %.1f %.1f v %.1f %.1f c0w %.3f c1w %.3f c2w %.3f",
             (int)hud_trace_level, hud_trace_state, (&sa2v_hud_hidden && sa2v_hud_hidden) ? 1 : 0, stride, n, (double)z0, (double)umin, (double)umax,
             (double)vmin, (double)vmax, (double)st->vsf[0][3], (double)st->vsf[1][3], (double)st->vsf[2][3]);
    hud_trace_log(line);
}

/* Legacy host/profile callers model normal gameplay. */
const void *sa2v_hud_adjust(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, uint32_t frame,
                            void *scratch, uint32_t scratch_bytes) {
    return sa2v_hud_adjust_state(st, d, v, bytes, frame, 16u, scratch, scratch_bytes);
}
