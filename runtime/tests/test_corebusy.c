/* test_corebusy.c: host checks of the COREBUSY line (runtime/platform/sa2v_corebusy.c): core attribution (pinned mask
 * exact, otherwise the last core with '~'), per-frame ms and %, top threads per core, new threads, the no-frame window,
 * and the bounded buffer. The Vita sampling and the core-3 probe are checked on the device (work/corebusy/RESULT.md). */
#include "sa2v_corebusy.h"
#include <stdio.h>
#include <string.h>
static int failed, checks;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
static void add(sa2v_cb_sample *s, int uid, const char *nm, int prio, uint32_t mask, int cpu, uint64_t run) {
    sa2v_cb_thr *t = &s->t[s->n++]; t->uid = uid; snprintf(t->name, sizeof t->name, "%s", nm); t->prio = prio; t->mask = mask; t->cpu = cpu; t->run_us = run;
}
int main(void) {
    int ex;
    CHECK(sa2v_cb_core_of(0x20000, 0, &ex) == 1 && ex == 1);
    CHECK(sa2v_cb_core_of(0x80000, 0, &ex) == 3 && ex == 1);
    CHECK(sa2v_cb_core_of(0x70000, 2, &ex) == 2 && ex == 0);
    CHECK(sa2v_cb_core_of(0, 0, &ex) == 0 && ex == 0);
    CHECK(sa2v_cb_core_of(0, -1, &ex) == -1);
    static sa2v_cb_sample a, b; char line[560];
    a.t_us = 1000000; a.frames = 100; b.t_us = 11000000; b.frames = 400;      /* 10 s, 300 frames: 33.33 ms/f */
    add(&a, 1, "sa2v_main", 160, 0x10000, 0, 1000000);  add(&b, 1, "sa2v_main", 160, 0x10000, 0, 1000000 + 6000000);   /* 20 ms/f */
    add(&a, 2, "sa2v_gxm_submit", 96, 0x20000, 1, 0);  add(&b, 2, "sa2v_gxm_submit", 96, 0x20000, 1, 3000000);          /* 10 ms/f */
    add(&a, 3, "sa2v_guest", 160, 0x70000, 1, 500);    add(&b, 3, "sa2v_guest", 160, 0x70000, 1, 500 + 300000);         /* 1 ms/f ~ */
    add(&b, 4, "sa2v_audio", 64, 0x40000, 2, 600000);                                                                     /* new: 2 ms/f */
    add(&a, 5, "idle", 191, 0x40000, 2, 7); add(&b, 5, "idle", 191, 0x40000, 2, 7);                                      /* 0: not listed */
    const int n = sa2v_cb_line(&a, &b, 3, 3, line, sizeof line);
    printf("%s\n", line);
    CHECK(n > 0 && (size_t)n == strlen(line));
    CHECK(strstr(line, "COREBUSY win 10.0 s, frames 300 (30.0 fps, 33.33 ms/f), threads 5 |") == line);
    CHECK(strstr(line, " c0 20.00ms 60% sa2v_main/160 20.00 |"));
    CHECK(strstr(line, " c1 11.00ms 33% sa2v_gxm_submit/96 10.00, sa2v_guest/160 1.00~ |"));
    CHECK(strstr(line, " c2 2.00ms 6% sa2v_audio/64 2.00 |"));
    CHECK(!strstr(line, "idle") && !strstr(line, " c3") && !strstr(line, "c?"));
    /* a thread seen on core 3 adds the c3 column; an unknown core goes to c? */
    add(&b, 6, "x3", 100, 0x80000, 3, 30000); add(&a, 6, "x3", 100, 0x80000, 3, 0);
    add(&b, 7, "lost", 100, 0, -1, 30000); add(&a, 7, "lost", 100, 0, -1, 0);
    sa2v_cb_line(&a, &b, 3, 3, line, sizeof line); printf("%s\n", line);
    CHECK(strstr(line, " c3 0.10ms 0% x3/100 0.10 |") && strstr(line, " c? 0.10ms lost/100 0.10~ |"));
    /* top = 1 keeps only the busiest per core */
    sa2v_cb_line(&a, &b, 3, 1, line, sizeof line); CHECK(!strstr(line, "sa2v_guest"));
    /* no frame in the window: per second */
    b.frames = a.frames; sa2v_cb_line(&a, &b, 3, 3, line, sizeof line); printf("%s\n", line);
    CHECK(strstr(line, "no frame: ms per second") && strstr(line, " c0 600.00ms 60%"));
    /* empty window, tiny buffer */
    CHECK(sa2v_cb_line(&b, &b, 3, 3, line, sizeof line) == 0 && line[0] == 0);
    char small[40]; b.frames = 400; const int m = sa2v_cb_line(&a, &b, 3, 3, small, sizeof small);
    CHECK(m == 39 && strlen(small) == 39);
    /* the full worst case fits the Vita lg() buffer (600 incl. timestamp): 4 cores x 3 long names */
    static sa2v_cb_sample c, d; c.t_us = 0; d.t_us = 5000000; c.frames = 0; d.frames = 1;
    for (int i = 0; i < 16; i++) { add(&c, 100 + i, "a_very_long_threadname!", 255, 0x10000u << (i % 4), i % 4, 0);
                                   add(&d, 100 + i, "a_very_long_threadname!", 255, 0x10000u << (i % 4), i % 4, 1234567u + (uint64_t)i); }
    add(&d, 200, "a_very_long_threadname!", 255, 0, -1, 999999);
    const int w = sa2v_cb_line(&c, &d, 4, 3, line, sizeof line); printf("worst case %d chars\n", w);
    CHECK(w > 0 && w < 560 - 1);
    printf("test_corebusy: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
