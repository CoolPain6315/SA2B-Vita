/* test_somersault.c: Somersault Colour (native/sa2v_somersault.c) on a synthetic guest image: colour per character, pak load / free, texture swaps only
 * during the real draw, the ring's private texlist, the pickup. make -C runtime test-somersault */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "sa2v_guestcall.h"
#include "sa2v_menu.h"
#include "sa2v_options.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
sa2v_options_t sa2v_opt;
static uint8_t *g, st[4096];
static int n_load, n_free, n_forget, n_real; static char pak_seen[300];
enum { OUR_TL = 0x5000000, OUR_ARR = 0x5000100, CO2 = 0x5001000, TASK = 0x5002000, DATA = 0x5003000, BODY = 0x5004000, BODY_ARR = 0x5004100,
       S_ARR = 0x5005000, SH_ARR = 0x5006000, OBJ = 0x5007000, MDL = 0x5007100, PL = 0x5007200, ROW = 0x5008000, HEAP = 0x5009000, STACK = 0x5100000, REC = 0x5200000 };
uint32_t sa2v_menu_load_texlist(void *s, uint8_t *m, const char *n) { (void)s; (void)m; (void)n; n_load++; return OUR_TL; }
void sa2v_menu_free_texlist(void *s, uint8_t *m, uint32_t t) { (void)s; (void)m; CHECK(t == OUR_TL); n_free++; }
void sa2v_menu_pak_redirect(const char *n, const char *p) { (void)n; snprintf(pak_seen, sizeof pak_seen, "%s", p); }
uint32_t sa2v_glue_call_on(void *s, uint32_t fn, unsigned n, const uint32_t *a) { (void)s; (void)fn; (void)n; CHECK(a[0] >= 8 + 12 * 64 + 4); static uint32_t h = HEAP; h += 0x1000; return h; }
void sa2v_animreplay_texl_forget(void) { n_forget++; }
void sa2v_animreplay_b_texl_forget(void) {}
static const char *worn[16];
const char *sa2v_skins_active_name(int ch) { return ch >= 0 && ch < 16 && worn[ch] ? worn[ch] : ""; }
#include "../native/sa2v_somersault.c"

static uint32_t seen[8], seen_list;
static uint32_t entry(uint32_t arr, unsigned i) { return GM32(g, arr + 12 * i + 8); }
static uint32_t eff_arr(void) { return g[CO2 + 1] ? SH_ARR : S_ARR; }
void *__real_sub_7599d0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; n_real++; seen[0] = entry(eff_arr(), 38); return m; }
void *__real_sub_757810(void *s, uint32_t pc, void *m) { (void)s; (void)pc; n_real++; for (unsigned i = 0; i < 8; i++) seen[i] = entry(eff_arr(), 27 + i); return m; }
void *__real_sub_6d8300(void *s, uint32_t pc, void *m) { (void)s; (void)pc; n_real++; seen_list = GM32(g, DATA + 0xC); return m; }

static void wr(uint32_t a, uint32_t v) { gc_wr32(g + a, v); }
static void list(uint32_t tl, uint32_t arr, unsigned n, uint32_t base) { wr(tl, arr); wr(tl + 4, n); for (unsigned i = 0; i < n; i++) wr(arr + 12 * i + 8, base + i); }
static void player(int id, int id2) { g[CO2 + 1] = (uint8_t)id; g[CO2 + 3] = (uint8_t)id2; }

