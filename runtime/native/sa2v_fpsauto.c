/* 2026-11-27 (Jast: "I'd like my Auto 30FPS mode to just be locked 30FPS across the game"): Auto is now a LOCK. Every presented frame, in
 * every scene class, is shown for exactly 2 vblanks (33.3 ms; sa2v_gfx_min_vblanks = 2, no 60/30/20 switching, no unpaced back-off).
 *   GAMEPLAY: the vblank pacer (sa2v_pace.h) is held at n = 2 (nmin = nmax = 2): 2 ticks per frame, 1 more whenever the game is a
 *             whole vblank behind the display (the existing catch-up), so game time stays real time even when a frame is late.
 *   EVENT / MINI_EVENT: the boot frameskip=auto rule (real-time ticks / event passes from the wall clock: 2 per 30 fps frame).
 *   MENU (title, menus, shop, options, Chao menus, results, loading, pause): menu logic advances once per GameModeHandler call, so a
 *             30 fps frame would run half speed. sa2v_fpsauto_calls() says how many logic calls this frame owes (2 normally, 1..3 by
 *             the wall clock, no debt over 250 ms); sa2v_bootstage.c runs the handler that many times: pad edges only on the first,
 *             the back buffer cleared again before each later one (its draws are overdrawn, only the last call is shown).
 * Unlocked (frame_rate 0) is untouched. The text below describes the Auto of 2026-11-04 that this replaces.
 *
 * sa2v_fpsauto.c: Frame Rate "Auto" (option frame_rate = 1; 2026-11-04 rework, Jast: "auto FPS mode doesn't work", "only
 * unlocked and auto"). The first Auto (2026-10-31) ran exactly like Unlocked everywhere a player could see it (menus already run
 * 1 tick per frame, gameplay kept the boot frameskip), so choosing it changed nothing.
 *
 * Auto now = smooth: in GAMEPLAY the vblank-locked pacing of docs/CAR_STUTTER.md (sa2v_pace.h, frame_pace) at 30 fps when it holds (else unpaced, see below): every
 * frame runs n ticks and is shown for exactly n vblanks, n follows the load slowly (60 / 30 / 20 / 15 fps steady instead of
 * an uneven 26-40). Menus run 1 tick per frame at up to 60; events and mini events keep the boot rule (real time, movie sync).
 * Unlocked = frameskip=auto without the hold: highest average fps, uneven motion. Game speed is the same in both.
 * Needs frameskip=auto at boot (run.cfg); with a fixed frameskip the pacing stays off (the frameskip code ignores it).
 *
 * Scene class, read at the start of every presented frame (sa2v_mods_frame, called by the GameModeHandler wrapper
 * before the game's handler runs, so a switch never lands inside a stage or event tick loop). Addresses VERIFIED by
 * disassembly of sonic2app.exe (helper report 2026-10-31; jump table 0x434BD4):
 *   GameMode [0x174B040]  7 -> 8 = EVENT module (0x43444B pushes "EVENT", mode 8 calls its frame every frame);
 *                         0xF/0x10 = "ENDING", 0x15/0x16 = intro movie / "OTHERPRINT": movie-like -> EVENT class;
 *                         4 -> 5 StartLevel / Level, 9 -> 10 a second stage mode (both call the GameState machine
 *                         0x43A780) -> GAMEPLAY; everything else (boot, logos, 0xC story dispatcher, 0xD/0xE title +
 *                         menus "ADVERTISE", 0x11/0x12 "EMBLEMGET", 0x13/0x14 + 0x17/0x18 "MCWARN", ...) -> MENU.
 *   mini-event byte [0x174AFF9] = 1 while a mini event (me%04d.prs) plays inside GameMode 5 -> MINI_EVENT.
 *   GameState int16 [0x1934BE0] 17 = Pause (OpenSA2 enum, HYPOTHESIS: not traced) -> MENU (the pause menu).
 * MENU writes the stage tick count [0x1DEB50C] = 1 so FrameCountIngame (+= [0x1DEB50C], 0x433EE0) advances 1 per frame. */
#include "sa2v_fpsauto.h"
#include "sa2v_options.h"
#include <string.h>
#include "../gxm/sa2v_pace.h"
#if defined(__arm__)
extern uint64_t sa2v_plat_mono_us(void);
static uint64_t fa_now_us(void) { return sa2v_plat_mono_us(); }
#else
#include <time.h>
static uint64_t fa_now_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u; }
#endif

#define FA_GAME_MODE  0x0174B040u
#define FA_GAME_STATE 0x01934BE0u   /* int16 */
#define FA_MINI_EVENT 0x0174AFF9u   /* byte */
#define FA_TICKS      0x01DEB50Cu
#define FA_MOVIE_TASK 0x01AEDE10u   /* event movie task (sa2v_fmvsync.h FMV_MOVIE_TASK) */   /* stage logic ticks this frame (sa2v_frameskip.c FSK_TICKS) */

