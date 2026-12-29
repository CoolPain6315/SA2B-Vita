/* sa2v_nskin.c: ne_skin, NEON weighted-vertex kernels for 0x42ED60 / 0x42EF90 (design, exactness rules E1-E5: sa2v_nskin.h;
 * docs/NATIVE_CHAR.md section 5). Branch native-char2, 2026-11-23. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_nskin.h"

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

#if defined(__arm__)
#  include <arm_neon.h>
#endif

extern int sa2v_r24x __attribute__((weak));

typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) { *(f32a *)p = v; }

int sa2v_nskin;
int sa2v_nskin_prof;
volatile int sa2v_nskin_any;
static int ns_census;          /* host env SA2V_NSKIN_STAT=1: count ops / entries also with ne_skin=0 (the file's scalar copy runs) */
static int ns_mut;             /* host env SA2V_NSKIN_MUT=N: self-check mutants (verify must see 1, 2, 3, 5; 4 = forced scalar groups must stay exact) */
static int ns_st_fail;          /* the boot self-test failed: ne_skin stays 0 */
static void ns_any(void) { sa2v_nskin_any = sa2v_nskin || sa2v_nskin_prof || ns_census; }
void sa2v_nskin_set(int v) { sa2v_nskin = ns_st_fail ? 0 : v; ns_any(); }
void sa2v_nskin_set_prof(int v) { sa2v_nskin_prof = v; ns_any(); }
#if !defined(__arm__)
static void ns_host_exit(void);
static void ns_host_line(const char *l);
#endif
__attribute__((constructor)) static void ns_env(void) {
    const char *e;
    if ((e = getenv("SA2V_NE_SKIN"))) sa2v_nskin = atoi(e);
    if ((e = getenv("SA2V_NSKIN_PROF"))) sa2v_nskin_prof = atoi(e);
    if ((e = getenv("SA2V_NSKIN_STAT"))) ns_census = atoi(e);
#if !defined(__arm__)
    if ((e = getenv("SA2V_NSKIN_MUT"))) ns_mut = atoi(e);
#endif
    ns_any();
#if !defined(__arm__)
    if (sa2v_nskin_any) {   /* host harness: the self-test at start, the NSKIN lines at exit (the Vita does both from main.c) */
        char b[256]; sa2v_nskin_selftest(b, sizeof b); fprintf(stderr, "%s\n", b);
        atexit(ns_host_exit);
    }
#endif
}

/* ---------------------------------------------------------------- floating-point status (FPSCR on the Vita, MXCSR on the host) */
#if defined(__arm__)
#  define FL_ALL 0x9Fu          /* IOC DZC OFC UFC IXC IDC */
#  define FL_BAD 0x8Du          /* IOC OFC UFC IDC */
static inline uint32_t fp_get(void) { uint32_t v; __asm__ volatile("vmrs %0, fpscr" : "=r"(v) : : "memory"); return v; }
static inline void fp_set(uint32_t v) { __asm__ volatile("vmsr fpscr, %0" : : "r"(v) : "memory"); }
static inline int fp_rn(uint32_t v) { return ((v >> 22) & 3u) == 0; }
#else
#  define FL_ALL 0x3Fu          /* IE DE ZE OE UE PE */
#  define FL_BAD 0x1Bu          /* IE DE OE UE */
static inline uint32_t fp_get(void) { uint32_t v; __asm__ volatile("stmxcsr %0" : "=m"(v) : : "memory"); return v; }
static inline void fp_set(uint32_t v) { __asm__ volatile("ldmxcsr %0" : : "m"(v) : "memory"); }
static inline int fp_rn(uint32_t v) { return ((v >> 13) & 3u) == 0 && !(v & 0x8040u); }   /* round-to-nearest, no FTZ / DAZ */
#endif

/* ---------------------------------------------------------------- the natives' scalar arithmetic (verbatim: sa2v_native_ninja2.c) */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static inline float mul24(float a, float b) {
    const double p = (double)a * b;
    const double m = p < 0 ? -p : p;
    return (m >= 0x1p-125 || m == 0) ? (float)p : (float)r24_wide(p);
}
static inline void calc_f(const u8 *m, const u8 *v, float out[3]) {
    float x = ldf(m + 0x04) * ldf(v + 4) + ldf(m + 0x00) * ldf(v + 0); x = x + ldf(m + 0x08) * ldf(v + 8);
    float y = ldf(m + 0x10) * ldf(v + 0) + ldf(m + 0x14) * ldf(v + 4); y = y + ldf(m + 0x18) * ldf(v + 8);
    float z = ldf(m + 0x20) * ldf(v + 0) + ldf(m + 0x24) * ldf(v + 4); z = z + ldf(m + 0x28) * ldf(v + 8);
    out[0] = ldf(m + 0x0C) + x; out[1] = ldf(m + 0x1C) + y; out[2] = ldf(m + 0x2C) + z;
}
static inline void norm_f(const u8 *m, const u8 *v, float out[3]) {
    const float n0 = ldf(v), n1 = ldf(v + 4), n2 = ldf(v + 8);
    float nx = ldf(m + 0x04) * n1 + ldf(m + 0x00) * n0; nx = nx + ldf(m + 0x08) * n2;
    float ny = ldf(m + 0x10) * n0 + ldf(m + 0x14) * n1; ny = ny + ldf(m + 0x18) * n2;
    float nz = ldf(m + 0x20) * n0 + ldf(m + 0x24) * n1; nz = nz + ldf(m + 0x28) * n2;
    out[0] = nx; out[1] = ny; out[2] = nz;
}
/* one entry's scaled temporaries (kind 0: t[0..2] normal, t[3..5] position; kind 1: t[0..2] position), the weight, the word */
static inline uint32_t ref_temps(int kind, const u8 *v, const u8 *m, float t[6], float *w) {
    if (kind == 0) { calc_f(m, v, t + 3); norm_f(m, v + 0x0C, t); } else calc_f(m, v, t);
    const uint32_t word = rd32(v + 0x18);
    const float ww = (float)(word >> 16) * (1.0f / 255.0f);
    const int k6 = kind == 0 ? 6 : 3;
    for (int k = 0; k < k6; k++) t[k] = mul24(t[k], ww);
    *w = ww;
    return word;
}
/* the natives' write of one entry */
static inline void ref_write(int kind, u8 *o, uint32_t mode, const float t[6]) {
    if (kind == 0) {
        if (mode == 0) {
            stf(o, t[3]); stf(o + 4, t[4]); stf(o + 8, t[5]);
            stf(o + 0x0C, t[0]); stf(o + 0x10, t[1]); stf(o + 0x14, t[2]);
        } else if (mode == 1 || mode == 2) {
            stf(o, ldf(o) + t[3]); stf(o + 4, t[4] + ldf(o + 4)); stf(o + 8, ldf(o + 8) + t[5]);
            stf(o + 0x0C, t[0] + ldf(o + 0x0C)); stf(o + 0x10, ldf(o + 0x10) + t[1]);
            stf(o + 0x14, ldf(o + 0x14) + t[2]);
            if (mode == 2) wr32(o + 0x18, 0xFFFFFFFFu);
        }
    } else {
        if (mode == 0) { stf(o, t[0]); stf(o + 4, t[1]); stf(o + 8, t[2]); }
        else if (mode == 1 || mode == 2) { stf(o, ldf(o) + t[0]); stf(o + 4, ldf(o + 4) + t[1]); stf(o + 8, ldf(o + 8) + t[2]); }
    }
}
static inline void ref_entry(int kind, const u8 *v, u8 *ob, uint32_t mode, const u8 *m) {
    float t[6], w;
    const uint32_t word = ref_temps(kind, v, m, t, &w);
    ref_write(kind, ob + ((word & 0xFFFFu) << 5), mode, t);
}

