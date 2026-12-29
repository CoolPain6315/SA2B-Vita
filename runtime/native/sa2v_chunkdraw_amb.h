/* sa2v_chunkdraw_amb.h: the colour leaves of the GC draw's ambient handler (guest 0x42BA60, state 5) as pure functions
 * on guest memory, for runtime/native/sa2v_chunkdraw.c (round 9, 2026-10-27) and its difftest tools/chunkdraw/amb_diff.c.
 * Semantics = the x86c natives sub_42da00 (sa2v_native_ninja2.c), sub_42db70 / sub_41ae60 (sa2v_native_math.c) and the
 * translated code: every x87 operation is a double operation rounded to 24 bits under PC24 (r24) and a float store;
 * fild of a byte is exact; fistp with RC forced to truncate gives the integer or 80000000h. No registers, no x87 state:
 * the caller supplies the operands the guest's registers held and takes the results the guest's registers carry.
 * Inputs here are bounded (clamped [0,1] x 255, byte / 255), so the only values r24's slow path would see are zeros,
 * NaNs and infinities, which it returns unchanged: cdwa_r24 does the same without it. */
#ifndef SA2V_CHUNKDRAW_AMB_H
#define SA2V_CHUNKDRAW_AMB_H
#include <stdint.h>
#include <string.h>

/* guest memory only through these (the Phase 2 packet build defines its own recording versions first: CDWA_ACCESSORS) */
#if !defined(CDWA_ACCESSORS)
static inline uint32_t cdwa_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline void cdwa_wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static inline double cdwa_ldd(const uint8_t *p) { double v; memcpy(&v, p, 8); return v; }
static inline float cdwa_ldf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
static inline void cdwa_stf(uint8_t *p, float v) { memcpy(p, &v, 4); }
static inline uint8_t cdwa_rd8(const uint8_t *p) { return *p; }
static inline void cdwa_wr8(uint8_t *p, uint8_t v) { *p = v; }
#endif
static inline uint32_t cdwa_fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
/* fld/fst of a float: a signalling NaN comes out quiet */
static inline uint32_t cdwa_quiet(uint32_t b) {
    return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b;
}
/* PC24: a double result rounded to 24 bits (float's normal range: a float conversion; zero / NaN / Inf unchanged) */
static inline double cdwa_r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    return v;
}
#define CDWA_R(x) (p24 ? cdwa_r24(x) : (x))
/* fistp m32 with RC = truncate */
static inline uint32_t cdwa_fist_trunc(double v) {
    return (v > -2147483649.0 && v < 2147483648.0) ? (uint32_t)(int32_t)v : 0x80000000u;
}

/* guest 0x0042DA00 (ecx = C -> 4 floats, edx = D -> 4 bytes; plain ret): each float c becomes 1.0 if 1 < c, the float
 * at 0x8AF004 (0.0) if c < 0, else itself (quieted), written back in place; then bytes D[3], D[0], D[1], D[2] = the low
 * byte of trunc(c0, c1, c2, c3 * the double at 0x905028 (255.0)), the product rounded to 24 bits first under PC24.
 * Returns the last byte (the guest's ECX); the guest's EAX = its control word | 0C00h, EDX unchanged. */
static inline uint32_t cdwa_pack(uint8_t *g, uint32_t C, uint32_t D, int p24) {
    const float zero = cdwa_ldf(g + 0x008AF004u);
    const double k = cdwa_ldd(g + 0x00905028u);
    static const uint32_t pos[4] = {3, 0, 1, 2};
    uint32_t last = 0;
    float v[4];
    for (int i = 0; i < 4; i++) {
        const float c = cdwa_ldf(g + C + 4u * i);
        uint32_t b;
        if (1.0f < c) b = 0x3F800000u;
        else if (0.0f > c) b = cdwa_quiet(cdwa_fbits(zero));
        else b = cdwa_quiet(cdwa_fbits(c));
        cdwa_wr32(g + C + 4u * i, b);
        memcpy(&v[i], &b, 4);
    }
    for (int i = 0; i < 4; i++) {
        const double x = CDWA_R((double)v[i] * k);
        last = cdwa_fist_trunc(x) & 0xFFu;
        cdwa_wr8(g + D + pos[i], (uint8_t)last);
    }
    return last;
}
/* guest 0x0042DB70 (ecx = S -> 4 bytes, eax = F -> 4 floats, E = the entry ESP; plain ret): F[0..3] = S[3], S[0], S[1],
 * S[2] / 255.0 (the double at 0x905028), each quotient rounded to 24 bits under PC24 then stored as a float. The guest
 * pushes ECX and reuses that slot [E-4] as the fild scratch, so the loads and stores are done in its order (exact even
 * when S or F alias the slot, as the difftest's random pointers do). Returns the guest's ECX (its `pop ecx` re-reads
 * the slot: S[2] unless aliased); its EDX = S[1] (via *edx), EAX unchanged. */
static inline uint32_t cdwa_unpack_bytes(uint8_t *g, uint32_t S, uint32_t F, uint32_t E, int p24, uint32_t *edx) {
    const uint32_t sl = E - 4u;
    cdwa_wr32(g + sl, S);                                          /* push ecx */
    uint32_t d = cdwa_rd8(g + S + 3u); cdwa_wr32(g + sl, d);                  /* [sl] = S[3] */
    d = cdwa_rd8(g + S);                                                      /* edx = S[0] */
    double t = (double)(int32_t)cdwa_rd32(g + sl);                 /* fild [sl] */
    const double k = cdwa_ldd(g + 0x00905028u);
    cdwa_wr32(g + sl, d); d = cdwa_rd8(g + S + 1u);                           /* [sl] = S[0]; edx = S[1] */
    double q = CDWA_R(t / k);
    const uint32_t c = cdwa_rd8(g + S + 2u);                                  /* ecx = S[2] */
    cdwa_stf(g + F, (float)q);
    t = (double)(int32_t)cdwa_rd32(g + sl); cdwa_wr32(g + sl, d); q = CDWA_R(t / k); cdwa_stf(g + F + 4u, (float)q);
    t = (double)(int32_t)cdwa_rd32(g + sl); cdwa_wr32(g + sl, c); q = CDWA_R(t / k); cdwa_stf(g + F + 8u, (float)q);
    t = (double)(int32_t)cdwa_rd32(g + sl); q = CDWA_R(t / k); cdwa_stf(g + F + 12u, (float)q);
    *edx = d;
    return cdwa_rd32(g + sl);                                      /* pop ecx */
}
/* guest 0x0041AE60 (eax = F -> 4 floats, [esp+4] = the colour dword c; plain ret): F[i] = byte i of c / 255.0 (the
 * double at 0x905028), rounded as above; the argument slot ends holding c >> 24. Returns c >> 24 (the guest's ECX);
 * its EDX = (c >> 16) & 0xFF, EAX unchanged. */
static inline uint32_t cdwa_unpack_dword(uint8_t *g, uint32_t F, uint32_t c, int p24) {
    const double k = cdwa_ldd(g + 0x00905028u);
    for (int i = 0; i < 4; i++) cdwa_stf(g + F + 4u * i, (float)CDWA_R((double)((c >> (8 * i)) & 0xFFu) / k));
    return c >> 24;
}
#endif
