/* sa2v_pausemenu.c: clean PS Vita pause menu + post-display HUD/overlay hook.
 *  - Omits Steam-only Leaderboards and Achievements from the in-stage pause list
 *    (shows Continue, [Restart], Help & Options, Quit using the game's stock renderer).
 *  - Triangle while paused toggles the gameplay HUD (sa2v_hud_hidden).
 *  - sub_44e9c0 (post-display hook): draws Chao Prizes HUD/popups, Chaos Snap
 *    afterimage, Homing Reticle, and results-exit fade cover. */
#include <stdint.h>
#include <string.h>
#include "sa2v_guestcall.h"
#include "sa2v_menu.h"
#include "sa2v_pausemenu.h"

#define PM_SUBTITLE    0x01A55988u
#define PM_RAW_PAD0    0x01DEFC00u
#define PM_STOCK_SLOTS 0x01A558C4u

int sa2v_hud_hidden;
static int pm_sel;
static int pm_display_already_drawn;

/* ---- Post-display pass hook (0x0044E9C0 -> skm_44e9c0) ---- */
void *skm_44e9c0(void *state, uint32_t pc, void *memory);
__attribute__((weak)) void sa2v_chaoprize_display(void *state, void *memory) { (void)state; (void)memory; }
__attribute__((weak)) void sa2v_homingtp_ghost_late(void *state, void *memory) { (void)state; (void)memory; }
__attribute__((weak)) void sa2v_homingret_display(void *state, void *memory) { (void)state; (void)memory; }
__attribute__((weak)) void sa2v_fade_cover_draw(void *state, void *memory) { (void)state; (void)memory; }

void *sub_44e9c0(void *state, uint32_t pc, void *memory) {
    void *r = skm_44e9c0(state, pc, memory);
    uint8_t *g = (uint8_t *)memory, color[16];
    memcpy(color, g + 0x025EFFD0u, sizeof color);
    sa2v_chaoprize_display(state, memory);
    sa2v_homingtp_ghost_late(state, memory);
    sa2v_homingret_display(state, memory);
    sa2v_fade_cover_draw(state, memory);
    memcpy(g + 0x025EFFD0u, color, sizeof color);
    return r;
}

/* ---- Paused-scene display guard (0x0043D240 -> skm_43d240) ---- */
void *skm_43d240(void *state, uint32_t pc, void *memory);
void *sub_43d240(void *state, uint32_t pc, void *memory) {
    if (pm_display_already_drawn) return gc_return(state, memory, 0);
    uint8_t *g = (uint8_t *)memory;
    const uint32_t subtitle_task = GM32(g, 0x017472BCu) == 1 ? GM32(g, PM_SUBTITLE) : 0;
    uint32_t subtitle_disp = 0;
    if (subtitle_task) {
        subtitle_disp = GM32(g, subtitle_task + 0x28u);
        if (subtitle_disp) gc_wr32(g + subtitle_task + 0x28u, 0);
    }
    void *result = skm_43d240(state, pc, memory);
    if (subtitle_disp && GM32(g, PM_SUBTITLE) == subtitle_task && GM32(g, subtitle_task + 0x28u) == 0)
        gc_wr32(g + subtitle_task + 0x28u, subtitle_disp);
    return result;
}

/* ---- Compact stock pause renderer (0x00440AD0 -> skm_440ad0) ---- */
void *skm_440ad0(void *state, uint32_t pc, void *memory);
static void *pm_draw_stock(void *state, uint32_t pc, void *memory, const int *slots, int n) {
    uint8_t *g = (uint8_t *)memory;
    uint32_t saved[6];
    memcpy(saved, g + PM_STOCK_SLOTS, sizeof saved);
    const uint8_t old_count = GM8(g, 0x01933EB2u), old_sel = GM8(g, 0x01933EB1u);
    for (int i = 0; i < n; i++)
        gc_wr32(g + PM_STOCK_SLOTS + 4u * (uint32_t)i, saved[slots[i]]);
    GM8(g, 0x01933EB2u) = (uint8_t)n;
    GM8(g, 0x01933EB1u) = (uint8_t)pm_sel;
    /* skm_440ad0 is a lifted x86 function ending in retl (ESP += 4): return its
     * result directly and never follow it with gc_return (which would pop ESP twice). */
    void *result = skm_440ad0(state, pc, memory);
    memcpy(g + PM_STOCK_SLOTS, saved, sizeof saved);
    GM8(g, 0x01933EB2u) = old_count;
    GM8(g, 0x01933EB1u) = old_sel;
    return result;
}

