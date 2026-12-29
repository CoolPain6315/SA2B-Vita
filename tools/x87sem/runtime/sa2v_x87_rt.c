/* Runtime support for the sa2v x87 semantics (linked into the Vita build and the host tests). */
#include <float.h>

/* PC24 rounding for a value outside float's normal range, keeping the x87's wide exponent: scale by exact powers
 * of two into range, round to float under the current rounding mode (the runtime keeps it equal to the guest
 * CW's RC), scale back. Only reached for |v| < 2^-125 or |v| >= 2^126. */
#ifdef SA2V_PC24_COUNT   /* host census builds: every slow-path call, counted functions or not (sa2v_pc24_count.c) */
unsigned long long sa2v_cnt_wide_all;
#define WIDE_COUNT() (sa2v_cnt_wide_all++)
#else
#define WIDE_COUNT() ((void)0)
#endif
double __sa2v_round24_wide(double v) {
    WIDE_COUNT();
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;            /* NaN, infinity, zero */
    double scale = 1;
    /* At most 8 steps either way cover the whole double range; the bound also guarantees termination if the
     * host FPU flushes subnormals to zero (then a tiny value is already zero to it and is returned as is). */
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;   /* flushed or out of reach: leave unrounded */
    return (double)(float)v * scale;
}

/* SA2V_PC24_CHECK=fast builds (tools/vita_ir_cleanup.py): translated code rounds PC24 results with the plain float
 * conversion / native float ops, which differ from the x87's wide-exponent rounding only when a conversion or op
 * overflows or underflows inexactly, and that raises the VFP's cumulative OFC / UFC flag (D-004 evidence). Poll once
 * per frame from the game thread: returns the OFC|UFC bits seen since the last poll (bit 2 = OFC, bit 3 = UFC) and
 * clears them, so a frame-level log can tell whether the fast rounding ever deviated. Host: the same via fenv. */
#if defined(__arm__)
unsigned sa2v_pc24_flags_poll(void) {
    unsigned f;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(f));
    unsigned hit = f & 0xCu;
    if (hit) __asm__ volatile("vmsr fpscr, %0" : : "r"(f & ~0xCu));
    return hit;
}
#else
#include <fenv.h>
unsigned sa2v_pc24_flags_poll(void) {
    int e = fetestexcept(FE_OVERFLOW | FE_UNDERFLOW);
    unsigned hit = (e & FE_OVERFLOW ? 4u : 0u) | (e & FE_UNDERFLOW ? 8u : 0u);
    if (e) feclearexcept(FE_OVERFLOW | FE_UNDERFLOW);
    return hit;
}
#endif
