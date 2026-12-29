/* sa2v_neon_cmp.h: single-instruction ARM NEON float32 compares.
 * Defeats GCC 15's default -ftrapping-math silent scalarization of vcgtq_f32/vcltq_f32/vcgeq_f32/vcleq_f32
 * into 12-87 scalar vcmpe.f32 + vmrs APSR_nzcv, fpscr + vmov.32 NEON->ARM stalls! */
#ifndef SA2V_NEON_CMP_H
#define SA2V_NEON_CMP_H
#if defined(__ARM_NEON)
#include <arm_neon.h>
static inline __attribute__((always_inline)) uint32x4_t sa2v_vcgt_f32(float32x4_t a, float32x4_t b) {
    uint32x4_t r; __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(r) : "w"(a), "w"(b)); return r;
}
static inline __attribute__((always_inline)) uint32x4_t sa2v_vcge_f32(float32x4_t a, float32x4_t b) {
    uint32x4_t r; __asm__("vcge.f32 %q0, %q1, %q2" : "=w"(r) : "w"(a), "w"(b)); return r;
}
static inline __attribute__((always_inline)) uint32x4_t sa2v_vclt_f32(float32x4_t a, float32x4_t b) {
    uint32x4_t r; __asm__("vcgt.f32 %q0, %q2, %q1" : "=w"(r) : "w"(a), "w"(b)); return r;
}
static inline __attribute__((always_inline)) uint32x4_t sa2v_vcle_f32(float32x4_t a, float32x4_t b) {
    uint32x4_t r; __asm__("vcge.f32 %q0, %q2, %q1" : "=w"(r) : "w"(a), "w"(b)); return r;
}
#endif
#endif
