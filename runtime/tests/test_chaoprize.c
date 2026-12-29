/* test_chaoprize.c: Chao prizes core: table vs rewards.py, consolation, ring clamp, Drive Power on a fake guest memory.
 * Usage: build/test_chaoprize [path to tools/chao_rewards/rewards.py]  (default ../tools/chao_rewards/rewards.py; runs python3) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_chaoprize.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static const char *CAT[] = { "Beginner", "Jewel", "Challenge", "Hero", "Dark" };

int main(int argc, char **argv) {
    const char *py = argc > 1 ? argv[1] : "../tools/chao_rewards/rewards.py";
    /* 1. every entry of rewards.py (win and consolation) == the C table and rule */
    char cmd[600];
    snprintf(cmd, sizeof cmd, "python3 -c \"import sys,runpy; sys.argv=['r']; "
        "import importlib.util as u; s=u.spec_from_file_location('rw','%s'); m=u.module_from_spec(s); s.loader.exec_module(m); "
        "[print(g,n,lv or 0,*[d.get(k,0) for k in 'YPGR'],rg,*[c.get(k,0) for k in 'YPGR'],cr) for g,n,lv,d,rg in m.rows() for c,cr in [m.consolation(d,rg)]]\"", py);
    FILE *f = popen(cmd, "r");
    CHECK(f != NULL);
    char line[256]; int n = 0, kar = 0; int course[5] = { 0 }; char lastname[5][64] = { "" };
    while (f && fgets(line, sizeof line, f)) {
        char grp[32], name[96]; int lv, w[4], rg, c[4], cr;
        /* name may hold spaces: parse from the right */
        char *p = line; char *sp = strchr(p, ' '); *sp = 0; strcpy(grp, p); p = sp + 1;
        int fields[12], nf = 0; char *end = p + strlen(p); while (end > p && (end[-1] == '\n')) *--end = 0;
        for (int i = 0; i < 11; i++) { char *q = strrchr(p, ' '); fields[11 - i] = atoi(q + 1); *q = 0; nf++; }
        strcpy(name, p); lv = fields[1]; for (int i = 0; i < 4; i++) w[i] = fields[2 + i]; rg = fields[6]; for (int i = 0; i < 4; i++) c[i] = fields[7 + i]; cr = fields[11];
        (void)nf; (void)lv;
        sa2v_prize_t win, con;
        if (!strcmp(grp, "Karate")) {
            CHECK(sa2v_chaoprize_karate(kar, &win)); kar++;
        } else {
            int cat = -1; for (int i = 0; i < 5; i++) if (!strcmp(grp, CAT[i])) cat = i;
            CHECK(cat >= 0);
            if (strcmp(lastname[cat], name)) { if (lastname[cat][0]) course[cat]++; strcpy(lastname[cat], name); }
            CHECK(sa2v_chaoprize_lookup(cat, course[cat], fields[1], &win)); n++;
        }
        CHECK(win.rings == (uint32_t)rg);
        for (int i = 0; i < 4; i++) CHECK(win.drives[i] == w[i]);
        sa2v_chaoprize_consolation(&win, &con);
        CHECK(con.rings == (uint32_t)cr);
        for (int i = 0; i < 4; i++) CHECK(con.drives[i] == c[i]);
    }
    if (f) pclose(f);
    CHECK(n == SA2V_RACE_PRIZE_COUNT && kar == SA2V_KARATE_PRIZE_COUNT);
    { sa2v_prize_t p; CHECK(!sa2v_chaoprize_lookup(0, 9, 1, &p)); CHECK(!sa2v_chaoprize_karate(7, &p)); }
    /* fixed spot checks */
    { sa2v_prize_t p, q;
      CHECK(sa2v_chaoprize_lookup(SA2V_PRIZE_CAT_BEGINNER, 0, 1, &p) && p.drives[0] == 3 && p.rings == 300);
      sa2v_chaoprize_consolation(&p, &q); CHECK(q.drives[0] == 1 && q.rings == 100);
      CHECK(sa2v_chaoprize_lookup(SA2V_PRIZE_CAT_CHALLENGE, 11, 0, &p) && p.rings == 2500);
      sa2v_chaoprize_consolation(&p, &q); CHECK(q.drives[2] == 3 && q.rings == 830);
      CHECK(SA2V_KARATE_ROUND_RINGS == 100); }

    /* 2. rings clamp */
    { static uint8_t mem[0x01950000]; int32_t t;
      t = 100; memcpy(mem + SA2V_GUEST_TOTAL_RINGS, &t, 4);
      CHECK(sa2v_chaoprize_add_rings(mem, 500) == 600);
      t = 9999000; memcpy(mem + SA2V_GUEST_TOTAL_RINGS, &t, 4);
      CHECK(sa2v_chaoprize_add_rings(mem, 3000) == 9999999);
      memcpy(&t, mem + SA2V_GUEST_TOTAL_RINGS, 4); CHECK(t == 9999999);
      CHECK(sa2v_chaoprize_add_rings(mem, 1) == 9999999);
      CHECK(sa2v_chaoprize_add_rings(mem, -20000000) == 0);

      /* 3. pending drives (capped at SA2V_PRIZE_PENDING_CAP = 10, FIFO drop-oldest) */
      sa2v_chaoprize_pending_clear();
      sa2v_prize_t p = { { 1, 2, 3, 4 }, 0 };
      sa2v_chaoprize_pending_add_prize(&p); sa2v_chaoprize_pending_add(2, 2);
      /* 10 added then 2 Run -> oldest 2 evicted (1 Swim + 1 Fly), leaving 0 Swim, 1 Fly, 5 Run, 4 Power = 10 total */
      CHECK(sa2v_chaoprize_pending_get(0) == 0 && sa2v_chaoprize_pending_get(1) == 1 && sa2v_chaoprize_pending_get(2) == 5 && sa2v_chaoprize_pending_get(3) == 4 && sa2v_chaoprize_pending_get(9) == 0);
      CHECK(sa2v_chaoprize_game_colour(0) == 0 && sa2v_chaoprize_game_colour(1) == 3 && sa2v_chaoprize_game_colour(2) == 1 && sa2v_chaoprize_game_colour(3) == 2);
      for (int i = 0; i < 4; i++) CHECK(sa2v_chaoprize_prize_idx(sa2v_chaoprize_game_colour(i)) == i);
      CHECK(sa2v_chaoprize_pending_total() == 10);
      { int32_t c = 3; memcpy(mem + SA2V_CARRY_BASE0 + SA2V_CARRY_COUNT, &c, 4);   /* 3 entries already (animals) */
        int32_t keep[2] = { 7, 99 }; memcpy(mem + SA2V_CARRY_BASE0 + SA2V_CARRY_LIST + 16, keep, 8); }
      CHECK(sa2v_chaoprize_flush_pending_to_inventory(mem) == 7);
      { int32_t c, e[2]; memcpy(&c, mem + SA2V_CARRY_BASE0 + SA2V_CARRY_COUNT, 4); CHECK(c == 10);
        memcpy(e, mem + SA2V_CARRY_BASE0 + SA2V_CARRY_LIST + 16, 8); CHECK(e[0] == 7 && e[1] == 99);   /* old entries untouched */
        memcpy(e, mem + SA2V_CARRY_BASE0 + SA2V_CARRY_LIST + 8 * 3, 8); CHECK(e[0] == 0x18 && e[1] == 0x1E);   /* first remaining: Fly = id 0x18 */
        memcpy(e, mem + SA2V_CARRY_BASE0 + SA2V_CARRY_LIST + 8 * 4, 8); CHECK(e[0] == 0x16 && e[1] == 0x1E);   /* then Run = id 0x16 */ }
      CHECK(sa2v_chaoprize_pending_total() == 3);
      CHECK(sa2v_chaoprize_flush_pending_to_inventory(mem) == 0);   /* full: nothing moves */
      { int32_t z = 0; memcpy(mem + SA2V_CARRY_BASE0 + SA2V_CARRY_COUNT, &z, 4); }   /* a stage start reset the count */
      CHECK(sa2v_chaoprize_flush_pending_to_inventory(mem) == 10 && sa2v_chaoprize_pending_total() == 0);   /* 7 returned + 3 -> all 10 listed */
      sa2v_chaoprize_listed_clear();
      sa2v_chaoprize_pending_add(0, 2);
      CHECK(sa2v_chaoprize_take_one() == 0 && sa2v_chaoprize_take_one() == 0 && sa2v_chaoprize_take_one() == -1);
      /* flush_to_max respects garden free-slot limit */
      sa2v_chaoprize_pending_add(1, 5);
      { int32_t z = 0; memcpy(mem + SA2V_CARRY_BASE0 + SA2V_CARRY_COUNT, &z, 4); }
      CHECK(sa2v_chaoprize_flush_to_max(mem, SA2V_CARRY_BASE0, 2) == 2 && sa2v_chaoprize_pending_total() == 3);
      sa2v_chaoprize_listed_clear(); sa2v_chaoprize_pending_clear();
      CHECK(sa2v_chaoprize_plan(1, 0) == SA2V_PRIZE_PLAN_SPAWN && sa2v_chaoprize_plan(3, 5) == SA2V_PRIZE_PLAN_SPAWN && sa2v_chaoprize_plan(0x12, 5) == SA2V_PRIZE_PLAN_NONE && sa2v_chaoprize_plan(0x12, 2) == SA2V_PRIZE_PLAN_LIST);
    }

    /* 4. Drive Power on a fake guest memory holding the original table bytes */
    { static uint8_t mem[0x00900000];
      static const int16_t rows[4][10] = {
        { 1, 0, 24, 0, 0, 0, 0, 40, 20, 0 }, { 1, 0, 0, 0, 24, 0, 0, 40, 20, 0 },
        { 1, 0, 0, 0, 0, 24, 0, 40, 20, 0 }, { 1, 0, 0, 24, 0, 0, 0, 40, 20, 0 } };
      uint8_t orig[1000]; memset(orig, 0x5A, sizeof orig);
      memcpy(orig + 21 * 20, rows, 80);
      memcpy(mem + 0x008A6240, orig, 1000);
      CHECK(sa2v_chaoprize_drive_power(mem, 0) == 0 && !memcmp(mem + 0x008A6240, orig, 1000));   /* off = untouched */
      CHECK(sa2v_chaoprize_drive_power(mem, 1) == 1);
      int16_t v[4][10]; memcpy(v, mem + SA2V_DRIVE_TABLE_ROW21, 80);
      CHECK(v[0][0] == 1 && v[0][1] == 0 && v[0][2] == 48 && v[0][7] == 80 && v[0][8] == 40 && v[3][3] == 48);   /* x2 */
      CHECK(!memcmp(mem + 0x008A6240, orig, 21 * 20) && !memcmp(mem + 0x008A6240 + 25 * 20, orig + 25 * 20, 1000 - 500));   /* other rows untouched */
      CHECK(sa2v_chaoprize_drive_power(mem, 1) == 0);   /* same setting: nothing to do */
      CHECK(sa2v_chaoprize_drive_power(mem, 2) == 1);   /* x3 from the originals, not from x2 */
      memcpy(v, mem + SA2V_DRIVE_TABLE_ROW21, 80);
      CHECK(v[0][2] == 72 && v[0][7] == 100 && v[0][8] == 60 && v[1][4] == 72 && v[2][5] == 72 && v[0][0] == 1);   /* 120 capped at 100 */
      CHECK(sa2v_chaoprize_drive_power(mem, 0) == 1 && !memcmp(mem + 0x008A6240, orig, 1000));   /* x1 restores the bytes */
      CHECK(sa2v_chaoprize_drive_power(mem, 0) == 0);
      /* foreign bytes are left alone */
      mem[SA2V_DRIVE_TABLE_ROW21 + 4] ^= 0xFF;
      uint8_t before[80]; memcpy(before, mem + SA2V_DRIVE_TABLE_ROW21, 80);
      CHECK(sa2v_chaoprize_drive_power(mem, 2) == -1 && !memcmp(before, mem + SA2V_DRIVE_TABLE_ROW21, 80));
    }
    /* 5. Lucky roll ~25 %, Magnet step */
    { sa2v_chaoprize_seed(12345); int hit = 0; for (int i = 0; i < 100000; i++) hit += sa2v_chaoprize_lucky_roll();
      CHECK(hit > 24000 && hit < 26000);
      float p[3] = { 0, 0, 0 }; const float t[3] = { 100, 0, 0 };
      CHECK(sa2v_chaoprize_magnet_step(p, t) == 1 && p[0] > 9.99f && p[0] < 10.01f);
      for (int i = 0; i < 60; i++) sa2v_chaoprize_magnet_step(p, t);
      CHECK(p[0] == 100.0f);   /* snapped */
      float far[3] = { 0, 0, 0 }; const float t2[3] = { 200, 0, 0 };
      CHECK(sa2v_chaoprize_magnet_step(far, t2) == 0 && far[0] == 0.0f);   /* outside the radius */ }
    /* 6. awards: race and karate (flags, mapping, double pay is the game side's latch), log line, rings */
    { static uint8_t mem[0x01950000]; char line[200]; int32_t t = 0;
      memcpy(mem + SA2V_GUEST_TOTAL_RINGS, &t, 4);
      while (sa2v_chaoprize_take_one() >= 0) {}
      sa2v_chaoprize_listed_clear();
      CHECK(!sa2v_chaoprize_award_race(mem, 0, 0, 2, 1, 0, line, sizeof line));                      /* prizes off */
      CHECK(sa2v_chaoprize_award_race(mem, SA2V_PRIZE_F_ON, 0, 2, 1, 0, line, sizeof line));         /* Mushroom Forest level 2 win */
      CHECK(!strcmp(line, "CHAOPRIZE race cat=0 course=2 level=1 place=0 -> Y0 P0 G4 R0 +400"));
      memcpy(&t, mem + SA2V_GUEST_TOTAL_RINGS, 4); CHECK(t == 400 && sa2v_chaoprize_pending_get(2) == 4);
      CHECK(!sa2v_chaoprize_award_race(mem, SA2V_PRIZE_F_ON, 0, 2, 1, 3, line, sizeof line));        /* lost, losing prizes off */
      CHECK(sa2v_chaoprize_award_race(mem, SA2V_PRIZE_F_ON | SA2V_PRIZE_F_LOSE, 1, 9, 4, 5, line, sizeof line));   /* Diamond 5, lost */
      CHECK(strstr(line, "-> Y0 P0 G2 R0 +330") != NULL);
      CHECK(sa2v_chaoprize_award_race(mem, SA2V_PRIZE_F_ON, 2, 0, 11, 0, line, sizeof line) && strstr(line, "+2500"));   /* Ultimate Rival */
      CHECK(!sa2v_chaoprize_award_race(mem, SA2V_PRIZE_F_ON, 5, 0, 0, 0, line, sizeof line));         /* party: none */
      CHECK(!sa2v_chaoprize_award_race(mem, SA2V_PRIZE_F_ON, 1, 3, 0, 0, line, sizeof line));         /* bad course */
      CHECK(sa2v_chaoprize_award_karate(mem, SA2V_PRIZE_F_ON, 0, 1, line, sizeof line) && strstr(line, "+100"));
      CHECK(sa2v_chaoprize_award_karate(mem, SA2V_PRIZE_F_ON, 1, 3, line, sizeof line) && strstr(line, "R5") && strstr(line, "+3000"));
      CHECK(!sa2v_chaoprize_award_karate(mem, SA2V_PRIZE_F_ON, 2, 3, line, sizeof line));
      CHECK(sa2v_chaoprize_award_karate(mem, SA2V_PRIZE_F_ON | SA2V_PRIZE_F_LOSE, 2, 3, line, sizeof line) && strstr(line, "+1000"));
      CHECK(!sa2v_chaoprize_award_karate(mem, 0, 1, 3, line, sizeof line));
      for (int c = 0; c < 6; c++) for (int co = 0; co < 14; co++) for (int l = 0; l < 13; l++) {   /* every legal race key maps into the table */
          int a, b, d, ok = sa2v_chaoprize_map_race(c, co, l, &a, &b, &d); sa2v_prize_t p;
          if (ok) CHECK(sa2v_chaoprize_lookup(a, b, d, &p)); }
    }
    /* 7. flush into another carried block (the player's group), carried counts, last-award record */
    { static uint8_t mem[0x01950000]; const uint32_t blk = SA2V_CARRY_BASE0 + 0xB4; unsigned c[4];
      while (sa2v_chaoprize_take_one() >= 0) {}
      sa2v_chaoprize_listed_clear();
      sa2v_chaoprize_pending_add(1, 2); sa2v_chaoprize_pending_add(3, 1);   /* 2 Fly, 1 Power pending */
      CHECK(sa2v_chaoprize_flush_to(mem, blk) == 3);
      int32_t n; memcpy(&n, mem + blk + SA2V_CARRY_COUNT, 4); CHECK(n == 3);
      int32_t e[2]; memcpy(e, mem + blk + SA2V_CARRY_LIST, 8); CHECK(e[0] == 0x18);   /* Fly = game colour 3 */
      memcpy(&n, mem + SA2V_CARRY_BASE0 + SA2V_CARRY_COUNT, 4); CHECK(n == 0);   /* the other block untouched */
      sa2v_chaoprize_pending_add(0, 4);
      sa2v_chaoprize_carried(mem, blk, c); CHECK(c[0] == 4 && c[1] == 2 && c[2] == 0 && c[3] == 1);
      sa2v_chaoprize_listed_clear();
      unsigned s0 = sa2v_chaoprize_last.serial; char line[200]; int32_t t = 0; memcpy(mem + SA2V_GUEST_TOTAL_RINGS, &t, 4);
      CHECK(sa2v_chaoprize_award_race(mem, SA2V_PRIZE_F_ON, 0, 0, 0, 0, line, sizeof line) && sa2v_chaoprize_last.serial == s0 + 1 && sa2v_chaoprize_last.won == 1 && sa2v_chaoprize_last.prize.rings == 300);
      CHECK(sa2v_chaoprize_award_race(mem, SA2V_PRIZE_F_ON | SA2V_PRIZE_F_LOSE, 0, 0, 0, 3, line, sizeof line) && sa2v_chaoprize_last.won == 0 && sa2v_chaoprize_last.prize.rings == 100);
    }
    /* the player's position for the magnet is CharObj1 + 0x14; the word at +0x34 (heap garbage in the hand test 6d crash) is never followed */
    { static uint8_t mem[0x01DEA700]; const uint32_t co1 = 0x00100000u; float pp[3] = { -1, -1, -1 };
      uint32_t v = 0;
      CHECK(!sa2v_chaoprize_player_pos(mem, pp));                                   /* no player */
      v = co1; memcpy(mem + 0x01DEA6C0u, &v, 4);
      const float pos[3] = { 11.0f, 22.0f, 33.0f }; memcpy(mem + co1 + 0x14, pos, 12);
      v = 0x702e335fu; memcpy(mem + co1 + 0x34, &v, 4);                              /* the crash's word */
      CHECK(sa2v_chaoprize_player_pos(mem, pp) && pp[0] == 11.0f && pp[1] == 22.0f && pp[2] == 33.0f);
      v = 0x7ffffff0u; memcpy(mem + 0x01DEA6C0u, &v, 4); CHECK(!sa2v_chaoprize_player_pos(mem, pp)); }   /* outside guest RAM */
    printf("test_chaoprize: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
