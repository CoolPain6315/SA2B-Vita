/* test_fmvsync.c: sa2v_fmvsync_ticks (runtime/native/sa2v_fmvsync.h) against an independent reference model, over
 * random CRI tick streams (normal frames, slow frames, stalls, counter wrap, movie start/stop), plus mutants that
 * the comparison must catch. Build/run: make -C runtime test-fmvsync */
#include "../native/sa2v_fmvsync.h"
#include <stdio.h>
#include <stdlib.h>

/* Reference: a ledger of CRI ticks seen minus passes run. Each frame: add the new ticks (a single delta counts at
 * most FMV_OWED_MAX, the ledger at most FMV_OWED_MAX), run max(1, ledger) passes but at most cap, never let the
 * ledger fall below -1. Movie frames only; the first movie frame keeps the wall choice. */
typedef struct { int on; uint32_t prev; long long ledger; } ref_t;
static uint32_t ref_ticks(ref_t *r, int movie, uint32_t cri, uint32_t n_wall, uint32_t cap) {
    if (!movie) { r->on = 0; return n_wall; }
    if (!r->on) { r->on = 1; r->prev = cri; r->ledger = 0; return n_wall; }
    unsigned long long d = (uint32_t)(cri - r->prev); r->prev = cri;
    if (d > FMV_OWED_MAX) d = FMV_OWED_MAX;
    r->ledger += (long long)d;
    if (r->ledger > FMV_OWED_MAX) r->ledger = FMV_OWED_MAX;
    long long run = r->ledger;
    if (run < 1) run = 1;
    if (run > (long long)(cap ? cap : 1)) run = cap ? cap : 1;
    r->ledger -= run;
    if (r->ledger < -1) r->ledger = -1;
    return (uint32_t)run;
}

/* Mutants (each a plausible slip in the header) */
static uint32_t mut(int m, sa2v_fmvsync_st *s, int movie, uint32_t cri, uint32_t n_wall, uint32_t cap) {
    if (!movie) { s->active = 0; return n_wall; }
    if (!s->active) { s->active = 1; s->last_cri = cri; s->owed = 0; return m == 1 ? 1 : n_wall; }   /* 1: first frame forced to 1 */
    const uint32_t prev = s->last_cri; uint32_t d = cri - prev; s->last_cri = cri;
    if (m == 2 && (int64_t)cri - (int64_t)prev < 0) d = 0;            /* 2: 64-bit difference: the 32-bit wrap reads as 0 */
    long long o = (long long)s->owed + (d > FMV_OWED_MAX ? FMV_OWED_MAX : d);
    if (o > FMV_OWED_MAX) o = FMV_OWED_MAX;
    long long n = o < 1 ? (m == 3 ? 0 : 1) : o;                       /* 3: a frame may run 0 passes */
    if (n > (long long)cap) n = m == 4 ? cap + 1 : cap;               /* 4: cap off by one */
    o -= n;
    if (m == 5) o = 0;                                                /* 5: no carry (drops ticks) */
    if (o < -1) o = m == 6 ? o : -1;                                  /* 6: unbounded run-ahead */
    s->owed = (int32_t)o;
    return (uint32_t)n;
}

static uint64_t rng = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(uint32_t n) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng % n); }

/* one random scenario: frames with a movie on/off pattern and per-frame CRI deltas */
typedef struct { int movie; uint32_t cri, n_wall, cap; } step_t;
static int make(step_t *st, int max, uint32_t cri0) {
    int n = 50 + (int)rnd((uint32_t)max - 50); uint32_t cri = cri0, cap = 1 + rnd(8); int movie = (int)rnd(2);
    for (int i = 0; i < n; i++) {
        if (rnd(40) == 0) movie = !movie;
        const uint32_t k = rnd(100);
        cri += k < 5 ? 0 : k < 70 ? 1 + rnd(2) : k < 95 ? 2 + rnd(6) : k < 99 ? 10 + rnd(60) : 100 + rnd(400);   /* stalls */
        st[i] = (step_t){movie, cri, 1 + rnd(5), cap};
    }
    return n;
}

