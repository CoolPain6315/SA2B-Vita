/* Dynamic census of PC24 roundings (host measurement builds only; SA2V_PC24_CHECK=count in tools/vita_ir_cleanup.py).
 * Every PC24 rounding marker of the counted translated functions calls __sa2v_pc24_count(v): it returns exactly what
 * the checked "rng" marker returns (float conversion inside 2^-111 <= |v| < 2^126, else __sa2v_round24_wide) and
 * counts the call per guest function (sa2v_cur_fn) by kind:
 *   exact   the rounding changes nothing (v is already a float value, in float's normal range)
 *   narrow  in range, rounding changes the value
 *   zero    v == 0 (the exponent test sends it to the out-of-line slow path, which returns it unchanged)
 *   nan_inf NaN or infinity (slow path, returned unchanged)
 *   tiny    0 < |v| < 2^-111 (slow path); tiny_div: the plain float conversion would give a different value
 *   huge    |v| >= 2^126 (slow path); huge_div: the plain float conversion would give a different value
 *   div     = tiny_div + huge_div: roundings where SA2V_PC24_CHECK=fast would differ from the x87 (bit compare)
 * The table is dumped at process exit to $SA2V_PC24_COUNT_OUT (default stderr): totals, then the top functions. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern volatile uint32_t sa2v_cur_fn;
double __sa2v_round24_wide(double v);

enum { K_EXACT, K_NARROW, K_ZERO, K_NANINF, K_TINY, K_TINY_DIV, K_HUGE, K_HUGE_DIV, K_N };
static const char *const kname[K_N] = {"exact", "narrow", "zero", "nan_inf", "tiny", "tiny_div", "huge", "huge_div"};

#define NSLOT 8192   /* open addressing on the guest VA; the hot set is < 1,000 functions */
static struct slot { uint32_t fn; uint64_t c[K_N]; } tab[NSLOT];
static uint64_t total[K_N];
static int registered;
static void dump(void);

static struct slot *lookup(uint32_t fn) {
    uint32_t h = (fn * 2654435761u) >> 19;
    for (;;) {
        struct slot *s = &tab[h & (NSLOT - 1)];
        if (s->fn == fn) return s;
        if (s->fn == 0) { s->fn = fn; return s; }
        h++;
    }
}

double __sa2v_pc24_count(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    unsigned e = (unsigned)(b >> 52) & 2047u;
    double r; int k;
    if (e - 912u < 237u) {                    /* the "rng" marker's fast test: 2^-111 <= |v| < 2^126 */
        r = (double)(float)v;
        k = (r == v) ? K_EXACT : K_NARROW;
    } else {
        r = __sa2v_round24_wide(v);
        double p = (double)(float)v;          /* what SA2V_PC24_CHECK=fast would return */
        uint64_t rb, pb; memcpy(&rb, &r, 8); memcpy(&pb, &p, 8);
        int div = (rb != pb) && !(r != r && p != p);   /* NaN payload differences do not count */
        if (v == 0) k = K_ZERO;
        else if (e == 2047) k = K_NANINF;
        else if (e < 912) k = div ? K_TINY_DIV : K_TINY;
        else k = div ? K_HUGE_DIV : K_HUGE;
    }
    total[k]++;
    lookup(sa2v_cur_fn)->c[k]++;
    if (!registered) { registered = 1; atexit(dump); }
    return r;
}

/* 80-bit memory image conversions (FLD/FSTP m80), counted by tools/x87sem/runtime/sa2v_f80_soft.c when built with
 * -DSA2V_PC24_COUNT */
uint64_t sa2v_cnt_f80_rd, sa2v_cnt_f80_wr;
extern unsigned long long sa2v_cnt_wide_all;   /* every __sa2v_round24_wide call (sa2v_x87_rt.c, -DSA2V_PC24_COUNT) */

static int by_total(const void *a, const void *b) {
    const struct slot *x = *(struct slot *const *)a, *y = *(struct slot *const *)b;
    uint64_t sx = 0, sy = 0;
    for (int k = 0; k < K_N; k++) { sx += x->c[k]; sy += y->c[k]; }
    return sx < sy ? 1 : sx > sy ? -1 : 0;
}

static void dump(void) {
    const char *path = getenv("SA2V_PC24_COUNT_OUT");
    FILE *f = path ? fopen(path, "w") : stderr;
    if (!f) f = stderr;
    uint64_t all = 0;
    for (int k = 0; k < K_N; k++) all += total[k];
    fprintf(f, "PC24COUNT total %llu", (unsigned long long)all);
    for (int k = 0; k < K_N; k++) fprintf(f, " %s %llu", kname[k], (unsigned long long)total[k]);
    fprintf(f, " f80_rd %llu f80_wr %llu wide_all %llu\n", (unsigned long long)sa2v_cnt_f80_rd,
            (unsigned long long)sa2v_cnt_f80_wr, sa2v_cnt_wide_all);   /* wide_all - (zero+nan_inf+tiny+huge) = uncounted functions' slow-path calls */
    struct slot **v = malloc(NSLOT * sizeof *v); int n = 0;
    for (int i = 0; i < NSLOT; i++) if (tab[i].fn) v[n++] = &tab[i];
    qsort(v, n, sizeof *v, by_total);
    fprintf(f, "PC24COUNT functions %d (fn total exact narrow zero nan_inf tiny tiny_div huge huge_div)\n", n);
    for (int i = 0; i < n; i++) {
        uint64_t s = 0;
        for (int k = 0; k < K_N; k++) s += v[i]->c[k];
        fprintf(f, "PC24FN %08x %llu", v[i]->fn, (unsigned long long)s);
        for (int k = 0; k < K_N; k++) fprintf(f, " %llu", (unsigned long long)v[i]->c[k]);
        fprintf(f, "\n");
    }
    free(v);
    if (f != stderr) fclose(f);
}

/* The profile harness leaves with _exit() (tools/profile/sa2v_prof.c, SA2V_PROF_EXIT=1), which skips atexit: this
 * census build's own _exit (the executable's definition wins over libSystem's for its own references) dumps first. */
void _exit(int status) {
    if (registered) dump();
    _Exit(status);
}
