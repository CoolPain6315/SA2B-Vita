/* Host proof for the lean PC24 rounding (runtime/native/sa2v_lean.h, docs/LEAN_ROUND.md section 2).
 * H = the natives' exact helper r24 (copy of sa2v_collnat.c), P = the plain conversion pair (double)(float)v.
 * Claims tested (round-to-nearest, the game's rounding mode):
 *  C1  P(v) == H(v) bit for bit for |v| in [2^-126, 2^128 - 2^103), +-0, +-inf, and exactly-representable float subnormals
 *  C2  whenever P(v) != H(v) (NaN payload aside) the FP unit raised overflow or underflow during P's conversion
 *  C3  chains: an expression of float-valued double operations rounded after each step by H vs P (what GCC narrows to float ops)
 *      gives equal results when no overflow / underflow flag was raised by the P run, over random and adversarial exponents
 *  C4  NaN: P and H differ only in the payload bits below float's resolution (and sNaN quieting)
 * Mutants (must be caught): M1 P with the last mantissa bit flipped; M2 a flag predicate that ignores underflow; M3 one that ignores overflow.
 * Build: clang -O1 runtime/tests/test_lean_round.c -o /tmp/test_lean_round && /tmp/test_lean_round [N]  (default 20000000 values) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <xmmintrin.h>
#define FM_O 0x08u   /* MXCSR OE */
#define FM_U 0x10u   /* MXCSR UE */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static double H(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return r24_wide(v);
}
static volatile double sink;
static __attribute__((noinline)) double P(double v) { double r = (double)(float)v; __asm__ volatile("" : "+x"(r) :: "memory"); return r; }
static uint64_t rng = 0x9E3779B97F4A7C15ull;
static uint64_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }
static uint64_t bits(double v) { uint64_t b; memcpy(&b, &v, 8); return b; }
static double frombits(uint64_t b) { double v; memcpy(&v, &b, 8); return v; }
static int isnan_(double v) { return v != v; }
static long n_tot, n_diff, n_diff_noflag, n_flag_equal, n_c1_bad, n_nan, n_nan_payload_only;
static long m1_caught, m2_missed, m3_missed;
static unsigned flags_of(double v) {
    __asm__ volatile("" ::: "memory"); _mm_setcsr(_mm_getcsr() & ~0x3Fu); __asm__ volatile("" ::: "memory");
    sink = P(v);
    __asm__ volatile("" ::: "memory"); const unsigned f = _mm_getcsr() & (FM_O | FM_U); __asm__ volatile("" ::: "memory");
    return f;
}
/* one value through all claims */
static void check(double v) {
    const double h = H(v), p = P(v);
    const unsigned fl = flags_of(v);
    n_tot++;
    const double a = fabs(v);
    if (isnan_(v)) {
        n_nan++;
        if (!(isnan_(h) && isnan_(p))) { printf("C4 FAIL nan %016llx\n", (unsigned long long)bits(v)); n_c1_bad++; return; }
        /* payload: P keeps the top 22 payload bits and sets the quiet bit; allowed to differ from H only below that */
        if ((bits(h) ^ bits(p)) & ~(UINT64_C(0x1FFFFFFF) | UINT64_C(0x0008000000000000))) n_c1_bad++;   /* sign / exponent / kept payload bits differ: never */
        if (bits(h) != bits(p)) n_nan_payload_only++;
        return;
    }
    const int same = bits(h) == bits(p);
    if (!same) {
        n_diff++;
        if (!fl) { n_diff_noflag++; if (n_diff_noflag < 5) printf("C2 FAIL v=%a H=%a P=%a flags=0\n", v, h, p); }
        /* mutants of the predicate: dropping one flag must lose a deviation somewhere over the run */
        if (!(fl & FM_O)) m3_missed++;
        if (!(fl & FM_U)) m2_missed++;
    } else if (fl) n_flag_equal++;
    /* C1: the claimed exact region needs no flag and no difference */
    const double lo = 0x1p-126, hi = 0x1p128 - 0x1p103;
    if ((a >= lo && a < hi) || a == 0 || isinf(a)) {
        if (!same || fl) { n_c1_bad++; if (n_c1_bad < 5) printf("C1 FAIL v=%a H=%a P=%a flags=%x\n", v, h, p, fl); }
    }
    /* M1: the flipped-LSB lean result differs from H in the exact region (the exact-region test above would be caught) */
    if (a >= lo && a < hi) { float f = (float)v; uint32_t u; memcpy(&u, &f, 4); u ^= 1; memcpy(&f, &u, 4); if ((double)f != h) m1_caught++; }
}
static double rand_exp(int lo, int hi) {   /* random double with unbiased exponent in [lo, hi], random sign and mantissa */
    uint64_t m = rnd() & UINT64_C(0x000FFFFFFFFFFFFF);
    int e = lo + (int)(rnd() % (uint64_t)(hi - lo + 1)) + 1023;
    return frombits(((rnd() & 1) << 63) | ((uint64_t)e << 52) | m);
}
/* C3: random expression trees; float-valued inputs; each op rounded by H (exact flow) or P (lean flow) */
static double op(int k, double a, double b) { switch (k & 3) { case 0: return a + b; case 1: return a - b; case 2: return a * b; default: return b != 0 ? a / b : a; } }
static long c3_runs, c3_flagged, c3_diff, c3_diff_noflag;
static void chain(int emin, int emax) {
    double in[6]; for (int i = 0; i < 6; i++) in[i] = (double)(float)rand_exp(emin, emax);
    if ((rnd() & 15) == 0) in[rnd() % 6] = 0;
    int ks[5]; for (int i = 0; i < 5; i++) ks[i] = (int)(rnd() & 3);
    double h = in[0], p = in[0];
    _mm_setcsr(_mm_getcsr() & ~0x3Fu);
    for (int i = 0; i < 5; i++) { h = H(op(ks[i], h, in[i + 1])); }
    _mm_setcsr(_mm_getcsr() & ~0x3Fu);
    for (int i = 0; i < 5; i++) { p = P(op(ks[i], p, in[i + 1])); }
    const unsigned fl = _mm_getcsr() & (FM_O | FM_U);
    c3_runs++;
    if (fl) c3_flagged++;
    if (!(isnan_(h) && isnan_(p)) && bits(h) != bits(p)) { c3_diff++; if (!fl) { c3_diff_noflag++; if (c3_diff_noflag < 5) printf("C3 FAIL ks=%d%d%d%d%d in0=%a in1=%a in2=%a H=%a P=%a\n", ks[0], ks[1], ks[2], ks[3], ks[4], in[0], in[1], in[2], h, p); } }
}
int main(int argc, char **argv) {
    const long N = argc > 1 ? atol(argv[1]) : 20000000;
    /* classes: boundaries, then random exponents over the whole double range with extra weight near float's limits */
    const double bnd[] = {0x1p-126, 0x1p-125, 0x1p126, 0x1p128, 0x1p-149, 0x1p-150, 0x1p-127, 0x1p-1022, 0x1p-1074, 0x1p1023, 0x1.fffffep127, 0x1.ffffffp127, 0x1.fffffe8p127, 0x1.ffffff0000001p127, 0x1p-24, 0.0, -0.0, INFINITY, -INFINITY};
    for (size_t i = 0; i < sizeof bnd / sizeof *bnd; i++) for (int d = -3; d <= 3; d++) {
        double v = bnd[i]; for (int k = 0; k < abs(d); k++) v = nextafter(v, d < 0 ? 0.0 : INFINITY); check(v); check(-v);
    }
    for (long i = 0; i < N; i++) {
        double v;
        switch (rnd() % 8) {
        case 0: v = rand_exp(-1074 + 0, 1023); break;                          /* the whole range */
        case 1: v = rand_exp(-160, -120); break;                               /* float underflow edge */
        case 2: v = rand_exp(120, 135); break;                                 /* float overflow edge */
        case 3: v = (double)(float)rand_exp(-149, -126) ; break;               /* exact float subnormals / smallest normals (float-valued) */
        case 4: v = rand_exp(-125, 126); break;                                /* the helper's own normal range */
        case 5: { v = frombits(rnd()); } break;                                /* any bit pattern (NaNs, subnormal doubles, ...) */
        case 6: v = ldexp((double)(int32_t)rnd() * 1.0, -(int)(rnd() % 200)); break;
        default: v = rand_exp(-30, 30); break;
        }
        check(v);
    }
    /* C3 chains across several exponent windows (inputs are floats) */
    const int win[][2] = {{-20, 20}, {-60, 60}, {-126, 127}, {-149, -100}, {60, 127}, {-40, 90}};
    for (long i = 0; i < N / 4; i++) { const int *w = win[i % 6]; chain(w[0], w[1]); }
    printf("values %ld | P != H %ld, of which no OE/UE flag %ld (C2: must be 0) | flag raised but equal %ld (conservative) | C1/C4 violations %ld\n",
           n_tot, n_diff, n_diff_noflag, n_flag_equal, n_c1_bad);
    printf("NaN inputs %ld, payload-only differences %ld (C4)\n", n_nan, n_nan_payload_only);
    printf("chains %ld: flagged %ld, P != H %ld, of which unflagged %ld (C3: must be 0)\n", c3_runs, c3_flagged, c3_diff, c3_diff_noflag);
    printf("mutants: M1 flipped-LSB lean differs from H in %ld of the exact-region values (caught if > 0); M2 (ignore underflow flag) would miss %ld deviations; M3 (ignore overflow flag) would miss %ld\n",
           m1_caught, m2_missed, m3_missed);
    const int ok = n_diff_noflag == 0 && n_c1_bad == 0 && c3_diff_noflag == 0 && m1_caught > 0 && m2_missed > 0 && m3_missed > 0 && n_diff > 0;
    printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
