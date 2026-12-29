/* Host check of sa2v_f80_soft.c against this Mac's x87 (x86-64 long double = the 80-bit format):
 *   double -> 80: bit-identical to the hardware conversion;
 *   80 -> double: bit-identical to the hardware's (round to nearest-even), NaNs compared as NaN.
 * Build: clang -O1 -o build/x87sem/test_f80_soft tools/x87sem/runtime/test_f80_soft.c tools/x87sem/runtime/sa2v_f80_soft.c */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void sa2v_f80_from_double(double d, uint8_t out[10]);
double sa2v_f80_to_double(const uint8_t in[10]);

static uint64_t s = 88172645463325252ull;
static uint64_t rnd(void) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }

int main(void) {
    long bad_to = 0, bad_from = 0, n = 2000000;
    for (long i = 0; i < n; i++) {
        /* doubles: random bit patterns (all classes) */
        uint64_t b = rnd();
        if (i % 7 == 0) b &= 0x800FFFFFFFFFFFFFull;          /* subnormals */
        double d; memcpy(&d, &b, 8);
        uint8_t mine[10]; sa2v_f80_from_double(d, mine);
        long double ld = d; uint8_t hw[16] = {0}; memcpy(hw, &ld, 10);
        if (d == d && memcmp(mine, hw, 10)) { if (bad_from++ < 5) printf("from %016llx\n", (unsigned long long)b); }
        /* 80-bit values: random sign/exponent near the double range, random significand with the integer bit */
        uint8_t x[10]; uint64_t m = rnd() | (1ull << 63);
        uint16_t se = (uint16_t)(rnd() & 0x8000) | (uint16_t)(16383 - 1100 + rnd() % 2200);
        memcpy(x, &m, 8); memcpy(x + 8, &se, 2);
        long double lx = 0; memcpy(&lx, x, 10);
        double want = (double)lx, got = sa2v_f80_to_double(x);
        if (memcmp(&want, &got, 8) && !(want != want && got != got)) {
            if (bad_to++ < 5) printf("to: se %04x m %016llx want %a got %a\n", se, (unsigned long long)m, want, got);
        }
    }
    printf("%ld cases: double->80 mismatches %ld, 80->double mismatches %ld\n", n, bad_from, bad_to);
    return bad_to || bad_from;
}
