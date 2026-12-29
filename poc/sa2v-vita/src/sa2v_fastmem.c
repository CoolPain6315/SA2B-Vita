/* sa2v_fastmem.c: ARM NEON + unaligned 32-bit word memcmp override for PS Vita.
 * Newlib's Vita memcmp falls back to a byte loop on unaligned pointers and small sizes
 * (2.16% of Core 0 + 1.41% of Core 2 on City Escape; 1.37% of Core 0 on Dry Lagoon).
 * Exact ISO C memcmp semantics: unsigned byte comparison, returns <0, 0, or >0. */
#include <stddef.h>
#include <stdint.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

static inline uint32_t fm_ld32(const uint8_t *p) {
    uint32_t v;
    __builtin_memcpy(&v, p, 4);
    return v;
}

__attribute__((used, noinline, hot))
int __wrap_memcmp(const void *s1, const void *s2, size_t n) {
    const uint8_t *a = (const uint8_t *)s1;
    const uint8_t *b = (const uint8_t *)s2;
    if (a == b || n == 0) return 0;
    /* Wave 34A: fast 4-byte head reject before entering NEON (avoids 20-cycle NEON->ARM stall on early mismatch) */
    if (n >= 4u) {
        uint32_t wa = fm_ld32(a), wb = fm_ld32(b);
        if (wa != wb) {
            uint32_t diff = wa ^ wb;
            unsigned shift = (unsigned)__builtin_ctz(diff) & ~7u;
            return (int)((wa >> shift) & 0xFFu) - (int)((wb >> shift) & 0xFFu);
        }
        if (n == 4u) return 0;
    }
#if defined(__ARM_NEON)
    /* Wave 34A: 128B unrolled NEON (1 vget_lane_u32 per 128B) then 64B NEON */
    while (n >= 128u) {
        uint8x16_t e0 = vceqq_u8(vld1q_u8(a),         vld1q_u8(b));
        uint8x16_t e1 = vceqq_u8(vld1q_u8(a + 16u),   vld1q_u8(b + 16u));
        uint8x16_t e2 = vceqq_u8(vld1q_u8(a + 32u),   vld1q_u8(b + 32u));
        uint8x16_t e3 = vceqq_u8(vld1q_u8(a + 48u),   vld1q_u8(b + 48u));
        uint8x16_t e4 = vceqq_u8(vld1q_u8(a + 64u),   vld1q_u8(b + 64u));
        uint8x16_t e5 = vceqq_u8(vld1q_u8(a + 80u),   vld1q_u8(b + 80u));
        uint8x16_t e6 = vceqq_u8(vld1q_u8(a + 96u),   vld1q_u8(b + 96u));
        uint8x16_t e7 = vceqq_u8(vld1q_u8(a + 112u),  vld1q_u8(b + 112u));
        uint8x16_t eq0 = vandq_u8(vandq_u8(e0, e1), vandq_u8(e2, e3));
        uint8x16_t eq1 = vandq_u8(vandq_u8(e4, e5), vandq_u8(e6, e7));
        uint8x16_t eq  = vandq_u8(eq0, eq1);
        uint32x2_t m   = vand_u32(vreinterpret_u32_u8(vget_low_u8(eq)), vreinterpret_u32_u8(vget_high_u8(eq)));
        if ((vget_lane_u32(m, 0) & vget_lane_u32(m, 1)) != 0xFFFFFFFFu) break;
        a += 128u; b += 128u; n -= 128u;
    }
    while (n >= 64u) {
        uint8x16_t e0 = vceqq_u8(vld1q_u8(a),        vld1q_u8(b));
        uint8x16_t e1 = vceqq_u8(vld1q_u8(a + 16u),  vld1q_u8(b + 16u));
        uint8x16_t e2 = vceqq_u8(vld1q_u8(a + 32u),  vld1q_u8(b + 32u));
        uint8x16_t e3 = vceqq_u8(vld1q_u8(a + 48u),  vld1q_u8(b + 48u));
        uint8x16_t eq = vandq_u8(vandq_u8(e0, e1), vandq_u8(e2, e3));
        uint32x2_t m  = vand_u32(vreinterpret_u32_u8(vget_low_u8(eq)), vreinterpret_u32_u8(vget_high_u8(eq)));
        if ((vget_lane_u32(m, 0) & vget_lane_u32(m, 1)) != 0xFFFFFFFFu) break;
        a += 64u; b += 64u; n -= 64u;
    }
#endif
    while (n >= 16u) {
        uint32_t a0 = fm_ld32(a),      b0 = fm_ld32(b);
        uint32_t a1 = fm_ld32(a + 4u), b1 = fm_ld32(b + 4u);
        uint32_t a2 = fm_ld32(a + 8u), b2 = fm_ld32(b + 8u);
        uint32_t a3 = fm_ld32(a + 12u),b3 = fm_ld32(b + 12u);
        if (((a0 ^ b0) | (a1 ^ b1) | (a2 ^ b2) | (a3 ^ b3)) != 0u) break;
        a += 16u; b += 16u; n -= 16u;
    }
    while (n >= 4u) {
        uint32_t wa = fm_ld32(a), wb = fm_ld32(b);
        if (wa != wb) {
            uint32_t diff = wa ^ wb;
            unsigned shift = (unsigned)__builtin_ctz(diff) & ~7u;
            return (int)((wa >> shift) & 0xFFu) - (int)((wb >> shift) & 0xFFu);
        }
        a += 4u; b += 4u; n -= 4u;
    }
    while (n--) {
        if (*a != *b) return (int)*a - (int)*b;
        a++; b++;
    }
    return 0;
}