/* ---------------------------------------------------------------- counters */
static struct {
    uint64_t ops[3], ent[3], fast_grp[3], sc_grp[3], sc_tail[3];
    uint64_t why_flag, why_nan, why_order, ref_overlap, ref_rmode, ref_copy[3], ref_p53[3], ref_small[3];
    uint64_t v_ok, v_bad, v_out_bad, v_poison;
    uint64_t prof_ns[2][3], prof_ops[2][3], prof_ent[2][3], frames[2];
    unsigned last_frame;
} S;
extern unsigned g_frames_presented(void) __attribute__((weak));
#if defined(__arm__)
uint64_t sa2v_plat_mono_us(void);
static inline uint64_t now_ns(void) { return sa2v_plat_mono_us() * 1000u; }
#else
#  include <time.h>
static inline uint64_t now_ns(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec; }
#endif

/* ---------------------------------------------------------------- one group of four entries (NEON on the Vita, lanes in C on the host).
 * e = the first entry (stride 1Ch); s[k] = the four slot addresses (strictly increasing). Returns 1 = written (clean), 0 = nothing
 * written (a flag or a NaN: the caller runs the scalar code for the four). M = the matrix (12 floats). */
#if defined(__arm__)
static inline void tr4(float32x4_t r0, float32x4_t r1, float32x4_t r2, float32x4_t r3,
                       float32x4_t *c0, float32x4_t *c1, float32x4_t *c2, float32x4_t *c3) {
    const float32x4x2_t a = vtrnq_f32(r0, r1), b = vtrnq_f32(r2, r3);
    *c0 = vcombine_f32(vget_low_f32(a.val[0]), vget_low_f32(b.val[0]));
    *c1 = vcombine_f32(vget_low_f32(a.val[1]), vget_low_f32(b.val[1]));
    *c2 = vcombine_f32(vget_high_f32(a.val[0]), vget_high_f32(b.val[0]));
    *c3 = vcombine_f32(vget_high_f32(a.val[1]), vget_high_f32(b.val[1]));
}
static inline uint32x4_t nanok(float32x4_t a) { uint32x4_t r; __asm__("vceq.f32 %q0, %q1, %q1" : "=w"(r) : "w"(a)); return r; }
static __attribute__((always_inline)) inline void group_store(int kind, u8 *const s[4], uint32_t mode,
                                                              float32x4_t X, float32x4_t Y, float32x4_t Z,
                                                              float32x4_t NX, float32x4_t NY, float32x4_t NZ) {
    if (kind == 0) {
        float32x4_t r0, r1, r2, r3;
        tr4(X, Y, Z, NX, &r0, &r1, &r2, &r3);
        const float32x4x2_t yz = vzipq_f32(NY, NZ);
        vst1q_f32((float *)s[0], r0); vst1_f32((float *)(s[0] + 0x10), vget_low_f32(yz.val[0]));
        vst1q_f32((float *)s[1], r1); vst1_f32((float *)(s[1] + 0x10), vget_high_f32(yz.val[0]));
        vst1q_f32((float *)s[2], r2); vst1_f32((float *)(s[2] + 0x10), vget_low_f32(yz.val[1]));
        vst1q_f32((float *)s[3], r3); vst1_f32((float *)(s[3] + 0x10), vget_high_f32(yz.val[1]));
        if (mode == 2) for (int k = 0; k < 4; k++) wr32(s[k] + 0x18, 0xFFFFFFFFu);
    } else {
        float32x4_t r0, r1, r2, r3;
        tr4(X, Y, Z, Z, &r0, &r1, &r2, &r3);
        vst1_f32((float *)s[0], vget_low_f32(r0)); vst1q_lane_f32((float *)(s[0] + 8), r0, 2);
        vst1_f32((float *)s[1], vget_low_f32(r1)); vst1q_lane_f32((float *)(s[1] + 8), r1, 2);
        vst1_f32((float *)s[2], vget_low_f32(r2)); vst1q_lane_f32((float *)(s[2] + 8), r2, 2);
        vst1_f32((float *)s[3], vget_low_f32(r3)); vst1q_lane_f32((float *)(s[3] + 8), r3, 2);
    }
}
static __attribute__((always_inline)) inline void group_calc(int kind, const u8 *e, u8 *const s[4], uint32_t mode, const float32x4_t M[12],
                                                             uint32_t w0, uint32_t w1, uint32_t w2, uint32_t w3,
                                                             float32x4_t *oX, float32x4_t *oY, float32x4_t *oZ,
                                                             float32x4_t *oNX, float32x4_t *oNY, float32x4_t *oNZ, uint32x4_t *ok_acc) {
    float32x4_t px, py, pz, q3, nx, ny, nz;
    tr4(vld1q_f32((const float *)e), vld1q_f32((const float *)(e + 0x1C)), vld1q_f32((const float *)(e + 0x38)), vld1q_f32((const float *)(e + 0x54)),
        &px, &py, &pz, &q3);
    (void)q3;
    float32x4_t w;
    if (kind == 0) {
        float32x4_t wv;
        tr4(vld1q_f32((const float *)(e + 0x0C)), vld1q_f32((const float *)(e + 0x28)), vld1q_f32((const float *)(e + 0x44)), vld1q_f32((const float *)(e + 0x60)),
            &nx, &ny, &nz, &wv);
        w = vmulq_f32(vcvtq_f32_u32(vshrq_n_u32(vreinterpretq_u32_f32(wv), 16)), vdupq_n_f32(1.0f / 255.0f));
    } else {
        const uint32_t wu[4] = { w0 >> 16, w1 >> 16, w2 >> 16, w3 >> 16 };
        w = vmulq_f32(vcvtq_f32_u32(vld1q_u32(wu)), vdupq_n_f32(1.0f / 255.0f));
    }
    float32x4_t X = vaddq_f32(M[3], vaddq_f32(vaddq_f32(vmulq_f32(M[1], py), vmulq_f32(M[0], px)), vmulq_f32(M[2], pz)));
    float32x4_t Y = vaddq_f32(M[7], vaddq_f32(vaddq_f32(vmulq_f32(M[4], px), vmulq_f32(M[5], py)), vmulq_f32(M[6], pz)));
    float32x4_t Z = vaddq_f32(M[11], vaddq_f32(vaddq_f32(vmulq_f32(M[8], px), vmulq_f32(M[9], py)), vmulq_f32(M[10], pz)));
    X = vmulq_f32(X, w); Y = vmulq_f32(Y, w); Z = vmulq_f32(Z, w);
    if (kind == 0) {
        float32x4_t NX = vaddq_f32(vaddq_f32(vmulq_f32(M[1], ny), vmulq_f32(M[0], nx)), vmulq_f32(M[2], nz));
        float32x4_t NY = vaddq_f32(vaddq_f32(vmulq_f32(M[4], nx), vmulq_f32(M[5], ny)), vmulq_f32(M[6], nz));
        float32x4_t NZ = vaddq_f32(vaddq_f32(vmulq_f32(M[8], nx), vmulq_f32(M[9], ny)), vmulq_f32(M[10], nz));
        NX = vmulq_f32(NX, w); NY = vmulq_f32(NY, w); NZ = vmulq_f32(NZ, w);
        if (mode != 0) {
            float32x4_t ox, oy, oz, onx, d0, d1, ony, onz;
            tr4(vld1q_f32((const float *)s[0]), vld1q_f32((const float *)s[1]), vld1q_f32((const float *)s[2]), vld1q_f32((const float *)s[3]), &ox, &oy, &oz, &onx);
            tr4(vld1q_f32((const float *)(s[0] + 8)), vld1q_f32((const float *)(s[1] + 8)), vld1q_f32((const float *)(s[2] + 8)), vld1q_f32((const float *)(s[3] + 8)), &d0, &d1, &ony, &onz);
            (void)d0; (void)d1;
            X = vaddq_f32(ox, X); Y = vaddq_f32(oy, Y); Z = vaddq_f32(oz, Z);
            NX = vaddq_f32(onx, NX); NY = vaddq_f32(ony, NY); NZ = vaddq_f32(onz, NZ);
        }
        const uint32x4_t ok = vandq_u32(vandq_u32(vandq_u32(nanok(X), nanok(Y)), vandq_u32(nanok(Z), nanok(NX))), vandq_u32(nanok(NY), nanok(NZ)));
        *ok_acc = vandq_u32(*ok_acc, ok);
        *oX = X; *oY = Y; *oZ = Z; *oNX = NX; *oNY = NY; *oNZ = NZ;
    } else {
        if (mode != 0) {
            float32x4_t ox, oy, oz, o3;
            tr4(vld1q_f32((const float *)s[0]), vld1q_f32((const float *)s[1]), vld1q_f32((const float *)s[2]), vld1q_f32((const float *)s[3]), &ox, &oy, &oz, &o3);
            (void)o3;
            X = vaddq_f32(ox, X); Y = vaddq_f32(oy, Y); Z = vaddq_f32(oz, Z);
        }
        const uint32x4_t ok = vandq_u32(vandq_u32(nanok(X), nanok(Y)), nanok(Z));
        *ok_acc = vandq_u32(*ok_acc, ok);
        *oX = X; *oY = Y; *oZ = Z;
    }
}
static __attribute__((always_inline)) inline int group_fast(int kind, const u8 *e, u8 *const s[4], uint32_t mode, const float32x4_t M[12],
                             uint32_t w0, uint32_t w1, uint32_t w2, uint32_t w3, int check_fp, uint32x4_t *ok_acc) {
    float32x4_t px, py, pz, q3, nx, ny, nz;
    tr4(vld1q_f32((const float *)e), vld1q_f32((const float *)(e + 0x1C)), vld1q_f32((const float *)(e + 0x38)), vld1q_f32((const float *)(e + 0x54)),
        &px, &py, &pz, &q3);
    (void)q3;
    float32x4_t w;
    if (kind == 0) {
        float32x4_t wv;
        tr4(vld1q_f32((const float *)(e + 0x0C)), vld1q_f32((const float *)(e + 0x28)), vld1q_f32((const float *)(e + 0x44)), vld1q_f32((const float *)(e + 0x60)),
            &nx, &ny, &nz, &wv);
        w = vmulq_f32(vcvtq_f32_u32(vshrq_n_u32(vreinterpretq_u32_f32(wv), 16)), vdupq_n_f32(1.0f / 255.0f));
    } else {
        const uint32_t wu[4] = { w0 >> 16, w1 >> 16, w2 >> 16, w3 >> 16 };
        w = vmulq_f32(vcvtq_f32_u32(vld1q_u32(wu)), vdupq_n_f32(1.0f / 255.0f));
    }
    /* calc_f: x = m1*v1 + m0*v0; x = x + m2*v2; out = m3 + x (rows y, z the same with m4.. / m8..) */
    float32x4_t X = vaddq_f32(M[3], vaddq_f32(vaddq_f32(vmulq_f32(M[1], py), vmulq_f32(M[0], px)), vmulq_f32(M[2], pz)));
    float32x4_t Y = vaddq_f32(M[7], vaddq_f32(vaddq_f32(vmulq_f32(M[4], px), vmulq_f32(M[5], py)), vmulq_f32(M[6], pz)));
    float32x4_t Z = vaddq_f32(M[11], vaddq_f32(vaddq_f32(vmulq_f32(M[8], px), vmulq_f32(M[9], py)), vmulq_f32(M[10], pz)));
    X = vmulq_f32(X, w); Y = vmulq_f32(Y, w); Z = vmulq_f32(Z, w);
    if (kind == 0) {
        float32x4_t NX = vaddq_f32(vaddq_f32(vmulq_f32(M[1], ny), vmulq_f32(M[0], nx)), vmulq_f32(M[2], nz));
        float32x4_t NY = vaddq_f32(vaddq_f32(vmulq_f32(M[4], nx), vmulq_f32(M[5], ny)), vmulq_f32(M[6], nz));
        float32x4_t NZ = vaddq_f32(vaddq_f32(vmulq_f32(M[8], nx), vmulq_f32(M[9], ny)), vmulq_f32(M[10], nz));
        NX = vmulq_f32(NX, w); NY = vmulq_f32(NY, w); NZ = vmulq_f32(NZ, w);
        if (mode != 0) {
            float32x4_t ox, oy, oz, onx, d0, d1, ony, onz;
            tr4(vld1q_f32((const float *)s[0]), vld1q_f32((const float *)s[1]), vld1q_f32((const float *)s[2]), vld1q_f32((const float *)s[3]), &ox, &oy, &oz, &onx);
            tr4(vld1q_f32((const float *)(s[0] + 8)), vld1q_f32((const float *)(s[1] + 8)), vld1q_f32((const float *)(s[2] + 8)), vld1q_f32((const float *)(s[3] + 8)), &d0, &d1, &ony, &onz);
            (void)d0; (void)d1;
            X = vaddq_f32(ox, X); Y = vaddq_f32(oy, Y); Z = vaddq_f32(oz, Z);
            NX = vaddq_f32(onx, NX); NY = vaddq_f32(ony, NY); NZ = vaddq_f32(onz, NZ);
        }
        const uint32x4_t ok = vandq_u32(vandq_u32(vandq_u32(nanok(X), nanok(Y)), vandq_u32(nanok(Z), nanok(NX))), vandq_u32(nanok(NY), nanok(NZ)));
        if (check_fp) {
            uint32_t f;
            __asm__ volatile("vmrs %0, fpscr" : "=r"(f) : "w"(X), "w"(Y), "w"(Z), "w"(NX), "w"(NY), "w"(NZ), "w"(ok) : "memory");
            const uint32x2_t o2 = vand_u32(vget_low_u32(ok), vget_high_u32(ok));
            if (__builtin_expect((f & FL_BAD) != 0, 0)) { S.why_flag++; return 0; }
            if (__builtin_expect((vget_lane_u32(o2, 0) & vget_lane_u32(o2, 1)) != 0xFFFFFFFFu, 0)) { S.why_nan++; return 0; }
        } else {
            *ok_acc = vandq_u32(*ok_acc, ok);
        }
        float32x4_t r0, r1, r2, r3;
        tr4(X, Y, Z, NX, &r0, &r1, &r2, &r3);
        const float32x4x2_t yz = vzipq_f32(NY, NZ);
        vst1q_f32((float *)s[0], r0); vst1_f32((float *)(s[0] + 0x10), vget_low_f32(yz.val[0]));
        vst1q_f32((float *)s[1], r1); vst1_f32((float *)(s[1] + 0x10), vget_high_f32(yz.val[0]));
        vst1q_f32((float *)s[2], r2); vst1_f32((float *)(s[2] + 0x10), vget_low_f32(yz.val[1]));
        vst1q_f32((float *)s[3], r3); vst1_f32((float *)(s[3] + 0x10), vget_high_f32(yz.val[1]));
        if (mode == 2) for (int k = 0; k < 4; k++) wr32(s[k] + 0x18, 0xFFFFFFFFu);
    } else {
        if (mode != 0) {
            float32x4_t ox, oy, oz, o3;
            tr4(vld1q_f32((const float *)s[0]), vld1q_f32((const float *)s[1]), vld1q_f32((const float *)s[2]), vld1q_f32((const float *)s[3]), &ox, &oy, &oz, &o3);
            (void)o3;
            X = vaddq_f32(ox, X); Y = vaddq_f32(oy, Y); Z = vaddq_f32(oz, Z);
        }
        const uint32x4_t ok = vandq_u32(vandq_u32(nanok(X), nanok(Y)), nanok(Z));
        if (check_fp) {
            uint32_t f;
            __asm__ volatile("vmrs %0, fpscr" : "=r"(f) : "w"(X), "w"(Y), "w"(Z), "w"(ok) : "memory");
            const uint32x2_t o2 = vand_u32(vget_low_u32(ok), vget_high_u32(ok));
            if (__builtin_expect((f & FL_BAD) != 0, 0)) { S.why_flag++; return 0; }
            if (__builtin_expect((vget_lane_u32(o2, 0) & vget_lane_u32(o2, 1)) != 0xFFFFFFFFu, 0)) { S.why_nan++; return 0; }
        } else {
            *ok_acc = vandq_u32(*ok_acc, ok);
        }
        float32x4_t r0, r1, r2, r3;
        tr4(X, Y, Z, Z, &r0, &r1, &r2, &r3);
        vst1_f32((float *)s[0], vget_low_f32(r0)); vst1q_lane_f32((float *)(s[0] + 8), r0, 2);
        vst1_f32((float *)s[1], vget_low_f32(r1)); vst1q_lane_f32((float *)(s[1] + 8), r1, 2);
        vst1_f32((float *)s[2], vget_low_f32(r2)); vst1q_lane_f32((float *)(s[2] + 8), r2, 2);
        vst1_f32((float *)s[3], vget_low_f32(r3)); vst1q_lane_f32((float *)(s[3] + 8), r3, 2);
    }
    return 1;
}
#else
/* host: the same per-lane expressions in scalar C (SSE, IEEE without flush; the MXCSR flags play the FPSCR's part) */
static inline int group_fast(int kind, const u8 *e, u8 *const s[4], uint32_t mode, const float M[12]) {
    float r[6][4];
    for (int k = 0; k < 4; k++) {
        const u8 *v = e + 0x1C * k;
        const float px = ldf(v), py = ldf(v + 4), pz = ldf(v + 8);
        const float w = (float)(rd32(v + 0x18) >> 16) * (1.0f / 255.0f);
        float x = ns_mut == 1 ? (M[1] * py + (M[0] * px + M[2] * pz)) : ((M[1] * py + M[0] * px) + M[2] * pz);
        x = M[3] + x;
        float y = (M[4] * px + M[5] * py) + M[6] * pz; y = M[7] + y;
        float z = (M[8] * px + M[9] * py) + M[10] * pz; z = M[11] + z;
        r[0][k] = x * w; r[1][k] = y * w; r[2][k] = z * w;
        if (kind == 0) {
            const float n0 = ldf(v + 0x0C), n1 = ldf(v + 0x10), n2 = ldf(v + 0x14);
            r[3][k] = ((M[1] * n1 + M[0] * n0) + M[2] * n2) * w;
            r[4][k] = ((M[4] * n0 + M[5] * n1) + M[6] * n2) * w;
            r[5][k] = ((M[8] * n0 + M[9] * n1) + M[10] * n2) * w;
        }
        if (mode != 0) {
            const u8 *o = s[k];
            r[0][k] = ldf(o) + r[0][k]; r[1][k] = ldf(o + 4) + r[1][k]; r[2][k] = ldf(o + 8) + r[2][k];
            if (kind == 0) { r[3][k] = ldf(o + 0x0C) + r[3][k]; r[4][k] = ldf(o + 0x10) + r[4][k]; r[5][k] = ldf(o + 0x14) + r[5][k]; }
        }
    }
    uint32_t f;
    __asm__ volatile("stmxcsr %0" : "=m"(f) : "m"(r) : "memory");
    if ((f & FL_BAD) != 0) { S.why_flag++; return 0; }
    const int nk = kind == 0 ? 6 : 3;
    if (ns_mut != 3) for (int j = 0; j < nk; j++) for (int k = 0; k < 4; k++) if (r[j][k] != r[j][k]) { S.why_nan++; return 0; }
    for (int k = 0; k < 4; k++) {
        u8 *o = s[k] + (ns_mut == 5 && k == 3 ? 0x20 : 0);
        stf(o, r[0][k]); stf(o + 4, r[1][k]); stf(o + 8, r[2][k]);
        if (kind == 0) { stf(o + 0x0C, r[3][k]); stf(o + 0x10, r[4][k]); stf(o + 0x14, r[5][k]); if (mode == 2) wr32(o + 0x18, 0xFFFFFFFFu); }
    }
    return 1;
}
#endif

