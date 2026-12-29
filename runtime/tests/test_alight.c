/* test_alight.c: Ancient Light Colour (native/sa2v_alight.c) on a synthetic guest image: colour per character, Stock and non-DE = the game's,
 * pak load / free, entries 25 / 26 swapped only during the real charge task and only for the player who owns it. make -C runtime test-alight */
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
static int n_load, n_free, n_real; static char pak_seen[300];
enum { OUR_TL = 0x5000000, OUR_ARR = 0x5000100, CO2 = 0x5001000, CO2B = 0x5001800, OBJ = 0x5002000, D1 = 0x5003000,
       S_ARR = 0x5005000, SH_ARR = 0x5006000, STACK = 0x5100000 };
uint32_t sa2v_menu_load_texlist(void *s, uint8_t *m, const char *n) { (void)s; (void)m; CHECK(!strcmp(n, "sa2v_alight")); n_load++; return OUR_TL; }
void sa2v_menu_free_texlist(void *s, uint8_t *m, uint32_t t) { (void)s; (void)m; CHECK(t == OUR_TL); n_free++; }
void sa2v_menu_pak_redirect(const char *n, const char *p) { (void)n; snprintf(pak_seen, sizeof pak_seen, "%s", p); }
static const char *worn[16];
const char *sa2v_skins_active_name(int ch) { return ch >= 0 && ch < 16 && worn[ch] ? worn[ch] : ""; }
#include "../native/sa2v_alight.c"

static uint32_t seen[2];
static uint32_t entry(uint32_t arr, unsigned i) { return GM32(g, arr + 12 * i + 8); }
static uint32_t eff_arr(uint32_t co2) { return g[co2 + 1] ? SH_ARR : S_ARR; }
static void *real_task(void *s, uint32_t pc, void *m) {
    (void)s; (void)pc; n_real++;
    const uint32_t co2 = GM32(g, AL_MAIN_CO2 + 4u * g[D1 + 1]);
    seen[0] = entry(eff_arr(co2), 25); seen[1] = entry(eff_arr(co2), 26); return m;
}
static void wr(uint32_t a, uint32_t v) { gc_wr32(g + a, v); }
static void list(uint32_t tl, uint32_t arr, unsigned n, uint32_t base) { wr(tl, arr); wr(tl + 4, n); for (unsigned i = 0; i < n; i++) wr(arr + 12 * i + 8, base + i); }
static void player(uint32_t co2, int id, int id2) { g[co2 + 1] = (uint8_t)id; g[co2 + 3] = (uint8_t)id2; }
static void all(int v) { sa2v_opt.alc_col_sonic = sa2v_opt.alc_col_shadow = sa2v_opt.alc_col_amy = sa2v_opt.alc_col_metal = v; }

