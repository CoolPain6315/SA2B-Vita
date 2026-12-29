/* The double-mode x87 math shims that poc/difftest-vita-batch/src/fenv_shims.c does not have (same logic as
 * research/OpenSA2/tools/s8/f80_shims_double.c D1/D2: call libm with the rounding mode forced to nearest). */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
static inline double d_call1(double (*fn)(double), double a) {
#if defined(__arm__)
    uint32_t fpscr;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
    if (__builtin_expect((fpscr & 0x00C00000u) == 0u, 1)) return fn(a);
    const uint32_t near = fpscr & ~0x00C00000u;
    __asm__ volatile("vmsr fpscr, %0" :: "r"(near) : "memory");
    const double r = fn(a);
    __asm__ volatile("vmsr fpscr, %0" :: "r"(fpscr) : "memory");
    return r;
#else
    const int mode = fegetround();
    if (mode != FE_TONEAREST) fesetround(FE_TONEAREST);
    const double r = fn(a);
    if (mode != FE_TONEAREST) fesetround(mode);
    return r;
#endif
}
static inline double d_call2(double (*fn)(double, double), double a, double b) {
#if defined(__arm__)
    uint32_t fpscr;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
    if (__builtin_expect((fpscr & 0x00C00000u) == 0u, 1)) return fn(a, b);
    const uint32_t near = fpscr & ~0x00C00000u;
    __asm__ volatile("vmsr fpscr, %0" :: "r"(near) : "memory");
    const double r = fn(a, b);
    __asm__ volatile("vmsr fpscr, %0" :: "r"(fpscr) : "memory");
    return r;
#else
    const int mode = fegetround();
    if (mode != FE_TONEAREST) fesetround(FE_TONEAREST);
    const double r = fn(a, b);
    if (mode != FE_TONEAREST) fesetround(mode);
    return r;
#endif
}
#define D1(name, fn) double sa2_df80_##name(double x) { return d_call1(fn, x); }
#define D2(name, fn) double sa2_df80_##name(double x, double y) { return d_call2(fn, x, y); }
D1(sin, sin) D1(cos, cos) D1(tan, tan) D1(atan, atan) D2(atan2, atan2) D1(log2, log2) D1(exp, exp) D1(log, log)
D1(log10, log10) D2(pow, pow) D1(asin, asin) D1(acos, acos)