/* ---------------------------------------------------------------- the op */
static int ns_fast(int kind, const u8 *g, u8 *ob, uint32_t src, int32_t n, uint32_t mode, const u8 *m, int pass) {
    const u8 *sp = g + src, *se = sp + 0x1Cu * (uint32_t)n;
    /* E4: fast range reject (16-bit slot indices lie in [ob, ob + 2 MB)); only scan imin/imax if sp or m falls in that window */
    const u8 *ob_hi = ob + (65536u << 5);
    if (__builtin_expect((sp < ob_hi && se > ob) || (m < ob_hi && m + 0x30 > ob), 0)) {
        uint32_t imin = 0xFFFFu, imax = 0;
        for (int32_t i = 0; i < n; i++) { const uint32_t ix = rd32(sp + 0x1Cu * (uint32_t)i + 0x18) & 0xFFFFu; imin = ix < imin ? ix : imin; imax = ix > imax ? ix : imax; }
        const u8 *lo = ob + (imin << 5), *hi = ob + (imax << 5) + 0x20;
        if ((sp < hi && se > lo) || (m < hi && m + 0x30 > lo)) { S.ref_overlap++; return 0; }
    }
    const uint32_t f0 = fp_get();
    if (!fp_rn(f0)) { S.ref_rmode++; return 0; }
    const uint32_t base = f0 & ~FL_ALL;
    fp_set(base);
    uint32_t acc = 0;
#if defined(__arm__)
    float32x4_t M[12];
    for (int k = 0; k < 12; k++) M[k] = vdupq_n_f32(ldf(m + 4 * k));
    uint32x4_t ok_all = vdupq_n_u32(0xFFFFFFFFu);
    const int deferred_fp = (mode == 0);   /* mode 0 overwrites slots without reading them: one vmrs fpscr at op end */
#else
    float M[12];
    for (int k = 0; k < 12; k++) M[k] = ldf(m + 4 * k);
#endif
    int32_t i = 0;
    uint64_t fg = 0, sg = 0;
#if defined(__arm__)
    if (!deferred_fp) {
        /* neon35: mode 1/2 batched 16-vert NEON with 1 vmrs fpscr per 16 verts (4x fewer pipeline stalls) */
        for (; i + 16 <= n; ) {
            const u8 *e0 = sp + 0x1Cu * (uint32_t)i;
            uint32_t wv[16], iv[16];
            int ord = 1;
            for (int k = 0; k < 16; k++) { wv[k] = rd32(e0 + 0x1Cu * (uint32_t)k + 0x18u); iv[k] = wv[k] & 0xFFFFu; if (k && iv[k] <= iv[k - 1]) ord = 0; }
            if (!ord) break;
            u8 *sp16[16];
            for (int k = 0; k < 16; k++) sp16[k] = ob + (iv[k] << 5);
            float32x4_t bx[4], by[4], bz[4], bnx[4], bny[4], bnz[4];
            uint32x4_t ok_b = vdupq_n_u32(0xFFFFFFFFu);
            for (int g4 = 0; g4 < 4; g4++)
                group_calc(kind, e0 + 0x70u * (uint32_t)g4, &sp16[g4 * 4], mode, M, wv[g4 * 4], wv[g4 * 4 + 1], wv[g4 * 4 + 2], wv[g4 * 4 + 3],
                           &bx[g4], &by[g4], &bz[g4], &bnx[g4], &bny[g4], &bnz[g4], &ok_b);
            uint32_t f;
            __asm__ volatile("vmrs %0, fpscr" : "=r"(f) : "w"(ok_b) : "memory");
            const uint32x2_t o2 = vand_u32(vget_low_u32(ok_b), vget_high_u32(ok_b));
            if (__builtin_expect((f & FL_BAD) == 0 && (vget_lane_u32(o2, 0) & vget_lane_u32(o2, 1)) == 0xFFFFFFFFu, 1)) {
                for (int g4 = 0; g4 < 4; g4++) group_store(kind, &sp16[g4 * 4], mode, bx[g4], by[g4], bz[g4], bnx[g4], bny[g4], bnz[g4]);
                fg += 4; i += 16; continue;
            }
            if (f & FL_BAD) S.why_flag++; else S.why_nan++;
            fp_set(base);
            for (int k = 0; k < 16; k++) ref_entry(kind, e0 + 0x1Cu * (uint32_t)k, ob, mode, m);
            acc |= fp_get() & FL_ALL;
            fp_set(base);
            sg += 4; i += 16;
        }
    }
#endif
    for (; i + 4 <= n; i += 4) {
        const u8 *e = sp + 0x1Cu * (uint32_t)i;
        const uint32_t w0 = rd32(e + 0x18), w1 = rd32(e + 0x34), w2 = rd32(e + 0x50), w3 = rd32(e + 0x6C);
        const uint32_t i0 = w0 & 0xFFFFu, i1 = w1 & 0xFFFFu, i2 = w2 & 0xFFFFu, i3 = w3 & 0xFFFFu;
        u8 *const s[4] = { ob + (i0 << 5), ob + (i1 << 5), ob + (i2 << 5), ob + (i3 << 5) };
        const int ordered = ns_mut == 2 || (i0 < i1 && i1 < i2 && i2 < i3);
        if (ordered && !(ns_mut == 4 && ((i >> 2) % 7u) == 3u)) {
#if defined(__arm__)
            if (group_fast(kind, e, s, mode, M, w0, w1, w2, w3, !deferred_fp, &ok_all)) { fg++; continue; }
#else
            if (group_fast(kind, e, s, mode, M)) { fg++; continue; }
#endif
            fp_set(base);                                  /* the failed attempt's flags are not the scalar code's */
        } else if (!ordered) {
            S.why_order++;
#if defined(__arm__)
            if (deferred_fp && fg) {
                uint32_t f_pre; __asm__ volatile("vmrs %0, fpscr" : "=r"(f_pre) : "w"(ok_all) : "memory");
                if (f_pre & FL_BAD) { ok_all = vdupq_n_u32(0u); }
                acc |= f_pre & FL_ALL;
            }
#endif
        }
        for (int k = 0; k < 4; k++) ref_entry(kind, e + 0x1Cu * (uint32_t)k, ob, mode, m);
        acc |= fp_get() & FL_ALL;
        fp_set(base);
        sg++;
    }
#if defined(__arm__)
    if (deferred_fp && fg) {
        uint32_t f;
        __asm__ volatile("vmrs %0, fpscr" : "=r"(f) : "w"(ok_all) : "memory");
        const uint32x2_t o2 = vand_u32(vget_low_u32(ok_all), vget_high_u32(ok_all));
        if (__builtin_expect((f & FL_BAD) != 0 || (vget_lane_u32(o2, 0) & vget_lane_u32(o2, 1)) != 0xFFFFFFFFu, 0)) {
            if (f & FL_BAD) S.why_flag++; else S.why_nan++;
            fp_set(base);
            for (int32_t j = 0; j < n; j++) ref_entry(kind, sp + 0x1Cu * (uint32_t)j, ob, mode, m);
            acc = fp_get() & FL_ALL;
            S.sc_grp[pass] += (uint64_t)(n / 4); S.sc_tail[pass] += (uint64_t)(n & 3);
            fp_set(f0 | acc);
            return 1;
        }
        acc |= f & FL_ALL;
    }
#endif
    S.fast_grp[pass] += fg; S.sc_grp[pass] += sg; S.sc_tail[pass] += (uint64_t)(n - i);
    for (; i < n; i++) ref_entry(kind, sp + 0x1Cu * (uint32_t)i, ob, mode, m);
    acc |= fp_get() & FL_ALL;
    fp_set(f0 | acc);
    return 1;
}
static void ns_ref(int kind, const u8 *g, u8 *ob, uint32_t src, int32_t n, uint32_t mode, const u8 *m) {
    for (int32_t i = 0; i < n; i++) ref_entry(kind, g + src + 0x1Cu * (uint32_t)i, ob, mode, m);
}