int main(void) {
    g = calloc(1, 0x5200000); if (!g) return 2;
    list(OUR_TL, OUR_ARR, 2, 0x700); list(AL_S_TL, S_ARR, 39, 0x100); list(AL_SH_TL, SH_ARR, 39, 0x200);
    wr(AL_MODE, 5); wr(AL_MAIN_CO2, CO2); wr(AL_MAIN_CO2 + 4, CO2B);
    wr(OBJ + 0x34, D1); wr(STACK + 4, OBJ); gc_wr32(st + GC_ESP, STACK);
    char root[] = "/tmp/alctestXXXXXX"; CHECK(mkdtemp(root) != NULL); setenv("SA2V_ALIGHT_ROOT", root, 1);
    for (int c = 1; c <= 7; c++) { char p[300]; snprintf(p, sizeof p, "%s/%d", root, c); mkdir(p, 0700); snprintf(p, sizeof p, "%s/%d/sa2v_alight.pak", root, c); FILE *f = fopen(p, "wb"); CHECK(f != NULL); if (f) fclose(f); }

    /* colours: Default = Sonic blue 1, Shadow red 2, Amy pink 3, Metal Sonic purple 4; a choice wins; Stock = 0; others 0; outside DE 0 */
    sa2v_opt.mode = SA2V_MODE_MODERN; all(0);
    CHECK(sa2v_alight_colour(0) == 1 && sa2v_alight_colour(1) == 2 && sa2v_alight_colour(8) == 3 && sa2v_alight_colour(0xC) == 4 && sa2v_alight_colour(4) == 0);
    sa2v_opt.alc_col_sonic = 5; sa2v_opt.alc_col_metal = 6; CHECK(sa2v_alight_colour(0) == 5 && sa2v_alight_colour(0xC) == 6);
    sa2v_opt.alc_col_sonic = 9; CHECK(sa2v_alight_colour(0) == 1);
    all(SA2V_ALC_STOCK); CHECK(!sa2v_alight_colour(0) && !sa2v_alight_colour(1) && !sa2v_alight_colour(8) && !sa2v_alight_colour(0xC));
    all(0);
    for (int m = 0; m < SA2V_MODE_COUNT; m++) if (m != SA2V_MODE_MODERN) { sa2v_opt.mode = m; CHECK(sa2v_alight_colour(0) == 0 && sa2v_alight_colour(1) == 0); }

    /* outside SA2B-Vita: nothing loaded, the task sees the game's glow */
    sa2v_opt.mode = SA2V_MODE_MODERN == 0 ? 1 : 0; player(CO2, 1, 1); g[D1 + 1] = 0;
    sa2v_alight_frame(st, g); CHECK(n_load == 0);
    sa2v_alight_task(st, 0x757B30, g, real_task); CHECK(n_real == 1 && seen[0] == 0x200 + 25 && seen[1] == 0x200 + 26);
    /* Stock in DE: the same */
    sa2v_opt.mode = SA2V_MODE_MODERN; sa2v_opt.alc_col_shadow = SA2V_ALC_STOCK; sa2v_alight_frame(st, g); CHECK(n_load == 0);
    sa2v_opt.alc_col_shadow = 0;
    /* title card up: wait; then Shadow's Default (red, pak 2) */
    wr(AL_CARD, 1); sa2v_alight_frame(st, g); CHECK(n_load == 0);
    wr(AL_CARD, 0); sa2v_alight_frame(st, g); sa2v_alight_frame(st, g); CHECK(n_load == 1 && strstr(pak_seen, "/2/sa2v_alight.pak"));
    /* the charge task: ours during the call, the game's after it, Shadow's list */
    sa2v_alight_task(st, 0x757CD0, g, real_task);
    CHECK(seen[0] == 0x700 && seen[1] == 0x701 && entry(SH_ARR, 25) == 0x200 + 25 && entry(SH_ARR, 26) == 0x200 + 26 && entry(SH_ARR, 24) == 0x200 + 24);
    /* player 2's task (another character): the game's glow */
    player(CO2B, 0, 0); g[D1 + 1] = 1; sa2v_alight_task(st, 0x757B30, g, real_task); CHECK(seen[0] == 0x100 + 25 && seen[1] == 0x100 + 26);
    g[D1 + 1] = 0;
    /* Metal Sonic (Shadow's list): his own purple, the old pak freed first */
    player(CO2, 1, 0xC); sa2v_alight_task(st, 0x757B30, g, real_task); CHECK(seen[0] == 0x200 + 25);   /* not loaded yet: the game's */
    sa2v_alight_frame(st, g); CHECK(n_free == 1 && n_load == 2 && strstr(pak_seen, "/4/"));
    sa2v_alight_task(st, 0x757B30, g, real_task); CHECK(seen[0] == 0x700 && entry(SH_ARR, 25) == 0x200 + 25);
    /* Amy (Sonic's list) */
    player(CO2, 0, 8); sa2v_alight_frame(st, g); CHECK(n_load == 3 && strstr(pak_seen, "/3/"));
    sa2v_alight_task(st, 0x757B30, g, real_task); CHECK(seen[0] == 0x700 && seen[1] == 0x701 && entry(S_ARR, 25) == 0x100 + 25);
    /* Super forms (Upgrades 0x8000): Default -> Super Sonic yellow (5), Super Shadow red (2); explicit / Stock stay */
    CHECK(sa2v_alight_super_colour(0) == 5 && sa2v_alight_super_colour(1) == 2 && sa2v_alight_super_colour(8) == 0);
    sa2v_opt.alc_col_sonic = 3; CHECK(sa2v_alight_super_colour(0) == 3); sa2v_opt.alc_col_sonic = SA2V_ALC_STOCK; CHECK(sa2v_alight_super_colour(0) == 0); sa2v_opt.alc_col_sonic = 0;
    player(CO2, 0, 0); wr(CO2 + 0x24, 0x8000); sa2v_alight_frame(st, g); CHECK(n_load == 4 && strstr(pak_seen, "/5/"));
    sa2v_alight_task(st, 0x757B30, g, real_task); CHECK(seen[0] == 0x700 && entry(S_ARR, 25) == 0x100 + 25);
    wr(CO2 + 0x24, 0); sa2v_alight_task(st, 0x757B30, g, real_task); CHECK(seen[0] == 0x100 + 25);        /* the form ended, pak not swapped yet: the game's */
    player(CO2, 0, 8);  sa2v_alight_frame(st, g); CHECK(n_load == 5 && strstr(pak_seen, "/3/"));
    /* costume colours (Jast 2026-12-22): Default uses the worn costume's own colour, base and Super; explicit picks still win */
    worn[0] = "325847-surge-the-tenrec"; CHECK(sa2v_alight_colour(0) == 6 && sa2v_alight_super_colour(0) == 4);           /* Surge: green, Super purple */
    worn[0] = "Sonic/245282-blaze/Skin-Selector/skins/BlazeTheCat_OverSonic"; CHECK(sa2v_alight_colour(0) == 7 && sa2v_alight_super_colour(0) == 2);   /* Blaze: orange, Super red */
    sa2v_opt.alc_col_sonic = 1; CHECK(sa2v_alight_colour(0) == 1 && sa2v_alight_super_colour(0) == 1); sa2v_opt.alc_col_sonic = SA2V_ALC_STOCK; CHECK(!sa2v_alight_colour(0)); sa2v_opt.alc_col_sonic = 0;
    worn[1] = "654731-shadow-sakura"; CHECK(sa2v_alight_colour(1) == 3 && sa2v_alight_super_colour(1) == 2);              /* Sakura: pink; no Super colour -> red */
    worn[12] = "245410-silver"; CHECK(sa2v_alight_colour(12) == 1);                                                       /* Silver: light blue -> blue */
    worn[1] = "245267-scourge"; CHECK(sa2v_alight_colour(1) == 2);                                                        /* another character's costume id: ignored */
    worn[0] = "245263-heroes-sonic"; CHECK(sa2v_alight_colour(0) == 1);
    worn[0] = worn[1] = worn[12] = NULL;
    /* a task without a valid object: the real call only */
    wr(STACK + 4, 0); { const int r = n_real; sa2v_alight_task(st, 0x757B30, g, real_task); CHECK(n_real == r + 1 && seen[0] == 0x100 + 25); } wr(STACK + 4, OBJ);
    /* stage left, bank reset */
    wr(AL_MODE, 1); sa2v_alight_frame(st, g); CHECK(n_free == 5);
    wr(AL_MODE, 5); sa2v_alight_frame(st, g); sa2v_alight_before_bank_reset(st, g); CHECK(n_load == 6 && n_free == 6);
    /* missing pak: the game's glow, one try */
    for (int c = 1; c <= 7; c++) { char p[300]; snprintf(p, sizeof p, "%s/%d/sa2v_alight.pak", root, c); remove(p); snprintf(p, sizeof p, "%s/%d", root, c); rmdir(p); }
    rmdir(root); sa2v_alight_frame(st, g); sa2v_alight_frame(st, g); CHECK(n_load == 6);
    sa2v_alight_task(st, 0x757B30, g, real_task); CHECK(seen[0] == 0x100 + 25);
    printf("alight: %d checks, %d failed\n", checks, fails);
    free(g); return fails != 0;
}
