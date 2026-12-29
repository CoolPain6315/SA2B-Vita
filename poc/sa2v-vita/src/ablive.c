/* ablive.c: in-boot A/B (see ablive.h, docs/LIVE_AB.md). Platform-free: no Vita headers, no allocation. */
#include "ablive.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int sa2v_abl_on;

typedef struct { char key[32]; int v[2]; sa2v_abl_fn fn; void *ctx; } abl_sw;
typedef struct { char key[32]; sa2v_abl_fn fn; void *ctx; } abl_reg;
static struct {
    abl_sw sw[SA2V_ABL_MAX_SW]; unsigned nsw;
    abl_reg reg[SA2V_ABL_MAX_REG]; unsigned nreg, nreg_lost;
    unsigned seg_s, from_s, n, settle_ms, abba, exit_end, autostop, min_pairs;
    int parse_bad; char parse_why[96];
    void (*sink)(const char *);
    /* run state */
    int started, done, summarized, pending, cur;      /* pending: the current segment's switch has not applied yet */
    unsigned seg;                                    /* current segment index */
    uint64_t seg_end_us, meas_from_us;               /* nominal end of the segment; measurement start (switch + settle) */
    uint32_t nf, nk; uint64_t sum_iv;                /* frames in the measured part, kept, interval sum */
    unsigned retries;
    sa2v_abl_seg_stats st[SA2V_ABL_MAX_SEG]; int var[SA2V_ABL_MAX_SEG];
} A = { .seg_s = 25, .from_s = 30, .n = 8, .settle_ms = 3000, .abba = 1, .exit_end = 1, .min_pairs = 3 };
static uint32_t s_iv[SA2V_ABL_SEG_FRAMES], s_wt[SA2V_ABL_SEG_FRAMES], s_tmp[SA2V_ABL_SEG_FRAMES];

static void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *fmt, ...) {
    char b[1536]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (A.sink) A.sink(b); else fprintf(stderr, "%s\n", b);
}