#if defined(__ARM_NEON)
/* Wave 24: zero-spill sequential column-major NEON AoS skinning (r24x>=3, ne_skin=1/3).
 * Eliminates the O(n) E4 overlap scan (which fired 100% on Metal Knuckles/Rouge when guest heap sat within 2 MB of ob),
 * 36-Q-reg stack spilling, per-16-vert vmrs fpscr stalls, NaN checks, and 4x4 transposes. Sequential order matches ref_entry. */
static __attribute__((noinline)) int ns_fast_relaxed(int kind, const u8 *g, u8 *ob, uint32_t src, int32_t n, uint32_t mode, const u8 *m, int pass) {
    const float32x4_t r0 = vld1q_f32((const float *)(const void *)(m + 0));
    const float32x4_t r1 = vld1q_f32((const float *)(const void *)(m + 16));
    const float32x4_t r2 = vld1q_f32((const float *)(const void *)(m + 32));
    const float32x4_t z0 = vdupq_n_f32(0.0f);
    const float32x4x2_t t0 = vtrnq_f32(r0, r1), t1 = vtrnq_f32(r2, z0);
    const float32x4_t c0 = vcombine_f32(vget_low_f32(t0.val[0]), vget_low_f32(t1.val[0]));
    const float32x4_t c1 = vcombine_f32(vget_low_f32(t0.val[1]), vget_low_f32(t1.val[1]));
    const float32x4_t c2 = vcombine_f32(vget_high_f32(t0.val[0]), vget_high_f32(t1.val[0]));
    const float32x4_t c3 = vcombine_f32(vget_high_f32(t0.val[1]), vget_high_f32(t1.val[1]));
    const float32x2_t vinv255 = vdup_n_f32(1.0f / 255.0f);
    const u8 *v = g + src;
    if (kind == 0) {
        if (mode == 0) {
            for (int32_t i = 0; i < n; i++, v += 0x1Cu) {
                if (i + 4 < n) __builtin_prefetch(v + 0x70u, 0, 1);
                const uint32_t word = rd32(v + 0x18u);
                u8 *o = ob + ((word & 0xFFFFu) << 5);
                const float32x2_t vw = vmul_f32(vcvt_f32_u32(vdup_n_u32(word >> 16)), vinv255);
                const float32x4_t v0 = vld1q_f32((const float *)(const void *)v);
                const float32x2_t v1 = vld1_f32((const float *)(const void *)(v + 16));
                const float32x2_t v0lo = vget_low_f32(v0), v0hi = vget_high_f32(v0);
                float32x4_t P = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(c3, c0, v0lo, 0), c1, v0lo, 1), c2, v0hi, 0);
                float32x4_t N = vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(c0, v0hi, 1), c1, v1, 0), c2, v1, 1);
                P = vmulq_lane_f32(P, vw, 0);
                N = vmulq_lane_f32(N, vw, 0);
                const float32x2_t p_hi = vtrn_f32(vget_high_f32(P), vget_low_f32(N)).val[0];
                const float32x4_t pn = vcombine_f32(vget_low_f32(P), p_hi);
                const float32x2_t nyz = vext_f32(vget_low_f32(N), vget_high_f32(N), 1);
                vst1q_f32((float *)(void *)o, pn);
                vst1_f32((float *)(void *)(o + 16), nyz);
            }
        } else {
            const int m2 = (mode == 2);
            for (int32_t i = 0; i < n; i++, v += 0x1Cu) {
                if (i + 4 < n) __builtin_prefetch(v + 0x70u, 0, 1);
                if (i + 2 < n) __builtin_prefetch(ob + ((rd32(v + 0x38u + 0x18u) & 0xFFFFu) << 5), 1, 1);
                const uint32_t word = rd32(v + 0x18u);
                u8 *o = ob + ((word & 0xFFFFu) << 5);
                const float32x2_t vw = vmul_f32(vcvt_f32_u32(vdup_n_u32(word >> 16)), vinv255);
                const float32x4_t v0 = vld1q_f32((const float *)(const void *)v);
                const float32x2_t v1 = vld1_f32((const float *)(const void *)(v + 16));
                const float32x2_t v0lo = vget_low_f32(v0), v0hi = vget_high_f32(v0);
                float32x4_t P = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(c3, c0, v0lo, 0), c1, v0lo, 1), c2, v0hi, 0);
                float32x4_t N = vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(c0, v0hi, 1), c1, v1, 0), c2, v1, 1);
                P = vmulq_lane_f32(P, vw, 0);
                N = vmulq_lane_f32(N, vw, 0);
                const float32x2_t p_hi = vtrn_f32(vget_high_f32(P), vget_low_f32(N)).val[0];
                const float32x4_t pn = vcombine_f32(vget_low_f32(P), p_hi);
                const float32x2_t nyz = vext_f32(vget_low_f32(N), vget_high_f32(N), 1);
                vst1q_f32((float *)(void *)o, vaddq_f32(vld1q_f32((const float *)(const void *)o), pn));
                vst1_f32((float *)(void *)(o + 16), vadd_f32(vld1_f32((const float *)(const void *)(o + 16)), nyz));
                if (m2) wr32(o + 0x18u, 0xFFFFFFFFu);
            }
        }
    } else {
        if (mode == 0) {
            for (int32_t i = 0; i < n; i++, v += 0x1Cu) {
                if (i + 4 < n) __builtin_prefetch(v + 0x70u, 0, 1);
                const uint32_t word = rd32(v + 0x18u);
                u8 *o = ob + ((word & 0xFFFFu) << 5);
                const float32x2_t vw = vmul_f32(vcvt_f32_u32(vdup_n_u32(word >> 16)), vinv255);
                const float32x4_t v0 = vld1q_f32((const float *)(const void *)v);
                const float32x2_t v0lo = vget_low_f32(v0), v0hi = vget_high_f32(v0);
                float32x4_t P = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(c3, c0, v0lo, 0), c1, v0lo, 1), c2, v0hi, 0);
                P = vmulq_lane_f32(P, vw, 0);
                vst1_f32((float *)(void *)o, vget_low_f32(P));
                vst1q_lane_f32((float *)(void *)(o + 8), P, 2);
            }
        } else {
            for (int32_t i = 0; i < n; i++, v += 0x1Cu) {
                if (i + 4 < n) __builtin_prefetch(v + 0x70u, 0, 1);
                if (i + 2 < n) __builtin_prefetch(ob + ((rd32(v + 0x38u + 0x18u) & 0xFFFFu) << 5), 1, 1);
                const uint32_t word = rd32(v + 0x18u);
                u8 *o = ob + ((word & 0xFFFFu) << 5);
                const float32x2_t vw = vmul_f32(vcvt_f32_u32(vdup_n_u32(word >> 16)), vinv255);
                const float32x4_t v0 = vld1q_f32((const float *)(const void *)v);
                const float32x2_t v0lo = vget_low_f32(v0), v0hi = vget_high_f32(v0);
                float32x4_t P = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(c3, c0, v0lo, 0), c1, v0lo, 1), c2, v0hi, 0);
                P = vmulq_lane_f32(P, vw, 0);
                P = vaddq_f32(vld1q_f32((const float *)(const void *)o), P);
                vst1_f32((float *)(void *)o, vget_low_f32(P));
                vst1q_lane_f32((float *)(void *)(o + 8), P, 2);
            }
        }
    }
    S.fast_grp[pass] += (uint64_t)(n >> 2); S.sc_tail[pass] += (uint64_t)(n & 3);
    return 1;
}
#endif

