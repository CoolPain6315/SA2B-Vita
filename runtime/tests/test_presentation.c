/* test_presentation.c: host test of the SA2 presentation packs' registration (sa2v_presentation.c + sa2v_skins.c).
 * Temporary pack folders only; no game data. Checks: nothing registered when off; plan order per phase; hud pack variant
 * with ps_buttons; later registration wins (a "skin"-like pack registered after the early set overrides zanki_sonic);
 * the blue bar's stagemapbg.pak is redirected only from its own pack (the same file in another UI pack stays banned).
 *   make -C runtime test-presentation */
#define _XOPEN_SOURCE 700
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ftw.h>
#include "../native/sa2v_skins.h"
#include "../native/sa2v_options.h"
#include "../native/sa2v_presentation.h"

int (*sa2v_vfs_redirect)(const char *, char *, size_t);
int sa2v_charsel_active = -1;
sa2v_options_t sa2v_opt;
const char *const sa2v_char_names[SA2V_CH_COUNT] = {
    "Sonic", "Shadow", "Tails", "Eggman", "Knuckles", "Rouge", "MechTails", "MechEggman",
    "Amy", "SuperSonic", "SuperShadow", "B", "MetalSonic", "ChaoWalker", "DarkChaoWalker", "Tikal", "Chaos"
};
extern int sa2v_dc_life_icons, sa2v_dc_item_boxes, sa2v_dc_hud_icons, sa2v_blue_bar, sa2v_dc_kart_icons, sa2v_dc_press_start, sa2v_dc_options_icons, sa2v_dc_file_select, sa2v_unstretched_ark;

static int fails, checks;
static void check(int ok, const char *what) { checks++; if (!ok) { fails++; fprintf(stderr, "presentation test FAILED: %s\n", what); } }
static char g_root[128];
static int rm_cb(const char *p, const struct stat *st, int flag, struct FTW *f) { (void)st; (void)flag; (void)f; return remove(p); }
static void mkfile(const char *rel) {
    char p[512], d[512];
    snprintf(p, sizeof p, "%s/%s", g_root, rel);
    for (char *s = strchr(p + strlen(g_root) + 1, '/'); s; s = strchr(s + 1, '/')) { memcpy(d, p, (size_t)(s - p)); d[s - p] = 0; mkdir(d, 0700); }
    FILE *f = fopen(p, "wb"); if (f) { fputs("x", f); fclose(f); }
}
static int redir(const char *vpath, const char *want_in) {      /* 1: redirected into a path containing want_in; want_in NULL: not redirected */
    char host[512];
    int r = sa2v_vfs_redirect && sa2v_vfs_redirect(vpath, host, sizeof host);
    return want_in ? (r && strstr(host, want_in)) : !r;
}
static void setopts(int l, int i, int h, int b) { sa2v_dc_life_icons = l; sa2v_dc_item_boxes = i; sa2v_dc_hud_icons = h; sa2v_blue_bar = b; }

