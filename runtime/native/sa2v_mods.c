/* sa2v_mods.c: runtime feature hub for SA2B-Vita (options, UI packs, retained optional toggles). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"
#include "sa2v_options.h"
#include "sa2v_cheats.h"
#include "sa2v_menu.h"
#include "sa2v_uiredirect.h"
#include "sa2v_pausemenu.h"
#include "sa2v_mainmenu.h"
#include <time.h>
#define SA2V_BOOTPAUSE_IMPL
#include "sa2v_bootpause.h"
#if defined(__arm__)
#  include <psp2/kernel/processmgr.h>
#endif

extern void (*sa2v_input_filter)(unsigned index, void *p);
void sa2v_bootstage_pad(unsigned index, void *pad);

#define MODS_GAME_MODE 0x0174B040u

int sa2v_mods_inited;
static void (*mods_log)(const char *line);

static void mlog(const char *line) {
    if (mods_log) mods_log(line);
#if !defined(__arm__)
    fprintf(stderr, "%s\n", line);
#endif
}

static void mods_pad_filter(unsigned index, void *pv) {
    sa2v_bootstage_pad(index, pv);
}

void sa2v_mods_init(const char *data_root, void (*log)(const char *line)) {
    if (sa2v_mods_inited) return;
    sa2v_mods_inited = 1;
    mods_log = log;
    char path[300], msg[512];
    const char *opt = NULL;
    if (data_root) { snprintf(path, sizeof path, "%s/options.cfg", data_root); opt = path; }
#if !defined(__arm__)
    if (getenv("SA2V_OPTIONS")) opt = getenv("SA2V_OPTIONS");
#endif
    const int n = sa2v_options_load(opt, mlog);
#if !defined(__arm__)
    if (getenv("SA2V_OPT")) {
        char buf[1024]; snprintf(buf, sizeof buf, "%s", getenv("SA2V_OPT"));
        for (char *c = buf; *c; c++) if (*c == ';') *c = '\n';
        sa2v_options_parse_text(&sa2v_opt, buf, mlog);
    }
#endif
    { extern void (*sa2v_cutsweep_log)(const char *) __attribute__((weak)); if (&sa2v_cutsweep_log) sa2v_cutsweep_log = mlog; }
    {
        extern void (*sa2v_lightdash_log)(const char *line) __attribute__((weak));
        if (&sa2v_lightdash_log) sa2v_lightdash_log = mlog;
        extern int sa2v_modern_grind __attribute__((weak)), sa2v_no_low_bounce __attribute__((weak));
        if (&sa2v_modern_grind) sa2v_modern_grind = sa2v_opt.modern_grind;
        if (&sa2v_no_low_bounce) sa2v_no_low_bounce = sa2v_opt.no_low_bounce;
        extern int sa2v_homing_teleport __attribute__((weak));
        extern void (*sa2v_homingtp_log)(const char *line) __attribute__((weak));
        if (&sa2v_homing_teleport) sa2v_homing_teleport = sa2v_opt.homing_teleport;
        if (&sa2v_homingtp_log) sa2v_homingtp_log = mlog;
        extern int sa2v_homing_reticle __attribute__((weak));
        extern void (*sa2v_homingret_log)(const char *line) __attribute__((weak));
        if (&sa2v_homing_reticle) sa2v_homing_reticle = sa2v_opt.homing_reticle;
        if (&sa2v_homingret_log) sa2v_homingret_log = mlog;
        extern void (*sa2v_somersault_log)(const char *line) __attribute__((weak));
        if (&sa2v_somersault_log) sa2v_somersault_log = mlog;
        extern void (*sa2v_alight_log)(const char *line) __attribute__((weak));
        if (&sa2v_alight_log) sa2v_alight_log = mlog;
        extern void (*sa2v_chaoprize_log)(const char *line) __attribute__((weak));
        if (&sa2v_chaoprize_log) sa2v_chaoprize_log = mlog;
        extern void (*sa2v_hedgepanel_log)(const char *line) __attribute__((weak));
        if (&sa2v_hedgepanel_log) sa2v_hedgepanel_log = mlog;
        extern int sa2v_trophies __attribute__((weak));
        if (&sa2v_trophies) sa2v_trophies = sa2v_opt.trophies;
        extern int sa2v_grind_input_fix __attribute__((weak));
        if (&sa2v_grind_input_fix) sa2v_grind_input_fix = sa2v_opt.grind_input_fix;
        extern void sa2v_volume_set(int music, int sfx, int voice, int sfx_cut) __attribute__((weak));
        extern void (*sa2v_vol_log)(const char *line) __attribute__((weak));
        if (sa2v_volume_set) sa2v_volume_set(sa2v_opt.music_vol, sa2v_opt.sfx_vol, sa2v_opt.voice_vol, sa2v_opt.sfx_vol_cut);
        if (&sa2v_vol_log) sa2v_vol_log = mlog;
        extern int sa2v_gfx_min_vblanks __attribute__((weak));
        if (&sa2v_gfx_min_vblanks) sa2v_gfx_min_vblanks = 1;
    }

    {
        char cust[352];
        const int nc = sa2v_options_format_customs(&sa2v_opt, cust, sizeof cust);
        snprintf(msg, sizeof msg, "OPTIONS %s: %s; ps_buttons=%d hud_corners=%d hide_loading=%d cw_menu_btn=%d; %d custom: %s",
                 opt ? opt : "(none)", n < 0 ? "defaults" : "read",
                 sa2v_opt.ps_buttons, sa2v_opt.hud_corners, sa2v_opt.hide_loading, sa2v_opt.cw_menu_btn,
                 nc, nc ? cust : "none");
        mlog(msg);
    }

    /* Install lightweight VFS UI pack redirector (PlayStation prompts, Vita Controls, How To Play DXT1, Extra/Chao World menu art). */
    sa2v_uiredirect_init(mlog);
    if (sa2v_opt.ps_buttons) {
        char ui[300] = {0};
        if (data_root) snprintf(ui, sizeof ui, "%s/mods/ui/ps_buttons", data_root);
        if (ui[0]) sa2v_uiredirect_pack(ui);
    }
    {
        char vc[300] = {0};
        if (data_root) snprintf(vc, sizeof vc, "%s/mods/ui/vita_controls", data_root);
        if (vc[0]) sa2v_uiredirect_pack(vc);
    }
    {
        char help[300] = {0};
        if (data_root) snprintf(help, sizeof help, "%s/mods/ui/howtoplay", data_root);
        if (help[0]) sa2v_uiredirect_pack(help);
    }
    {
        char mainmenu[300] = {0};
        if (data_root) snprintf(mainmenu, sizeof mainmenu, "%s/mods/ui/mainmenu_extra", data_root);
        if (mainmenu[0]) sa2v_uiredirect_pack(mainmenu);
    }

    {
        extern void sa2v_nmtoggles_init(void (*log)(const char *line)) __attribute__((weak));
        if (sa2v_nmtoggles_init) sa2v_nmtoggles_init(mlog);
    }
    {
        extern void sa2v_msgremap_init(void (*log)(const char *line)) __attribute__((weak));
        if (sa2v_msgremap_init) sa2v_msgremap_init(mlog);
    }
    {
        extern void sa2v_lighttrail_init(void (*log)(const char *line)) __attribute__((weak));
        if (sa2v_lighttrail_init) sa2v_lighttrail_init(mlog);
    }
    {
        extern int sa2v_trophies __attribute__((weak));
        extern void sa2v_trophies_init(void (*log)(const char *line)) __attribute__((weak));
        if (&sa2v_trophies && sa2v_trophies_init) sa2v_trophies_init(mlog);
    }

    sa2v_input_filter = mods_pad_filter;
}