const sa2v_fps_policy sa2v_fps_auto_policy[SA2V_FPS_CLASSES] = {
    [SA2V_FPS_MENU]       = { 2, 0, 0 },
    [SA2V_FPS_EVENT]      = { 2, SA2V_FPS_BOOT, 0 },
    [SA2V_FPS_MINI_EVENT] = { 2, SA2V_FPS_BOOT, 0 },
    [SA2V_FPS_GAMEPLAY]   = { 2, SA2V_FPS_BOOT, 1 },
};

int sa2v_fps_class(uint32_t gm, int gs, int mini) {
    switch (gm) {
    case 7: case 8: case 0xF: case 0x10: case 0x15: case 0x16: return SA2V_FPS_EVENT;
    case 4: case 5: case 9: case 10:
        if (mini) return SA2V_FPS_MINI_EVENT;
        /* pt28 R2 (Jast 2026-11-28, "pausing gives a black screen; once it froze and the Vita shut off"): the paused stage (GameState 17) was a MENU
         * frame, so under the lock the WHOLE stage handler ran twice per presented frame: the live scene under the pause list is drawn every frame
         * (hud.c: "the paused scene"), so ~700 draws were recorded twice per Present (the UP ring peaks at 2.1 of 3.0 MB in a normal stage frame: the second
         * pass overflows it and drops draws), the Clear replay wiped the picture the game's own pause capture (D3DXLoadSurfaceFromSurface of the back buffer
         * into the 960x544 pause texture) reads, and every stage-side once-per-frame structure saw two frames. Now the pause is GAMEPLAY class like in
         * Unlocked (frameskip=auto real-time ticks, ONE display per frame): the pause list's own logic ticks twice per 30 fps frame through the stage tick
         * loop, with the pad edge only on the first tick (the stage frameskip path), so it runs at normal speed without a second render. */
        (void)gs;
        return SA2V_FPS_GAMEPLAY;
    default: return SA2V_FPS_MENU;
    }
}

extern int sa2v_frameskip_mode __attribute__((weak));
extern int sa2v_frameskip_max __attribute__((weak));
extern int sa2v_gfx_min_vblanks __attribute__((weak));
int sa2v_force_frame_rate = -1;       /* run.cfg force_frame_rate=N (0 Unlocked, 2 Auto 30 lock); -1 = the options value */
int sa2v_fpsauto_class = -1;          /* last class applied (-1 = Auto not active); diagnostics */
uint32_t sa2v_fpsauto_pace_switches;  /* times Auto turned the pacing on (diagnostics) */
static int fa_boot_mode, fa_have_boot, fa_boot_pace, fa_movie;
uint32_t sa2v_fpsauto_backoffs;      /* always 0 since the 2026-11-27 lock (the unpaced back-off is gone); kept for the log line */
int sa2v_movie_lock = 1;               /* run.cfg movie_lock=0 turns the 2-vblank movie cadence off */
uint32_t sa2v_fpsauto_movie_frames0;  /* movies seen (diagnostics) */

static void fa_pace(int on) {
    if (on == sa2v_pace_on) return;
    if (on) {   /* fresh window: no stale late bits / drift from the last stage (n itself is kept: the last good cadence) */
        sa2v_pace *p = &sa2v_pace_st;
        if (p->vb_us < 1000.0) pace_init(p, 1000000.0 / 59.94, 2);
        p->nmax = 2; p->nmin = 2;   /* the lock: never 60 (ease) and never 20 (late frames): the cadence is 2:2:2, a late frame is caught up by ticks */
        p->n = 2;
        p->late_bits = 0; p->win = p->fit = p->easy = 0; p->jsum = 0;
        sa2v_fpsauto_pace_switches++;
    }
    sa2v_pace_on = on;
}

/* Menu catch-up: how many GameModeHandler calls this presented frame owes. owed = wall time since the previous menu frame in 60 Hz
 * ticks (accumulated, so a 33.37 ms frame owes 2.002: one extra tick every ~500 frames, no flicker); 2 calls normally, 3 when a whole
 * tick behind, 1 when a whole tick ahead; never above FA_MENU_MAX; a gap over 250 ms (loading) owes nothing extra. */
