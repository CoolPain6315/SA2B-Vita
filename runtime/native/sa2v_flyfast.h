/* sa2v_flyfast.h: exact single-precision kernel for the point loops of the particle-cloud updates 0x630550 (White Jungle,
 * sa2v_wjfly.c) and 0x5EE270 (Green Forest, sa2v_gffly.c). Branch ce60-objwj (2026-12-05), run.cfg fly_fast= (default 0).
 *
 * Both loops do, per 12-byte point p of a layer with the layer offset o = (ox, oy, oz) and the limit r2 (x87, PC24 on the game thread):
 *     q = o + p (three FADDs, each stored as a float);  s = (qy*qy + qx*qx) + qz*qz (stored as a float);
 *     s > r2 (FCOM; "C0 or C3" = less, equal or unordered keeps q)  ?  p = o - p  :  p = q          (all stores float)
 * The x86c natives (tools/wjfly/gen.sh, tools/gffly/gen.sh) run every operation in double + the PC24 rounding R() and also keep the
 * x87 register slots, the stack temporaries and the status word image per point: ~200 cycles a point on the Vita. This kernel
 * computes the same values in IEEE single precision:
 *   - PC24 rounds every x87 result to a 24-bit significand with the x87's wide exponent. Inside float's normal range that is IEEE
 *     single rounding (R() itself is (double)(float)v there). Adds / subtracts of two floats: correctly rounded in both (the
 *     double sum + R() is a double rounding with p' = 53 >= 2p + 2 = 50: innocuous, Figueroa 1995); a tiny result of a float add is
 *     exact in both. Products of floats: exact in double, one rounding in both.
 *   - The guard keeps every value of the fast path inside float's normal range: each q component (and each offset) is 0 or has
 *     |v| in [2^-60, 2^61) (biased exponent 67..187), so q*q is 0 or in [2^-120, 2^122), the sums < 2^124: no overflow, no
 *     subnormal, no flush-to-zero difference (the Vita's VFP / RunFast modes agree with x87 PC24 on normal values).
 *     o - p with o in the guarded range and p finite is never subnormal (Sterbenz) and never overflows past what R() + the
 *     float store give (the same correctly rounded float).
 *   - A point that fails the guard runs the exact double + R() sequence of the generated code (ff_slow, same operation order).
 *   - The callers enter the kernel only at PC24 (p24), with finite inputs (the natives' NaN gate sends any non-finite input to the
 *     translated function before the body runs), and only for the groups of 4 points BEFORE the last group of the layer's
 *     unrolled loop: the generated code still runs the last group and the remainder loop, so the x87 slots, the stack
 *     temporaries, EAX's FNSTSW image and the flags are left by the same last point as in the original (nothing the skipped
 *     points write survives them: every point writes the same slots / temporaries).
 * Proof: the natives' verify modes (wj_fly=2 / gf_fly=2 with fly_fast on) compare the whole state block, the stack window, data1
 * and every point against the translated function after each call; tools/objwj/ff_test.c compares the kernel with the double + R()
 * reference on random and edge inputs. */
#ifndef SA2V_FLYFAST_H
#define SA2V_FLYFAST_H
#include <stdint.h>
#include <string.h>

/* 0, or |v| in [2^-60, 2^61): biased exponent 67..187 */
static inline __attribute__((always_inline)) uint32_t ff_bad(float v) {
    uint32_t u; memcpy(&u, &v, 4);
    return (((u >> 23) & 0xFFu) - 67u > 120u) & ((u << 1) != 0);
}
/* the largest float <= r2 (r2 a double or a float as double): for a float s, s > r2 <=> s > ff_thr(r2); NaN stays NaN (never >) */
static inline float ff_thr(double r2) {
    float t = (float)r2;
    if ((double)t > r2) { uint32_t u; memcpy(&u, &t, 4); u = (t > 0) ? u - 1u : (t == 0 ? 0x80000001u : u + 1u); memcpy(&t, &u, 4); }
    return t;
}

