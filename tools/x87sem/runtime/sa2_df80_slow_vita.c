/* Vita build of OpenSA2's sa2_df80_pc_round_slow (research/OpenSA2/tools/s8/f80_shims_double.c, GPL-3.0-only),
 * copied without the __int128 code its source file pulls in, for the stock-Remill comparison build only. */
#include <math.h>
#include <stdint.h>
#include <string.h>
#define SA2_F80_API
static int d_round_up(unsigned rc, unsigned sign, uint64_t low, uint64_t half, uint64_t lsb) {
    switch (rc) {
    case 0: return low > half || (low == half && lsb);   /* nearest, ties to even */
    case 1: return sign && low != 0;                     /* toward -inf */
    case 2: return !sign && low != 0;                    /* toward +inf */
    default: return 0;                                   /* toward zero */
    }
}

SA2_F80_API double sa2_df80_pc_round_slow(double v, uint16_t cw) {
    const unsigned pc = (cw >> 8) & 3u, rc = (cw >> 10) & 3u;
    if (pc != 0) return v;              /* 53 or 64 bits (01 reserved): a double holds no more */
    uint64_t b;
    memcpy(&b, &v, 8);
    const unsigned sign = (unsigned)(b >> 63);
    int e = (int)((b >> 52) & 0x7FFu);
    uint64_t m = b & ((1ull << 52) - 1);
    if (e == 0x7FF) return v;           /* inf, nan */
    if (e == 0) {
        if (!m) return v;               /* +-0 */
        const int sh = __builtin_clzll(m) - 11;     /* a denormal double, normalised */
        m <<= sh;
        e = 1 - sh;
    } else {
        m |= 1ull << 52;
    }
    /* value = m * 2^(e - 1075), m with 53 significant bits; keep 24, drop 29 */
    const uint64_t mask = (1ull << 29) - 1, low = m & mask;
    uint64_t kept = m & ~mask;
    if (low && d_round_up(rc, sign, low, 1ull << 28, (kept >> 29) & 1u)) {
        kept += 1ull << 29;
        if (kept >> 53) {
            kept >>= 1;
            e += 1;
        }
    }
    const double r = ldexp((double)kept, e - 1075);
    return sign ? -r : r;
}
void __aeabi_unwind_cpp_pr0(void) {}
void __aeabi_unwind_cpp_pr1(void) {}