/* verify (ne_skin=2): reference first, then the fast path on the restored slots; the reference stays */
static u8 *vb_old[2], *vb_ref[2]; static uint32_t vb_cap[2];   /* [1] = the vertex worker's (k_xf2c runs there), [0] = main's */
static int ns_verify(int kind, const u8 *g, u8 *ob, uint32_t src, int32_t n, uint32_t mode, const u8 *m, int pass) {
    const int th = pass == NSKIN_PASS_JOB;
    if ((uint32_t)n > vb_cap[th]) {
        const uint32_t c = (uint32_t)n + 256u; u8 *a = realloc(vb_old[th], 32u * c);
        if (a) vb_old[th] = a;
        u8 *b = a ? realloc(vb_ref[th], 32u * c) : NULL;
        if (b) vb_ref[th] = b;
        if (!a || !b) return 0;
        vb_cap[th] = c;
    }
    u8 *const v_old = vb_old[th], *const v_ref = vb_ref[th];
    const u8 *sp = g + src;
    for (int32_t i = 0; i < n; i++) memcpy(v_old + 32u * (uint32_t)i, ob + ((rd32(sp + 0x1Cu * (uint32_t)i + 0x18) & 0xFFFFu) << 5), 32);
    ns_ref(kind, g, ob, src, n, mode, m);
    for (int32_t i = 0; i < n; i++) memcpy(v_ref + 32u * (uint32_t)i, ob + ((rd32(sp + 0x1Cu * (uint32_t)i + 0x18) & 0xFFFFu) << 5), 32);
    for (int32_t i = n - 1; i >= 0; i--) memcpy(ob + ((rd32(sp + 0x1Cu * (uint32_t)i + 0x18) & 0xFFFFu) << 5), v_old + 32u * (uint32_t)i, 32);
    if (mode == 0) for (int32_t i = 0; i < n; i++) { u8 *o = ob + ((rd32(sp + 0x1Cu * (uint32_t)i + 0x18) & 0xFFFFu) << 5); for (int k = 0; k < (kind == 0 ? 6 : 3); k++) wr32(o + 4 * k, 0x7FC0DEADu); }   /* poison: every slot must be written */
    if (!ns_fast(kind, g, ob, src, n, mode, m, pass)) {
        for (int32_t i = 0; i < n; i++) memcpy(ob + ((rd32(sp + 0x1Cu * (uint32_t)i + 0x18) & 0xFFFFu) << 5), v_ref + 32u * (uint32_t)i, 32);
        return 1;
    }
    int bad = 0;
    for (int32_t i = 0; i < n && !bad; i++) {
        const u8 *o = ob + ((rd32(sp + 0x1Cu * (uint32_t)i + 0x18) & 0xFFFFu) << 5);
        /* compare the slot's final bytes: for a slot written twice in the op only its final value counts, so take the LAST occurrence */
        int last = 1; for (int32_t j = i + 1; j < n; j++) if ((rd32(sp + 0x1Cu * (uint32_t)j + 0x18) & 0xFFFFu) == (rd32(sp + 0x1Cu * (uint32_t)i + 0x18) & 0xFFFFu)) { last = 0; break; }
        if (!last) continue;
        if (memcmp(o, v_ref + 32u * (uint32_t)i, 28) != 0) { bad = 1; if (rd32(o) == 0x7FC0DEADu) S.v_poison++; }
    }
    if (bad) S.v_bad++; else S.v_ok++;
    for (int32_t i = 0; i < n; i++) memcpy(ob + ((rd32(sp + 0x1Cu * (uint32_t)i + 0x18) & 0xFFFFu) << 5), v_ref + 32u * (uint32_t)i, 32);
    return 1;
}

