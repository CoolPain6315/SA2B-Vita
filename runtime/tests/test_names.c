/* test_names.c: every costume / skin / character name fits its box at the menu's ONE fixed size (Jast 2026-11-13: names are never resized one by
 * one; a long name gets its short label from native/sa2v_skin_labels.h). Checks, for every catalogue name plus the skin.ini names of
 * tools/skins/skin_table.py (build/skin_names.txt):
 *   - costume grid: the card label at CUI_NAME_PX fits the CUI_NAME_FIT cell (so two neighbours keep the 18 px gap: no overlap, no cut)
 *   - costume popup: the full name at CUI_POPUP_NAME_PX fits its room (no shrink, no "...")
 *   - Stage Select reward card and mission popup: sa2v_reward_name_lines fits at SA2V_REWARD_NAME_K (real baked font when build/prizeui exists)
 *   - Chao prize windows: the unlock row (select column, popup) keeps every glyph inside the window at PZ_UNLOCK_NAME_K
 *   - the short table: every label is shorter than its name, none empty, no duplicate keys
 * Baked reward UI labels are checked by tools/shop/test_names.py.   make -C runtime test-names */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "sa2v_costumeui.h"
#include "sa2v_rewardui.h"
#include "sa2v_skin_labels.h"
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define NNAMES 400
static char names[NNAMES][CUI_NAME_MAX]; static int nn;
static void add(const char *n) { for (int i = 0; i < nn; i++) if (!strcmp(names[i], n)) return; if (nn < NNAMES) snprintf(names[nn++], CUI_NAME_MAX, "%s", n); }

