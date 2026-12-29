/* The Ninja sine / cosine table lookups (guest 0x42AAB0 njSin, 0x42AC30 njCos; ECX = the angle, the result pushed on
 * the x87 stack, plain `ret`) as inline functions, for natives that call them (the CALL macro of
 * sa2v_native_logic.c takes them for `call 0x42aab0` / `call 0x42ac30` without the guest call) and for sub_42aab0
 * (sa2v_native_ninja2.c). Included after the file's u8, rd32/wr32, ldf and r24_wide.
 *
 * Both: index = (angle >> 4 arithmetic) & 0FFFh, quadrant q = index & 0C00h, frac = angle & 15. a = T(index) and, when
 * frac != 0, b = T(index + 1) from the quarter-wave tables (signs and table directions per quadrant, below); the
 * result is a (frac 0) or a + (b - a) * (frac * 0.0625) with the guest's float stores (PC24: every step to 24 bits;
 * PC53: (b - a) and frac/16 stored as floats, then d * w + a in double, stored as a float). A table NaN comes back
 * quiet (FLD quiets it). Out: *eax / *ecx / *edx as the guest leaves them (ESI is restored by the guest).
 * Both write the guest's frame (E = ESP at entry, the return address slot): frac 0: [E-8] = the result;
 * else [E-0Ch] = ESI (push), [E-8] = the result, [E-4] = frac/16 as a float. */
#ifndef SA2V_NATIVE_TRIG_H
#define SA2V_NATIVE_TRIG_H
static inline uint32_t trig_bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline float trig_quiet(float f) {
    uint32_t b = trig_bits(f);
    if ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu)) b |= 0x00400000u;
    memcpy(&f, &b, 4); return f;
}
/* a + (b - a) * frac/16 as the guest rounds it (d = b - a already a float) */
static inline __attribute__((always_inline)) float trig_lerp(float a, float d, uint32_t fr, int p24) {
    const float w = (float)fr * 0.0625f;
    if (p24) {
        const double p = (double)d * w, m = p < 0 ? -p : p;   /* exact; below float's normal range: 24 bits at the wide exponent */
        const float pf = (m >= 0x1p-125 || m == 0) ? (float)p : (float)r24_wide(p);
        return pf + a;
    }
    return (float)((double)d * w + a);
}
static inline __attribute__((always_inline)) float trig_sin_i(u8 *g, uint32_t E, uint32_t esi, uint32_t ang, int p24, uint32_t *eax, uint32_t *ecx, uint32_t *edx) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    uint32_t a_ = q, c_ = idx, d_ = fr;
    float a, res;
    if (fr == 0) {
        switch (q) {
        case 0x000: a = ldf(g + 0x008ACF88u + 4 * idx); break;
        case 0x400: a_ = 4 * idx; c_ = 0x008AEF88u - a_; a = ldf(g + c_); break;
        case 0x800: a = -ldf(g + 0x008AAF88u + 4 * idx); break;
        default: d_ = 4 * idx; a_ = 0x008B0F88u - d_; a = -ldf(g + a_); break;
        }
        res = trig_quiet(a);
    } else {
        float b;
        switch (q) {
        case 0x000: a = ldf(g + 0x008ACF88u + 4 * idx); b = ldf(g + 0x008ACF8Cu + 4 * idx); break;
        case 0x400: a = ldf(g + 0x008AEF88u - 4 * idx); c_ = 4 * idx + 4; a_ = 0x008AEF88u - c_; b = ldf(g + a_); break;
        case 0x800: a = -ldf(g + 0x008AAF88u + 4 * idx); b = -ldf(g + 0x008AAF8Cu + 4 * idx); break;
        default: a = -ldf(g + 0x008B0F88u - 4 * idx); c_ = 4 * idx + 4; a_ = 0x008B0F88u - c_; b = -ldf(g + a_); break;
        }
        wr32(g + E - 0x0Cu, esi);
        wr32(g + E - 4, trig_bits((float)fr * 0.0625f));
        res = trig_quiet(trig_lerp(a, b - a, fr, p24));
    }
    wr32(g + E - 8, trig_bits(res));
    *eax = a_; *ecx = c_; *edx = d_;
    return res;
}
static inline __attribute__((always_inline)) float trig_cos_i(u8 *g, uint32_t E, uint32_t esi, uint32_t ang, int p24, uint32_t *eax, uint32_t *ecx, uint32_t *edx) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    uint32_t a_ = q, c_ = idx, d_ = fr;
    float a, res;
    if (fr == 0) {
        switch (q) {
        case 0x000: a_ = 4 * idx; c_ = 0x008ADF88u - a_; a = ldf(g + c_); break;
        case 0x400: a = -ldf(g + 0x008ABF88u + 4 * idx); break;
        case 0x800: d_ = 4 * idx; a_ = 0x008AFF88u - d_; a = -ldf(g + a_); break;
        default: a = ldf(g + 0x008A9F88u + 4 * idx); break;
        }
        res = trig_quiet(a);
    } else {
        float b;
        switch (q) {
        case 0x000: a = ldf(g + 0x008ADF88u - 4 * idx); c_ = 4 * idx + 4; a_ = 0x008ADF88u - c_; b = ldf(g + a_); break;
        case 0x400: a = -ldf(g + 0x008ABF88u + 4 * idx); b = -ldf(g + 0x008ABF8Cu + 4 * idx); break;
        case 0x800: a = -ldf(g + 0x008AFF88u - 4 * idx); c_ = 4 * idx + 4; a_ = 0x008AFF88u - c_; b = -ldf(g + a_); break;
        default: a = ldf(g + 0x008A9F88u + 4 * idx); b = ldf(g + 0x008A9F8Cu + 4 * idx); break;
        }
        wr32(g + E - 0x0Cu, esi);
        const float w = (float)fr * 0.0625f;
        wr32(g + E - 4, trig_bits(w));
        res = trig_quiet(trig_lerp(a, b - a, fr, p24));
    }
    wr32(g + E - 8, trig_bits(res));
    *eax = a_; *ecx = c_; *edx = d_;
    return res;
}
/* One out-of-line copy per translation unit (the quadrant switch inlined into every caller made the matrix / Ninja leaves
 * 2-3x larger; PC53 / PC24 is a run-time argument here). -DSA2V_TRIG_INLINE restores the always-inline expansion. */
#ifdef SA2V_TRIG_INLINE
#define TRIG_EXPORT static inline __attribute__((always_inline))
#else
#define TRIG_EXPORT static __attribute__((noinline))
#endif
TRIG_EXPORT float trig_sin(u8 *g, uint32_t E, uint32_t esi, uint32_t ang, int p24, uint32_t *eax, uint32_t *ecx, uint32_t *edx) { return trig_sin_i(g, E, esi, ang, p24, eax, ecx, edx); }
TRIG_EXPORT float trig_cos(u8 *g, uint32_t E, uint32_t esi, uint32_t ang, int p24, uint32_t *eax, uint32_t *ecx, uint32_t *edx) { return trig_cos_i(g, E, esi, ang, p24, eax, ecx, edx); }
#endif
