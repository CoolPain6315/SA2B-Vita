/* test_progression.c: unlock progression (Jast 2026-11-04). make -C runtime test-progression
 *   - "character played" read from the save (sa2v_shop_played_mask / sa2v_shop_read_game): Levels[id].Ranks[0]
 *   - the reward UI: costume shops open per played character (Amy / Metal Sonic: character owned), stage and character
 *     items by story milestone, prices (every ready item = 165 emblems)
 *   - Character Select (sa2v_charsel_unlocked): the same played check for the main cast, extras only when owned */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>
#include "../native/sa2v_shop.h"
#include "../native/sa2v_charsel.c"
void sa2v_blankhold_stage_enter(void) {}   /* sa2v_menu.c calls these around its texture loads (black-flash fix); not under test here */
void sa2v_blankhold_stage_leave(void) {}
void sa2v_blankhold_set_memory(const void *memory) { (void)memory; }
int sa2v_skins_voice_selected(int ch) { (void)ch; return 0; }
void sa2v_skins_chao_voice_loading(int active) { (void)active; }

sa2v_options_t sa2v_opt;
int (*sa2v_vfs_redirect)(const char *rel, char *host, size_t cap);
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
uint32_t sa2v_glue_call_on(void *s, uint32_t f, unsigned n, const uint32_t *a) { (void)s; (void)f; (void)n; (void)a; return 0; }
void *__real_sub_428740(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *sub_428470(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *chs_43d630(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *chs_459100(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *chs_43d8e0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *chs_672760(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *chs_676b70(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *chs_438b00(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *chs_531fc0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void sa2v_raceboard_prepare(void *s, void *m) { (void)s; (void)m; }
void (*sa2v_d3d9_diag_log)(const char *);
void sa2v_chunkglue_stage_reset(void) {}
void sa2v_raceboard_stage_reset(void) {}
static char shop_dir[256];
const char *sa2v_shop_game_dir(void) { return shop_dir; }

#define LEVELS 0x01DEC638u
static uint8_t *g;
static void clear_save(void) { memset(g, 0, 0x01DF0000u); gc_wr32(g + CS_SHOP_SLOT, 0); }
static void play(int level) { g[LEVELS + 0xC4u * (unsigned)level] = 1; }   /* Ranks[0] = 1: mission 1 cleared */
static void write_shop(const char *own1, const char *own2) {
    sa2v_shop_state st; sa2v_shop_init(&st, 0);
    if (own1) strcpy(st.own[st.nown++], own1);
    if (own2) strcpy(st.own[st.nown++], own2);
    CHECK(sa2v_shop_save(&st, shop_dir) == 0);
}
static int state(const sa2v_shop_state *st, const sa2v_shop_ctx *cx, const char *id) {
    const sa2v_shop_item *it = sa2v_shop_find(id); CHECK(it != NULL);
    return it ? sa2v_shop_item_state(st, cx, it) : -1;
}
/* every ready item of a category in one state? returns the number of ready items of that category not in `want` */
static int not_in_state(const sa2v_shop_state *st, const sa2v_shop_ctx *cx, int category, int want, int only_char) {
    int bad = 0;
    for (unsigned i = 0; i < sa2v_shop_catalog_count; i++) {
        const sa2v_shop_item *it = &sa2v_shop_catalog[i];
        if (!it->ready || it->variant || it->category != category || (only_char >= 0 && it->character != only_char)) continue;   /* variants: see the challenge tests */
        if (sa2v_shop_item_state(st, cx, it) != want) bad++;
    }
    return bad;
}

int main(void) {
    g = calloc(1, 0x02000000u);
    char base[160]; snprintf(base, sizeof base, "build/test_progression_files/%ld-%d", (long)time(NULL), (int)getpid());
    mkdir("build", 0755); mkdir("build/test_progression_files", 0755); mkdir(base, 0755);
    snprintf(shop_dir, sizeof shop_dir, "%s", base);
    sa2v_opt.emblem_shop = 1; sa2v_opt.charsel_unlock = 1; sa2v_opt.mode = SA2V_MODE_MODERN;
    sa2v_shop_state st; sa2v_shop_ctx cx;

    /* ---- fresh save: nothing played */
    clear_save(); g[0x01DEC60E] = 50;
    sa2v_shop_init(&st, 0); sa2v_shop_read_game(g, SA2V_MODE_MODERN, &cx);
    CHECK(cx.played == 0 && cx.milestones == 0 && cx.emblems == 50);
    CHECK(not_in_state(&st, &cx, SA2V_SHOP_COSTUME, SA2V_ITEM_LOCKED, -1) == 0);        /* every main shop closed */
    CHECK(not_in_state(&st, &cx, SA2V_SHOP_CHARACTER, SA2V_ITEM_LOCKED, -1) == 0);
    CHECK(not_in_state(&st, &cx, SA2V_SHOP_STAGE, SA2V_ITEM_LOCKED, -1) == 0);
    for (int c = SA2V_CH_SONIC; c <= SA2V_CH_ROUGE; c++) CHECK(!sa2v_shop_char_open(&st, &cx, c));
    CHECK(state(&st, &cx, "costume.sonic.scourge") == SA2V_ITEM_HIDDEN && state(&st, &cx, "costume.eggman.gerald") == SA2V_ITEM_HIDDEN);   /* variants wait for their character */
    write_shop(NULL, NULL);
    CHECK(sa2v_charsel_unlocked(g, 0, 0) == 1 && sa2v_charsel_unlocked(g, 0, 1) == 0 && sa2v_charsel_unlocked(g, 0, 7) == 0);   /* own stage char only */
    CHECK(sa2v_charsel_unlocked(g, 0, 0 | SA2V_CS_ALT) == 0 && sa2v_charsel_unlocked(g, 0, 1 | SA2V_CS_ALT) == 0);
    CHECK(sa2v_charsel_unlocked(g, 4, 5 | SA2V_CS_ALT) == 0 && sa2v_charsel_unlocked(g, 6, 6 | SA2V_CS_ALT) == 0);

    /* ---- Sonic only: City Escape (level 3) mission 1 cleared */
    play(3);
    sa2v_shop_read_game(g, SA2V_MODE_MODERN, &cx);
    CHECK(cx.played == (1u << SA2V_CH_SONIC));
    CHECK(sa2v_shop_char_open(&st, &cx, SA2V_CH_SONIC) && !sa2v_shop_char_open(&st, &cx, SA2V_CH_SHADOW));
    CHECK(state(&st, &cx, "costume.sonic.heroes") == SA2V_ITEM_BUYABLE);
    CHECK(state(&st, &cx, "costume.shadow.uekawa") == SA2V_ITEM_LOCKED && state(&st, &cx, "costume.knuckles.uekawa") == SA2V_ITEM_LOCKED);
    CHECK(state(&st, &cx, "costume.amy.adventure") == SA2V_ITEM_LOCKED && state(&st, &cx, "costume.metal.dx") == SA2V_ITEM_LOCKED);
    CHECK(state(&st, &cx, "stage.downtownrace") == SA2V_ITEM_LOCKED && state(&st, &cx, "character.amy") == SA2V_ITEM_LOCKED);
    CHECK(sa2v_charsel_unlocked(g, 0, 0) == 1);                  /* Sonic on City Escape */
    CHECK(sa2v_charsel_unlocked(g, 0, 1) == 0);                  /* Shadow on City Escape: not played */
    CHECK(sa2v_charsel_unlocked(g, 6, 0) == 1 && sa2v_charsel_unlocked(g, 6, 4) == 0);   /* Sonic selectable in a mech stage, Knuckles not */
    sa2v_opt.charsel_unlock = 0; CHECK(sa2v_charsel_unlocked(g, 0, 1) == 1); sa2v_opt.charsel_unlock = 1;   /* switch off = everything */

    /* ---- the other main characters: Shadow (Final Rush 6? level 4 = Radical Highway), mech stages set both forms */
    play(4); play(9); play(11); play(5); play(8);   /* Shadow, Mech Tails, Mech Eggman, Knuckles, Rouge */
    sa2v_shop_read_game(g, SA2V_MODE_MODERN, &cx);
    for (int c = SA2V_CH_SONIC; c <= SA2V_CH_ROUGE; c++) CHECK(sa2v_shop_char_open(&st, &cx, c));
    CHECK((cx.played >> SA2V_CH_MECHTAILS & 1) && (cx.played >> SA2V_CH_MECHEGGMAN & 1));
    CHECK(sa2v_charsel_unlocked(g, 0, 1) == 1 && sa2v_charsel_unlocked(g, 0, 2) == 1 && sa2v_charsel_unlocked(g, 0, 3) == 1);
    CHECK(sa2v_charsel_unlocked(g, 0, 6) == 1 && sa2v_charsel_unlocked(g, 0, 7) == 1 && sa2v_charsel_unlocked(g, 0, 4) == 1 && sa2v_charsel_unlocked(g, 0, 5) == 1);
    CHECK(not_in_state(&st, &cx, SA2V_SHOP_COSTUME, SA2V_ITEM_BUYABLE, SA2V_CH_SHADOW) == 0);
    /* extras stay locked in Character Select until owned, whatever has been played */
    CHECK(sa2v_charsel_unlocked(g, 0, 0 | SA2V_CS_ALT) == 0);
    write_shop("character.amy", NULL);
    CHECK(sa2v_charsel_unlocked(g, 0, 0 | SA2V_CS_ALT) == 1 && sa2v_charsel_unlocked(g, 0, 1 | SA2V_CS_ALT) == 0);
    sa2v_opt.emblem_shop = 0; CHECK(sa2v_charsel_unlocked(g, 0, 0 | SA2V_CS_ALT) == 0); sa2v_opt.emblem_shop = 1;   /* shop off, story rules on: extras stay closed */
    /* Amy's costumes: locked until the character item is owned */
    sa2v_shop_init(&st, 0); clear_save(); g[0x01DEC60E] = 100; g[0x01DEFA93] = 1; g[0x01DEFA94] = 1; g[0x01DEFA95] = 1;
    sa2v_shop_read_game(g, SA2V_MODE_MODERN, &cx);
    CHECK(state(&st, &cx, "costume.amy.adventure") == SA2V_ITEM_LOCKED && state(&st, &cx, "costume.metal.dx") == SA2V_ITEM_LOCKED);
    strcpy(st.own[st.nown++], "character.amy"); strcpy(st.own[st.nown++], "character.metalsonic");
    CHECK(state(&st, &cx, "costume.amy.adventure") == SA2V_ITEM_BUYABLE && state(&st, &cx, "costume.metal.dx") == SA2V_ITEM_BUYABLE);

    /* ---- Hero story done (Dark / Last not): Downtown Race buyable, Chao Walker on sale, Grind Race / Dark Chao Walker not */
    clear_save(); g[0x01DEC60E] = 40; g[0x01DEFA93] = 1; play(3);
    sa2v_shop_init(&st, 0); sa2v_shop_read_game(g, SA2V_MODE_MODERN, &cx);
    CHECK(state(&st, &cx, "stage.downtownrace") == SA2V_ITEM_BUYABLE);
    CHECK(state(&st, &cx, "character.chaowalker") == SA2V_ITEM_LOCKED);                  /* Chao challenge, not a story tier (2026-11-04) */
    CHECK(state(&st, &cx, "character.amy") == SA2V_ITEM_BUYABLE);
    CHECK(state(&st, &cx, "stage.grindrace") == SA2V_ITEM_LOCKED && state(&st, &cx, "character.darkchaowalker") == SA2V_ITEM_LOCKED);
    CHECK(state(&st, &cx, "stage.greenhill") == SA2V_ITEM_LOCKED && state(&st, &cx, "character.tikal") == SA2V_ITEM_LOCKED);

    /* ---- S2 (2026-11-08): two contexts, old save rich / new save empty. A purchase decided on the old context would pass; on the new one it must not */
    { sa2v_shop_ctx rich, fresh; sa2v_shop_state ns; sa2v_shop_init(&ns, 0);
      clear_save(); g[0x01DEC60E] = 120; g[0x01DEFA93] = g[0x01DEFA94] = g[0x01DEFA95] = 1; play(3); play(4); play(5); play(8); play(9); play(11);
      for (unsigned i = 0; i < sa2v_shop_challenge_count; i++) { const sa2v_shop_challenge *c = &sa2v_shop_challenges[i];
          if (c->kind == SA2V_CHAL_MISSION) g[LEVELS + 0xC4u * (unsigned)c->a + (unsigned)c->b - 1u] = 1; }
      sa2v_shop_read_game(g, SA2V_MODE_MODERN, &rich);
      clear_save(); sa2v_shop_read_game(g, SA2V_MODE_MODERN, &fresh);
      const char *ids[] = { "costume.sonic.blaze", "costume.sonic.scourge", "costume.sonic.surge" };
      for (int k = 0; k < 3; k++) {
          sa2v_shop_state a = ns, b = ns;
          CHECK(state(&a, &rich, ids[k]) == SA2V_ITEM_BUYABLE);                              /* the stale context would allow it */
          CHECK(sa2v_shop_buy(&a, &rich, ids[k], shop_dir) == SA2V_BUY_OK);
          CHECK(state(&b, &fresh, ids[k]) == SA2V_ITEM_HIDDEN);                              /* the fresh one: variants of a character not open are HIDDEN (the old buy let HIDDEN through) */
          CHECK(sa2v_shop_buy(&b, &fresh, ids[k], shop_dir) != SA2V_BUY_OK && b.nown == 0 && b.spent == 0);
      } }

    /* ---- all stories done, all characters played, 180 emblems: everything buyable, total cost 165 */
    clear_save(); g[0x01DEC60E] = 180; g[0x01DEFA93] = g[0x01DEFA94] = g[0x01DEFA95] = 1;
    play(3); play(4); play(5); play(8); play(9); play(11);
    sa2v_shop_init(&st, 0);
    for (unsigned i = 0; i < sa2v_shop_challenge_count; i++) {          /* every challenge done: missions + kart in the save, Chao ones in the shop file */
        const sa2v_shop_challenge *ch = &sa2v_shop_challenges[i];
        if (ch->kind == SA2V_CHAL_MISSION) g[LEVELS + 0xC4u * (unsigned)ch->a + (unsigned)ch->b - 1u] = 1;
        else if (ch->kind == SA2V_CHAL_KART) g[0x01DEF5C9u] = 1;
        else strcpy(st.done[st.ndone++], ch->id);
    }
    sa2v_shop_read_game(g, SA2V_MODE_MODERN, &cx);
    int ready_total = 0;
    for (unsigned i = 0; i < sa2v_shop_catalog_count; i++) if (sa2v_shop_catalog[i].ready) ready_total += sa2v_shop_catalog[i].price;
    CHECK(ready_total == 165);
    /* characters and costume shops: Amy / Metal Sonic costumes open only after their character is bought */
    CHECK(not_in_state(&st, &cx, SA2V_SHOP_CHARACTER, SA2V_ITEM_BUYABLE, -1) == 0 && not_in_state(&st, &cx, SA2V_SHOP_STAGE, SA2V_ITEM_BUYABLE, -1) == 0);
    int bought = 0;
    for (int pass = 0; pass < 2; pass++)
        for (unsigned i = 0; i < sa2v_shop_catalog_count; i++) {
            const sa2v_shop_item *it = &sa2v_shop_catalog[i];
            if (!it->ready || sa2v_shop_owns(&st, it->id)) continue;
            if (sa2v_shop_item_state(&st, &cx, it) != SA2V_ITEM_BUYABLE) continue;
            CHECK(sa2v_shop_buy(&st, &cx, it->id, shop_dir) == SA2V_BUY_OK); bought++;
        }
    CHECK(st.spent == 165 && sa2v_shop_balance(&st, &cx) == 180 - 165);
    for (unsigned i = 0; i < sa2v_shop_catalog_count; i++) {
        const sa2v_shop_item *it = &sa2v_shop_catalog[i];
        if (it->ready) CHECK(sa2v_shop_owns(&st, it->id));
    }
    CHECK(bought == 54 + 6 + 3);                                  /* costumes (Surge not ready), characters, stages */
    /* Character Select with everything owned */
    sa2v_shop_load(&st, 0, shop_dir);
    for (int p = 0; p < 8; p++) CHECK(sa2v_charsel_unlocked(g, 0, p) == 1);
    { static const int alt[6] = { 0, 1, 4, 5, 6, 7 };   /* Amy, Metal Sonic, Tikal, Chaos, Chao Walker, Dark Chao Walker */
      for (int i = 0; i < 6; i++) CHECK(sa2v_charsel_unlocked(g, 0, alt[i] | SA2V_CS_ALT) == 1); }

    /* ---- challenges and variants (2026-11-04) */
    {
        clear_save(); g[0x01DEC60E] = 100; play(13);                     /* Sonic played (City Escape mission 1) */
        sa2v_shop_state cs; sa2v_shop_init(&cs, 0); sa2v_shop_ctx c;
        sa2v_shop_read_game(g, SA2V_MODE_MODERN, &c);
        CHECK(state(&cs, &c, "costume.sonic.scourge") == SA2V_ITEM_LOCKED);                         /* visible with its hint, not buyable */
        CHECK(!strcmp(sa2v_shop_challenge_find(sa2v_shop_find("costume.sonic.scourge")->challenge)->hint, "Clear City Escape mission 2"));
        CHECK(state(&cs, &c, "costume.shadow.mephiles") == SA2V_ITEM_HIDDEN);                       /* Shadow not played */
        g[LEVELS + 0xC4u * 13u + 1u] = 1;                                                           /* City Escape mission 2 */
        sa2v_shop_read_game(g, SA2V_MODE_MODERN, &c);
        CHECK(state(&cs, &c, "costume.sonic.scourge") == SA2V_ITEM_BUYABLE && sa2v_shop_find("costume.sonic.scourge")->price == 2);
        CHECK(state(&cs, &c, "costume.sonic.surge") == SA2V_ITEM_LOCKED);                           /* Final Rush m3 not done */
        g[LEVELS + 0xC4u * 30u + 2u] = 1; sa2v_shop_read_game(g, SA2V_MODE_MODERN, &c);
        CHECK(state(&cs, &c, "costume.sonic.surge") == SA2V_ITEM_BUYABLE);                           /* challenge done, ready since 2026-11-04 */
        /* each variant's level / mission */
        { static const struct { const char *id; unsigned level, mission; int ch; } v[] = {
            { "costume.shadow.mephiles", 14, 2, SA2V_CH_SHADOW }, { "costume.shadow.terios", 40, 3, SA2V_CH_SHADOW },
            { "costume.tails.gamma", 24, 5, SA2V_CH_TAILS }, { "costume.eggman.beta", 12, 2, SA2V_CH_EGGMAN },
            { "costume.eggman.gerald", 43, 1, SA2V_CH_EGGMAN },
            { "costume.knuckles.metal", 5, 3, SA2V_CH_KNUCKLES }, { "costume.rouge.metal", 8, 2, SA2V_CH_ROUGE } };
          for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++) {
              clear_save(); g[0x01DEC60E] = 100; play(3); sa2v_shop_read_game(g, SA2V_MODE_MODERN, &c);
              CHECK(state(&cs, &c, v[i].id) == SA2V_ITEM_HIDDEN);
              g[LEVELS + 0xC4u * v[i].level + v[i].mission - 1u] = 1; sa2v_shop_read_game(g, SA2V_MODE_MODERN, &c);   /* mission done, character not played */
              CHECK(state(&cs, &c, v[i].id) == SA2V_ITEM_HIDDEN || v[i].mission == 1);   /* Cannon's Core m1 is Eggman's Ranks[0]: he counts as played */
              c.played |= 1u << v[i].ch;                                                           /* now played */
              CHECK(state(&cs, &c, v[i].id) == SA2V_ITEM_BUYABLE);
              c.cdone = 0; CHECK(state(&cs, &c, v[i].id) == SA2V_ITEM_LOCKED);
          } }
        /* Gemerl: any kart emblem, visible once Metal Sonic is owned */
        clear_save(); g[0x01DEC60E] = 100; sa2v_shop_init(&cs, 0); sa2v_shop_read_game(g, SA2V_MODE_MODERN, &c);
        CHECK(state(&cs, &c, "costume.metal.gemerl") == SA2V_ITEM_HIDDEN);
        strcpy(cs.own[cs.nown++], "character.metalsonic");
        CHECK(state(&cs, &c, "costume.metal.gemerl") == SA2V_ITEM_LOCKED);
        g[0x01DEF5D6u] = 1; sa2v_shop_read_game(g, SA2V_MODE_MODERN, &c);
        CHECK(state(&cs, &c, "costume.metal.gemerl") == SA2V_ITEM_BUYABLE);
        /* extras: Metal Sonic = Metal Harbor m3; Chao ones through the hook */
        sa2v_shop_init(&cs, 0); clear_save(); g[0x01DEC60E] = 100; sa2v_shop_read_game(g, SA2V_MODE_MODERN, &c);
        CHECK(state(&cs, &c, "character.metalsonic") == SA2V_ITEM_LOCKED);
        g[LEVELS + 0xC4u * 10u + 2u] = 1; sa2v_shop_read_game(g, SA2V_MODE_MODERN, &c);
        CHECK(state(&cs, &c, "character.metalsonic") == SA2V_ITEM_BUYABLE);
        { static const struct { const char *id; int kind, a, b; } e[] = { { "character.chaos", 1, 2, -1 }, { "character.tikal", 0, 0, 0 },
                                                                         { "character.chaowalker", 0, 1, 0 }, { "character.darkchaowalker", 1, 1, -1 } };
          for (unsigned i = 0; i < 4; i++) {
              CHECK(state(&cs, &c, e[i].id) == SA2V_ITEM_LOCKED);
              CHECK(sa2v_shop_chao_done(&cs, shop_dir, e[i].kind, e[i].a, e[i].b, 0) == 0);                 /* a loss records nothing */
              const sa2v_shop_item *u = sa2v_shop_chao_unlock(&cs, e[i].kind, e[i].a, e[i].b);
              CHECK(u && !strcmp(u->id, e[i].id));
              CHECK(sa2v_shop_chao_done(&cs, shop_dir, e[i].kind, e[i].a, e[i].b, 1) == 1);
              CHECK(state(&cs, &c, e[i].id) == SA2V_ITEM_BUYABLE);
              CHECK(sa2v_shop_chao_done(&cs, shop_dir, e[i].kind, e[i].a, e[i].b, 1) == 0 && sa2v_shop_chao_unlock(&cs, e[i].kind, e[i].a, e[i].b) == NULL);   /* once */
          }
          CHECK(sa2v_shop_chao_done(&cs, shop_dir, 0, 2, 0, 1) == 0 && sa2v_shop_chao_done(&cs, shop_dir, 1, 3, 2, 1) == 0);   /* Challenge race, a round win: nothing */
          sa2v_shop_state back; CHECK(sa2v_shop_load(&back, 0, shop_dir) == 1 && back.ndone == 4 && !strcmp(back.done[0], "chaos")); }   /* survives a reload */
        /* announce: a mission challenge names the item; the badge stays until highlighted once */
        clear_save(); g[0x01DEC60E] = 100; play(13); sa2v_shop_init(&cs, 0);
        sa2v_shop_read_game(g, SA2V_MODE_MODERN, &c);
        sa2v_shop_news nw;
        CHECK(sa2v_shop_announce_news(&cs, &c, shop_dir, &nw) == 8 && nw.groups == 1 && nw.kind[0] == SA2V_NEWS_SHOP && !strcmp(nw.name[0], "Sonic"));   /* the first look: Sonic's costumes */
        CHECK(sa2v_shop_is_new(&cs, "costume.sonic.trial") && sa2v_shop_any_new(&cs, SA2V_SHOP_COSTUME, SA2V_CH_SONIC, 0) && !sa2v_shop_any_new(&cs, SA2V_SHOP_CHARACTER, -1, 0));
        g[LEVELS + 0xC4u * 13u + 1u] = 1; sa2v_shop_read_game(g, SA2V_MODE_MODERN, &c);
        CHECK(sa2v_shop_announce_news(&cs, &c, shop_dir, &nw) == 1 && nw.groups == 1 && nw.kind[0] == SA2V_NEWS_ITEM && !strcmp(nw.name[0], "Scourge The Hedgehog"));
        CHECK(sa2v_shop_is_new(&cs, "costume.sonic.scourge") && sa2v_shop_any_new(&cs, SA2V_SHOP_COSTUME, SA2V_CH_SONIC, 1) && !sa2v_shop_any_new(&cs, SA2V_SHOP_CHARACTER, -1, 0));   /* variants are costumes: they badge the Costumes tab and their character */
        CHECK(sa2v_shop_announce_news(&cs, &c, shop_dir, &nw) == 0);                                   /* once */
        CHECK(sa2v_shop_clear_new(&cs, "costume.sonic.scourge", shop_dir) == 1 && !sa2v_shop_is_new(&cs, "costume.sonic.scourge") && sa2v_shop_clear_new(&cs, "costume.sonic.scourge", shop_dir) == 0);
        { sa2v_shop_state back; CHECK(sa2v_shop_load(&back, 0, shop_dir) == 1 && !sa2v_shop_is_new(&back, "costume.sonic.scourge") && sa2v_shop_is_new(&back, "costume.sonic.trial") && back.seen_chal != 0); }
    }

    free(g);
    printf("test_progression: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