#define FA_MENU_MAX 3
static uint64_t fa_menu_last; static double fa_menu_acc; static int fa_calls = 1;
uint32_t sa2v_fpsauto_menu_calls_hist[FA_MENU_MAX + 1];   /* frames that ran 1..3 handler calls (diagnostics; the app log reads it) */
extern uint32_t sa2v_menucatch_call_us __attribute__((weak));   /* sa2v_bootstage.c: last frame's cost of one handler call */
uint32_t sa2v_fpsauto_heavy_frames;   /* menu frames run with 1 call because one call costs more than a vblank */
static int fa_heavy;
int sa2v_fpsauto_menu_ticks(uint64_t now_us) {
    const uint64_t dt = fa_menu_last && now_us > fa_menu_last ? now_us - fa_menu_last : 33333u;
    fa_menu_last = now_us;
    /* heavy menu (2026-12-03): one call already costs more than a vblank (2P BATTLE select ~35 ms), so 2-3 calls per frame (each a full
     * draw) only slow the frame down further (9.6 fps measured). Run one call per frame then, as Unlocked does; hysteresis 15 / 11 ms. */
    if (&sa2v_menucatch_call_us) {
        const uint32_t c = sa2v_menucatch_call_us;
        if (c > 15000u) fa_heavy = 1; else if (c < 11000u) fa_heavy = 0;
        if (fa_heavy) { fa_menu_acc = 0.0; sa2v_fpsauto_heavy_frames++; sa2v_fpsauto_menu_calls_hist[1]++; return 1; }
    }
    if (dt > 250000u) fa_menu_acc = 2.0; else fa_menu_acc += (double)dt * (60.0 / 1e6);
    int k = 2;
    if (fa_menu_acc >= 3.0) k = 3; else if (fa_menu_acc <= 1.0) k = 1;
    fa_menu_acc -= k;
    if (fa_menu_acc > 2.0) fa_menu_acc = 2.0;   /* never build up a debt (a slow menu runs slow rather than spiralling) */
    if (fa_menu_acc < -1.0) fa_menu_acc = -1.0;
    sa2v_fpsauto_menu_calls_hist[k]++;
    return k;
}
int sa2v_fpsauto_in_menu(void) { return sa2v_fpsauto_class == SA2V_FPS_MENU; }
int sa2v_fpsauto_calls(void) { return sa2v_fpsauto_class == SA2V_FPS_MENU ? fa_calls : 1; }   /* handler calls for the frame being started */

void sa2v_fpsauto_frame(void *state, void *memory) {
    (void)state;
    uint8_t *g = (uint8_t *)memory;
    if (!&sa2v_frameskip_mode) return;
    if (!fa_have_boot) { fa_have_boot = 1; fa_boot_mode = sa2v_frameskip_mode; fa_boot_pace = sa2v_pace_on; }   /* run.cfg values, set before the game starts */
    uint32_t gm; int16_t gs; memcpy(&gm, g + FA_GAME_MODE, 4); memcpy(&gs, g + FA_GAME_STATE, 2);
    uint32_t mtask; memcpy(&mtask, g + FA_MOVIE_TASK, 4);
    /* Movies (both settings): the SFD movies are 30 frames/s, drawn at ~35 fps uneven on the Vita (hand-test logs 2026-11-01:
     * +120 video frames, +~140 drawn frames per 4 s), so each movie frame stayed on screen 1, 2 or 3 vblanks (stutter). While a
     * movie plays every frame is held 2 vblanks: each movie frame is shown exactly 2 vblanks (30 fps cadence, like the PC at 60). */
    const int movie = sa2v_movie_lock && ((gm == 8 && mtask) || gm == 0x15u);
    if (movie != fa_movie) { fa_movie = movie; if (movie) sa2v_fpsauto_movie_frames0++; }
    const int vb_movie = movie ? 2 : 1;
    if (sa2v_force_frame_rate >= 0) sa2v_opt.frame_rate = sa2v_force_frame_rate;   /* run.cfg force_frame_rate= (test key: the hardware runs need Auto without the options screen) */
    if (sa2v_opt.frame_rate == 0) {   /* Unlocked; 1 (old 30 FPS) and 2 are Auto */
        if (sa2v_fpsauto_class >= 0) {   /* Auto switched off: back to the boot mode and pacing */
            sa2v_frameskip_mode = fa_boot_mode;
            fa_pace(fa_boot_pace);
            sa2v_fpsauto_class = -1;
        }
        if (&sa2v_gfx_min_vblanks) sa2v_gfx_min_vblanks = vb_movie;
        return;
    }
    const int c = sa2v_fps_class(gm, gs, g[FA_MINI_EVENT] != 0);
    const sa2v_fps_policy *p = &sa2v_fps_auto_policy[c];
    /* the lock needs real-time tick sources: the stage / event loops take their tick count from frameskip=auto (boot value -1) */
    sa2v_frameskip_mode = p->frameskip == SA2V_FPS_BOOT ? fa_boot_mode : p->frameskip;
    if (&sa2v_gfx_min_vblanks) sa2v_gfx_min_vblanks = p->min_vblanks > vb_movie ? p->min_vblanks : vb_movie;
    fa_pace(p->pace && fa_boot_mode < 0);   /* pacing needs frameskip=auto */
    fa_calls = c == SA2V_FPS_MENU ? sa2v_fpsauto_menu_ticks(fa_now_us()) : (fa_menu_last = 0, 1);
    if (c == SA2V_FPS_MENU && sa2v_frameskip_mode == 0) { const uint32_t one = 1; memcpy(g + FA_TICKS, &one, 4); }
    sa2v_fpsauto_class = c;
}