/* the exact reference for one point (the generated code's operations in double with PC24 R(); the caller guarantees p24) */
static __attribute__((noinline)) void ff_slow(uint8_t *pt, double ox, double oy, double oz, double r2) {
    float px, py, pz; memcpy(&px, pt, 4); memcpy(&py, pt + 4, 4); memcpy(&pz, pt + 8, 4);
    const float qx = (float)r24(ox + (double)px), qy = (float)r24((double)py + oy), qz = (float)r24((double)pz + oz);
    const double a = r24((double)qx * (double)qx), b = r24((double)qy * (double)qy);
    const double s = r24(b + a), c = r24((double)qz * (double)qz);
    const float s2 = (float)r24(s + c);
    float o[3];
    if (!((double)s2 > r2)) { o[0] = qx; o[1] = qy; o[2] = qz; }
    else { o[0] = (float)r24(ox - (double)px); o[1] = (float)r24(oy - (double)py); o[2] = (float)r24(oz - (double)pz); }
    for (int i = 0; i < 3; i++) { uint32_t u; memcpy(&u, &o[i], 4); if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u; memcpy(pt + 4 * i, &u, 4); }
}

/* n points from pt (12 bytes each). Returns the number of points that took ff_slow. */
#if defined(__arm__) && (defined(__ARM_NEON) || defined(__ARM_NEON__))
#include <arm_neon.h>
static __attribute__((noinline)) uint32_t ff_points_neon_arm(uint8_t **pt_io, uint32_t n4, float ox, float oy, float oz, float t) {
    uint8_t *pt = *pt_io;
    const float k[4] = { ox, oy, oz, t };
    const uint32_t c[2] = { 0x43000000u, 0x79000000u };
    const float *kp = k;
    const uint32_t *cp = c;
    uint32_t badbuf[2] __attribute__((aligned(8)));
    uint32_t rtmp, rlo, rhi;
    __asm__ volatile(
        "vld1.32 {d12[]}, [%[kp]]!\n\t"
        "vmov d13, d12\n\t"                      /* q6 = vox */
        "vld1.32 {d14[]}, [%[kp]]!\n\t"
        "vmov d15, d14\n\t"                      /* q7 = voy */
        "vld1.32 {d16[]}, [%[kp]]!\n\t"
        "vmov d17, d16\n\t"                      /* q8 = voz */
        "vld1.32 {d18[]}, [%[kp]]\n\t"
        "vmov d19, d18\n\t"                      /* q9 = vt */
        "vld1.32 {d20[]}, [%[cp]]!\n\t"
        "vmov d21, d20\n\t"                      /* q10 = c_lo (67<<24) */
        "vld1.32 {d22[]}, [%[cp]]\n\t"
        "vmov d23, d22\n\t"                      /* q11 = c_span (121<<24) */
        "1:\n\t"
        "pld [%[pt], #144]\n\t"
        "mov %[rtmp], %[pt]\n\t"
        "vld3.32 {d0, d2, d4}, [%[rtmp]]!\n\t"
        "vld3.32 {d1, d3, d5}, [%[rtmp]]\n\t"
        "vadd.f32 q3, q6, q0\n\t"                /* qx = ox + px */
        "vadd.f32 q4, q1, q7\n\t"                /* qy = py + oy */
        "vadd.f32 q5, q2, q8\n\t"                /* qz = pz + oz */
        /* Exact 2-const integer ff_bad4(qx) | ff_bad4(qy) | ff_bad4(qz) */
        "vshl.i32 q13, q3, #1\n\t"
        "vsub.i32 q14, q13, q10\n\t"
        "vcge.u32 q12, q14, q11\n\t"
        "vceq.i32 q15, q13, #0\n\t"
        "vbic q12, q12, q15\n\t"
        "vshl.i32 q13, q4, #1\n\t"
        "vsub.i32 q14, q13, q10\n\t"
        "vcge.u32 q14, q14, q11\n\t"
        "vceq.i32 q15, q13, #0\n\t"
        "vbic q14, q14, q15\n\t"
        "vorr q12, q12, q14\n\t"
        "vshl.i32 q13, q5, #1\n\t"
        "vsub.i32 q14, q13, q10\n\t"
        "vcge.u32 q14, q14, q11\n\t"
        "vceq.i32 q15, q13, #0\n\t"
        "vbic q14, q14, q15\n\t"
        "vorr q12, q12, q14\n\t"
        /* Spill narrowed bad mask NOW, ~20 cycles before ARM reads it (zero NEON->ARM stall) */
        "vmovn.i32 d24, q12\n\t"
        "vstr d24, [%[badp]]\n\t"
        /* s2 = (qy*qy + qx*qx) + qz*qz; wr = (s2 > vt); q = wr ? (o - p) : q */
        "vmul.f32 q13, q4, q4\n\t"
        "vmul.f32 q14, q3, q3\n\t"
        "vadd.f32 q13, q13, q14\n\t"
        "vmul.f32 q14, q5, q5\n\t"
        "vadd.f32 q13, q13, q14\n\t"
        "vcgt.f32 q12, q13, q9\n\t"
        "vsub.f32 q13, q6, q0\n\t"
        "vsub.f32 q14, q7, q1\n\t"
        "vsub.f32 q15, q8, q2\n\t"
        "vbit q3, q13, q12\n\t"
        "vbit q4, q14, q12\n\t"
        "vbit q5, q15, q12\n\t"
        /* Now read bad mask from L1 (drained) */
        "ldr %[rlo], [%[badp]]\n\t"
        "ldr %[rhi], [%[badp], #4]\n\t"
        "orrs %[rlo], %[rlo], %[rhi]\n\t"
        "bne 2f\n\t"
        /* Zero-spill direct vst3.32 from consecutive q3..q5 (d6..d11) */
        "vst3.32 {d6, d8, d10}, [%[pt]]!\n\t"
        "vst3.32 {d7, d9, d11}, [%[pt]]!\n\t"
        "subs %[n4], %[n4], #1\n\t"
        "bne 1b\n\t"
        "2:\n\t"
        : [pt] "+r"(pt), [n4] "+r"(n4), [kp] "+r"(kp), [cp] "+r"(cp), [rtmp] "=&r"(rtmp), [rlo] "=&r"(rlo), [rhi] "=&r"(rhi)
        : [badp] "r"(badbuf)
        : "cc", "memory",
          "q0", "q1", "q2", "q3", "q4", "q5", "q6", "q7",
          "q8", "q9", "q10", "q11", "q12", "q13", "q14", "q15"
    );
    *pt_io = pt;
    return n4;
}
#endif
static inline uint32_t ff_points(uint8_t *pt, uint32_t n, float ox, float oy, float oz, double r2) {
    const float t = ff_thr(r2);
    uint32_t slow = 0, i = 0;
#if defined(__arm__) && (defined(__ARM_NEON) || defined(__ARM_NEON__))
    /* Wave 68D: zero-spill inline ARMv7 NEON 4-pt loop (exact 2-const ff_bad4 + latency-hidden check + direct q3..q5 vst3) */
    uint32_t rem4 = n >> 2;
    while (rem4 > 0u) {
        rem4 = ff_points_neon_arm(&pt, rem4, ox, oy, oz, t);
        if (__builtin_expect(rem4 > 0u, 0)) {
            for (uint32_t k = 0; k < 4u; k++, pt += 12) {
                float px, py, pz; memcpy(&px, pt, 4); memcpy(&py, pt + 4, 4); memcpy(&pz, pt + 8, 4);
                const float qxk = ox + px, qyk = py + oy, qzk = pz + oz;
                if (ff_bad(qxk) | ff_bad(qyk) | ff_bad(qzk)) { ff_slow(pt, ox, oy, oz, r2); slow++; continue; }
                const float s2 = (qyk * qyk + qxk * qxk) + qzk * qzk;
                float rx, ry, rz;
                if (s2 > t) { rx = ox - px; ry = oy - py; rz = oz - pz; } else { rx = qxk; ry = qyk; rz = qzk; }
                memcpy(pt, &rx, 4); memcpy(pt + 4, &ry, 4); memcpy(pt + 8, &rz, 4);
            }
            rem4--;
        }
    }
    i = n & ~3u;
#endif
    for (; i < n; i++, pt += 12) {
        float px, py, pz; memcpy(&px, pt, 4); memcpy(&py, pt + 4, 4); memcpy(&pz, pt + 8, 4);
        const float qx = ox + px, qy = py + oy, qz = pz + oz;
        if (__builtin_expect(ff_bad(qx) | ff_bad(qy) | ff_bad(qz), 0)) { ff_slow(pt, ox, oy, oz, r2); slow++; continue; }
        const float s = qy * qy + qx * qx;
        const float s2 = s + qz * qz;
        float rx, ry, rz;
        if (s2 > t) { rx = ox - px; ry = oy - py; rz = oz - pz; } else { rx = qx; ry = qy; rz = qz; }
        memcpy(pt, &rx, 4); memcpy(pt + 4, &ry, 4); memcpy(pt + 8, &rz, 4);
    }
    return slow;
}
#endif