/* ------------------------------------------------------------------------------------------------ config */
static void parse_live(const char *p) {
    A.nsw = 0;
    while (*p) {
        while (*p == ',' || *p == ' ') p++;
        if (!*p) break;
        const char *eq = strchr(p, '=');
        if (!eq || eq == p || (size_t)(eq - p) >= sizeof A.sw[0].key) { A.parse_bad = 1; snprintf(A.parse_why, sizeof A.parse_why, "bad item near '%.20s'", p); return; }
        if (A.nsw >= SA2V_ABL_MAX_SW) { A.parse_bad = 1; snprintf(A.parse_why, sizeof A.parse_why, "more than %d switches", SA2V_ABL_MAX_SW); return; }
        abl_sw *s = &A.sw[A.nsw]; memset(s, 0, sizeof *s);
        memcpy(s->key, p, (size_t)(eq - p)); s->key[eq - p] = 0;
        char *e; s->v[0] = (int)strtol(eq + 1, &e, 0);
        if (e == eq + 1 || *e != '/') { A.parse_bad = 1; snprintf(A.parse_why, sizeof A.parse_why, "%s: expected A/B values", s->key); return; }
        const char *b = e + 1; s->v[1] = (int)strtol(b, &e, 0);
        if (e == b || (*e && *e != ',' && *e != ' ')) { A.parse_bad = 1; snprintf(A.parse_why, sizeof A.parse_why, "%s: bad B value", s->key); return; }
        for (unsigned i = 0; i < A.nsw; i++) if (!strcmp(A.sw[i].key, s->key)) { A.parse_bad = 1; snprintf(A.parse_why, sizeof A.parse_why, "%s twice", s->key); return; }
        A.nsw++; p = e;
    }
}
int sa2v_abl_cfg(const char *l) {
    if (strncmp(l, "ab_live", 7)) return 0;
    const char *v = strchr(l, '=');
    if (!v) return 0;
    v++;
    if (!strncmp(l, "ab_live=", 8)) parse_live(v);
    else if (!strncmp(l, "ab_live_seg=", 12)) A.seg_s = (unsigned)atoi(v);
    else if (!strncmp(l, "ab_live_from=", 13)) A.from_s = (unsigned)atoi(v);
    else if (!strncmp(l, "ab_live_n=", 10)) A.n = (unsigned)atoi(v);
    else if (!strncmp(l, "ab_live_settle_ms=", 18)) A.settle_ms = (unsigned)atoi(v);
    else if (!strncmp(l, "ab_live_order=", 14)) A.abba = strncmp(v, "abab", 4) != 0;
    else if (!strncmp(l, "ab_live_exit=", 13)) A.exit_end = (unsigned)atoi(v);
    else if (!strncmp(l, "ab_live_autostop=", 17)) A.autostop = (unsigned)atoi(v);
    else if (!strncmp(l, "ab_live_min_pairs=", 18)) A.min_pairs = (unsigned)atoi(v);
    else return 0;
    return 1;
}
int sa2v_abl_has(const char *key) { for (unsigned i = 0; i < A.nsw; i++) if (!strcmp(A.sw[i].key, key)) return 1; return 0; }
int sa2v_abl_value(const char *key, int var) { for (unsigned i = 0; i < A.nsw; i++) if (!strcmp(A.sw[i].key, key)) return A.sw[i].v[var & 1]; return 0; }
void sa2v_abl_register(const char *key, sa2v_abl_fn fn, void *ctx) {
    if (A.nreg >= sizeof A.reg / sizeof A.reg[0] || strlen(key) >= sizeof A.reg[0].key) { A.nreg_lost++; return; }   /* reported by init */
    abl_reg *r = &A.reg[A.nreg++]; snprintf(r->key, sizeof r->key, "%s", key); r->fn = fn; r->ctx = ctx;
}
static void variant_str(int var, char *b, size_t cap) {
    size_t n = 0; b[0] = 0;
    for (unsigned i = 0; i < A.nsw && n + 1 < cap; i++) n += (size_t)snprintf(b + n, cap - n, "%s%s:%d", i ? "," : "", A.sw[i].key, A.sw[i].v[var]);
    if (n >= cap) b[cap - 1] = 0;
}
static int is_audio_key(const char *k) {
    return !strncmp(k, "audio", 5) || !strncmp(k, "aud", 3) || !strncmp(k, "snd", 3) || !strncmp(k, "sound", 5) || !strncmp(k, "own_prio", 8);
}
int sa2v_abl_init(void (*sink)(const char *)) {
    A.sink = sink; sa2v_abl_on = 0;
    if (!A.nsw && !A.parse_bad) return 0;
    if (A.parse_bad) { out("BENCH ablive REFUSED why=parse: %s (normal run, no live switching)", A.parse_why); return 0; }
    if (A.seg_s < 5 || A.n < 2 || A.n > SA2V_ABL_MAX_SEG || (A.n & 1u) || (uint64_t)A.settle_ms >= 1000ull * A.seg_s) {
        out("BENCH ablive REFUSED why=bad timing (seg %u s >= 5, n %u even 2..%d, settle %u ms < seg)", A.seg_s, A.n, SA2V_ABL_MAX_SEG, A.settle_ms);
        return 0;
    }
    for (unsigned i = 0; i < A.nsw; i++) {
        abl_sw *s = &A.sw[i];
        if (is_audio_key(s->key)) { out("BENCH ablive REFUSED key=%s why=audio switches are never live (audio stability first)", s->key); return 0; }
        for (unsigned k = 0; k < A.nreg; k++) if (!strcmp(A.reg[k].key, s->key)) { s->fn = A.reg[k].fn; s->ctx = A.reg[k].ctx; }
        if (!s->fn && A.nreg_lost) { out("BENCH ablive REFUSED key=%s why=registry full (%u registrations dropped; raise SA2V_ABL_MAX_REG)", s->key, A.nreg_lost); return 0; }
        if (!s->fn) { out("BENCH ablive REFUSED key=%s why=not live-switchable (no registered switch; docs/LIVE_AB.md)", s->key); return 0; }
        for (int v = 0; v < 2; v++) {
            const char *why = "refused";
            if (s->fn(s->ctx, s->v[v], 1, &why) != 0) { out("BENCH ablive REFUSED key=%s value=%d why=%s", s->key, s->v[v], why); return 0; }
        }
    }
    char a[480], b[480]; variant_str(0, a, sizeof a); variant_str(1, b, sizeof b);
    out("BENCH ablive plan A=%s B=%s seg=%u from=%u n=%u pairs=%u settle_ms=%u order=%s exit=%u autostop=%u min_pairs=%u (seg lines: B-A per pair, cpu = frame - GXM/GPU wait = core-0 game thread)",
        a, b, A.seg_s, A.from_s, A.n, A.n / 2, A.settle_ms, A.abba ? "abba" : "abab", A.exit_end, A.autostop, A.min_pairs);
    sa2v_abl_on = 1;
    return 1;
}