/* Wave 34A: branch-minimal overlapping NEON memcpy (<=64B first, 4 KB cutoff, overlapping 64B tail). */
int sa2v_fast_memcpy = 1;
void *__real_memcpy(void *, const void *, size_t);
__attribute__((used, noinline, hot, optimize("no-tree-loop-distribute-patterns")))
void *__wrap_memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst; const uint8_t *s = (const uint8_t *)src;
#if defined(__ARM_NEON)
    if (__builtin_expect(n <= 64u, 1)) {
        if (n >= 32u) {
            uint8x16_t q0 = vld1q_u8(s);
            uint8x16_t q1 = vld1q_u8(s + 16u);
            uint8x16_t q2 = vld1q_u8(s + n - 32u);
            uint8x16_t q3 = vld1q_u8(s + n - 16u);
            vst1q_u8(d,           q0);
            vst1q_u8(d + 16u,     q1);
            vst1q_u8(d + n - 32u, q2);
            vst1q_u8(d + n - 16u, q3);
            return dst;
        }
        if (n >= 16u) {
            uint8x16_t q0 = vld1q_u8(s);
            uint8x16_t q1 = vld1q_u8(s + n - 16u);
            vst1q_u8(d,           q0);
            vst1q_u8(d + n - 16u, q1);
            return dst;
        }
        if (n >= 8u) {
            uint8x8_t v0 = vld1_u8(s);
            uint8x8_t v1 = vld1_u8(s + n - 8u);
            vst1_u8(d,          v0);
            vst1_u8(d + n - 8u, v1);
            return dst;
        }
        if (n >= 4u) {
            uint32_t w0 = fm_ld32(s), w1 = fm_ld32(s + n - 4u);
            __builtin_memcpy(d,          &w0, 4);
            __builtin_memcpy(d + n - 4u, &w1, 4);
            return dst;
        }
        if (n > 0u) {
            uint8_t b0 = s[0], b1 = s[n >> 1], b2 = s[n - 1u];
            d[0] = b0; d[n >> 1] = b1; d[n - 1u] = b2;
        }
        return dst;
    }
    if (__builtin_expect(n > 4096u, 0)) return __real_memcpy(dst, src, n);
    if (n >= 256u) {
        while (n > 64u) {
            __builtin_prefetch(s + 128u, 0, 0);
            uint8x16_t q0 = vld1q_u8(s);
            uint8x16_t q1 = vld1q_u8(s + 16u);
            uint8x16_t q2 = vld1q_u8(s + 32u);
            uint8x16_t q3 = vld1q_u8(s + 48u);
            vst1q_u8(d,       q0);
            vst1q_u8(d + 16u, q1);
            vst1q_u8(d + 32u, q2);
            vst1q_u8(d + 48u, q3);
            d += 64u; s += 64u; n -= 64u;
        }
    } else {
        while (n > 64u) {
            uint8x16_t q0 = vld1q_u8(s);
            uint8x16_t q1 = vld1q_u8(s + 16u);
            uint8x16_t q2 = vld1q_u8(s + 32u);
            uint8x16_t q3 = vld1q_u8(s + 48u);
            vst1q_u8(d,       q0);
            vst1q_u8(d + 16u, q1);
            vst1q_u8(d + 32u, q2);
            vst1q_u8(d + 48u, q3);
            d += 64u; s += 64u; n -= 64u;
        }
    }
    {
        uint8x16_t q0 = vld1q_u8(s + n - 64u);
        uint8x16_t q1 = vld1q_u8(s + n - 48u);
        uint8x16_t q2 = vld1q_u8(s + n - 32u);
        uint8x16_t q3 = vld1q_u8(s + n - 16u);
        vst1q_u8(d + n - 64u, q0);
        vst1q_u8(d + n - 48u, q1);
        vst1q_u8(d + n - 32u, q2);
        vst1q_u8(d + n - 16u, q3);
    }
    return dst;
#else
    if (__builtin_expect(n > 4096u, 0)) return __real_memcpy(dst, src, n);
    while (n >= 4u) { uint32_t w; __builtin_memcpy(&w, s, 4); __builtin_memcpy(d, &w, 4); d += 4u; s += 4u; n -= 4u; }
    while (n) { *d++ = *s++; n--; }
    return dst;
#endif
}
