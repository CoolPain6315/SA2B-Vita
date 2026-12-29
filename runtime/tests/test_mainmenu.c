#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../native/sa2v_guestcall.h"
#include "../native/sa2v_mainmenu.h"
#include "../native/sa2v_cwentry.h"
#include "../native/sa2v_options.h"
#include "../native/sa2v_shop_game.h"
uint64_t sa2v_plat_mono_us(void) { return 0; }
void sa2v_chaoprize_text_preload(void *state, void *memory) { (void)state; (void)memory; }   /* weak in sa2v_mainmenu.c; macOS ld needs a definition */
void sa2v_emeraldhud_before_bank_reset(void *state, void *memory) { (void)state; (void)memory; }   /* the hunt pak release (9cba9b74 weak extern; macOS ld needs a definition) */
void sa2v_ssbar_before_bank_reset(void *state, void *memory) { (void)state; (void)memory; }
int sa2v_emeraldhud_notice_active(void) { return 0; }   /* weak in sa2v_mainmenu.c (the scattered window, 9cba9b74) */
void sa2v_music_before_bank_reset(void *state, void *memory) { (void)state; (void)memory; }
void sa2v_rewardpop_before_bank_reset(void *state, void *memory) { (void)state; (void)memory; }   /* the menu's MMSTALL timing (sa2v_mainmenu.c) */