void *sub_440ad0(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    if (GM32(g, 0x017472BCu) == 1 && GM32(g, 0x01A558B8u) != 1 && GM32(g, 0x01A558BCu) != 1 &&
        (GM8(g, 0x01933EB2u) == 5 || GM8(g, 0x01933EB2u) == 6)) {
        int slots[4], n = 0;
        slots[n++] = 0;                                       /* Continue */
        if (GM8(g, 0x01933EB2u) == 6) slots[n++] = 1;         /* Restart */
        slots[n++] = 4;                                       /* Help & Options */
        slots[n++] = 5;                                       /* Quit */
        if (pm_sel >= n) pm_sel = 0;
        return pm_draw_stock(state, pc, memory, slots, n);
    }
    return skm_440ad0(state, pc, memory);
}

/* ---- PauseMenu_Main (0x0043D310 -> skm_43d310) ---- */
void *skm_43d310(void *state, uint32_t pc, void *memory);

static void pm_sound_paused(void *state, uint8_t *g, int id) {
    const uint8_t paused = GM8(g, 0x0174AFD6u);
    GM8(g, 0x0174AFD6u) = 0;
    sa2v_menu_sound(state, id);
    GM8(g, 0x0174AFD6u) = paused;
}

static void pm_consume(uint8_t *g) {
    gc_wr32(g + PM_RAW_PAD0 + 0x10u, 0);
    { extern uint32_t sa2v_pad_frame_down0 __attribute__((weak)); if (&sa2v_pad_frame_down0) sa2v_pad_frame_down0 = 0; }
    gc_wr32(g + 0x01DEFAB0u, 0);
    const uint32_t pad = GM32(g, 0x01DEFB60u);
    if (pad) gc_wr32(g + pad + 0x10u, 0);
}

static void *pm_dispatch_after_display(void *state, uint32_t pc, void *memory) {
    pm_display_already_drawn = 1;
    void *result = skm_43d310(state, pc, memory);
    pm_display_already_drawn = 0;
    return result;
}

void *sub_43d310(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    if (GM32(g, 0x017472BCu) != 1 || GM8(g, 0x0174AFDEu) ||
        GM32(g, 0x01A558B8u) || GM32(g, 0x01A558BCu)) {
        pm_sel = 0;
        return skm_43d310(state, pc, memory);
    }
    if (GM8(g, 0x01933EB2u) != 5 && GM8(g, 0x01933EB2u) != 6)
        return skm_43d310(state, pc, memory);

    gc_call(state, 0x0043D240u, NULL, 0, NULL);

    const int restart = GM8(g, 0x01933EB2u) == 6;
    int slots[4], orig_idx[4], n = 0;
    slots[n] = 0; orig_idx[n++] = 0;                                /* Continue */
    if (restart) { slots[n] = 1; orig_idx[n++] = 1; }               /* Restart */
    slots[n] = 4; orig_idx[n++] = restart ? 4 : 3;                  /* Help & Options */
    slots[n] = 5; orig_idx[n++] = restart ? 5 : 4;                  /* Quit */
    if (pm_sel >= n) pm_sel = 0;

    const uint32_t down = sa2v_menu_input_down(g);
    if (down & 0x200u) {
        sa2v_hud_hidden = !sa2v_hud_hidden;
        pm_sound_paused(state, g, 0x8001);
        pm_consume(g);
    }
    if (down & 0x10u) { pm_sel = (pm_sel + n - 1) % n; pm_sound_paused(state, g, 0x8000); }
    else if (down & 0x20u) { pm_sel = (pm_sel + 1) % n; pm_sound_paused(state, g, 0x8000); }
    GM8(g, 0x01933EB1u) = (uint8_t)orig_idx[pm_sel];

    if (down & 0x0Cu) return pm_dispatch_after_display(state, pc, memory);
    if (down & 0x02u) {
        GM8(g, 0x01933EB1u) = 0;
        return pm_dispatch_after_display(state, pc, memory);
    }

    if ((int8_t)GM8(g, 0x01934B06u) < 0)
        return gc_return(state, memory, 0);
    void *result = pm_draw_stock(state, 0x00440AD0u, memory, slots, n);
    gc_wr32((uint8_t *)state + GC_EAX, 0);
    return result;
}
