/* Lean PC24 rounding: counters and the LEAN log line (see sa2v_lean.h, docs/LEAN_ROUND.md). The variables themselves are weak in
 * the header (so the host difftests link the natives alone); this file gives the Vita build its strong definitions' home and the
 * log line. */
#include <stdio.h>
#include <string.h>
#include "sa2v_lean.h"
#include <math.h>
static const char *const lean_gname[LEAN_G_N] = {"set", "obj", "land", "cam", "hunt", "shadow", "part", "coll2", "dljob", "stage", "-"};
/* one line (empty while the key is off and nothing was counted): `LEAN fastr24 N | group calls/trips/redo ...` */
int sa2v_lean_line(char *b, int cap) {
    static int last_mode;
    int any = 0;
    for (int i = 0; i < LEAN_G_N; i++) any |= sa2v_lean_calls[i] || sa2v_lean_trips[i] || sa2v_lean_redo[i];
    if (!sa2v_fastr24 && !any) return 0;
    /* neon8: avoid 0.5s heartbeat log spam when fastr24=1 without LEAN_CHK; still print on mode change and whenever LEAN_CHK is active */
    if (!(sa2v_fastr24 & LEAN_CHK) && last_mode == sa2v_fastr24) return 0;
    last_mode = sa2v_fastr24;
    int n = snprintf(b, (size_t)cap, "LEAN fastr24 %d (1 = all groups, 0x10000 = per-call flag check; calls/trips are counted only with the check bit)", sa2v_fastr24);
    for (int i = 0; i < LEAN_G_N && n < cap - 48; i++)
        if (sa2v_lean_calls[i] || sa2v_lean_trips[i] || sa2v_lean_redo[i])
            n += snprintf(b + n, (size_t)(cap - n), " | %s calls %u trips %u redo %u", lean_gname[i], sa2v_lean_calls[i], sa2v_lean_trips[i], sa2v_lean_redo[i]);
    return n;
}

/* ---- on-device self-test of the flag rule (docs/LEAN_ROUND.md section 2): the same classes as runtime/tests/test_lean_round.c on the
 * game thread's own FPSCR. Whenever the plain conversion differs from the exact helper, OFC or UFC must be up after it. Runs once, from
 * the Present hook, the first frame the key is non-zero; the result is the SELFTEST part of the LEAN line. */
static __attribute__((noinline, cold)) double lt_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static double lt_exact(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return lt_wide(v);
}
#if defined(__arm__)
#define LT_REG "+w"
#else
#define LT_REG "+x"
#endif
static __attribute__((noinline)) double lt_plain(double v) { double r = (double)(float)v; __asm__ volatile("" : LT_REG(r) :: "memory"); return r; }
static struct { uint32_t done, values, dev, unflagged, flag_equal, nan_diff, c1_bad, fpscr; } LT;
static uint64_t lt_rng = 0x9E3779B97F4A7C15ull;
static uint64_t lt_rnd(void) { lt_rng ^= lt_rng << 13; lt_rng ^= lt_rng >> 7; lt_rng ^= lt_rng << 17; return lt_rng; }
static double lt_rexp(int lo, int hi) {
    const uint64_t m = lt_rnd() & UINT64_C(0x000FFFFFFFFFFFFF);
    const int e = lo + (int)(lt_rnd() % (uint64_t)(hi - lo + 1)) + 1023;
    const uint64_t b = ((lt_rnd() & 1) << 63) | ((uint64_t)e << 52) | m; double v; memcpy(&v, &b, 8); return v;
}
static void lt_one(double v) {
    const uint32_t c0 = lean_csr();
    lean_setcsr(c0 & ~LEAN_FM);
    const double p = lt_plain(v);
    const uint32_t fl = lean_csr() & LEAN_FM;
    lean_setcsr(c0);
    const double h = lt_exact(v);
    uint64_t hb, pb; memcpy(&hb, &h, 8); memcpy(&pb, &p, 8);
    LT.values++;
    if (v != v) { if (hb != pb) LT.nan_diff++; return; }   /* NaN payload class: outside the flag rule, documented */
    const double a = fabs(v);
    if (hb != pb) { LT.dev++; if (!fl) LT.unflagged++; } else if (fl) LT.flag_equal++;
    if (((a >= 0x1p-126 && a < 0x1p128 - 0x1p103) || a == 0 || isinf(a)) && (hb != pb || fl)) LT.c1_bad++;
}
static void lean_selftest(void) {
    LT.fpscr = lean_csr();
    static const double bnd[] = {0x1p-126, 0x1p-125, 0x1p126, 0x1p128, 0x1p-149, 0x1p-150, 0x1p-127, 0x1p-1022, 0x1p-1074, 0x1p1023,
        0x1.fffffep127, 0x1.ffffffp127, 0x1.fffffe8p127, 0x1.ffffff0000001p127, 0x1p-24, 0.0, -0.0, 1.0 / 0.0, -1.0 / 0.0};
    for (size_t i = 0; i < sizeof bnd / sizeof *bnd; i++) for (int d = -3; d <= 3; d++) {
        double v = bnd[i]; for (int k = 0; k < (d < 0 ? -d : d); k++) v = nextafter(v, d < 0 ? 0.0 : INFINITY); lt_one(v); lt_one(-v);
    }
    for (int i = 0; i < 20000; i++) {
        double v;
        switch (lt_rnd() % 6) {
        case 0: v = lt_rexp(-1074, 1023); break;
        case 1: v = lt_rexp(-160, -120); break;
        case 2: v = lt_rexp(120, 135); break;
        case 3: v = (double)(float)lt_rexp(-149, -126); break;
        case 4: v = lt_rexp(-125, 126); break;
        default: v = lt_rexp(-30, 30); break;
        }
        lt_one(v);
    }
    LT.done = 1;
}
/* game thread, once per Present (runtime/d3d9/sa2v_d3d9.c m_Present) */
void sa2v_lean_frame(void) {
    if (sa2v_fastr24 && !LT.done) lean_selftest();
}
int sa2v_lean_selftest_line(char *b, int cap) {
    static int printed;
    if (!LT.done || printed) return 0;
    printed = 1;
    return snprintf(b, (size_t)cap, "LEAN selftest (game thread, fpscr 0x%08x): values %u, plain != exact %u of which without OFC/UFC %u (must be 0), flag raised but equal %u, "
                    "NaN payload differences %u, exact-region violations %u (must be 0)", LT.fpscr, LT.values, LT.dev, LT.unflagged, LT.flag_equal, LT.nan_diff, LT.c1_bad);
}
