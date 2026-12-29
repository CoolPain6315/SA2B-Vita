/* x87 fenv hooks the lifted code calls (host versions: research/OpenSA2/tools/s7/f80_shims.c), done on the VFP's FPSCR.
 * x86 exception bits: invalid 1, denormal 2, zero-divide 4, overflow 8, underflow 16, precision 32.
 * VFP cumulative bits: IOC 0, DZC 1, OFC 2, UFC 3, IXC 4. */
#include <fenv.h>
#include <stdint.h>
static inline uint32_t rd(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void wr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
static uint32_t to_vfp(int x) { return (x & 1 ? 1u : 0) | (x & 4 ? 2u : 0) | (x & 8 ? 4u : 0) | (x & 16 ? 8u : 0) | (x & 32 ? 16u : 0); }
static int from_vfp(uint32_t v) { return (v & 1 ? 1 : 0) | (v & 2 ? 4 : 0) | (v & 4 ? 8 : 0) | (v & 8 ? 16 : 0) | (v & 16 ? 32 : 0); }
int sa2_x87_fesetround(int x86) {
    switch (x86) {
    case 0x000: return fesetround(FE_TONEAREST);
    case 0x400: return fesetround(FE_DOWNWARD);
    case 0x800: return fesetround(FE_UPWARD);
    case 0xC00: return fesetround(FE_TOWARDZERO);
    default: return -1;
    }
}
int sa2_x87_fegetround(void) { switch (rd() >> 22 & 3) { case 1: return 0x800; case 2: return 0x400; case 3: return 0xC00; default: return 0; } }
/* r24x3 (runtime/native/sa2v_r24x.h): the fast exact PC24 rounding keeps the FPSCR's IOC / OFC / UFC / IDC bits clear while its
 * segments run and holds the bits it moved out in this shadow (folded back into the FPSCR before a thread handoff); the guest's
 * view of its sticky x87 flags is FPSCR | shadow, and a clear clears both. (Weak: one object with the header's definition.) */
__attribute__((weak)) uint32_t sa2v_r24x_shadow;
extern int sa2v_r24x_is_own_thread(void) __attribute__((weak));   /* own-core threads never see the baton thread's shadow (sa2v_r24x.h) */
#define R24X_SH() ((sa2v_r24x_is_own_thread && sa2v_r24x_is_own_thread()) ? 0u : sa2v_r24x_shadow)
int sa2_x87_fetestexcept(int x86) { return from_vfp((rd() | R24X_SH()) & to_vfp(x86)); }
int sa2_x87_feraiseexcept(int x86) { wr(rd() | to_vfp(x86)); return 0; }
int sa2_x87_feclearexcept(int x86) { if (!(sa2v_r24x_is_own_thread && sa2v_r24x_is_own_thread())) sa2v_r24x_shadow &= ~to_vfp(x86); wr(rd() & ~to_vfp(x86)); return 0; }

/* sa2_df80_* the double mode's non-inline shims (copied unchanged in logic from research/OpenSA2/tools/s8/f80_shims_double.c,
 * GPL-3.0-only; the host RC comes from the FPSCR). */
#include <math.h>
static unsigned host_rc(void) { switch (rd() >> 22 & 3) { case 1: return 2; case 2: return 1; case 3: return 3; default: return 0; } }
static double d_rint_rc(double v, unsigned rc) {
    if (!(fabs(v) < 4503599627370496.0)) return v;
    const double t = trunc(v), frac = v - t;
    double r = t;
    if (frac != 0) {
        switch (rc) {
        case 0: { const double af = fabs(frac); if (af > 0.5 || (af == 0.5 && ((int64_t)t & 1))) r = v < 0 ? t - 1 : t + 1; break; }
        case 1: if (frac < 0) r = t - 1; break;
        case 2: if (frac > 0) r = t + 1; break;
        default: break;
        }
    }
    return r == 0 ? copysign(0.0, v) : r;
}
static int64_t d_to_int(double r, double lo, double hi, int64_t indefinite) { if (!(r >= lo && r < hi)) return indefinite; return (int64_t)r; }
int16_t sa2_df80_to_i16(double v) { return (int16_t)d_to_int(d_rint_rc(v, 3), -32768.0, 32768.0, INT16_MIN); }
int32_t sa2_df80_to_i32(double v) { return (int32_t)d_to_int(d_rint_rc(v, 3), -2147483648.0, 2147483648.0, INT32_MIN); }
int64_t sa2_df80_to_i64(double v) { return d_to_int(d_rint_rc(v, 3), -9223372036854775808.0, 9223372036854775808.0, INT64_MIN); }
double sa2_df80_rint(double v) { return d_rint_rc(v, host_rc()); }
double sa2_df80_trunc(double v) { return d_rint_rc(v, 3); }
double sa2_df80_fmod(double x, double y) { return fmod(x, y); }
double sa2_df80_remainder(double x, double y) { return remainder(x, y); }
double sa2_df80_exp2(double x) { const int m = fegetround(); if (m != FE_TONEAREST) fesetround(FE_TONEAREST); const double r = exp2(x); if (m != FE_TONEAREST) fesetround(m); return r; }
