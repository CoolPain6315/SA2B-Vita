/* optinc_common.h: incremental-redraw proof for the Game Settings screen (shared by test_optscreen.c and bench_optscreen.c).
 * Drives scripted and random input sequences through every page. After every input the screen is drawn twice: incrementally
 * into canvas A (the persistent one a Vita would use) and with a full redraw into canvas B (sa2v_os_incremental_off = 1); the
 * two canvases must be identical. Reports states, differing pixels, and the ms per draw of each path (median / worst). */
#ifndef OPTINC_COMMON_H
#define OPTINC_COMMON_H
#define _POSIX_C_SOURCE 200809L
#include "sa2v_optscreen.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct { long states, diff_px, diff_states, full_draws, skipped, inc_draws, confirm_states; double *t_inc, *t_full; char *kind; long nt, cap; } optinc_stats;   /* kind: 0 nothing to draw, 1 incremental, 2 full */

static double optinc_now(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static int optinc_cmp(const void *a, const void *b) { const double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static void optinc_quant(double *v, long n, double *med, double *p95, double *worst) {
    if (!n) { *med = *p95 = *worst = 0; return; }
    qsort(v, (size_t)n, sizeof *v, optinc_cmp);
    *med = v[n / 2]; *p95 = v[(long)(n * 0.95)]; *worst = v[n - 1];
}
static uint64_t optinc_rng = 0x9E3779B97F4A7C15ull;
static unsigned optinc_rand(void) { optinc_rng = optinc_rng * 6364136223846793005ull + 1442695040888963407ull; return (unsigned)(optinc_rng >> 33); }

/* one step: draw A (incremental, timed) and B (full, timed), compare */
static void optinc_step(sa2v_optscreen *s, sa2v_canvas *a, sa2v_canvas *b, optinc_stats *st, int timed) {
    const long npx = (long)a->w * a->h;
    double t0 = optinc_now();
    sa2v_os_incremental_off = 0; sa2v_optscreen_draw(s, a);
    double t1 = optinc_now();
    const int rects = sa2v_os_last_rects;
    sa2v_os_incremental_off = 1; sa2v_optscreen_draw(s, b);
    double t2 = optinc_now();
    sa2v_os_incremental_off = 0;
    long d = 0;
    for (long i = 0; i < npx; i++) d += a->px[i] != b->px[i];
    st->states++; st->diff_px += d; st->diff_states += d != 0;
    if (s->confirm) st->confirm_states++;
    if (rects < 0) st->full_draws++; else if (rects == 0) st->skipped++; else st->inc_draws++;
    if (timed) {
        if (st->nt == st->cap) { st->cap = st->cap ? st->cap * 2 : 4096; st->t_inc = realloc(st->t_inc, (size_t)st->cap * sizeof(double)); st->t_full = realloc(st->t_full, (size_t)st->cap * sizeof(double)); st->kind = realloc(st->kind, (size_t)st->cap); }
        st->t_inc[st->nt] = t1 - t0; st->t_full[st->nt] = t2 - t1; st->kind[st->nt] = (char)(rects < 0 ? 2 : rects == 0 ? 0 : 1); st->nt++;
    }
}
static void optinc_fresh(sa2v_optscreen *s, int mode) {
    sa2v_options_t o; sa2v_options_defaults(&o, mode);
    sa2v_optscreen_init(s, &o);
}
/* scripted: on every page, walk the cursor down and up over all rows, change every row's value both ways, open/close the confirm window, credits scroll */
static void optinc_scripted(sa2v_canvas *a, sa2v_canvas *b, optinc_stats *st) {
    for (int mode = 0; mode < 3; mode++) {
        sa2v_optscreen s; optinc_fresh(&s, mode);
        optinc_step(&s, a, b, st, 1);
        for (int cat = 0; cat < 8; cat++) {
            for (int i = 0; i < cat; i++) { sa2v_optscreen_input(&s, SA2V_OS_DOWN); optinc_step(&s, a, b, st, 1); }
            sa2v_optscreen_input(&s, SA2V_OS_CROSS); optinc_step(&s, a, b, st, 1);
            const unsigned seq[] = { SA2V_OS_DOWN, SA2V_OS_RIGHT, SA2V_OS_RIGHT, SA2V_OS_LEFT, SA2V_OS_LEFT, SA2V_OS_LEFT };
            for (int pass = 0; pass < 2; pass++)
                for (int k = 0; k < 24; k++) for (unsigned q = 0; q < sizeof seq / sizeof seq[0]; q++) {
                    sa2v_optscreen_input(&s, pass ? (q % 2 ? SA2V_OS_UP : seq[q]) : seq[q]); optinc_step(&s, a, b, st, 1);
                    if (s.result) goto next;
                }
            for (int k = 0; k < 14; k++) { sa2v_optscreen_input(&s, SA2V_OS_UP); optinc_step(&s, a, b, st, 1); }
            sa2v_optscreen_input(&s, SA2V_OS_TRIANGLE); optinc_step(&s, a, b, st, 1);   /* confirm window */
            sa2v_optscreen_input(&s, SA2V_OS_RIGHT); optinc_step(&s, a, b, st, 1);
            sa2v_optscreen_input(&s, SA2V_OS_LEFT); optinc_step(&s, a, b, st, 1);
            sa2v_optscreen_input(&s, SA2V_OS_CROSS); optinc_step(&s, a, b, st, 1);      /* or back out */
            for (int k = 0; k < 14; k++) { sa2v_optscreen_input(&s, SA2V_OS_DOWN); optinc_step(&s, a, b, st, 1); }
            sa2v_optscreen_input(&s, SA2V_OS_CIRCLE); optinc_step(&s, a, b, st, 1);
            if (s.result) break;
            continue;
          next: break;
        }
    }
}
/* random: weighted presses, restarts, option notes; `steps` states */
/* page_ops = percent of presses that are Cross/Circle/Triangle (page changes, confirm window); the rest move the cursor or change values */
static void optinc_random(sa2v_canvas *a, sa2v_canvas *b, optinc_stats *st, long steps, unsigned seed, int page_ops) {
    static const char *const notes[] = { NULL, NULL, NULL, "launch parameter: options", "A much longer note line that has to wrap onto the second line of the description box to prove that text wraps and clips identically." };
    sa2v_optscreen s; optinc_rng ^= seed; optinc_fresh(&s, (int)(optinc_rand() % 3));
    optinc_step(&s, a, b, st, 1);
    for (long n = 0; n < steps; n++) {
        const unsigned r = optinc_rand() % 100;
        unsigned p;
        if (r < (unsigned)page_ops) p = r % 3 == 0 ? SA2V_OS_CROSS : r % 3 == 1 ? SA2V_OS_CIRCLE : SA2V_OS_TRIANGLE;   /* page change / back / confirm */
        else { const unsigned q = optinc_rand() % 100; p = q < 34 ? SA2V_OS_DOWN : q < 62 ? SA2V_OS_UP : q < 80 ? SA2V_OS_RIGHT : q < 98 ? SA2V_OS_LEFT : q < 99 ? (SA2V_OS_UP | SA2V_OS_RIGHT) : 0; }
        if (optinc_rand() % 50 == 0) s.note = notes[optinc_rand() % 5];
        sa2v_optscreen_input(&s, p);
        if (s.result) { optinc_fresh(&s, (int)(optinc_rand() % 3)); }
        optinc_step(&s, a, b, st, 1);
    }
}
static void optinc_report(const char *label, optinc_stats *st) {
    double mi, pi, wi, mf, pf, wf;
    printf("%s: %ld states (%ld confirm), draws: %ld incremental, %ld nothing-to-draw, %ld full; differing pixels %ld in %ld states (must be 0)\n",
           label, st->states, st->confirm_states, st->inc_draws, st->skipped, st->full_draws, st->diff_px, st->diff_states);
    {   /* only the states that were redrawn incrementally (a cursor move, a value change, a help line): the like-for-like cost of those redraws */
        double *a = malloc((size_t)(st->nt + 1) * sizeof(double)), *b = malloc((size_t)(st->nt + 1) * sizeof(double)); long n = 0;
        for (long i = 0; i < st->nt; i++) if (st->kind[i] == 1) { a[n] = st->t_inc[i]; b[n] = st->t_full[i]; n++; }
        double m1, p1, w1, m2, p2, w2; optinc_quant(a, n, &m1, &p1, &w1); optinc_quant(b, n, &m2, &p2, &w2);
        printf("%s: incremental-redrawn states only (%ld): ms per draw  incremental median %.3f p95 %.3f worst %.3f | full median %.3f p95 %.3f worst %.3f | median speed-up %.2fx\n", label, n, m1, p1, w1, m2, p2, w2, m1 > 0 ? m2 / m1 : 0.0);
        free(a); free(b);
    }
    optinc_quant(st->t_inc, st->nt, &mi, &pi, &wi); optinc_quant(st->t_full, st->nt, &mf, &pf, &wf);
    printf("%s: ms per draw, all states  incremental median %.3f p95 %.3f worst %.3f | full median %.3f p95 %.3f worst %.3f | median speed-up %.2fx\n",
           label, mi, pi, wi, mf, pf, wf, mi > 0 ? mf / mi : 0.0);
}
#endif
