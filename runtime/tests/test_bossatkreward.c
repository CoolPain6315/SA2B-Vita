/* test_bossatkreward.c: the BOSS ATTACK reward window of the Boss menu (native/sa2v_bossatkreward.c).   make -C runtime test-bossatkreward
 * item lookup through the BOSSATK challenge, the real Boss menu's geometry, the window clear of every game element, the CLEARED stamp only when done, no shine when cleared,
 * the hint row replacing "Clear this mission", and the gate (nothing in the classic versions, nothing without the options). */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_bossatkreward.h"
#include "sa2v_options.h"
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void fake(pz_regions *r) {
    memset(r, 0, sizeof *r); r->npages = 1; r->pw[0] = 512; r->ph[0] = 2048;
    for (int i = 0; i < PZ_COUNT; i++) { pz_region *q = &r->spr[i]; q->x = (uint16_t)((i % 20) * 24); q->y = (uint16_t)((i / 20) * 40); q->w = 20; q->h = 36; q->cy = 18; q->adv = 11; }
    for (int i = 0; i < 4; i++) { r->spr[PZ_TAG_COSTUME + i].w = 186; r->spr[PZ_TAG_COSTUME + i].h = 18; }
    for (int i = 0; i < 3; i++) { r->spr[PZ_TAG_PBAR0 + i].w = i == 1 ? 4 : 8; r->spr[PZ_TAG_PBAR0 + i].h = 18; r->spr[PZ_TAG_BBAR0 + i].w = i == 1 ? 4 : 8; r->spr[PZ_TAG_BBAR0 + i].h = 18; }
    for (int i = PZ_LBL_H_REWARD; i <= PZ_LBL_H_WON; i++) { r->spr[i].w = 60; r->spr[i].h = 26; r->spr[i].cy = 12; }
    r->spr[PZ_PFRAME].w = r->spr[PZ_PFRAME].h = 64;
    r->spr[PZ_CARD0 + 4].w = 4; r->spr[PZ_CARD0 + 4].h = 4;
    r->spr[PZ_SHINE].w = 80; r->spr[PZ_SHINE].h = 92; r->spr[PZ_STARW].w = r->spr[PZ_STARW].h = 64; r->spr[PZ_GLOW].w = r->spr[PZ_GLOW].h = 32; r->spr[PZ_RINGFX].w = r->spr[PZ_RINGFX].h = 72;
    r->spr[PZ_LBL_UNLOCKS].w = 70; r->spr[PZ_LBL_UNLOCKS].h = 25; r->spr[PZ_LBL_UNLOCKS].cy = 12; r->spr[PZ_LBL_CLEAR].w = 130; r->spr[PZ_LBL_CLEAR].h = 24; r->spr[PZ_LBL_CLEAR].cy = 12;
    r->spr[PZ_STAMP_CLEARED].w = PZ_STAMP_W; r->spr[PZ_STAMP_CLEARED].h = PZ_STAMP_H;
    r->spr[PZ_TAG_COSTUME_STD].w = 72; r->spr[PZ_TAG_COSTUME_STD].h = 18;
    for (int i = 0; i < PZ_NG_N; i++) { r->spr[PZ_NG0 + i].w = 17; r->spr[PZ_NG0 + i].h = 34; r->spr[PZ_NG0 + i].adv = 13; r->spr[PZ_NG0 + i].cy = 17; }
    for (int i = 0; i < 94; i++) { r->spr[PZ_FW0 + i].w = 11; r->spr[PZ_FW0 + i].h = 18; r->spr[PZ_FW0 + i].adv = 11; r->spr[PZ_FW0 + i].cy = 9; }   /* the small white font (font 1) */
    r->spr[PZ_RS_BAND].w = 256; r->spr[PZ_RS_BAND].h = 64;
    r->spr[PZ_RS_H_REWARD28].w = 141; r->spr[PZ_RS_H_REWARD28].h = 35;
    r->spr[PZ_RS_K_UNLOCKS10].w = 84; r->spr[PZ_RS_K_UNLOCKS10].h = 15;
    r->spr[PZ_RS_F_CLEAR].w = 119; r->spr[PZ_RS_F_CLEAR].h = 15;
    r->spr[PZ_RS_TAG_SPEC10].w = 130; r->spr[PZ_RS_TAG_SPEC10].h = 21;
    r->spr[PZ_RS_TAG_STD10].w = 79; r->spr[PZ_RS_TAG_STD10].h = 21;
    for (int i = 0; i < PZ_RS_FBI_N; i++) { r->spr[PZ_RS_FBI0 + i].w = 18; r->spr[PZ_RS_FBI0 + i].h = 26; r->spr[PZ_RS_FBI0 + i].adv = 14; r->spr[PZ_RS_FBI0 + i].cy = 12; }
}
typedef struct { int x, y, w, h; } rc;
static int overlap(rc a, rc b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }

/* a fake guest memory image (the game's flat address space) with the Boss menu up */
static uint8_t *G;
static void wr32(uint32_t va, uint32_t v) { memcpy(G + va, &v, 4); }
static void wrf(uint32_t va, float v) { memcpy(G + va, &v, 4); }
static void screen(int mode, int menu, int sub, int row, int story3, int c0, int c1, int c2) {
    wr32(SA2V_BR_GAME_MODE, (uint32_t)mode); wr32(SA2V_BR_MENU, (uint32_t)menu); wr32(SA2V_BR_SUBMENU, (uint32_t)sub);
    wr32(SA2V_BR_STRUCT_PP, 0x01D1C020u); wr32(0x01D1C020u + SA2V_BR_ROW, (uint32_t)row); wrf(SA2V_BR_ALPHA, 1.0f);
    G[SA2V_BR_STORY3] = (uint8_t)story3;
    G[SA2V_BR_CLEARED] = (uint8_t)c0; G[SA2V_BR_CLEARED + 1] = (uint8_t)c1; G[SA2V_BR_CLEARED + 2] = (uint8_t)c2;
}

int main(void) {
    /* ---- item lookup: through the BOSSATK challenge, never an id */
    for (int r = 0; r < 3; r++) {
        const int it = sa2v_bossatkreward_item(r);
        CHECK(it >= 0);
        if (it < 0) continue;
        const sa2v_shop_item *c = &sa2v_shop_catalog[it];
        const sa2v_shop_challenge *ch = c->challenge ? sa2v_shop_challenge_find(c->challenge) : NULL;
        CHECK(ch && ch->kind == SA2V_CHAL_BOSSATK && ch->a == r && c->ready && c->category == SA2V_SHOP_COSTUME);
        CHECK(ch && ch->hint && strstr(ch->hint, "Boss Attack") && strstr(ch->hint, r == 0 ? "Hero Side" : r == 1 ? "Dark Side" : "All"));   /* the game's own row names */
        for (int t = 0; t < r; t++) CHECK(sa2v_bossatkreward_item(t) != it);
    }
    CHECK(sa2v_bossatkreward_item(3) == -1 && sa2v_bossatkreward_item(-1) == -1);
    { const int h = sa2v_bossatkreward_item(0), d = sa2v_bossatkreward_item(1), l = sa2v_bossatkreward_item(2);   /* Jast 2026-11-27 19:04: Hero -> Silver, Dark -> E-101 Beta Mk II, Last / All -> Mephiles */
      CHECK(!strcmp(sa2v_shop_catalog[h].id, "costume.metal.silver") && !strcmp(sa2v_shop_catalog[d].id, "costume.eggman.beta") && !strcmp(sa2v_shop_catalog[l].id, "costume.shadow.mephiles")); }

    /* ---- the window: one place for all rows, on screen, clear of every game element measured on the real screen */
    { sa2v_br_rect gr[16]; const int ng = sa2v_bossatkreward_game_rects(gr, 16);
      CHECK(ng == 5);
      for (int rs = 2; rs <= 3; rs++) for (int r = 0; r < 3; r++) {
          int x, y, w, h;
          const int on = sa2v_bossatkreward_window_rect(r, rs, &x, &y, &w, &h);
          CHECK(on == (r < rs));
          CHECK(w == 300 && h == 140 && x >= SA2V_BR_SCREEN_L && x + w <= SA2V_BR_SCREEN_R && y >= 0 && y + h <= 544);
          const rc win = { x, y, w, h };
          for (int i = 0; i < ng; i++) { const rc g = { gr[i].x, gr[i].y, gr[i].w, gr[i].h }; CHECK(!overlap(win, g)); if (overlap(win, g)) printf("  overlaps game rect %d\n", i); }
          CHECK(y >= 310 + 1 && y + h <= 452 - 1);                                       // under the BOSS SELECT row (y 307), above the footer sentence (y 455)
          CHECK(x + w <= 468 - 4);                                                        // left of the right panel (x 470)
      } }

    /* ---- layout */
    static pz_regions font; fake(&font);
    pz_sprite pb[SA2V_BR_MAX_DRAW], pf[SA2V_BR_MAX_DRAW], fx[SA2V_BR_MAX_DRAW], pt[SA2V_BR_MAX_DRAW]; sa2v_shopui_sprite sd[SA2V_BR_MAX_DRAW];
    int nb, nsd, nf, nfx, nt, bx, by, bw, bh;
#define LAYOUT(st, it, ms) sa2v_bossatkreward_layout(&(st), (it), (ms), &font, pb, SA2V_BR_MAX_DRAW, &nb, sd, SA2V_BR_MAX_DRAW, &nsd, fx, SA2V_BR_MAX_DRAW, &nfx, pf, SA2V_BR_MAX_DRAW, &nf, pt, SA2V_BR_MAX_DRAW, &nt, &bx, &by, &bw, &bh)
    for (int rs = 2; rs <= 3; rs++) for (int r = 0; r < rs; r++) {
        const int it = sa2v_bossatkreward_item(r);
        for (int cl = 0; cl < 2; cl++) {
            sa2v_bossatkreward_state st = { r, rs, cl };
            int wx, wy, ww, wh; sa2v_bossatkreward_window_rect(r, rs, &wx, &wy, &ww, &wh);
            const int tot = LAYOUT(st, it, 300u);
            CHECK(tot == nb + nsd + nfx + nf + nt && tot > 0 && bx == wx && by == wy && bw == 300 && bh == 140);
            CHECK(nsd == 1 && sd[0].spr == sa2v_shopui_item_portrait(it, 1) && sd[0].x == bx + SA2V_RW_PX && sd[0].y == by + SA2V_RW_PY);
            for (int i = 0; i < nb; i++) CHECK(pb[i].x >= bx && pb[i].x + pb[i].w <= bx + bw && pb[i].y >= by && pb[i].y + pb[i].h <= by + bh);
            int stamps = 0, clear_lbl = 0;
            for (int i = 0; i < nf; i++) {
                CHECK(pf[i].x >= bx && pf[i].x + pf[i].w <= bx + bw && pf[i].y >= by && pf[i].y + pf[i].h <= by + bh);
                stamps += pf[i].spr == PZ_STAMP_CLEARED; clear_lbl += (pf[i].spr == PZ_LBL_CLEAR || pf[i].spr == PZ_RS_F_CLEAR);
            }
            CHECK(stamps == (cl ? 1 : 0));                                           // CLEARED only when the Boss Attack is done
            CHECK(clear_lbl == 0);                                                   // "CLEAR THIS MISSION" is not shown here
            CHECK(nt > 0 && nt <= 40);                                               // the hint row ("Clear Boss Attack: ...")
            const int cx0 = bx + SA2V_RW_COL, cr = bx + bw - SA2V_RW_RM;
            for (int i = 0; i < nt; i++) { CHECK(pt[i].spr >= PZ_FW0 && pt[i].spr < PZ_FW0 + 94); CHECK(pt[i].x >= cx0 - 2 && pt[i].x + pt[i].w <= cr + 2 && pt[i].y >= by + 110 && pt[i].y + pt[i].h <= by + bh); }
            /* the shine: a SPECIAL costume gleams while not cleared, stops when cleared */
            int any = 0; for (unsigned ms = 0; ms < 1200; ms += 30) { LAYOUT(st, it, ms); any += nfx > 0; if (cl) CHECK(nfx == 0); }
            CHECK(cl ? any == 0 : any > 0);
            for (unsigned ms = 0; ms < 1200; ms += 60) { LAYOUT(st, it, ms);
                for (int i = 0; i < nfx; i++) { const int m = fx[i].spr == PZ_SHINE ? 0 : SA2V_RW_FX_MARGIN; CHECK(fx[i].x >= bx + SA2V_RW_PX - m && fx[i].x + fx[i].w <= bx + SA2V_RW_PX + 70 + m && fx[i].y >= by + SA2V_RW_PY - m && fx[i].y + fx[i].h <= by + SA2V_RW_PY + 70 + m); } }
        }
    }
    { sa2v_bossatkreward_state st = { 0, 2, 0 }; CHECK(LAYOUT(st, -1, 0) == 0); CHECK(LAYOUT(st, (int)sa2v_shop_catalog_count, 0) == 0);
      sa2v_bossatkreward_state off = { 2, 2, 0 }; CHECK(LAYOUT(off, sa2v_bossatkreward_item(2), 0) == 0);                       // row 2 not on screen with two rows: nothing
      CHECK(sa2v_bossatkreward_layout(&st, sa2v_bossatkreward_item(0), 0, NULL, pb, SA2V_BR_MAX_DRAW, &nb, sd, SA2V_BR_MAX_DRAW, &nsd, fx, SA2V_BR_MAX_DRAW, &nfx, pf, SA2V_BR_MAX_DRAW, &nf, pt, SA2V_BR_MAX_DRAW, &nt, 0, 0, 0, 0) == 0); }   // no font: nothing

    /* ---- the gate + the game's state out of a memory image */
    G = calloc(1, 0x02000000u);
    sa2v_bossatkreward_state st = { 9, 9, 9 };
    sa2v_options_defaults(&sa2v_opt, SA2V_MODE_MODERN);
    CHECK(sa2v_opt.mission_rewards && sa2v_opt.emblem_shop && sa2v_is_definitive());
    screen(14, 12, 2, 0, 0, 0, 0, 0);
    CHECK(sa2v_bossatkreward_read(G, &st) && st.row == 0 && st.rows_shown == 2 && st.cleared == 0);
    screen(14, 12, 2, 1, 0, 1, 0, 0); CHECK(sa2v_bossatkreward_read(G, &st) && st.row == 1 && st.cleared == 0);      // Dark Side: its own byte (+1); Hero's is not Dark's
    screen(14, 12, 2, 0, 0, 1, 0, 0); CHECK(sa2v_bossatkreward_read(G, &st) && st.row == 0 && st.cleared == 1);
    screen(14, 12, 2, 1, 0, 0, 1, 0); CHECK(sa2v_bossatkreward_read(G, &st) && st.row == 1 && st.cleared == 1);
    screen(14, 12, 2, 2, 1, 1, 1, 0); CHECK(sa2v_bossatkreward_read(G, &st) && st.row == 2 && st.rows_shown == 3 && st.cleared == 0);
    screen(14, 12, 2, 2, 1, 1, 1, 1); CHECK(sa2v_bossatkreward_read(G, &st) && st.row == 2 && st.cleared == 1);
    screen(14, 12, 2, 2, 0, 0, 0, 0); CHECK(!sa2v_bossatkreward_read(G, &st));                                       // row 2 but the Last story is not cleared: the row does not exist
    screen(14, 12, 2, 3, 1, 0, 0, 0); CHECK(!sa2v_bossatkreward_read(G, &st));                                       // row 3 = the Boss Select page (not a Boss Attack)
    screen(14, 12, 2, -1, 1, 0, 0, 0); CHECK(!sa2v_bossatkreward_read(G, &st));
    for (int sub = 0; sub < 8; sub++) { screen(14, 12, sub, 0, 0, 0, 0, 0); CHECK(sa2v_bossatkreward_read(G, &st) == (sub == 2)); CHECK(sa2v_bossatkreward_want_preload(G) == (sub <= 1)); }   // only the settled rows; preload during the slide-in
    for (int menu = 0; menu < 20; menu++) { screen(14, menu, 2, 0, 0, 0, 0, 0); CHECK(sa2v_bossatkreward_read(G, &st) == (menu == 12)); }   // not on the story select (2), stage select (3), main menu (1), ...
    for (int mode = 0; mode < 30; mode++) { screen(mode, 12, 2, 0, 0, 0, 0, 0); CHECK(sa2v_bossatkreward_read(G, &st) == (mode == 14)); }
    screen(14, 12, 2, 0, 0, 0, 0, 0); wrf(SA2V_BR_ALPHA, 0.5f); CHECK(!sa2v_bossatkreward_read(G, &st));            // mid-fade: nothing
    wrf(SA2V_BR_ALPHA, 0.0f); CHECK(!sa2v_bossatkreward_read(G, &st)); wrf(SA2V_BR_ALPHA, 1.0f); CHECK(sa2v_bossatkreward_read(G, &st));
    wr32(SA2V_BR_STRUCT_PP, 0); CHECK(!sa2v_bossatkreward_read(G, &st));
    /* gate off: classic versions (Sonic Adventure 2: Battle / Sonic Adventure 2) draw nothing, load nothing; each option alone also switches it off */
    for (int m = SA2V_MODE_VANILLA; m < SA2V_MODE_COUNT; m++) {
        sa2v_options_defaults(&sa2v_opt, m); screen(14, 12, 2, 0, 0, 1, 1, 0);
        CHECK(!sa2v_bossatkreward_read(G, &st) && !sa2v_bossatkreward_want_preload(G));
        screen(14, 12, 1, 0, 0, 1, 1, 0); CHECK(!sa2v_bossatkreward_want_preload(G));
        sa2v_opt.mission_rewards = 1; sa2v_opt.emblem_shop = 1;                       // even with both options forced on, the version alone keeps it off
        screen(14, 12, 2, 0, 0, 1, 1, 0); CHECK(!sa2v_bossatkreward_read(G, &st));
    }
    sa2v_options_defaults(&sa2v_opt, SA2V_MODE_MODERN); screen(14, 12, 2, 0, 0, 0, 0, 0);
    sa2v_opt.mission_rewards = 0; CHECK(!sa2v_bossatkreward_read(G, &st) && !sa2v_bossatkreward_want_preload(G)); sa2v_opt.mission_rewards = 1;
    sa2v_opt.emblem_shop = 0; CHECK(!sa2v_bossatkreward_read(G, &st)); sa2v_opt.emblem_shop = 1;
    CHECK(sa2v_bossatkreward_read(G, &st));
    free(G);
    printf("test_bossatkreward: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