/* ------------------------------------------------------------------------------------------------ statistics */
static int u32cmp(const void *x, const void *y) { const uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y; return a < b ? -1 : a > b; }
static double pct(const uint32_t *v, uint32_t k, double q) {   /* nearest rank of sorted v[0..k), ms (as BENCH steady) */
    uint32_t i = (uint32_t)(q * k + 0.999999); if (i < 1) i = 1; if (i > k) i = k;
    return v[i - 1] / 1000.0;
}
void sa2v_abl_seg_compute(const uint32_t *iv, const uint32_t *wt, uint32_t n, uint32_t frames, uint64_t sum_iv_us,
                          uint32_t *tmp, sa2v_abl_seg_stats *o) {
    memset(o, 0, sizeof *o);
    o->frames = frames; o->kept = n;
    if (!n || !frames || !sum_iv_us) return;
    o->fps = 1e6 * frames / (double)sum_iv_us;
    o->mean = sum_iv_us / 1000.0 / frames;
    memcpy(tmp, iv, n * sizeof *tmp); qsort(tmp, n, sizeof *tmp, u32cmp);
    o->p50 = pct(tmp, n, 0.5); o->p95 = pct(tmp, n, 0.95); o->p99 = pct(tmp, n, 0.99);
    { const uint32_t m = (n + 99u) / 100u; uint64_t s = 0; for (uint32_t i = n - m; i < n; i++) s += tmp[i]; o->low1 = s ? 1e6 * m / (double)s : 0.0; }
    uint64_t ws = 0;
    for (uint32_t i = 0; i < n; i++) { const uint32_t w = wt[i] > iv[i] ? iv[i] : wt[i]; ws += w; tmp[i] = iv[i] - w; }
    qsort(tmp, n, sizeof *tmp, u32cmp);
    o->cpu_p50 = pct(tmp, n, 0.5); o->cpu_p95 = pct(tmp, n, 0.95);
    { uint64_t is = 0; for (uint32_t i = 0; i < n; i++) is += iv[i];
      o->wait_mean = ws / 1000.0 / n; o->cpu_mean = (is - ws) / 1000.0 / n; }
}
double sa2v_abl_t95(unsigned df) {
    static const double t[31] = { 0, 12.706, 4.303, 3.182, 2.776, 2.571, 2.447, 2.365, 2.306, 2.262, 2.228, 2.201, 2.179, 2.160, 2.145,
                                  2.131, 2.120, 2.110, 2.101, 2.093, 2.086, 2.080, 2.074, 2.069, 2.064, 2.060, 2.056, 2.052, 2.048, 2.045, 2.042 };
    if (df < 1) return 0.0;
    if (df <= 30) return t[df];
    return df <= 60 ? 2.000 : df <= 120 ? 1.980 : 1.960;
}
void sa2v_abl_ci(const double *d, unsigned n, double *mean, double *sd, double *lo, double *hi) {
    double m = 0, v = 0;
    for (unsigned i = 0; i < n; i++) m += d[i];
    m = n ? m / n : 0.0;
    for (unsigned i = 0; i < n; i++) v += (d[i] - m) * (d[i] - m);
    const double s = n > 1 ? sqrt(v / (n - 1)) : 0.0, h = n > 1 ? sa2v_abl_t95(n - 1) * s / sqrt((double)n) : 0.0;
    *mean = m; *sd = s; *lo = m - h; *hi = m + h;
}