/* fix C (sa2v_fmvsong_ticks): 30 drawn frames per second, the song heard `late` us after its request, one stall; returns the worst |passes - song time| (ticks) from 2 s after the first audio on */
static int song_run(uint64_t late, uint64_t stall_at, uint64_t stall) {
    sa2v_fmvsong_st s = {0, 0}; uint64_t t = 5000000u; const uint64_t rq = t; long long total = 0; int worst = 0; uint64_t settled = late + 2000000u;
    for (int i = 0; i < 1200; i++) {
        const uint64_t out = t >= rq + late ? rq + late : 0;
        const uint32_t n = sa2v_fmvsong_ticks(&s, 1, t, rq, out);
        if (!n || n > FMV_SONG_CAP || (!out && n != 1)) return 9999;
        total += n;
        if (t - rq > settled && !(stall && t - rq >= stall_at && t - rq < stall_at + stall + 1500000u)) {
            long long d = total - (long long)((t - rq - late) * 60u / 1000000u); if (d < 0) d = -d; if (d > worst) worst = (int)d;
        }
        t += 33333u; if (stall && t - rq >= stall_at && t - rq < stall_at + 33333u) t += stall;
    }
    return worst;
}
static int song_test(void) {
    int bad = 0;
    for (uint64_t late = 50000u; late <= 2000000u; late += 50000u) { bad += song_run(late, 0, 0) > 2; bad += song_run(late, 8000000u, 500000u) > 2; }
    sa2v_fmvsong_st s = {0, 0};
    bad += sa2v_fmvsong_ticks(&s, 0, 100, 50, 60) != 0;                          /* no movie */
    bad += sa2v_fmvsong_ticks(&s, 1, 100, 0, 0) != 0;                            /* no song */
    bad += sa2v_fmvsong_ticks(&s, 1, 100 + FMV_SONG_WAIT + 1, 100, 0) != 0;      /* never heard: no hold for ever */
    printf("test_fmvsync: song follow %s\n", bad ? "FAILED" : "ok");
    return bad;
}

int main(void) {
    if (song_test()) return 1;
    static step_t st[2000];
    long frames = 0; int fail = 0, caught[7] = {0};
    for (int sc = 0; sc < 20000 && !fail; sc++) {
        const uint32_t cri0 = sc % 7 == 0 ? 0xFFFFFF00u + rnd(256) : rnd(1u << 30);   /* some cross the 32-bit wrap */
        const int n = make(st, 2000, cri0);
        sa2v_fmvsync_st s = {0}; ref_t r = {0};
        sa2v_fmvsync_st ms[7] = {{0}};
        uint32_t lastref = 0; (void)lastref;
        for (int i = 0; i < n; i++) {
            const step_t *t = &st[i];
            const uint32_t a = sa2v_fmvsync_ticks(&s, t->movie, t->cri, t->n_wall, t->cap);
            const uint32_t b = ref_ticks(&r, t->movie, t->cri, t->n_wall, t->cap);
            if (a != b) { printf("FAIL scenario %d frame %d: got %u want %u\n", sc, i, a, b); fail = 1; break; }
            if (t->movie && (a < 1 || a > (t->cap ? t->cap : 1)) && i > 0) {
                /* only the first movie frame may pass n_wall through (it can exceed cap: the wall choice) */
                if (!(i == 0 || !st[i - 1].movie)) { printf("FAIL scenario %d frame %d: %u outside 1..%u\n", sc, i, a, t->cap); fail = 1; break; }
            }
            for (int m = 1; m < 7; m++) if (mut(m, &ms[m], t->movie, t->cri, t->n_wall, t->cap) != b) caught[m] = 1;
            frames++;
        }
    }
    /* long-run sync: a steady 2-ticks-per-frame movie with cap 4 runs exactly one pass per CRI tick */
    {
        sa2v_fmvsync_st s = {0}; uint32_t cri = 1000, passes = 0, ticks = 0;
        sa2v_fmvsync_ticks(&s, 1, cri, 1, 4);
        for (int i = 0; i < 3600; i++) { const uint32_t d = i % 3 ? 2 : 1; cri += d; ticks += d; passes += sa2v_fmvsync_ticks(&s, 1, cri, 9, 4); }
        if ((int)(passes - ticks) < -1 || passes - ticks > 1u) { printf("FAIL long run: passes %u ticks %u\n", passes, ticks); fail = 1; }
        else printf("long run: %u CRI ticks -> %u passes (in step)\n", ticks, passes);
    }
    /* a 3 s stall: carried (bounded to FMV_OWED_MAX), paid back at most cap per frame */
    {
        sa2v_fmvsync_st s = {0}; uint32_t cri = 50, sum = 0;
        sa2v_fmvsync_ticks(&s, 1, cri, 1, 5);
        cri += 180; uint32_t n0 = sa2v_fmvsync_ticks(&s, 1, cri, 1, 5);
        for (int i = 0; i < 40; i++) sum += sa2v_fmvsync_ticks(&s, 1, cri, 1, 5);
        printf("stall 180 ticks: first frame %u, next 40 frames %u passes (carry bounded to %d)\n", n0, sum, FMV_OWED_MAX);
        /* 180 ticks count as 120: 5 now, 115 over the next 23 frames, then 17 frames of 1 pass (one tick ahead, -1 floor) */
        if (n0 != 5 || sum != 115 + 17) { printf("FAIL stall carry: %u + %u\n", n0, sum); fail = 1; }
    }
    int all = 1; for (int m = 1; m < 7; m++) { printf("mutant %d: %s\n", m, caught[m] ? "caught" : "NOT CAUGHT"); all &= caught[m]; }
    printf("%s: %ld frames compared with the reference\n", fail || !all ? "FAIL" : "PASS", frames);
    return fail || !all;
}
