/* host test of sa2v_trophies.c: triggers on synthetic guest memory, unlock queue (dedup, known, retry, drop), 30-frame
 * cadence + two-poll debounce, option off, option defaults in every game version. No game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_trophies.h"
#include "sa2v_trophy_id.h"
#include "sa2v_options.h"
static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define MEM 0x1E00000u
static uint8_t *g;
static void w8(uint32_t a, uint8_t v) { g[a] = v; }
static void w32(uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }
static void clear(void) { memset(g, 0, MEM); }
static void fill_table(void) { for (uint32_t i = 0; i < 29; i++) w32(0x173D080u + 4 * i, i + 3); }   /* 29 distinct valid ids */
static void rank_level(uint32_t lv, uint8_t r) { for (int i = 0; i < 5; i++) w8(0x1DEC638u + lv * 0xC4u + (uint32_t)i, r); }

static int calls, fail_ids;
static int fake(int sys_id, int *plat) { calls++; (void)plat; return (fail_ids >> (sys_id - SA2V_TROPHY_ID_BASE)) & 1 ? (int)0x80551616 : 0; }
static char logbuf[4096];
static void lg(const char *l) { strncat(logbuf, l, sizeof logbuf - strlen(logbuf) - 2); strcat(logbuf, "\n"); }

/* TRP header/entry parsing and the TROPCONF.SFM check (pack pre-flight before any system call) */
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void put64(uint8_t *p, uint64_t v) { put32(p, (uint32_t)(v >> 32)); put32(p + 4, (uint32_t)v); }
static void test_pack_checks(void) {
    CHECK(sa2v_trophy_id_valid("SAVP00011") && sa2v_trophy_id_valid(SA2V_TROPHY_COMM_BASE));
    CHECK(!sa2v_trophy_id_valid("SAVP0001") && !sa2v_trophy_id_valid("SAVP000111") && !sa2v_trophy_id_valid("savp00011") && !sa2v_trophy_id_valid(NULL));
    CHECK(!strcmp(SA2V_TROPHY_COMM_BASE, "SAVP00011"));                  /* = VITA_TITLEID (test_make_trp.py checks the CMake file) */
    uint8_t h[0x40 + 0x40 * 3]; memset(h, 0, sizeof h);
    put32(h, 0xDCA24D00u); put32(h + 4, 2); put32(h + 0x10, 3); put32(h + 0x14, 0x40);
    const char *names[3] = { "TROPCONF.SFM", "TROP.SFM", "ICON0.PNG" };
    for (int i = 0; i < 3; i++) { memcpy(h + 0x40 + 0x40 * i, names[i], strlen(names[i])); put64(h + 0x40 + 0x40 * i + 32, 0x100 + 0x10 * i); put64(h + 0x40 + 0x40 * i + 40, 77 + i); }
    uint64_t off = 0, size = 0;
    CHECK(sa2v_trophy_trp_find(h, sizeof h, "TROPCONF.SFM", &off, &size) == 0 && off == 0x100 && size == 77);
    CHECK(sa2v_trophy_trp_find(h, sizeof h, "ICON0.PNG", &off, &size) == 0 && off == 0x120 && size == 79);
    CHECK(sa2v_trophy_trp_find(h, sizeof h, "TROP000.PNG", &off, &size) == -2);
    CHECK(sa2v_trophy_trp_find(h, sizeof h - 1, "ICON0.PNG", &off, &size) == -1);   /* truncated entry table */
    CHECK(sa2v_trophy_trp_find(h, 0x3F, "TROPCONF.SFM", &off, &size) == -1);
    h[0] = 0; CHECK(sa2v_trophy_trp_find(h, sizeof h, "TROPCONF.SFM", &off, &size) == -1); h[0] = 0xDC;
    const char *ok = "<!--Sce-Np-Trophy-Signature: xx-->\n<trophyconf version=\"1.1\" platform=\"psp2\" policy=\"large\">\n <npcommid>SAVP00011_00</npcommid>\n"
                     " <trophy id=\"000\" hidden=\"no\" ttype=\"B\" pid=\"-1\"/>\n</trophyconf>\n";
    int plat = -1; char found[24];
    CHECK(sa2v_trophy_sfm_check(ok, strlen(ok), "SAVP00011_00", &plat, found, sizeof found) == 0 && plat == 0 && !strcmp(found, "SAVP00011_00"));
    CHECK(sa2v_trophy_sfm_check(ok, strlen(ok), "SA2V00001_00", &plat, found, sizeof found) == -2);
    CHECK(sa2v_trophy_sfm_check(ok, strlen(ok), "SAVP00011_0", &plat, found, sizeof found) == -2);
    const char *old = "<trophyconf>\n <npcommid>SA2V00001_00</npcommid>\n <trophy id=\"000\" hidden=\"no\" ttype=\"P\" pid=\"-1\"/>\n</trophyconf>\n";
    CHECK(sa2v_trophy_sfm_check(old, strlen(old), "SAVP00011_00", &plat, found, sizeof found) == -2 && plat == 1 && !strcmp(found, "SA2V00001_00"));
    CHECK(sa2v_trophy_sfm_check("<trophyconf/>", 13, "SAVP00011_00", &plat, found, sizeof found) == -1);
    CHECK(sa2v_trophy_sfm_check(ok, 60, "SAVP00011_00", &plat, found, sizeof found) == -1);   /* cut before the id */
    CHECK(sa2v_trophy_id_base == SA2V_TROPHY_ID_BASE);
}