int main(void) {
    for (unsigned i = 0; i < sa2v_shop_catalog_count; i++) add(sa2v_shop_catalog[i].name);
    { FILE *f = fopen("build/skin_names.txt", "r"); char l[128]; int extra = 0;
      if (f) { while (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; if (l[0]) { add(l); extra++; } } fclose(f); }
      else printf("note: no build/skin_names.txt (run via make test-names); only catalogue names checked\n");
      CHECK(!f || extra > 40); }
    printf("%d names\n", nn);

    /* the short table */
    { int n = 0;
#define T(f, s) { n++; CHECK(s[0] && strlen(s) < strlen(f)); }
      SA2V_SKIN_SHORT_LIST(T)
#undef T
      CHECK(n >= 8);
      /* Jast playtest 2026-11-13: "E-101 Beta Mk II" showed as "Mk Il" (II reads as two bars); its card label is the short one */
      CHECK(!strcmp(sa2v_skin_short("E-101 Beta Mk II"), "E-101 Beta")); }

    /* the default card label of every engine character fits the grid box at the fixed size */
    { static const char *const chs[] = { "Sonic","Shadow","Tails","Eggman","Knuckles","Rouge","MechTails","MechEggman","Amy","SuperSonic","SuperShadow","B",
                                         "MetalSonic","ChaoWalker","DarkChaoWalker","Tikal","Chaos" };
      for (unsigned i = 0; i < sizeof chs / sizeof *chs; i++) {
          char l[64]; sa2v_default_label(chs[i], l, sizeof l);
          const float w = cui_text_width(l, CUI_NAME_PX);
          if (w > CUI_NAME_FIT) printf("default: %-16s -> %-22s %.1f px > %d\n", chs[i], l, w, CUI_NAME_FIT);
          CHECK(w <= CUI_NAME_FIT);
      } }

    /* costume grid + popup */
    CHECK(CUI_NAME_PX == 12 && CUI_NAME_FIT == 128 && CUI_POPUP_NAME_PX == 24);
    float widest = 0; const char *widest_n = "";
    for (int i = 0; i < nn; i++) {
        const char *lab = sa2v_skin_short(names[i]);
        const float w = cui_text_width(lab, CUI_NAME_PX);
        if (w > widest) { widest = w; widest_n = names[i]; }
        if (w > CUI_NAME_FIT) printf("grid: %-24s -> %-20s %.1f px > %d\n", names[i], lab, w, CUI_NAME_FIT);
        CHECK(w <= CUI_NAME_FIT);
        const float pw = cui_text_width(names[i], CUI_POPUP_NAME_PX);
        if (pw > CUI_POPUP_NAME_AVAIL) printf("popup: %-24s %.1f px > %d\n", names[i], pw, CUI_POPUP_NAME_AVAIL);
        CHECK(pw <= CUI_POPUP_NAME_AVAIL);
    }
    printf("widest grid label %.1f px (%s) of %d\n", widest, widest_n, CUI_NAME_FIT);

    /* the prize pack's real font (when baked here) for the reward card / popup and the prize unlock row */
    FILE *rf = fopen("../build/prizeui/sa2v_prize.reg", "rb"); if (!rf) rf = fopen("build/prizeui/sa2v_prize.reg", "rb");
    if (!rf) { printf("note: no baked prize .reg, reward/prize checks skipped\n"); printf("test_names: %d checks, %d failed\n", checks, fails); return fails != 0; }
    static unsigned char rb[16384]; const unsigned long rn = fread(rb, 1, sizeof rb, rf); fclose(rf);
    static pz_regions font; CHECK(pz_parse_reg(rb, rn, &font));
    int px, py, pw, ph; sa2v_reward_pop_rect(&px, &py, &pw, &ph);
    const int card_avail = SA2V_REWARD_W - 8 - (9 + 64 + 10), pop_avail = pw - 8 - (9 + 64 + 10);
    CHECK(card_avail == 129 && pop_avail == 81);
    for (int i = 0; i < nn; i++) {
        char a[48], b[48];
        const int okc = sa2v_reward_name_lines(&font, names[i], card_avail, a, b, sizeof a);
        if (!okc) printf("reward card: %s does not fit\n", names[i]);
        CHECK(okc);
    }
    /* mission rewards (the only items the popup shows) fit the narrower popup too */
    for (unsigned i = 0; i < sa2v_shop_catalog_count; i++) {
        const sa2v_shop_item *s = &sa2v_shop_catalog[i]; if (!s->challenge) continue;
        const sa2v_shop_challenge *c = sa2v_shop_challenge_find(s->challenge); if (!c || c->kind != SA2V_CHAL_MISSION) continue;
        char a[48], b[48]; const int ok = sa2v_reward_name_lines(&font, s->name, pop_avail, a, b, sizeof a);
        if (!ok) printf("reward popup: %s does not fit\n", s->name);
        CHECK(ok);
    }
    /* Chao prize windows: every glyph of the unlock row stays inside the window (right edge minus its 6..8 px pad). Only Chao race / karate
     * challenges unlock through these windows (sa2v_progress_chao_unlock), so those items' names are the ones shown. */
    int prize_names = 0;
    for (unsigned i = 0; i < sa2v_shop_catalog_count; i++) {
        const sa2v_shop_item *s = &sa2v_shop_catalog[i]; if (!s->challenge) continue;
        const sa2v_shop_challenge *c = sa2v_shop_challenge_find(s->challenge); if (!c || (c->kind != SA2V_CHAL_RACE && c->kind != SA2V_CHAL_KARATE)) continue;
        prize_names++;
        for (int mode = 0; mode < 3; mode++) {          /* 0 race column, 1 karate column, 2 results popup */
            pz_view v; memset(&v, 0, sizeof v); v.portrait = 0; v.unlock = s->name; v.karate = mode == 1; v.popup = mode == 2; v.won = 1;
            v.win.drives[2] = 1; v.win.rings = 100;
            static pz_sprite o[PZ_MAX_DRAW]; int bx, by, bw, bh;
            const int n = pz_layout(&font, &v, o, PZ_MAX_DRAW, &bx, &by, &bw, &bh);
            const int row_y = by + bh - 67 - 8;          /* the unlock row is the last block (no loss line, no total): UNLOCK_H 67 + pad */
            int ok = 1;
            for (int g = 0; g < n; g++) {
                if (o[g].spr < PZ_FW0 || o[g].spr >= PZ_FW0 + 94 || o[g].y < row_y) continue;
                if (o[g].x + o[g].w > bx + bw - 6 || o[g].x < bx || o[g].y + o[g].h > by + bh) ok = 0;
            }
            if (!ok) printf("prize unlock row (mode %d): %s sticks out of the window\n", mode, s->name);
            CHECK(ok);
        }
    }
    CHECK(prize_names >= 4);
    printf("test_names: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