int main(void) {
    g = calloc(1, 0x5300000); if (!g) return 2;
    list(OUR_TL, OUR_ARR, 10, 0x700); list(SC_S_TL, S_ARR, 39, 0x100); list(SC_SH_TL, SH_ARR, 39, 0x200); list(BODY, BODY_ARR, 11, 0x300);
    wr(SC_MODE, 5); wr(SC_MAIN_CO2, CO2); wr(0x01D19CAC, REC); wr(CO2 + 0x24, 8);
    wr(TASK + 0x40, DATA); wr(TASK + 0x38, DATA); wr(STACK + 4, TASK); gc_wr32(st + GC_ESP, STACK); gc_wr32(st + GC_EAX, 0);
    /* ring model: material chunk (size 2), texture id 3 twice, end */
    wr(OBJ + 4, MDL); wr(MDL + 4, PL);
    { const uint16_t pl[] = { 0x0011, 2, 1, 1, 0x0008, 0x2003, 0x0009, 3, 0x0040, 1, 0, 0x00FF }; memcpy(g + PL, pl, sizeof pl); }
    wr(SC_RING_S, OBJ); wr(ROW + 8, 8); wr(ROW + 0x1C, OBJ); wr(DATA + 8, ROW); wr(DATA + 0xC, BODY);
    char root[] = "/tmp/somtestXXXXXX"; CHECK(mkdtemp(root) != NULL); setenv("SA2V_SOMERSAULT_ROOT", root, 1);
    for (int c = 1; c <= 6; c++) { char p[300]; snprintf(p, sizeof p, "%s/%d", root, c); mkdir(p, 0700); snprintf(p, sizeof p, "%s/%d/sa2v_somersault.pak", root, c); FILE *f = fopen(p, "wb"); CHECK(f != NULL); if (f) fclose(f); }

    sa2v_opt.mode = SA2V_MODE_MODERN;
    sa2v_opt.som_col_sonic = 1; sa2v_opt.som_col_shadow = 2; sa2v_opt.som_col_amy = 3; sa2v_opt.som_col_metal = 4;
    CHECK(sa2v_somersault_colour(0) == 1 && sa2v_somersault_colour(1) == 2 && sa2v_somersault_colour(8) == 3 && sa2v_somersault_colour(0xC) == 4 && sa2v_somersault_colour(4) == 0);
    sa2v_opt.som_col_sonic = 8; CHECK(sa2v_somersault_colour(0) == 1);
    sa2v_opt.som_col_sonic = sa2v_opt.som_col_shadow = sa2v_opt.som_col_amy = sa2v_opt.som_col_metal = SA2V_SOM_ORANGE;   /* Orange: the game's own, for all four */
    CHECK(!sa2v_somersault_colour(0) && !sa2v_somersault_colour(1) && !sa2v_somersault_colour(8) && !sa2v_somersault_colour(0xC));
    player(0, 0); sa2v_somersault_frame(st, g); CHECK(n_load == 0);
    __wrap_sub_7599d0(st, 0x7599D0, g); CHECK(seen[0] == 0x100 + 38 && sa2v_somersault_ring_list(st, g, CO2, BODY) == 0); n_forget = 0;
    sa2v_opt.som_col_sonic = sa2v_opt.som_col_shadow = sa2v_opt.som_col_amy = sa2v_opt.som_col_metal = 0;   /* Default: each character's own colour */
    CHECK(sa2v_somersault_colour(0) == 1 && sa2v_somersault_colour(1) == 2 && sa2v_somersault_colour(8) == 3 && sa2v_somersault_colour(0xC) == 4 && sa2v_somersault_colour(4) == 0);
    sa2v_opt.som_col_sonic = 5; sa2v_opt.som_col_metal = 6; CHECK(sa2v_somersault_colour(0) == 5 && sa2v_somersault_colour(0xC) == 6);
    sa2v_opt.som_col_shadow = 2; sa2v_opt.som_col_amy = 3; sa2v_opt.som_col_metal = 4;
    for (int m = 0; m < SA2V_MODE_COUNT; m++) if (m != SA2V_MODE_MODERN) { sa2v_opt.mode = m; CHECK(sa2v_somersault_colour(0) == 0); }
    sa2v_opt.mode = SA2V_MODE_MODERN;

    /* outside SA2B-Vita: nothing loaded, nothing changed */
    sa2v_opt.mode = SA2V_MODE_MODERN == 0 ? 1 : 0; player(0, 0); sa2v_somersault_frame(st, g); CHECK(n_load == 0);
    __wrap_sub_7599d0(st, 0x7599D0, g); CHECK(seen[0] == 0x100 + 38 && n_forget == 0);
    CHECK(sa2v_somersault_ring_list(st, g, CO2, BODY) == 0);
    /* Default, title card up: wait; then one load (Sonic's own blue) */
    sa2v_opt.mode = SA2V_MODE_MODERN; sa2v_opt.som_col_sonic = 0; wr(SC_CARD, 1); sa2v_somersault_frame(st, g); CHECK(n_load == 0);
    wr(SC_CARD, 0); sa2v_somersault_frame(st, g); sa2v_somersault_frame(st, g); CHECK(n_load == 1 && strstr(pak_seen, "/1/sa2v_somersault.pak"));
    /* flame + sparks: ours during the draw, the game's after it */
    __wrap_sub_7599d0(st, 0x7599D0, g); CHECK(seen[0] == 0x708 && entry(S_ARR, 38) == 0x100 + 38 && n_forget == 2);
    g[DATA + 1] = 0; __wrap_sub_757810(st, 0x757810, g);
    for (unsigned i = 0; i < 8; i++) CHECK(seen[i] == 0x700 + i && entry(S_ARR, 27 + i) == 0x100 + 27 + i);
    /* worn ring: a copy with entry 3 replaced; the game's list untouched */
    CHECK(sa2v_somersault_texid(g, OBJ) == 3);
    const uint32_t l = sa2v_somersault_ring_list(st, g, CO2, BODY);
    CHECK(l && l != BODY && GM32(g, l + 4) == 11 && entry(GM32(g, l), 3) == 0x709 && entry(GM32(g, l), 2) == 0x302 && entry(BODY_ARR, 3) == 0x303);
    wr(CO2 + 0x24, 0); CHECK(sa2v_somersault_ring_list(st, g, CO2, BODY) == 0); wr(CO2 + 0x24, 8);      /* no Flame Ring */
    gc_wr16(g + PL + 14, 4); CHECK(sa2v_somersault_texid(g, OBJ) == -1 && sa2v_somersault_ring_list(st, g, CO2, BODY) == 0); gc_wr16(g + PL + 14, 3);   /* a costume ring with two textures: left alone */
    /* pickup: list swapped for the call; another upgrade untouched */
    __wrap_sub_6d8300(st, 0x6D8300, g); CHECK(seen_list != BODY && entry(GM32(g, seen_list), 3) == 0x709 && GM32(g, DATA + 0xC) == BODY);
    wr(ROW + 8, 4); __wrap_sub_6d8300(st, 0x6D8300, g); CHECK(seen_list == BODY); wr(ROW + 8, 8);
    /* Metal Sonic: Shadow's list, his own colour; the old pak freed first */
    player(1, 0xC); __wrap_sub_7599d0(st, 0x7599D0, g); CHECK(seen[0] == 0x200 + 38);                    /* not loaded yet: the game's */
    sa2v_somersault_frame(st, g); CHECK(n_free == 1 && n_load == 2 && strstr(pak_seen, "/4/"));
    __wrap_sub_7599d0(st, 0x7599D0, g); CHECK(seen[0] == 0x708 && entry(SH_ARR, 38) == 0x200 + 38);
    /* Super forms (Upgrades 0x8000): Default -> yellow (pak 2) for Super Sonic and Super Shadow; an explicit colour stays */
    sa2v_opt.som_col_shadow = 0;
    CHECK(sa2v_somersault_super_colour(0) == 2 && sa2v_somersault_super_colour(1) == 2 && sa2v_somersault_super_colour(8) == 0);
    sa2v_opt.som_col_sonic = 5; CHECK(sa2v_somersault_super_colour(0) == 5); sa2v_opt.som_col_sonic = SA2V_SOM_ORANGE; CHECK(sa2v_somersault_super_colour(0) == 0);
    sa2v_opt.som_col_shadow = 6; CHECK(sa2v_somersault_super_colour(1) == 6); sa2v_opt.som_col_sonic = 0; sa2v_opt.som_col_shadow = 0;
    player(0, 0); wr(CO2 + 0x24, 0x8008); sa2v_somersault_frame(st, g); CHECK(n_load == 3 && strstr(pak_seen, "/2/"));
    __wrap_sub_7599d0(st, 0x7599D0, g); CHECK(seen[0] == 0x708);
    player(1, 1); sa2v_somersault_frame(st, g); CHECK(n_free == 2 && n_load == 3);                       /* Super Shadow Default: the same yellow pak, kept */
    __wrap_sub_7599d0(st, 0x7599D0, g); CHECK(seen[0] == 0x708 && entry(SH_ARR, 38) == 0x200 + 38);
    sa2v_opt.som_col_shadow = SA2V_SOM_ORANGE; CHECK(sa2v_somersault_super_colour(1) == 0); sa2v_opt.som_col_shadow = 0;
    player(1, 0xC); CHECK(sc_col_of(g, CO2) == 4);                                                        /* Metal Sonic: no Super rule */
    player(0, 0); wr(CO2 + 0x24, 8); sa2v_somersault_frame(st, g); CHECK(n_load == 4 && strstr(pak_seen, "/1/"));   /* back to normal: blue */
    sa2v_opt.mode = SA2V_MODE_MODERN == 0 ? 1 : 0; CHECK(sa2v_somersault_super_colour(0) == 0); sa2v_opt.mode = SA2V_MODE_MODERN;
    player(1, 0xC);
    /* costume colours (Jast 2026-12-22): Default uses the worn costume's own colour, base and Super; explicit picks still win */
    { const int keep = sa2v_opt.som_col_sonic; sa2v_opt.som_col_sonic = 0;
      worn[0] = "325847-surge-the-tenrec"; CHECK(sa2v_somersault_colour(0) == 5 && sa2v_somersault_super_colour(0) == 4);   /* Surge: green, Super dark purple */
      worn[0] = "245282-blazethecat-oversonic"; CHECK(sa2v_somersault_colour(0) == 0 && sa2v_somersault_super_colour(0) == 0);   /* Blaze: the orange flame, also Super */
      worn[0] = "245267-scourge-the-hedgehog-v2-scourge-the-hedgehog"; CHECK(sa2v_somersault_colour(0) == 5 && sa2v_somersault_super_colour(0) == 4);
      sa2v_opt.som_col_sonic = 6; CHECK(sa2v_somersault_colour(0) == 6 && sa2v_somersault_super_colour(0) == 6); sa2v_opt.som_col_sonic = 0;
      worn[12] = "245410-silver"; CHECK(sa2v_somersault_colour(12) == (sa2v_opt.som_col_metal ? sa2v_opt.som_col_metal : 6));
      worn[1] = "559657-mephiles-the-dark-shadow-dark"; { const int k2 = sa2v_opt.som_col_shadow; sa2v_opt.som_col_shadow = 0; CHECK(sa2v_somersault_colour(1) == 4 && sa2v_somersault_super_colour(1) == 4); sa2v_opt.som_col_shadow = k2; }
      worn[0] = worn[1] = worn[12] = NULL; sa2v_opt.som_col_sonic = keep; }
    /* stage left, bank reset */
    wr(SC_MODE, 1); sa2v_somersault_frame(st, g); CHECK(n_free == 4);
    wr(SC_MODE, 5); sa2v_somersault_frame(st, g); sa2v_somersault_before_bank_reset(st, g); CHECK(n_load == 5 && n_free == 5);
    /* missing pak: the game's colour, one try */
    for (int c = 1; c <= 6; c++) { char p[300]; snprintf(p, sizeof p, "%s/%d/sa2v_somersault.pak", root, c); remove(p); snprintf(p, sizeof p, "%s/%d", root, c); rmdir(p); }
    rmdir(root); sa2v_somersault_frame(st, g); CHECK(n_load == 5); __wrap_sub_7599d0(st, 0x7599D0, g); CHECK(seen[0] == 0x200 + 38);
    printf("somersault: %d checks, %d failed\n", checks, fails);
    free(g); return fails != 0;
}
