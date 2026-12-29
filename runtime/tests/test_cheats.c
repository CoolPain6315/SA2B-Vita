/* test_cheats.c: native/sa2v_cheats.c on a fake guest image: lives held, digits skipped, emblem flags = 180, shop owns. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "sa2v_guestcall.h"
#include "sa2v_cheats.h"
#include "sa2v_options.h"
#include "sa2v_shop.h"
#define CHECK(e) do { ++checks; if (!(e)) { ++failed; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)
static unsigned checks, failed;
#define MEMSZ 0x02000000u
int sa2v_bootstage_unlock_all;
extern unsigned sa2v_cheats_digits_hidden;
static int real_calls;
void *__real_sub_44eb00(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_calls++; return m; }
void *__wrap_sub_44eb00(void *, uint32_t, void *);
static uint8_t ST[4096];
int sa2v_shopnotify_menu_idle(uint32_t gm, uint32_t m, uint32_t s) { (void)gm; (void)m; (void)s; return 1; }
static int set_n, set_ok = 1; static uint32_t set_m;
int sa2v_shopnotify_emerald_set_mask(uint32_t m) { set_m = m; set_n += set_ok; return set_ok; }
int sa2v_shopnotify_emerald_ready(int key) { return key >= 0; }
static int real_death;
void *__real_sub_562a20(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_death++; return m; }
void *__wrap_sub_562a20(void *, uint32_t, void *);

/* count the flags 0x445A40 counts (AUDIT_EMBLEMS.md): 145 + 22 + 13 */
static int count_emblems(const uint8_t *g) {
    int n = 0;
    for (unsigned i = 0; i < 29; i++) { const uint32_t lv = gc_rd32(g + 0x173D080u + 4u * i); for (unsigned m = 0; m < 5; m++) n += g[0x1DEC638u + 0xC4u * lv + m] != 0; }
    for (unsigned lv = 60; lv <= 61; lv++) for (unsigned m = 0; m < 5; m++) n += g[0x1DEC638u + 0xC4u * lv + m] != 0;
    for (uint32_t a = 0x1DEF824u; a <= 0x1DEF828u; a++) n += g[a] != 0;
    for (uint32_t a = 0x1DEF831u; a <= 0x1DEF834u; a++) n += g[a] != 0;
    n += g[0x1DEF5BCu] != 0; n += g[0x1DEF5C9u] != 0; n += g[0x1DEF5D6u] != 0;
    for (uint32_t a = 0x1DEFA8Du; a <= 0x1DEFA99u; a++) n += g[a] != 0;
    return n;
}
int main(void) {
    uint8_t *G = calloc(1, MEMSZ);
    /* the table of 29 level ids (distinct, < 62, none of 60/61) */
    for (unsigned i = 0; i < 29; i++) gc_wr32(G + 0x173D080u + 4u * i, i + 1u);
    /* lives */
    gc_wr16(G + SA2V_LIVES_ADDR, 2); gc_wr16(G + SA2V_LIVES_ADDR + 2, 0);
    sa2v_cheats_frame_mem(G, MEMSZ, 0, 0, 0);
    CHECK(gc_rd16(G + SA2V_LIVES_ADDR) == 2 && gc_rd16(G + SA2V_LIVES_ADDR + 2) == 0);   /* off: untouched */
    sa2v_cheats_frame_mem(G, MEMSZ, 1, 0, 0);
    CHECK(gc_rd16(G + SA2V_LIVES_ADDR) == 99 && gc_rd16(G + SA2V_LIVES_ADDR + 2) == 99);
    gc_wr16(G + SA2V_LIVES_ADDR, 98);                                                    /* a death */
    sa2v_cheats_frame_mem(G, MEMSZ, 1, 0, 0);
    CHECK(gc_rd16(G + SA2V_LIVES_ADDR) == 99);
    CHECK(!sa2v_bootstage_unlock_all);                                                   /* lives alone never blocks saves */
    sa2v_cheats_frame_mem(G, 0x1000u, 1, 0, 0);                                          /* tiny address space: no write */
    /* digit draw */
    sa2v_opt.infinite_lives = 0;
    gc_wr32(ST + GC_EAX, SA2V_LIFE_NUM_OBJ); gc_wr32(ST + GC_ESP, 0x1F00000u); gc_wr32(G + 0x1F00000u, 0x44E000u);
    CHECK(__wrap_sub_44eb00(ST, 0, G) == G && real_calls == 1 && gc_rd32(ST + GC_ESP) == 0x1F00000u);   /* off: drawn */
    sa2v_opt.infinite_lives = 1;
    CHECK(__wrap_sub_44eb00(ST, 0, G) == G && real_calls == 1 && gc_rd32(ST + GC_ESP) == 0x1F00004u && sa2v_cheats_digits_hidden == 1);
    gc_wr32(ST + GC_ESP, 0x1F00000u); gc_wr32(ST + GC_EAX, 0x173B41Cu);                   /* another number (rings): drawn */
    __wrap_sub_44eb00(ST, 0, G);
    CHECK(real_calls == 2 && gc_rd32(ST + GC_ESP) == 0x1F00000u && sa2v_cheats_digits_hidden == 1);
    /* immortal Chao: task 0x10000 -> work 0x11000 -> data 0x12000 */
    gc_wr32(G + 0x10034u, 0x11000u); gc_wr32(G + 0x1105Cu, 0x12000u); gc_wr16(G + 0x1208Au, 0);
    extern unsigned sa2v_cheats_deaths_blocked;
    CHECK(sa2v_cheats_chao_immortal_mem(G, MEMSZ, 0x10000u) == 1 && gc_rd16(G + 0x1208Au) == 1);
    gc_wr16(G + 0x1208Au, 500); sa2v_cheats_chao_immortal_mem(G, MEMSZ, 0x10000u); CHECK(gc_rd16(G + 0x1208Au) == 500);
    CHECK(sa2v_cheats_chao_immortal_mem(G, MEMSZ, 0) == 0 && sa2v_cheats_chao_immortal_mem(G, 0x1000u, 0x10000u) == 0);
    sa2v_opt.chao_immortal = 1; gc_wr16(G + 0x1208Au, 0);
    gc_wr32(ST + GC_ESI, 0x10000u); gc_wr32(ST + GC_ESP, 0x1F00000u);
    real_death = 0; sa2v_opt.chao_immortal = 0;
    CHECK(__wrap_sub_562a20(ST, 0, G) == G && real_death == 1 && gc_rd32(ST + GC_ESP) == 0x1F00000u);   /* off: the stock check runs */
    sa2v_opt.chao_immortal = 1;
    CHECK(__wrap_sub_562a20(ST, 0, G) == G && real_death == 1 && gc_rd32(ST + GC_ESP) == 0x1F00004u && gc_rd16(G + 0x1208Au) == 1 && sa2v_cheats_deaths_blocked == 1);
    /* emblems */
    CHECK(count_emblems(G) == 0);
#ifndef SA2V_NO_CHEATS
    sa2v_cheats_frame_mem(G, MEMSZ, 0, 0, 1);
    CHECK(count_emblems(G) == 180 && G[0x1DEC60E] == 180 && sa2v_bootstage_unlock_all == 1);
    /* unlock-all alone: save protection on, emblems untouched */
    sa2v_bootstage_unlock_all = 0; memset(G + 0x1DEC638u, 0, 0x2000);
    sa2v_cheats_frame_mem(G, MEMSZ, 0, 1, 0);
    CHECK(sa2v_bootstage_unlock_all == 1 && count_emblems(G) < 180);
    /* shop: every known item owned only with the cheat */
    sa2v_shop_state st; sa2v_shop_init(&st, 1);
    sa2v_opt.cheat_unlock_all = 0; CHECK(!sa2v_shop_owns(&st, "character.amy"));
    sa2v_opt.cheat_unlock_all = 1; CHECK(sa2v_shop_owns(&st, "character.amy") && !sa2v_shop_owns(&st, "no.such.item"));
    CHECK(sa2v_cheats_nosave() == 1);
    /* shop cheats: gates open, price 0, purchase kept for this run only (no file) */
    { sa2v_opt.cheat_unlock_all = 0; sa2v_shop_ctx cx; memset(&cx, 0, sizeof cx); cx.version = SA2V_MODE_MODERN; cx.emblems = 0;
      const sa2v_shop_item *pick = NULL;
      for (unsigned i = 0; i < sa2v_shop_catalog_count && !pick; i++) { const sa2v_shop_item *it = &sa2v_shop_catalog[i];
          if (it->ready && it->price > 0 && (it->versions & (1u << cx.version)) && !it->variant && it->category != SA2V_SHOP_COSTUME) pick = it; }
      CHECK(pick != NULL);
      if (pick) {
        sa2v_shop_state s2; sa2v_shop_init(&s2, 1);
        sa2v_opt.cheat_shop_free = 0; sa2v_opt.cheat_shop_open = 0;
        CHECK(sa2v_shop_item_state(&s2, &cx, pick) != SA2V_ITEM_BUYABLE);                 /* no emblems: not buyable */
        sa2v_opt.cheat_shop_free = 1;
        CHECK(sa2v_shop_item_state(&s2, &cx, pick) == SA2V_ITEM_BUYABLE || sa2v_shop_item_state(&s2, &cx, pick) == SA2V_ITEM_LOCKED);
        sa2v_opt.cheat_shop_open = 1;
        CHECK(sa2v_shop_item_state(&s2, &cx, pick) == SA2V_ITEM_BUYABLE);                 /* gates open + free */
        const int spent0 = s2.spent;
        CHECK(sa2v_shop_buy(&s2, &cx, pick->id, "/nonexistent/dir/for/test") == SA2V_BUY_OK);   /* nothing written: a bad dir cannot fail it */
        CHECK(s2.spent == spent0 && sa2v_shop_owns(&s2, pick->id));
        sa2v_shop_state s3; sa2v_shop_init(&s3, 1); CHECK(sa2v_shop_owns(&s3, pick->id));   /* kept across a reload of the shop file */
        sa2v_opt.cheat_shop_free = sa2v_opt.cheat_shop_open = 0;
      }
    }
    /* the options exist only in builds with the cheats */
    int found = 0; for (unsigned i = 0; i < sa2v_opt_count; i++) found += !strcmp(sa2v_opt_table[i].key, "cheat_emblems");
    CHECK(found == 1);
#else
    int found = 0; for (unsigned i = 0; i < sa2v_opt_count; i++) found += !strncmp(sa2v_opt_table[i].key, "cheat_", 6);
    CHECK(found == 0 && sa2v_cheats_nosave() == 0);
#endif
#ifndef SA2V_NO_CHEATS
    { unsigned idle = 0; int done = 0, apply = 0; uint32_t m;
      m = sa2v_cheats_emerald_step(0, 1, &idle, &done, &apply); CHECK(!apply && idle == 0);          /* off: nothing */
      for (unsigned i = 0; i + 1 < SA2V_CHEAT_EMERALD_IDLE; i++) { m = sa2v_cheats_emerald_step(1, 1, &idle, &done, &apply); CHECK(!apply); }
      m = sa2v_cheats_emerald_step(1, 0, &idle, &done, &apply); CHECK(!apply && idle == 0);          /* menu left: wait restarts */
      for (unsigned i = 0; i + 1 < SA2V_CHEAT_EMERALD_IDLE; i++) sa2v_cheats_emerald_step(1, 1, &idle, &done, &apply);
      m = sa2v_cheats_emerald_step(1, 1, &idle, &done, &apply); CHECK(apply && m == 0x7Fu);          /* Give All 7 */
      done = 1; m = sa2v_cheats_emerald_step(1, 1, &idle, &done, &apply); CHECK(!apply);             /* once only */
      idle = 119; done = 0; m = sa2v_cheats_emerald_step(2, 1, &idle, &done, &apply); CHECK(apply && m == 0u); /* Reset */
      { unsigned i2 = 0; int d2 = 0, a2 = 0; for (int k = 0; k < 9; k++) sa2v_cheats_emerald_step(2, 1, &i2, &d2, &a2); CHECK(!a2); sa2v_cheats_emerald_step(2, 1, &i2, &d2, &a2); CHECK(a2); }   /* PT5: a third of a second (10 frames) on the idle main menu is enough */
    }
    {   /* Boss Select's open (Jast 12-07): a pending Give All 7 is applied there, once; off = never */
        static uint8_t *g; if (!g) g = calloc(1, 0x0A000000u);
        sa2v_opt.cheat_emeralds = 0; set_n = 0; sa2v_cheats_emerald_now(g); CHECK(set_n == 0);
        sa2v_opt.cheat_emeralds = 1; set_ok = 0; sa2v_cheats_emerald_now(g); CHECK(set_n == 0);   /* not saved: tried again next time */
        set_ok = 1; sa2v_cheats_emerald_now(g); CHECK(set_n == 1 && set_m == 0x7Fu);
        sa2v_cheats_emerald_now(g); CHECK(set_n == 1);
        sa2v_opt.cheat_emeralds = 0; free(g);
    }
#endif
    printf("test_cheats: %u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