/* stubs: the guest-side shop adapter and options are not part of this pure test */
sa2v_options_t sa2v_opt;
int sa2v_shop_game_is_open;
unsigned sa2v_readcache_hits, sa2v_readcache_hit_kb, sa2v_d3dx_pngcache_hits;   /* weak in sa2v_mainmenu.c (MENUBACK file cache counters, PT5c) */
int sa2v_shop_game_ready(void) { return 0; }
int sa2v_shop_game_available(void) { return 1; }
static int preload_calls, release_calls, ctor_calls, reset_calls, release_at_reset;
void sa2v_shop_game_preload(void *s, uint8_t *g) { (void)g; ++preload_calls; memset(s, 0xB7, 4096); }
void sa2v_shop_game_release(void *s, uint8_t *g) { (void)g; ++release_calls; memset(s, 0xC8, 4096); }
int sa2v_shop_game_open(void *s, uint8_t *g) { (void)s; (void)g; return 0; }
int sa2v_shop_game_frame(void *s, uint8_t *g, uint32_t d) { (void)s; (void)g; (void)d; return 0; }
float sa2v_shop_game_cover(void) { return 0.0f; }
void sa2v_shop_game_draw_overlay(void *s, uint8_t *g, const sa2v_shopui_sprite *dl, int n) { (void)s; (void)g; (void)dl; (void)n; }
void sa2v_shopnotify_overlay(void *s, void *m, uint32_t d) { (void)s; (void)m; (void)d; }
int sa2v_shopnotify_modal_active(void) { return 0; }
static void (*glue_hook)(void *s, uint32_t fn, const uint32_t *a);   /* PT5 item 1: the low-CDRAM flush's real frees */
uint32_t sa2v_glue_call_on(void *s, uint32_t fn, unsigned n, const uint32_t *a) { (void)n; if (glue_hook) glue_hook(s, fn, a); return 0; }
void sa2v_shop_game_install_costume_lock(void) {}
void *__real_sub_666f90(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; return memory; }
static int real_664_calls, real_6687_calls, real_66c7_calls;
void *__real_sub_66c7e0(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; ++real_66c7_calls; return memory; }
void *__real_sub_666600(void *s, uint32_t pc, void *m) { (void)s; (void)pc; ++ctor_calls; return m; }
void *__wrap_sub_666600(void *, uint32_t, void *);
void *__wrap_sub_42f990(void *, uint32_t, void *);
void *__real_sub_42f990(void *s, uint32_t pc, void *m) { (void)s; (void)pc; ++reset_calls; release_at_reset = release_calls; return m; }
void *__real_sub_77f9f0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__real_sub_430a20(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static int real_669b90_calls, real_41dc80_calls, bosssel_page, extra_page;
void *__real_sub_41dc80(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; ++real_41dc80_calls; return memory; }
void *__real_sub_669b90(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; ++real_669b90_calls; return memory; }
void *__real_sub_669cf0(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; return memory; }
void *__real_sub_669dd0(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; return memory; }
int sa2v_bosssel_game_page_open(void) { return bosssel_page; }
int sa2v_extralevels_page_open(void) { return extra_page; }
void *__wrap_sub_669b90(void *state, uint32_t pc, void *memory);
void *__wrap_sub_41dc80(void *state, uint32_t pc, void *memory);
void sa2v_menu_sound(void *s, int id) { (void)s; (void)id; }
/* direct Chao World picker (sa2v_charsel.c) stubs: record the calls, answer from variables */
static int cwm_open_calls, cwm_close_calls, cwm_frame_calls, cwm_is_open, cwm_open_result = 1, cwm_next_act, cwm_resident, cwm_preload_calls;
static uint32_t cwm_last_down = 0xFFFFFFFFu;
int sa2v_charsel_cw_main_open(void *s, uint8_t *g) { (void)s; (void)g; ++cwm_open_calls; if (cwm_open_result) { cwm_is_open = 1; cwm_resident = 1; } return cwm_open_result; }
void sa2v_charsel_cw_main_close(void *s, uint8_t *g) { (void)s; (void)g; ++cwm_close_calls; cwm_is_open = 0; cwm_resident = 0; }
void sa2v_charsel_cw_main_preload(void *s, uint8_t *g) { (void)s; (void)g; ++cwm_preload_calls; cwm_resident = 1; }
void sa2v_charsel_cw_main_hide(uint8_t *g) { (void)g; cwm_is_open = 0; }   /* menu_resident: the panel closes, the textures stay */
int sa2v_charsel_cw_main_resident(void) { return cwm_resident; }
int sa2v_charsel_cw_main_is_open(void) { return cwm_is_open; }
static int cwm_veil_hold;   /* pt1205j cw_veil_hold: the picker is open but keeps the main menu drawn until the veil capture */
int sa2v_charsel_cw_main_covers_menu(void) { return cwm_is_open && !cwm_veil_hold; }
static int cwm_sm_missing, cwm_sm_ensure_calls;   /* pt121 item 2: the resident picker's borrowed StageMap was freed */
int sa2v_charsel_cw_main_stagemap_missing(const uint8_t *g) { (void)g; return cwm_resident && !cwm_is_open && cwm_sm_missing; }
static int cwm_borrows;   /* final-menuret: the resident picker draws from the game's stageMap list */
int sa2v_charsel_cw_main_borrows_stagemap(void) { return cwm_borrows; }
void sa2v_charsel_cw_main_stagemap_ensure(void *s, uint8_t *g) { (void)s; (void)g; ++cwm_sm_ensure_calls; cwm_sm_missing = 0; }
int sa2v_charsel_cw_main_frame(void *s, uint8_t *g, uint32_t d) {
    (void)s; (void)g; ++cwm_frame_calls; cwm_last_down = d;
    if (cwm_next_act) { cwm_is_open = 0; const int a = cwm_next_act; cwm_next_act = 0; return a; }
    return 0;
}

static int real_menu_after = -1;
void *__real_sub_664ec0(void *state, uint32_t pc, void *memory) {
    (void)state; (void)pc; ++real_664_calls;
    if (real_menu_after >= 0) { gc_wr32((uint8_t *)memory + 0x01D7BB10u, (uint32_t)real_menu_after); gc_wr32((uint8_t *)memory + 0x01D7BB14u, 0); }
    return memory;
}
void *__wrap_sub_664ec0(void *, uint32_t, void *);
void *__wrap_sub_6687a0(void *, uint32_t, void *);
void *__wrap_sub_66c7e0(void *, uint32_t, void *);
void *__real_sub_6687a0(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; ++real_6687_calls; return memory; }

#define CHECK(e) do { ++checks; if (!(e)) { ++failed; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)

int test_in_stage_loop;
int sa2v_blankhold_in_stage_loop(void) { return test_in_stage_loop; }
int test_in_tail;
int sa2v_blankhold_in_tail(void) { return test_in_tail; }
int sa2v_blankhold_title_tail(void) { return test_in_tail; }   /* the tail right after the stage load loop */
static int diag_lines; static char diag_last[256], diag_keep_line[256];
static int diag_keep;   /* MENUKEEP lines (cw_entry_keep) */
static void test_diag_capture(const char *line) { diag_lines++; if (strstr(line, "MENUKEEP")) { diag_keep++; snprintf(diag_keep_line, sizeof diag_keep_line, "%s", line); } snprintf(diag_last, sizeof diag_last, "%s", line); }
/* PT5 item 1 (Boss Select -> 1P menu stutter): the low-CDRAM valve frees parked lists least-needed first and stops at the floor (it freed all of them
 * at once: pt121 1566.348); MENUBACK window = Boss menu submenu 3 -> the 1P menu's first tick */
extern unsigned sa2v_tc_cdram_free_kb_host;
static uint8_t *pr_g; static unsigned pr_freed[16], pr_nfreed; static unsigned pr_kb_per_free;
static unsigned pr_checks, pr_failed;
static void pr_hook(void *s, uint32_t fn, const uint32_t *a) {
    unsigned checks = 0, failed = 0; (void)s;
    if (fn != 0x0077F9F0u) return;
    CHECK(sa2v_texcache_free_park(pr_g, a[0]) == 0);                    /* the flush's free is a real one */
    if (pr_nfreed < 16) pr_freed[pr_nfreed++] = a[0];
    sa2v_tc_cdram_free_kb_host += pr_kb_per_free;                       /* the deferred-aware reading rises at once */
    pr_checks += checks; pr_failed += failed;
}
static void test_pt5_menuback(unsigned *pchecks, unsigned *pfailed) {
    unsigned checks = 0, failed = 0;
    CHECK(sa2v_texcache_flush_rank("options") < sa2v_texcache_flush_rank("stageMap"));
    CHECK(sa2v_texcache_flush_rank("stageMapBG") < sa2v_texcache_flush_rank("alphaTitle_e"));
    CHECK(sa2v_texcache_flush_rank("alphaTitle_e") < sa2v_texcache_flush_rank("fileSelect_e"));
    CHECK(sa2v_texcache_flush_rank("fileSelect_e") < sa2v_texcache_flush_rank("newMenu") && sa2v_texcache_flush_rank("newMenu") < sa2v_texcache_flush_rank("storyMain"));
    uint8_t *g = calloc(1, 0x02000000u); pr_g = g;
    static uint8_t st[8192] __attribute__((aligned(16)));   /* >= SA2V_GLUE_STATE_BYTES (4096) */
    const int resident_was = sa2v_menu_resident; sa2v_menu_resident = 1;
    gc_wr32(g + 0x0174B040u, 14u);
    const uint32_t SM = 0x00C625F0u, NM = 0x00C6A240u, FS = 0x00C6A400u, AT = 0x00C698B8u, OPT = 0x00C69B18u, MAP = 0x00C68B68u;   /* fileSelect_e at a stand-in address inside the test buffer */
    const char *nm[6] = { "storyMain", "newMenu", "fileSelect_e", "alphaTitle_e", "options", "stageMap" };
    const uint32_t li[6] = { SM, NM, FS, AT, OPT, MAP };
    sa2v_tc_cdram_free_kb_host = 64u * 1024u;
    for (int k = 0; k < 6; k++) { sa2v_texcache_loaded(g, nm[k], li[k], 1u); CHECK(sa2v_texcache_free_park(g, li[k]) == 1); }   /* all six parked */
    /* 2 MB short of the 12 MB floor, each free gives 1.5 MB back: options then stageMap freed, the main-menu lists stay parked */
    glue_hook = pr_hook; pr_nfreed = 0; pr_kb_per_free = 1536u; sa2v_tc_cdram_free_kb_host = 10u * 1024u;
    sa2v_texcache_pressure(st);
    CHECK(pr_nfreed == 2 && pr_freed[0] == OPT && pr_freed[1] == MAP);
    uint32_t eax = 0;
    for (int k = 0; k < 4; k++) CHECK(sa2v_texcache_load_hit(g, nm[k], li[k], &eax) == 1 && eax == 1u);   /* Back to the 1P menu: all four hit */
    for (int k = 0; k < 4; k++) CHECK(sa2v_texcache_free_park(g, li[k]) == 1);
    /* far short: everything is freed, main-menu lists last, storyMain the very last */
    pr_nfreed = 0; pr_kb_per_free = 100u; sa2v_tc_cdram_free_kb_host = 1024u;
    sa2v_texcache_pressure(st);
    CHECK(pr_nfreed == 4 && pr_freed[0] == AT && pr_freed[1] == FS && pr_freed[2] == NM && pr_freed[3] == SM);
    /* over the floor: nothing freed */
    sa2v_tc_cdram_free_kb_host = 13u * 1024u;
    for (int k = 0; k < 2; k++) { sa2v_texcache_loaded(g, nm[k], li[k], 1u); CHECK(sa2v_texcache_free_park(g, li[k]) == 1); }
    pr_nfreed = 0;
    sa2v_texcache_pressure(st);
    CHECK(pr_nfreed == 0);
    /* the reading does not rise (no deferred count): all freed, as the old valve did */
    pr_kb_per_free = 0; sa2v_tc_cdram_free_kb_host = 1024u;
    sa2v_texcache_pressure(st);
    CHECK(pr_nfreed == 2);
    glue_hook = NULL; sa2v_tc_cdram_free_kb_host = 64u * 1024u; sa2v_menu_resident = resident_was;
    gc_wr32(g + 0x0174B040u, 0u); free(g);

    sa2v_menuback m; memset(&m, 0, sizeof m);
    CHECK(sa2v_menuback_step(&m, 12, 3, 1000) == 0);                    /* no previous tick yet: no window */
    CHECK(sa2v_menuback_step(&m, 12, 2, 2000) == 0 && sa2v_menuback_step(&m, 12, 2, 3000) == 0);
    CHECK(sa2v_menuback_step(&m, 12, 3, 4000) == 1 && m.on);           /* Back: the leave animation starts */
    CHECK(sa2v_menuback_step(&m, 12, 3, 20000) == 0);
    CHECK(sa2v_menuback_step(&m, 12, 3, 520000) == 0);                 /* a 500 ms load */
    CHECK(sa2v_menuback_step(&m, 1, 3, 537000) == 2 && !m.on);          /* the 1P menu's first tick */
    CHECK(m.gap_us == 500000u && m.gap_at_ms == 516u && m.ticks == 3u && m.t_last - m.t0 == 533000u);
    CHECK(sa2v_menuback_step(&m, 1, 3, 550000) == 0 && !m.on);
    CHECK(sa2v_menuback_step(&m, 12, 2, 600000) == 0 && sa2v_menuback_step(&m, 12, 4, 610000) == 0);   /* a fight launch (submenu 4) opens nothing */
    CHECK(sa2v_menuback_step(&m, 12, 3, 620000) == 1);
    CHECK(sa2v_menuback_step(&m, 13, 0, 630000) == 3 && !m.on);         /* somewhere else */
    CHECK(sa2v_menuback_step(&m, 12, 3, 640000) == 1 && sa2v_menuback_step(&m, 12, 3, 640000 + 16000000ull) == 3);   /* 15 s timeout */
    *pchecks += checks + pr_checks; *pfailed += failed + pr_failed;
}

/* PT5b item 12 (Jast 2026-11-22, pt5btest log 2061-2112): Back from Boss Select with newMenu + fileSelect_e parked and the free CDRAM at 11960 KB
 * (under the 12 MB floor): alphaTitle_e and storyMain were freed for real (park refused), the 1P menu's alphaTitle_e miss ran the valve, which freed
 * the two parked lists, and all four loaded (1585 ms). Now: the main menu's set parks down to 6 MB and the valve keeps it for its own loads. */
static void test_pt5b_menuback(unsigned *pchecks, unsigned *pfailed) {
    unsigned checks = 0, failed = 0;
    uint8_t *g = calloc(1, 0x02000000u); pr_g = g;
    static uint8_t st[8192] __attribute__((aligned(16)));
    const int resident_was = sa2v_menu_resident; sa2v_menu_resident = 1;
    gc_wr32(g + 0x0174B040u, 14u);
    const uint32_t SM = 0x00C625F0u, NM = 0x00C6A240u, FS = 0x00C6A400u, AT = 0x00C698B8u, MAP = 0x00C68B68u;
    const char *nm[4] = { "alphaTitle_e", "storyMain", "newMenu", "fileSelect_e" };   /* the order of the game's loads at the Back */
    const uint32_t li[4] = { AT, SM, NM, FS };
    uint32_t eax = 0;
    glue_hook = pr_hook; pr_nfreed = 0; pr_kb_per_free = 1536u;
    /* the 1P menu, built by the game: all four loaded and registered */
    sa2v_tc_cdram_free_kb_host = 14064u;
    for (int k = 0; k < 4; k++) sa2v_texcache_loaded(g, nm[k], li[k], 1u);
    /* 1P -> Boss menu (log 1949-1950): newMenu, fileSelect_e parked at 14064 KB */
    CHECK(sa2v_texcache_free_park(g, NM) == 1 && sa2v_texcache_free_park(g, FS) == 1);
    /* the Boss / music packs load: 11960 KB; the game frees alphaTitle_e and storyMain -> parked now (were real frees) */
    sa2v_tc_cdram_free_kb_host = 11960u;
    CHECK(sa2v_texcache_free_park(g, AT) == 1 && sa2v_texcache_free_park(g, SM) == 1);
    /* Back: the 1P menu loads all four: 4 hits, the valve never runs (no miss), 0 real frees */
    for (int k = 0; k < 4; k++) {
        const int hit = sa2v_texcache_load_hit(g, nm[k], li[k], &eax);
        CHECK(hit == 1 && eax == 1u);
        if (!hit) sa2v_texcache_pressure(st);                           /* what sa2v_skins.c does on a miss */
    }
    CHECK(pr_nfreed == 0);
    /* worst case of the old order: alphaTitle_e already freed for real (not in the cache), the other three parked, 11960 KB:
     * its miss must not let the valve free the three lists the same menu loads next */
    for (int k = 1; k < 4; k++) CHECK(sa2v_texcache_free_park(g, li[k]) == 1);
    CHECK(sa2v_texcache_free_park(g, AT) == 1);                         /* parked too; make it a real free under the 6 MB floor */
    sa2v_texcache_load_hit(g, nm[0], li[0], &eax);                      /* (hit: take it out again) */
    sa2v_tc_cdram_free_kb_host = 5u * 1024u;
    CHECK(sa2v_texcache_free_park(g, AT) == 0);                         /* under TC_MAIN_PARK_MIN_KB: a real free */
    sa2v_tc_cdram_free_kb_host = 11960u; pr_nfreed = 0;
    CHECK(sa2v_texcache_load_hit(g, nm[0], li[0], &eax) == 0);          /* alphaTitle_e misses */
    sa2v_texcache_pressure(st);
    CHECK(pr_nfreed == 0);                                              /* storyMain / newMenu / fileSelect_e kept */
    sa2v_texcache_loaded(g, nm[0], li[0], 1u);
    for (int k = 1; k < 4; k++) CHECK(sa2v_texcache_load_hit(g, nm[k], li[k], &eax) == 1);
    /* a miss of another list (stageMap) under the floor still frees: non-main parked lists first, then the main set (the valve stays bounded) */
    sa2v_texcache_loaded(g, "stageMapBG", 0x00C68C48u, 1u); sa2v_tc_cdram_free_kb_host = 13u * 1024u;
    CHECK(sa2v_texcache_free_park(g, 0x00C68C48u) == 1);
    for (int k = 0; k < 4; k++) CHECK(sa2v_texcache_free_park(g, li[k]) == 1);
    pr_nfreed = 0; pr_kb_per_free = 1024u; sa2v_tc_cdram_free_kb_host = 10u * 1024u;
    CHECK(sa2v_texcache_load_hit(g, "stageMap", MAP, &eax) == 0);
    sa2v_texcache_pressure(st);
    CHECK(pr_nfreed == 2 && pr_freed[0] == 0x00C68C48u && pr_freed[1] == AT);   /* stageMapBG, then alphaTitle_e: 12 MB reached */
    /* the one-shot flag: a valve call without a main-list miss before it frees the main set as before */
    pr_nfreed = 0; pr_kb_per_free = 0; sa2v_tc_cdram_free_kb_host = 1024u;
    CHECK(sa2v_texcache_load_hit(g, "storyMain", SM, &eax) == 1);       /* a hit clears it */
    CHECK(sa2v_texcache_free_park(g, SM) == 0);                         /* 1 MB: under the 6 MB floor, a real free */
    sa2v_texcache_pressure(st);
    CHECK(pr_nfreed == 2);                                              /* newMenu, fileSelect_e */
    /* the 12 MB floor still holds for the other lists */
    sa2v_tc_cdram_free_kb_host = 11960u;
    sa2v_texcache_loaded(g, "options", 0x00C69B18u, 1u);
    CHECK(sa2v_texcache_free_park(g, 0x00C69B18u) == 0);
    glue_hook = NULL; sa2v_tc_cdram_free_kb_host = 64u * 1024u; sa2v_menu_resident = resident_was;
    gc_wr32(g + 0x0174B040u, 0u); free(g);
    *pchecks += checks; *pfailed += failed;
}

/* final-menuret (step h M1, final1205b log): (1) extra_stages: leaving the Stage Select parks stageMap + stageMapBG at 12316 KB (126.197),
 * the storyMain miss ran the valve, which freed both (126.546), and the picker, which borrows stageMap, loaded it back on menu 1 sub 3
 * (cw_stagemap_back 277 ms). Now a borrowed stageMap is part of the main menu's set: the valve frees stageMapBG only and the picker
 * keeps drawing from the parked list. (2) Kart / Boss confirms keep the picker (no cw_picker_load 694 / 862 ms on the return). */
static void test_final_menuret(unsigned *pchecks, unsigned *pfailed) {
    unsigned checks = 0, failed = 0;
    uint8_t *g = calloc(1, 0x02000000u); pr_g = g;
    static uint8_t st[8192] __attribute__((aligned(16)));
    const int resident_was = sa2v_menu_resident; sa2v_menu_resident = 1;
    gc_wr32(g + 0x0174B040u, 14u);
    const uint32_t MAP = 0x00C68B68u, BG = 0x00C68C48u, SM = 0x00C625F0u;
    uint32_t eax = 0;
    glue_hook = pr_hook; pr_nfreed = 0; pr_kb_per_free = 1700u;
    for (int borrow = 0; borrow <= 1; borrow++) {
        cwm_borrows = borrow; pr_nfreed = 0;
        sa2v_tc_cdram_free_kb_host = 12316u;
        sa2v_texcache_loaded(g, "stageMap", MAP, 1u); sa2v_texcache_loaded(g, "stageMapBG", BG, 1u);
        CHECK(sa2v_texcache_free_park(g, MAP) == 1 && sa2v_texcache_free_park(g, BG) == 1);   /* 126.197: both parked */
        sa2v_tc_cdram_free_kb_host = 9800u;                                                  /* after storyMain (2.4 MB) */
        CHECK(sa2v_texcache_load_hit(g, "newMenu", 0x00C6A240u, &eax) == 0);                 /* a main-menu miss */
        sa2v_texcache_pressure(st);
        if (!borrow) CHECK(pr_nfreed == 2 && pr_freed[0] == MAP && pr_freed[1] == BG);       /* old: both freed (the 126.546 line) */
        else {
            CHECK(pr_nfreed == 1 && pr_freed[0] == BG);                                     /* new: stageMapBG only */
            CHECK(sa2v_texcache_load_hit(g, "stageMap", MAP, &eax) == 1 && eax == 1u);       /* still parked: the picker's list is live */
            sa2v_texcache_free_park(g, MAP);                                                 /* (park it again for the next check) */
            sa2v_texcache_load_hit(g, "stageMap", MAP, &eax);
        }
        /* the park floor: a borrowed stageMap parks down to the main floor (6 MB), a plain one keeps the 12 MB floor */
        sa2v_tc_cdram_free_kb_host = 7u * 1024u;
        sa2v_texcache_loaded(g, "stageMap", MAP, 1u);
        CHECK(sa2v_texcache_free_park(g, MAP) == (borrow ? 1 : 0));
        if (borrow) { sa2v_texcache_load_hit(g, "stageMap", MAP, &eax); sa2v_tc_cdram_free_kb_host = 5u * 1024u; CHECK(sa2v_texcache_free_park(g, MAP) == 0); }
    }
    /* a non-main miss (e.g. the Stage Select's own load) still frees a borrowed stageMap: the bound of the valve is unchanged there */
    cwm_borrows = 1; sa2v_tc_cdram_free_kb_host = 13u * 1024u;
    sa2v_texcache_loaded(g, "stageMap", MAP, 1u); CHECK(sa2v_texcache_free_park(g, MAP) == 1);
    pr_nfreed = 0; sa2v_tc_cdram_free_kb_host = 10u * 1024u;
    CHECK(sa2v_texcache_load_hit(g, "bossAttack", 0x00C5C704u, &eax) == 0);
    sa2v_texcache_pressure(st);
    CHECK(pr_nfreed == 1 && pr_freed[0] == MAP);
    /* the Boss-entry window: a main-menu list the game frees there parks down to the 4 MB reserve (6 MB outside it); others keep their floor */
    cwm_borrows = 0;
    sa2v_tc_cdram_free_kb_host = 4600u;
    sa2v_texcache_loaded(g, "storyMain", SM, 1u);
    CHECK(sa2v_texcache_free_park(g, SM) == 0);                                          /* 4.6 MB < 6 MB: refused (today's Boss entry) */
    sa2v_texcache_loaded(g, "storyMain", SM, 1u);
    sa2v_mainmenu_lists_park_for_return(st, g, "test");                                  /* host: opens the window only (no loader) */
    CHECK(sa2v_texcache_free_park(g, SM) == 1);                                          /* parked now */
    sa2v_texcache_loaded(g, "stageMapBG", BG, 1u);
    CHECK(sa2v_texcache_free_park(g, BG) == 0);                                          /* not a main list: 12 MB floor */
    sa2v_tc_cdram_free_kb_host = 3u * 1024u;
    sa2v_texcache_loaded(g, "newMenu", 0x00C6A240u, 1u);
    CHECK(sa2v_texcache_free_park(g, 0x00C6A240u) == 0);                                 /* under the reserve: refused */
    CHECK(sa2v_texcache_load_hit(g, "storyMain", SM, &eax) == 1);
    sa2v_mainmenu_before_bank_reset(st, g);                                              /* closes the window (tc_forget) */
    sa2v_tc_cdram_free_kb_host = 4600u;
    sa2v_texcache_loaded(g, "storyMain", SM, 1u);
    CHECK(sa2v_texcache_free_park(g, SM) == 0);
    /* r2 Kart round trip (final1205d 128.652-129.065): the four main lists + the borrowed stageMap park at 9012 KB on the Kart confirm, then
     * the kartRace / kartExModel misses ran the valve, which freed [stageMap alphaTitle_e] and [fileSelect_e newMenu]. With the window open
     * (Kart confirm) the valve keeps them down to the 4 MB reserve and frees only the rest. */
    {   static const struct { const char *n; uint32_t l; } set[5] = {
            { "stageMap", 0x00C68B68u }, { "alphaTitle_e", 0x00C698B8u }, { "storyMain", 0x00C625F0u }, { "newMenu", 0x00C6A240u }, { "fileSelect_e", 0x08873DB4u } };
        for (int win = 0; win <= 1; win++) {
            sa2v_mainmenu_before_bank_reset(st, g);
            cwm_borrows = 1; sa2v_tc_cdram_free_kb_host = 9012u;
            if (win) sa2v_mainmenu_lists_park_for_return(st, g, "test");               /* the window (the Kart confirm opens it on the Vita) */
            for (int k = 0; k < 5; k++) { sa2v_texcache_loaded(g, set[k].n, set[k].l, 1u); CHECK(sa2v_texcache_free_park(g, set[k].l) == 1); }
            sa2v_tc_cdram_free_kb_host = 12316u;
            sa2v_texcache_loaded(g, "stageMapBG", BG, 1u); CHECK(sa2v_texcache_free_park(g, BG) == 1);
            sa2v_tc_cdram_free_kb_host = 9012u; pr_nfreed = 0;
            CHECK(sa2v_texcache_load_hit(g, "kartRace", 0x08A09474u, &eax) == 0);
            sa2v_texcache_pressure(st);
            if (!win) CHECK(pr_nfreed >= 2);                                            /* old: main lists / stageMap go too */
            else {
                CHECK(pr_nfreed == 1 && pr_freed[0] == BG);                             /* new: only stageMapBG */
                sa2v_tc_cdram_free_kb_host = 6500u; pr_nfreed = 0;                        /* kartExModel miss: above the reserve, nothing freed */
                CHECK(sa2v_texcache_load_hit(g, "kartExModel", 0x08A666B0u, &eax) == 0);
                sa2v_texcache_pressure(st);
                CHECK(pr_nfreed == 0);
                sa2v_tc_cdram_free_kb_host = 3000u; pr_nfreed = 0;                        /* under the reserve: protected lists go until >= 4 MB */
                CHECK(sa2v_texcache_load_hit(g, "cartData", 0x08A09BB0u, &eax) == 0);
                sa2v_texcache_pressure(st);
                CHECK(pr_nfreed == 1);                                                  /* 3000 + 1700 >= 4096: one list */
                int kept = 0; for (int k = 0; k < 5; k++) { uint32_t e2 = 0; if (sa2v_texcache_load_hit(g, set[k].n, set[k].l, &e2) == 1) ++kept; }
                CHECK(kept == 4);                                                       /* the Back hits the other four */
            }
        }
        /* the window step: opens on the Kart / Boss confirm only, holds through sub 5 / menus 10 and 12, closes in the list or the main menu */
        CHECK(sa2v_mainmenu_ret_window_step(0, 1, 4, 0x04u, 2) == 1 && sa2v_mainmenu_ret_window_step(0, 1, 4, 0x04u, 3) == 1);
        CHECK(sa2v_mainmenu_ret_window_step(0, 1, 4, 0x04u, 0) == 0 && sa2v_mainmenu_ret_window_step(0, 1, 4, 0x04u, 1) == 0);
        CHECK(sa2v_mainmenu_ret_window_step(0, 1, 4, 0x00u, 2) == 0 && sa2v_mainmenu_ret_window_step(0, 1, 4, 0x02u, 3) == 0);
        CHECK(sa2v_mainmenu_ret_window_step(1, 1, 5, 0, -1) == 1 && sa2v_mainmenu_ret_window_step(1, 10, 10, 0, -1) == 1 && sa2v_mainmenu_ret_window_step(1, 12, 3, 0, -1) == 1);
        CHECK(sa2v_mainmenu_ret_window_step(1, 1, 3, 0, -1) == 0 && sa2v_mainmenu_ret_window_step(1, 1, 4, 0, 2) == 0 && sa2v_mainmenu_ret_window_step(1, 1, 2, 0, -1) == 0);
        CHECK(sa2v_mainmenu_ret_window_step(0, 12, 3, 0, -1) == 0);
        sa2v_mainmenu_before_bank_reset(st, g); cwm_borrows = 0;
    }
    glue_hook = NULL; sa2v_tc_cdram_free_kb_host = 64u * 1024u; sa2v_menu_resident = resident_was;
    gc_wr32(g + 0x0174B040u, 0u); free(g);
    /* (2) 1P list items: 0 Story, 1 Stage Select release (the Stage Select / story map load StageMap); 2 Kart, 3 Boss keep; unknown releases */
    CHECK(sa2v_mainmenu_cw_list_confirm_item(1, 4, 0x04u, 1, 0) && sa2v_mainmenu_cw_list_confirm_item(1, 4, 0x04u, 1, 1));
    CHECK(!sa2v_mainmenu_cw_list_confirm_item(1, 4, 0x04u, 1, 2) && !sa2v_mainmenu_cw_list_confirm_item(1, 4, 0x08u, 1, 3));
    CHECK(sa2v_mainmenu_cw_list_confirm_item(1, 4, 0x04u, 1, -1) && sa2v_mainmenu_cw_list_confirm_item(1, 4, 0x04u, 1, 7));
    CHECK(!sa2v_mainmenu_cw_list_confirm_item(1, 4, 0x02u, 1, 1) && !sa2v_mainmenu_cw_list_confirm_item(1, 4, 0x04u, 0, 1));   /* Back / not resident: nothing */
    CHECK(sa2v_mainmenu_cw_list_confirm_item(1, 10, 0x04u, 1, 3));                       /* the EXTRA list (sub 10) is not the 1P list */
    sa2v_mainmenu_cw_out_keep = 0;
    CHECK(sa2v_mainmenu_cw_list_confirm_item(1, 4, 0x04u, 1, 3));                        /* cw_out_keep=0: the old release */
    sa2v_mainmenu_cw_out_keep = 1;
    CHECK(sa2v_mainmenu_cw_keep_out(1, 5, 1) && !sa2v_mainmenu_cw_keep_out(1, 5, 0) && !sa2v_mainmenu_cw_keep_out(1, 6, 1) && !sa2v_mainmenu_cw_keep_out(2, 5, 1));
    CHECK(!sa2v_mainmenu_cw_keep(1, 5));                                                  /* sub 5 alone still releases (Story / Stage Select) */
    *pchecks += checks + pr_checks; *pfailed += failed + pr_failed; pr_checks = pr_failed = 0;
}

int main(void) {
    unsigned checks = 0, failed = 0;
    CHECK(sa2v_mainmenu_visible_slot(0) == 0);
    CHECK(sa2v_mainmenu_visible_slot(1) == 1);
    CHECK(sa2v_mainmenu_visible_slot(2) == 2);
    CHECK(sa2v_mainmenu_visible_slot(3) == 3);
    CHECK(sa2v_mainmenu_visible_slot(4) == 4);
    CHECK(sa2v_mainmenu_visible_slot(5) == -1);
    CHECK(sa2v_mainmenu_visible_slot(6) == -1);
    CHECK(sa2v_mainmenu_skip_row(2, -1) == 2);
    CHECK(sa2v_mainmenu_skip_row(2, 1) == 2);
    CHECK(sa2v_mainmenu_skip_row(5, -1) == 4);
    CHECK(sa2v_mainmenu_skip_row(5, 1) == 4);
    CHECK(sa2v_mainmenu_skip_row(6, -1) == 4);
    CHECK(sa2v_mainmenu_skip_row(6, 1) == 4);
    CHECK(sa2v_mainmenu_action_target(2) == 0x0066519Eu);
    CHECK(sa2v_mainmenu_action_target(3) == 0x0066519Eu);
    CHECK(sa2v_mainmenu_action_target(4) == 0x00665213u);
    CHECK(sa2v_mainmenu_action_target(1) == 0);

    /* ---- CHAO WORLD row (2026-11-04): six rows, game row == slot; CHAO WORLD before EXTRA */
    sa2v_mainmenu_set_cw_row(1);
    for (int r = 0; r <= 5; r++) CHECK(sa2v_mainmenu_visible_slot(r) == r);
    CHECK(sa2v_mainmenu_visible_slot(6) == -1 && sa2v_mainmenu_visible_slot(-1) == -1);
    CHECK(sa2v_mainmenu_skip_row(5, 1) == 5 && sa2v_mainmenu_skip_row(6, 1) == 5 && sa2v_mainmenu_skip_row(6, -1) == 5 && sa2v_mainmenu_skip_row(2, 1) == 2);
    CHECK(sa2v_mainmenu_last_row() == 5 && sa2v_mainmenu_row_is_cw(2) && !sa2v_mainmenu_row_is_cw(3));
    CHECK(sa2v_mainmenu_row_context(3) == 1 && sa2v_mainmenu_row_context(4) == 2 && sa2v_mainmenu_row_context(2) == 0 && sa2v_mainmenu_row_context(5) == 0);
    CHECK(sa2v_mainmenu_action_target(3) == 0x0066519Eu && sa2v_mainmenu_action_target(4) == 0x0066519Eu && sa2v_mainmenu_action_target(5) == 0x00665213u);
    { uint32_t ids[2];
      sa2v_mainmenu_row_art(2, ids); CHECK(ids[0] == 75u && ids[1] == 85u);        /* CHAO WORLD */
      sa2v_mainmenu_row_art(3, ids); CHECK(ids[0] == 2u && ids[1] == 8u);          /* EXTRA */
      sa2v_mainmenu_row_art(4, ids); CHECK(ids[0] == 3u && ids[1] == 9u);          /* OPTIONS */
      sa2v_mainmenu_row_art(5, ids); CHECK(ids[0] == 81u && ids[1] == 91u);        /* EXIT */
      sa2v_mainmenu_row_art(0, ids); CHECK(ids[0] == 0 && ids[1] == 0); }
    CHECK(sa2v_mainmenu_top_description_id(5) == 6 && sa2v_mainmenu_top_description_id(2) == 2 && sa2v_mainmenu_top_description_id(4) == 4);
    CHECK(sa2v_mainmenu_cw_confirm(2, 0x04u) && sa2v_mainmenu_cw_confirm(2, 0x08u) && !sa2v_mainmenu_cw_confirm(2, 0x04u | 0x20u) &&
          !sa2v_mainmenu_cw_confirm(3, 0x04u) && !sa2v_mainmenu_cw_confirm(2, 0));
    CHECK(sa2v_mainmenu_cursor_valid(0x00400000u) && !sa2v_mainmenu_cursor_valid(0x0A000000u));
    sa2v_mainmenu_set_cw_row(0);
    CHECK(!sa2v_mainmenu_row_is_cw(2) && sa2v_mainmenu_row_context(2) == 1 && sa2v_mainmenu_last_row() == 4 && sa2v_mainmenu_visible_slot(5) == -1);   /* off: the old layout */

    /* ---- the entry walk (sa2v_cwentry.c): main menu -> 1P list -> stage select -> picker -> (cancel) -> back */
    { CHECK(sa2v_cwentry_state() == SA2V_CWE_IDLE);
      sa2v_cwe_step_t st = sa2v_cwentry_step(SA2V_CWE_SCR_MAIN, 2, -1); CHECK(st.input == 0 && st.set_cursor == -1);   /* idle: nothing */
      sa2v_cwentry_begin();
      st = sa2v_cwentry_step(SA2V_CWE_SCR_MAIN, 2, -1); CHECK(st.set_cursor == 0 && st.input == 0);                   /* cursor to 1P PLAY */
      int pressed = 0; for (int i = 0; i < 30 && !pressed; i++) { st = sa2v_cwentry_step(SA2V_CWE_SCR_MAIN, 0, -1); pressed = st.input == SA2V_CWE_OK; }
      CHECK(pressed);
      for (int i = 0; i < 5; i++) st = sa2v_cwentry_step(SA2V_CWE_SCR_OTHER, 0, -1); CHECK(st.input == 0);            /* transition: wait */
      pressed = 0; for (int i = 0; i < 30 && !pressed; i++) { st = sa2v_cwentry_step(SA2V_CWE_SCR_LIST, 0, -1); pressed = st.input == SA2V_CWE_RIGHT; } CHECK(pressed);   /* Story -> RIGHT */
      pressed = 0; for (int i = 0; i < 30 && !pressed; i++) { st = sa2v_cwentry_step(SA2V_CWE_SCR_LIST, 1, -1); pressed = st.input == SA2V_CWE_OK; } CHECK(pressed);      /* Stage Select -> A */
      st = sa2v_cwentry_step(SA2V_CWE_SCR_STAGE, 5, 22); CHECK(st.set_cursor == 22);                                    /* cursor to the Chao World tile */
      pressed = 0; for (int i = 0; i < 30 && !pressed; i++) { st = sa2v_cwentry_step(SA2V_CWE_SCR_STAGE, 22, 22); pressed = st.input == SA2V_CWE_OK; } CHECK(pressed);
      st = sa2v_cwentry_step(SA2V_CWE_SCR_PICKER, 22, 22); CHECK(st.input == 0 && sa2v_cwentry_state() == SA2V_CWE_PICKER);   /* the player chooses */
      pressed = 0; for (int i = 0; i < 30 && !pressed; i++) { st = sa2v_cwentry_step(SA2V_CWE_SCR_STAGE, 22, 22); pressed = st.input == SA2V_CWE_BACK; }
      CHECK(pressed);                                                                                                   /* cancelled picker: B */
      st = sa2v_cwentry_step(SA2V_CWE_SCR_MAIN, 0, -1); CHECK(sa2v_cwentry_state() == SA2V_CWE_IDLE && st.input == 0);  /* back on the main menu: done */
      /* a missing tile, an unexpected screen and the timeout end the entry */
      sa2v_cwentry_begin(); sa2v_cwentry_step(SA2V_CWE_SCR_MAIN, 0, -1); sa2v_cwentry_step(SA2V_CWE_SCR_LIST, 1, -1);
      sa2v_cwentry_step(SA2V_CWE_SCR_STAGE, 0, -1); CHECK(sa2v_cwentry_state() == SA2V_CWE_IDLE);
      sa2v_cwentry_begin(); for (unsigned i = 0; i <= SA2V_CWE_TIMEOUT + 1; i++) sa2v_cwentry_step(SA2V_CWE_SCR_OTHER, 0, -1);
      CHECK(sa2v_cwentry_state() == SA2V_CWE_IDLE); }
    CHECK(sa2v_mainmenu_cursor_valid(0x01D1BBE4u));
    CHECK(sa2v_mainmenu_cursor_valid(0x009FFFDBu));
    CHECK(!sa2v_mainmenu_cursor_valid(0x0A000000u));
    CHECK(!sa2v_mainmenu_cursor_valid(0x003FFFFFu));
    CHECK(sa2v_mainmenu_draw_mode(0, 0) == 1); /* title/main transition frames */
    CHECK(sa2v_mainmenu_draw_mode(1, 2) == 1);
    CHECK(sa2v_mainmenu_draw_mode(1, 9) == -1); /* Extra panel */
    CHECK(sa2v_mainmenu_draw_mode(1, 3) == -1); /* Options panel */
    CHECK(sa2v_mainmenu_draw_mode(2, 2) == 0);
    CHECK(sa2v_mainmenu_parent_slot(1, 0) == 2);
    CHECK(sa2v_mainmenu_parent_slot(1, 1) == -1);                 /* Bonus Video: removed, never drawn */
    CHECK(sa2v_mainmenu_parent_slot(1, 2) == 3);
    CHECK(sa2v_mainmenu_parent_slot(2, 1) == -1);
    CHECK(sa2v_mainmenu_parent_slot(2, 2) == 1);
    CHECK(sa2v_mainmenu_parent_slot(2, 5) == 4);
    /* EXTRA rows: the Extra child (stock row 0) and, in SA2B-Vita with its pack, the reward UI (stock row 2) */
    CHECK(sa2v_mainmenu_extra_rows(SA2V_MODE_MODERN, 1) == 2);
    CHECK(sa2v_mainmenu_extra_rows(SA2V_MODE_MODERN, 0) == 1);    /* pack missing: the Extra child only */
    CHECK(sa2v_mainmenu_extra_rows(SA2V_MODE_VANILLA, 1) == 1);   /* SA2: Battle unchanged */
    CHECK(sa2v_mainmenu_extra_rows(SA2V_MODE_SA2, 1) == 1);       /* Sonic Adventure 2 unchanged */
    for (int rows = 1; rows <= 2; rows++) {
        CHECK(sa2v_mainmenu_parent_slot_rows(1, 0, rows) == 2);
        CHECK(sa2v_mainmenu_parent_slot_rows(1, 1, rows) == -1);
        CHECK(sa2v_mainmenu_parent_slot_rows(1, 3, rows) == -1);
        CHECK(sa2v_mainmenu_parent_slot_rows(1, -1, rows) == -1);
        for (int r = 0; r < 6; r++)
            CHECK(sa2v_mainmenu_parent_slot_rows(2, r, rows) == sa2v_mainmenu_parent_slot(2, r));
    }
    CHECK(sa2v_mainmenu_parent_slot_rows(1, 2, 2) == 3);          /* centered Extra panel: slots 2 and 3 */
    CHECK(sa2v_mainmenu_parent_slot_rows(1, 2, 1) == -1);         /* no shop: row 2 hidden */
    CHECK(sa2v_mainmenu_shop_row(1, 2, 2));
    CHECK(!sa2v_mainmenu_shop_row(1, 2, 1));
    CHECK(!sa2v_mainmenu_shop_row(1, 0, 2) && !sa2v_mainmenu_shop_row(1, 1, 2));
    CHECK(!sa2v_mainmenu_shop_row(2, 2, 2));                      /* OPTIONS row 2 stays How To Play (art untouched) */
    CHECK(!sa2v_mainmenu_shop_row(0, 2, 2));
    CHECK(sa2v_mainmenu_shop_confirm(1, 2, 2, 0x04u));            /* Cross */
    CHECK(sa2v_mainmenu_shop_confirm(1, 2, 2, 0x08u));            /* START */
    CHECK(!sa2v_mainmenu_shop_confirm(1, 2, 2, 0x14u));           /* confirm while moving: no */
    CHECK(!sa2v_mainmenu_shop_confirm(1, 2, 2, 0x02u));           /* Circle */
    CHECK(!sa2v_mainmenu_shop_confirm(1, 2, 1, 0x04u));           /* Battle / SA2: row 2 does not exist */
    CHECK(!sa2v_mainmenu_shop_confirm(2, 2, 2, 0x04u));           /* OPTIONS > How To Play dispatches normally */
    CHECK(!sa2v_mainmenu_shop_confirm(1, 1, 2, 0x04u));           /* the hidden row 1 is no shop either */
    /* EXTRA cursor after a stock input step: never the hidden row 1 (Bonus Video) */
    CHECK(sa2v_mainmenu_extra_cursor(0, 1, 2) == 2);              /* down from the Extra child: the shop */
    CHECK(sa2v_mainmenu_extra_cursor(2, 1, 2) == 0);              /* up from the shop: the Extra child */
    CHECK(sa2v_mainmenu_extra_cursor(0, 1, 1) == 0);              /* no shop: stays on the Extra child */
    CHECK(sa2v_mainmenu_extra_cursor(0, 0, 2) == 0 && sa2v_mainmenu_extra_cursor(2, 2, 2) == 2);
    CHECK(sa2v_mainmenu_extra_cursor(2, 3, 2) == 2 && sa2v_mainmenu_extra_cursor(0, 2, 1) == 0);   /* clamped to the last visible row */
    CHECK(sa2v_mainmenu_extra_cursor(1, 1, 2) != 1 && sa2v_mainmenu_extra_cursor(1, 1, 1) != 1);
    /* EXTRA from the top level (2026-11-12): the Extra list's Back = 0x02 unless left / right is down (the stock test order) */
    CHECK(sa2v_mainmenu_extra_list_back(0x02) && sa2v_mainmenu_extra_list_back(0x0E));
    CHECK(!sa2v_mainmenu_extra_list_back(0x00) && !sa2v_mainmenu_extra_list_back(0x0C));
    CHECK(!sa2v_mainmenu_extra_list_back(0x82) && !sa2v_mainmenu_extra_list_back(0x42));
    /* the shop row's footer line and label; How To Play keeps its own in OPTIONS */
    CHECK(sa2v_mainmenu_description_id(1, 2, 9) == 5);           /* EXTRA row 2 = reward UI: the shop's line */
    CHECK(sa2v_mainmenu_description_id(1, 2, 7) == 7 && sa2v_mainmenu_description_id(1, 2, 8) == 8);
    CHECK(sa2v_mainmenu_description_id(1, 1, 9) == 9);           /* no shop row: unchanged */
    CHECK(sa2v_mainmenu_description_id(2, 2, 9) == 9);           /* OPTIONS > How To Play: its own description */
    CHECK(sa2v_mainmenu_description_id(0, 2, 9) == 9);
    {
        uint32_t ids[2];
        sa2v_mainmenu_howto_ids(1, 77, 87, ids); CHECK(ids[0] == 74 && ids[1] == 84);
        sa2v_mainmenu_howto_ids(0, 77, 87, ids); CHECK(ids[0] == 77 && ids[1] == 87);   /* How To Play sprite */
        sa2v_mainmenu_howto_ids(sa2v_mainmenu_shop_row(2, 2, 2), 77, 87, ids); CHECK(ids[0] == 77 && ids[1] == 87);
        sa2v_mainmenu_howto_ids(sa2v_mainmenu_shop_row(1, 2, 2), 77, 87, ids); CHECK(ids[0] == 74 && ids[1] == 84);
    }
    /* the game's button strip 0x669B90: hidden only while the shop or the Boss Select page is open */
    CHECK(!sa2v_mainmenu_hide_prompts(0, 0));
    CHECK(sa2v_mainmenu_hide_prompts(1, 0) && sa2v_mainmenu_hide_prompts(0, 1) && sa2v_mainmenu_hide_prompts(1, 1));
    {
        static uint8_t st[8192], mem[0x1000];
        const uint32_t esp = 0x800u;
        for (int shop = 0; shop <= 1; ++shop)
            for (int page = 0; page <= 1; ++page) {
                sa2v_shop_game_is_open = shop; bosssel_page = page; real_669b90_calls = 0;
                memcpy(st + GC_ESP, &esp, 4);
                CHECK(__wrap_sub_669b90(st, 0x669B90u, mem) == mem);
                uint32_t after; memcpy(&after, st + GC_ESP, 4);
                const int hidden = shop || page;
                CHECK(real_669b90_calls == !hidden);
                CHECK(after == (hidden ? esp + 4u : esp));          /* skipped: ret only (the caller cleans the args) */
            }
        sa2v_shop_game_is_open = 0; bosssel_page = 0;
    }
    /* Shared footer sprites can arrive outside the three strip wrappers. Suppress
     * only that material under each modal; unrelated sprites and normal menus pass. */
    {
        static uint8_t state[8192], guest[0x01A55900u];
        const uint32_t esp = 0x800u, buttons = 0x00900000u;
        gc_wr32(guest + 0x01A55868u, buttons);
        for (int modal = 0; modal < 4; modal++)
            for (int own = 0; own < 2; own++) {
                sa2v_shop_game_is_open = modal == 1; bosssel_page = modal == 2; extra_page = modal == 3;
                gc_wr32(state + GC_ESP, esp); gc_wr32(state + GC_EAX, buttons + (own ? 0u : 4u));
                real_41dc80_calls = 0;
                CHECK(__wrap_sub_41dc80(state, 0x41DC80u, guest) == guest);
                const int hidden = modal && own;
                CHECK(real_41dc80_calls == !hidden);
                CHECK(gc_rd32(state + GC_ESP) == esp + (hidden ? 4u : 0u));
            }
        sa2v_shop_game_is_open = bosssel_page = extra_page = 0;
    }
    /* Loading display policy: both tip layouts, text and ring skip only when
     * enabled. Stage cards and neighboring callsites still use the original.
     * Skipped calls preserve the complete guest CPU state except cdecl RET. */
    {
        static uint8_t state[8192], before[8192], guest[0x1000];
        const uint32_t callers[] = {0x428208u, 0x4282FDu, 0x4283F4u, 0x428464u,
                                    0x428207u, 0x428209u, 0x4728B0u, 0x669BFAu};
        for (int enabled = 0; enabled <= 1; ++enabled)
            for (unsigned i = 0; i < sizeof callers / sizeof callers[0]; ++i) {
                memset(state, 0xA5, sizeof state);
                gc_wr32(state + GC_ESP, 0x800u); gc_wr32(guest + 0x800u, callers[i]);
                memcpy(before, state, sizeof state);
                sa2v_opt.hide_loading = enabled; real_41dc80_calls = 0;
                CHECK(__wrap_sub_41dc80(state, 0x41DC80u, guest) == guest);
                const int hidden = enabled && i < 4;
                CHECK(real_41dc80_calls == !hidden);
                gc_wr32(before + GC_ESP, 0x800u + (hidden ? 4u : 0u));
                CHECK(!memcmp(before, state, sizeof state));
            }
        /* Hybrid (2), Jast PT5 ("basically only the title-card loading screens are hidden"): the display shows in every load (menus, the frontend's
         * uses of the stage loop, the loads before an intro / event) and is hidden only while the title card object [0x1A5A284] is alive or in the
         * tail right after the stage load loop. On (1) hides all of them, Off (0) none. */
        for (int mode = 0; mode <= 2; ++mode)
            for (int card = 0; card <= 1; ++card)
                for (int tail = 0; tail <= 1; ++tail)
                    for (int in_stage = 0; in_stage <= 1; ++in_stage)
                        for (unsigned i = 0; i < sizeof callers / sizeof callers[0]; ++i) {
                            memset(state, 0xA5, sizeof state);
                            gc_wr32(state + GC_ESP, 0x800u); gc_wr32(guest + 0x800u, callers[i]);
                            gc_wr32(guest + 0x0u, 0u);
                            sa2v_opt.hide_loading = mode; test_in_stage_loop = in_stage; test_in_tail = tail; real_41dc80_calls = 0;
                            static uint8_t big[0x01A5A300]; memcpy(big + 0x800u, guest + 0x800u, 4); gc_wr32(big + 0x01A5A284u, card ? 0x01000000u : 0u);
                            CHECK(__wrap_sub_41dc80(state, 0x41DC80u, big) == big);
                            const int hidden = i < 4 && (mode == 1 || (mode == 2 && (card || tail)));
                            CHECK(real_41dc80_calls == !hidden);
                        }
        CHECK(sa2v_mainmenu_hybrid_hides(1, 0) && sa2v_mainmenu_hybrid_hides(0, 1) && !sa2v_mainmenu_hybrid_hides(0, 0));
        {   unsigned sh = 0, hd = 0; sa2v_mainmenu_hybrid_counts(&sh, &hd);
            CHECK(sh == 4u * 2u && hd == 4u * 6u); }                   /* Hybrid: 4 callers x 8 cases, shown only without card and tail (x2 stage loop) */
        test_in_stage_loop = 0; test_in_tail = 0;
        sa2v_opt.hide_loading = 0;
    }
    /* "LOADING shown" diagnostic by burst: a second load in the same game mode (main menu and stage select are both mode 14) gets
     * its own line; draws of one burst (both sprites, every frame) do not; a mode change starts a burst at once */
    {
        extern void (*sa2v_d3d9_diag_log)(const char *);
        sa2v_d3d9_diag_log = test_diag_capture; diag_lines = 0;
        sa2v_opt.hide_loading = 2;
        CHECK(sa2v_mainmenu_loading_shown(0x428208u, 14u, 1000000u) == 1);
        CHECK(sa2v_mainmenu_loading_shown(0x4282FDu, 14u, 1000100u) == 0);
        CHECK(sa2v_mainmenu_loading_shown(0x428208u, 14u, 1016000u) == 0);
        CHECK(sa2v_mainmenu_loading_shown(0x428208u, 14u, 3000000u) == 1);   /* 2 s later, same mode: a new load */
        CHECK(sa2v_mainmenu_loading_shown(0x428208u, 4u, 3010000u) == 1);    /* stage load mode */
        CHECK(diag_lines == 3);
        CHECK(strstr(diag_last, "burst 3: caller 00428208, hide_loading 2, game mode 4, stage loop 0") != NULL);
        CHECK(strstr(diag_last, "(previous burst 1 sprites)") != NULL);
        for (unsigned i = 0; i < 80u; i++) sa2v_mainmenu_loading_shown(0x428208u, 5u + (i & 1u), 4000000u + i);
        CHECK(diag_lines == 64 && strstr(diag_last, "last line") != NULL);
        sa2v_d3d9_diag_log = NULL; sa2v_opt.hide_loading = 0;
    }
    /* reward UI pack lifetime (menu stutter, Jast 2026-11-05): loaded only on demand (SA2V_MM_AT_SHOP: the shop opening or a
     * notification), never at menu entry, idle or on the EXTRA panel; kept through EXTRA, Options and returns, freed only
     * when leaving the frontend bank / the switch off; at most one load per bank visit */
    {
        sa2v_mainmenu_preload p = {0};
        int touched = 0, loads = 0, frees = 0;
#define PL(at, in, en) do { const int a_ = sa2v_mainmenu_preload_step(&p, (at), (in), touched, (en)); \
            if (a_ == SA2V_MM_PL_LOAD) { CHECK(!touched); touched = 1; loads++; } \
            if (a_ == SA2V_MM_PL_FREE) { CHECK(touched); touched = 0; frees++; } } while (0)
        for (int f = 0; f < 10; ++f) PL(SA2V_MM_AT_BUSY, 0, 1);               /* entering the menu: no load */
        for (int f = 0; f < 10 * SA2V_MAINMENU_PRELOAD_QUIET; ++f) PL(SA2V_MM_AT_TOP, 0, 1);
        PL(SA2V_MM_AT_EXTRA, 0, 1); PL(SA2V_MM_AT_EXTRA, 0, 1); PL(SA2V_MM_AT_OPTIONS, 0, 1);
        CHECK(loads == 0 && !touched);                                        /* idle, EXTRA and Options never warm it */
        PL(SA2V_MM_AT_SHOP, 0x20u, 1);
        CHECK(loads == 1 && touched);                                         /* the shop opening loads it */
        PL(SA2V_MM_AT_SHOP, 0, 1); PL(SA2V_MM_AT_SHOP, 0, 1);
        CHECK(loads == 1);                                                    /* once */
        for (int f = 0; f < 200; ++f) PL(SA2V_MM_AT_TOP, f & 1 ? 0x10u : 0u, 1);
        PL(SA2V_MM_AT_EXTRA, 0, 1); PL(SA2V_MM_AT_BUSY, 0, 1); PL(SA2V_MM_AT_TOP, 0x04u, 1);
        for (int k = 0; k < 5; ++k) { PL(SA2V_MM_AT_EXTRA, 0, 1); PL(SA2V_MM_AT_TOP, 0, 1); PL(SA2V_MM_AT_SHOP, 0, 1); }
        CHECK(loads == 1 && frees == 0);                                      /* EXTRA/shop in and out: no reload, no free */
        PL(SA2V_MM_AT_OPTIONS, 0, 1);
        CHECK(frees == 0 && touched);                                        /* Options returns within the same bank */
        PL(SA2V_MM_AT_OUT, 0, 1);
        CHECK(frees == 1 && !touched);                                        /* leaving the frontend bank frees */
        for (int f = 0; f < 3 * SA2V_MAINMENU_PRELOAD_QUIET; ++f) PL(SA2V_MM_AT_OUT, 0, 1);
        PL(SA2V_MM_AT_SHOP, 0, 0);
        CHECK(loads == 1);                                                    /* switch off: never */
        PL(SA2V_MM_AT_SHOP, 0, 1);
        CHECK(loads == 2);
        PL(SA2V_MM_AT_TOP, 0, 0);
        CHECK(frees == 2 && !touched);                                        /* switched off while loaded: freed */
#undef PL
    }
    /* Warm before interactive File Select, retain until main, and release
     * before a same-call bank reset (cancel/title) even before a frame hook. */
    {
        uint8_t state[8192] = {0}, saved[4096];
        uint8_t *g = calloc(1, 0x03000000u);
        CHECK(g != NULL); if (!g) return 1;
        {   /* Original File Select stage-label map: zero unsupported entries
             * incorrectly become sprite 33 (Tails) in English. Real labels,
             * absent markers, neighboring data and save metadata must survive. */
            static const int32_t stock[60] = {
                -1,-1,-1,45,65,46,67,48,64,43,44,57,63,41,60,-1,42,47,58,-1,
                -1,59,55,50,53,52,61,62,51,-1,56,72,54,-1,71,71,71,71,71,-1,
                70,-1,-1,69,68,-1,0,0,0,0,0,0,0,0,0,0,0,0,0,0
            };
            const uint32_t map = 0x008A0470u;
            for (unsigned i = 0; i < 60; ++i) gc_wr32(g + map + i * 4u, (uint32_t)stock[i]);
            gc_wr32(g + map - 4u, 0x12345678u); gc_wr32(g + map + 60u * 4u, 0u);
            gc_wr32(g + 0x01D1BD5Cu, 0x00000034u); /* last-stage 52, character Sonic */
            CHECK(gc_rd32(g + map + 52u * 4u) + 33u == 33u); /* reproduces wrong portrait lookup */
            CHECK(sa2v_mainmenu_fix_file_stage_labels(g) == 14u);
            for (unsigned i = 0; i < 60; ++i)
                CHECK(gc_rd32(g + map + i * 4u) == (i >= 46 ? UINT32_MAX : (uint32_t)stock[i]));
            CHECK(gc_rd32(g + map - 4u) == 0x12345678u && gc_rd32(g + map + 60u * 4u) == 0u);
            CHECK(gc_rd32(g + 0x01D1BD5Cu) == 0x00000034u);
            CHECK(sa2v_mainmenu_fix_file_stage_labels(g) == 0u); /* idempotent */
            gc_wr32(g + map + 52u * 4u, 94u); /* preserve a supplied real/custom label */
            gc_wr32(g + map + 53u * 4u, 0u);  /* constructor must patch before File Select */
        }
        gc_wr32(state + GC_ESP, 0x900u); memcpy(saved, state, sizeof saved);
        sa2v_opt.emblem_shop = 1;
        gc_wr32(g + 0x174B040u, 13); gc_wr32(g + 0x01D7BB10u, 9);
        CHECK(__wrap_sub_666600(state, 0x666600u, g) == g);
        CHECK(gc_rd32(g + 0x008A0470u + 52u * 4u) == 94u);
        CHECK((int32_t)gc_rd32(g + 0x008A0470u + 53u * 4u) < 0);
        CHECK(ctor_calls == 1 && preload_calls == 0 && release_calls == 0);   /* no warm-up at menu entry */
        CHECK(!memcmp(state, saved, sizeof saved));
        sa2v_mainmenu_leave_check(state, g); CHECK(release_calls == 0);
        sa2v_mainmenu_shop_pack_ensure(state, g); CHECK(preload_calls == 1);  /* the shop opening loads it, once */
        sa2v_mainmenu_shop_pack_ensure(state, g); CHECK(preload_calls == 1);
        CHECK(!memcmp(state, saved, sizeof saved));
        gc_wr32(g + 0x174B040u, 14);
        sa2v_mainmenu_leave_check(state, g); CHECK(release_calls == 0);
        gc_wr32(g + 0x01D7BB10u, 0);
        sa2v_mainmenu_leave_check(state, g); CHECK(release_calls == 0);
        gc_wr32(g + 0x01D7BB10u, 1);
        sa2v_mainmenu_leave_check(state, g); CHECK(release_calls == 0);
        __wrap_sub_666600(state, 0x666600u, g); CHECK(preload_calls == 1);
        /* Repeated title return through BOTH original-handler branches must
         * retain the same textures. No quiet30 reload when main resumes. */
        for (int interactive = 0; interactive <= 1; ++interactive) {
            gc_wr32(g + 0x01D7BB10u, 1); gc_wr32(g + 0x01D7BB14u, interactive ? 2 : 1);
            gc_wr32(g + 0x00C77F14u, 0x00900000u); g[0x00900024u] = 4;
            real_menu_after = 0;
            CHECK(__wrap_sub_664ec0(state, 0x664ec0u, g) == g);
            real_menu_after = -1;
            sa2v_mainmenu_leave_check(state, g); CHECK(release_calls == 0);
            gc_wr32(g + 0x01D7BB10u, 1); gc_wr32(g + 0x01D7BB14u, 2);
            for (int f = 0; f <= SA2V_MAINMENU_PRELOAD_QUIET; ++f) __wrap_sub_664ec0(state, 0x664ec0u, g);
            CHECK(preload_calls == 1 && release_calls == 0);
        }
        gc_wr32(g + 0x174B040u, 4); /* stage entry, stale main-menu id */
        sa2v_mainmenu_leave_check(state, g); CHECK(release_calls == 1);
        sa2v_mainmenu_leave_check(state, g); CHECK(release_calls == 1);
        for (int menu = 0; menu <= 9; menu += 9) {
            gc_wr32(g + 0x174B040u, 13); gc_wr32(g + 0x01D7BB10u, menu);
            __wrap_sub_666600(state, 0x666600u, g);
            sa2v_mainmenu_shop_pack_ensure(state, g);
            const int before = release_calls;
            CHECK(__wrap_sub_42f990(state, 0x42f990u, g) == g);
            CHECK(release_calls == before + 1 && release_at_reset == release_calls);
            CHECK(!memcmp(state, saved, sizeof saved));
            CHECK(gc_rd32(state + GC_ESP) == 0x900u);
            sa2v_mainmenu_leave_check(state, g); CHECK(release_calls == before + 1);
        }
        CHECK(reset_calls == 2 && preload_calls == 3);
        sa2v_opt.emblem_shop = 0;
        __wrap_sub_666600(state, 0x666600u, g); CHECK(preload_calls == 3);
        CHECK(ctor_calls == 5);
        free(g);
    }
    /* ---- direct Chao World picker: the CHAO WORLD confirm opens it (no input walk); while open it owns the buttons */
    {
        static uint8_t st[8192]; uint8_t *g = calloc(1, 0x03000000u); CHECK(g != NULL); if (!g) return 1;
        gc_wr32(st + GC_ESP, 0x900u);
        sa2v_opt.emblem_shop = 1; sa2v_opt.cw_direct = 1; sa2v_opt.charsel = 1; sa2v_cwentry_direct = 1;
        gc_wr32(g + 0x01D7BB10u, 1); gc_wr32(g + 0x01D7BB14u, 2); gc_wr32(g + 0x00C77F14u, 0x00900000u);
        g[0x00900024u] = 2;                                        /* cursor on CHAO WORLD */
        gc_wr32(g + 0x01DEFAB0u, 0x04u);                           /* Cross */
        sa2v_cwentry_cancel();
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_open_calls == 1 && cwm_is_open && sa2v_cwentry_state() == SA2V_CWE_IDLE);   /* no walk */
        gc_wr32(g + 0x01DEFAB0u, 0x20u);                           /* DOWN while the picker is open */
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_frame_calls == 1 && cwm_last_down == 0x20u && gc_rd32(g + 0x01DEFAB0u) == 0 && g[0x00900024u] == 2);   /* menu cursor frozen, input zeroed */
        cwm_next_act = SA2V_CWE_ACT_CLOSE; gc_wr32(g + 0x01DEFAB0u, 0x02u);
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(!cwm_is_open && sa2v_cwentry_state() == SA2V_CWE_IDLE);                         /* B: back on the main menu */
        /* START (X on a character): the handler must return EAX = 1 (the stock action's result; the mode-14 caller leaves the menu on it)
         * without running the real handler, which would return 0 and leave the player in the menu (Jast's hand test 2026-11-04) */
        gc_wr32(g + 0x01D7BB14u, 2); cwm_is_open = 1; cwm_next_act = SA2V_CWE_ACT_START; gc_wr32(g + 0x01DEFAB0u, 0x04u);
        gc_wr32(st + GC_EAX, 0xDEADu);
        { const int before = real_664_calls;
          __wrap_sub_664ec0(st, 0x664ec0u, g);
          CHECK(gc_rd32(st + GC_EAX) == 1u && real_664_calls == before && gc_rd32(g + 0x01DEFAB0u) == 0); }
        /* while the picker is open the main menu's rows and plates are not drawn behind it */
        cwm_is_open = 1;
        { const int r1 = real_6687_calls, r2 = real_66c7_calls;
          __wrap_sub_6687a0(st, 0x6687a0u, g); __wrap_sub_66c7e0(st, 0x66c7e0u, g);
          CHECK(real_6687_calls == r1 && real_66c7_calls == r2);
          cwm_is_open = 0;
          __wrap_sub_66c7e0(st, 0x66c7e0u, g); CHECK(real_66c7_calls == r2 + 1);
          /* cw_veil_hold: open, but the capture is not in yet: rows and overlay still drawn (the veil must blur the menu, not a black frame) */
          cwm_is_open = 1; cwm_veil_hold = 1;
          const int r3 = real_6687_calls, r4 = real_66c7_calls;
          __wrap_sub_6687a0(st, 0x6687a0u, g); __wrap_sub_66c7e0(st, 0x66c7e0u, g);
          CHECK(real_6687_calls == r3 + 1 && real_66c7_calls == r4 + 1);
          cwm_veil_hold = 0; cwm_is_open = 0; }
        cwm_is_open = 1; gc_wr32(g + 0x01D7BB14u, 16u);            /* the menu changed under the picker */
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(!cwm_is_open && cwm_close_calls >= 1);
        /* switch off or the picker cannot open: the old walk starts */
        gc_wr32(g + 0x01D7BB14u, 2); g[0x00900024u] = 2; gc_wr32(g + 0x01DEFAB0u, 0x04u); sa2v_opt.cw_direct = 0;
        const int opens = cwm_open_calls;
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_open_calls == opens && sa2v_cwentry_state() == SA2V_CWE_MAIN);
        sa2v_cwentry_cancel(); sa2v_opt.cw_direct = 1; cwm_open_result = 0; gc_wr32(g + 0x01DEFAB0u, 0x04u);
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_open_calls == opens + 1 && sa2v_cwentry_state() == SA2V_CWE_MAIN);
        sa2v_cwentry_cancel(); sa2v_opt.emblem_shop = 0; free(g);
    }
    /* ---- pt121 item 2: back in the 1P list after the Stage Select with the picker resident but its borrowed StageMap freed: loaded back once there */
    {
        static uint8_t st[8192]; uint8_t *g = calloc(1, 0x03000000u); CHECK(g != NULL); if (!g) return 1;
        gc_wr32(st + GC_ESP, 0x900u);
        sa2v_opt.cw_direct = 1; sa2v_opt.charsel = 1; sa2v_cwentry_direct = 1; sa2v_cwentry_cancel();
        gc_wr32(g + 0x0174B040u, 14u); gc_wr32(g + 0x01D7BB10u, 1u); gc_wr32(g + 0x01D7BB14u, 3u);
        cwm_resident = 1; cwm_is_open = 0; cwm_sm_missing = 1; cwm_sm_ensure_calls = 0;
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_sm_ensure_calls == 1 && !cwm_sm_missing);
        __wrap_sub_664ec0(st, 0x664ec0u, g); gc_wr32(g + 0x01D7BB14u, 4u); __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_sm_ensure_calls == 1);                                   /* once: StageMap is live again */
        cwm_sm_missing = 1; sa2v_mainmenu_cw_stagemap_back = 0; __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_sm_ensure_calls == 1);                                   /* run.cfg cw_stagemap_back=0: old behaviour */
        sa2v_mainmenu_cw_stagemap_back = 1; gc_wr32(g + 0x01D7BB14u, 2u); __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_sm_ensure_calls == 1);                                   /* not on the idle top level (the old open path stays the fallback) */
        cwm_sm_missing = 0; cwm_resident = 0; gc_wr32(g + 0x0174B040u, 0u); free(g);
    }
    CHECK(sa2v_mainmenu_cw_keep(1, 1) && sa2v_mainmenu_cw_keep(1, 15) && sa2v_mainmenu_cw_keep(1, 16));
    CHECK(!sa2v_mainmenu_cw_keep(1, 0) && !sa2v_mainmenu_cw_keep(1, 5) && sa2v_mainmenu_cw_keep(1, 3) && sa2v_mainmenu_cw_keep(1, 4) && !sa2v_mainmenu_cw_keep(0, 1) && !sa2v_mainmenu_cw_keep(2, 15));
    CHECK(sa2v_mainmenu_cw_keep(1, 9) && sa2v_mainmenu_cw_keep(1, 10));   /* pt28 R1: EXTRA list keeps the picker */
    CHECK(sa2v_mainmenu_cw_list_confirm(1, 10, 0x04u, 1) && !sa2v_mainmenu_cw_list_confirm(1, 10, 0x02u, 1));
    CHECK(sa2v_mainmenu_cw_fade_preload(1, 1, 6, 0, 1) && sa2v_mainmenu_cw_fade_preload(1, 1, 12, 0, 1));
    /* the shop-pack preload predicate accepts both earliest top-level entry substates */
    CHECK(sa2v_mainmenu_shop_fade_preload(1, 0, 0, 0, 1) && sa2v_mainmenu_shop_fade_preload(1, 0, 6, 0, 1));
    CHECK(sa2v_mainmenu_shop_fade_preload(1, 1, 0, 0, 1) && sa2v_mainmenu_shop_fade_preload(1, 1, 6, 0, 1));
    CHECK(!sa2v_mainmenu_shop_fade_preload(1, 0, 7, 0, 1) && !sa2v_mainmenu_shop_fade_preload(1, 1, 12, 0, 1) &&
          !sa2v_mainmenu_shop_fade_preload(1, 1, 0, 1, 1) && !sa2v_mainmenu_shop_fade_preload(1, 1, 0, 0, 0) &&
          !sa2v_mainmenu_shop_fade_preload(1, 15, 0, 0, 1) && !sa2v_mainmenu_shop_fade_preload(2, 1, 0, 0, 1));
    CHECK(!sa2v_mainmenu_cw_fade_preload(1, 1, 18, 0, 1) && !sa2v_mainmenu_cw_fade_preload(1, 1, 6, 1, 1) &&
          !sa2v_mainmenu_cw_fade_preload(1, 2, 6, 0, 1) && !sa2v_mainmenu_cw_fade_preload(1, 1, 6, 0, 0));
    /* ---- picker texture preload: after the quiet frames on the idle top level, freed once when anything else is current */
    {
        unsigned q = 0; int loads = 0;
        for (int f = 0; f < 200; f++) loads += sa2v_mainmenu_cw_preload_step(&q, 0, 0, 1, 1);
        CHECK(loads > 0 && q >= SA2V_MAINMENU_CW_QUIET);
        q = 0; loads = 0;
        for (unsigned f = 0; f < SA2V_MAINMENU_CW_QUIET - 1u; f++) loads += sa2v_mainmenu_cw_preload_step(&q, 0, 0, 1, 1);
        CHECK(loads == 0);
        CHECK(sa2v_mainmenu_cw_preload_step(&q, 0, 0, 1, 1) == 1);                     /* the frame it is due */
        q = 0; for (int f = 0; f < 100; f++) loads += sa2v_mainmenu_cw_preload_step(&q, 0, 0, 1, 0);
        CHECK(sa2v_mainmenu_cw_preload_step(&q, 0, 0, 1, 0) == 0);                     /* the shop pack is not loaded yet: wait */
        q = 0; for (int f = 0; f < 100; f++) (void)sa2v_mainmenu_cw_preload_step(&q, 0, 1, 1, 1);
        CHECK(q == 0 && sa2v_mainmenu_cw_preload_step(&q, 0, 1, 1, 1) == 0);           /* already resident */
        q = 0; for (int f = 0; f < 100; f++) (void)sa2v_mainmenu_cw_preload_step(&q, 0, 0, 0, 1);
        CHECK(sa2v_mainmenu_cw_preload_step(&q, 0, 0, 0, 1) == 0 && q == 0);           /* switched off */
        q = 40; (void)sa2v_mainmenu_cw_preload_step(&q, 0x04, 0, 1, 1); CHECK(q == 0);   /* a press restarts the wait */
        /* through the handler */
        static uint8_t st[8192]; uint8_t *g = calloc(1, 0x03000000u); CHECK(g != NULL); if (!g) return 1;
        gc_wr32(st + GC_ESP, 0x900u);
        sa2v_opt.emblem_shop = 1; sa2v_opt.cw_direct = 1; sa2v_opt.charsel = 1; sa2v_cwentry_direct = 1;
        cwm_resident = 0; cwm_is_open = 0; cwm_preload_calls = 0; cwm_close_calls = 0; cwm_open_calls = 0;
        gc_wr32(g + 0x01D7BB10u, 1); gc_wr32(g + 0x01D7BB14u, 2); gc_wr32(g + 0x00C77F14u, 0x00900000u);
        g[0x00900024u] = 0; gc_wr32(g + 0x01DEFAB0u, 0);
        for (int f = 0; f < 100; f++) __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_preload_calls == 0 && !cwm_resident);                                /* hand test 8: no 0.37 s load while the cursor rests on another row */
        g[0x00900024u] = 2;
        for (int f = 0; f < 100; f++) __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_preload_calls == 1 && cwm_resident);                                 /* loaded once, after the idle frames */
        for (int f = 0; f < 100; f++) __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_preload_calls == 1 && cwm_resident);                                 /* never loaded twice */
        cwm_resident = 1; cwm_close_calls = 0;
        gc_wr32(g + 0x01D7BB14u, 4);                                                   /* the 1P list: not the idle top level */
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_close_calls == 0 && cwm_resident);                                   /* M2: kept in the 1P list (a main menu <-> list round trip reloads nothing) */
        gc_wr32(g + 0x01DEFAB0u, 0x04u);                                               /* A on a list item: released BEFORE the stock handler (the stage select loads StageMap) */
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_close_calls == 1 && !cwm_resident);
        gc_wr32(g + 0x01DEFAB0u, 0);
        cwm_preload_calls = 0; gc_wr32(g + 0x0174B040u, 14);
        for (int f = 0; f < 40; f++) __wrap_sub_664ec0(st, 0x664ec0u, g);              /* back in the idle list (after the stage select): reloaded there, once */
        CHECK(cwm_preload_calls == 1 && cwm_resident);
        gc_wr32(g + 0x01D7BB14u, 5);                                                   /* the stage select itself (sub 5): not kept */
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_close_calls == 2 && !cwm_resident);
        sa2v_opt.emblem_shop = 0; free(g);
    }
    /* ---- Chao World exit flash (rel60 playtest-1113i 1648.645): the main menu's entry tick (mode 14, menu 1 sub 0, fade 0) must not
     * release the picker the constructor preloaded and load it again in the same tick (with < 12 MB CDRAM free that was a real 272 ms
     * stageMap load at fade 0). cw_entry_keep=0 reproduces the old round trip. */
    {
        CHECK(sa2v_mainmenu_cw_entry_hold(14, 1, 0, 0, 1, 0, 1) && sa2v_mainmenu_cw_entry_hold(14, 1, 0, 12, 1, 0, 1));
        CHECK(!sa2v_mainmenu_cw_entry_hold(14, 1, 0, 13, 1, 0, 1) && !sa2v_mainmenu_cw_entry_hold(14, 1, 0, -6, 1, 0, 1));   /* not the entry fade */
        CHECK(!sa2v_mainmenu_cw_entry_hold(14, 1, 5, 0, 1, 0, 1) && !sa2v_mainmenu_cw_entry_hold(14, 0, 0, 0, 1, 0, 1));    /* stage select / title */
        CHECK(!sa2v_mainmenu_cw_entry_hold(4, 1, 0, 0, 1, 0, 1) && !sa2v_mainmenu_cw_entry_hold(14, 1, 0, 0, 0, 0, 1));     /* left the frontend / not resident */
        CHECK(!sa2v_mainmenu_cw_entry_hold(14, 1, 0, 0, 1, 1, 1) && !sa2v_mainmenu_cw_entry_hold(14, 1, 0, 0, 1, 0, 0));    /* open / switched off */
        sa2v_mainmenu_cw_entry_keep = 0; CHECK(!sa2v_mainmenu_cw_entry_hold(14, 1, 0, 0, 1, 0, 1)); sa2v_mainmenu_cw_entry_keep = 1;
        extern void (*sa2v_d3d9_diag_log)(const char *);
        static uint8_t st[8192]; uint8_t *g = calloc(1, 0x03000000u); CHECK(g != NULL); if (!g) return 1;
        gc_wr32(st + GC_ESP, 0x900u);
        sa2v_mainmenu_set_cw_row(1);
        sa2v_opt.emblem_shop = 1; sa2v_opt.cw_direct = 1; sa2v_opt.charsel = 1; sa2v_cwentry_direct = 1; sa2v_cwentry_cancel();   /* emblem_shop = the CHAO WORLD row (sync_cw) */
        gc_wr32(g + 0x0174B040u, 14); gc_wr32(g + 0x00C77F14u, 0x00900000u); g[0x00900024u] = 0; gc_wr32(g + 0x01DEFAB0u, 0);
        sa2v_mainmenu_shop_pack_ensure(st, g);                                         /* the shop pack is resident too (the constructor loads it first) */
        for (int keep = 1; keep >= 0; keep--) {
            sa2v_mainmenu_cw_entry_keep = keep;
            cwm_resident = 1; cwm_is_open = 0; cwm_close_calls = 0; cwm_preload_calls = 0;
            gc_wr32(g + 0x01D7BB10u, 1); gc_wr32(g + 0x01D7BB14u, 0); gc_wr32(g + 0x01A3D670u, 0);   /* entry tick: rows at fade 0 */
            sa2v_d3d9_diag_log = test_diag_capture; diag_lines = 0; diag_keep = 0;
            __wrap_sub_664ec0(st, 0x664ec0u, g);
            sa2v_d3d9_diag_log = NULL;
            if (keep) CHECK(cwm_close_calls == 0 && cwm_preload_calls == 0 && cwm_resident &&
                            diag_keep == 1 && strstr(diag_keep_line, "MENUKEEP Chao World picker kept on the main-menu entry 1 (menu 1 sub 0 fade 0") != NULL);
            else CHECK(cwm_close_calls == 1 && cwm_preload_calls == 1 && cwm_resident && diag_keep == 0);   /* the old round trip */
        }
        sa2v_mainmenu_cw_entry_keep = 1;
        /* not the entry tick: the old rules stand (sub 0 at fade 30 releases; the stage select sub 5 releases) */
        cwm_resident = 1; cwm_close_calls = 0; cwm_preload_calls = 0; gc_wr32(g + 0x01A3D670u, 30);
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_close_calls == 1 && !cwm_resident && cwm_preload_calls == 0);
        cwm_resident = 1; cwm_close_calls = 0; gc_wr32(g + 0x01D7BB14u, 5); gc_wr32(g + 0x01A3D670u, 0);
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_close_calls == 1 && !cwm_resident);
        /* not resident on the entry tick (first boot): the fade-in preload still loads it */
        cwm_resident = 0; cwm_close_calls = 0; cwm_preload_calls = 0; gc_wr32(g + 0x01D7BB14u, 0);
        __wrap_sub_664ec0(st, 0x664ec0u, g);
        CHECK(cwm_preload_calls == 1 && cwm_resident && cwm_close_calls == 0);
        cwm_resident = 0; sa2v_opt.emblem_shop = 0; free(g);
    }
    /* ---- EXIT row (game row 5 in the CHAO WORLD layout): the row loop 0x6695C0 halves row 5's colour with the Battle DLC owned;
     * the wrapper restores it. Exact, row 5 only, and not when every row is dimmed or row 5 is not EXIT. */
    {
        static uint8_t st[8192]; uint8_t *g = calloc(1, 0x03000000u); CHECK(g != NULL); if (!g) return 1;
        const float full = 0.7345679f, half = (float)((double)full * 0.5);   /* the caller's fmull 0x904E98 + fstps */
        uint32_t fb, hb; memcpy(&fb, &full, 4); memcpy(&hb, &half, 4);
        #define DRAW_ROW(row, arg1) do { gc_wr32(st + GC_ESP, 0x900u); gc_wr32(g + 0x900u, 0x006696C7u); gc_wr32(g + 0x904u, (arg1)); \
                                         gc_wr32(st + GC_ECX, (uint32_t)(row)); __wrap_sub_6687a0(st, 0x6687a0u, g); } while (0)
        sa2v_opt.emblem_shop = 1;
        gc_wr32(g + 0x01D7BB10u, 1); gc_wr32(g + 0x01D7BB14u, 2);
        gc_wr32(g + 0x01A556F8u, 1);
        DRAW_ROW(5, hb); CHECK(gc_rd32(g + 0x904u) == fb);                        /* the same bits every other row gets */
        DRAW_ROW(4, fb); CHECK(gc_rd32(g + 0x904u) == fb);                        /* OPTIONS: not touched */
        DRAW_ROW(4, hb); CHECK(gc_rd32(g + 0x904u) == hb);
        gc_wr32(g + 0x01AEE2F0u, 1);
        DRAW_ROW(5, hb); CHECK(gc_rd32(g + 0x904u) == hb);                        /* every row dimmed: EXIT like the others */
        gc_wr32(g + 0x01AEE2F0u, 0); gc_wr32(g + 0x01A556F8u, 0);
        DRAW_ROW(5, fb); CHECK(gc_rd32(g + 0x904u) == fb);                        /* no DLC: stock does not halve, nor do we double */
        CHECK(sa2v_mainmenu_row_undim(5, 1, 0) == 1 && sa2v_mainmenu_row_undim(2, 1, 0) == 0 && sa2v_mainmenu_row_undim(5, 1, 1) == 0);
        sa2v_opt.emblem_shop = 0;
        { const int r0 = real_6687_calls; gc_wr32(g + 0x01A556F8u, 1); DRAW_ROW(5, hb); CHECK(real_6687_calls == r0); }   /* no CHAO WORLD row: row 5 is hidden */
        CHECK(sa2v_mainmenu_row_undim(5, 1, 0) == 0);
        free(g);
        #undef DRAW_ROW
    }
    /* ---- pure parts of the direct path (sa2v_cwentry.c) */
    CHECK(SA2V_CWE_NPICKS == 10 && sa2v_cwe_picks[0] == 0 && sa2v_cwe_picks[1] == 2 && sa2v_cwe_picks[4] == 3 && sa2v_cwe_picks[6] == 0x40);
    CHECK(sa2v_cwe_action(2) == SA2V_CWE_ACT_START && sa2v_cwe_action(3) == SA2V_CWE_ACT_CLOSE &&
          sa2v_cwe_action(0) == SA2V_CWE_ACT_NONE && sa2v_cwe_action(1) == SA2V_CWE_ACT_NONE && sa2v_cwe_action(4) == SA2V_CWE_ACT_NONE);   /* refused stays open */
    CHECK(sa2v_cwe_base_char(3) == 3 && sa2v_cwe_base_char(5 | 0x40) == 5 && sa2v_cwe_base_char(6) == -1 && sa2v_cwe_base_char(2 | 0x40) == -1);
    {
        sa2v_cwe_write_t w[SA2V_CWE_PLAN_MAX];
        CHECK(sa2v_cwe_start_plan(7, 0, 0, w) == 0);                                  /* not offered */
        int n = sa2v_cwe_start_plan(1 | 0x40, 0x0013u, 1u, w);
        CHECK(n > 0 && n <= SA2V_CWE_PLAN_MAX);
        uint32_t v90 = 0, ch = 99, prev = 0, nxt = 0, net = 99; int next_last = 0;
        for (int i = 0; i < n; i++) {
            if (w[i].addr == 0x01934B70u) { v90 = w[i].value; CHECK(w[i].size == 2); }
            if (w[i].addr == 0x01934B80u) { ch = w[i].value; CHECK(w[i].size == 4); }
            if (w[i].addr == 0x01934B84u) prev = w[i].value;
            if (w[i].addr == 0x01748B94u) net = w[i].value;
            if (w[i].addr == 0x0174B044u) { nxt = w[i].value; next_last = i == n - 1; }
        }
        CHECK(v90 == 90 && ch == 1 && prev == 0x13 && nxt == 4 && next_last && net == 0);   /* Metal Sonic: base 1, level 90, next mode StartLevel last */
        n = sa2v_cwe_start_plan(0, 5, 0, w);
        for (int i = 0; i < n; i++) CHECK(w[i].addr != 0x01748B94u);                  /* flag untouched unless it was 1 */
    }
    /* ---- M2: the picker stays resident through the 1P list, is released on a CONFIRM in it, and is reloaded in the idle list */
    {
        CHECK(sa2v_mainmenu_cw_list_confirm(1, 4, 0x04u, 1) && sa2v_mainmenu_cw_list_confirm(1, 4, 0x08u, 1) && !sa2v_mainmenu_cw_list_confirm(1, 4, 0x02u, 1));   /* A / START yes, B (back) no */
        CHECK(!sa2v_mainmenu_cw_list_confirm(1, 4, 0x04u, 0) && !sa2v_mainmenu_cw_list_confirm(1, 2, 0x04u, 1) && !sa2v_mainmenu_cw_list_confirm(0, 4, 0x04u, 1));
        unsigned q = 0; int fired = -1;
        for (unsigned i = 1; i <= 40 && fired < 0; i++) if (sa2v_mainmenu_cw_list_step(&q, 0, 0, 1)) fired = (int)i;
        CHECK(fired == SA2V_MAINMENU_CW_LIST_QUIET);                              /* after 30 idle ticks */
        q = 0; for (int i = 0; i < 20; i++) sa2v_mainmenu_cw_list_step(&q, 0, 0, 1);
        CHECK(!sa2v_mainmenu_cw_list_step(&q, 0x10u, 0, 1) && q == 0);           /* an input restarts the count */
        CHECK(!sa2v_mainmenu_cw_list_step(&q, 0, 1, 1) && !sa2v_mainmenu_cw_list_step(&q, 0, 0, 0));   /* resident or disabled: never */
    }
    /* ---- M2 lever 2: with the picker's own StageMap (cw_private_tl) nothing in menu 1 releases it and a list confirm releases nothing */
    {
        sa2v_mainmenu_cw_private = 1;
        CHECK(sa2v_mainmenu_cw_keep(1, 0) && sa2v_mainmenu_cw_keep(1, 5) && sa2v_mainmenu_cw_keep(1, 12) && !sa2v_mainmenu_cw_keep(0, 1) && !sa2v_mainmenu_cw_keep(2, 1));
        CHECK(!sa2v_mainmenu_cw_list_confirm(1, 4, 0x04u, 1));
        sa2v_mainmenu_cw_private = 0;
        CHECK(sa2v_mainmenu_cw_list_confirm(1, 4, 0x04u, 1) && !sa2v_mainmenu_cw_keep(1, 5));
    }
    /* ---- N2: seven top-level rows with the reward UI under CHAO WORLD (mainmenu_shop_row=1) */
    {
        sa2v_mainmenu_set_cw_row(1);
        CHECK(!sa2v_mainmenu_top7() && sa2v_mainmenu_last_row() == 5);                 /* default off: the six-row layout, unchanged */
        sa2v_mainmenu_shop_top = 1;
        CHECK(sa2v_mainmenu_top7() && sa2v_mainmenu_last_row() == 6);
        CHECK(sa2v_mainmenu_row_is_cw(2) && !sa2v_mainmenu_row_is_cw(3) && sa2v_mainmenu_row_is_shop(3) && !sa2v_mainmenu_row_is_shop(2) && !sa2v_mainmenu_row_is_shop(4));
        CHECK(sa2v_mainmenu_row_context(3) == 0 && sa2v_mainmenu_row_context(4) == 1 && sa2v_mainmenu_row_context(5) == 2 && sa2v_mainmenu_row_context(6) == 0);
        CHECK(sa2v_mainmenu_visible_slot(6) == 6 && sa2v_mainmenu_visible_slot(7) == -1);
        uint32_t ids[2];
        sa2v_mainmenu_row_art(3, ids); CHECK(ids[0] == 74u && ids[1] == 84u);           /* the reward UI label pair */
        sa2v_mainmenu_row_art(4, ids); CHECK(ids[0] == 2u && ids[1] == 8u);             /* EXTRA */
        sa2v_mainmenu_row_art(5, ids); CHECK(ids[0] == 3u && ids[1] == 9u);             /* OPTIONS */
        sa2v_mainmenu_row_art(6, ids); CHECK(ids[0] == 81u && ids[1] == 91u);           /* EXIT */
        CHECK(sa2v_mainmenu_action_target(4) == 0x0066519Eu && sa2v_mainmenu_action_target(5) == 0x0066519Eu && sa2v_mainmenu_action_target(6) == 0x00665213u);
        CHECK(sa2v_mainmenu_top_description_id(3) == 5u && sa2v_mainmenu_top_description_id(4) == 7u && sa2v_mainmenu_top_description_id(5) == 4u &&
              sa2v_mainmenu_top_description_id(6) == 6u && sa2v_mainmenu_top_description_id(2) == 2u && sa2v_mainmenu_top_description_id(0) == 0u);
        CHECK(sa2v_mainmenu_skip_row(5, 1) == 5 && sa2v_mainmenu_skip_row(6, 1) == 6 && sa2v_mainmenu_skip_row(7, 1) == 6);   /* nothing is skipped; the stock skip is switched off */
        CHECK(sa2v_mainmenu_row_undim(5, 1u, 0u) == 1 && sa2v_mainmenu_row_undim(5, 0u, 0u) == 0 && sa2v_mainmenu_row_undim(5, 1u, 1u) == 0 && sa2v_mainmenu_row_undim(4, 1u, 0u) == 0);
        CHECK(sa2v_mainmenu_shop_top_confirm(3, 0x04u) == 1 && sa2v_mainmenu_shop_top_confirm(3, 0x04u | 0x10u) == 0 && sa2v_mainmenu_shop_top_confirm(4, 0x04u) == 0);
        CHECK(sa2v_mainmenu_cw_confirm(2, 0x04u) == 1 && sa2v_mainmenu_cw_confirm(3, 0x04u) == 0);
        sa2v_mainmenu_shop_top = 0;                                                      /* off again: the six-row layout as before (EXIT on row 5) */
        CHECK(!sa2v_mainmenu_top7() && sa2v_mainmenu_last_row() == 5 && sa2v_mainmenu_skip_row(6, 1) == 5);
        sa2v_mainmenu_row_art(3, ids); CHECK(ids[0] == 2u && ids[1] == 8u);
        CHECK(!sa2v_mainmenu_row_is_shop(3) && sa2v_mainmenu_top_description_id(5) == 6u);
        sa2v_mainmenu_set_cw_row(0);
    }
    /* ---- texcache shared GBIX slots (2026-11-13): fileSelect_e soundtest_songname and stageMap stg_stagename share GBIX 0x7A120B, so
     * the game's loader puts both lists' entry on ONE texture slot (count 1). A real free of one list must not destroy the slot the
     * other still uses (Stage Select stage name drawn as a cyan bar after "texcache flush (low CDRAM)"). */
    {
        uint8_t *g = calloc(1, 0x03000000u); CHECK(g != NULL); if (!g) return 1;
        const int resident_was = sa2v_menu_resident; sa2v_menu_resident = 1;
        const uint32_t FS = 0x01000000u, SM = 0x01001000u, OT = 0x01002000u, SLOT = 0x02000040u;
        /* NJS_TEXLIST { NJS_TEXNAME *textures; Uint32 nbTexture }, NJS_TEXNAME { name, attr, texaddr } (12 bytes) */
        #define TL(l, n) do { gc_wr32(g + (l), (l) + 0x100u); gc_wr32(g + (l) + 4u, (n)); } while (0)
        #define TA(l, k) (g + (l) + 0x100u + 12u * (k) + 8u)
        TL(FS, 3); gc_wr32(TA(FS, 0), 0x02000000u); gc_wr32(TA(FS, 1), SLOT); gc_wr32(TA(FS, 2), 0x02000080u);
        TL(SM, 2); gc_wr32(TA(SM, 0), 0x020000C0u); gc_wr32(TA(SM, 1), SLOT);
        TL(OT, 1); gc_wr32(TA(OT, 0), SLOT);
        gc_wr32(g + 0x0174B040u, 14u);
        sa2v_texcache_loaded(g, "fileSelect_e", FS, 1u);
        sa2v_texcache_loaded(g, "stageMap", SM, 1u);
        CHECK(sa2v_texcache_free_park(g, FS) == 1);                       /* frontend: parked, nothing changes */
        CHECK(gc_rd32(TA(FS, 1)) == SLOT && gc_rd32(TA(SM, 1)) == SLOT);
        CHECK(sa2v_texcache_free_park(g, OT) == 0);                       /* a list we do not cache sharing the slot: slot kept for the cached ones */
        CHECK(gc_rd32(TA(OT, 0)) == 0u);
        sa2v_texcache_loaded(g, "fileSelect_e", FS, 1u);                 /* as tc_flush does: the parked list becomes "loaded" so the wrapped free is real */
        gc_wr32(g + 0x0174B040u, 9u);                                     /* leaving the frontend: real frees */
        CHECK(sa2v_texcache_free_park(g, FS) == 0);                       /* fileSelect_e freed for real: the shared slot stays with stageMap */
        CHECK(gc_rd32(TA(FS, 1)) == 0u && gc_rd32(TA(FS, 0)) == 0x02000000u && gc_rd32(TA(FS, 2)) == 0x02000080u);
        CHECK(gc_rd32(TA(SM, 1)) == SLOT);
        CHECK(sa2v_texcache_free_park(g, SM) == 0);                       /* the last user frees it for real */
        CHECK(gc_rd32(TA(SM, 1)) == SLOT && gc_rd32(TA(SM, 0)) == 0x020000C0u);
        /* texcache_noshare=1: the old behaviour (nothing detached) */
        gc_wr32(g + 0x0174B040u, 14u);
        gc_wr32(TA(FS, 1), SLOT);
        sa2v_texcache_loaded(g, "fileSelect_e", FS, 1u); sa2v_texcache_loaded(g, "stageMap", SM, 1u);
        sa2v_texcache_noshare = 1;
        gc_wr32(g + 0x0174B040u, 9u);
        CHECK(sa2v_texcache_free_park(g, FS) == 0 && gc_rd32(TA(FS, 1)) == SLOT);
        CHECK(sa2v_texcache_free_park(g, SM) == 0 && gc_rd32(TA(SM, 1)) == SLOT);
        sa2v_texcache_noshare = 0;
        CHECK(sa2v_texcache_detach_shared(g, 0u) == 0u && sa2v_texcache_detach_shared(g, FS) == 0u);   /* bad pointer / nothing cached */
        #undef TL
        #undef TA
        sa2v_menu_resident = resident_was; free(g);
    }
    test_pt5_menuback(&checks, &failed);
    test_pt5b_menuback(&checks, &failed);
    test_final_menuret(&checks, &failed);
    printf("Main-menu compact rows: %u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