__attribute__((weak)) void sa2v_fpsauto_frame(void *state, void *memory) { (void)state; (void)memory; }
__attribute__((weak)) void sa2v_chaoprize_frame(void *state, void *memory) { (void)state; (void)memory; }
__attribute__((weak)) void sa2v_volume_frame(void *state, void *memory) { (void)state; (void)memory; }
__attribute__((weak)) void sa2v_trophies_frame(const uint8_t *g) { (void)g; }

int sa2v_bootpause_on;
static unsigned bootpause_calls;
uint64_t sa2v_bootpause_now_us(void) {
#if defined(__arm__)
    extern uint64_t sa2v_plat_mono_us(void);
    return sa2v_plat_mono_us();
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
#endif
}
void sa2v_bootpause_note(const char *step, uint64_t t0_us) {
    const uint64_t dt = sa2v_bootpause_now_us() - t0_us;
    if (dt <= (uint64_t)SA2V_BOOTPAUSE_MS * 1000u) return;
    char b[120]; snprintf(b, sizeof b, "BOOTPAUSE step=%s ms=%u call=%u", step, (unsigned)(dt / 1000u), bootpause_calls);
    mlog(b);
}

static void mods_frame_body(void *state, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    if (!sa2v_mods_inited) sa2v_mods_init(NULL, NULL);
    {
        extern void sa2v_stageshot_frame(const void *, void (*)(const char *)) __attribute__((weak));
        if (sa2v_stageshot_frame) SA2V_BP_STEP("stageshot", sa2v_stageshot_frame(memory, mlog));
    }
    SA2V_BP_STEP("chaoprize", sa2v_chaoprize_frame(state, memory));
    {
        extern void sa2v_carryrow_frame(void *, int) __attribute__((weak));
        extern void sa2v_carryrow_set_log(void (*)(const char *)) __attribute__((weak));
        static int log_set;
        if (sa2v_carryrow_frame) {
            if (!log_set && sa2v_carryrow_set_log) { log_set = 1; sa2v_carryrow_set_log(mlog); }
            SA2V_BP_STEP("carryrow", sa2v_carryrow_frame(memory, GM32(g, MODS_GAME_MODE) == 5u));
        }
    }
    SA2V_BP_STEP("cheats", sa2v_cheats_frame(memory));
    SA2V_BP_STEP("volume", sa2v_volume_frame(state, memory));
    SA2V_BP_STEP("trophies", sa2v_trophies_frame(g));
    SA2V_BP_STEP("fpsauto", sa2v_fpsauto_frame(state, memory));
    SA2V_BP_STEP("mainmenu_leave", sa2v_mainmenu_leave_check(state, memory));
}

void sa2v_mods_frame(void *state, void *memory) {
    if (bootpause_calls >= 3u) { mods_frame_body(state, memory); return; }
    bootpause_calls++;
    sa2v_bootpause_on = 1;
    SA2V_BP_STEP("mods_frame_total", mods_frame_body(state, memory));
    sa2v_bootpause_on = 0;
}
