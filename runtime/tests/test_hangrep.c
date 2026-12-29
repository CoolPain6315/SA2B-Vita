/* test_hangrep.c: host checks of the hang reporter's portable parts (runtime/platform/sa2v_hangrep.c): the bounded
 * lock-free formatter and the frame-stall detector (report schedule: start, every 2 s up to the 6th, then every 10 s;
 * the end when frames move again). The Vita thread itself is checked on the device (work/audio-freeze/RESULT.md). */
#include "sa2v_hangrep.h"
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
static int failed, checks;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
typedef struct { uint64_t t; uint32_t f, reports, kinds[8]; } fake_t;
static uint64_t f_now(void *u) { return ((fake_t *)u)->t; }
static uint32_t f_frames(void *u) { return ((fake_t *)u)->f; }
static void f_report(void *u, int kind, uint64_t now) { fake_t *F = u; (void)now; if (F->reports < 8) F->kinds[F->reports] = (uint32_t)kind; F->reports++; }
static uint64_t mono_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u; }
static uint64_t cpu_us(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u; }
typedef struct { sa2v_hr_loop L; uint32_t frames; uint64_t cpu_us, wall_us; char blk[8192]; } real_t;
static uint64_t r_now(void *u) { (void)u; return mono_us(); }
static uint32_t r_frames(void *u) { return ((real_t *)u)->frames; }
static void r_report(void *u, int kind, uint64_t now) {   /* the size of a Vita block: ~60 lines of key=value pairs */
    real_t *R = u; sa2v_hr_buf b = { R->blk, 0, sizeof R->blk };
    for (int l = 0; l < 60; l++) { sa2v_hr_kv(&b, "t", now); sa2v_hr_kv(&b, "kind", (uint64_t)kind);
        for (int k = 0; k < 10; k++) { sa2v_hr_kx(&b, "x", 0x83c880u + (uint32_t)k); sa2v_hr_kv(&b, "v", 1234567u * (uint64_t)k); } sa2v_hr_s(&b, "\n"); }
}
static void *real_loop(void *p) {
    real_t *R = p; R->L.det.threshold_ms = 300; R->L.arm_frames = 1; R->frames = 5;
    R->L.now = r_now; R->L.frames = r_frames; R->L.report = r_report; R->L.u = R;
    const uint64_t w0 = mono_us(), c0 = cpu_us();
    for (int i = 0; i < 100; i++) {                     /* 100 periods of 10 ms (the Vita sleeps 100 ms) */
        struct timespec d = { 0, 10 * 1000 * 1000 }; nanosleep(&d, 0);
        if (i == 70) R->L.det.next_report_us = 0;       /* force one AGAIN within the short run */
        sa2v_hr_period(&R->L);
    }
    R->cpu_us = cpu_us() - c0; R->wall_us = mono_us() - w0;
    return 0;
}
int main(void) {
    char m[64]; sa2v_hr_buf b = { m, 0, sizeof m };
    sa2v_hr_s(&b, "x"); sa2v_hr_kv(&b, "a", 0); sa2v_hr_kv(&b, "b", 18446744073709551615ull); sa2v_hr_kx(&b, "c", 0x83c880u);
    CHECK(!strcmp(m, "x a=0 b=18446744073709551615 c=0x83c880"));
    b.n = 0; sa2v_hr_x(&b, 0); sa2v_hr_s(&b, " "); sa2v_hr_x(&b, 0xFFFFFFFFu); CHECK(!strcmp(m, "0x0 0xffffffff"));
    char t[8]; sa2v_hr_buf s = { t, 0, sizeof t };    /* bounded: never past cap - 1, always terminated */
    sa2v_hr_s(&s, "0123456789"); sa2v_hr_u(&s, 42); CHECK(s.n == 7 && !strcmp(t, "0123456"));
    sa2v_hr_buf z = { t, 0, 0 }; sa2v_hr_s(&z, "abc"); CHECK(z.n == 0);
    sa2v_hr_det d; memset(&d, 0, sizeof d); d.threshold_ms = 2000;
    uint64_t now = 1000000; uint32_t f = 10; int r, starts = 0, agains = 0, ends = 0;
    CHECK(sa2v_hr_step(&d, now, f) == 0);
    for (int i = 0; i < 100; i++) { now += 16667; f++; CHECK(sa2v_hr_step(&d, now, f) == 0); }   /* running: never */
    const uint64_t stall = now;
    uint64_t first = 0, times[16]; int nt = 0;
    for (int i = 0; i < 600; i++) {                     /* 60 s frozen, polled every 100 ms */
        now += 100000; r = sa2v_hr_step(&d, now, f);
        if (r == 1) { starts++; first = now; }
        if (r == 2 && nt < 16) times[nt++] = now;
        if (r == 2) agains++;
        CHECK(r != 3);
    }
    CHECK(starts == 1 && first - stall >= 2000000u && first - stall < 2100001u);
    CHECK(nt >= 5 && times[0] - first == 2000000u && times[3] - times[2] == 2000000u);
    CHECK(times[5] - times[4] == 10000000u);            /* after the 6th report: every 10 s */
    CHECK(agains == 5 + (int)((now - times[4]) / 10000000u));
    now += 100000; f++; r = sa2v_hr_step(&d, now, f); if (r == 3) ends++;
    CHECK(ends == 1 && !d.hung);
    now += 100000; CHECK(sa2v_hr_step(&d, now, f) == 0);
    for (int i = 0; i < 25; i++) { now += 100000; r = sa2v_hr_step(&d, now, f); if (r == 1) starts++; }
    CHECK(starts == 2 && d.reports == 1);               /* a new hang starts a new series */
    /* the period: boot stalls before arm_frames never report (Vita revision 2: hang_report froze the boot) */
    {
        fake_t F = { 0 }; sa2v_hr_loop L; memset(&L, 0, sizeof L);
        L.det.threshold_ms = 2000; L.arm_frames = 600; L.now = f_now; L.frames = f_frames; L.report = f_report; L.u = &F;
        F.t = 1000000;
        for (int i = 0; i < 300; i++) { F.t += 100000; if (i < 40) F.f = 2; else if (i < 70) F.f = 10; else F.f = 10 + (uint32_t)(i - 70) * 2; sa2v_hr_period(&L); }
        CHECK(F.reports == 0 && !L.armed && F.f < 600);   /* 30 s of boot with 4 s and 3 s stalls: silent */
        while (F.f < 600) { F.t += 100000; F.f += 6; sa2v_hr_period(&L); }
        CHECK(L.armed && F.reports == 0);
        for (int i = 0; i < 25; i++) { F.t += 100000; sa2v_hr_period(&L); }   /* a real stall after arming */
        CHECK(F.reports == 1 && F.kinds[0] == 1);
    }
    /* cost: a real thread doing the Vita loop (blocking sleep, then one period) with frames frozen, reporting into a
     * full-size block every 2 s: per-period work and the thread's CPU share stay bounded */
    {
        pthread_t th; real_t R; memset(&R, 0, sizeof R);
        pthread_create(&th, 0, real_loop, &R); pthread_join(th, 0);
        printf("hangrep cost: %u periods, %u reports, max work %llu us, avg %llu us, thread CPU %llu us of %llu us wall (%.2f %%)\n",
               R.L.periods, R.L.reports_made, (unsigned long long)R.L.max_work_us,
               (unsigned long long)(R.L.periods ? R.L.total_work_us / R.L.periods : 0), (unsigned long long)R.cpu_us,
               (unsigned long long)R.wall_us, R.wall_us ? 100.0 * (double)R.cpu_us / (double)R.wall_us : 0.0);
        CHECK(R.L.periods >= 80 && R.L.reports_made >= 2);
        CHECK(R.L.max_work_us < 5000u);                 /* one period, report included: < 5 ms */
        CHECK(R.cpu_us * 20u < R.wall_us);              /* < 5 % of one core over the run (it sleeps between periods) */
    }
    {   /* watchdog-beat gate: frames move but the beat stops -> frozen value after stale_ms; the beat resumes -> live again */
        sa2v_hr_gate g; memset(&g, 0, sizeof g);
        uint64_t t = 1000000; uint32_t f = 100, b = 0;
        for (int i = 0; i < 20; i++) { t += 100000; f++; if (i % 5 == 0) b++; CHECK(sa2v_hr_gate_frames(&g, t, f, b, 1500) == f); }
        CHECK(!g.stalled);
        t += 100000; f++; b++; CHECK(sa2v_hr_gate_frames(&g, t, f, b, 1500) == f);   /* the last beat */
        uint32_t last = 0;
        for (int i = 0; i < 14; i++) { t += 100000; f++; last = sa2v_hr_gate_frames(&g, t, f, b, 1500); }   /* 1.4 s without a beat */
        CHECK(last == f && !g.stalled);
        t += 100000; f++; const uint32_t frozen = sa2v_hr_gate_frames(&g, t, f, b, 1500);
        CHECK(g.stalled && frozen == f - 1);
        for (int i = 0; i < 10; i++) { t += 100000; f++; CHECK(sa2v_hr_gate_frames(&g, t, f, b, 1500) == frozen); }
        /* the frame detector sees a stall and reports while frames really move */
        sa2v_hr_det d; memset(&d, 0, sizeof d); d.threshold_ms = 1500; int k = 0;
        for (int i = 0; i < 40 && k != 1; i++) { t += 100000; f++; k = sa2v_hr_step(&d, t, sa2v_hr_gate_frames(&g, t, f, b, 1500)); }
        CHECK(k == 1);
        b++; t += 100000; f++; CHECK(sa2v_hr_gate_frames(&g, t, f, b, 1500) == f && !g.stalled);
        CHECK(sa2v_hr_step(&d, t, f) == 3);
    }
    printf("test_hangrep: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
