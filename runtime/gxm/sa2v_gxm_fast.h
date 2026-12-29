/* Exact, library-call-free replacements for small hot-path operations of the GXM worker (core 2, Cortex-A9: no hardware divide,
 * newlib memcmp is a call per use). Header-only and host-testable (tests/test_gxm_fast.c compares each with the original
 * expression, with mutation checks). 2026-11-04, branch gxm-worker. */
#ifndef SA2V_GXM_FAST_H
#define SA2V_GXM_FAST_H
#include <stdint.h>
#include <string.h>

/* memcmp(a, b, 4 * nwords) == 0, for word-multiple blocks (alignment-safe loads: the compiler emits plain ldr). */
static inline int sa2v_w32_eq(const void *a, const void *b, unsigned nwords) {
    const uint8_t *pa = (const uint8_t *)a, *pb = (const uint8_t *)b;
    uint32_t diff = 0;
    for (unsigned i = 0; i < nwords; i++) {
        uint32_t x, y;
        memcpy(&x, pa + 4u * i, 4); memcpy(&y, pb + 4u * i, 4);
        diff |= x ^ y;
    }
    return diff == 0;
}
/* floor(bytes / stride) < n  (stride > 0), without the divide: bytes < n * stride in 64 bits. */
static inline int sa2v_udiv_lt(uint32_t bytes, uint32_t stride, uint32_t n) {
    return (uint64_t)bytes < (uint64_t)n * stride;
}
/* floor(bytes / stride) <= m  (stride > 0): bytes < (m + 1) * stride in 64 bits. */
static inline int sa2v_udiv_le(uint32_t bytes, uint32_t stride, uint32_t m) {
    return (uint64_t)bytes < ((uint64_t)m + 1u) * stride;
}
#endif
