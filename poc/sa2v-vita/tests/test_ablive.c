/* test_ablive.c: host unit test of the live A/B segment statistics and scheduler (poc/sa2v-vita/src/ablive.c).
 *   cc -O1 -Wall -Wextra -fsanitize=address,undefined -I poc/sa2v-vita/src poc/sa2v-vita/tests/test_ablive.c \
 *      poc/sa2v-vita/src/ablive.c -lm -o /tmp/test_ablive && /tmp/test_ablive
 * (tools/test_ablive.sh does exactly this.) */
#include "ablive.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define NEAR(a, b, e) (fabs((a) - (b)) <= (e))

static char logbuf[1 << 16]; static size_t logn;
static void sink(const char *l) { size_t n = strlen(l); if (logn + n + 2 < sizeof logbuf) { memcpy(logbuf + logn, l, n); logn += n; logbuf[logn++] = '\n'; logbuf[logn] = 0; } }
static unsigned count(const char *pat) { unsigned n = 0; for (const char *p = logbuf; (p = strstr(p, pat)); p++) n++; return n; }
static double field(const char *line_pat, const char *key) {   /* value of key= on the first line containing line_pat */
    const char *l = strstr(logbuf, line_pat); if (!l) return NAN;
    const char *e = strchr(l, '\n'); char k[64]; snprintf(k, sizeof k, " %s=", key);
    const char *f = strstr(l, k); if (!f || (e && f > e)) return NAN;
    return atof(f + strlen(k));
}

/* a fake switch: current value + application log */
static int cur_val = -1, applies, retry_left; static int seen[64]; static unsigned nseen;
static int fake(void *ctx, int v, int dry, const char **why) {
    (void)ctx;
    if (v < 0) { *why = "negative refused"; return -1; }
    if (dry) return 0;
    if (retry_left > 0) { retry_left--; return 1; }
    cur_val = v; applies++; if (nseen < 64) seen[nseen++] = v;
    return 0;
}
static void cfg(const char *l) { CHECK(sa2v_abl_cfg(l) == 1, "cfg not consumed: %s", l); }

