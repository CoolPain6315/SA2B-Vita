/* test_prizeui.c: PRIZE window layout and .reg parsing (pure part of sa2v_prizeui.c) on a synthetic region table. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_prizeui.h"
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void fake(pz_regions *r) {
    memset(r, 0, sizeof *r); r->npages = 1; r->pw[0] = 1024; r->ph[0] = 2048;
    for (int i = 0; i < PZ_COUNT; i++) {
        pz_region *q = &r->spr[i]; q->page = 0; q->x = (uint16_t)((i % 20) * 24); q->y = (uint16_t)((i / 20) * 40); q->w = 20; q->h = 36; q->cy = 18; q->adv = 14;
    }
    r->spr[PZ_WHITE].w = r->spr[PZ_WHITE].h = 8; r->spr[PZ_DRV0].w = 29; r->spr[PZ_DRV0].h = 50;
    for (int i = 0; i < 4; i++) { r->spr[PZ_DRV0 + i].w = 29; r->spr[PZ_DRV0 + i].h = 50; r->spr[PZ_LBL_DRV0 + i].w = 160; }
    for (int i = PZ_LBL_H_REWARD; i <= PZ_LBL_H_WON; i++) { r->spr[i].w = 60; r->spr[i].h = 26; r->spr[i].cy = 12; }   /* the baked 16 px heading labels */
    for (int i = PZ_TAG_COSTUME; i <= PZ_TAG_UNLOCK; i++) { r->spr[i].w = 120; r->spr[i].h = 18; }
    r->spr[PZ_PFRAME].w = r->spr[PZ_PFRAME].h = 64;
    for (int i = 0; i < 3; i++) { r->spr[PZ_TAG_BAR0 + i].w = i == 1 ? 4 : 8; r->spr[PZ_TAG_BAR0 + i].h = 18; }
    for (int i = 0; i < 3; i++) { r->spr[PZ_TAG_PBAR0 + i].w = i == 1 ? 4 : 8; r->spr[PZ_TAG_PBAR0 + i].h = 18; }
    r->spr[PZ_TAB_O].w = r->spr[PZ_TAB_B].w = r->spr[PZ_TAB_WON_O].w = 110; r->spr[PZ_TAB_O].h = r->spr[PZ_TAB_B].h = 34;
    r->spr[PZ_RS_BAND].w = 256; r->spr[PZ_RS_BAND].h = 64;
    r->spr[PZ_RS_H_PRIZE28].w = 93; r->spr[PZ_RS_H_PRIZE28].h = 32;
    r->spr[PZ_RS_H_YOUWON26].w = 147; r->spr[PZ_RS_H_YOUWON26].h = 30;
    r->spr[PZ_RS_H_PRIZE26].w = 84; r->spr[PZ_RS_H_PRIZE26].h = 30;
    r->spr[PZ_RS_K_SHOP9].w = 106; r->spr[PZ_RS_K_SHOP9].h = 15;
    r->spr[PZ_RS_K_SHOP8].w = 96; r->spr[PZ_RS_K_SHOP8].h = 14;
    r->spr[PZ_RS_LBL_UNLOCKS8].w = 51; r->spr[PZ_RS_LBL_UNLOCKS8].h = 14;
    r->spr[PZ_RS_F_LOSE].w = 106; r->spr[PZ_RS_F_LOSE].h = 14;
    r->spr[PZ_RS_F_TOTAL].w = 72; r->spr[PZ_RS_F_TOTAL].h = 15;
    r->spr[PZ_RS_RING].w = 36; r->spr[PZ_RS_RING].h = 40;
    r->spr[PZ_RS_CHIP_L].w = 8; r->spr[PZ_RS_CHIP_L].h = 44; r->spr[PZ_RS_CHIP_M].w = 4; r->spr[PZ_RS_CHIP_M].h = 44; r->spr[PZ_RS_CHIP_R].w = 8; r->spr[PZ_RS_CHIP_R].h = 44;
    r->spr[PZ_STAMP_CLEARED].w = PZ_STAMP_W; r->spr[PZ_STAMP_CLEARED].h = PZ_STAMP_H;
    for (int i = 0; i < PZ_RS_FBI_N; i++) { r->spr[PZ_RS_FBI0 + i].w = 18; r->spr[PZ_RS_FBI0 + i].h = 26; r->spr[PZ_RS_FBI0 + i].adv = 14; r->spr[PZ_RS_FBI0 + i].cy = 12; }
}
static void to_reg(const pz_regions *r, uint8_t *b, unsigned long *n) {
    uint8_t *p = b; memcpy(p, "PZR1", 4); p += 4;
    uint32_t ns = PZ_COUNT, np = (uint32_t)r->npages; memcpy(p, &ns, 4); p += 4; memcpy(p, &np, 4); p += 4;
    for (int i = 0; i < r->npages; i++) { memcpy(p, &r->pw[i], 2); memcpy(p + 2, &r->ph[i], 2); p += 4; }
    for (int i = 0; i < PZ_COUNT; i++) { const pz_region *q = &r->spr[i]; memcpy(p, q, 14); p += 14; }   /* same field order, little endian */
    *n = (unsigned long)(p - b);
}

