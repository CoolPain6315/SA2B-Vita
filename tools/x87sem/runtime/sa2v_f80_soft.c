/* 80-bit x87 memory images <-> double, in plain integer C (the Vita has no 80-bit type).
 * Used by __remill_read/write_memory_f80_dbl in the double-mode model (FLD/FSTP m80: the game's tbyte loads
 * and stores). double -> 80 is exact; 80 -> double rounds to nearest-even, keeping signed zeros, infinities
 * and NaNs (quiet bit and the top 51 payload bits kept, as OpenSA2's runtime does).
 * Checked on the host against the x87 itself by tools/x87sem/runtime/test_f80_soft.c. */
#include <stdint.h>
#include <string.h>
#ifdef SA2V_PC24_COUNT   /* host census builds (tools/x87sem/runtime/sa2v_pc24_count.c) */
extern uint64_t sa2v_cnt_f80_rd, sa2v_cnt_f80_wr;
#define F80_COUNT(c) ((c)++)
#else
#define F80_COUNT(c) ((void)0)
#endif

void sa2v_f80_from_double(double d, uint8_t out[10]) {
    uint64_t b;
    F80_COUNT(sa2v_cnt_f80_wr);
    memcpy(&b, &d, 8);
    uint16_t sign = (uint16_t)((b >> 63) << 15);
    int e = (int)((b >> 52) & 0x7FF);
    uint64_t f = b & ((1ull << 52) - 1), m;
    uint16_t se;
    if (e == 0x7FF) {                       /* inf / NaN */
        se = sign | 0x7FFF;
        m = (1ull << 63) | (f << 11);
    } else if (e == 0) {
        if (!f) { se = sign; m = 0; }       /* signed zero */
        else {                              /* double subnormal: normalise (exact in 80-bit) */
            int sh = __builtin_clzll(f) - 11;   /* bring the top set bit to bit 52 */
            f <<= sh;
            e = 1 - sh;
            se = sign | (uint16_t)(e - 1023 + 16383);
            m = f << 11;
        }
    } else {
        se = sign | (uint16_t)(e - 1023 + 16383);
        m = (1ull << 63) | (f << 11);
    }
    memcpy(out, &m, 8);
    memcpy(out + 8, &se, 2);
}

double sa2v_f80_to_double(const uint8_t in[10]) {
    uint64_t m;
    F80_COUNT(sa2v_cnt_f80_rd);
    uint16_t se;
    memcpy(&m, in, 8);
    memcpy(&se, in + 8, 2);
    uint64_t sign = (uint64_t)(se >> 15) << 63;
    int e = se & 0x7FFF;
    uint64_t r;
    if (e == 0x7FFF) {
        if ((m << 1) == 0) r = sign | 0x7FF0000000000000ull;                      /* infinity */
        else {
            r = sign | 0x7FF0000000000000ull | ((m >> 11) & ((1ull << 52) - 1));
            if (!(r & ((1ull << 52) - 1))) r |= 1;                                 /* keep it a NaN */
        }
    } else if (m == 0) {
        r = sign;                                                                  /* zero */
    } else {
        /* normalise (unnormals / pseudo-denormals included) */
        int sh = __builtin_clzll(m);
        m <<= sh;
        e -= sh;
        int de = e - 16383 + 1023;                       /* biased double exponent for 1.xxx */
        if (de >= 0x7FF) { r = sign | 0x7FF0000000000000ull; goto done; }
        int shift = 11;                                  /* bits dropped for a normal double */
        if (de <= 0) { shift += 1 - de; de = 0; }        /* subnormal result */
        if (shift > 64) { r = sign; goto done; }         /* below half the least subnormal: rounds to zero */
        if (shift == 64) { r = sign | (m > (1ull << 63) ? 1u : 0u); goto done; }   /* around half the least one */
        uint64_t kept = m >> shift, rem = m & ((1ull << shift) - 1), half = 1ull << (shift - 1);
        if (rem > half || (rem == half && (kept & 1))) kept++;
        if (de == 0) {                                   /* subnormal (kept may have carried into normal) */
            r = sign | kept;
        } else {
            if (kept >> 53) { kept >>= 1; de++; }
            if (de >= 0x7FF) r = sign | 0x7FF0000000000000ull;
            else r = sign | ((uint64_t)de << 52) | (kept & ((1ull << 52) - 1));
        }
    }
done:;
    double d;
    memcpy(&d, &r, 8);
    return d;
}