/* ------------------------------------------------------------------------------------------------ run */
static int seg_variant(unsigned i) { const unsigned p = i / 2u, pos = i & 1u; return (int)(A.abba && (p & 1u) ? 1u - pos : pos); }
/* apply variant v to every switch; 0 done, 1 retry next frame (some applied: they are idempotent), < 0 refused */
static int apply_variant(int v, const char **why_key, const char **why) {
    int rc = 0;
    for (unsigned i = 0; i < A.nsw; i++) {
        const char *w = "refused";
        const int r = A.sw[i].fn(A.sw[i].ctx, A.sw[i].v[v], 0, &w);
        if (r < 0) { *why_key = A.sw[i].key; *why = w; return r; }
        if (r > 0) rc = 1;
    }
    return rc;
}
static const char *const metric_name[] = { "cpu_mean", "cpu_p50", "cpu_p95", "mean", "p50", "p95", "p99", "low1", "fps", "wait_mean" };
#define NMET (sizeof metric_name / sizeof metric_name[0])
static double metric(const sa2v_abl_seg_stats *s, unsigned m) {
    switch (m) { case 0: return s->cpu_mean; case 1: return s->cpu_p50; case 2: return s->cpu_p95; case 3: return s->mean; case 4: return s->p50;
                 case 5: return s->p95; case 6: return s->p99; case 7: return s->low1; case 8: return s->fps; default: return s->wait_mean; }
}
/* the summary over the complete pairs among the first nseg segments; returns 1 when the cpu interval excludes 0 */
static int summary(unsigned nseg, const char *kind) {
    const unsigned np = nseg / 2u;
    if (!np) { out("BENCH ablive %s pairs=0 (no complete pair)", kind); return 0; }
    char a[480], b[480]; variant_str(0, a, sizeof a); variant_str(1, b, sizeof b);
    out("BENCH ablive %s pairs=%u of=%u A=%s B=%s (d = B - A per pair, mean over pairs, 95%% t interval lo..hi; sig=1: interval excludes 0)",
        kind, np, A.n / 2u, a, b);
    int sig_cpu = 0;
    for (unsigned m = 0; m < NMET; m++) {
        double d[SA2V_ABL_MAX_SEG / 2], ma = 0, mb = 0; unsigned k = 0;
        for (unsigned p = 0; p < np; p++) {
            const sa2v_abl_seg_stats *x = &A.st[2u * p], *y = &A.st[2u * p + 1u];
            if (!x->kept || !y->kept) continue;           /* a segment without measured frames: the pair is not counted */
            const int xa = A.var[2u * p] == 0;
            const double va = metric(xa ? x : y, m), vb = metric(xa ? y : x, m);
            d[k++] = vb - va; ma += va; mb += vb;
        }
        if (!k) { if (m == 0) out("BENCH ablive %s: no pair with measured frames", kind); break; }
        double mean, sd, lo, hi; sa2v_abl_ci(d, k, &mean, &sd, &lo, &hi);
        const int sig = k > 1 && (lo > 0.0 || hi < 0.0);
        if (m == 0) sig_cpu = sig;
        out("BENCH ablive metric=%s pairs=%u a=%.3f b=%.3f d=%+.3f pct=%+.2f sd=%.3f lo=%+.3f hi=%+.3f sig=%d",
            metric_name[m], k, ma / k, mb / k, mean, ma ? 100.0 * mean / (ma / k) : 0.0, sd, lo, hi, sig);
    }
    return sig_cpu;
}
static void begin_segment(uint64_t t) {
    A.cur = seg_variant(A.seg); A.pending = 1; A.retries = 0;
    A.seg_end_us = (uint64_t)A.from_s * 1000000u + (uint64_t)(A.seg + 1u) * A.seg_s * 1000000u;
    A.nf = A.nk = 0; A.sum_iv = 0; A.meas_from_us = ~0ull;
    (void)t;
}
static void close_segment(uint64_t t) {
    sa2v_abl_seg_stats *s = &A.st[A.seg];
    sa2v_abl_seg_compute(s_iv, s_wt, A.nk, A.nf, A.sum_iv, s_tmp, s);
    A.var[A.seg] = A.cur;
    const double from = A.meas_from_us == ~0ull ? 0.0 : A.meas_from_us / 1e6;
    out("BENCH seg i=%u variant=%c pair=%u from=%.1f to=%.1f frames=%u kept=%u fps=%.2f mean=%.2f p50=%.2f p95=%.2f p99=%.2f low1=%.2f cpu_mean=%.2f cpu_p50=%.2f cpu_p95=%.2f wait_mean=%.2f retries=%u",
        A.seg, A.cur ? 'B' : 'A', A.seg / 2u, from, t / 1e6, s->frames, s->kept, s->fps, s->mean, s->p50, s->p95, s->p99, s->low1,
        s->cpu_mean, s->cpu_p50, s->cpu_p95, s->wait_mean, A.retries);
}
static void end_run(int stop_reason_auto) {
    A.done = 1;
    A.summarized = 1;
    const char *k = "", *w = "";
    if (apply_variant(0, &k, &w) < 0) out("BENCH ablive restore A refused key=%s why=%s", k, w);
    (void)stop_reason_auto;
}
int sa2v_abl_frame(uint64_t t, uint32_t iv, uint32_t wt) {
    if (A.done) return 0;
    if (!A.started) {
        if (t < (uint64_t)A.from_s * 1000000u) return 0;
        A.started = 1; A.seg = 0; begin_segment(t);
    } else {
        if (t >= A.meas_from_us) {   /* the frame that just presented belongs to the measured part */
            A.nf++; A.sum_iv += iv;
            if (A.nk < SA2V_ABL_SEG_FRAMES) { s_iv[A.nk] = iv; s_wt[A.nk] = wt; A.nk++; }
        }
        if (t >= A.seg_end_us) {
            close_segment(t);
            A.seg++;
            const unsigned np = A.seg / 2u;
            int sig = 0;
            if (!(A.seg & 1u) && np >= 2u && A.seg < A.n) sig = summary(A.seg, "running");
            if (A.seg >= A.n) {
                summary(A.seg, "final");
                end_run(0);
                out("BENCH ablive end segments=%u%s", A.seg, A.exit_end ? " (ab_live_exit=1: ending the run)" : " (variant A kept)");
                return A.exit_end != 0;
            }
            if (A.autostop && !(A.seg & 1u) && np >= A.min_pairs && sig) {
                summary(A.seg, "final");
                end_run(1);
                out("BENCH ablive end segments=%u autostop (cpu interval excludes 0 after %u pairs)", A.seg, np);
                return 1;
            }
            begin_segment(t);
        }
    }
    if (A.pending) {   /* switch at this frame boundary (right after Present) */
        const char *k = "", *w = "";
        const int r = apply_variant(A.cur, &k, &w);
        if (r < 0) {
            out("BENCH ablive ABORT seg=%u key=%s why=%s (live switching stopped)", A.seg, k, w);
            A.done = 1; sa2v_abl_on = 0;
            return 0;
        }
        if (r > 0) { A.retries++; return 0; }
        A.pending = 0;
        A.meas_from_us = t + (uint64_t)A.settle_ms * 1000u;
        if (A.meas_from_us > A.seg_end_us) A.meas_from_us = A.seg_end_us;
        char v[200]; variant_str(A.cur, v, sizeof v);
        out("BENCH ablive switch seg=%u variant=%c t=%.2f %s", A.seg, A.cur ? 'B' : 'A', t / 1e6, v);
    }
    return 0;
}
void sa2v_abl_finish(void) {
    if (!sa2v_abl_on || A.summarized) return;
    A.summarized = 1;
    out("BENCH ablive exit before the plan ended: %u of %u segments complete", A.seg, A.n);
    summary(A.seg, "partial");
}
void sa2v_abl_reset(void) {   /* host tests: back to the defaults, nothing configured or registered */
    memset(&A, 0, sizeof A);
    A.seg_s = 25; A.from_s = 30; A.n = 8; A.settle_ms = 3000; A.abba = 1; A.exit_end = 1; A.min_pairs = 3;
    sa2v_abl_on = 0;
}
