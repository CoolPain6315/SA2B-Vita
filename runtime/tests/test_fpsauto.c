/* test_fpsauto.c: Frame Rate "Auto" (native/sa2v_fpsauto.c): scene class per GameMode / GameState / mini-event byte,
 * the per-class policy, and the per-frame switch of sa2v_frameskip_mode / sa2v_gfx_min_vblanks in a fake guest memory.
 * make -C runtime test-fpsauto */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_fpsauto.h"
#include "sa2v_options.h"
#include "../gxm/sa2v_pace.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int sa2v_frameskip_mode, sa2v_frameskip_max = 4, sa2v_gfx_min_vblanks = 1;
extern int sa2v_fpsauto_class;
static uint8_t *g;
static void set(uint32_t gm, int16_t gs, int mini) { memcpy(g + 0x0174B040u, &gm, 4); memcpy(g + 0x01934BE0u, &gs, 2); g[0x0174AFF9u] = (uint8_t)mini; }
static uint32_t ticks(void) { uint32_t v; memcpy(&v, g + 0x01DEB50Cu, 4); return v; }

uint32_t sa2v_menucatch_call_us;   /* bootstage sets it; the heavy-menu rule reads it */

int main(void) {
    /* classes */
    for (uint32_t gm = 0; gm <= 0x1A; gm++) {
        const int c = sa2v_fps_class(gm, 16, 0);
        if (gm == 7 || gm == 8 || gm == 0xF || gm == 0x10 || gm == 0x15 || gm == 0x16) CHECK(c == SA2V_FPS_EVENT);
        else if (gm == 4 || gm == 5 || gm == 9 || gm == 10) CHECK(c == SA2V_FPS_GAMEPLAY);
        else CHECK(c == SA2V_FPS_MENU);          /* 0..3, 6, 0xC, 0xD, 0xE title/menus, 0x11-0x14, 0x17.. */
    }
    CHECK(sa2v_fps_class(5, 16, 1) == SA2V_FPS_MINI_EVENT);   /* mini event: GameState 16 with the byte set */
    CHECK(sa2v_fps_class(10, 16, 1) == SA2V_FPS_MINI_EVENT);
    CHECK(sa2v_fps_class(5, 17, 0) == SA2V_FPS_GAMEPLAY);     /* pause (pt28 R2): one render pass per frame, ticks through the stage loop */
    CHECK(sa2v_fps_class(10, 17, 0) == SA2V_FPS_GAMEPLAY);
    CHECK(sa2v_fps_class(5, 7, 0) == SA2V_FPS_GAMEPLAY);      /* load finished */
    CHECK(sa2v_fps_class(0xE, 0, 1) == SA2V_FPS_MENU);        /* stale byte outside a stage does not matter */
    CHECK(sa2v_fps_class(8, 0, 1) == SA2V_FPS_EVENT);
    /* policy (Auto = locked 30, 2026-11-27): every class shown for 2 vblanks; menus 1 tick per handler call; the rest keep the boot frameskip; pacing only in gameplay */
    for (int c = 0; c < SA2V_FPS_CLASSES; c++) CHECK(sa2v_fps_auto_policy[c].min_vblanks == 2);
    CHECK(sa2v_fps_auto_policy[SA2V_FPS_MENU].frameskip == 0 && !sa2v_fps_auto_policy[SA2V_FPS_MENU].pace);
    CHECK(sa2v_fps_auto_policy[SA2V_FPS_EVENT].frameskip == SA2V_FPS_BOOT && !sa2v_fps_auto_policy[SA2V_FPS_EVENT].pace);
    CHECK(sa2v_fps_auto_policy[SA2V_FPS_MINI_EVENT].frameskip == SA2V_FPS_BOOT && !sa2v_fps_auto_policy[SA2V_FPS_MINI_EVENT].pace);
    CHECK(sa2v_fps_auto_policy[SA2V_FPS_GAMEPLAY].frameskip == SA2V_FPS_BOOT && sa2v_fps_auto_policy[SA2V_FPS_GAMEPLAY].pace);
    /* per-frame switch: boot frameskip=auto (-1), no frame_pace, option Auto */
    g = calloc(1, 0x01E00000u);
    sa2v_options_defaults(&sa2v_opt, SA2V_MODE_MODERN);
    CHECK(sa2v_opt.frame_rate == 0);                          /* SA2B-Vita defaults to Unlocked */
    sa2v_opt.frame_rate = 2;
    sa2v_frameskip_mode = -1; sa2v_frameskip_max = 5; sa2v_pace_on = 0;
    pace_init(&sa2v_pace_st, 1000000.0 / 59.94, 2);
    uint32_t four = 4; memcpy(g + 0x01DEB50Cu, &four, 4);
    set(0xE, 0, 0); sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_frameskip_mode == 0 && sa2v_gfx_min_vblanks == 2 && ticks() == 1 && !sa2v_pace_on);
    CHECK(sa2v_fpsauto_calls() >= 1 && sa2v_fpsauto_calls() <= 3);
    set(5, 16, 0); memcpy(g + 0x01DEB50Cu, &four, 4); sa2v_pace_st.jsum = -7; sa2v_pace_st.late_bits = 0xFF;
    sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_frameskip_mode == -1 && ticks() == 4 && sa2v_pace_on);
    CHECK(sa2v_pace_st.jsum == 0 && sa2v_pace_st.late_bits == 0 && sa2v_pace_st.n == 2);   /* fresh window */
    CHECK(sa2v_pace_st.nmin == 2 && sa2v_pace_st.nmax == 2 && sa2v_gfx_min_vblanks == 2 && sa2v_fpsauto_calls() == 1);   /* the lock: never 60, never 20; no menu catch-up in a stage */
    /* the lock never switches: 3000 late frames (every flip 3 vblanks) and 3000 easy frames leave n = 2, pacing stays on (no back-off) */
    for (int i = 0; i < 3000; i++) { pace_flipped(&sa2v_pace_st, 2, 2, 3, 80000.0); sa2v_fpsauto_frame(NULL, g); }
    CHECK(sa2v_pace_on && sa2v_pace_st.n == 2);
    for (int i = 0; i < 3000; i++) { pace_flipped(&sa2v_pace_st, 2, 2, 2, 5000.0); sa2v_fpsauto_frame(NULL, g); }
    CHECK(sa2v_pace_on && sa2v_pace_st.n == 2);
    CHECK(pace_frame_ticks(&sa2v_pace_st) >= 2);
    set(5, 16, 1); sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_frameskip_mode == -1 && !sa2v_pace_on && sa2v_gfx_min_vblanks == 2);   /* mini event: real time, locked 30 */
    set(5, 17, 0); sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_frameskip_mode == -1 && sa2v_pace_on && sa2v_pace_st.n == 2 && sa2v_gfx_min_vblanks == 2 && sa2v_fpsauto_calls() == 1);   /* pause: gameplay class, one handler call */
    set(8, 3, 0); sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_frameskip_mode == -1 && sa2v_gfx_min_vblanks == 2 && !sa2v_pace_on);
    set(5, 16, 0); sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_pace_on);
    /* leaving Auto (Unlocked): boot mode and boot pacing (off) back */
    sa2v_opt.frame_rate = 0; sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_frameskip_mode == -1 && sa2v_gfx_min_vblanks == 1 && !sa2v_pace_on);
    sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_frameskip_mode == -1 && !sa2v_pace_on);   /* untouched while off */
    /* movies: 2 vblanks per frame while an event movie task lives or the intro movie mode runs, in both settings */
    { uint32_t t = 0x1234; memcpy(g + 0x01AEDE10u, &t, 4); }
    set(8, 3, 0); sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_gfx_min_vblanks == 2);          /* Unlocked */
    sa2v_opt.frame_rate = 2; sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_gfx_min_vblanks == 2 && !sa2v_pace_on);   /* Auto */
    { uint32_t t = 0; memcpy(g + 0x01AEDE10u, &t, 4); }
    sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_gfx_min_vblanks == 2);                         /* event without a movie: also locked */
    set(0x15, 0, 0); sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_gfx_min_vblanks == 2);
    sa2v_opt.frame_rate = 0; set(0xE, 0, 0); sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_gfx_min_vblanks == 1);
    sa2v_opt.frame_rate = 2;   /* (a fixed boot frameskip keeps pacing off: fa_pace(... && boot mode < 0); the boot value is captured once) */
    /* options.cfg v2 stores only values that differ from defaults as "<version>.frame_rate" */
    { sa2v_options_t o; sa2v_options_defaults(&o, SA2V_MODE_MODERN);
      CHECK(o.frame_rate == 0);
      sa2v_options_parse_text(&o, "version=2\nmode=modern\nframe_rate=0\nmodern.frame_rate=0\n", NULL); CHECK(o.frame_rate == 0);
      sa2v_options_parse_text(&o, "version=2\nmode=modern\nmodern.frame_rate=2\n", NULL); CHECK(o.frame_rate == 2); }
    /* old saved values: 2 (Auto) remains a valid saved choice; the new default is Unlocked */
    /* hand-test lineage values: 2 = Auto, 1 (old 30 FPS) = Auto too, 0 = Unlocked; out of range rejected (default stays) */
    { sa2v_options_t o; sa2v_options_defaults(&o, SA2V_MODE_MODERN);
      CHECK(sa2v_options_set(&o, "frame_rate", "0") > 0 && o.frame_rate == 0);
      CHECK(sa2v_options_set(&o, "frame_rate", "2") > 0 && o.frame_rate == 2);
      CHECK(sa2v_options_set(&o, "frame_rate", "1") > 0 && o.frame_rate == 1);
      sa2v_opt = o; sa2v_fpsauto_frame(NULL, g); CHECK(sa2v_fpsauto_class >= 0);   /* 1 behaves as Auto */
      CHECK(sa2v_options_set(&o, "frame_rate", "3") <= 0 && o.frame_rate == 1); }
    /* other versions keep their default (Unlocked) */
    sa2v_options_t o; sa2v_options_defaults(&o, SA2V_MODE_VANILLA); CHECK(o.frame_rate == 0);
    sa2v_options_defaults(&o, SA2V_MODE_SA2); CHECK(o.frame_rate == 0);
    /* menu catch-up clock (sa2v_fpsauto_menu_ticks): steady 33.37 ms frames owe 2 calls, with one 3 about every 500 frames; real time is kept */
    { uint64_t t = 1000000u; long ticks = 0; int ones = 0, threes = 0, n = 6000;
      for (int i = 0; i < n; i++) { t += 33367u; const int k = sa2v_fpsauto_menu_ticks(t); ticks += k; ones += k == 1; threes += k == 3; CHECK(k >= 1 && k <= 3); }
      const double want = (double)n * 33367.0 * 60.0 / 1e6;   /* 60 Hz ticks of wall time */
      CHECK(ticks > want - 2.5 && ticks < want + 2.5); CHECK(ones == 0 && threes >= 10 && threes <= 14);
      /* a 70 ms hiccup is caught up (3), a 2 s load is not (back to 2) */
      t += 70000u; CHECK(sa2v_fpsauto_menu_ticks(t) == 3); t += 2000000u; CHECK(sa2v_fpsauto_menu_ticks(t) == 2);
      /* slow menu (55 ms frames): capped at 3 calls, no runaway debt */
      for (int i = 0; i < 200; i++) { t += 55000u; CHECK(sa2v_fpsauto_menu_ticks(t) <= 3); }
      /* fast (16 ms) frames owe 1 */
      for (int i = 0; i < 50; i++) { t += 16683u; sa2v_fpsauto_menu_ticks(t); } CHECK(sa2v_fpsauto_menu_ticks(t + 16683u) == 1); }
    /* heavy menu: a call over 15 ms runs once per frame (no 3-draw spiral); back to the clock below 11 ms */
    { uint64_t t = 50000000u; sa2v_menucatch_call_us = 20000u;
      for (int i = 0; i < 20; i++) { t += 33367u; CHECK(sa2v_fpsauto_menu_ticks(t) == 1); }
      sa2v_menucatch_call_us = 13000u; t += 33367u; CHECK(sa2v_fpsauto_menu_ticks(t) == 1);   /* hysteresis */
      sa2v_menucatch_call_us = 5000u; int two = 0;
      for (int i = 0; i < 20; i++) { t += 33367u; two += sa2v_fpsauto_menu_ticks(t) == 2; } CHECK(two >= 18); }
    free(g);
    printf(fails ? "test_fpsauto: %d FAILED\n" : "test_fpsauto: all passed\n", fails);
    return fails != 0;
}