int main(void) {
    static pz_regions r, back; static uint8_t buf[PZ_COUNT * 14 + 64]; unsigned long n;
    fake(&r); to_reg(&r, buf, &n);
    CHECK(pz_parse_reg(buf, n, &back) && back.npages == 1 && back.spr[PZ_FW0 + 5].adv == 14 && back.spr[PZ_RING].w == r.spr[PZ_RING].w);
    CHECK(!pz_parse_reg(buf, n - 1, &back) && !pz_parse_reg(buf, 5, &back));
    buf[4]++; CHECK(!pz_parse_reg(buf, n, &back)); buf[4]--;
    buf[12 + 4 + 2] = 0xFF; buf[12 + 4 + 3] = 0xFF; CHECK(!pz_parse_reg(buf, n, &back));   /* region x off the page */

    char t[96];
    pz_ring_text(500, t, sizeof t); CHECK(!strcmp(t, "+500")); pz_ring_text(2000, t, sizeof t); CHECK(!strcmp(t, "+2,000")); pz_ring_text(9999999, t, sizeof t); CHECK(!strcmp(t, "+9999,999") || !strcmp(t, "+9,999,999"));
    pz_count_text(5, t, sizeof t); CHECK(!strcmp(t, "x5"));
    sa2v_prize_t p; memset(&p, 0, sizeof p); p.drives[2] = 1; p.rings = 160; pz_loss_text(&p, t, sizeof t); CHECK(!strcmp(t, "x1 Run, 160 Rings"));
    p.drives[3] = 3; p.rings = 1000; pz_loss_text(&p, t, sizeof t); CHECK(!strcmp(t, "x3 Power, x1 Run, 1,000 Rings") || !strcmp(t, "x1 Run, x3 Power, 1,000 Rings"));
    memset(&p, 0, sizeof p); pz_loss_text(&p, t, sizeof t); CHECK(!strcmp(t, "-"));

    CHECK(pz_text_w(&r, 0, "x5") == 28 && pz_text_w(&r, 1, "a b") == 14 + 6 + 14);
    pz_sprite o[PZ_MAX_DRAW]; int bx, by, bw, bh;
    sa2v_prize_t w; memset(&w, 0, sizeof w); w.drives[2] = 5; w.rings = 500;
    pz_view v; memset(&v, 0, sizeof v); v.win = w; v.portrait = -1;
    int c = pz_layout(&r, &v, o, PZ_MAX_DRAW, &bx, &by, &bw, &bh);
    CHECK(bx == PZ_WIN_X && bw == PZ_WIN_W && by == PZ_WIN_TOP && bh > 80 && bh < 200);
    { int band = 0, head = 0, ring = 0;
      for (int i = 0; i < c; i++) { band += o[i].spr == PZ_RS_BAND; head += o[i].spr == PZ_RS_H_PRIZE28; ring += o[i].spr == PZ_RS_RING; }
      CHECK(band == 1 && head == 1 && ring == 1); }
    int drv = 0; for (int i = 0; i < c; i++) drv += o[i].spr == PZ_DRV0 + 2;
    CHECK(drv == 1 && c < 60);
    for (int i = 0; i < c; i++) { CHECK(o[i].x >= bx - 3 && o[i].x + o[i].w <= bx + bw + 3 && o[i].y >= by && o[i].y + o[i].h <= by + bh); if (!(o[i].y + o[i].h <= by + bh)) printf("dbg spr %d x%d y%d w%d h%d box %d %d %d %d\n", o[i].spr, o[i].x, o[i].y, o[i].w, o[i].h, bx, by, bw, bh); }
    v.has_lose = 1; sa2v_prize_t l; memset(&l, 0, sizeof l); l.drives[2] = 1; l.rings = 160; v.lose = l;
    int bh0 = bh;
    int c2 = pz_layout(&r, &v, o, PZ_MAX_DRAW, &bx, &by, &bw, &bh);
    CHECK(c2 > c && bh > bh0);
    v.karate = 1; for (int i = 0; i < 4; i++) v.win.drives[i] = (uint8_t)(i + 1); v.unlock = "Dark Chao Walker"; v.portrait = 3;
    int c3 = pz_layout(&r, &v, o, PZ_MAX_DRAW, &bx, &by, &bw, &bh);
    { int shop = 0, chip = 0, port = 0, flose = 0;
      for (int i = 0; i < c3; i++) { shop += o[i].spr == PZ_RS_K_SHOP9; chip += (o[i].spr >= PZ_RS_CHIP_L && o[i].spr <= PZ_RS_CHIP_R); port += o[i].spr == PZ_PORT0 + 3; flose += o[i].spr == PZ_RS_F_LOSE; }
      CHECK(by == PZ_WIN_TOP_KARATE && c3 < PZ_MAX_DRAW && by + bh <= 460);
      CHECK(shop == 1 && chip == 3 && port == 1 && flose == 1); }
    /* a long loss value stays inside the panel (shrunk to fit its line) */
    { v.karate = 0; v.unlock = NULL; v.portrait = -1; memset(&v.lose, 0, sizeof v.lose); v.lose.drives[3] = 4; v.lose.drives[2] = 2; v.lose.drives[0] = 1; v.lose.rings = 1000;
      int c4 = pz_layout(&r, &v, o, PZ_MAX_DRAW, &bx, &by, &bw, &bh);
      for (int i = 0; i < c4; i++) { CHECK(o[i].x >= bx - 3 && o[i].x + o[i].w <= bx + bw + 3 && o[i].y >= by && o[i].y + o[i].h <= by + bh); if (!(o[i].x >= bx - 3 && o[i].x + o[i].w <= bx + bw + 3 && o[i].y >= by && o[i].y + o[i].h <= by + bh)) printf("dbg spr %d x%d y%d w%d h%d box %d %d %d %d\n", o[i].spr, o[i].x, o[i].y, o[i].w, o[i].h, bx, by, bw, bh); } }
    /* results card (YOU WON! / PRIZE, 196 wide at (944, 452), NO lose lines, Ring Total row; CLEARED stamp ONLY when unlock != NULL) */
    { pz_view u; memset(&u, 0, sizeof u); u.win = w; u.popup = 1; u.won = 1; u.show_total = 1; u.total = 12345; u.portrait = -1; u.has_lose = 1; u.anim_ms = 2000u;
      int c5 = pz_layout(&r, &u, o, PZ_MAX_DRAW, &bx, &by, &bw, &bh);
      { int won = 0, stamp = 0, flose = 0, ftot = 0;
        for (int i = 0; i < c5; i++) { won += o[i].spr == PZ_RS_H_YOUWON26; stamp += o[i].spr == PZ_STAMP_CLEARED; flose += o[i].spr == PZ_RS_F_LOSE; ftot += o[i].spr == PZ_RS_F_TOTAL; }
        CHECK(bx + bw == 944 && by + bh == PZ_POPUP_BOTTOM && bw == RS_CC_W && won == 1 && ftot == 1 && flose == 0 && stamp == 0); }   /* no unlock -> NO stamp, NO lose row */
      for (int i = 0; i < c5; i++) CHECK(o[i].x >= bx - 3 && o[i].x + o[i].w <= bx + bw + 3 && o[i].y >= by && o[i].y + o[i].h <= by + bh);
      /* with unlock: 56 px portrait card + stamp appears only after RS_SLAM_START_MS (850 ms), centred on portrait */
      u.unlock = "Chaos"; u.portrait = 0; u.anim_ms = 500u;
      { int st0 = 0; const int ca = pz_layout(&r, &u, o, PZ_MAX_DRAW, &bx, &by, &bw, &bh);
        for (int i = 0; i < ca; i++) st0 += o[i].spr == PZ_STAMP_CLEARED; CHECK(st0 == 0); }
      u.anim_ms = 2000u;
      { int st1 = 0, port = 0, px0 = 0, py0 = 0, sx0 = 0, sy0 = 0, sw0 = 0, sh0 = 0;
        const int cb = pz_layout(&r, &u, o, PZ_MAX_DRAW, &bx, &by, &bw, &bh);
        for (int i = 0; i < cb; i++) {
            if (o[i].spr == PZ_PORT0) { port++; px0 = o[i].x; py0 = o[i].y; CHECK(o[i].w == RS_CC_UNLOCK_PIC && o[i].h == RS_CC_UNLOCK_PIC); }
            if (o[i].spr == PZ_STAMP_CLEARED) { st1++; sx0 = o[i].x; sy0 = o[i].y; sw0 = o[i].w; sh0 = o[i].h; }
        }
        CHECK(port == 1 && st1 == 1 && sw0 == PZ_STAMP_W * RS_CC_STAMP_K100 / 100 && sh0 == PZ_STAMP_H * RS_CC_STAMP_K100 / 100);
        CHECK(abs((sx0 + sw0 / 2) - (px0 + RS_CC_UNLOCK_PIC / 2)) <= 1 && abs((sy0 + sh0 / 2) - (py0 + RS_CC_UNLOCK_PIC / 2)) <= 1); }
      u.unlock = NULL; u.portrait = -1;
      { int prize = 0, won = 0; u.won = 0; const int c6 = pz_layout(&r, &u, o, PZ_MAX_DRAW, NULL, NULL, NULL, NULL);
        for (int i = 0; i < c6; i++) { prize += o[i].spr == PZ_RS_H_PRIZE26; won += o[i].spr == PZ_RS_H_YOUWON26; } CHECK(prize == 1 && won == 0); }
      int bh1 = bh; u.show_total = 0; pz_layout(&r, &u, o, PZ_MAX_DRAW, &bx, &by, &bw, &bh); CHECK(bh < bh1);
      int h0 = pz_hud_layout(&r, 1234, 0, o, PZ_MAX_DRAW); CHECK(h0 >= 6 && h0 < 20);
      int l = 0, m = 0, rr = 0, dg = 0; for (int i = 0; i < h0; i++) { l += o[i].spr == PZ_RB_L; m += o[i].spr == PZ_RB_M; rr += o[i].spr == PZ_RB_R; dg += o[i].spr >= PZ_FD0 && o[i].spr < PZ_FD0 + 11; }
      CHECK(l == 1 && m == 1 && rr == 1 && dg == 5);   /* "1,234": 5 glyphs inside the box */
      int h1 = pz_hud_layout(&r, 9999999, 0, o, PZ_MAX_DRAW); CHECK(h1 > h0);
      int bx0 = 960, bx1 = 0; for (int i = 0; i < h1; i++) { if (o[i].spr >= PZ_RB_L && o[i].spr <= PZ_RB_R) { if (o[i].x < bx0) bx0 = o[i].x; if (o[i].x + o[i].w > bx1) bx1 = o[i].x + o[i].w; } }
      for (int i = 0; i < h1; i++) if (o[i].spr >= PZ_FD0) CHECK(o[i].x >= bx0 && o[i].x + o[i].w <= bx1);   /* digits stay inside the stretched box, 7 digits too */
      CHECK(bx0 == 18);
      for (int i = 0; i < h1; i++) CHECK(o[i].x >= 0 && o[i].x + o[i].w <= 960 && o[i].y >= 0 && o[i].y + o[i].h <= 544);
      CHECK(pz_hud_layout(&r, 5, 0, o, 2) == 2);
      { int n0 = pz_hud_layout(&r, 1234, pz_toast_dy(56, 0, 0, 0), o, PZ_MAX_DRAW); int top = 9999, bot = 0;   /* entrance: starts fully above the top edge */
        for (int i = 0; i < n0; i++) if (o[i].spr >= PZ_RB_L && o[i].spr <= PZ_RB_R) { if (o[i].y < top) top = o[i].y; if (o[i].y + o[i].h > bot) bot = o[i].y + o[i].h; }
        CHECK(bot <= 0 && top < 0);
        CHECK(pz_toast_dy(56, 300, 0, 0) == 0 && pz_toast_dy(56, 150, 0, 0) < pz_toast_dy(56, 50, 0, 0)); } }
    CHECK(pz_hud_area_visible(1) && pz_hud_area_visible(2) && pz_hud_area_visible(3) && pz_hud_area_visible(7));
    CHECK(!pz_hud_area_visible(4) && !pz_hud_area_visible(5) && !pz_hud_area_visible(8) && !pz_hud_area_visible(9) && !pz_hud_area_visible(10));
    CHECK(!pz_hud_area_visible(6));
    CHECK(pz_hud_kindergarten_hall(0.0f, 40.6f) && !pz_hud_kindergarten_hall(0.0f, 0.6f) && !pz_hud_kindergarten_hall(-1.1f, -13.0f));   /* Principal door approach (z < 8) hidden */
    CHECK(pz_hud_kindergarten_hall(0.0f, 157.7f) && pz_hud_kindergarten_hall(14.2f, 79.5f) && pz_hud_kindergarten_hall(0.0f, 201.3f));   /* door approach + Principal end stay visible */
    CHECK(pz_hud_kindergarten_hall(0.7f, 80.0f) && pz_hud_kindergarten_hall(-9.2f, 20.0f) && pz_hud_kindergarten_hall(12.0f, 79.5f));   /* walking up to the doors stays visible */
    { const float near_cam[3] = { 0.0f, 20.0f, 40.0f }, far_cam[3] = { 600.0f, 20.0f, 900.0f };
      CHECK(pz_hud_kindergarten_hall_cam(0.0f, 0.0f, 20.0f, near_cam) && !pz_hud_kindergarten_hall_cam(14.2f, 0.0f, 79.5f, far_cam)); }
    CHECK(!pz_hud_kindergarten_hall(42.7f, 42.7f) && !pz_hud_kindergarten_hall(72.9f, -11.9f) && pz_hud_kindergarten_hall(0.0f, 129.9f) && !pz_hud_kindergarten_hall(57.3f, 56.3f) && !pz_hud_kindergarten_hall3(57.3f, 100.0f, 56.3f) && pz_hud_kindergarten_hall3(16.6f, 0.0f, 74.7f));
    CHECK(pz_hud_area_transition(0, 0, 5, 7));                      /* first Chao World entry */
    CHECK(!pz_hud_area_transition(5, 7, 5, 7));                     /* same room: no repeated toast */
    CHECK(pz_hud_area_transition(5, 7, 5, 1));                      /* a different garden gets its own toast */
    CHECK(pz_hud_area_transition(5, 1, 5, 8));                      /* excluded room resets the next visible-room toast */
    CHECK(!pz_hud_area_transition(5, 8, 5, 8));                     /* no repeat while inside */
    CHECK(pz_hud_area_transition(14, 8, 5, 8));                     /* returning from a menu counts as a new entry */
    /* PT5b item 15: the HUD pack loads while the fade still covers the screen, never on the area-change frame, never outside Chao World */
    CHECK(pz_hud_preload_now(5, 90, 7, 2, 1, 255));                 /* lobby, 2 stable frames, black */
    CHECK(pz_hud_preload_now(5, 90, 1, 10, 1, 0xC0));               /* garden, fade at the threshold */
    CHECK(pz_hud_preload_now(5, 90, 6, 5, 1, 255));                 /* Kindergarten (the hallway HUD needs it later) */
    CHECK(!pz_hud_preload_now(5, 90, 7, 0, 1, 255) && !pz_hud_preload_now(5, 90, 7, 1, 1, 255));   /* the area-change frame / next frame */
    CHECK(!pz_hud_preload_now(5, 90, 7, 10, 1, 0xBF) && !pz_hud_preload_now(5, 90, 7, 10, 1, 0));  /* screen visible: old HUD path */
    CHECK(!pz_hud_preload_now(5, 90, 7, 60, 1, 255));               /* from the HUD settle on, the HUD path owns the load */
    CHECK(!pz_hud_preload_now(5, 90, 7, 10, 0, 255));               /* no player yet */
    CHECK(!pz_hud_preload_now(1, 90, 7, 10, 1, 255) && !pz_hud_preload_now(5, 13, 7, 10, 1, 255));  /* not the in-level loop / not Chao World */
    CHECK(!pz_hud_preload_now(5, 90, 8, 10, 1, 255) && !pz_hud_preload_now(5, 90, 10, 10, 1, 255)); /* excluded rooms, karate */
    /* PT5c item 1: the pt5ctest CHAOSPAWN trace: area 7 frames 117-119 pos (0, 0, 0) status 0x1 (sunk in the pad), frame 120 y 3.09 status 0x22 */
    CHECK(pz_hud_preload_wait_spawn(1, 0.0f, 0.0f, 0.0f, 0x1u, 2));          /* sunk at the origin: wait (this was the 144-241 ms frozen frame) */
    CHECK(!pz_hud_preload_wait_spawn(1, 0.0f, 3.09f, 0.0f, 0x22u, 3));       /* on the pad: go */
    CHECK(!pz_hud_preload_wait_spawn(1, 0.0f, 0.0f, 0.0f, 0x3u, 2));         /* at the origin but on object collision: go */
    CHECK(!pz_hud_preload_wait_spawn(1, 0.0f, 0.0f, 0.0f, 0x1u, PZ_PRELOAD_SPAWN_MAX));   /* never later than the cap */
    CHECK(!pz_hud_preload_wait_spawn(1, 14.2f, 0.0f, 79.5f, 0x1u, 2));       /* any other spawn (garden teleporters, doors): unchanged */
    CHECK(!pz_hud_preload_wait_spawn(0, 0.0f, 0.0f, 0.0f, 0x1u, 2));         /* no position: unchanged */
    CHECK(pz_layout(&r, &v, o, 5, NULL, NULL, NULL, NULL) == 5);   /* capped, never overruns */
    /* with the real baked region table (SA2V_PRIZE_REG=path to sa2v_prize.reg, optional): every reskin1215 window variant fits inside its panel */
    { const char *e = getenv("SA2V_PRIZE_REG"); FILE *f = e ? fopen(e, "rb") : NULL;
      if (f) {
          static uint8_t rb[16384]; const unsigned long rn = fread(rb, 1, sizeof rb, f); fclose(f);
          static pz_regions rr; CHECK(pz_parse_reg(rb, rn, &rr));
          static const char *const NAMES[] = { "Chaos", "Tikal", "Chao Walker", "Dark Chao Walker" };
          for (int karate = 0; karate < 2; karate++) for (int nd = 1; nd <= 4; nd++) for (int variant = 0; variant < 8; variant++) {
              pz_view u; memset(&u, 0, sizeof u); u.karate = karate; for (int i = 0; i < nd; i++) u.win.drives[(i + 2) % 4] = (uint8_t)(3 + i); u.win.rings = variant & 1 ? 2500 : 300;
              u.has_lose = variant >> 1 & 1; u.lose.drives[2] = 2; u.lose.drives[0] = 1; u.lose.drives[3] = 3; u.lose.rings = variant & 1 ? 830 : 100;
              u.portrait = variant >> 2 & 1 ? 3 : -1; u.unlock = variant >> 2 & 1 ? NAMES[3] : NULL;
              static pz_sprite q[PZ_MAX_DRAW]; int qx, qy, qw, qh; const int cq = pz_layout(&rr, &u, q, PZ_MAX_DRAW, &qx, &qy, &qw, &qh);
              CHECK(cq > 0 && qx == PZ_WIN_X && qw == PZ_WIN_W && qy == (karate ? PZ_WIN_TOP_KARATE : PZ_WIN_TOP) && qy + qh <= 460 && qy >= 112);
              { pz_view pu2 = u; pu2.popup = 1; pu2.won = variant & 1; pu2.show_total = 1; pu2.total = 1234567; pu2.anim_ms = 2000u; int px, py, pw2, ph2; static pz_sprite pq[PZ_MAX_DRAW];
                const int cp2 = pz_layout(&rr, &pu2, pq, PZ_MAX_DRAW, &px, &py, &pw2, &ph2);
                int stc = 0; for (int i = 0; i < cp2; i++) stc += pq[i].spr == PZ_STAMP_CLEARED;
                CHECK(stc == (pu2.unlock ? 1 : 0));
                CHECK(cp2 > 0 && px + pw2 == 944 && py + ph2 == PZ_POPUP_BOTTOM && pw2 == RS_CC_W && py > 40);
                for (int i = 0; i < cp2; i++) { CHECK(pq[i].x >= px - 4 && pq[i].x + pq[i].w <= px + pw2 + 4 && pq[i].y >= py - 2 && pq[i].y + pq[i].h <= py + ph2 + 2); } }
              CHECK(qx >= 788 && qx + qw <= 950 && (!karate || qy >= 124) && qy + qh <= 460);
              for (int i = 0; i < cq; i++) CHECK(q[i].x >= qx - 4 && q[i].x + q[i].w <= qx + qw + 4 && q[i].y >= qy - 2 && q[i].y + q[i].h <= qy + qh + 2);
          }
      } }
    /* toast: slides in from below (ease-out), holds, slides out (ease-in, -1 when finished); the select window fades in */
    { const int sl = 200;
      CHECK(pz_toast_dy(sl, 0, 0, 0) == sl);                                   /* starts fully below */
      CHECK(pz_toast_dy(sl, PZ_TOAST_MS, 0, 0) == 0 && pz_toast_dy(sl, 5000, 0, 0) == 0);   /* holds in place */
      int prev = sl + 1, mono = 1; for (unsigned t = 0; t <= PZ_TOAST_MS; t += 10) { const int d = pz_toast_dy(sl, t, 0, 0); if (d > prev) mono = 0; prev = d; }
      CHECK(mono);
      CHECK(pz_toast_dy(sl, 0, 0, 0) - pz_toast_dy(sl, 50, 0, 0) > pz_toast_dy(sl, 200, 0, 0) - pz_toast_dy(sl, 250, 0, 0));   /* ease-out: fast first, slow end */
      CHECK(pz_toast_dy(sl, 6000, 1, 0) == 0 && pz_toast_dy(sl, 6000, 1, PZ_TOAST_MS) == -1);
      prev = -1; mono = 1; for (unsigned t = 0; t < PZ_TOAST_MS; t += 10) { const int d = pz_toast_dy(sl, 6000, 1, t); if (d < prev) mono = 0; prev = d; }
      CHECK(mono && prev <= sl);
      CHECK(pz_toast_dy(sl, 100, 1, 0) > 0 && pz_toast_dy(sl, 100, 1, 0) < sl);   /* closed while still sliding in: continues from where it is */
      CHECK(pz_fade256(0) == 0 && pz_fade256(PZ_FADE_MS) == 256 && pz_fade256(9999) == 256 && pz_fade256(PZ_FADE_MS / 2) == 128); }
    printf("test_prizeui: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