int main(void) {
    snprintf(g_root, sizeof g_root, "/tmp/sa2v-pres-%ld", (long)getpid());
    mkdir(g_root, 0700);
    char ui[200]; snprintf(ui, sizeof ui, "%s/ui", g_root);
    mkfile("ui/sa2p_life_icons/gd_PC/PRS/zanki_sonic.pak");
    mkfile("ui/sa2p_life_icons/gd_PC/PRS/zanki_tails.pak");
    mkfile("ui/sa2p_item_boxes/gd_PC/PRS/objtex_common.pak");
    mkfile("ui/sa2p_hud_icons/gd_PC/PRS/console.pak");
    mkfile("ui/sa2p_hud_icons_ps/gd_PC/PRS/console.pak");
    mkfile("ui/sa2p_blue_bar/gd_PC/SOC/StageMapBG.pak");
    mkfile("ui/sa2p_ark_unstretched/gd_PC/SOC/StageMapBG.pak");
    mkfile("ui/sa2p_ark_unstretched_blue/gd_PC/SOC/StageMapBG.pak");
    mkfile("ui/other_pack/gd_PC/SOC/StageMapBG.pak");           /* same file in an ordinary UI pack: stays banned */
    mkfile("ui/other_pack/gd_PC/PRS/zanki_sonic.pak");          /* registered after the early set: wins (skin-like) */

    /* plan: pure */
    sa2p_entry e[6];
    setopts(0, 0, 0, 0);
    check(sa2v_presentation_plan(SA2P_EARLY, 0, e) == 0 && sa2v_presentation_plan(SA2P_LATE, 1, e) == 0, "all off: empty plan");
    setopts(1, 1, 1, 1);
    int n = sa2v_presentation_plan(SA2P_EARLY, 0, e);
    check(n == 2 && !strcmp(e[0].pack, "sa2p_life_icons") && !strcmp(e[1].pack, "sa2p_item_boxes") && !e[0].allow && !e[1].allow, "early order: life, item boxes");
    n = sa2v_presentation_plan(SA2P_LATE, 0, e);
    check(n == 2 && !strcmp(e[0].pack, "sa2p_hud_icons") && !strcmp(e[1].pack, "sa2p_blue_bar") && !strcmp(e[1].allow, "stagemapbg.pak"), "late order: hud, blue bar (+exemption)");
    n = sa2v_presentation_plan(SA2P_LATE, 1, e);
    check(n == 2 && !strcmp(e[0].pack, "sa2p_hud_icons_ps"), "ps_buttons=1: merged hud pack");
    setopts(0, 1, 0, 1);
    check(sa2v_presentation_plan(SA2P_EARLY, 0, e) == 1 && !strcmp(e[0].pack, "sa2p_item_boxes"), "single toggle");
    sa2v_dc_kart_icons = 1;
    check(sa2v_presentation_plan(SA2P_EARLY, 0, e) == 2 && !strcmp(e[1].pack, "sa2p_kart_icons") && !e[1].allow, "kart icons: early, after item boxes");
    sa2v_dc_press_start = 1;
    check(sa2v_presentation_plan(SA2P_EARLY, 0, e) == 3 && !strcmp(e[2].pack, "sa2p_press_start"), "press start: early, last");
    sa2v_dc_kart_icons = 0; sa2v_dc_press_start = 0;
    sa2v_dc_options_icons = 1;
    check(sa2v_presentation_plan(SA2P_LATE, 1, e) == 2 && !strcmp(e[1].pack, "sa2p_options_icons_ps"), "options icons: late, ps variant");
    check(sa2v_presentation_plan(SA2P_LATE, 0, e) == 2 && !strcmp(e[1].pack, "sa2p_options_icons"), "options icons: late");
    sa2v_dc_options_icons = 0;
    sa2v_dc_file_select = 1;
    check(sa2v_presentation_plan(SA2P_LATE, 0, e) == 2 && !strcmp(e[1].pack, "sa2p_file_select"), "file select: late");
    sa2v_dc_file_select = 0;

    /* Stage Select map: unstretched ARK wins over the Blue Bar's own file; both on = the composited pack, falling back to the plain one */
    setopts(0, 0, 0, 1);
    check(sa2v_presentation_plan(SA2P_LATE, 0, e) == 1 && !strcmp(e[0].pack, "sa2p_blue_bar") && !e[0].fallback, "ark off, blue bar on: the Blue Bar's own map");
    sa2v_unstretched_ark = 1;
    n = sa2v_presentation_plan(SA2P_LATE, 0, e);
    check(n == 1 && !strcmp(e[0].pack, "sa2p_ark_unstretched_blue") && !strcmp(e[0].fallback, "sa2p_ark_unstretched") && !strcmp(e[0].allow, "stagemapbg.pak"), "ark + blue bar: composited pack, plain ark as fallback");
    sa2v_blue_bar = 0;
    n = sa2v_presentation_plan(SA2P_LATE, 0, e);
    check(n == 1 && !strcmp(e[0].pack, "sa2p_ark_unstretched") && !e[0].fallback && !strcmp(e[0].allow, "stagemapbg.pak"), "ark only: plain unstretched pack");
    setopts(1, 1, 1, 1);
    n = sa2v_presentation_plan(SA2P_LATE, 0, e);
    check(n == 2 && !strcmp(e[0].pack, "sa2p_hud_icons") && !strcmp(e[1].pack, "sa2p_ark_unstretched_blue"), "late order with ark: hud, then the map pack");
    sa2v_unstretched_ark = 0;

    /* off: nothing listed or redirected */
    memset(&sa2v_opt, 0, sizeof sa2v_opt); sa2v_opt.skins = 1;
    sa2v_skins_init("game-files/mods", NULL);
    setopts(0, 0, 0, 0);
    check(sa2v_presentation_register(SA2P_EARLY, ui, 0) == 0 && sa2v_presentation_register(SA2P_LATE, ui, 0) == 0, "off: 0 files");
    check(redir("resource/gd_PC/PRS/zanki_sonic.pak", NULL) && redir("resource/gd_PC/SOC/StageMapBG.pak", NULL), "off: no redirect");

    /* on: early, then a later pack, then late */
    setopts(1, 1, 1, 1);
    check(sa2v_presentation_register(SA2P_EARLY, ui, 0) == 3, "early: 3 files (2 life + 1 item)");
    check(redir("resource/gd_PC/PRS/zanki_sonic.pak", "sa2p_life_icons") && redir("resource/gd_PC/PRS/zanki_tails.pak", "sa2p_life_icons") &&
          redir("resource/gd_PC/PRS/objtex_common.pak", "sa2p_item_boxes"), "early redirects");
    check(redir("resource/gd_PC/PRS/console.pak", NULL) && redir("resource/gd_PC/SOC/StageMapBG.pak", NULL), "late files not yet registered");
    char other[220]; snprintf(other, sizeof other, "%s/other_pack", ui);
    check(sa2v_skins_ui_pack(other) == 1, "ordinary UI pack: zanki_sonic registered, StageMapBG.pak banned (1 file)");
    check(redir("resource/gd_PC/PRS/zanki_sonic.pak", "other_pack"), "later registration wins");
    check(redir("resource/gd_PC/SOC/StageMapBG.pak", NULL), "StageMapBG.pak from an ordinary pack stays banned");
    check(sa2v_presentation_register(SA2P_LATE, ui, 1) == 2, "late: 2 files");
    check(redir("resource/gd_PC/PRS/console.pak", "sa2p_hud_icons_ps"), "ps_buttons=1 picks the merged console.pak");
    check(redir("resource/gd_PC/SOC/StageMapBG.pak", "sa2p_blue_bar"), "blue bar exemption: stagemapbg.pak redirected from its own pack");
    check(redir("resource/gd_PC/PRS/zanki_sonic.pak", "other_pack"), "late set leaves the earlier files alone");

    /* ark packs through the registrar: redirected with the exemption; the combined pack missing from the card falls back to the plain one */
    setopts(0, 0, 0, 0); sa2v_unstretched_ark = 1;
    check(sa2v_presentation_register(SA2P_LATE, ui, 0) == 1 && redir("resource/gd_PC/SOC/StageMapBG.pak", "sa2p_ark_unstretched/"), "ark only: redirected");
    sa2v_blue_bar = 1;
    check(sa2v_presentation_register(SA2P_LATE, ui, 0) == 1 && redir("resource/gd_PC/SOC/StageMapBG.pak", "sa2p_ark_unstretched_blue"), "ark + blue bar: composited pack");
    char blue_dir[260]; snprintf(blue_dir, sizeof blue_dir, "%s/sa2p_ark_unstretched_blue/gd_PC/SOC/StageMapBG.pak", ui); remove(blue_dir);
    check(sa2v_presentation_register(SA2P_LATE, ui, 0) == 1 && redir("resource/gd_PC/SOC/StageMapBG.pak", "sa2p_ark_unstretched/"), "composited pack missing: plain unstretched pack");
    sa2v_unstretched_ark = 0;

    /* hud without ps_buttons */
    setopts(0, 0, 1, 0);
    check(sa2v_presentation_register(SA2P_LATE, ui, 0) == 1 && redir("resource/gd_PC/PRS/console.pak", "sa2p_hud_icons/"), "ps_buttons=0: plain hud pack wins");

    nftw(g_root, rm_cb, 8, FTW_DEPTH | FTW_PHYS);
    printf("test_presentation: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
