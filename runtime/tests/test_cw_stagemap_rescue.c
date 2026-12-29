/* Tester crash 2026-11-17: the resident main-menu Chao World picker borrowed the Stage Select's StageMap (ours 0); the Stage Select
 * was then left with low CDRAM, the texture cache did not park StageMap and the game freed it (all texaddr zeroed). Opening the
 * picker drew from the freed list. Checks: a freed borrowed StageMap is reloaded as ours before the draw, a live one is not touched,
 * and a reload that fails leaves the panel undrawn (fail soft). Build: see tools/test_native_menus.sh (this file is standalone). */
#include <stdlib.h>
#include <stdio.h>
#include "../native/sa2v_charsel.c"
#include "stub_charsel_link.h"
sa2v_options_t sa2v_opt;
const char *sa2v_shop_game_dir(void) { return "/tmp/sa2v-unused-shop"; }
uint32_t sa2v_shop_played_mask(const uint8_t *g) { (void)g; return 0; }
uint32_t sa2v_menu_stagemap_tl;
void sa2v_menu_free_texlist(void *s, uint8_t *g, uint32_t tl) { (void)s; (void)g; (void)tl; }
void sa2v_menu_free_static_texlist(void *s, uint32_t tl) { (void)s; (void)tl; }
void *chs_43d630(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
uint32_t sa2v_glue_call_on(void *s, uint32_t f, unsigned n, const uint32_t *a) { (void)s; (void)f; (void)n; (void)a; return 0; }
static int loads, load_works = 1;
static void fill(uint8_t *g, uint32_t v) { const uint32_t arr = 0x00C68000u; for (uint32_t k = 0; k < 16; k++) gc_wr32(g + arr + 12u * k + 8u, v ? v + k : 0); }
void sa2v_menu_load_static_texlist(void *s, uint8_t *g, const char *name, uint32_t tl) { (void)s; (void)name; if (tl == CS_STAGEMAP_TL) { ++loads; if (load_works) fill(g, 0x04100000u); } }
int main(void) {
    uint8_t state[4096] = {0}; uint8_t *g = calloc(1, 0x02000000u);
    gc_wr32(g + CS_STAGEMAP_TL, 0x00C68000u); gc_wr32(g + CS_STAGEMAP_TL + 4u, 16);
    /* 1: borrowed and live: nothing loaded */
    fill(g, 0x04000000u); cs_sm_ours = 0;
    cs_stagemap_ensure(state, g, "test");
    if (loads || cs_sm_ours) { puts("FAIL 1: a live borrowed StageMap was reloaded"); return 1; }
    /* 2: borrowed and freed by the game (texaddr all 0): reloaded as ours, live again */
    fill(g, 0);
    if (cs_stagemap_live(g)) { puts("FAIL 2a: a freed list reads live"); return 2; }
    cs_stagemap_ensure(state, g, "test");
    if (loads != 1 || !cs_sm_ours || !cs_stagemap_live(g) || cs_sm_rescues != 1) { puts("FAIL 2: freed StageMap not rescued"); return 3; }
    /* 3: ours: never reloaded again */
    fill(g, 0); cs_stagemap_ensure(state, g, "test");
    if (loads != 1) { puts("FAIL 3: ours reloaded"); return 4; }
    /* 4: rescue load fails: list stays empty, so the frame path must not draw */
    cs_sm_ours = 0; load_works = 0; fill(g, 0);
    cs_stagemap_ensure(state, g, "test");
    if (loads != 2 || cs_stagemap_live(g) || !cs_sm_ours) { puts("FAIL 4: failed rescue"); return 5; }
    if (!strstr(sa2v_charsel_msg, "STILL EMPTY")) { printf("FAIL 4b: log '%s'\n", sa2v_charsel_msg); return 6; }
    free(g);
    puts("StageMap rescue: borrowed+live untouched, borrowed+freed reloaded as ours, ours not reloaded, failed reload reported");
    return 0;
}