static void test_stats(void) {
    uint32_t iv[200], wt[200], tmp[200];
    for (int i = 0; i < 200; i++) { iv[i] = 16667; wt[i] = 4000; }
    iv[0] = 50000; wt[0] = 60000;   /* wait > interval is clamped */
    sa2v_abl_seg_stats s; uint64_t sum = 0; for (int i = 0; i < 200; i++) sum += iv[i];
    sa2v_abl_seg_compute(iv, wt, 200, 200, sum, tmp, &s);
    CHECK(s.frames == 200 && s.kept == 200, "frames");
    CHECK(NEAR(s.p50, 16.667, 1e-9) && NEAR(s.p95, 16.667, 1e-9), "p50 %f p95 %f", s.p50, s.p95);
    CHECK(NEAR(s.p99, 16.667, 1e-9), "p99 %f (2 of 200 slowest: rank 198 is 16.667)", s.p99);
    CHECK(NEAR(s.mean, sum / 200.0 / 1000.0, 1e-9), "mean %f", s.mean);
    CHECK(NEAR(s.fps, 200e6 / sum, 1e-9), "fps");
    /* low1: slowest ceil(200/100) = 2 frames: 50000 and 16667 */
    CHECK(NEAR(s.low1, 2e6 / (50000.0 + 16667.0), 1e-9), "low1 %f", s.low1);
    /* cpu = iv - min(wt, iv): frame 0 -> 0, others 12667 */
    CHECK(NEAR(s.cpu_mean, 199 * 12.667 / 200, 1e-9), "cpu_mean %f", s.cpu_mean);
    CHECK(NEAR(s.cpu_p50, 12.667, 1e-9), "cpu_p50");
    CHECK(NEAR(s.wait_mean, (50000 + 199 * 4000) / 200.0 / 1000.0, 1e-9), "wait_mean %f", s.wait_mean);
    /* percentiles on 1..100 ms */
    uint32_t v[100], w[100]; for (int i = 0; i < 100; i++) { v[i] = (uint32_t)(100 - i) * 1000u; w[i] = 0; }
    sa2v_abl_seg_compute(v, w, 100, 100, 5050000, tmp, &s);
    CHECK(NEAR(s.p50, 50, 1e-9) && NEAR(s.p95, 95, 1e-9) && NEAR(s.p99, 99, 1e-9), "ranks %f %f %f", s.p50, s.p95, s.p99);
    CHECK(NEAR(s.low1, 1000.0 / 100.0, 1e-9), "low1 of 1..100 ms = 10 fps: %f", s.low1);
    sa2v_abl_seg_compute(v, w, 0, 0, 0, tmp, &s);
    CHECK(s.frames == 0 && s.mean == 0.0, "empty");
}
static void test_ci(void) {
    CHECK(NEAR(sa2v_abl_t95(1), 12.706, 1e-9) && NEAR(sa2v_abl_t95(3), 3.182, 1e-9) && NEAR(sa2v_abl_t95(30), 2.042, 1e-9) && NEAR(sa2v_abl_t95(1000), 1.96, 1e-9), "t table");
    const double d[4] = { 1, 2, 3, 4 }; double m, sd, lo, hi;
    sa2v_abl_ci(d, 4, &m, &sd, &lo, &hi);
    const double esd = sqrt(5.0 / 3.0), h = 3.182 * esd / 2.0;
    CHECK(NEAR(m, 2.5, 1e-12) && NEAR(sd, esd, 1e-12) && NEAR(lo, 2.5 - h, 1e-9) && NEAR(hi, 2.5 + h, 1e-9), "ci %f %f %f %f", m, sd, lo, hi);
    sa2v_abl_ci(d, 1, &m, &sd, &lo, &hi);
    CHECK(m == 1 && sd == 0 && lo == 1 && hi == 1, "n=1");
}
/* drive a simulated game at ~60 fps: variant B saves `gain_us` of game-thread time per frame; slow linear drift + noise */
static int run_sim(double gain_us, unsigned seconds, unsigned *frames_out) {
    uint64_t t = 0; unsigned f = 0; int stopped = 0; uint32_t rnd = 12345;
    while (t < (uint64_t)seconds * 1000000u) {
        rnd = rnd * 1103515245u + 12345u;
        const double noise = ((rnd >> 16) % 2001) - 1000.0;            /* +-1 ms */
        const double drift = 2.0 * (double)t / 1e6;                     /* +2 us per second of run */
        const double cpu = 14000.0 + drift + noise - (cur_val == 1 ? gain_us : 0.0);
        const uint32_t wt = 2500, iv = (uint32_t)(cpu + wt);
        t += iv; f++;
        if (sa2v_abl_frame(t, iv, wt)) { stopped = 1; break; }
    }
    if (frames_out) *frames_out = f;
    return stopped;
}
static void test_run(void) {
    sa2v_abl_reset(); logn = 0; logbuf[0] = 0; cur_val = -1; applies = 0; nseen = 0; retry_left = 2;
    cfg("ab_live=fake=0/1"); cfg("ab_live_seg=10"); cfg("ab_live_from=5"); cfg("ab_live_n=8"); cfg("ab_live_settle_ms=2000");
    CHECK(sa2v_abl_cfg("abc=1") == 0 && sa2v_abl_cfg("vtx_jobs=1") == 0, "foreign keys not consumed");
    CHECK(sa2v_abl_has("fake") && !sa2v_abl_has("other") && sa2v_abl_value("fake", 1) == 1, "has/value");
    sa2v_abl_register("fake", fake, NULL);
    CHECK(sa2v_abl_init(sink) == 1 && sa2v_abl_on == 1, "init: %s", logbuf);
    CHECK(count("BENCH ablive plan A=fake:0 B=fake:1 seg=10 from=5 n=8 pairs=4") == 1, "plan line: %s", logbuf);
    unsigned frames; const int stopped = run_sim(1000.0, 200, &frames);
    CHECK(stopped, "ab_live_exit=1 stops the run after the last segment");
    CHECK(frames < 90u * 62u, "stopped near 5 + 80 s (frames %u)", frames);
    CHECK(count("BENCH seg i=") == 8, "8 seg lines: %u", count("BENCH seg i="));
    /* abba: A B | B A | A B | B A, then A restored */
    const int want[9] = { 0, 1, 1, 0, 0, 1, 1, 0, 0 };
    CHECK(nseen == 9, "applies %u", nseen);
    for (unsigned i = 0; i < 9 && i < nseen; i++) CHECK(seen[i] == want[i], "apply %u = %d, want %d", i, seen[i], want[i]);
    CHECK(count("retries=2") == 1, "the first switch retried twice");
    CHECK(count("BENCH seg i=1 variant=B pair=0") == 1 && count("BENCH seg i=2 variant=B pair=1") == 1 && count("BENCH seg i=3 variant=A pair=1") == 1, "variant labels");
    CHECK(count("BENCH ablive running pairs=2") == 1 && count("BENCH ablive running pairs=3") == 1, "running summaries");
    CHECK(count("BENCH ablive final pairs=4 of=4") == 1, "final summary");
    const double d = field("BENCH ablive metric=cpu_mean pairs=4", "d"), lo = field("BENCH ablive metric=cpu_mean pairs=4", "lo"), hi = field("BENCH ablive metric=cpu_mean pairs=4", "hi");
    CHECK(NEAR(d, -1.0, 0.1) && hi < 0 && lo < d, "cpu d %f lo %f hi %f (want ~ -1.000 ms, interval below 0)", d, lo, hi);
    CHECK(field("BENCH ablive metric=cpu_mean pairs=4", "sig") == 1.0, "sig");
    CHECK(NEAR(field("BENCH ablive metric=wait_mean pairs=4", "d"), 0.0, 1e-6), "wait unchanged");
    CHECK(NEAR(field("BENCH ablive metric=mean pairs=4", "d"), -1.0, 0.1), "frame mean d");
    /* settle: the first measured frame is >= 2 s after the switch; segment 0 switch at ~5 s (+2 retry frames) */
    const double from0 = field("BENCH seg i=0", "from");
    CHECK(from0 >= 7.0 && from0 < 7.2, "seg 0 measured from %f", from0);
    CHECK(NEAR(field("BENCH seg i=0", "to"), 15.0, 0.05), "seg 0 ends at 15 s");
    sa2v_abl_finish();
    CHECK(count("exit before the plan ended") == 0, "no partial summary after a complete plan");
    CHECK(sa2v_abl_frame(1000000000ull, 16000, 0) == 0, "done: no more switches");
}
static void test_null_effect(void) {   /* no real difference: the interval must contain 0 (for this seed) */
    sa2v_abl_reset(); logn = 0; logbuf[0] = 0; cur_val = -1; nseen = 0; retry_left = 0;
    cfg("ab_live=fake=0/1"); cfg("ab_live_seg=10"); cfg("ab_live_from=5"); cfg("ab_live_n=8");
    sa2v_abl_register("fake", fake, NULL); sa2v_abl_init(sink);
    run_sim(0.0, 200, NULL);
    const double lo = field("BENCH ablive metric=cpu_mean pairs=4", "lo"), hi = field("BENCH ablive metric=cpu_mean pairs=4", "hi");
    CHECK(lo < 0 && hi > 0, "null effect interval %f..%f contains 0", lo, hi);
}
static void test_autostop_partial(void) {
    sa2v_abl_reset(); logn = 0; logbuf[0] = 0; cur_val = -1; nseen = 0; retry_left = 0;
    cfg("ab_live=fake=0/1"); cfg("ab_live_seg=10"); cfg("ab_live_from=5"); cfg("ab_live_n=20"); cfg("ab_live_autostop=1"); cfg("ab_live_min_pairs=3");
    sa2v_abl_register("fake", fake, NULL); sa2v_abl_init(sink);
    CHECK(run_sim(3000.0, 400, NULL), "autostop stops");
    CHECK(count("autostop (cpu interval excludes 0 after 3 pairs)") == 1, "autostop after 3 pairs: %s", logbuf);
    CHECK(cur_val == 0, "variant A restored");
    /* partial: exit after 3 segments, ab_live_exit=0 */
    sa2v_abl_reset(); logn = 0; logbuf[0] = 0; cur_val = -1; nseen = 0;
    cfg("ab_live=fake=0/1"); cfg("ab_live_seg=10"); cfg("ab_live_from=5"); cfg("ab_live_exit=0");
    sa2v_abl_register("fake", fake, NULL); sa2v_abl_init(sink);
    CHECK(!run_sim(1000.0, 38, NULL), "no stop before the end");
    sa2v_abl_finish();
    CHECK(count("exit before the plan ended: 3 of 8 segments complete") == 1 && count("BENCH ablive partial pairs=1 of=4") == 1, "partial: %s", logbuf);
}
static void test_refusals(void) {
    struct { const char *line; const char *want; } c[] = {
        { "ab_live=audio_native=1/2", "why=audio switches are never live" },
        { "ab_live=snd_core=0/1", "why=audio switches are never live" },
        { "ab_live=land_par=0/1", "key=land_par why=not live-switchable" },
        { "ab_live=fake=0/-1", "key=fake value=-1 why=negative refused" },
        { "ab_live=fake=0", "why=parse: fake: expected A/B values" },
        { "ab_live=fake=0/1,fake=1/0", "why=parse: fake twice" },
    };
    for (unsigned i = 0; i < sizeof c / sizeof c[0]; i++) {
        sa2v_abl_reset(); logn = 0; logbuf[0] = 0;
        cfg(c[i].line); sa2v_abl_register("fake", fake, NULL);
        CHECK(sa2v_abl_init(sink) == 0 && sa2v_abl_on == 0, "%s accepted", c[i].line);
        CHECK(strstr(logbuf, "BENCH ablive REFUSED") && strstr(logbuf, c[i].want), "%s: log %s", c[i].line, logbuf);
    }
    sa2v_abl_reset(); logn = 0; logbuf[0] = 0; cfg("ab_live=fake=0/1"); cfg("ab_live_n=7"); sa2v_abl_register("fake", fake, NULL);
    CHECK(sa2v_abl_init(sink) == 0 && strstr(logbuf, "why=bad timing"), "odd n refused");
    sa2v_abl_reset(); logn = 0; logbuf[0] = 0;
    CHECK(sa2v_abl_init(sink) == 0 && logn == 0 && sa2v_abl_frame(40000000, 16000, 0) == 0, "unset: silent, off");
    /* two switches, hex values */
    sa2v_abl_reset(); logn = 0; logbuf[0] = 0; cfg("ab_live=fake=0/1,fake2=0x10/0x20"); sa2v_abl_register("fake", fake, NULL); sa2v_abl_register("fake2", fake, NULL);
    CHECK(sa2v_abl_init(sink) == 1 && strstr(logbuf, "A=fake:0,fake2:16 B=fake:1,fake2:32"), "two switches: %s", logbuf);
    /* registry capacity (rc25 bug: reg[16], the 17th+ keys of main.c's 23 were dropped): the last of 40 keys is found;
     * an overflow says so instead of "not live-switchable" */
    sa2v_abl_reset(); logn = 0; logbuf[0] = 0; cfg("ab_live=k39=0/1");
    for (int i = 0; i < 40; i++) { char k[8]; snprintf(k, sizeof k, "k%d", i); sa2v_abl_register(k, fake, NULL); }
    CHECK(sa2v_abl_init(sink) == 1, "40 registrations: the 40th key accepted: %s", logbuf);
    sa2v_abl_reset(); logn = 0; logbuf[0] = 0; cfg("ab_live=last=0/1");
    for (int i = 0; i < SA2V_ABL_MAX_REG; i++) { char k[8]; snprintf(k, sizeof k, "k%d", i); sa2v_abl_register(k, fake, NULL); }
    sa2v_abl_register("last", fake, NULL);
    CHECK(sa2v_abl_init(sink) == 0 && strstr(logbuf, "why=registry full"), "overflow reported: %s", logbuf);
}
int main(void) {
    test_stats(); test_ci(); test_run(); test_null_effect(); test_autostop_partial(); test_refusals();
    printf("test_ablive: %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
