/* Host test of gxm/sa2v_gxm_fast.h: each helper against the original expression (random + boundary), then mutants that the
 * same checks must catch (a check that cannot fail proves nothing). make -C runtime test-gxm-fast */
#include "sa2v_gxm_fast.h"
#include <stdio.h>
#include <stdlib.h>
static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
/* mutants */
static int m_eq_lastword(const void *a, const void *b, unsigned n) { return n ? memcmp(a, b, 4u * (n - 1)) == 0 : 1; }       /* ignores the last word */
static int m_eq_first(const void *a, const void *b, unsigned n) { return n ? memcmp(a, b, 4) == 0 : 1; }                      /* first word only */
static int m_lt_le(uint32_t b, uint32_t s, uint32_t n) { return (uint64_t)b <= (uint64_t)n * s; }                              /* off by one */
static int m_lt_32(uint32_t b, uint32_t s, uint32_t n) { return b < (uint32_t)(n * s); }                                       /* 32-bit overflow */
static int m_le_lt(uint32_t b, uint32_t s, uint32_t m) { return (uint64_t)b < (uint64_t)m * s; }                               /* off by one */
static int m_le_32(uint32_t b, uint32_t s, uint32_t m) { return b < (uint32_t)((m + 1u) * s); }                                /* 32-bit overflow */
typedef int (*eqf)(const void *, const void *, unsigned);
typedef int (*cmpf)(uint32_t, uint32_t, uint32_t);
static long run_eq(eqf f, int *fail) {
    long n = 0;
    for (int it = 0; it < 200000; it++) {
        uint32_t a[20], b[20]; unsigned w = rnd() % 21;
        for (int i = 0; i < 20; i++) a[i] = rnd();
        memcpy(b, a, sizeof a);
        int k = rnd() % 4;
        if (k && w) { b[rnd() % w] ^= 1u << (rnd() % 32); }                          /* one bit differs inside the compared words */
        if (k == 3) b[19] ^= 5;                                                      /* a difference outside is irrelevant when w < 20 */
        int want = memcmp(a, b, 4u * w) == 0;
        if (f(a, b, w) != want) (*fail)++;
        n++;
    }
    /* unaligned blocks */
    uint8_t buf1[96], buf2[96];
    for (int it = 0; it < 20000; it++) {
        for (int i = 0; i < 96; i++) buf1[i] = (uint8_t)rnd();
        memcpy(buf2, buf1, 96);
        unsigned w = rnd() % 16, o1 = rnd() % 4, o2 = rnd() % 4;
        memcpy(buf2 + o2, buf1 + o1, 4u * w + 4); if (rnd() & 1) buf2[o2 + rnd() % (4 * w + 1)] ^= 0x10;
        int want = memcmp(buf1 + o1, buf2 + o2, 4u * w) == 0;
        if (f(buf1 + o1, buf2 + o2, w) != want) (*fail)++;
        n++;
    }
    return n;
}
static int run_cmp(cmpf f, int le) {
    int fail = 0;
    static const uint32_t edge[] = {0, 1, 2, 3, 4, 7, 8, 12, 16, 24, 28, 32, 36, 4096, 65535, 65536, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFEu, 0xFFFFFFFFu};
    static const uint32_t strd[] = {4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 64, 100, 4096};
    for (unsigned i = 0; i < sizeof edge / 4; i++) for (unsigned j = 0; j < sizeof strd / 4; j++) for (unsigned k = 0; k < sizeof edge / 4; k++) {
        uint32_t b = edge[i], s = strd[j], n = edge[k];
        for (int d = -2; d <= 2; d++) {                       /* boundary: bytes around n*stride */
            uint64_t t = (uint64_t)(le ? n + 1ull : n) * s + (int64_t)d; if (t > 0xFFFFFFFFull) continue;
            uint32_t bb = (uint32_t)t;
            int want = le ? (bb / s <= n) : (bb / s < n);
            if (f(bb, s, n) != want) fail++;
        }
        int want = le ? (b / s <= n) : (b / s < n);
        if (f(b, s, n) != want) fail++;
    }
    for (int it = 0; it < 2000000; it++) {
        uint32_t b = rnd() ^ (rnd() << 16), s = 4 * (1 + rnd() % 64), n = (rnd() & 1) ? rnd() % 5000 : rnd() ^ (rnd() << 16);
        if (rnd() & 1) b = (uint32_t)((uint64_t)(le ? n + 1ull : n) * s + (int)(rnd() % 5) - 2);      /* near the boundary (wraps harmlessly) */
        int want = le ? (b / s <= n) : (b / s < n);
        if (f(b, s, n) != want) fail++;
    }
    return fail;
}
int main(void) {
    int bad = 0, f;
    f = 0; long n = run_eq(sa2v_w32_eq, &f); printf("w32_eq vs memcmp: %ld cases, %d mismatches\n", n, f); bad += f != 0;
    f = run_cmp(sa2v_udiv_lt, 0); printf("udiv_lt vs b/s<n: %d mismatches\n", f); bad += f != 0;
    f = run_cmp(sa2v_udiv_le, 1); printf("udiv_le vs b/s<=m: %d mismatches\n", f); bad += f != 0;
    int fm = 0;
    f = 0; run_eq(m_eq_lastword, &f); printf("mutant eq-lastword caught: %s (%d)\n", f ? "yes" : "NO", f); fm += f == 0;
    f = 0; run_eq(m_eq_first, &f);    printf("mutant eq-first caught: %s (%d)\n", f ? "yes" : "NO", f); fm += f == 0;
    f = run_cmp(m_lt_le, 0);  printf("mutant lt<= caught: %s (%d)\n", f ? "yes" : "NO", f); fm += f == 0;
    f = run_cmp(m_lt_32, 0);  printf("mutant lt-32bit caught: %s (%d)\n", f ? "yes" : "NO", f); fm += f == 0;
    f = run_cmp(m_le_lt, 1);  printf("mutant le-as-lt caught: %s (%d)\n", f ? "yes" : "NO", f); fm += f == 0;
    f = run_cmp(m_le_32, 1);  printf("mutant le-32bit caught: %s (%d)\n", f ? "yes" : "NO", f); fm += f == 0;
    printf("%s (real mismatches %d, uncaught mutants %d)\n", bad || fm ? "FAIL" : "PASS", bad, fm);
    return bad || fm;
}