int main(void) {
    /* setup dialog decisions (render-thread hook) */
    CHECK(sa2v_trophy_dlg_decide(1, 0, 0) == SA2V_TROPHY_DLG_CONTINUE);
    CHECK(SA2V_TROPHY_DLG_CAP_MS == 30000u);                             /* an error popup is aborted within a normal test run */
    CHECK(sa2v_trophy_dlg_decide(1, SA2V_TROPHY_DLG_CAP_MS - 1, 0) == SA2V_TROPHY_DLG_CONTINUE);
    CHECK(sa2v_trophy_dlg_decide(1, SA2V_TROPHY_DLG_CAP_MS, 0) == SA2V_TROPHY_DLG_ABORT);
    CHECK(sa2v_trophy_dlg_decide(1, SA2V_TROPHY_DLG_CAP_MS + 1000, 1) == SA2V_TROPHY_DLG_CONTINUE);
    CHECK(sa2v_trophy_dlg_decide(1, SA2V_TROPHY_DLG_CAP_MS + SA2V_TROPHY_DLG_GRACE_MS, 1) == SA2V_TROPHY_DLG_GIVEUP);
    test_pack_checks();
    CHECK(sa2v_trophy_dlg_decide(2, 500, 0) == SA2V_TROPHY_DLG_FINISH);   /* FINISHED */
    CHECK(sa2v_trophy_dlg_decide(0, 500, 0) == SA2V_TROPHY_DLG_FINISH);   /* NONE: nothing to wait for */
    CHECK(sa2v_trophy_dlg_decide(2, 99999, 1) == SA2V_TROPHY_DLG_FINISH);
    CHECK(!sa2v_trophy_dlg_report_due(4999, 0) && sa2v_trophy_dlg_report_due(5000, 0) && !sa2v_trophy_dlg_report_due(9000, 1));
    g = calloc(1, MEM);
    CHECK(strlen(SA2V_TROPHY_COMM_BASE) == 9 && SA2V_TROPHY_COMM_SET >= 0 && SA2V_TROPHY_COMM_SET < 100);
    CHECK(sa2v_trophy_eval(g) == 0);                                   /* empty memory: nothing */
    CHECK(sa2v_trophy_eval(NULL) == 0);
    CHECK((sa2v_trophy_implemented() & ((1u << 12) | (1u << 13))) == 0 && __builtin_popcount(sa2v_trophy_implemented()) == 13);
    /* emblems */
    w8(0x1DEC60E, 89); CHECK((sa2v_trophy_eval(g) & ((1u << 10) | (1u << 14))) == 0);
    w8(0x1DEC60E, 90); CHECK((sa2v_trophy_eval(g) & ((1u << 10) | (1u << 14))) == (1u << 10));
    w8(0x1DEC60E, 180); CHECK((sa2v_trophy_eval(g) & ((1u << 10) | (1u << 14))) == ((1u << 10) | (1u << 14)));
    clear();
    /* stories, boss attack, kart */
    w8(0x1DEFA93, 1); CHECK(sa2v_trophy_eval(g) == ((1u << 0) | (1u << 3)));
    w8(0x1DEFA94, 1); CHECK(sa2v_trophy_eval(g) == ((1u << 0) | (1u << 3) | (1u << 4)));
    w8(0x1DEFA95, 1); CHECK((sa2v_trophy_eval(g) >> 8 & 1) == 1);
    clear(); w8(0x1DEC60B, 1); CHECK(sa2v_trophy_eval(g) == 0); w8(0x1DEC60B, 2); CHECK(sa2v_trophy_eval(g) == 1);
    clear(); w8(0x1DEFA96, 1); w8(0x1DEFA97, 1); CHECK(((sa2v_trophy_eval(g) >> 5) & 1) == 0); w8(0x1DEFA98, 1); CHECK(((sa2v_trophy_eval(g) >> 5) & 1) == 1);
    clear(); w8(0x1DEF5D6, 1); CHECK(sa2v_trophy_eval(g) == (1u << 9));
    /* A ranks: needs a filled level table; one stage vs all */
    clear(); rank_level(0, 5); CHECK(sa2v_trophy_eval(g) == 0);        /* all-zero table: not "level 0 x 29" */
    fill_table(); rank_level(3, 5); CHECK(sa2v_trophy_eval(g) == (1u << 6));
    w8(0x1DEC638u + 3 * 0xC4u + 4, 4); CHECK(sa2v_trophy_eval(g) == 0);            /* a B in mission 5: no */
    for (uint32_t i = 0; i < 29; i++) rank_level(i + 3, 5);
    CHECK(sa2v_trophy_eval(g) == ((1u << 6) | (1u << 11)));
    rank_level(10, 3); CHECK(sa2v_trophy_eval(g) == (1u << 6));
    w32(0x173D080u + 4, 3); CHECK(sa2v_trophy_eval(g) == 0);            /* duplicate id in the table: treated as unfilled */
    /* Chao: set 0 and set 1 */
    clear();
    const uint32_t c0 = 0x19F6EC4u;
    w8(c0 + 0x80, 1); CHECK(sa2v_trophy_eval(g) == 0);                  /* an unnamed egg */
    w8(c0 + 0x12, 'S'); CHECK(sa2v_trophy_eval(g) == (1u << 1));
    for (int i = 0; i < 5; i++) w8(c0 + 0x30 + (uint32_t)i, 10);
    CHECK(sa2v_trophy_eval(g) == ((1u << 1) | (1u << 2)));
    w8(c0 + 0x30 + 4, 9); CHECK(sa2v_trophy_eval(g) == (1u << 1));
    w8(c0 + 0x80, 6);                                                   /* Hero_Normal alone */
    CHECK(((sa2v_trophy_eval(g) >> 7) & 1) == 0);
    w8(c0 + 0x800 + 0x80, 22);                                          /* Dark_Chaos in slot 1 */
    CHECK(((sa2v_trophy_eval(g) >> 7) & 1) == 1);
    w8(c0 + 0x800 + 0x80, 2);                                           /* a child: neither hero nor dark */
    CHECK(((sa2v_trophy_eval(g) >> 7) & 1) == 0);
    w8(c0 + 0x800 + 0x80, 7); w8(c0 + 23 * 0x800 + 0x80, 0x19); CHECK(((sa2v_trophy_eval(g) >> 7) & 1) == 1);   /* last slot read, Tails-type ignored */
    w32(0x173D06C, 1); CHECK(sa2v_trophy_eval(g) == 0);                 /* the active set is the other one: empty */
    w8(c0 + 0xCA6C + 0x80, 3); w8(c0 + 0xCA6C + 0x12, 'X'); CHECK(sa2v_trophy_eval(g) == (1u << 1));
    w32(0x173D06C, 0xFFFFFFFEu); CHECK(((sa2v_trophy_eval(g) >> 1) & 1) == 1);    /* anything but 1 = first set */
    /* queue */
    sa2v_trophy_reset(); calls = 0;
    sa2v_trophy_unlock(3); sa2v_trophy_unlock(3); sa2v_trophy_unlock(99); sa2v_trophy_unlock(-1); sa2v_trophy_unlock(14);
    CHECK(sa2v_trophy_pending() == 2);
    sa2v_trophy_mark_unlocked(1u << 14); CHECK(sa2v_trophy_pump(fake) == 1 && calls == 1 && sa2v_trophy_pending() == 0);   /* 14 known: skipped */
    sa2v_trophy_unlock(3); CHECK(sa2v_trophy_pending() == 0);           /* delivered: not queued again */
    sa2v_trophy_unlock(14); CHECK(sa2v_trophy_pending() == 0);
    fail_ids = 1 << 5; sa2v_trophy_unlock(5);
    CHECK(sa2v_trophy_pump(fake) == 0 && sa2v_trophy_pending() == 1);   /* failed: queued again */
    CHECK(sa2v_trophy_pump(fake) == 0 && sa2v_trophy_pending() == 1);
    CHECK(sa2v_trophy_pump(fake) == 0 && sa2v_trophy_pending() == 0 && (sa2v_trophy_dropped() >> 5 & 1));   /* third failure: dropped */
    sa2v_trophy_unlock(5); CHECK(sa2v_trophy_pending() == 0);
    for (int i = 0; i < 15; i++) sa2v_trophy_unlock(i);
    CHECK(sa2v_trophy_pending() <= 15);
    /* frame cadence + debounce + option off */
    sa2v_trophy_reset(); sa2v_trophies = 1; clear(); w8(0x1DEC60E, 100);
    for (int i = 0; i < 29; i++) { sa2v_trophies_frame(g); CHECK(sa2v_trophy_pending() == 0); }   /* first poll is the 30th frame */
    sa2v_trophies_frame(g); CHECK(sa2v_trophy_pending() == 0);          /* poll 1: candidate only */
    for (int i = 0; i < 29; i++) sa2v_trophies_frame(g);
    CHECK(sa2v_trophy_pending() == 0);
    sa2v_trophies_frame(g); CHECK(sa2v_trophy_pending() == 1);          /* poll 2: seen twice -> emblem90 queued */
    for (int i = 0; i < 60; i++) sa2v_trophies_frame(g);
    CHECK(sa2v_trophy_pending() == 1);                                  /* no duplicate */
    sa2v_trophy_reset(); clear(); w8(0x1DEC60E, 100);
    sa2v_trophies_poll_now(g); w8(0x1DEC60E, 0); sa2v_trophies_poll_now(g); sa2v_trophies_poll_now(g); CHECK(sa2v_trophy_pending() == 0);   /* flicker: never stable */
    sa2v_trophies = 0; w8(0x1DEC60E, 100); sa2v_trophies_poll_now(g); sa2v_trophies_poll_now(g); sa2v_trophies_poll_now(g); CHECK(sa2v_trophy_pending() == 0);   /* option off: no-op */
    sa2v_trophies = 1;
    /* no-op backend behaviour on the host + log */
    logbuf[0] = 0; sa2v_trophies_init(lg); CHECK(strstr(logbuf, "TROPHY"));
    sa2v_trophy_reset(); sa2v_trophy_unlock(1); sa2v_trophy_pump(fake); CHECK(strstr(logbuf, "TROPHY unlock id=1 (chao_named) ok"));
    CHECK(!strcmp(sa2v_trophy_tag(15), "?") && !strcmp(sa2v_trophy_tag(10), "emblem90"));
    /* option defaults: on in every version, in the table, saved key */
    for (int m = 0; m < SA2V_MODE_COUNT; m++) {
        sa2v_options_t o; sa2v_options_defaults(&o, m);
        CHECK(o.trophies == 1);
    }
    const sa2v_opt_desc *d = NULL;
    for (unsigned i = 0; i < sa2v_opt_count; i++) if (!strcmp(sa2v_opt_table[i].key, "trophies")) d = &sa2v_opt_table[i];
    CHECK(d && d->def[0] == 1 && d->def[1] == 1 && d->def[2] == 1 && d->max == 1);
    free(g);
    printf(fails ? "test_trophies: %d FAILED\n" : "test_trophies: all passed\n", fails);
    return fails != 0;
}