static int ns_op(int kind, const u8 *g, u8 *ob, uint32_t src, int32_t n, uint32_t mode, const u8 *m,
                 float *tout, float *wout, uint32_t *wordout, int pf) {
    const int pass = pf & 3;
    if (pf & 4) { S.ref_copy[pass]++; return 0; }
    if (pf & 8) { S.ref_p53[pass]++; return 0; }
#if defined(__ARM_NEON)
    const int relaxed = (&sa2v_r24x && sa2v_r24x >= 3) && (sa2v_nskin == 1 || (sa2v_nskin == 3 && kind == 0));
    if (n < (relaxed ? 1 : NSKIN_MIN) || mode > 2u) { S.ref_small[pass]++; return 0; }
#else
    if (n < NSKIN_MIN || mode > 2u) { S.ref_small[pass]++; return 0; }
#endif
    const int arm = sa2v_nskin != 0;
    uint64_t t0 = 0;
    if (sa2v_nskin_prof && pass != NSKIN_PASS_JOB) t0 = now_ns();
    int done;
#if defined(__ARM_NEON)
    if (relaxed) done = ns_fast_relaxed(kind, g, ob, src, n, mode, m, pass);
    else
#endif
    if (sa2v_nskin == 1 || (sa2v_nskin == 3 && kind == 0)) done = ns_fast(kind, g, ob, src, n, mode, m, pass);
    else if (sa2v_nskin == 2) done = ns_verify(kind, g, ob, src, n, mode, m, pass);
    else { ns_ref(kind, g, ob, src, n, mode, m); done = 1; }       /* census / prof with the key off: the scalar copy */
    if (!done) return 0;
    if (tout) {   /* the last entry's temporaries, weight and word (pure: nothing written) */
        float t[6], w;
        const uint32_t word = ref_temps(kind, g + src + 0x1Cu * (uint32_t)(n - 1), m, t, &w);
        for (int k = 0; k < (kind == 0 ? 6 : 3); k++) tout[k] = t[k];
        *wout = w; *wordout = word;
    }
    S.ops[pass]++; S.ent[pass] += (uint64_t)n;
#if !defined(__arm__)
    if (pass != NSKIN_PASS_JOB && g_frames_presented) {   /* host harness (it leaves with _exit): the NSKIN lines every 100 frames */
        static unsigned hl; const unsigned f = g_frames_presented();
        if (f / 100u != hl / 100u) { hl = f; char b[64]; snprintf(b, sizeof b, "NSKIN frame %u", f); ns_host_line(b); sa2v_nskin_dump(ns_host_line); }
    }
#endif
    if (t0) {
        S.prof_ns[arm][pass] += now_ns() - t0; S.prof_ops[arm][pass]++; S.prof_ent[arm][pass] += (uint64_t)n;
        const unsigned f = g_frames_presented ? g_frames_presented() : 0;
        if (f != S.last_frame) { S.last_frame = f; S.frames[arm]++; }
    }
    return 1;
}
int sa2v_nskin_2c(const uint8_t *g, uint8_t *ob, uint32_t src, int32_t n, uint32_t mode, const uint8_t *m,
                  float *tout, float *wout, uint32_t *wordout, int pass) {
    return ns_op(0, g, ob, src, n, mode, m, tout, wout, wordout, pass);
}
int sa2v_nskin_ef90(const uint8_t *g, uint8_t *ob, uint32_t src, int32_t n, uint32_t mode, const uint8_t *m,
                    float *tout, float *wout, uint32_t *wordout, int flags) {
    if (sa2v_nskin == 3 && !sa2v_nskin_prof) return 0;   /* neon4: ne_skin=3 uses NEON for 2Ch main+job only; keep shadow pass scalar */
    return ns_op(1, g, ob, src, n, mode, m, tout, wout, wordout, NSKIN_PASS_SHD | (flags & 12));
}

