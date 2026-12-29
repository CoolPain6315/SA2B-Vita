/* test_padscript.c: the scripted pad input (input/sa2v_padscript.c). */
#include <stdio.h>
#include <string.h>
#include "../input/sa2v_padscript.h"
#define CHECK(e) do { ++checks; if (!(e)) { ++failed; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)
static unsigned checks, failed; static char logbuf[2000];
static void lg(const char *l) { strncat(logbuf, l, sizeof logbuf - strlen(logbuf) - 2); strcat(logbuf, "\n"); }

/* the real menu walks' scripts against the real log lines of Vita walk 6 (evidence/menuwalk6-1108-1000/log.txt): which line opens which gate */
static void test_walk_script(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) { printf("test_padscript: %s not found, walk-script check skipped\n", path); return; }
    static char text[16384]; size_t n = fread(text, 1, sizeof text - 1, f); fclose(f); text[n] = 0;
    CHECK(sa2v_padscript_load(text) > 20);
    static const struct { uint64_t ms; const char *line; } L[] = {      /* (ms on the fake clock, real log line) */
        { 12000, "[ 12.944] GFXDIAG HUDTRACE mode 22 state 0 level 0" },
        { 22700, "[ 22.738] GFXDIAG HUDTRACE mode 14 state 0 level 0" },     /* the first mode 14 is NOT the title: no press may follow */
        { 25800, "[ 25.853] GFXDIAG HUDTRACE mode 8 state 0 level 0" },
        { 33700, "[ 33.730] GFXDIAG HUDTRACE mode 14 state 0 level 0" },     /* the title proper */
        { 41000, "[ 41.000] VFS   stat ux0:data/sa2v/save/resource/gd_PC/SAVEDATA/SONIC2B__S10 -> -1" },   /* 'Select a file' scanned */
        { 60000, "[ 58.855] MODS  MENUSTATE mode 14 menu 1 sub 2" },
    };
    unsigned li = 0; int start_before_title = 0, start_after_title = 0, cross_before_select = 0, cross_after_select = 0;
    for (uint64_t t = 1000; t < 90000; t += 20) {
        while (li < sizeof L / sizeof L[0] && L[li].ms <= t) { sa2v_padscript_note_log(L[li].line); li++; }
        const uint32_t b = sa2v_padscript_buttons(t);
        if (b & 0x8) { if (t < 33700) start_before_title++; else start_after_title++; }
        if (b & 0x4000) { if (t < 41000) cross_before_select++; else cross_after_select++; }
    }
    CHECK(start_before_title == 0 && start_after_title > 0);        /* START only on the title proper */
    CHECK(cross_before_select == 0 && cross_after_select > 0);      /* CROSS only after the file screen */
    CHECK(strstr(logbuf, "mark ") != NULL);                         /* the MENUSTATE line ends the CROSS taps and the script goes on to its marks */
}
static void test_direct_script(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) { printf("test_padscript: %s not found, skipped\n", path); return; }
    static char text[16384]; size_t n = fread(text, 1, sizeof text - 1, f); fclose(f); text[n] = 0;
    CHECK(sa2v_padscript_load(text) > 20);
    int pressed_early = 0;
    for (uint64_t t = 1000; t < 30000; t += 20) if (sa2v_padscript_buttons(t)) pressed_early++;
    CHECK(pressed_early == 0 && !strstr(logbuf, "mark "));          /* nothing is pressed before the main menu is up */
    sa2v_padscript_note_log("[ 58.855] MENUSTATE mode 14 menu 1 sub 2");
    for (uint64_t t = 30000; t < 60000; t += 20) sa2v_padscript_buttons(t);
    CHECK(strstr(logbuf, "mark ") != NULL);
}
int main(void) {
    sa2v_padscript_log = lg;
    CHECK(sa2v_padscript_load("# t\nwait 100\npress START 150\nwait_log MENUSTATE ready\npress CROSS\nmark shot1\npress_until START 500 2000 title seen\npress DOWN 100\n") == 7);
    uint64_t t = 1000;
    CHECK(sa2v_padscript_buttons(t) == 0);                                      /* wait 100 starts */
    CHECK(sa2v_padscript_buttons(t + 50) == 0);
    CHECK(sa2v_padscript_buttons(t + 120) == 0x8);                              /* START held */
    CHECK(sa2v_padscript_buttons(t + 200) == 0x8);
    CHECK(sa2v_padscript_buttons(t + 300) == 0);                                /* released, now gated on the log */
    CHECK(sa2v_padscript_buttons(t + 400) == 0 && sa2v_padscript_gate == 1);
    sa2v_padscript_note_log("[1.0] something else");
    CHECK(sa2v_padscript_buttons(t + 600) == 0);
    sa2v_padscript_note_log("[2.0] MENUSTATE ready now");
    CHECK(sa2v_padscript_buttons(t + 700) == 0);                                /* 200 ms settle after the gate */
    CHECK(sa2v_padscript_buttons(t + 900) == 0x4000);                           /* CROSS */
    CHECK(sa2v_padscript_buttons(t + 1100) == 0);
    uint32_t seen = 0; int taps = 0, last = 0;
    for (uint64_t u = t + 1200; u < t + 3600; u += 20) { const uint32_t b = sa2v_padscript_buttons(u); if (b && !last) taps++; last = b != 0; seen |= b; }
    CHECK((seen & 0x8) && taps >= 3 && taps <= 6);                               /* taps START every 500 ms until the timeout */
    CHECK(strstr(logbuf, "mark shot1") && strstr(logbuf, "TIMEOUT waiting for: title seen"));
    for (uint64_t u = t + 3600; u < t + 6000 && sa2v_padscript_active(); u += 20) sa2v_padscript_buttons(u);
    CHECK(!sa2v_padscript_active());
    CHECK(sa2v_padscript_load("press_until START 300 5000 hello\n") == 1);
    sa2v_padscript_buttons(10); sa2v_padscript_note_log("[3] hello world");
    sa2v_padscript_buttons(500); sa2v_padscript_buttons(700); CHECK(!sa2v_padscript_active());               /* the gate ends press_until early */
    CHECK(sa2v_padscript_load("bogus line\n") == -1);
    logbuf[0] = 0; test_walk_script("../tools/vita/menu_check/padscript.txt"); logbuf[0] = 0; test_walk_script("../tools/vita/menu_check/padscript_rows.txt");
    logbuf[0] = 0; test_direct_script("../tools/vita/menu_check/padscript_direct.txt"); logbuf[0] = 0; test_direct_script("../tools/vita/menu_check/padscript_rows_direct.txt");
    {   /* stick <lx> <ly> <ms> (Gamma moving-beam capture, 2026-11-17): non-blocking left-stick override, bad values skipped */
        uint8_t x = 0, y = 0;
        CHECK(sa2v_padscript_load("wait 100\nstick 128 0 500\npress CROSS 50\nwait 1000\nstick 300 0 10\n") == 4);
        sa2v_padscript_buttons(0); CHECK(!sa2v_padscript_stick(50, &x, &y));
        sa2v_padscript_buttons(100); CHECK(sa2v_padscript_stick(150, &x, &y) && x == 128 && y == 0);
        CHECK(sa2v_padscript_buttons(120) == 0x4000);            /* the press runs while the stick is held */
        CHECK(!sa2v_padscript_stick(700, &x, &y));
    }
    printf("test_padscript: %u checks, %u failed\n", checks, failed);
    return failed != 0;
}
