/* _ftol 0x8287C0 at the body's call sites (x in ST0, popped): with [__sse2_available] (0x1D19BA4) set, the CRT's path is
 * EAX = CVTTSD2SI(x) (0x80000000 for NaN / out of range), ECX / EDX / the rest of the x87 stack unchanged, only dead stack below
 * ESP written (sa2v_native_misc.c sub_8287c0, the exact native): done inline. Otherwise the guest call. gen.sh rewrites every
 * `CALL(sub_8287c0, 0x8287c0u, RET, 1, 0)` of the generated body to TN_FTOL. */
#define TNC(c) ((c)++)   /* the TICKNAT counters: always on (one increment per call; proves on the Vita that the natives engaged) */
uint32_t sa2v_ticknat_ftol[2];   /* inline, called */
#define TN_FTOL(va, ret, d0, d1) do { \
        if (__builtin_expect(rd32(g + 0x01D19BA4u) != 0, 1)) { \
            const double x_ = x[0]; eax = (x_ > -2147483649.0 && x_ < 2147483648.0) ? (uint32_t)(int32_t)x_ : 0x80000000u; \
            TNC(sa2v_ticknat_ftol[0]); \
        } else { TNC(sa2v_ticknat_ftol[1]); CALL(sub_8287c0, va, ret, d0, d1); } \
    } while (0)
/* 0x4DA7A0's call of 0x4DA730 (sound + effect spawn): a side effect that must not run twice, so verify does not rerun such a call */
static int tn_impure;
#define TN_IMPURE() (tn_impure = 1)