/* ---------------------------------------------------------------- boot self-test (E2 / E3 on the device) */
static int st_case(int kind, int what) {   /* what: 0 normal (must be served by NEON, bit-exact), 1 denormal product, 2 quiet NaN, 3 flushed denormal input */
    static u8 mem[0x1C * 8 + 0x40 + 0x20 * 16];
    memset(mem, 0, sizeof mem);
    u8 *src = mem, *m = mem + 0x1C * 8, *slots = m + 0x40;
    const float mat[12] = { 0.8f, -0.6f, 0.01f, 12.5f, 0.6f, 0.8f, -0.02f, -3.25f, 0.003f, 0.015f, 1.0f, 100.0f };
    for (int k = 0; k < 12; k++) stf(m + 4 * k, mat[k]);
    for (int i = 0; i < 4; i++) {
        u8 *v = src + 0x1C * i;
        stf(v, 1.5f + i); stf(v + 4, -2.25f * i); stf(v + 8, 0.125f + i);
        stf(v + 0x0C, 0.6f); stf(v + 0x10, 0.0f); stf(v + 0x14, -0.8f);
        wr32(v + 0x18, ((uint32_t)(60 + 50 * i) << 16) | (uint32_t)(2 * i + 1));
    }
    if (what == 1) { stf(m + 0x0C, 0); stf(m, 1e-30f); stf(m + 4, 0); stf(m + 8, 0); stf(src, 1e-10f); }   /* x = 1e-40 (denormal) */
    if (what == 2) { wr32(src + 0x1C + 4, 0x7FC01234u); }                                                     /* a quiet NaN position */
    if (what == 3) { wr32(src + 0x38, 0x00000123u); }                                                         /* a denormal input */
    for (int s = 0; s < 16; s++) for (int k = 0; k < 8; k++) stf(slots + 0x20 * s + 4 * k, 0.5f * (float)(s + k));
    static u8 ref[0x20 * 16];
    memcpy(ref, slots, sizeof ref);
    const uint32_t fs = fp_get();
    ns_ref(kind, mem, ref - 0, 0, 4, 1, m);   /* NOTE: g = mem base, src offset 0, ob = ref */
    fp_set(fs);
    const uint64_t fg0 = S.fast_grp[0] + S.fast_grp[2], sg0 = S.sc_grp[0] + S.sc_grp[2];
    const int r = ns_fast(kind, mem, slots, 0, 4, 1, m, kind == 0 ? 0 : 2);
    fp_set(fs);
    const int fast = (S.fast_grp[0] + S.fast_grp[2]) > fg0, scal = (S.sc_grp[0] + S.sc_grp[2]) > sg0;
    S.fast_grp[kind == 0 ? 0 : 2] -= (uint64_t)fast; S.sc_grp[kind == 0 ? 0 : 2] -= (uint64_t)scal;
    const int same = memcmp(ref, slots, sizeof ref) == 0;
    if (!r || !same) return 0;
    return what == 0 ? fast : scal;
}
int sa2v_nskin_selftest(char *buf, int cap) {
    int res[8], ok = 1;
    for (int k = 0; k < 2; k++) for (int w = 0; w < 4; w++) { res[4 * k + w] = st_case(k, w); ok &= res[4 * k + w]; }
    S.why_flag = S.why_nan = S.why_order = 0;
    if (buf) snprintf(buf, (size_t)cap, "NSKIN selftest %s (2c: normal %d denormal %d nan %d din %d | ef90: %d %d %d %d) ne_skin=%d",
                      ok ? "pass" : "FAIL -> ne_skin forced 0", res[0], res[1], res[2], res[3], res[4], res[5], res[6], res[7], ok ? sa2v_nskin : 0);
    if (!ok) { sa2v_nskin_set(0); ns_st_fail = 1; }
    return ok;
}

void sa2v_nskin_dump(void (*sink)(const char *)) {
    if (!sink || (!sa2v_nskin_any && !S.ops[0] && !S.ops[1] && !S.ops[2])) return;
    char b[512];
    static const char *pn[3] = { "main", "job", "shadow" };
    for (int p = 0; p < 3; p++) {
        snprintf(b, sizeof b, "NSKIN %s: ops %llu entries %llu, NEON groups %llu, scalar groups %llu, tail entries %llu; not taken: copy mode %llu PC53 %llu small/mode %llu", pn[p],
                 (unsigned long long)S.ops[p], (unsigned long long)S.ent[p], (unsigned long long)S.fast_grp[p], (unsigned long long)S.sc_grp[p], (unsigned long long)S.sc_tail[p],
                 (unsigned long long)S.ref_copy[p], (unsigned long long)S.ref_p53[p], (unsigned long long)S.ref_small[p]);
        sink(b);
    }
    snprintf(b, sizeof b, "NSKIN ne_skin=%d: scalar groups by cause flag %llu nan %llu order %llu; ops refused overlap %llu rmode %llu; verify ok %llu bad %llu (poison %llu)",
             sa2v_nskin, (unsigned long long)S.why_flag, (unsigned long long)S.why_nan, (unsigned long long)S.why_order, (unsigned long long)S.ref_overlap,
             (unsigned long long)S.ref_rmode, (unsigned long long)S.v_ok, (unsigned long long)S.v_bad, (unsigned long long)S.v_poison);
    sink(b);
    if (sa2v_nskin_prof) for (int a = 0; a < 2; a++) {
        const double fr = S.frames[a] ? (double)S.frames[a] : 1.0;
        snprintf(b, sizeof b, "NSKIN prof arm %d (frames %llu): main %.3f ms/frame (%.1f ops, %.0f entries), shadow %.3f ms/frame (%.1f ops, %.0f entries)", a,
                 (unsigned long long)S.frames[a], S.prof_ns[a][0] / fr / 1e6, S.prof_ops[a][0] / fr, S.prof_ent[a][0] / fr,
                 S.prof_ns[a][2] / fr / 1e6, S.prof_ops[a][2] / fr, S.prof_ent[a][2] / fr);
        sink(b);
    }
}
#if !defined(__arm__)
static void ns_host_line(const char *l) { fprintf(stderr, "%s\n", l); }
static void ns_host_exit(void) { sa2v_nskin_dump(ns_host_line); }
#endif
