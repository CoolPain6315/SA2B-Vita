/* sa2v_skelnat.c: P4-A "native skeleton walk" (Phase 4 helper 2026-10-28, docs/PHASE4_CENSUS.md 6.1, work/phase4/RESULT.md).
 *
 * guest 0x782420, the Ninja object tree walk (cdecl, node list at [E+4], plain `ret`; called by 0x780870 and the other
 * motion draw entries, recursive per child list). Per node of a sibling list: push the matrix stack (48-byte copy of
 * [0x1A557FC] to +30h unless that passes [0x2670588]), the node matrix 0x781A20 (motion keys 0x781B10 through the
 * sampling context [0x25EFE54] -> samplers 0x7827F0 / 0x782890 -> interpolators 0x42DDF0 / 0x42DF60 with the key search
 * 0x42C2C0; then njTranslate 0x427470, the rotations 0x427680 / 0x4275B0 / 0x4274E0 (order by node flag 20h, njSin /
 * njCos tables), and the scale 0x427750 = njMultiMatrix 0x426E40 by diag(sx, sy, sz)), the node callback [0x1A55834],
 * the chunk draw [0x1D19C0C] (model at +4 unless flag 8), the child list (+2Ch), pop (floor [0x267053C]), next sibling
 * (+30h). On the Vita each node cost 14.9 us (census 3, item 1), mostly the ~8 guest calls of the node matrix.
 *
 * Here: the walk in C with the guest's registers in C variables (written to the state only around the two remaining
 * guest calls per node, the callback and the draw, and the child list's recursion is a C call); the node matrix of the
 * common case computed inline ("fast path"):
 *   - node flag 40h (no motion): node position / angles / scale; or the sampling context with samplers 0x7827F0
 *     (interpolator 0x42DDF0 at ctx+24h) or 0x405220 for position and scale, 0x782890 (interpolator 0x42DF60 at ctx+28h)
 *     or 0x405220 for the angles; rotation order 0 or 1 (not the quaternion order 2); [0x1A557FC] nonzero; the SSE2 flag
 *     [0x1D19BA4] set (the CRT's _ftol 0x8287C0 then truncates without touching ECX/EDX); the x87 at PC24.
 *   - anything else: the guest's 0x781A20 is called for that node with the registers and stack the guest has there.
 * Exactness of the fast path: every arithmetic step is the translated code's (PC24: the double result rounded to 24 bits,
 * r24) in the same order. Float + - * of two floats rounded once to float equals r24 of the double result unless the
 * float result overflows or underflows inexactly; the mixed integer steps (key frame, angle sums) compute the same double
 * and convert it to float, equal to r24 under the same condition. Those cases raise the FP unit's sticky overflow /
 * underflow flags (Vita FPSCR OFC/UFC, plus IDC in case flush-to-zero is ever on; host MXCSR OE/UE/DE): the flags are
 * cleared before a node's math and read after it; if one is raised the node's results are discarded (nothing was
 * written yet) and the guest's 0x781A20 runs instead (the deform_nat method, sa2v_deformnat.c). The whole FP status
 * register is then put back as it was before the node's math (the translated code emulates the x87 exception flags on the
 * host's: _CIsqrt's helper 0x8290BD tests them, so flags this code raised must not leak; the difftest found it). No FMA: the file must be
 * compiled with -ffp-contract=off (global in poc/sa2v-vita/CMakeLists.txt; GCC ignores the pragma below).
 * Guest-visible results of the fast path = those of 0x781A20: the 12 matrix floats, the context fields +0, +0Ch, +10h,
 * +1Ch (not for flag 40h), EAX = W - 7Ch, ECX = W - 80h, EDX = matrix + 30h (W = ESP at the call), the other registers
 * and x87 TOP unchanged. Not reproduced (dead, as in the other natives): the stack below ESP that 0x781A20 and its
 * callees leave (frames, saved registers, return addresses), the x87 slot contents, FOP/FIP / tag word / condition
 * codes, integer flags, the translated code's preemption checks. sNaN copies (FLD/FSTP) keep their bits, as the current
 * translator does (sa2v_native_misc.c fcopy note); game data holds no signalling NaNs.
 * The walk itself (push / pop, the guest calls, child recursion, the epilogue's pops from the guest stack) follows the
 * guest instruction by instruction, including the frame it writes (saved EBP / ECX slot / EBX / ESI / EDI, arguments,
 * return addresses) and every register at each guest call and at the return.
 *
 * Key: run.cfg skel_nat= (host env SA2V_SKEL_NAT), default 0 = the translated 0x782420 (linked renamed tsx_782420:
 * Vita arm-vita-eabi-objcopy --redefine-sym sub_782420=tsx_782420; host same-length Mach-O string patch), one load and
 * a branch per call. 1 = this native. Proven by tools/x87sem/difftest/skel_native_diff.sh (whole walks vs the translated
 * code, recording fakes for the callback and the draw) and, in the game, SA2V_SKEL_CHECK=1 (host research builds: every
 * fast-path node is also run through the guest's 0x781A20 and compared).
 * Host research build (tools/chunkdraw/build.sh): sa2v_chunkdraw.c's own sub_782420 wrapper calls skn_782420 (compile it
 * with -Dcdx_782420=skn_782420); here SKN_NO_SUB leaves sub_782420 to it. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#ifndef NCOUNT
#if defined(__arm__) && !defined(SA2V_NATIVE_COUNTERS)
#define NCOUNT(c) ((void)0)
#else
#define NCOUNT(c) ((c)++)
#endif
#endif
#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_EBX VITA_EBX
#  define N_EBP VITA_EBP
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_EBP HOST_EBP
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#endif
#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
typedef uint16_t __attribute__((may_alias, aligned(1))) u16u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline uint32_t rd16(const u8 *p) { return *(const u16u *)p; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline float ldf_u(const u8 *p) { float v; memcpy(&v, p, 4); return v; }
static inline void stf(u8 *p, float v) { *(f32a *)p = v; }
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
void *__remill_function_call(void *, uint32_t, void *);
gfn sub_781a20, tsx_782420, sub_42d500, sub_42e660, sub_42d650;
int sa2v_n2_42d500_vonly(void *state, void *memory, uint32_t model) __attribute__((weak));
int sa2v_n2_42d500_fast(void *state, void *memory, uint32_t model, uint32_t *out_ecx, uint32_t *out_edx) __attribute__((weak));
static inline gfn *skn_dfn(uint32_t dfn) {
    if (dfn == 0x0042D500u) return sub_42d500;
    if (dfn == 0x0042E660u) return sub_42e660;
    if (dfn == 0x0042D650u) return sub_42d650;
    return NULL;
}
#ifdef SA2V_SKEL_SHAPE
gfn sub_783990, tsx_784890, sub_782610, sub_7856a0, tsx_782380, tsx_784e70, sub_42d790;
#if defined(__arm__)
extern void *__real_sub_780920(void *, uint32_t, void *);
extern void *__real_sub_7a4a20(void *, uint32_t, void *);
#endif
#endif

/* the FP unit's sticky flags that make a float result differ from r24 (see above) */
#if defined(__arm__)
#define SKN_FMASK 0x8Cu   /* FPSCR IDC (7), UFC (3), OFC (2) */
static inline uint32_t skn_csr(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void skn_setcsr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
#else
#include <xmmintrin.h>
#define SKN_FMASK 0x1Au   /* MXCSR UE (4), OE (3), DE (1) */
static inline uint32_t skn_csr(void) { __asm__ volatile("" ::: "memory"); const uint32_t f = _mm_getcsr(); __asm__ volatile("" ::: "memory"); return f; }
static inline void skn_setcsr(uint32_t f) { __asm__ volatile("" ::: "memory"); _mm_setcsr(f); __asm__ volatile("" ::: "memory"); }
#endif

int sa2v_skel_nat;          /* run.cfg skel_nat= (main.c) / host env SA2V_SKEL_NAT */
/* run.cfg skel_pf= (host env SA2V_SKEL_PF), default 0 (ce60-chunk780 2026-12-05): cache hints only, no value changes.
 *   bit 1: at the start of a node's motion channels, prefetch every 32-byte line of the key arrays its pos / angle / scale
 *          channels will binary-search (n x 10h bytes each, capped at 2 KB per channel), so the search's dependent loads find
 *          the lines in flight instead of missing one after the other.
 *   bit 2: prefetch the next sibling's and the first child's node structs (+0 .. +33h) before this node's matrix.
 * Why: host (WJ / CE, rdtsc) the walk's own code is ~250 cycles per node, the Vita's 0x782420 marker is ~2.6 us per node (DSAMP
 * RH 0.32 ms/frame, 2 walks of 62): far above the usual host->Vita ratio; HYPOTHESIS: cold key arrays (read once per frame
 * after the display pass has flushed the caches). PLD never faults and changes no data, so every value is the bit-0 one. */
int sa2v_skel_pf;
#ifndef SKN_MUTANT
#define SKN_MUTANT 0        /* difftest self-check only: 1 = translate association changed, 2 = no FP-flag fallback, 3 = pop floor ignored, 4 = rotation order 1 taken as 0 */
#endif
/* host statistics / research (SA2V_SKEL_STATS): nodes by path */
uint64_t sa2v_skel_cnt[8];  /* 0 fast, 1 fast flag-40h, 2 guest: not covered, 3 guest: FP flag, 4 walks, 5 native walks, 6 check mismatches, 7 checked */
#if !defined(__arm__)
static int skn_check;       /* SA2V_SKEL_CHECK=1: every fast node also run through the guest's 0x781A20 and compared */
static uint32_t skn_why[16];
#define WHY(n) (skn_why[(n) & 15]++)
#else
#define WHY(n) ((void)0)
#endif

/* ---- njSin / njCos (guest 0x42AAB0 / 0x42AC30, sa2v_native_trig.h) without the guest frame writes: the value only */
static __attribute__((noinline, cold)) double skn_r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static inline float skn_lerp(float a, float d, uint32_t fr) {   /* a + (b - a) * frac/16 at PC24 (trig_lerp) */
    const float w = (float)fr * 0.0625f;
    const double p = (double)d * w, m = p < 0 ? -p : p;
    const float pf = (m >= 0x1p-125 || m == 0) ? (float)p : (float)skn_r24_wide(p);
    return pf + a;
}
static inline float skn_quiet(float f) {
    uint32_t b; memcpy(&b, &f, 4);
    if ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu)) b |= 0x00400000u;
    memcpy(&f, &b, 4); return f;
}
static inline void skn_sincos_l(const u8 *g, uint32_t ang, float *osn, float *ocs, int lean) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float sa, sb, ca, cb;
    switch (q) {
    case 0x000:
        sa = ldf(g + 0x008ACF88u + 4 * idx); sb = fr ? ldf(g + 0x008ACF8Cu + 4 * idx) : 0;
        ca = ldf(g + 0x008ADF88u - 4 * idx); cb = fr ? ldf(g + 0x008ADF84u - 4 * idx) : 0;
        break;
    case 0x400:
        sa = ldf(g + 0x008AEF88u - 4 * idx); sb = fr ? ldf(g + 0x008AEF84u - 4 * idx) : 0;
        ca = -ldf(g + 0x008ABF88u + 4 * idx); cb = fr ? -ldf(g + 0x008ABF8Cu + 4 * idx) : 0;
        break;
    case 0x800:
        sa = -ldf(g + 0x008AAF88u + 4 * idx); sb = fr ? -ldf(g + 0x008AAF8Cu + 4 * idx) : 0;
        ca = -ldf(g + 0x008AFF88u - 4 * idx); cb = fr ? -ldf(g + 0x008AFF84u - 4 * idx) : 0;
        break;
    default:
        sa = -ldf(g + 0x008B0F88u - 4 * idx); sb = fr ? -ldf(g + 0x008B0F84u - 4 * idx) : 0;
        ca = ldf(g + 0x008A9F88u + 4 * idx); cb = fr ? ldf(g + 0x008A9F8Cu + 4 * idx) : 0;
        break;
    }
    if (__builtin_expect(lean, 1)) {
        if (fr) { const float w = (float)fr * 0.0625f; *osn = (sb - sa) * w + sa; *ocs = (cb - ca) * w + ca; }
        else { *osn = sa; *ocs = ca; }
        return;
    }
    *osn = skn_quiet(fr ? skn_lerp(sa, sb - sa, fr) : sa);
    *ocs = skn_quiet(fr ? skn_lerp(ca, cb - ca, fr) : ca);
}

/* ---- guest 0x42C2C0, the key search (stride 10h here): lo / hi key addresses and the fraction (float) */
static struct { uint32_t keys, n, lo; } skn_kh[128];
static inline float skn_keys(const u8 *g, uint32_t keys, uint32_t n, float t, uint32_t *plo, uint32_t *phi) {
    uint32_t lo = 0, hi = n;
    if (n > 1) {
        uint32_t ti;   /* FISTP with RC = truncate, the low dword (0 for NaN / out of range: the indefinite integer) */
        if (t > -1.0f && t < 4294967296.0f) ti = t > 0 ? (uint32_t)t : 0u;
        else ti = (t >= -0x1p63f && t < 0x1p63f) ? (uint32_t)(uint64_t)(int64_t)t : 0u;
        const unsigned sl = ((keys >> 4) * 2654435761u) >> 25;
        uint32_t hlo = skn_kh[sl].lo;
        if (skn_kh[sl].keys == keys && skn_kh[sl].n == n && hlo < n) {
            const uint32_t k0 = rd32(g + (uint32_t)(keys + hlo * 0x10u));
            if (ti >= k0 && (hlo + 1u == n || ti < rd32(g + (uint32_t)(keys + (hlo + 1u) * 0x10u)))) {
                lo = hlo; hi = lo + 1u;
            } else if (hlo + 1u < n && ti >= rd32(g + (uint32_t)(keys + (hlo + 1u) * 0x10u)) &&
                       (hlo + 2u == n || ti < rd32(g + (uint32_t)(keys + (hlo + 2u) * 0x10u)))) {
                lo = hlo + 1u; hi = lo + 1u;
                skn_kh[sl].lo = lo;
            }
        }
        if (hi - lo > 1) {
            do {
                const uint32_t mid = (hi + lo) >> 1;
                if (ti >= rd32(g + (uint32_t)(keys + mid * 0x10u))) lo = mid; else hi = mid;
            } while (hi - lo > 1);
            skn_kh[sl].keys = keys; skn_kh[sl].n = n; skn_kh[sl].lo = lo;
        }
    }
    *plo = keys + lo * 0x10u;
    *phi = lo < n - 1 ? keys + (lo + 1) * 0x10u : keys;
    const uint32_t key0 = rd32(g + *plo), span = rd32(g + *phi) - key0;
    if (__builtin_expect((int32_t)key0 >= 0 && (int32_t)span > 0 && key0 < 0x1000000u, 1)) {
        const float fk0 = (float)(int32_t)key0;
        if (t == fk0) return 0.0f;
        if (span == 1u) return t - fk0;
        return (t - fk0) / (float)(int32_t)span;
    }
    double k = (double)(int32_t)key0;
    if ((int32_t)key0 < 0) k = (double)(float)(k + (double)ldf(g + 0x00904DF8u));   /* fadd dword [0x904DF8] (2^32), r24 */
    const float r = (float)((double)t - k);
    if ((int32_t)span > 0) return (float)((double)r / (double)(int32_t)span);
    return r;
}

/* one node's motion values and matrix (the fast path of 0x781A20); 0 = done (committed), 1 = not covered / FP flag
 * (nothing written: the caller runs the guest's 0x781A20) */
typedef struct { u8 *s, *g; uint32_t eax, ecx, edx, ebx, esi, edi, ebp, esp; } skn_k;
static inline int skn_chan_vec(const u8 *g, uint32_t ctx, uint32_t *idx, float out[3]) {   /* 0x7827F0 -> 0x42DDF0 (3D) / 0x42DE70 (2D+0) */
    const uint32_t i = *idx, keys = rd32(g + (uint32_t)(rd32(g + (uint32_t)(ctx + 0x0C)) + 4 * i));
    *idx = i + 1;
    if (!keys) return 0;
    const uint32_t fn = rd32(g + (uint32_t)(ctx + 0x24));
    if (fn != 0x0042DDF0u && fn != 0x0042DE70u) return -1;
    const uint32_t n = rd32(g + (uint32_t)(rd32(g + (uint32_t)(ctx + 0x10)) + 4 * i));
    if (__builtin_expect(n == 0u || n > 0x10000u, 0)) return 0;
#if defined(__arm__)
    if (__builtin_expect(keys < 0x00400000u || keys > 0x0C000000u - n * 0x10u, 0)) return 0;
#endif
    uint32_t lo, hi;
    const float f = skn_keys(g, keys, n, ldf(g + (uint32_t)(ctx + 0x14)), &lo, &hi);
    const int nc = (fn == 0x0042DDF0u) ? 3 : 2;
    if (__builtin_expect(((lo | hi) & 3u) == 0u, 1)) {
        for (int k = 0; k < nc; k++) {
            const float a = ldf(g + (uint32_t)(lo + 4 + 4 * k)), b = ldf(g + (uint32_t)(hi + 4 + 4 * k));
            out[k] = (b - a) * f + a;
        }
    } else {
        /* Wave 33: ARMv7 vldr faults on 2-byte aligned guest keyframe arrays (e.g. Sand Ocean Eggman Walker 0x40002a) */
        for (int k = 0; k < nc; k++) {
            const float a = ldf_u(g + (uint32_t)(lo + 4 + 4 * k)), b = ldf_u(g + (uint32_t)(hi + 4 + 4 * k));
            out[k] = (b - a) * f + a;
        }
    }
    if (nc == 2) out[2] = ldf(g + 0x008AF004u);
    return 1;
}
static inline uint32_t skn_ftol(double x) { return (x > -2147483649.0 && x < 2147483648.0) ? (uint32_t)(int32_t)x : 0x80000000u; }
static inline int skn_chan_ang(const u8 *g, uint32_t ctx, uint32_t *idx, uint32_t out[3], int lean) {   /* 0x782890 -> 0x42DF60 */
    const uint32_t i = *idx, keys = rd32(g + (uint32_t)(rd32(g + (uint32_t)(ctx + 0x0C)) + 4 * i));
    *idx = i + 1;
    if (!keys) return 0;
    if (rd32(g + (uint32_t)(ctx + 0x28)) != 0x0042DF60u || rd32(g + 0x01D19BA4u) == 0) return -1;
    const uint32_t n = rd32(g + (uint32_t)(rd32(g + (uint32_t)(ctx + 0x10)) + 4 * i));
    if (__builtin_expect(n == 0u || n > 0x10000u, 0)) return 0;
#if defined(__arm__)
    if (__builtin_expect(keys < 0x00400000u || keys > 0x0C000000u - n * 0x10u, 0)) return 0;
#endif
    uint32_t lo, hi;
    const float f = skn_keys(g, keys, n, ldf(g + (uint32_t)(ctx + 0x14)), &lo, &hi);
    if (__builtin_expect(lean, 1)) {
        for (int k = 0; k < 3; k++) {
            const int32_t lo_v = (int32_t)rd32(g + (uint32_t)(lo + 4 + 4 * k));
            const int32_t d = (int16_t)(uint16_t)(rd16(g + (uint32_t)(hi + 4 + 4 * k)) - (uint16_t)lo_v);
            out[k] = (uint32_t)(lo_v + (int32_t)((float)d * f));
        }
        return 1;
    }
    for (int k = 0; k < 3; k++) {
        const int32_t d = (int16_t)(uint16_t)(rd16(g + (uint32_t)(hi + 4 + 4 * k)) - rd16(g + (uint32_t)(lo + 4 + 4 * k)));
        const float p = (float)d * f;
        const float y = (float)((double)p + (double)(int32_t)rd32(g + (uint32_t)(lo + 4 + 4 * k)));
        out[k] = skn_ftol((double)y);
    }
    return 1;
}
/* the rotations on the 3x4 matrix m (rows of 4), as 0x4274E0 (X), 0x4275B0 (Y), 0x427680 (Z) order their operations */
static inline void skn_rotx(const u8 *g, float *m, uint32_t ang, int lean) {
    float sn, cs; skn_sincos_l(g, ang, &sn, &cs, lean); const float ns = -sn;
    const float m01 = m[1], m02 = m[2], m11 = m[5], m12 = m[6], m21 = m[9], m22 = m[10];
    m[1] = m02 * sn + m01 * cs;  m[2] = m02 * cs + m01 * ns;
    m[5] = m11 * cs + m12 * sn;  m[6] = m11 * ns + m12 * cs;
    m[9] = sn * m22 + m21 * cs;  m[10] = ns * m21 + m22 * cs;
}
static inline void skn_roty(const u8 *g, float *m, uint32_t ang, int lean) {
    float sn, cs; skn_sincos_l(g, ang, &sn, &cs, lean); const float ns = -sn;
    const float m00 = m[0], m02 = m[2], m10 = m[4], m12 = m[6], m20 = m[8], m22 = m[10];
    m[0] = m00 * cs + ns * m02;  m[2] = m02 * cs + m00 * sn;
    m[4] = ns * m12 + m10 * cs;  m[6] = m10 * sn + m12 * cs;
    m[8] = ns * m22 + m20 * cs;  m[10] = sn * m20 + cs * m22;
}
static inline void skn_rotz(const u8 *g, float *m, uint32_t ang, int lean) {
    float sn, cs; skn_sincos_l(g, ang, &sn, &cs, lean); const float ns = -sn;
    const float m00 = m[0], m01 = m[1], m10 = m[4], m11 = m[5], m20 = m[8], m21 = m[9];
    m[0] = m01 * sn + m00 * cs;  m[1] = m01 * cs + m00 * ns;
    m[4] = m10 * cs + m11 * sn;  m[5] = m10 * ns + m11 * cs;
    m[8] = sn * m21 + m20 * cs;  m[9] = ns * m20 + m21 * cs;
}
/* ---- run.cfg skel_prof=1 (diagnostic, default 0): where a motion walk's time goes, per node callback pointer ([0x1A55834], one row per body/model walker): walks, nodes, the matrix part (skn_node or the guest's 0x781A20),
 * the node callback, the chunk draw, with the clock cost of the reads subtracted at print time. The ARM clock is 1 us: totals over many nodes, not single nodes. */
int sa2v_skel_prof;
#if defined(__arm__)
extern uint64_t sa2v_plat_mono_us(void);
static inline uint64_t skp_now(void) { return sa2v_plat_mono_us() * 1000u; }
#else
#include <time.h>
static inline uint64_t skp_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
#endif
typedef struct { uint32_t cb; uint64_t walks, nodes, t_walk, t_math, t_cb, t_draw, n_cb, n_draw, n_guest_math, reads; } skp_row;
static skp_row skp_rows[8]; static int skp_nrows, skp_cur = -1, skp_depth; static uint64_t skp_t0, skp_walk_reads;
static skp_row skp_total;
#define SKP_ON() __builtin_expect(sa2v_skel_prof, 0)
static int skp_find(uint32_t cb) { for (int i = 0; i < skp_nrows; i++) if (skp_rows[i].cb == cb) return i; if (skp_nrows < 8) { skp_rows[skp_nrows].cb = cb; return skp_nrows++; } return 7; }
void sa2v_skelprof_dump(void (*sink)(const char *));

#if !defined(__arm__)
/* host research SA2V_SKEL_PROBE=1: how often a node's full input (node, base matrix, motion values) repeats within one FrameCount */
#include <stdio.h>
#include <stdlib.h>
static int skn_probe = -1;
#include <x86intrin.h>
static uint64_t skt_acc[6], skt_n; static uint64_t skt_t[6];
static uint64_t skw_callee, skw_cal[3], skw_tot, skw_walks, skw_nodes;
#define SKT(i) do { if (__builtin_expect(skn_probe == 2, 0)) skt_t[i] = __rdtsc(); } while (0)
static void skt_end(void) {
    if (skn_probe != 2) return;
    for (int i = 1; i < 5; i++) skt_acc[i] += skt_t[i] - skt_t[i - 1];
    if ((++skt_n & 65535u) == 0) fprintf(stderr, "SKELTIME nodes %llu cycles/node: csr+channels %.0f translate+rot %.0f scale+csr %.0f stores %.0f\n", (unsigned long long)skt_n,
        (double)skt_acc[1] / skt_n, (double)skt_acc[2] / skt_n, (double)skt_acc[3] / skt_n, (double)skt_acc[4] / skt_n);
}
static struct { uint64_t h; float o[12]; } skp_tab[4096]; static uint32_t skp_fc = 0xFFFFFFFFu; static uint64_t skp_n, skp_hit, skp_bad, skp_mhit;
static uint64_t skp_mt[4096];
static uint64_t skp_fnv(uint64_t h, const void *p, size_t n) { const uint8_t *b = (const uint8_t *)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; } return h; }
static void skn_probe_node(const u8 *g, uint32_t node, const float *m0, const float *pos, const uint32_t *ang, const float *scl, const float *o) {
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    if (fc != skp_fc) { skp_fc = fc; memset(skp_tab, 0, sizeof skp_tab); memset(skp_mt, 0, sizeof skp_mt); }
    uint64_t hm = skp_fnv(1469598103934665603ull, &node, 4); hm = skp_fnv(hm, pos, 12); hm = skp_fnv(hm, ang, 12); hm = skp_fnv(hm, scl, 12);
    const uint64_t h = skp_fnv(hm, m0, 48) | 1;
    skp_n++;
    unsigned i = (unsigned)(h % 4096u);
    if (skp_tab[i].h == h) { skp_hit++; if (memcmp(skp_tab[i].o, o, 48)) skp_bad++; } else { skp_tab[i].h = h; memcpy(skp_tab[i].o, o, 48); }
    unsigned j = (unsigned)((hm | 1) % 4096u);
    if (skp_mt[j] == (hm | 1)) skp_mhit++; else skp_mt[j] = hm | 1;
    if ((skp_n & 65535u) == 0) fprintf(stderr, "SKELPROBE nodes %llu full-input repeats %llu (%.1f %%, output differs %llu) motion-value repeats %llu (%.1f %%)\n",
        (unsigned long long)skp_n, (unsigned long long)skp_hit, 100.0 * skp_hit / skp_n, (unsigned long long)skp_bad, (unsigned long long)skp_mhit, 100.0 * skp_mhit / skp_n);
}
#endif
#if !defined(__arm__)
static uint64_t skn_pf_lines, skn_pf_chan;
#endif
static inline void skn_pf_keys(const u8 *g, uint32_t ctx, uint32_t i) {
    const uint32_t keys = rd32(g + (uint32_t)(rd32(g + (uint32_t)(ctx + 0x0C)) + 4 * i));
    if (!keys) return;
    uint32_t n = rd32(g + (uint32_t)(rd32(g + (uint32_t)(ctx + 0x10)) + 4 * i)) * 0x10u;
    if (n > 2048u) n = 2048u;
#if !defined(__arm__)
    skn_pf_lines += (n + 31u) / 32u; skn_pf_chan++;
#endif
    for (uint32_t o = 0; o < n; o += 32u) __builtin_prefetch(g + (uint32_t)(keys + o), 0, 0);
}
/* Wave 30A: 64-byte L1-friendly Shadow-to-Main motion channel pose cache (32 KB total).
 * Caches ONLY motion-channel outputs (pos/ang/scl) keyed on (fc, mdata_p, mdata_n, frame_bits, node, mode_tag);
 * absent channels ALWAYS read fresh from node+0x08/0x14/0x20, and ctx advancement runs identically at skn_mat_done / skn_ctx_adv. */
typedef struct {
    uint32_t fc, mdata_p, mdata_n, frame_bits, node, tag;
    float    pos[3];
    uint32_t ang[3];
    float    scl[3];
    uint32_t pad;
} skn_pce;
_Static_assert(sizeof(skn_pce) == 64, "skn_pce 1 cache line");
/* Wave 35A: 128-slot (8 KB) pose cache — fits in L1D without collisions on 54+ bone Eggman+Golem stages */
static skn_pce skn_pcache[128] __attribute__((aligned(64)));

/* Wave 34B: Whole-Walk Bone-Matrix Cache (Delta = R2 * inv(R1)) across all 4 walkers!
 * Exact algebraic identity: every bone op right-multiplies M, so M_pass2[i] = Delta * M_pass1[i].
 * Works for Shadow<->Main AND duplicate enemies at different world transforms; callbacks still run on Pass 2. */
#define SKN_WC_SLOTS 32u
#define SKN_WC_MAXB  80u
typedef struct {
    uint32_t fc, root, flags;   /* flags: bit0=is_link, bit1=valid, bit2=cb_mut */
    uint32_t mp0, mn0, fb0;
    uint32_t mp1, mn1, fb1, rate_bits;
    uint32_t fp, fr, fs, pi, ri, cb_rec;
    uint16_t nbones, pad;
    float    invR1[12];
    float    bm[SKN_WC_MAXB][12];
} skn_wce;
static skn_wce skn_wcache[SKN_WC_SLOTS] __attribute__((aligned(64)));
static uint32_t skn_wc_rr;
static struct {
    int mode; /* 0=off, 1=record, 2=replay */
    skn_wce *e;
    uint32_t bidx;
    int cb_mut;
    int node_mut;
    float delta[12];
} skn_wc;
static inline int skn_cb_is_inline(uint32_t cb) {
    return cb == 0x0071EAA0u || cb == 0x0071F5E0u || cb == 0x0072EAA0u || cb == 0x007304D0u ||
           cb == 0x007315E0u || cb == 0x00744020u || cb == 0x00747940u || cb == 0x0072E360u ||
           cb == 0x00509A00u || cb == 0x004FF7D0u;
}

static inline int skn_inv3x4(const float R[12], float inv[12]) {
    const float a00 = R[0], a01 = R[1], a02 = R[2],  tx = R[3];
    const float a10 = R[4], a11 = R[5], a12 = R[6],  ty = R[7];
    const float a20 = R[8], a21 = R[9], a22 = R[10], tz = R[11];
    const float c00 = a11 * a22 - a12 * a21;
    const float c01 = a02 * a21 - a01 * a22;
    const float c02 = a01 * a12 - a02 * a11;
    const float det = a00 * c00 + a10 * c01 + a20 * c02;
    if (!(det > 1e-4f || det < -1e-4f)) return 0;
    const float id = 1.0f / det;
    inv[0] = c00 * id; inv[1] = c01 * id; inv[2]  = c02 * id;
    inv[4] = (a12 * a20 - a10 * a22) * id;
    inv[5] = (a00 * a22 - a02 * a20) * id;
    inv[6] = (a02 * a10 - a00 * a12) * id;
    inv[8] = (a10 * a21 - a11 * a20) * id;
    inv[9] = (a01 * a20 - a00 * a21) * id;
    inv[10]= (a00 * a11 - a01 * a10) * id;
    inv[3] = -(inv[0] * tx + inv[1] * ty + inv[2]  * tz);
    inv[7] = -(inv[4] * tx + inv[5] * ty + inv[6]  * tz);
    inv[11]= -(inv[8] * tx + inv[9] * ty + inv[10] * tz);
    for (int i = 0; i < 12; i++) if (!(inv[i] > -1e18f && inv[i] < 1e18f)) return 0;
    return 1;
}
static inline void skn_mul3x4_neon(float out[12], const float A[12], const float B[12]) {
#if defined(__ARM_NEON)
    const float32x4_t b0 = vld1q_f32(B + 0);
    const float32x4_t b1 = vld1q_f32(B + 4);
    const float32x4_t b2 = vld1q_f32(B + 8);
    static const float z3[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const float32x4_t b3 = vld1q_f32(z3);
    for (int r = 0; r < 3; r++) {
        const float *ar = A + r * 4;
        float32x4_t acc = vmulq_n_f32(b0, ar[0]);
        acc = vmlaq_n_f32(acc, b1, ar[1]);
        acc = vmlaq_n_f32(acc, b2, ar[2]);
        acc = vmlaq_n_f32(acc, b3, ar[3]);
        vst1q_f32(out + r * 4, acc);
    }
#else
    for (int r = 0; r < 3; r++) {
        const float *ar = A + r * 4;
        out[r*4+0] = ar[0]*B[0] + ar[1]*B[4] + ar[2]*B[8];
        out[r*4+1] = ar[0]*B[1] + ar[1]*B[5] + ar[2]*B[9];
        out[r*4+2] = ar[0]*B[2] + ar[1]*B[6] + ar[2]*B[10];
        out[r*4+3] = ar[0]*B[3] + ar[1]*B[7] + ar[2]*B[11] + ar[3];
    }
#endif
}
static inline void skn_wc_begin(const u8 *g, uint32_t root, int is_link, uint32_t cb_cur) {
    skn_wc.mode = 0; skn_wc.e = NULL; skn_wc.bidx = 0u; skn_wc.cb_mut = 0; skn_wc.node_mut = 0;
    if (root == 0x00AFADC8u) return;   /* Wave 66D: MH seagulls have continuous per-bird anim_frame (0% hit rate, avoid skn_inv3x4 + Sonic/E_KUMI eviction) */
    extern int sa2v_r24x __attribute__((weak));
    if (!(&sa2v_r24x && sa2v_r24x >= 1)) return;
    if (ldf(g + 0x008AF004u) != 0.0f) return;
    const uint32_t M = rd32(g + 0x01A557FCu);
    if (!M) return;
    const uint32_t ctx0 = is_link ? 0x025EFEA0u : rd32(g + 0x025EFE54u);
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    const uint32_t mp0 = rd32(g + ctx0 + 0x0Cu), mn0 = rd32(g + ctx0 + 0x10u), fb0 = rd32(g + ctx0 + 0x14u);
    const uint32_t fp = rd32(g + ctx0 + 0x30u), fr = rd32(g + ctx0 + 0x34u), fs = rd32(g + ctx0 + 0x38u);
    const uint32_t pi = rd32(g + ctx0 + 0x24u), ri = rd32(g + ctx0 + 0x28u);
    uint32_t mp1 = 0u, mn1 = 0u, fb1 = 0u, rate_bits = 0u;
    if (is_link) {
        mp1 = rd32(g + 0x025EFE60u + 0x0Cu); mn1 = rd32(g + 0x025EFE60u + 0x10u);
        fb1 = rd32(g + 0x025EFE60u + 0x14u); rate_bits = rd32(g + 0x01D19BFCu);
    }
    const uint32_t R2_ok = 1u; (void)R2_ok;
    float R2[12]; memcpy(R2, g + M, 48u);
    for (unsigned i = 0; i < SKN_WC_SLOTS; i++) {
        skn_wce *e = &skn_wcache[i];
        if ((e->flags & 2u) && e->fc == fc && e->root == root && (e->flags & 1u) == (uint32_t)is_link &&
            e->mp0 == mp0 && e->mn0 == mn0 && e->fb0 == fb0 &&
            e->fp == fp && e->fr == fr && e->fs == fs && e->pi == pi && e->ri == ri &&
            (!is_link || (e->mp1 == mp1 && e->mn1 == mn1 && e->fb1 == fb1 && e->rate_bits == rate_bits)) &&
            (e->cb_rec == cb_cur || (cb_cur == 0u && !(e->flags & 4u)) || (e->cb_rec == 0u && skn_cb_is_inline(cb_cur)))) {
            skn_mul3x4_neon(skn_wc.delta, R2, e->invR1);
            skn_wc.e = e; skn_wc.mode = 2; skn_wc.bidx = 0u;
            return;
        }
    }
    float invR1[12];
    if (!skn_inv3x4(R2, invR1)) return;
    skn_wce *e = &skn_wcache[(skn_wc_rr++) & (SKN_WC_SLOTS - 1u)];
    e->flags = (uint32_t)is_link; /* not valid yet */
    e->fc = fc; e->root = root;
    e->mp0 = mp0; e->mn0 = mn0; e->fb0 = fb0;
    e->mp1 = mp1; e->mn1 = mn1; e->fb1 = fb1; e->rate_bits = rate_bits;
    e->fp = fp; e->fr = fr; e->fs = fs; e->pi = pi; e->ri = ri; e->cb_rec = cb_cur;
    e->nbones = 0u;
    memcpy(e->invR1, invR1, 48u);
    skn_wc.e = e; skn_wc.mode = 1; skn_wc.bidx = 0u;
}
static inline void skn_wc_end(void) {
    if (skn_wc.mode == 1 && skn_wc.e && skn_wc.bidx > 0u && skn_wc.bidx <= SKN_WC_MAXB) {
        skn_wc.e->nbones = (uint16_t)skn_wc.bidx;
        skn_wc.e->flags |= 2u | (skn_wc.cb_mut ? 4u : 0u);
    }
    skn_wc.mode = 0; skn_wc.e = NULL;
}
static inline int skn_wc_step(u8 *g, uint32_t node, int is_link) {
    if (skn_wc.mode == 2) {
        const uint32_t idx = skn_wc.bidx;
        if (__builtin_expect(idx < skn_wc.e->nbones, 1)) {
            const uint32_t M = rd32(g + 0x01A557FCu);
            if (__builtin_expect(M != 0u, 1)) {
                skn_mul3x4_neon((float *)(void *)(g + M), skn_wc.delta, skn_wc.e->bm[idx]);
                const uint32_t fl = rd32(g + node);
                if (is_link) {
                    wr32(g + 0x025EFE54u, 0x025EFE60u);
                    if (!(fl & 0x40u)) {
                        const uint32_t b1 = rd32(g + 0x025EFEA0u) + rd32(g + 0x025EFEA8u);
                        wr32(g + 0x025EFEA0u, b1); wr32(g + 0x025EFEACu, b1); wr32(g + 0x025EFEB0u, b1 + rd32(g + 0x025EFEA4u)); wr32(g + 0x025EFEBCu, 0u);
                        const uint32_t b2 = rd32(g + 0x025EFE60u) + rd32(g + 0x025EFE68u);
                        wr32(g + 0x025EFE60u, b2); wr32(g + 0x025EFE6Cu, b2); wr32(g + 0x025EFE70u, b2 + rd32(g + 0x025EFE64u)); wr32(g + 0x025EFE7Cu, 0u);
                    }
                } else if (!(fl & 0x40u)) {
                    const uint32_t ctx = rd32(g + 0x025EFE54u);
                    const uint32_t b = rd32(g + ctx) + rd32(g + ctx + 8u);
                    wr32(g + ctx, b); wr32(g + ctx + 0x0Cu, b); wr32(g + ctx + 0x10u, b + rd32(g + ctx + 4u)); wr32(g + ctx + 0x1Cu, 0u);
                }
                skn_wc.bidx = idx + 1u;
                return 1;
            }
        }
        skn_wc.mode = 0;
    }
    return 0;
}
static inline void skn_wc_record(const u8 *g) {
    if (skn_wc.mode == 1) {
        if (skn_wc.bidx < SKN_WC_MAXB) {
            const uint32_t M = rd32(g + 0x01A557FCu);
            if (M) { memcpy(skn_wc.e->bm[skn_wc.bidx++], g + M, 48u); return; }
        }
        skn_wc.mode = 0;
    }
}

static __attribute__((noinline, hot)) int skn_sample_motion_cached(
    const u8 *g, uint32_t node, uint32_t ctx, uint32_t fl, int lean,
    float pos[3], uint32_t ang[3], float scl[3])
{
    uint32_t cidx = rd32(g + (uint32_t)(ctx + 0x1Cu));
    const uint32_t fp = rd32(g + (uint32_t)(ctx + 0x30u));
    const uint32_t fr = rd32(g + (uint32_t)(ctx + 0x34u));
    const uint32_t fs = rd32(g + (uint32_t)(ctx + 0x38u));
    const int fp_v = (fp == 0x007827F0u), fr_a = (fr == 0x00782890u), fs_v = (fs == 0x007827F0u);
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    uint32_t mp = 0u, mn = 0u, fb = 0u, key_tag = 0u;
    skn_pce *ce = NULL;
    {
        /* Wave 33: 512-slot (32 KB) all-pass pose cache (serves shadow->main AND duplicate enemy skeletons e.g. 2x Chaos) */
        const uint32_t pi = (fp_v || fs_v) ? rd32(g + (uint32_t)(ctx + 0x24u)) : 0x0042DDF0u;
        const uint32_t ri = fr_a ? rd32(g + (uint32_t)(ctx + 0x28u)) : 0x0042DF60u;
        const int can_cache = (cidx < 256u) &&
            (fp_v || fp == 0x00405220u) && (fr_a || fr == 0x00405220u) && (fs_v || fs == 0x00405220u) &&
            (!(fp_v || fs_v) || pi == 0x0042DDF0u || (pi == 0x0042DE70u && rd32(g + 0x008AF004u) == 0u)) &&
            (!fr_a || (ri == 0x0042DF60u && rd32(g + 0x01D19BA4u) != 0u));
        if (__builtin_expect(can_cache, 1)) {
            mp = rd32(g + (uint32_t)(ctx + 0x0Cu));
            mn = rd32(g + (uint32_t)(ctx + 0x10u));
            fb = rd32(g + (uint32_t)(ctx + 0x14u));
            key_tag = 0x80000000u | (cidx & 0xFFu) | ((uint32_t)fp_v << 8) | ((uint32_t)fr_a << 9) |
                      ((uint32_t)fs_v << 10) | ((uint32_t)(pi == 0x0042DE70u) << 11) | ((uint32_t)lean << 12);
            const unsigned sl = (((mp >> 2) ^ (mn >> 2) ^ (fb >> 12) ^ (node >> 4)) * 2654435761u) >> 25;
            skn_pce *cand = &skn_pcache[sl];
            if (cand->fc == fc && cand->mdata_p == mp && cand->mdata_n == mn &&
                cand->frame_bits == fb && cand->node == node && (cand->tag & 0xFFF8FFFFu) == key_tag) {
                const uint32_t hm = (cand->tag >> 16) & 7u;
                if (hm & 1u) { pos[0] = cand->pos[0]; pos[1] = cand->pos[1]; pos[2] = cand->pos[2]; }
                else         { for (int i = 0; i < 3; i++) pos[i] = ldf(g + node + 8u + 4u * (unsigned)i); }
                if (hm & 2u) { ang[0] = cand->ang[0]; ang[1] = cand->ang[1]; ang[2] = cand->ang[2]; }
                else {
                    if (fl & 0x400u) return -5;
                    for (int i = 0; i < 3; i++) ang[i] = rd32(g + node + 0x14u + 4u * (unsigned)i);
                }
                if (hm & 4u) { scl[0] = cand->scl[0]; scl[1] = cand->scl[1]; scl[2] = cand->scl[2]; }
                else         { for (int i = 0; i < 3; i++) scl[i] = ldf(g + node + 0x20u + 4u * (unsigned)i); }
                return 0;
            }
            ce = cand;
        }
    }
    if (sa2v_skel_pf & 1) {
        uint32_t j = cidx;
        if (fp_v) skn_pf_keys(g, ctx, j++);
        if (fr_a) skn_pf_keys(g, ctx, j++);
        if (fs_v) skn_pf_keys(g, ctx, j);
    }
    int rp = 0, rr = 0, rs = 0;
    if (fp_v) rp = skn_chan_vec(g, ctx, &cidx, pos); else if (fp != 0x00405220u) return -3;
    if (rp < 0) return -3;
    if (!rp) for (int i = 0; i < 3; i++) pos[i] = ldf(g + node + 8u + 4u * (unsigned)i);
    if (fr_a) rr = skn_chan_ang(g, ctx, &cidx, ang, lean); else if (fr != 0x00405220u) return -4;
    if (rr < 0) return -4;
    if (!rr) {
        if (fl & 0x400u) return -5;
        for (int i = 0; i < 3; i++) ang[i] = rd32(g + node + 0x14u + 4u * (unsigned)i);
    }
    if (fs_v) rs = skn_chan_vec(g, ctx, &cidx, scl); else if (fs != 0x00405220u) return -6;
    if (rs < 0) return -6;
    if (!rs) for (int i = 0; i < 3; i++) scl[i] = ldf(g + node + 0x20u + 4u * (unsigned)i);
    if (ce && (lean || !(skn_csr() & SKN_FMASK))) {
        const uint32_t hm = ((uint32_t)(rp > 0) << 0) | ((uint32_t)(rr > 0) << 1) | ((uint32_t)(rs > 0) << 2);
        ce->fc = fc; ce->mdata_p = mp; ce->mdata_n = mn; ce->frame_bits = fb; ce->node = node;
        ce->tag = key_tag | (hm << 16);
        if (hm & 1u) { ce->pos[0] = pos[0]; ce->pos[1] = pos[1]; ce->pos[2] = pos[2]; }
        if (hm & 2u) { ce->ang[0] = ang[0]; ce->ang[1] = ang[1]; ce->ang[2] = ang[2]; }
        if (hm & 4u) { ce->scl[0] = scl[0]; ce->scl[1] = scl[1]; ce->scl[2] = scl[2]; }
    }
    return 0;
}
static __attribute__((noinline)) int skn_node(skn_k *k, uint32_t node) {
    u8 *g = k->g;
    const uint32_t M = rd32(g + 0x01A557FCu);
    if (!M) { WHY(1); return 1; }
    const uint32_t fl = rd32(g + node);
    float pos[3], scl[3];
    uint32_t ang[3], ctx = 0;
#if !defined(__arm__)
    if (skn_probe < 0) skn_probe = getenv("SA2V_SKEL_PROBE") ? atoi(getenv("SA2V_SKEL_PROBE")) : 0;
    SKT(0);
#endif
    extern int sa2v_r24x __attribute__((weak));
    const int lean = (&sa2v_r24x && sa2v_r24x >= 1);
    const uint32_t c0 = lean ? 0u : skn_csr();
    if (!lean && (c0 & SKN_FMASK)) skn_setcsr(c0 & ~SKN_FMASK);
    if (fl & 0x40u) {                                   /* 0x781C38: the node's own values */
        if (fl & 0x400u) { WHY(2); goto bail; }         /* quaternion order */
        for (int i = 0; i < 3; i++) { pos[i] = ldf(g + node + 8 + 4 * i); scl[i] = ldf(g + node + 0x20 + 4 * i); ang[i] = rd32(g + node + 0x14 + 4 * i); }
    } else {
        ctx = rd32(g + 0x025EFE54u);
        const int sr = skn_sample_motion_cached(g, node, ctx, fl, lean, pos, ang, scl);
        if (sr < 0) { WHY((unsigned)(-sr)); goto bail; }
    }
    float m[12];
#if !defined(__arm__)
    SKT(1);
#endif
#if defined(__ARM_NEON) && !SKN_MUTANT
    if (__builtin_expect(lean && ldf(g + 0x008AF004u) == 0.0f, 1)) {
        /* Wave 34B: identity & translate-only zero-transpose fast paths */
        const int zpos = (pos[0] == 0.0f && pos[1] == 0.0f && pos[2] == 0.0f);
        const int zang = ((ang[0] | ang[1] | ang[2]) == 0u);
        const int oscl = (scl[0] == 1.0f && scl[1] == 1.0f && scl[2] == 1.0f);
        if (zang && oscl) {
            if (!zpos) {
                float *dp = (float *)(void *)(g + M);
                dp[3]  += dp[0] * pos[0] + dp[1] * pos[1] + dp[2]  * pos[2];
                dp[7]  += dp[4] * pos[0] + dp[5] * pos[1] + dp[6]  * pos[2];
                dp[11] += dp[8] * pos[0] + dp[9] * pos[1] + dp[10] * pos[2];
            }
            goto skn_mat_done;
        }
        /* Wave 18: 4-column NEON bone transform (translate + 3 Euler rotations + scale + transpose-store) */
        const float *mp = (const float *)(g + M);
        const float32x4_t r0 = vld1q_f32(mp + 0);
        const float32x4_t r1 = vld1q_f32(mp + 4);
        const float32x4_t r2 = vld1q_f32(mp + 8);
        const float32x4_t r3 = vdupq_n_f32(0.0f);
        const float32x4x2_t t0 = vtrnq_f32(r0, r1);
        const float32x4x2_t t1 = vtrnq_f32(r2, r3);
        float32x4_t c0 = vcombine_f32(vget_low_f32(t0.val[0]), vget_low_f32(t1.val[0]));
        float32x4_t c1 = vcombine_f32(vget_low_f32(t0.val[1]), vget_low_f32(t1.val[1]));
        float32x4_t c2 = vcombine_f32(vget_high_f32(t0.val[0]), vget_high_f32(t1.val[0]));
        float32x4_t c3 = vcombine_f32(vget_high_f32(t0.val[1]), vget_high_f32(t1.val[1]));
        if (pos[0] != 0.0f || pos[1] != 0.0f || pos[2] != 0.0f) {
            c3 = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(c3, c0, pos[0]), c1, pos[1]), c2, pos[2]);
        }
        float sn, cs;
        if (fl & 0x20u) {
            if (ang[1]) { skn_sincos_l(g, ang[1], &sn, &cs, 1); const float32x4_t n0 = vmlsq_n_f32(vmulq_n_f32(c0, cs), c2, sn); c2 = vmlaq_n_f32(vmulq_n_f32(c2, cs), c0, sn); c0 = n0; }
            if (ang[0]) { skn_sincos_l(g, ang[0], &sn, &cs, 1); const float32x4_t n1 = vmlaq_n_f32(vmulq_n_f32(c1, cs), c2, sn); c2 = vmlsq_n_f32(vmulq_n_f32(c2, cs), c1, sn); c1 = n1; }
            if (ang[2]) { skn_sincos_l(g, ang[2], &sn, &cs, 1); const float32x4_t n0 = vmlaq_n_f32(vmulq_n_f32(c0, cs), c1, sn); c1 = vmlsq_n_f32(vmulq_n_f32(c1, cs), c0, sn); c0 = n0; }
        } else {
            if (ang[2]) { skn_sincos_l(g, ang[2], &sn, &cs, 1); const float32x4_t n0 = vmlaq_n_f32(vmulq_n_f32(c0, cs), c1, sn); c1 = vmlsq_n_f32(vmulq_n_f32(c1, cs), c0, sn); c0 = n0; }
            if (ang[1]) { skn_sincos_l(g, ang[1], &sn, &cs, 1); const float32x4_t n0 = vmlsq_n_f32(vmulq_n_f32(c0, cs), c2, sn); c2 = vmlaq_n_f32(vmulq_n_f32(c2, cs), c0, sn); c0 = n0; }
            if (ang[0]) { skn_sincos_l(g, ang[0], &sn, &cs, 1); const float32x4_t n1 = vmlaq_n_f32(vmulq_n_f32(c1, cs), c2, sn); c2 = vmlsq_n_f32(vmulq_n_f32(c2, cs), c1, sn); c1 = n1; }
        }
        if (scl[0] != 1.0f || scl[1] != 1.0f || scl[2] != 1.0f) {
            c0 = vmulq_n_f32(c0, scl[0]); c1 = vmulq_n_f32(c1, scl[1]); c2 = vmulq_n_f32(c2, scl[2]);
        }
        const float32x4x2_t u0 = vtrnq_f32(c0, c1);
        const float32x4x2_t u1 = vtrnq_f32(c2, c3);
        float *dp = (float *)(g + M);
        vst1q_f32(dp + 0, vcombine_f32(vget_low_f32(u0.val[0]), vget_low_f32(u1.val[0])));
        vst1q_f32(dp + 4, vcombine_f32(vget_low_f32(u0.val[1]), vget_low_f32(u1.val[1])));
        vst1q_f32(dp + 8, vcombine_f32(vget_high_f32(u0.val[0]), vget_high_f32(u1.val[0])));
        goto skn_mat_done;
    }
#endif
    for (int i = 0; i < 12; i++) m[i] = ldf(g + M + 4 * i);
#if !defined(__arm__)
    float m0_[12]; memcpy(m0_, m, sizeof m0_);
#endif
    /* njTranslate 0x427470 (Wave 13: skip 9 muls when pos == (0,0,0) in lean mode) */
#if SKN_MUTANT == 1
    m[3] = m[2] * pos[2] + (m[0] * pos[0] + (m[1] * pos[1] + m[3]));
#else
    if (pos[0] != 0.0f || pos[1] != 0.0f || pos[2] != 0.0f) {
        m[3] = (m[2] * pos[2] + (m[0] * pos[0] + m[1] * pos[1])) + m[3];
        m[7] = ((m[4] * pos[0] + m[5] * pos[1]) + m[6] * pos[2]) + m[7];
        m[11] = (m[10] * pos[2] + (m[9] * pos[1] + m[8] * pos[0])) + m[11];
    }
#endif
    if ((fl & 0x20u) && SKN_MUTANT != 4) {   /* order 1: Y, X, Z */
        if (ang[1]) skn_roty(g, m, ang[1], lean);
        if (ang[0]) skn_rotx(g, m, ang[0], lean);
        if (ang[2]) skn_rotz(g, m, ang[2], lean);
    } else {            /* order 0: Z, Y, X */
        if (ang[2]) skn_rotz(g, m, ang[2], lean);
        if (ang[1]) skn_roty(g, m, ang[1], lean);
        if (ang[0]) skn_rotx(g, m, ang[0], lean);
    }
#if !defined(__arm__)
    SKT(2);
#endif
    {   /* 0x427750: njMultiMatrix 0x426E40 (M, diag(sx, sy, sz) with the constant [0x8AF004] elsewhere, M) */
        const float c = ldf(g + 0x008AF004u);
        float o[12];
        if (__builtin_expect(c == 0.0f, 1)) {
            if (scl[0] == 1.0f && scl[1] == 1.0f && scl[2] == 1.0f) {
                if (!lean) {
                    const uint32_t c1 = skn_csr();
                    if (c1 != c0) skn_setcsr(c0);
                    if ((c1 & SKN_FMASK) && !(SKN_MUTANT == 2)) { WHY(7); NCOUNT(sa2v_skel_cnt[3]); return 1; }
                }
                memcpy(g + M, m, 48);
                goto skn_mat_done;
            }
#if defined(__ARM_NEON)
            const float sv[4] = { scl[0], scl[1], scl[2], 1.0f };
            const float32x4_t vs = vld1q_f32(sv);
            vst1q_f32(o + 0, vmulq_f32(vld1q_f32(m + 0), vs));
            vst1q_f32(o + 4, vmulq_f32(vld1q_f32(m + 4), vs));
            vst1q_f32(o + 8, vmulq_f32(vld1q_f32(m + 8), vs));
#else
            for (int i = 0; i < 3; i++) {
                o[4 * i + 0] = m[4 * i + 0] * scl[0];
                o[4 * i + 1] = m[4 * i + 1] * scl[1];
                o[4 * i + 2] = m[4 * i + 2] * scl[2];
                o[4 * i + 3] = m[4 * i + 3];
            }
#endif
        } else {
            const float B[12] = {scl[0], c, c, c, c, scl[1], c, c, c, c, scl[2], c};
            for (int i = 0; i < 3; i++) {
                const float *a = m + 4 * i;
                for (int j = 0; j < 4; j++) {
                    float x = a[1] * B[4 + j] + a[0] * B[j];
                    x = x + B[8 + j] * a[2];
                    o[4 * i + j] = j == 3 ? x + a[3] : x;
                }
            }
        }
        if (!lean) {
            const uint32_t c1 = skn_csr();
            if (c1 != c0) skn_setcsr(c0);   /* flag-transparent: the translated code's x87 status emulation reads the host flags */
            if ((c1 & SKN_FMASK) && !(SKN_MUTANT == 2)) { WHY(7); NCOUNT(sa2v_skel_cnt[3]); return 1; }
        }
#if !defined(__arm__)
        if (skn_check) {   /* research: the guest's 0x781A20 on the same inputs decides; compare (pointer-free counts) */
            extern int skn_check_node(skn_k *, uint32_t, uint32_t, uint32_t, const float *);
            NCOUNT(sa2v_skel_cnt[7]);
            return skn_check_node(k, node, M, ctx, o);
        }
#endif
#if !defined(__arm__)
        SKT(3);
        if (__builtin_expect(skn_probe == 1, 0)) skn_probe_node(g, node, m0_, pos, ang, scl, o);
#endif
        memcpy(g + M, o, 48);
    }
skn_mat_done:
#if !defined(__arm__)
    {   /* 0x781A20's own locals (angles, position, scale at W-3Ch / -30h / -24h): a later node whose rotation interpolator
         * writes only one angle (0x42DEF0) reads the other two from this residue (see skn_ctx_safe) */
        const uint32_t S = k->esp - 0x40u;
        for (int i = 0; i < 3; i++) { wr32(g + S + 4 + 4 * i, ang[i]); stf(g + S + 0x10 + 4 * i, pos[i]); stf(g + S + 0x1C + 4 * i, scl[i]); }
    }
#endif
    if (!(fl & 0x40u)) {   /* 0x781C14: next node's channel block */
        const uint32_t b = rd32(g + ctx) + rd32(g + (uint32_t)(ctx + 8));
        wr32(g + ctx, b); wr32(g + (uint32_t)(ctx + 0x0C), b); wr32(g + (uint32_t)(ctx + 0x10), b + rd32(g + (uint32_t)(ctx + 4)));
        wr32(g + (uint32_t)(ctx + 0x1C), 0);
    }
    k->eax = k->esp - 0x7Cu; k->ecx = k->esp - 0x80u; k->edx = M + 0x30u;
#if !defined(__arm__)
    SKT(4); skt_end();
#endif
    NCOUNT(sa2v_skel_cnt[(fl & 0x40u) ? 1 : 0]);
    return 0;
bail:
    if (!lean && skn_csr() != c0) skn_setcsr(c0);
    NCOUNT(sa2v_skel_cnt[2]);
    return 1;
}

/* a guest call from the walk: return address at ESP - 4, every register as the guest has it, all read back after */
static inline void skn_put(const skn_k *k) {
    u8 *s = k->s;
    wr32(s + N_EAX, k->eax); wr32(s + N_ECX, k->ecx); wr32(s + N_EDX, k->edx); wr32(s + N_EBX, k->ebx);
    wr32(s + N_EBP, k->ebp); wr32(s + N_ESI, k->esi); wr32(s + N_EDI, k->edi); wr32(s + N_ESP, k->esp);
}
static inline void skn_get(skn_k *k) {
    const u8 *s = k->s;
    k->eax = rd32(s + N_EAX); k->ecx = rd32(s + N_ECX); k->edx = rd32(s + N_EDX); k->ebx = rd32(s + N_EBX);
    k->ebp = rd32(s + N_EBP); k->esi = rd32(s + N_ESI); k->edi = rd32(s + N_EDI); k->esp = rd32(s + N_ESP);
}
#include "sa2v_glue.h"   /* SA2V_CALLI_IC (p1-calli) */
static __attribute__((noinline)) void skn_call(skn_k *k, gfn *f, uint32_t target, uint32_t ret) {
    k->esp -= 4; wr32(k->g + k->esp, ret);
    skn_put(k);
#if !defined(__arm__)
    const uint64_t tc0_ = skn_probe == 2 ? __rdtsc() : 0;
#endif
    if (f) f(k->s, target, k->g); else SA2V_CALLI_IC(k->s, target, k->g);   /* p1-calli: 2-entry inline cache (CE: 3 targets, 99 % in the first 2; calli_ic=0 = __remill_function_call) */
#if !defined(__arm__)
    if (skn_probe == 2) { const uint64_t d_ = __rdtsc() - tc0_; skw_callee += d_; skw_cal[ret == 0x00782475u ? 1 : ret == 0x0078245Fu ? 0 : 2] += d_; }
#endif
    MARK(0x782420u);
    skn_get(k);
}
static void skn_walk(skn_k *k);
static int skn_ctx_safe(const u8 *g);
#if !defined(__arm__)
static int skn_time;   /* SA2V_SKEL_TIME=1: time each node's matrix (fast path); =2: every node through the guest's 0x781A20 */
static void skn_timed_node(skn_k *k);
#endif
/* the walk entered with k->esp = E (the return address at [E], the list at [E+4]); leaves k as the guest's `ret` does */
/* Static no-op filter for the 5 main player skeleton node callbacks (proven 0 calls / 0 non-stack writes on non-matching
 * bones from sonic2app.exe.unpacked.exe): skips ~75-85% of skn_put + CALLI + skn_get round-trips per character draw. */
/* Wave 12: per-frame cached watch set + [lo, hi] fast range reject for skn_cb_noop (eliminates 12-42 guest loads per bone) */
static struct { uint32_t cb, fc, lo, hi, n, v[52]; } skn_cb_sc;
void sa2v_skelnat_cb_forget(void) { skn_cb_sc.cb = 0; }
static inline int skn_cb_noop(const u8 *g, uint32_t cb, uint32_t node) {
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    if (skn_cb_sc.cb != cb || skn_cb_sc.fc != fc) {
        const uint32_t *a = NULL; unsigned na = 0, extra = 0; uint32_t ex[2] = { 0, 0 };
        if (cb == 0x007304D0u) {
            static const uint32_t t[16] = {
                0x1de9b84u, 0x1de9b8cu, 0x1de9be4u, 0x1de9becu, 0x1de9b9cu, 0x1de9bbcu, 0x1de9bd4u, 0x1de9bdcu,
                0x1de9bc4u, 0x1de9bccu, 0x1de9c1cu, 0x1de9c2cu, 0x1de9c4cu, 0x1de9c64u, 0x1de9c74u, 0x1de9c84u };
            a = t; na = 16u;
        } else if (cb == 0x0072F690u) {
            static const uint32_t t[12] = {
                0x1dea544u, 0x1dea54cu, 0x1dea594u, 0x1dea59cu, 0x1dea554u, 0x1dea56cu,
                0x1dea584u, 0x1dea58cu, 0x1dea574u, 0x1dea57cu, 0x1dea5c4u, 0x1dea5d4u };
            a = t; na = 12u;
        } else if (cb == 0x0072EAA0u) {
            static const uint32_t t[12] = {
                0x1de9a9cu, 0x1de9aa4u, 0x1de9af4u, 0x1de9afcu, 0x1de9aacu, 0x1de9accu,
                0x1de9ae4u, 0x1de9aecu, 0x1de9ad4u, 0x1de9adcu, 0x1de9b24u, 0x1de9b5cu };
            a = t; na = 12u;
        } else if (cb == 0x007315E0u) {
            static const uint32_t t[10] = {
                0x1dea604u, 0x1dea60cu, 0x1dea65cu, 0x1dea664u, 0x1dea61cu,
                0x1dea634u, 0x1dea64cu, 0x1dea654u, 0x1dea63cu, 0x1dea644u };
            a = t; na = 10u;
        } else if (cb == 0x00744020u) {
            static const uint32_t t[12] = {
                0x1de9decu, 0x1de9df4u, 0x1de9dfcu, 0x1de9e0cu, 0x1de9e14u, 0x1de9e8cu,
                0x1de9e24u, 0x1de9e64u, 0x1de9e4cu, 0x1de9eacu, 0x1de9ebcu, 0x1de9e9cu };
            a = t; na = 12u;
        } else if (cb == 0x00747940u) {
            static const uint32_t t[12] = {
                0x1de9f54u, 0x1de9f5cu, 0x1de9f64u, 0x1de9f74u, 0x1de9f7cu, 0x1de9fdcu,
                0x1dea004u, 0x1de9ff4u, 0x1de9f94u, 0x1de9fd4u, 0x1dea014u, 0x1dea024u };
            a = t; na = 12u;
        } else if (cb == 0x00745CC0u) {
            const uint32_t p = rd32(g + 0x1dea3f4u);
            ex[extra++] = p; if (p) ex[extra++] = rd32(g + p + 0x2cu);
            static const uint32_t t[10] = {
                0x1dea3fcu, 0x1dea404u, 0x1dea40cu, 0x1dea414u, 0x1dea444u,
                0x1dea41cu, 0x1dea424u, 0x1dea44cu, 0x1dea454u, 0x1dea42cu };
            a = t; na = 10u;
        } else if (cb == 0x0071EAA0u) {
            const uint32_t p = rd32(g + 0x1de9654u);
            if (p) ex[extra++] = rd32(g + p + 0x2cu);
            static const uint32_t t[42] = {
                0x1de962cu, 0x1de9724u, 0x1de97acu, 0x1de9634u, 0x1de972cu, 0x1de97b4u, 0x1de96acu, 0x1de9784u,
                0x1de980cu, 0x1de96b4u, 0x1de978cu, 0x1de9814u, 0x1de963cu, 0x1de9734u, 0x1de97bcu, 0x1de9664u,
                0x1de974cu, 0x1de97d4u, 0x1de969cu, 0x1de9774u, 0x1de97fcu, 0x1de96a4u, 0x1de977cu, 0x1de9804u,
                0x1de966cu, 0x1de9754u, 0x1de97dcu, 0x1de9674u, 0x1de975cu, 0x1de97e4u, 0x1de96dcu, 0x1de9794u,
                0x1de981cu, 0x1de96e4u, 0x1de979cu, 0x1de9824u, 0x1de967cu, 0x1de9764u, 0x1de97ecu, 0x1de9684u,
                0x1de976cu, 0x1de97f4u };
            a = t; na = 42u;
        } else if (cb == 0x0071F5E0u) {
            const uint32_t p = rd32(g + 0x1de985cu);
            if (p) ex[extra++] = rd32(g + p + 0x2cu);
            static const uint32_t t[48] = {
                0x1de9834u, 0x1de996cu, 0x1de9a04u, 0x1de983cu, 0x1de9974u, 0x1de9a0cu, 0x1de98b4u, 0x1de99ccu,
                0x1de9a64u, 0x1de98bcu, 0x1de99d4u, 0x1de9a6cu, 0x1de9844u, 0x1de997cu, 0x1de9a14u, 0x1de986cu,
                0x1de9994u, 0x1de9a2cu, 0x1de98a4u, 0x1de99bcu, 0x1de9a54u, 0x1de98acu, 0x1de99c4u, 0x1de9a5cu,
                0x1de9874u, 0x1de999cu, 0x1de9a34u, 0x1de987cu, 0x1de99a4u, 0x1de9a3cu, 0x1de98f4u, 0x1de99dcu,
                0x1de9a74u, 0x1de98fcu, 0x1de99e4u, 0x1de9a7cu, 0x1de98e4u, 0x1de99ecu, 0x1de9a84u, 0x1de98ecu,
                0x1de99f4u, 0x1de9a8cu, 0x1de9884u, 0x1de99acu, 0x1de9a44u, 0x1de988cu, 0x1de99b4u, 0x1de9a4cu };
            a = t; na = 48u;
        } else {
            return 0;
        }
        uint32_t lo = 0xFFFFFFFFu, hi = 0u, n = 0;
        for (unsigned i = 0; i < extra; i++) { const uint32_t v = ex[i]; skn_cb_sc.v[n++] = v; if (v < lo) lo = v; if (v > hi) hi = v; }
        for (unsigned i = 0; i < na; i++) { const uint32_t v = rd32(g + a[i]); skn_cb_sc.v[n++] = v; if (v < lo) lo = v; if (v > hi) hi = v; }
        skn_cb_sc.cb = cb; skn_cb_sc.fc = fc; skn_cb_sc.lo = lo; skn_cb_sc.hi = hi; skn_cb_sc.n = n;
    }
    if (node < skn_cb_sc.lo || node > skn_cb_sc.hi) return 1;
    for (unsigned i = 0, n = skn_cb_sc.n; i < n; i++) if (skn_cb_sc.v[i] == node) return 0;
    return 1;
}
/* Wave 17: exact inline C port of Rouge's 16-bone skeleton node callback 0x7304d0 (eliminates 16-32 guest CALLI + body_7304d0 round-trips/frame) */
static inline void skn_r73_pt(const float m[12], float x, float y, float z, float o[3]) {
    o[0] = m[0] * x + m[1] * y + m[2] * z + m[3];
    o[1] = m[4] * x + m[5] * y + m[6] * z + m[7];
    o[2] = m[8] * x + m[9] * y + m[10] * z + m[11];
}
static inline void skn_r73_vec(const float m[12], float x, float y, float z, float o[3]) {
    o[0] = m[0] * x + m[1] * y + m[2] * z;
    o[1] = m[4] * x + m[5] * y + m[6] * z;
    o[2] = m[8] * x + m[9] * y + m[10] * z;
}
static inline void skn_r73_st3(u8 *g, uint32_t addr, const float v[3]) {
    stf(g + addr, v[0]); stf(g + addr + 4u, v[1]); stf(g + addr + 8u, v[2]);
}
/* Wave 67C: exact inline C ports of Sonic (0x71eaa0) and Shadow (0x71f5e0) skeleton node callbacks
 * (eliminates 14-45 guest CALLI + sa2v_ar_chain_invalidate/frame, keeps skn_wc alive on Sonic & Shadow!). */
static __attribute__((hot)) void skn_cb_71eaa0(u8 *g, uint32_t node) {
    const uint32_t mp = rd32(g + 0x01A557FCu);
    const uint32_t p  = rd32(g + 0x01A51A9Cu);
    float M[12], invM[12], o[3];
    memcpy(M, g + mp, 48);
    extern int sa2v_r24x __attribute__((weak));
    const int lean = (&sa2v_r24x && sa2v_r24x >= 1);
    const uint32_t p654 = rd32(g + 0x01DE9654u);
    if (node == rd32(g + 0x01DE962Cu) || node == rd32(g + 0x01DE9724u) || node == rd32(g + 0x01DE97ACu) ||
        (p654 && node == rd32(g + p654 + 0x2Cu))) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x230u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2CCu, o);
    } else if (node == rd32(g + 0x01DE9634u) || node == rd32(g + 0x01DE972Cu) || node == rd32(g + 0x01DE97B4u)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (g[d1] == 1u) { const uint32_t ang = rd32(g + p + 0x2Cu); if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; } }
    } else if (node == rd32(g + 0x01DE96ACu) || node == rd32(g + 0x01DE9784u) || node == rd32(g + 0x01DE980Cu)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (rd16(g + d1 + 4u) & 0x800u) {
            const uint32_t ang = rd32(g + rd32(g + rd32(g + p + 0x94u) + 0x38u) + 0x30u);
            if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        }
    } else if (node == rd32(g + 0x01DE96B4u) || node == rd32(g + 0x01DE978Cu) || node == rd32(g + 0x01DE9814u)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (rd16(g + d1 + 4u) & 0x800u) {
            const uint32_t ang = (uint32_t)(-(int32_t)rd32(g + rd32(g + rd32(g + p + 0x94u) + 0x38u) + 0x30u));
            if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        }
    } else if (node == rd32(g + 0x01DE963Cu) || node == rd32(g + 0x01DE9734u) || node == rd32(g + 0x01DE97BCu)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x218u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2B4u, o);
    } else if (node == rd32(g + 0x01DE9664u) || node == rd32(g + 0x01DE974Cu) || node == rd32(g + 0x01DE97D4u)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x224u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2C0u, o);
    } else if (node == rd32(g + 0x01DE969Cu) || node == rd32(g + 0x01DE9774u) || node == rd32(g + 0x01DE97FCu)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x1E8u, o);
        skn_r73_vec(invM, M[2], M[6], M[10], o); skn_r73_st3(g, p + 0x26Cu, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x284u, o);
    } else if (node == rd32(g + 0x01DE96A4u) || node == rd32(g + 0x01DE977Cu) || node == rd32(g + 0x01DE9804u)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x1F4u, o);
        skn_r73_vec(invM, -M[2], -M[6], -M[10], o); skn_r73_st3(g, p + 0x278u, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x290u, o);
    } else if (node == rd32(g + 0x01DE966Cu) || node == rd32(g + 0x01DE9754u) || node == rd32(g + 0x01DE97DCu)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x200u, o);
        skn_r73_vec(invM, -M[0], -M[4], -M[8], o); skn_r73_st3(g, p + 0x29Cu, o);
    } else if (node == rd32(g + 0x01DE9674u) || node == rd32(g + 0x01DE975Cu) || node == rd32(g + 0x01DE97E4u)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x20Cu, o);
        skn_r73_vec(invM, -M[0], -M[4], -M[8], o); skn_r73_st3(g, p + 0x2A8u, o);
    }
    if (node == rd32(g + 0x01DE96DCu) || node == rd32(g + 0x01DE9794u) || node == rd32(g + 0x01DE981Cu))
        memcpy(g + 0x01A51A3Cu, M, 48);
    else if (node == rd32(g + 0x01DE96E4u) || node == rd32(g + 0x01DE979Cu) || node == rd32(g + 0x01DE9824u))
        memcpy(g + 0x01A51AA0u, M, 48);
    if (node == rd32(g + 0x01DE967Cu) || node == rd32(g + 0x01DE9764u) || node == rd32(g + 0x01DE97ECu))
        memcpy(g + 0x01A519D0u, M, 48);
    else if (node == rd32(g + 0x01DE9684u) || node == rd32(g + 0x01DE976Cu) || node == rd32(g + 0x01DE97F4u))
        memcpy(g + 0x01A51A6Cu, M, 48);
}
static __attribute__((hot)) void skn_cb_71f5e0(u8 *g, uint32_t node) {
    const uint32_t mp = rd32(g + 0x01A557FCu);
    const uint32_t p  = rd32(g + 0x01A51A9Cu);
    float M[12], invM[12], o[3];
    memcpy(M, g + mp, 48);
    extern int sa2v_r24x __attribute__((weak));
    const int lean = (&sa2v_r24x && sa2v_r24x >= 1);
    const uint32_t p85c = rd32(g + 0x01DE985Cu);
    if (node == rd32(g + 0x01DE9834u) || node == rd32(g + 0x01DE996Cu) || node == rd32(g + 0x01DE9A04u) ||
        (p85c && node == rd32(g + p85c + 0x2Cu))) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x230u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2CCu, o);
    } else if (node == rd32(g + 0x01DE983Cu) || node == rd32(g + 0x01DE9974u) || node == rd32(g + 0x01DE9A0Cu)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (g[d1] == 1u) { const uint32_t ang = rd32(g + p + 0x2Cu); if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; } }
    } else if (node == rd32(g + 0x01DE98B4u) || node == rd32(g + 0x01DE99CCu) || node == rd32(g + 0x01DE9A64u)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (rd16(g + d1 + 4u) & 0x800u) {
            const uint32_t ang = rd32(g + rd32(g + rd32(g + p + 0x94u) + 0x38u) + 0x30u);
            if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        }
    } else if (node == rd32(g + 0x01DE98BCu) || node == rd32(g + 0x01DE99D4u) || node == rd32(g + 0x01DE9A6Cu)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (rd16(g + d1 + 4u) & 0x800u) {
            const uint32_t ang = (uint32_t)(-(int32_t)rd32(g + rd32(g + rd32(g + p + 0x94u) + 0x38u) + 0x30u));
            if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        }
    } else if (node == rd32(g + 0x01DE9844u) || node == rd32(g + 0x01DE997Cu) || node == rd32(g + 0x01DE9A14u)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x218u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2B4u, o);
    } else if (node == rd32(g + 0x01DE986Cu) || node == rd32(g + 0x01DE9994u) || node == rd32(g + 0x01DE9A2Cu)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x224u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2C0u, o);
    } else if (node == rd32(g + 0x01DE98A4u) || node == rd32(g + 0x01DE99BCu) || node == rd32(g + 0x01DE9A54u)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x1E8u, o);
        skn_r73_vec(invM, M[2], M[6], M[10], o); skn_r73_st3(g, p + 0x26Cu, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x284u, o);
    } else if (node == rd32(g + 0x01DE98ACu) || node == rd32(g + 0x01DE99C4u) || node == rd32(g + 0x01DE9A5Cu)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x1F4u, o);
        skn_r73_vec(invM, -M[2], -M[6], -M[10], o); skn_r73_st3(g, p + 0x278u, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x290u, o);
    } else if (node == rd32(g + 0x01DE9874u) || node == rd32(g + 0x01DE999Cu) || node == rd32(g + 0x01DE9A34u)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x200u, o);
        skn_r73_vec(invM, -M[0], -M[4], -M[8], o); skn_r73_st3(g, p + 0x29Cu, o);
        memcpy(g + 0x01A51ADCu, M, 48);
    } else if (node == rd32(g + 0x01DE987Cu) || node == rd32(g + 0x01DE99A4u) || node == rd32(g + 0x01DE9A3Cu)) {
        memcpy(invM, g + 0x01A51A00u, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x20Cu, o);
        skn_r73_vec(invM, -M[0], -M[4], -M[8], o); skn_r73_st3(g, p + 0x2A8u, o);
        memcpy(g + 0x01A51994u, M, 48);
    } else if (node == rd32(g + 0x01DE98F4u) || node == rd32(g + 0x01DE99DCu) || node == rd32(g + 0x01DE9A74u)) {
        memcpy(g + 0x01A51930u, M, 48);
    } else if (node == rd32(g + 0x01DE98FCu) || node == rd32(g + 0x01DE99E4u) || node == rd32(g + 0x01DE9A7Cu)) {
        memcpy(g + 0x01A51900u, M, 48);
    }
    if (node == rd32(g + 0x01DE98E4u) || node == rd32(g + 0x01DE99ECu) || node == rd32(g + 0x01DE9A84u))
        memcpy(g + 0x01A51A3Cu, M, 48);
    else if (node == rd32(g + 0x01DE98ECu) || node == rd32(g + 0x01DE99F4u) || node == rd32(g + 0x01DE9A8Cu))
        memcpy(g + 0x01A51AA0u, M, 48);
    if (node == rd32(g + 0x01DE9884u) || node == rd32(g + 0x01DE99ACu) || node == rd32(g + 0x01DE9A44u))
        memcpy(g + 0x01A51894u, M, 48);
    else if (node == rd32(g + 0x01DE988Cu) || node == rd32(g + 0x01DE99B4u) || node == rd32(g + 0x01DE9A4Cu))
        memcpy(g + 0x01A51A6Cu, M, 48);
}
static void skn_cb_7304d0(u8 *g, uint32_t node) {
    const uint32_t mp = rd32(g + 0x01A557FCu);
    const uint32_t p = rd32(g + 0x01A51C88u);
    float M[12], invM[12];
    memcpy(M, g + mp, 48);
    memcpy(invM, g + 0x01A51BECu, 48);
    extern int sa2v_r24x __attribute__((weak));
    const int lean = (&sa2v_r24x && sa2v_r24x >= 1);
    float o[3];
    if (node == rd32(g + 0x01DE9B84u)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x230u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2CCu, o);
    } else if (node == rd32(g + 0x01DE9B8Cu)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (g[d1] == 1u) { const uint32_t ang = rd32(g + p + 0x2Cu); if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; } }
    } else if (node == rd32(g + 0x01DE9BE4u)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (rd16(g + d1 + 4u) & 0x800u) {
            const uint32_t ang = rd32(g + rd32(g + rd32(g + p + 0x94u) + 0x38u) + 0x30u);
            if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        }
    } else if (node == rd32(g + 0x01DE9BECu)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (rd16(g + d1 + 4u) & 0x800u) {
            const uint32_t ang = (uint32_t)(-(int32_t)rd32(g + rd32(g + rd32(g + p + 0x94u) + 0x38u) + 0x30u));
            if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        }
    } else if (node == rd32(g + 0x01DE9B9Cu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x218u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2B4u, o);
    } else if (node == rd32(g + 0x01DE9BBCu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x224u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2C0u, o);
    } else if (node == rd32(g + 0x01DE9BD4u)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x1E8u, o);
        skn_r73_vec(invM, M[2], M[6], M[10], o); skn_r73_st3(g, p + 0x26Cu, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x284u, o);
    } else if (node == rd32(g + 0x01DE9BDCu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x1F4u, o);
        skn_r73_vec(invM, -M[2], -M[6], -M[10], o); skn_r73_st3(g, p + 0x278u, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x290u, o);
    } else if (node == rd32(g + 0x01DE9BC4u)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x200u, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x29Cu, o);
    } else if (node == rd32(g + 0x01DE9BCCu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x20Cu, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x2A8u, o);
    }
    if (node == rd32(g + 0x01DE9C1Cu)) memcpy(g + 0x01A51B0Cu, M, 48);
    if (node == rd32(g + 0x01DE9C2Cu)) memcpy(g + 0x01A51C1Cu, M, 48);
    if (node == rd32(g + 0x01DE9C4Cu)) memcpy(g + 0x01A51BBCu, M, 48);
    if (node == rd32(g + 0x01DE9C64u)) memcpy(g + 0x01A51C58u, M, 48);
    if (node == rd32(g + 0x01DE9C74u)) memcpy(g + 0x01A51C8Cu, M, 48);
    if (node == rd32(g + 0x01DE9C84u)) memcpy(g + 0x01A51CBCu, M, 48);
}
/* Wave 28: exact inline C port of Knuckles's 12-bone skeleton node callback 0x72eaa0 (eliminates 12 CALLI + sa2v_ar_chain_invalidate/frame) */
static __attribute__((hot)) void skn_cb_72eaa0(u8 *g, uint32_t node) {
    const uint32_t mp = rd32(g + 0x01A557FCu);
    const uint32_t p = rd32(g + 0x01A51C88u);
    float M[12];
    memcpy(M, g + mp, 48);
    if (node == rd32(g + 0x01DE9B24u)) { memcpy(g + 0x01A51CBCu, M, 48); return; }
    if (node == rd32(g + 0x01DE9B5Cu)) { memcpy(g + 0x01A51B3Cu, M, 48); return; }
    extern int sa2v_r24x __attribute__((weak));
    const int lean = (&sa2v_r24x && sa2v_r24x >= 1);
    if (node == rd32(g + 0x01DE9AA4u)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (g[d1] == 1u) { const uint32_t ang = rd32(g + p + 0x2Cu); if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; } }
        return;
    }
    if (node == rd32(g + 0x01DE9AF4u)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (rd16(g + d1 + 4u) & 0x800u) {
            const uint32_t ang = rd32(g + rd32(g + rd32(g + p + 0x94u) + 0x38u) + 0x30u);
            if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        }
        return;
    }
    if (node == rd32(g + 0x01DE9AFCu)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (rd16(g + d1 + 4u) & 0x800u) {
            const uint32_t ang = (uint32_t)(-(int32_t)rd32(g + rd32(g + rd32(g + p + 0x94u) + 0x38u) + 0x30u));
            if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        }
        return;
    }
    float invM[12], o[3];
    memcpy(invM, g + 0x01A51BECu, 48);
    if (node == rd32(g + 0x01DE9A9Cu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x230u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2CCu, o);
    } else if (node == rd32(g + 0x01DE9AACu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x218u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2B4u, o);
    } else if (node == rd32(g + 0x01DE9ACCu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x224u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2C0u, o);
    } else if (node == rd32(g + 0x01DE9AE4u)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x1E8u, o);
        skn_r73_vec(invM, M[2], M[6], M[10], o); skn_r73_st3(g, p + 0x26Cu, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x284u, o);
        memcpy(g + 0x01A51C58u, M, 48);
    } else if (node == rd32(g + 0x01DE9AECu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x1F4u, o);
        skn_r73_vec(invM, -M[2], -M[6], -M[10], o); skn_r73_st3(g, p + 0x278u, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x290u, o);
        memcpy(g + 0x01A51C8Cu, M, 48);
    } else if (node == rd32(g + 0x01DE9AD4u)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x200u, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x29Cu, o);
    } else if (node == rd32(g + 0x01DE9ADCu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x20Cu, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x2A8u, o);
    }
}
/* Wave 86: exact inline C port of Chaos 0's 10-bone skeleton node callback 0x7315e0 (eliminates 62 CALLI +
 * 62 sa2v_ar_chain_invalidate/pass and keeps skn_wc shadow->main bone cache alive on Chaos & Werehog!) */
static __attribute__((hot)) void skn_cb_7315e0(u8 *g, uint32_t node) {
    const uint32_t mp = rd32(g + 0x01A557FCu);
    const uint32_t p  = rd32(g + 0x01A51C88u);
    float M[12];
    memcpy(M, g + mp, 48);
    extern int sa2v_r24x __attribute__((weak));
    const int lean = (&sa2v_r24x && sa2v_r24x >= 1);
    if (node == rd32(g + 0x01DEA60Cu)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (g[d1] == 1u) { const uint32_t ang = rd32(g + p + 0x2Cu); if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; } }
        return;
    }
    if (node == rd32(g + 0x01DEA65Cu)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (rd16(g + d1 + 4u) & 0x800u) {
            const uint32_t ang = rd32(g + rd32(g + rd32(g + p + 0x94u) + 0x38u) + 0x30u);
            if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        }
        return;
    }
    if (node == rd32(g + 0x01DEA664u)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (rd16(g + d1 + 4u) & 0x800u) {
            const uint32_t ang = (uint32_t)(-(int32_t)rd32(g + rd32(g + rd32(g + p + 0x94u) + 0x38u) + 0x30u));
            if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        }
        return;
    }
    float invM[12], o[3];
    memcpy(invM, g + 0x01A51BECu, 48);
    if (node == rd32(g + 0x01DEA604u)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x230u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2CCu, o);
    } else if (node == rd32(g + 0x01DEA61Cu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x218u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2B4u, o);
    } else if (node == rd32(g + 0x01DEA634u)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x224u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o); skn_r73_st3(g, p + 0x2C0u, o);
    } else if (node == rd32(g + 0x01DEA64Cu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x1E8u, o);
        skn_r73_vec(invM, M[2], M[6], M[10], o); skn_r73_st3(g, p + 0x26Cu, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x284u, o);
    } else if (node == rd32(g + 0x01DEA654u)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x1F4u, o);
        skn_r73_vec(invM, -M[2], -M[6], -M[10], o); skn_r73_st3(g, p + 0x278u, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x290u, o);
    } else if (node == rd32(g + 0x01DEA63Cu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x200u, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x29Cu, o);
    } else if (node == rd32(g + 0x01DEA644u)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o); skn_r73_st3(g, p + 0x20Cu, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x2A8u, o);
    }
}
extern int sa2v_ar_in_skel __attribute__((weak));
extern void sa2v_ar_chain_invalidate(void) __attribute__((weak));
/* Wave 18: inline exact 0x42F640 sphere frustum cull + d340_fast shader1 check + direct 0x42D500/vonly dispatch for all 4 skeleton walkers */
static inline int skn_cull_42f640(const u8 *g, uint32_t mdl) {
    const float r = ldf(g + mdl + 0x14u);
    if (!(r > 0.0f) || ldf(g + 0x008AF004u) != 0.0f) return 0;
    const uint32_t M = rd32(g + 0x01A557FCu);
    const float *o = (const float *)(g + M);
    const float c0 = ldf(g + mdl + 8u), c1 = ldf(g + mdl + 0x0Cu), c2 = ldf(g + mdl + 0x10u);
    const float z = o[11] + ((o[8] * c0 + o[9] * c1) + o[10] * c2);
    const float d = r - z, t2 = (-z) - r;
    if (ldf(g + 0x02670564u) >= d) return 1;
    if (ldf(g + 0x02670560u) < t2) return 1;
    const float x = o[3] + ((o[1] * c1 + o[0] * c0) + o[2] * c2);
    const float K0 = ldf(g + 0x02670300u);
    if ((x - r) * K0 > ldf(g + 0x02670568u) * d) return 1;
    if (ldf(g + 0x0267056Cu) * d > K0 * (x + r)) return 1;
    const float y = o[7] + ((o[4] * c0 + o[5] * c1) + o[6] * c2);
    const float K4 = ldf(g + 0x02670304u);
    if (ldf(g + 0x02670570u) * d < (y + r) * K4) return 1;
    if ((y - r) * K4 < d * ldf(g + 0x02670574u)) return 1;
    return 0;
}
static inline int skn_d340_shader_noop(const u8 *g, int *out_write_79c) {
    const uint32_t locked = g[0x01A55709u];
    const uint32_t mode = locked ? rd32(g + 0x01A5579Cu) : 1u;
    *out_write_79c = !locked;
    uint32_t slot;
    if (mode == 0u) {
        slot = 0u;
    } else if (mode == 1u) {
        const uint32_t mm = rd32(g + 0x01AF1960u);
        if (mm > 7u) return 1;
        slot = 1u + mm;
    } else if (mode <= 5u) {
        slot = 7u + mode;   /* shadow pass: mode == 4 -> slot 0xB */
    } else {
        return 1;
    }
    const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    if (rs < 0x10000u || dev < 0x10000u || g[rs + 0x644u]) return 0;
    const uint32_t vt = rd32(g + dev);
    if (vt < 0x10000u || rd32(g + vt + 0xCCu) != 0x00867040u) return 0;
    const uint32_t rec = rd32(g + rs + 0x648u + 4u * slot), c = rd32(g + dev + 0x5Cu);
    if (rec < 0x10000u || c < 0x10000u) return 0;
    return rd32(g + rec + 0xECu) == rd32(g + c) && rd32(g + rec + 0xF4u) == rd32(g + c + 4u);
}
static inline int skn_draw_fast(skn_k *k, uint32_t mdl, uint32_t dfn, uint32_t ret_addr) {
    u8 *g = k->g;
    extern int sa2v_n2_42d500_shd_fast(void *state, void *memory, uint32_t model) __attribute__((weak));
    extern int sa2v_n2_42d500_main_nodraw(void *state, void *memory, uint32_t model) __attribute__((weak));
    if (dfn == 0x0042D500u) {
        if (&sa2v_n2_42d500_vonly && !rd32(g + 0x01A55844u) && !rd32(g + mdl + 4u)) {
            wr32(k->s + N_ESP, k->esp);
            if (sa2v_n2_42d500_vonly(k->s, g, mdl)) { k->eax = 0u; return 1; }
        }
        if (&sa2v_n2_42d500_shd_fast && rd32(g + 0x01A55798u) != 0u) {
            wr32(k->s + N_ESP, k->esp);
            if (sa2v_n2_42d500_shd_fast(k->s, g, mdl)) { k->eax = 0u; return 1; }
        }
        if (&sa2v_n2_42d500_main_nodraw && sa2v_n2_42d500_main_nodraw(k->s, g, mdl)) { k->eax = 0u; return 1; }
        if (&sa2v_n2_42d500_fast && sa2v_n2_42d500_fast(k->s, g, mdl, &k->ecx, &k->edx)) { k->eax = 0u; return 1; }
        return 0;
    }
    if (dfn != 0x0042E660u && dfn != 0x0042D650u) return 0;
    if (rd32(g + 0x025F02D8u) & 0x100u) {
        const float r = ldf(g + mdl + 0x14u);
        if (r > 0.0f) {
            if (ldf(g + 0x008AF004u) != 0.0f) return 0;
            if (skn_cull_42f640(g, mdl)) { k->eax = (dfn == 0x0042E660u) ? 0u : 0xFFFFFFFFu; return 1; }
        }
    }
    if (&sa2v_n2_42d500_vonly && !rd32(g + 0x01A55844u) && !rd32(g + mdl + 4u)) {
        wr32(k->s + N_ESP, k->esp);
        if (sa2v_n2_42d500_vonly(k->s, g, mdl)) { k->eax = 0u; return 1; }
    }
    if (dfn == 0x0042D650u) {
        if (&sa2v_n2_42d500_shd_fast && rd32(g + 0x01A55798u) != 0u) {
            wr32(k->s + N_ESP, k->esp);
            if (sa2v_n2_42d500_shd_fast(k->s, g, mdl)) { k->eax = 0u; return 1; }
        }
        if (&sa2v_n2_42d500_main_nodraw && sa2v_n2_42d500_main_nodraw(k->s, g, mdl)) { k->eax = 0u; return 1; }
        if (&sa2v_n2_42d500_fast && sa2v_n2_42d500_fast(k->s, g, mdl, &k->ecx, &k->edx)) { k->eax = 0u; return 1; }
        return 0;
    }
    /* dfn == 0x0042E660u with plist != 0: inline d340_fast + direct sa2v_n2_42d500_fast / sa2v_n2_42d500_shd_fast / main_nodraw */
    extern int sa2v_dl_obj __attribute__((weak));
    extern int sa2v_dlo_set(u8 *s, u8 *g, uint32_t rs, const uint32_t m[16]) __attribute__((weak));
    int write_79c = 0;
    if (&sa2v_dl_obj && sa2v_dl_obj == 1 && &sa2v_dlo_set && &sa2v_n2_42d500_fast &&
        (rd32(g + 0x025F02D8u) & 0x100000u) && skn_d340_shader_noop(g, &write_79c)) {
        const uint32_t rs = rd32(g + 0x01A557BCu);
        uint32_t m[12], T[16];
        memcpy(m, g + 0x025F02A0u, 48);
        const uint32_t c = rd32(g + 0x008AF004u);
        T[0]  = m[0]; T[4]  = m[1]; T[8]  = m[2];  T[12] = m[3];
        T[1]  = m[4]; T[5]  = m[5]; T[9]  = m[6];  T[13] = m[7];
        T[2]  = m[8]; T[6]  = m[9]; T[10] = m[10]; T[14] = m[11];
        T[3]  = c;    T[7]  = c;    T[11] = c;     T[15] = 0x3F800000u;
        const int is_shd = rd32(g + 0x01A55798u) != 0u;
        if (sa2v_dlo_set(k->s, g, rs, T)) {
            wr32(g + 0x0174F604u, 0u);  wr32(g + 0x0174F608u, 9u);  wr32(g + 0x0174F60Cu, 1u);  wr32(g + 0x0174F610u, 4u);  g[0x0174F614u] = 0;
            wr32(g + 0x0174F618u, 0u);  wr32(g + 0x0174F61Cu, 0xAu); wr32(g + 0x0174F620u, 0u); wr32(g + 0x0174F624u, 4u);  g[0x0174F628u] = 0;
            wr32(g + 0x0174F62Cu, 0u);  wr32(g + 0x0174F630u, 0xBu); wr32(g + 0x0174F634u, 1u); wr32(g + 0x0174F638u, 5u);  g[0x0174F63Cu] = 0;
            wr32(g + 0x01A55838u, 0u);  wr32(g + 0x019346DCu, 0u);  wr32(g + 0x01A5583Cu, 0xFFFFFFFFu);
            memcpy(g + 0x01AF1160u, T, 64);
            if (write_79c) wr32(g + 0x01A5579Cu, 1u);
            if (is_shd && &sa2v_n2_42d500_shd_fast) {
                wr32(k->s + N_ESP, k->esp);
                if (sa2v_n2_42d500_shd_fast(k->s, g, mdl)) { k->eax = 0u; return 1; }
            }
            if (!is_shd) {
                uint32_t tmp_ecx = 0u;
                if (&sa2v_n2_42d500_main_nodraw && sa2v_n2_42d500_main_nodraw(k->s, g, mdl)) { k->eax = 0u; return 1; }
                if (sa2v_n2_42d500_fast(k->s, g, mdl, &tmp_ecx, &k->edx)) { k->eax = 0u; return 1; }
            }
            const uint32_t sv_ecx = k->ecx, sv_esi = k->esi;
            k->eax = 1u; k->ecx = 0u; k->esi = mdl;
            k->esp -= 4; wr32(g + k->esp, mdl);
            skn_call(k, sub_42d500, 0x0042D500u, ret_addr);
            k->esp += 4;
            k->ecx = sv_ecx; k->esi = sv_esi; k->eax = 0u;
            return 1;
        }
    }
    return 0;
}
/* Wave 64D: exported 0x42D650 fast-path for body_42eb30 (Chaos Drives 0x48F0E0, Sonic FX 0x757040/0x756960/0x756520, Chao). */
int sa2v_skn_try_42d650(void *state, void *memory, uint32_t esp, uint32_t mdl, uint32_t *out_eax, uint32_t *out_ecx, uint32_t *out_edx) {
    extern int sa2v_draw_wrap __attribute__((weak));
    extern int sa2v_n2_42d500_vonly(void *state, void *memory, uint32_t model) __attribute__((weak));
    extern int sa2v_n2_42d500_shd_fast(void *state, void *memory, uint32_t model) __attribute__((weak));
    extern int sa2v_n2_42d500_main_nodraw(void *state, void *memory, uint32_t model) __attribute__((weak));
    extern int sa2v_n2_42d500_fast(void *state, void *memory, uint32_t model, uint32_t *out_ecx, uint32_t *out_edx) __attribute__((weak));
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!sa2v_skel_nat || !pc24(s) || (&sa2v_draw_wrap && sa2v_draw_wrap != 1) || !mdl) return 0;
    if (rd32(g + 0x025F02D8u) & 0x100u) {
        const float r = ldf(g + mdl + 0x14u);
        if (r > 0.0f) {
            if (ldf(g + 0x008AF004u) != 0.0f) return 0;
            if (skn_cull_42f640(g, mdl)) { *out_eax = 0xFFFFFFFFu; return 1; }
        }
    }
    wr32(s + N_ESP, esp);
    if (&sa2v_n2_42d500_vonly && !rd32(g + 0x01A55844u) && !rd32(g + mdl + 4u)) {
        if (sa2v_n2_42d500_vonly(s, g, mdl)) { *out_eax = 0u; return 1; }
    }
    if (&sa2v_n2_42d500_shd_fast && rd32(g + 0x01A55798u) != 0u) {
        if (sa2v_n2_42d500_shd_fast(s, g, mdl)) { *out_eax = 0u; return 1; }
    }
    if (&sa2v_n2_42d500_main_nodraw && sa2v_n2_42d500_main_nodraw(s, g, mdl)) { *out_eax = 0u; return 1; }
    if (&sa2v_n2_42d500_fast && sa2v_n2_42d500_fast(s, g, mdl, out_ecx, out_edx)) { *out_eax = 0u; return 1; }
    return 0;
}
/* Wave 35A: exact inline C port of Eggman Walker 12-bone skeleton callback 0x744020 (eliminates 12 CALLI + 12x ar_chain_invalidate/f + keeps skn_wc alive) */
static __attribute__((hot)) void skn_cb_744020(u8 *g, uint32_t node) {
    const uint32_t mp = rd32(g + 0x01A557FCu);
    float M[12];
    memcpy(M, g + mp, 48);
    if (node == rd32(g + 0x01DE9E24u)) { memcpy(g + 0x01A51EACu, M, 48); return; }
    if (node == rd32(g + 0x01DE9E64u) || node == rd32(g + 0x01DE9E4Cu)) { memcpy(g + 0x01A51D2Cu, M, 48); return; }
    extern int sa2v_r24x __attribute__((weak));
    const int lean = (&sa2v_r24x && sa2v_r24x >= 1);
    const uint32_t p = rd32(g + 0x01A51F0Cu);
    if (!p) return;
    if (node == rd32(g + 0x01DE9DF4u)) {
        const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
        if (d1 && g[d1] == 1u) {
            const uint32_t ang = rd32(g + p + 0x2Cu);
            if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        }
        return;
    }
    float invM[12], o[3], v[3];
    memcpy(invM, g + 0x01A51F70u, 48);
    if (node == rd32(g + 0x01DE9DECu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x230u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o);   skn_r73_st3(g, p + 0x2CCu, o);
        memcpy(g + 0x01A52090u, M, 48);
    } else if (node == rd32(g + 0x01DE9DFCu)) {
        const uint32_t ang = rd32(g + p + 0x428u);
        if (ang) { skn_roty(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
        skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x218u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o);   skn_r73_st3(g, p + 0x2B4u, o);
        memcpy(g + 0x01A520C0u, M, 48);
        skn_r73_pt(M, ldf(g + 0x01657CECu), 0.0f, 0.0f, v);
        skn_r73_pt(invM, v[0], v[1], v[2], o);    skn_r73_st3(g, p + 0x260u, o);
        skn_r73_vec(invM, -M[0], -M[4], -M[8], o); skn_r73_st3(g, p + 0x2FCu, o);
    } else if (node == rd32(g + 0x01DE9E0Cu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x200u, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x29Cu, o);
    } else if (node == rd32(g + 0x01DE9E14u)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x20Cu, o);
        skn_r73_vec(invM, -M[1], -M[5], -M[9], o); skn_r73_st3(g, p + 0x2A8u, o);
    } else if (node == rd32(g + 0x01DE9E8Cu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x1E8u, o);
        skn_r73_vec(invM, M[0], M[4], M[8], o);   skn_r73_st3(g, p + 0x26Cu, o);
    } else if (node == rd32(g + 0x01DE9EACu)) {
        memcpy(g + 0x01A52000u, M, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x3F4u, o);
        skn_r73_vec(invM, -M[0], -M[4], -M[8], o); skn_r73_st3(g, p + 0x40Cu, o);
    } else if (node == rd32(g + 0x01DE9EBCu)) {
        memcpy(g + 0x01A52060u, M, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x400u, o);
        skn_r73_vec(invM, -M[0], -M[4], -M[8], o); skn_r73_st3(g, p + 0x418u, o);
    } else if (node == rd32(g + 0x01DE9E9Cu)) {
        skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x254u, o);
        const float kf = ldf(g + 0x0090612Cu);
        skn_r73_vec(invM, M[0] * kf, M[4] * kf, M[8] * kf, o); skn_r73_st3(g, p + 0x2F0u, o);
    }
}
/* Wave 72A: exact inline C port of Artificial Chaos 31-node/25-model skeleton callback 0x509A00 (cc_e Spot 3: -2.0 to -3.0 ms).
 * Zero matrix mutation -> eliminates 31 CALLI + 31 ar_chain_invalidate per enemy & keeps skn_wc + ANIMRP alive! */
static __attribute__((hot)) void skn_cb_509a00(u8 *g, uint32_t node) {
    const uint32_t mp = rd32(g + 0x01A557FCu);
    const uint32_t ebx = rd32(g + 0x019F3DD0u);
    if (mp < 0x10000u || ebx < 0x10000u) return;
    float M[12], invM[12], o[3], v[3];
    memcpy(M, g + mp, 48);
    uint32_t ecx = rd32(g + ebx + 0x224u);
    for (int d = 0; d < 9 && ecx >= 0x10000u; d++) {
        if (ecx == node) {
            memcpy(invM, g + 0x019F3DD4u, 48);
            skn_r73_pt(invM, M[3], M[7], M[11], o);
            skn_r73_st3(g, ebx + 0x14Cu + (uint32_t)d * 12u, o);
            return;
        }
        ecx = rd32(g + ecx + 0x2Cu);
    }
    ecx = rd32(g + ebx + 0x228u);
    for (int d = 0; d < 9 && ecx >= 0x10000u; d++) {
        if (ecx == node) {
            memcpy(invM, g + 0x019F3DD4u, 48);
            skn_r73_pt(invM, M[3], M[7], M[11], o);
            skn_r73_st3(g, ebx + 0x1B8u + (uint32_t)d * 12u, o);
            return;
        }
        ecx = rd32(g + ecx + 0x2Cu);
    }
    if (node == 0x014756C4u || node == 0x0147D7DCu || node == 0x0146F50Cu) {
        memcpy(g + 0x019F3E04u, M, 48);
        memcpy(invM, g + 0x019F3DD4u, 48);
        skn_r73_pt(M, -6.0f, 0.0f, -1.8f, v);
        skn_r73_pt(invM, v[0], v[1], v[2], o);
        skn_r73_st3(g, ebx + 0x14u, o);
        skn_r73_pt(M, -6.0f, 0.0f, 1.8f, v);
        skn_r73_pt(invM, v[0], v[1], v[2], o);
        skn_r73_st3(g, ebx + 0x20u, o);
    }
}
/* Wave 70A: exact inline C port of Mech Tails 12-bone skeleton callback 0x747940 (twin of Eggman 0x744020; eliminates 12 CALLI + 12x ar_chain_invalidate/f + keeps skn_wc alive) */
static __attribute__((hot)) void skn_cb_747940(u8 *g, uint32_t node) {
    const uint32_t mp = rd32(g + 0x01A557FCu), p = rd32(g + 0x01A51F0Cu);
    float M[12];
    memcpy(M, g + mp, 48);
    if (p) {
        extern int sa2v_r24x __attribute__((weak));
        const int lean = (&sa2v_r24x && sa2v_r24x >= 1);
        float invM[12], o[3], v[3];
        if (node == rd32(g + 0x01DE9F54u)) {
            memcpy(invM, g + 0x01A51F70u, 48);
            skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x230u, o);
            skn_r73_vec(invM, M[0], M[4], M[8], o);   skn_r73_st3(g, p + 0x2CCu, o);
            memcpy(g + 0x01A51F10u, M, 48);
        } else if (node == rd32(g + 0x01DE9F5Cu)) {
            const uint32_t d1 = rd32(g + 0x01DEA6C0u + 4u * (uint32_t)(int32_t)(int8_t)g[p]);
            if (d1 && g[d1] == 1u) {
                const uint32_t ang = rd32(g + p + 0x2Cu);
                if (ang) { skn_rotx(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
            }
        } else if (node == rd32(g + 0x01DE9F64u)) {
            const uint32_t ang = rd32(g + p + 0x428u);
            if (ang) { skn_roty(g, M, ang, lean); memcpy(g + mp, M, 48); if (skn_wc.mode == 1) skn_wc.cb_mut = 1; else if (skn_wc.mode == 2) skn_wc.node_mut = 1; }
            memcpy(invM, g + 0x01A51F70u, 48);
            skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x218u, o);
            skn_r73_vec(invM, M[0], M[4], M[8], o);   skn_r73_st3(g, p + 0x2B4u, o);
            memcpy(g + 0x01A520F0u, M, 48);
            skn_r73_pt(M, ldf(g + 0x00AABEBCu), 0.0f, 0.0f, v);
            skn_r73_pt(invM, v[0], v[1], v[2], o);    skn_r73_st3(g, p + 0x260u, o);
            const float k1 = ldf(g + 0x00B087CCu);
            skn_r73_vec(invM, M[0] * k1, M[4] * k1, M[8] * k1, o); skn_r73_st3(g, p + 0x2FCu, o);
        } else if (node == rd32(g + 0x01DE9F74u)) {
            memcpy(invM, g + 0x01A51F70u, 48);
            skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x200u, o);
            const float k1 = ldf(g + 0x00B087CCu);
            skn_r73_vec(invM, M[1] * k1, M[5] * k1, M[9] * k1, o); skn_r73_st3(g, p + 0x29Cu, o);
        } else if (node == rd32(g + 0x01DE9F7Cu)) {
            memcpy(invM, g + 0x01A51F70u, 48);
            skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x20Cu, o);
            const float k1 = ldf(g + 0x00B087CCu);
            skn_r73_vec(invM, M[1] * k1, M[5] * k1, M[9] * k1, o); skn_r73_st3(g, p + 0x2A8u, o);
        } else if (node == rd32(g + 0x01DE9FDCu)) {
            memcpy(invM, g + 0x01A51F70u, 48);
            skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x248u, o);
            const float k1 = ldf(g + 0x00B087CCu);
            skn_r73_vec(invM, M[0] * k1, M[4] * k1, M[8] * k1, o); skn_r73_st3(g, p + 0x2E4u, o);
        } else if (node == rd32(g + 0x01DEA004u)) {
            memcpy(invM, g + 0x01A51F70u, 48);
            skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x254u, o);
            const float kf = ldf(g + 0x0090612Cu);
            skn_r73_vec(invM, M[0] * kf, M[4] * kf, M[8] * kf, o); skn_r73_st3(g, p + 0x2F0u, o);
        } else if (node == rd32(g + 0x01DE9FF4u)) {
            memcpy(invM, g + 0x01A51F70u, 48);
            skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x1E8u, o);
            skn_r73_vec(invM, M[0], M[4], M[8], o);   skn_r73_st3(g, p + 0x26Cu, o);
        }
    }
    if (node == rd32(g + 0x01DE9F94u)) memcpy(g + 0x01A51EACu, M, 48);
    if (node == rd32(g + 0x01DE9FD4u)) { memcpy(g + 0x01A52030u, M, 48); return; }
    if (p && node == rd32(g + 0x01DEA014u)) {
        float invM[12], o[3]; memcpy(invM, g + 0x01A51F70u, 48);
        memcpy(g + 0x01A51EDCu, M, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x3F4u, o);
        const float k1 = ldf(g + 0x00B087CCu);
        skn_r73_vec(invM, M[0] * k1, M[4] * k1, M[8] * k1, o); skn_r73_st3(g, p + 0x40Cu, o);
    } else if (p && node == rd32(g + 0x01DEA024u)) {
        float invM[12], o[3]; memcpy(invM, g + 0x01A51F70u, 48);
        memcpy(g + 0x01A51E4Cu, M, 48);
        skn_r73_pt(invM, M[3], M[7], M[11], o);   skn_r73_st3(g, p + 0x400u, o);
        const float k1 = ldf(g + 0x00B087CCu);
        skn_r73_vec(invM, M[0] * k1, M[4] * k1, M[8] * k1, o); skn_r73_st3(g, p + 0x418u, o);
    }
}
/* Wave 35A: exact inline C port of Egg Golem callback 0x4A5F20 (eliminates 84 Win32 GetProcAddress/f + 21x ar_chain_invalidate + keeps skn_wc) */
extern gfn sub_4a67e0 __attribute__((weak));
static uint32_t skn_gpa_once(skn_k *k, uint32_t hmod, uint32_t name_va) {
    const uint32_t fn = rd32(k->g + 0x008730D4u);
    if (!hmod || !fn) return 0u;
    const skn_k sv = *k;
    k->esp -= 4; wr32(k->g + k->esp, name_va);
    k->esp -= 4; wr32(k->g + k->esp, hmod);
    skn_call(k, 0, fn, 0x004A5F49u); /* stdcall pops 8 bytes */
    const uint32_t res = k->eax;
    *k = sv;
    return res;
}
/* Wave 36: pure-C inline port of Egg Golem 0x4A67E0 (9 bones/f, 377 us/f -> <5 us/f) */
static inline void skn_mul34(const float a[12], const float b[12], float o[12]) {
    for (int r = 0; r < 3; r++) {
        const int i = r * 4;
        o[i + 0] = a[i] * b[0] + a[i + 1] * b[4] + a[i + 2] * b[8];
        o[i + 1] = a[i] * b[1] + a[i + 1] * b[5] + a[i + 2] * b[9];
        o[i + 2] = a[i] * b[2] + a[i + 1] * b[6] + a[i + 2] * b[10];
        o[i + 3] = a[i] * b[3] + a[i + 1] * b[7] + a[i + 2] * b[11] + a[i + 3];
    }
}
static inline void skn_inv34(const float m[12], float o[12]) {
    const float c00 = m[5] * m[10] - m[6] * m[9];
    const float c01 = m[6] * m[8]  - m[4] * m[10];
    const float c02 = m[4] * m[9]  - m[5] * m[8];
    const float det = m[0] * c00 + m[1] * c01 + m[2] * c02;
    if (__builtin_fabsf(det) < 1e-12f) { memset(o, 0, 48); return; }
    const float id = 1.0f / det;
    o[0] = c00 * id; o[1] = (m[2] * m[9]  - m[1] * m[10]) * id; o[2]  = (m[1] * m[6] - m[2] * m[5]) * id;
    o[4] = c01 * id; o[5] = (m[0] * m[10] - m[2] * m[8])  * id; o[6]  = (m[2] * m[4] - m[0] * m[6]) * id;
    o[8] = c02 * id; o[9] = (m[1] * m[8]  - m[0] * m[9])  * id; o[10] = (m[0] * m[5] - m[1] * m[4]) * id;
    o[3]  = -(o[0] * m[3] + o[1] * m[7] + o[2]  * m[11]);
    o[7]  = -(o[4] * m[3] + o[5] * m[7] + o[6]  * m[11]);
    o[11] = -(o[8] * m[3] + o[9] * m[7] + o[10] * m[11]);
}
static inline void skn_rot_zyx_795f00(const u8 *g, const float M[12], int32_t *rx, int32_t *ry, int32_t *rz) {
    const double k = 10430.38043493439;
    const int32_t z = (int32_t)((float)atan2((double)M[4], (double)M[0]) * k);
    *rz = z;
    float sn, cs; skn_sincos_l(g, (uint32_t)z, &sn, &cs, 1);
    int32_t y;
    if (((z + 0x2000) & 0x4000) == 0) {
        y = (int32_t)((float)atan2((double)(-M[8] * cs), (double)M[0]) * k);
        if (cs < 0.0f) y += 0x8000;
    } else {
        y = (int32_t)((float)atan2((double)(-M[8] * sn), (double)M[4]) * k);
        if (sn < 0.0f) y += 0x8000;
    }
    *ry = (int32_t)(int16_t)y;
    *rx = (int32_t)((float)atan2((double)(M[2] * sn - M[6] * cs), (double)(M[5] * cs - M[1] * sn)) * k);
}
static inline void skn_rot_xyz_796160(const u8 *g, const float M[12], int32_t *rx, int32_t *ry, int32_t *rz) {
    const double k = 10430.38043493439;
    const int32_t z = (int32_t)((float)atan2((double)(-M[1]), (double)M[5]) * k);
    *rz = z;
    float sn, cs; skn_sincos_l(g, (uint32_t)z, &sn, &cs, 1);
    int32_t x;
    if (((z + 0x2000) & 0x4000) == 0) {
        x = (int32_t)((float)atan2((double)(M[9] * cs), (double)M[5]) * k);
        if (cs < 0.0f) x += 0x8000;
    } else {
        x = (int32_t)((float)atan2((double)(M[9] * sn), (double)(-M[1])) * k);
        if (sn < 0.0f) x += 0x8000;
    }
    *rx = (int32_t)(int16_t)x;
    *ry = (int32_t)((float)atan2((double)(M[2] * cs + M[6] * sn), (double)(M[0] * cs + M[4] * sn)) * k);
}
static __attribute__((hot)) void skn_4a67e0(u8 *g, int idx) {
    const uint32_t boss_wk  = rd32(g + 0x01A5A580u);
    const uint32_t c_ptr    = rd32(g + boss_wk + (uint32_t)idx * 4u + 0xB4u);
    const uint32_t task_i   = rd32(g + (uint32_t)idx * 4u + 0x019EE400u);
    const uint32_t cur_arr  = 0x01DD99A0u + (uint32_t)idx * 0x30u;
    const uint32_t prev_arr = 0x01DD97C0u + (uint32_t)idx * 0x30u;

    float prevM[12], curM[12], invV[12], W[12];
    memcpy(prevM, g + cur_arr, 48);
    memcpy(g + prev_arr, prevM, 48);
    memcpy(curM, g + rd32(g + 0x01A557FCu), 48);
    memcpy(invV, g + 0x019EE3D0u, 48);
    skn_mul34(invV, curM, W);
    memcpy(g + cur_arr, W, 48);

    const uint32_t d1_i = rd32(g + task_i + 0x34u);
    stf(g + d1_i + 0x14u, W[3]);  stf(g + d1_i + 0x18u, W[7]);  stf(g + d1_i + 0x1Cu, W[11]);
    stf(g + c_ptr + 0x08u, W[3]); stf(g + c_ptr + 0x0Cu, W[7]); stf(g + c_ptr + 0x10u, W[11]);

    int32_t rx, ry, rz;
    skn_rot_zyx_795f00(g, W, &rx, &ry, &rz);
    wr32(g + c_ptr + 0x14u, (uint32_t)rx); wr32(g + c_ptr + 0x18u, (uint32_t)ry); wr32(g + c_ptr + 0x1Cu, (uint32_t)rz);

    skn_rot_xyz_796160(g, W, &rx, &ry, &rz);
    wr32(g + d1_i + 0x08u, (uint32_t)rx); wr32(g + d1_i + 0x0Cu, (uint32_t)ry); wr32(g + d1_i + 0x10u, (uint32_t)rz);

    /* 0x46C730: player proximity test against 0x16D1FB8[idx] + 15.0 */
    const float rad = (float)((double)ldf(g + 0x016D1FB8u + (uint32_t)idx * 4u) + 15.0);
    int near_pl = 0;
    for (int p = 0; p < 2; p++) {
        const uint32_t pl = rd32(g + 0x01DEA6C0u + (uint32_t)p * 4u);
        if (!pl) continue;
        const uint32_t pc = rd32(g + pl + 0x2Cu);
        if (!pc) continue;
        const uint32_t pe = rd32(g + pc + 0x0Cu);
        const float dx = ldf(g + pe + 0x08u) - W[3];
        const float dy = ldf(g + pe + 0x0Cu) - W[7];
        const float dz = ldf(g + pe + 0x10u) - W[11];
        const float d2 = dx * dx + dy * dy + dz * dz;
        const float dist = (d2 > 0.0f) ? __builtin_sqrtf(d2) : 0.0f;
        if (dist - rad < 0.0f) { near_pl = p + 1; break; }
    }
    if (!near_pl) {
        *(u16u *)(g + d1_i + 4u) = (uint16_t)(rd16(g + d1_i + 4u) & 0xFEFFu);
        return;
    }
    *(u16u *)(g + d1_i + 4u) = (uint16_t)(rd16(g + d1_i + 4u) | 0x0100u);

    float invPrev[12], deltaM[12], locP[3], newP[3];
    skn_inv34(prevM, invPrev);
    const uint32_t pl0 = rd32(g + 0x01DEA6C0u);
    const float px0 = ldf(g + pl0 + 0x14u), py0 = ldf(g + pl0 + 0x18u), pz0 = ldf(g + pl0 + 0x1Cu);
    skn_r73_pt(invPrev, px0, py0, pz0, locP);
    skn_mul34(invPrev, W, deltaM);
    int32_t drx, dry, drz;
    skn_rot_xyz_796160(g, deltaM, &drx, &dry, &drz);
    skn_r73_pt(W, locP[0], locP[1], locP[2], newP);

    const uint32_t w3c = rd32(g + task_i + 0x3Cu);
    stf(g + w3c + 0x10u, newP[0] - px0);
    stf(g + w3c + 0x14u, newP[1] - py0);
    stf(g + w3c + 0x18u, newP[2] - pz0);
    wr32(g + w3c + 0x04u, (uint32_t)drx);
    wr32(g + w3c + 0x08u, (uint32_t)(-dry));
    wr32(g + w3c + 0x0Cu, (uint32_t)drz);

    const uint32_t col_hdr = rd32(g + d1_i + 0x2Cu);
    if (!col_hdr) return;
    const uint32_t col_ent = rd32(g + col_hdr + 0x0Cu);
    const uint32_t tbl_ent = 0x016D2010u + (uint32_t)idx * 24u;
    g[col_ent + 1u] = g[tbl_ent];
    memcpy(g + col_ent + 8u, g + tbl_ent + 4u, 20);
    if (idx == 8) g[col_ent + 2u] = 0x77u;

    /* 0x486240: recompute col_hdr->radius */
    const uint32_t cnt = rd16(g + col_hdr + 6u);
    float max_r = 0.0f;
    for (uint32_t e = col_ent, end = col_ent + cnt * 0x30u; e < end; e += 0x30u) {
        const float ox = ldf(g + e + 0x08u), oy = ldf(g + e + 0x0Cu), oz = ldf(g + e + 0x10u);
        const float d2 = ox * ox + oy * oy + oz * oz;
        const float d_off = (d2 > 0.0f) ? __builtin_sqrtf(d2) : 0.0f;
        const float p0 = ldf(g + e + 0x14u), p1 = ldf(g + e + 0x18u), p2 = ldf(g + e + 0x1Cu);
        float r;
        switch (g[e + 1u]) {
            case 0: r = d_off + p0; break;
            case 6: r = d_off + p0 + p1; break;
            case 1: case 2: { const float s = p0 * p0 + p1 * p1; r = d_off + (s > 0.0f ? __builtin_sqrtf(s) : 0.0f); break; }
            default:        { const float s = p0 * p0 + p1 * p1 + p2 * p2; r = d_off + (s > 0.0f ? __builtin_sqrtf(s) : 0.0f); break; }
        }
        if (r > max_r) max_r = r;
    }
    stf(g + col_hdr + 8u, (max_r < 0.10000000149011612f) ? 25.0f : (float)((double)max_r * 1.0099999904632568));
}
static __attribute__((hot)) void skn_cb_4a5f20(skn_k *k, uint32_t node) {
    u8 *g = k->g;
    static struct { uint32_t hmod, tbl[9], head, rhand, lhand; int valid; } gc;
    const uint32_t p0 = rd32(g + 0x01AF0220u);
    const uint32_t hmod = (p0 && rd32(g + p0)) ? rd32(g + rd32(g + p0)) : 0u;
    if (__builtin_expect(!gc.valid || gc.hmod != hmod, 0)) {
        gc.hmod = hmod;
        const uint32_t tp = skn_gpa_once(k, hmod, 0x008BB080u);
        for (int i = 0; i < 9; i++) gc.tbl[i] = tp ? rd32(g + tp + 4u * (uint32_t)i) : 0u;
        gc.head  = skn_gpa_once(k, hmod, 0x008BAFECu);
        gc.rhand = skn_gpa_once(k, hmod, 0x008BB008u);
        gc.lhand = skn_gpa_once(k, hmod, 0x008BB028u);
        gc.valid = 1;
    }
    for (int i = 0; i < 9; i++) {
        if (gc.tbl[i] && node == gc.tbl[i]) {
            skn_4a67e0(g, i);
            break;
        }
    }
    if (node && (node == gc.head || node == gc.rhand || node == gc.lhand)) {
        float M[12], invV[12], v[3], o[3];
        memcpy(M, g + rd32(g + 0x01A557FCu), 48);
        memcpy(invV, g + 0x019EE3D0u, 48);
        if (node == gc.head) {
            skn_r73_pt(M, ldf(g + 0x01A5A464u), ldf(g + 0x00C5D234u), ldf(g + 0x008AE6C0u), v);
            skn_r73_pt(invV, v[0], v[1], v[2], o); skn_r73_st3(g, 0x01DD9B50u, o);
        }
        if (node == gc.rhand) {
            skn_r73_pt(M, ldf(g + 0x008AE6C0u), ldf(g + 0x0096E6E4u), ldf(g + 0x01A5A45Cu), v);
            skn_r73_pt(invV, v[0], v[1], v[2], o); skn_r73_st3(g, 0x01DD9B70u, o);
        }
        if (node == gc.lhand) {
            skn_r73_pt(M, ldf(g + 0x01657CECu), ldf(g + 0x0096E6E4u), ldf(g + 0x01A5A460u), v);
            skn_r73_pt(invV, v[0], v[1], v[2], o); skn_r73_st3(g, 0x01DD9B60u, o);
        }
    }
}
/* Wave 57: exact inline 0x67F520 (2P Battle Character Select node callback: queues translucent domes/Chaos0).
 * Caches _charaObject once per hmod via skn_gpa_once -> eliminates ~500 CALLI + GetProcAddress + ar_chain_invalidate per frame! */
static __attribute__((hot)) void skn_cb_67f520(skn_k *k, uint32_t node) {
    u8 *g = k->g;
    const int32_t idx = (int32_t)rd32(g + 0x00C7216Cu);
    if (idx < 0) return;
    static struct { uint32_t hmod, chara_obj; int valid; } gc2;
    const uint32_t p0 = rd32(g + 0x01AF0220u);
    const uint32_t hmod = (p0 && rd32(g + p0)) ? rd32(g + rd32(g + p0)) : 0u;
    if (__builtin_expect(!gc2.valid || gc2.hmod != hmod, 0)) {
        gc2.hmod = hmod;
        gc2.chara_obj = hmod ? skn_gpa_once(k, hmod, 0x008CB7C4u) : 0u;
        gc2.valid = 1;
    }
    if (!gc2.chara_obj) return;
    const uint32_t ent = gc2.chara_obj + (uint32_t)idx * 60u;
    if (node != rd32(g + ent + 0x14u)) return;
    const uint32_t cnt = rd32(g + 0x01AEEA48u);
    const uint32_t dst = 0x01A4C3E0u + cnt * 0x38u;
    const uint32_t mp = rd32(g + 0x01A557FCu);
    if (mp >= 0x10000u) memcpy(g + dst, g + mp, 48);
    wr32(g + dst + 0x30u, rd32(g + ent + 0x10u));
    wr32(g + dst + 0x34u, rd32(g + 0x01A4C2E0u));
    wr32(g + 0x01AEEA48u, cnt + 1u);
}

static void skn_walk(skn_k *k) {
    u8 *g = k->g;
    NCOUNT(sa2v_skel_cnt[5]);
    k->esp -= 4; wr32(g + k->esp, k->ebp); k->ebp = k->esp;          /* push ebp; mov ebp, esp */
    k->esp &= ~7u;                                                     /* and esp, -8 */
    k->esp -= 4; wr32(g + k->esp, k->ecx);                             /* push ecx */
    k->esp -= 4; wr32(g + k->esp, k->ebx);                             /* push ebx */
    k->ebx = rd32(g + (uint32_t)(k->ebp + 8));
    k->esp -= 4; wr32(g + k->esp, k->esi);                             /* push esi */
    k->esi = rd32(g + 0x01A557FCu);
    k->esp -= 4; wr32(g + k->esp, k->edi);                             /* push edi */
    do {
        k->eax = k->esi + 0x30u;                                       /* 0x782433 push */
        if (k->eax <= rd32(g + 0x02670588u)) {
            memcpy(g + k->eax, g + k->esi, 0x30);
            k->ecx = 0; k->edi = k->esi + 0x60u;
            wr32(g + 0x01A557FCu, k->eax);
        }
        k->esi = k->ebx;
        if (sa2v_skel_pf & 2) {
            const uint32_t nx = rd32(g + (uint32_t)(k->ebx + 0x30)), ch = rd32(g + (uint32_t)(k->ebx + 0x2C));
            if (nx) { __builtin_prefetch(g + nx, 0, 0); __builtin_prefetch(g + (uint32_t)(nx + 0x20), 0, 0); }
            if (ch) { __builtin_prefetch(g + ch, 0, 0); __builtin_prefetch(g + (uint32_t)(ch + 0x20), 0, 0); }
        }
        uint64_t tp0 = 0, tp1 = 0, tp2 = 0, tp3 = 0;
        if (SKP_ON()) tp0 = skp_now();
#if !defined(__arm__)
        if (__builtin_expect(skn_time != 0, 0)) skn_timed_node(k);
        else
#endif
        if (!skn_wc_step(g, k->ebx, 0)) {
            if (!pc24(k->s) || skn_node(k, k->ebx) == 1) { skn_wc.mode = 0; skn_call(k, sub_781a20, 0x00781A20u, 0x00782453u); if (SKP_ON() && skp_cur >= 0) skp_rows[skp_cur].n_guest_math++; }
            else skn_wc_record(g);
        }
        if (SKP_ON()) tp1 = skp_now();
        int cb_ran = 0;
        const uint32_t wc_idx = (skn_wc.mode == 2 && skn_wc.bidx > 0u) ? (skn_wc.bidx - 1u) : 0u;
        skn_wc.node_mut = 0;
        k->eax = rd32(g + 0x01A55834u);                                /* node callback */
        if (k->eax) {
            if (k->eax == 0x0072E360u) {
                if (k->ebx == rd32(g + 0x01DE9C1Cu)) memcpy(g + 0x01A51B7Cu, g + rd32(g + 0x01A557FCu), 0x30);
            } else if (k->eax == 0x0071EAA0u) {
                if (!skn_cb_noop(g, 0x0071EAA0u, k->ebx)) skn_cb_71eaa0(g, k->ebx);
            } else if (k->eax == 0x0071F5E0u) {
                if (!skn_cb_noop(g, 0x0071F5E0u, k->ebx)) skn_cb_71f5e0(g, k->ebx);
            } else if (k->eax == 0x007304D0u) {
                if (!skn_cb_noop(g, 0x007304D0u, k->ebx)) skn_cb_7304d0(g, k->ebx);
            } else if (k->eax == 0x0072EAA0u) {
                if (!skn_cb_noop(g, 0x0072EAA0u, k->ebx)) skn_cb_72eaa0(g, k->ebx);
            } else if (k->eax == 0x00744020u) {
                if (!skn_cb_noop(g, 0x00744020u, k->ebx)) skn_cb_744020(g, k->ebx);
            } else if (k->eax == 0x00747940u) {
                if (!skn_cb_noop(g, 0x00747940u, k->ebx)) skn_cb_747940(g, k->ebx);
            } else if (k->eax == 0x007315E0u) {
                if (!skn_cb_noop(g, 0x007315E0u, k->ebx)) skn_cb_7315e0(g, k->ebx);
            } else if (k->eax == 0x00509A00u) {
                skn_cb_509a00(g, k->ebx);
            } else if (k->eax == 0x004A5F20u) {
                skn_cb_4a5f20(k, k->ebx);
            } else if (k->eax == 0x0067F520u) {
                skn_cb_67f520(k, k->ebx);
            } else if (k->eax == 0x004FF7D0u) {
                /* Wave 33: exact inline 0x4FF7D0 (Artificial Chaos): zero D3D9/matrix mutation -> NO ar_chain_invalidate! */
                if (k->ebx == 0x014B5E14u || k->ebx == 0x014B953Cu || k->ebx == 0x014BC974u) {
                    const uint32_t mp = rd32(g + 0x01A557FCu);
                    const uint32_t dst = rd32(g + 0x019F3CACu) + 0x88u;
                    float M[12], invV[12], v[3], o[3];
                    memcpy(M, g + mp, 48);
                    memcpy(invV, g + 0x019F3DA0u, 48);
                    const float x = ldf(g + 0x00C64B44u), yz = ldf(g + 0x008AF004u);
                    skn_r73_pt(M, x, yz, yz, v);
                    skn_r73_pt(invV, v[0], v[1], v[2], o);
                    skn_r73_st3(g, dst, o);
                }
            } else if (!skn_cb_noop(g, k->eax, k->ebx)) {
                skn_wc.mode = 0;
                if (&sa2v_ar_chain_invalidate) sa2v_ar_chain_invalidate();
                k->esp -= 4; wr32(g + k->esp, k->ebx);
                skn_call(k, 0, k->eax, 0x0078245Fu);
                k->esp += 4;
                cb_ran = 1;
            }
        }
        if (SKP_ON()) tp2 = skp_now();
        const int wc_mut = (skn_wc.mode == 2 && skn_wc.node_mut);
        skn_wc.node_mut = 0;
        float wc_mpost[12];
        if (wc_mut) memcpy(wc_mpost, g + rd32(g + 0x01A557FCu), 48u);
        k->eax = rd32(g + (uint32_t)(k->ebx + 4));                     /* chunk draw */
        if (k->eax && !(g[k->ebx] & 8)) {
            const uint32_t dfn = rd32(g + 0x01D19C0Cu);
            if (!skn_draw_fast(k, k->eax, dfn, 0x00782475u)) {
                k->esp -= 4; wr32(g + k->esp, k->eax);
                skn_call(k, skn_dfn(dfn), dfn, 0x00782475u);
                k->esp += 4;
            }
            if (SKP_ON() && skp_cur >= 0) skp_rows[skp_cur].n_draw++;
        }
        if (SKP_ON()) {
            tp3 = skp_now();
            if (skp_cur >= 0) { skp_row *r = &skp_rows[skp_cur]; r->nodes++; r->t_math += tp1 - tp0; r->t_cb += tp2 - tp1; r->t_draw += tp3 - tp2; r->n_cb += rd32(g + 0x01A55834u) != 0; r->reads += 4; }
        }
        k->eax = rd32(g + (uint32_t)(k->ebx + 0x2C));                  /* children */
        if (k->eax) {
            float sv_delta[12]; int did_rebase = 0;
            if (wc_mut && skn_wc.mode == 2) {
                float inv_bm[12];
                if (skn_inv3x4(skn_wc.e->bm[wc_idx], inv_bm)) {
                    memcpy(sv_delta, skn_wc.delta, 48u);
                    skn_mul3x4_neon(skn_wc.delta, wc_mpost, inv_bm);
                    did_rebase = 1;
                } else {
                    skn_wc.mode = 0;
                }
            }
            k->esp -= 4; wr32(g + k->esp, k->eax);
            if (pc24(k->s) && (!cb_ran || skn_ctx_safe(g))) { k->esp -= 4; wr32(g + k->esp, 0x00782485u); skn_walk(k); }
            else skn_call(k, tsx_782420, 0x00782420u, 0x00782485u);
            k->esp += 4;
            if (did_rebase) memcpy(skn_wc.delta, sv_delta, 48u);
        }
        k->esi = rd32(g + 0x01A557FCu);                                /* 0x782488 pop */
        k->eax = k->esi - 0x30u;
        if (k->eax >= rd32(g + 0x0267053Cu) || SKN_MUTANT == 3) { k->esi = k->eax; wr32(g + 0x01A557FCu, k->esi); }
        k->ebx = rd32(g + (uint32_t)(k->ebx + 0x30));
    } while (k->ebx);
    k->edi = rd32(g + k->esp); k->esp += 4;                            /* pop edi, esi, ebx */
    k->esi = rd32(g + k->esp); k->esp += 4;
    k->ebx = rd32(g + k->esp); k->esp += 4;
    k->esp = k->ebp;                                                   /* mov esp, ebp; pop ebp; ret */
    k->ebp = rd32(g + k->esp); k->esp += 4;
    k->esp += 4;
}

#if !defined(__arm__)
/* ---- host research: SA2V_SKEL_STATS=1 (path counts at exit), SA2V_SKEL_CHECK=1 (fast path vs the guest's 0x781A20 on
 * every node: the matrix, the context fields and EAX/ECX/EDX after the guest call against the native's) */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static int skn_stats;
static void skn_prof_sink(const char *l);
/* P4-C's key and counters (sa2v_leafdirect.h defines them weakly too; Mach-O cannot leave a weak reference undefined) */
__attribute__((weak)) int sa2v_leaf_inline;
__attribute__((weak)) uint64_t sa2v_lfd_cnt[8];
static uint64_t skn_nan_only;
static void skn_report(void) {
    fprintf(stderr, "SKELNAT nat %d walks %llu native-walks %llu nodes fast %llu fast40 %llu guest %llu flagfb %llu checked %llu check %s mismatches %llu nan-only %llu | why",
            sa2v_skel_nat, (unsigned long long)sa2v_skel_cnt[4], (unsigned long long)sa2v_skel_cnt[5], (unsigned long long)sa2v_skel_cnt[0],
            (unsigned long long)sa2v_skel_cnt[1], (unsigned long long)sa2v_skel_cnt[2], (unsigned long long)sa2v_skel_cnt[3], (unsigned long long)sa2v_skel_cnt[7], skn_check ? "on" : "off",
            (unsigned long long)sa2v_skel_cnt[6], (unsigned long long)skn_nan_only);
    for (int i = 0; i < 16; i++) if (skn_why[i]) fprintf(stderr, " %d:%u", i, skn_why[i]);
    fprintf(stderr, "\n");
    fprintf(stderr, "LEAFINL leaf_inline %d direct calls 426cc0 %llu 426e40 %llu 426d50 %llu 4273b0 %llu 427470 %llu 4274e0 %llu 4275b0 %llu 427680 %llu\n",
                sa2v_leaf_inline, (unsigned long long)sa2v_lfd_cnt[0], (unsigned long long)sa2v_lfd_cnt[1], (unsigned long long)sa2v_lfd_cnt[2],
                (unsigned long long)sa2v_lfd_cnt[3], (unsigned long long)sa2v_lfd_cnt[4], (unsigned long long)sa2v_lfd_cnt[5],
                (unsigned long long)sa2v_lfd_cnt[6], (unsigned long long)sa2v_lfd_cnt[7]);
}
static void skn_prof_sink(const char *l) { fprintf(stderr, "%s\n", l); }
static void skn_prof_exit(void) { sa2v_skelprof_dump(skn_prof_sink); }
__attribute__((constructor)) static void skn_env(void) {
    const char *e = getenv("SA2V_SKEL_NAT"); if (e) sa2v_skel_nat = atoi(e);
    e = getenv("SA2V_SKEL_PF"); if (e) sa2v_skel_pf = atoi(e);
    skn_stats = getenv("SA2V_SKEL_STATS") != NULL; skn_check = getenv("SA2V_SKEL_CHECK") != NULL;
    e = getenv("SA2V_SKEL_TIME"); if (e) skn_time = atoi(e);
    e = getenv("SA2V_SKEL_PROF"); if (e) { sa2v_skel_prof = atoi(e); atexit(skn_prof_exit); }
    if (skn_stats || skn_check) atexit(skn_report);
}
static uint64_t skn_tns, skn_tn;
static uint64_t skn_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
static void skn_timed_node(skn_k *k) {
    const uint64_t t0 = skn_now();
    if (skn_time == 2 || !pc24(k->s) || skn_node(k, k->ebx) == 1) skn_call(k, sub_781a20, 0x00781A20u, 0x00782453u);
    skn_tns += skn_now() - t0; skn_tn++;
    if ((skn_tn & 0x7FFF) == 0) fprintf(stderr, "SKELNAT time mode %d nodes %llu mean %.1f ns per node matrix\n", skn_time, (unsigned long long)skn_tn, (double)skn_tns / skn_tn);
}
int skn_check_node(skn_k *k, uint32_t node, uint32_t M, uint32_t ctx, const float *o) {
    u8 *g = k->g;
    uint32_t cx[4] = {0, 0, 0, 0};
    const uint32_t fl = rd32(g + node);
    if (!(fl & 0x40u)) {
        const uint32_t b = rd32(g + ctx) + rd32(g + (uint32_t)(ctx + 8));
        cx[0] = b; cx[1] = b; cx[2] = b + rd32(g + (uint32_t)(ctx + 4)); cx[3] = 0;
    }
    skn_call(k, sub_781a20, 0x00781A20u, 0x00782453u);
    int bad = 0, nan = 0;
    for (int i = 0; i < 12; i++) {   /* NaN payload / sign differences (operand order of the host's NaN propagation) counted apart */
        const uint32_t a = rd32(g + M + 4 * i), b = rd32((const u8 *)(o + i));
        if (a == b) continue;
        if ((a & 0x7FFFFFFFu) > 0x7F800000u && (b & 0x7FFFFFFFu) > 0x7F800000u) nan = 1; else bad = 1;
    }
    skn_nan_only += nan && !bad;
    if (!(fl & 0x40u)) bad |= rd32(g + ctx) != cx[0] || rd32(g + ctx + 0x0C) != cx[1] || rd32(g + ctx + 0x10) != cx[2] || rd32(g + ctx + 0x1C) != cx[3];
    bad |= k->eax != k->esp - 0x7Cu || k->ecx != k->esp - 0x80u || k->edx != M + 0x30u;
    if (bad) {
        if (sa2v_skel_cnt[6] < 8) {
            fprintf(stderr, "SKELNAT check mismatch node flags %08x eax %08x/%08x ecx %08x/%08x edx %08x/%08x m:", fl, k->eax, k->esp - 0x7Cu,
                    k->ecx, k->esp - 0x80u, k->edx, M + 0x30u);
            for (int i = 0; i < 12; i++) fprintf(stderr, " %08x/%08x", rd32(g + M + 4 * i), rd32((const u8 *)(o + i)));
            fprintf(stderr, "\n");
        }
        sa2v_skel_cnt[6]++;
    }
    return 2;   /* already done by the guest call */
}
#endif

/* The sampling context's samplers / interpolators all write every motion value they own (position, angles, scale):
 * 0x7827F0 with 0x42DDF0 / 0x42DE70, 0x782890 with 0x42DF60, 0x405220. Otherwise (the one-angle interpolator 0x42DEF0,
 * the spline 0x42E020, the quaternion sampler 0x7828E0 -> 0x42DD90 -> 0x42F810, anything unknown) the guest's 0x781A20
 * can read its own uninitialised locals (VERIFIED for 0x42DEF0, which writes one angle of three; the quaternion path
 * differed in the difftest too), i.e. the residue of earlier calls below ESP, which the fast path does not reproduce in
 * full: then the whole walk is the translated one. None of these is used by the trees drawn in City Escape (host
 * SA2V_SKEL_STATS: every node took the fast path). */
static int skn_ctx_safe_at(const u8 *g, uint32_t ctx) {
    const uint32_t pi = rd32(g + (uint32_t)(ctx + 0x24)), ri = rd32(g + (uint32_t)(ctx + 0x28));
    const uint32_t fp = rd32(g + (uint32_t)(ctx + 0x30)), fr = rd32(g + (uint32_t)(ctx + 0x34)), fs = rd32(g + (uint32_t)(ctx + 0x38));
    const int vec_ok = pi == 0x0042DDF0u || pi == 0x0042DE70u;
    if (!(fp == 0x00405220u || (fp == 0x007827F0u && vec_ok))) return 0;
    if (!(fs == 0x00405220u || (fs == 0x007827F0u && vec_ok))) return 0;
    return fr == 0x00405220u || (fr == 0x00782890u && ri == 0x0042DF60u);
}
static int skn_ctx_safe(const u8 *g) { return skn_ctx_safe_at(g, rd32(g + 0x025EFE54u)); }
/* the dispatcher: the translated walk unless skel_nat is on, the x87 is at PC24 (the main thread) and the context is safe */
void *skn_782420(void *state, uint32_t pc, void *memory) {
    NCOUNT(sa2v_skel_cnt[4]);
#if !defined(__arm__)
    if ((skn_stats || skn_check) && (sa2v_skel_cnt[4] & 1023) == 0) skn_report();   /* the harness may leave through _exit */
    if (sa2v_skel_prof && (sa2v_skel_cnt[4] & 1023) == 0) sa2v_skelprof_dump(skn_prof_sink);
#endif
    if (!sa2v_skel_nat || !pc24((const u8 *)state) || !skn_ctx_safe((const u8 *)memory)) return tsx_782420(state, pc, memory);
    /* Wave 57: 2P Battle Menu (0x680090) walks all 15 characters even when scale[idx] <= 0.0f (11-12 invisible chars on Mode 1-5!).
     * A diag(0,0,0) matrix collapses every triangle to a zero-area point -> skipping the walk is 100% pixel-exact. */
    if (__builtin_expect(rd32((const u8 *)memory + 0x01A55834u) == 0x0067F520u, 0)) {
        const int32_t cidx = (int32_t)rd32((const u8 *)memory + 0x00C7216Cu);
        if (cidx >= 0 && cidx < 15 && ldf((const u8 *)memory + 0x01A4C374u + (uint32_t)cidx * 4u) <= 0.0f) {
            u8 *s_ = (u8 *)state;
            wr32(s_ + N_ESP, rd32(s_ + N_ESP) + 4u);
            return memory;
        }
    }
    MARK(0x782420u);
    skn_k k; k.s = (u8 *)state; k.g = (u8 *)memory;
    skn_get(&k);
    extern int sa2v_vj_defer_pub __attribute__((weak));
    extern void sa2v_vj_flush_pub(void) __attribute__((weak));
    const int vj_dp_prev = (&sa2v_vj_defer_pub != NULL) ? sa2v_vj_defer_pub : 0;
    if (&sa2v_vj_defer_pub != NULL && !vj_dp_prev) sa2v_vj_defer_pub = 1;
    if (&sa2v_ar_in_skel) sa2v_ar_in_skel++;
    const int wc_own = (skn_wc.mode == 0);
    if (wc_own) skn_wc_begin(k.g, rd32(k.g + k.esp + 4u), 0, rd32(k.g + 0x01A55834u));
    if (SKP_ON() && skp_depth == 0) {
        skp_cur = skp_find(rd32((const u8 *)memory + 0x01A55834u));
        const uint64_t t0 = skp_now();
        skp_depth = 1; skn_walk(&k); skp_depth = 0;
        skp_rows[skp_cur].t_walk += skp_now() - t0; skp_rows[skp_cur].walks++; skp_rows[skp_cur].reads += 2;
        skp_cur = -1;
    } else {
#if !defined(__arm__)
        if (skn_probe == 2) {
            const uint64_t c0_ = skw_callee, t0_ = __rdtsc(); const uint64_t n0_ = skt_n;
            skn_walk(&k);
            const uint64_t t_ = __rdtsc() - t0_; (void)c0_;
            skw_tot += t_; skw_walks++; skw_nodes += skt_n - n0_;
            if ((skw_walks & 1023u) == 0) fprintf(stderr, "SKELWALK pf lines/channel %.1f channels/walk %.1f | walks %llu nodes/walk %.1f cycles/walk: total %.0f callees %.0f (callback %.0f draw %.0f other %.0f) self %.0f = %.0f per node (math %.0f per node)\n",
                skn_pf_chan ? (double)skn_pf_lines / skn_pf_chan : 0.0, (double)skn_pf_chan / skw_walks, (unsigned long long)skw_walks, (double)skw_nodes / skw_walks, (double)skw_tot / skw_walks, (double)skw_callee / skw_walks, (double)skw_cal[0] / skw_walks, (double)skw_cal[1] / skw_walks, (double)skw_cal[2] / skw_walks,
                (double)(skw_tot - skw_callee) / skw_walks, (double)(skw_tot - skw_callee) / (skw_nodes ? skw_nodes : 1), (double)(skt_acc[1] + skt_acc[2] + skt_acc[3] + skt_acc[4]) / (skt_n ? skt_n : 1));
        } else
#endif
        skn_walk(&k);
    }
    if (wc_own) skn_wc_end();
    if (&sa2v_ar_in_skel) { sa2v_ar_in_skel--; if (!sa2v_ar_in_skel && &sa2v_ar_chain_invalidate) sa2v_ar_chain_invalidate(); }
    if (&sa2v_vj_defer_pub != NULL && !vj_dp_prev) {
        sa2v_vj_defer_pub = 0;
        if (&sa2v_vj_flush_pub != NULL) sa2v_vj_flush_pub();
    }
    skn_put(&k);
    return memory;
}
#ifndef SKN_NO_SUB
void *sub_782420(void *state, uint32_t pc, void *memory) { return skn_782420(state, pc, memory); }
#endif

#ifdef SA2V_SKEL_SHAPE
/* Native shape-motion tree walk 0x784890 (called by 0x7847D0 njDrawShapeMotion for Rouge, Knuckles, Sonic, Shadow, Dry Lagoon LEAF, etc.).
 * Identical per-node push/pop & inline skn_node() bone transform as 0x782420, plus the shape-morph step (0x783990 + [0x1D19C5C] cursor advance + model->vlist swap). */
static __attribute__((hot)) void skn_walk_shape(skn_k *k) {
    u8 *g = k->g;
    k->esp -= 4; wr32(g + k->esp, k->ebp); k->ebp = k->esp;          /* push ebp; mov ebp, esp */
    k->esp &= ~7u;                                                   /* and esp, -8 */
    k->esp -= 4; wr32(g + k->esp, k->ecx);                           /* push ecx (local out_vlist slot) */
    const uint32_t out_slot = k->esp;
    k->esp -= 4; wr32(g + k->esp, k->ebx);                           /* push ebx */
    k->ebx = rd32(g + (uint32_t)(k->ebp + 8u));
    k->esp -= 4; wr32(g + k->esp, k->esi);                           /* push esi */
    k->esi = rd32(g + 0x01A557FCu);
    k->esp -= 4; wr32(g + k->esp, k->edi);                           /* push edi */
    do {
        k->eax = k->esi + 0x30u;                                     /* 0x7848A3 matrix push */
        if (k->eax <= rd32(g + 0x02670588u)) {
            memcpy(g + k->eax, g + k->esi, 0x30);
            k->ecx = 0; k->edi = k->esi + 0x60u;
            wr32(g + 0x01A557FCu, k->eax);
        }
        k->esi = k->ebx;
        if (sa2v_skel_pf & 2) {
            const uint32_t nx = rd32(g + (uint32_t)(k->ebx + 0x30u)), ch = rd32(g + (uint32_t)(k->ebx + 0x2Cu));
            if (nx) { __builtin_prefetch(g + nx, 0, 0); __builtin_prefetch(g + (uint32_t)(nx + 0x20u), 0, 0); }
            if (ch) { __builtin_prefetch(g + ch, 0, 0); __builtin_prefetch(g + (uint32_t)(ch + 0x20u), 0, 0); }
        }
        if (!skn_wc_step(g, k->ebx, 0)) {
            if (!pc24(k->s) || skn_node(k, k->ebx) == 1) { skn_wc.mode = 0; skn_call(k, sub_781a20, 0x00781A20u, 0x007848C3u); MARK(0x784890u); }
            else skn_wc_record(g);
        }
        k->eax = rd32(g + k->ebx);                                   /* node flags */
        if (!(k->eax & 0x80u)) {                                     /* !(flags & NJD_EVAL_SHAPE_SKIP) */
            const uint32_t mdl = rd32(g + (uint32_t)(k->ebx + 4u));
            k->esi = mdl; k->edi = 0u;
            if (mdl && !(k->eax & 8u)) {
                /* Wave 16/30A: inline 0x783990 no-morph check + Core 1 OP_MORPH_XF fused morph+transform offload */
                const uint32_t orig_vl0 = rd32(g + mdl);
                const uint32_t dfn = rd32(g + 0x01D19C0Cu);
                int did_fast_3990 = 0, did_morph_vj = 0;
                uint32_t ma1 = 0u, ma2 = 0u, ma3 = 0u, ma4 = 0u;
                float mframe = 0.0f;
                if (!orig_vl0) {
                    wr32(g + out_slot, 0u);
                    did_fast_3990 = 1;
                } else {
                    const uint32_t sc0 = rd32(g + 0x01D19C5Cu);
                    const uint8_t dl = g[sc0 + 0x20u];
                    uint32_t idx = rd32(g + sc0 + 0x1Cu);
                    const uint32_t carr = rd32(g + sc0 + 0x0Cu), narr = rd32(g + sc0 + 0x10u);
                    if (dl & 0x10u) { ma1 = rd32(g + carr + 4u * idx); if (ma1) ma2 = rd32(g + narr + 4u * idx); idx++; }
                    if (dl & 0x20u) { ma3 = rd32(g + carr + 4u * idx); if (ma3) ma4 = rd32(g + narr + 4u * idx); idx++; }
                    mframe = ldf(g + sc0 + 0x14u);
                    if ((ma1 | ma3) == 0u) {
                        wr32(g + sc0 + 0x1Cu, idx);
                        wr32(g + out_slot, orig_vl0);
                        did_fast_3990 = 1;
                    } else if (rd32(g + 0x01A55844u) == 0u &&
                               (dfn == 0x0042D500u || dfn == 0x0042D650u || dfn == 0x0042E660u)) {
                        if (dfn != 0x0042D500u && (rd32(g + 0x025F02D8u) & 0x100u) &&
                            ldf(g + mdl + 0x14u) > 0.0f && ldf(g + 0x008AF004u) == 0.0f && skn_cull_42f640(g, mdl)) {
                            const uint32_t sc = rd32(g + 0x01D19C5Cu);
                            const uint32_t c0 = rd32(g + sc + 8u) + rd32(g + sc), d0 = rd32(g + sc + 4u);
                            wr32(g + sc, c0); wr32(g + sc + 0x0Cu, c0); wr32(g + sc + 0x10u, d0 + c0); wr32(g + sc + 0x1Cu, 0u);
                            k->eax = (dfn == 0x0042E660u) ? 0u : 0xFFFFFFFFu;
                            k->edi = orig_vl0; k->esi = mdl;
                            did_morph_vj = 2;
                        } else {
                            extern int sa2v_vj_post_morph_vlist(uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, float, uint32_t, int, int, const uint8_t *) __attribute__((weak));
                            extern void *sa2v_ncx_top __attribute__((weak));
                            extern int sa2v_nce_prof __attribute__((weak));
                            extern void *sa2v_rpk_cap __attribute__((weak));
                            extern int sa2v_ncx_nstale __attribute__((weak));
                            extern void sa2v_ncx_stale_call(uint8_t *, uint32_t, int) __attribute__((weak));
                            const int is_shd = rd32(g + 0x01A55798u) != 0u;
                            if (&sa2v_vj_post_morph_vlist &&
                                (!&sa2v_ncx_top || sa2v_ncx_top == NULL) &&
                                (!&sa2v_nce_prof || !sa2v_nce_prof) &&
                                (!&sa2v_rpk_cap || sa2v_rpk_cap == NULL)) {
                                if (&sa2v_ncx_nstale && sa2v_ncx_nstale != 0 && &sa2v_ncx_stale_call)
                                    sa2v_ncx_stale_call(g, mdl, is_shd);
                                if (sa2v_vj_post_morph_vlist(g, orig_vl0, rd32(g + 0x025EFE48u),
                                                             ma1, ma2, ma3, ma4, mframe,
                                                             rd32(g + (uint32_t)(k->ebp + 0x0Cu)),
                                                             is_shd, pc24(k->s), g + rd32(g + 0x01A557FCu))) {
                                    did_morph_vj = 1;
                                }
                            }
                        }
                    }
                }
                if (did_morph_vj == 2) {
                } else if (did_morph_vj == 1) {
                    const uint32_t sc = rd32(g + 0x01D19C5Cu);
                    const uint32_t c0 = rd32(g + sc + 8u) + rd32(g + sc), d0 = rd32(g + sc + 4u);
                    wr32(g + sc, c0); wr32(g + sc + 0x0Cu, c0); wr32(g + sc + 0x10u, d0 + c0); wr32(g + sc + 0x1Cu, 0u);
                    k->eax = 0u; k->edi = orig_vl0; k->esi = mdl;
                    if (rd32(g + mdl + 4u) != 0u) {
                        wr32(g + mdl, 0u);
                        if (!skn_draw_fast(k, mdl, dfn, 0x00784911u)) {
                            k->esp -= 4; wr32(g + k->esp, mdl);
                            skn_call(k, skn_dfn(dfn), dfn, 0x00784911u); MARK(0x784890u);
                            k->esp += 4;
                        }
                        wr32(g + mdl, orig_vl0);
                    }
                } else {
                    if (!did_fast_3990) {
                        k->eax = rd32(g + (uint32_t)(k->ebp + 0x0Cu));
                        k->esp -= 4; wr32(g + k->esp, k->eax);
                        k->ecx = out_slot;
                        k->esp -= 4; wr32(g + k->esp, k->ecx);
                        k->esp -= 4; wr32(g + k->esp, mdl);
                        skn_call(k, sub_783990, 0x00783990u, 0x007848E5u); MARK(0x784890u);
                        k->esp += 0x0Cu;
                    }
                    const uint32_t sc = rd32(g + 0x01D19C5Cu);
                    const uint32_t c0 = rd32(g + sc + 8u) + rd32(g + sc);
                    const uint32_t d0 = rd32(g + sc + 4u);
                    wr32(g + sc, c0); wr32(g + sc + 0x0Cu, c0); wr32(g + sc + 0x10u, d0 + c0); wr32(g + sc + 0x1Cu, 0u);
                    const uint32_t new_vl = rd32(g + out_slot);
                    const uint32_t orig_vl = orig_vl0;
                    k->eax = new_vl; k->edi = orig_vl; k->esi = mdl;
                    wr32(g + mdl, new_vl);
                    if (!skn_draw_fast(k, mdl, dfn, 0x00784911u)) {
                        k->esp -= 4; wr32(g + k->esp, mdl);
                        skn_call(k, skn_dfn(dfn), dfn, 0x00784911u); MARK(0x784890u);
                        k->esp += 4;
                    }
                    wr32(g + mdl, orig_vl);
                }
            } else {
                const uint32_t sc = rd32(g + 0x01D19C5Cu);
                const uint32_t c0 = rd32(g + sc + 8u) + rd32(g + sc);
                const uint32_t d0 = rd32(g + sc + 4u);
                wr32(g + sc, c0); wr32(g + sc + 0x0Cu, c0); wr32(g + sc + 0x10u, d0 + c0); wr32(g + sc + 0x1Cu, 0u);
            }
        } else {
            k->ecx = rd32(g + (uint32_t)(k->ebx + 4u));
            if (k->ecx && !(k->eax & 8u)) {
                const uint32_t dfn = rd32(g + 0x01D19C0Cu);
                if (!skn_draw_fast(k, k->ecx, dfn, 0x00784943u)) {
                    k->esp -= 4; wr32(g + k->esp, k->ecx);
                    skn_call(k, skn_dfn(dfn), dfn, 0x00784943u); MARK(0x784890u);
                    k->esp += 4;
                }
            }
        }
        k->eax = rd32(g + (uint32_t)(k->ebx + 0x2Cu));               /* children */
        if (k->eax) {
            k->ecx = rd32(g + (uint32_t)(k->ebp + 0x0Cu));
            k->esp -= 4; wr32(g + k->esp, k->ecx);
            k->esp -= 4; wr32(g + k->esp, k->eax);
            if (pc24(k->s) && skn_ctx_safe(g)) { k->esp -= 4; wr32(g + k->esp, 0x00784957u); skn_walk_shape(k); }
            else { skn_call(k, tsx_784890, 0x00784890u, 0x00784957u); MARK(0x784890u); }
            k->esp += 8;
        }
        k->esi = rd32(g + 0x01A557FCu);                              /* 0x78495A matrix pop */
        k->eax = k->esi - 0x30u;
        if (k->eax >= rd32(g + 0x0267053Cu)) { k->esi = k->eax; wr32(g + 0x01A557FCu, k->esi); }
        k->ebx = rd32(g + (uint32_t)(k->ebx + 0x30u));
    } while (k->ebx);
    k->edi = rd32(g + k->esp); k->esp += 4;
    k->esi = rd32(g + k->esp); k->esp += 4;
    k->ebx = rd32(g + k->esp); k->esp += 4;
    k->esp = k->ebp;
    k->ebp = rd32(g + k->esp); k->esp += 4;
    k->esp += 4;
}
void *sub_784890(void *state, uint32_t pc, void *memory) {
    if (!sa2v_skel_nat || !pc24((const u8 *)state) || !skn_ctx_safe((const u8 *)memory)) return tsx_784890(state, pc, memory);
    MARK(0x784890u);
    skn_k k; k.s = (u8 *)state; k.g = (u8 *)memory;
    skn_get(&k);
    extern int sa2v_vj_defer_pub __attribute__((weak));
    extern void sa2v_vj_flush_pub(void) __attribute__((weak));
    const int vj_dp_prev = (&sa2v_vj_defer_pub != NULL) ? sa2v_vj_defer_pub : 0;
    if (&sa2v_vj_defer_pub != NULL && !vj_dp_prev) sa2v_vj_defer_pub = 1;
    if (&sa2v_ar_in_skel) sa2v_ar_in_skel++;
    const int wc_own = (skn_wc.mode == 0);
    if (wc_own) skn_wc_begin(k.g, rd32(k.g + k.esp + 4u), 0, 0u);
    skn_walk_shape(&k);
    if (wc_own) skn_wc_end();
    if (&sa2v_ar_in_skel) { sa2v_ar_in_skel--; if (!sa2v_ar_in_skel && &sa2v_ar_chain_invalidate) sa2v_ar_chain_invalidate(); }
    if (&sa2v_vj_defer_pub != NULL && !vj_dp_prev) {
        sa2v_vj_defer_pub = 0;
        if (&sa2v_vj_flush_pub != NULL) sa2v_vj_flush_pub();
    }
    skn_put(&k);
    return memory;
}

/* ---- Native Motion-Link Blending (0x782380 njDrawMotionLink + 0x784E70 njDrawShapeMotionLink + inline 0x782610/0x7824B0/0x784C80/0x784D40/0x42F810/0x784B50) ---- */
static inline int skn_sample_ctx(const u8 *g, uint32_t node, uint32_t ctx, uint32_t fl, float pos[3], uint32_t ang[3], float scl[3]) {
    if (fl & 0x40u) {
        if (fl & 0x400u) return -1;
        for (int i = 0; i < 3; i++) { pos[i] = ldf(g + node + 8u + 4u * (unsigned)i); scl[i] = ldf(g + node + 0x20u + 4u * (unsigned)i); ang[i] = rd32(g + node + 0x14u + 4u * (unsigned)i); }
        return 0;
    }
    extern int sa2v_r24x __attribute__((weak));
    const int lean = (&sa2v_r24x && sa2v_r24x >= 1);
    return skn_sample_motion_cached(g, node, ctx, fl, lean, pos, ang, scl) < 0 ? -1 : 0;
}
static inline void skn_euler_to_quat(const u8 *g, const uint32_t ang[3], int is_xyz, float q[4], int lean) {
    const uint32_t hx = (uint32_t)((int32_t)ang[0] >> 1), hy = (uint32_t)((int32_t)ang[1] >> 1), hz = (uint32_t)((int32_t)ang[2] >> 1);
    float sx, cx, sy, cy, sz, cz;
    skn_sincos_l(g, hx, &sx, &cx, lean);
    skn_sincos_l(g, hy, &sy, &cy, lean);
    skn_sincos_l(g, hz, &sz, &cz, lean);
    q[0] = (sy * sx) * sz + (cy * cx) * cz;
    if (is_xyz) {
        q[1] = (cy * sx) * cz + (sy * cx) * sz;
        q[2] = (cz * sy) * cx - (sz * cy) * sx;
    } else {
        q[1] = (cy * sx) * cz - (sy * cx) * sz;
        q[2] = (cz * sy) * cx + (sz * cy) * sx;
    }
    q[3] = cy * (cx * sz) - (sx * cz) * sy;
}
static inline void skn_ctx_adv(u8 *g, uint32_t ctx) {
    const uint32_t b = rd32(g + ctx) + rd32(g + (uint32_t)(ctx + 8u));
    wr32(g + ctx, b); wr32(g + (uint32_t)(ctx + 0x0Cu), b); wr32(g + (uint32_t)(ctx + 0x10u), b + rd32(g + (uint32_t)(ctx + 4u)));
    wr32(g + (uint32_t)(ctx + 0x1Cu), 0u);
}
static __attribute__((noinline)) int skn_node_link(skn_k *k, uint32_t node) {
    u8 *g = k->g;
    const uint32_t M = rd32(g + 0x01A557FCu);
    if (!M) return 1;
    const uint32_t fl = rd32(g + node);
    extern int sa2v_r24x __attribute__((weak));
    const int lean = (&sa2v_r24x && sa2v_r24x >= 1);
    const uint32_t c0 = lean ? 0u : skn_csr();
    if (!lean && (c0 & SKN_FMASK)) skn_setcsr(c0 & ~SKN_FMASK);
    float pos1[3], scl1[3], pos2[3], scl2[3];
    uint32_t ang1[3], ang2[3];
    if (skn_sample_ctx(g, node, 0x025EFEA0u, fl, pos1, ang1, scl1) < 0) goto bail;
    if (skn_sample_ctx(g, node, 0x025EFE60u, fl, pos2, ang2, scl2) < 0) goto bail;
    const float rate = ldf(g + 0x01D19BFCu), inv = 1.0f - rate;
    float pos[3], scl[3], q1[4], q2[4], qr[4];
    for (int i = 0; i < 3; i++) {
        pos[i] = pos1[i] * inv + pos2[i] * rate;
        scl[i] = scl1[i] * inv + scl2[i] * rate;
    }
    const int is_xyz = (fl & 0x20u) != 0;
    skn_euler_to_quat(g, ang1, is_xyz, q1, lean);
    skn_euler_to_quat(g, ang2, is_xyz, q2, lean);
    const float dot = q1[0] * q2[0] + q1[1] * q2[1] + q1[2] * q2[2] + q1[3] * q2[3];
    if (dot > 0.0f) { for (int i = 0; i < 4; i++) qr[i] = q1[i] * inv + q2[i] * rate; }
    else            { for (int i = 0; i < 4; i++) qr[i] = q1[i] * inv - q2[i] * rate; }
    const float len2 = qr[0] * qr[0] + qr[1] * qr[1] + qr[2] * qr[2] + qr[3] * qr[3];
    if (!(len2 > 1e-20f)) goto bail;
    const float invlen = 1.0f / sqrtf(len2);
    const float qw = qr[0] * invlen, qx = qr[1] * invlen, qy = qr[2] * invlen, qz = qr[3] * invlen;
    float m[12];
    for (int i = 0; i < 12; i++) m[i] = ldf(g + M + 4 * i);
    m[3]  = (m[2] * pos[2] + (m[0] * pos[0] + m[1] * pos[1])) + m[3];
    m[7]  = ((m[4] * pos[0] + m[5] * pos[1]) + m[6] * pos[2]) + m[7];
    m[11] = (m[10] * pos[2] + (m[9] * pos[1] + m[8] * pos[0])) + m[11];
    /* 0x784B50: 0x427970(qx,qy,qz,qw) -> 0x426BA0 transpose -> 0x426E40 right-multiply */
    const float x2 = qx + qx, y2 = qy + qy, z2 = qz + qz;
    const float wx = qw * x2, wy = qw * y2, wz = qw * z2;
    const float xx = qx * x2, xy = qx * y2, xz = qx * z2;
    const float yy = qy * y2, yz = qy * z2, zz = qz * z2;
    const float r00 = 1.0f - (yy + zz), r01 = xy - wz,           r02 = xz + wy;
    const float r10 = xy + wz,          r11 = 1.0f - (xx + zz),  r12 = yz - wx;
    const float r20 = xz - wy,          r21 = yz + wx,           r22 = 1.0f - (xx + yy);
    float o[12];
    for (int i = 0; i < 3; i++) {
        const float a0 = m[4 * i + 0], a1 = m[4 * i + 1], a2 = m[4 * i + 2];
        o[4 * i + 0] = (a0 * r00 + a1 * r10 + a2 * r20) * scl[0];
        o[4 * i + 1] = (a0 * r01 + a1 * r11 + a2 * r21) * scl[1];
        o[4 * i + 2] = (a0 * r02 + a1 * r12 + a2 * r22) * scl[2];
        o[4 * i + 3] = m[4 * i + 3];
    }
    if (!lean) {
        const uint32_t c1 = skn_csr();
        if (c1 != c0) skn_setcsr(c0);
        if (c1 & SKN_FMASK) return 1;
    }
    memcpy(g + M, o, 48);
    wr32(g + 0x025EFE54u, 0x025EFE60u);
    if (!(fl & 0x40u)) { skn_ctx_adv(g, 0x025EFEA0u); skn_ctx_adv(g, 0x025EFE60u); }
    return 0;
bail:
    if (!lean && skn_csr() != c0) skn_setcsr(c0);
    return 1;
}
static inline void skn_shape_link_adv(u8 *g) {   /* inline 0x785630 */
    const uint32_t a1 = rd32(g + 0x01D19C84u) + rd32(g + 0x01D19C8Cu);
    wr32(g + 0x01D19C94u, rd32(g + 0x01D19C88u) + a1);
    wr32(g + 0x01D19C84u, a1); wr32(g + 0x01D19C90u, a1); wr32(g + 0x01D19CA0u, 0u);
    const uint32_t a0 = rd32(g + 0x01D19C60u) + rd32(g + 0x01D19C68u);
    wr32(g + 0x01D19C5Cu, 0x01D19C60u);
    wr32(g + 0x01D19C60u, a0); wr32(g + 0x01D19C6Cu, a0);
    wr32(g + 0x01D19C70u, rd32(g + 0x01D19C64u) + a0); wr32(g + 0x01D19C7Cu, 0u);
}
static int skn_link_safe(const u8 *g) { return skn_ctx_safe_at(g, 0x025EFEA0u) && skn_ctx_safe_at(g, 0x025EFE60u); }
static __attribute__((hot)) void skn_walk_link(skn_k *k) {
    u8 *g = k->g;
    k->esp -= 4; wr32(g + k->esp, k->ebp); k->ebp = k->esp;
    k->esp &= ~7u;
    k->esp -= 4; wr32(g + k->esp, k->ecx);
    k->esp -= 4; wr32(g + k->esp, k->ebx);
    k->ebx = rd32(g + (uint32_t)(k->ebp + 8u));
    k->esp -= 4; wr32(g + k->esp, k->esi);
    k->esi = rd32(g + 0x01A557FCu);
    k->esp -= 4; wr32(g + k->esp, k->edi);
    do {
        k->eax = k->esi + 0x30u;
        if (k->eax <= rd32(g + 0x02670588u)) {
            memcpy(g + k->eax, g + k->esi, 0x30);
            k->ecx = 0; k->edi = k->esi + 0x60u;
            wr32(g + 0x01A557FCu, k->eax);
        }
        if (!skn_wc_step(g, k->ebx, 1)) {
            if (!pc24(k->s) || skn_node_link(k, k->ebx) == 1) {
                skn_wc.mode = 0;
                k->esp -= 4; wr32(g + k->esp, k->ebx);
                skn_call(k, sub_782610, 0x00782610u, 0x007823B2u); MARK(0x782380u);
                k->esp += 4;
            } else {
                skn_wc_record(g);
            }
        }
        const uint32_t wc_idx = (skn_wc.mode == 2 && skn_wc.bidx > 0u) ? (skn_wc.bidx - 1u) : 0u;
        skn_wc.node_mut = 0;
        k->eax = rd32(g + 0x01A55834u);
        if (k->eax) {
            if (k->eax == 0x0072E360u) {
                if (k->ebx == rd32(g + 0x01DE9C1Cu)) memcpy(g + 0x01A51B7Cu, g + rd32(g + 0x01A557FCu), 0x30);
            } else if (k->eax == 0x0071EAA0u) {
                if (!skn_cb_noop(g, 0x0071EAA0u, k->ebx)) skn_cb_71eaa0(g, k->ebx);
            } else if (k->eax == 0x0071F5E0u) {
                if (!skn_cb_noop(g, 0x0071F5E0u, k->ebx)) skn_cb_71f5e0(g, k->ebx);
            } else if (k->eax == 0x007304D0u) {
                if (!skn_cb_noop(g, 0x007304D0u, k->ebx)) skn_cb_7304d0(g, k->ebx);
            } else if (k->eax == 0x0072EAA0u) {
                if (!skn_cb_noop(g, 0x0072EAA0u, k->ebx)) skn_cb_72eaa0(g, k->ebx);
            } else if (k->eax == 0x00744020u) {
                if (!skn_cb_noop(g, 0x00744020u, k->ebx)) skn_cb_744020(g, k->ebx);
            } else if (k->eax == 0x00747940u) {
                if (!skn_cb_noop(g, 0x00747940u, k->ebx)) skn_cb_747940(g, k->ebx);
            } else if (k->eax == 0x007315E0u) {
                if (!skn_cb_noop(g, 0x007315E0u, k->ebx)) skn_cb_7315e0(g, k->ebx);
            } else if (k->eax == 0x00509A00u) {
                skn_cb_509a00(g, k->ebx);
            } else if (k->eax == 0x004A5F20u) {
                skn_cb_4a5f20(k, k->ebx);
            } else if (k->eax == 0x0067F520u) {
                skn_cb_67f520(k, k->ebx);
            } else if (k->eax == 0x004FF7D0u) {
                if (k->ebx == 0x014B5E14u || k->ebx == 0x014B953Cu || k->ebx == 0x014BC974u) {
                    const uint32_t mp = rd32(g + 0x01A557FCu);
                    const uint32_t dst = rd32(g + 0x019F3CACu) + 0x88u;
                    float M[12], invV[12], v[3], o[3];
                    memcpy(M, g + mp, 48);
                    memcpy(invV, g + 0x019F3DA0u, 48);
                    const float x = ldf(g + 0x00C64B44u), yz = ldf(g + 0x008AF004u);
                    skn_r73_pt(M, x, yz, yz, v);
                    skn_r73_pt(invV, v[0], v[1], v[2], o);
                    skn_r73_st3(g, dst, o);
                }
            } else if (!skn_cb_noop(g, k->eax, k->ebx)) {
                skn_wc.mode = 0;
                if (&sa2v_ar_chain_invalidate) sa2v_ar_chain_invalidate();
                k->esp -= 4; wr32(g + k->esp, k->ebx);
                skn_call(k, 0, k->eax, 0x007823C1u); MARK(0x782380u);
                k->esp += 4;
            }
        }
        const int wc_mut = (skn_wc.mode == 2 && skn_wc.node_mut);
        skn_wc.node_mut = 0;
        float wc_mpost[12];
        if (wc_mut) memcpy(wc_mpost, g + rd32(g + 0x01A557FCu), 48u);
        k->eax = rd32(g + (uint32_t)(k->ebx + 4u));
        if (k->eax && !(g[k->ebx] & 8u)) {
            const uint32_t dfn = rd32(g + 0x01D19C0Cu);
            if (!skn_draw_fast(k, k->eax, dfn, 0x007823D7u)) {
                k->esp -= 4; wr32(g + k->esp, k->eax);
                skn_call(k, skn_dfn(dfn), dfn, 0x007823D7u); MARK(0x782380u);
                k->esp += 4;
            }
        }
        k->eax = rd32(g + (uint32_t)(k->ebx + 0x2Cu));
        if (k->eax) {
            float sv_delta[12]; int did_rebase = 0;
            if (wc_mut && skn_wc.mode == 2) {
                float inv_bm[12];
                if (skn_inv3x4(skn_wc.e->bm[wc_idx], inv_bm)) {
                    memcpy(sv_delta, skn_wc.delta, 48u);
                    skn_mul3x4_neon(skn_wc.delta, wc_mpost, inv_bm);
                    did_rebase = 1;
                } else {
                    skn_wc.mode = 0;
                }
            }
            k->esp -= 4; wr32(g + k->esp, k->eax);
            if (pc24(k->s) && skn_link_safe(g)) { k->esp -= 4; wr32(g + k->esp, 0x007823E7u); skn_walk_link(k); }
            else { skn_call(k, tsx_782380, 0x00782380u, 0x007823E7u); MARK(0x782380u); }
            k->esp += 4;
            if (did_rebase) memcpy(skn_wc.delta, sv_delta, 48u);
        }
        k->esi = rd32(g + 0x01A557FCu);
        k->eax = k->esi - 0x30u;
        if (k->eax >= rd32(g + 0x0267053Cu)) { k->esi = k->eax; wr32(g + 0x01A557FCu, k->esi); }
        k->ebx = rd32(g + (uint32_t)(k->ebx + 0x30u));
    } while (k->ebx);
    k->edi = rd32(g + k->esp); k->esp += 4;
    k->esi = rd32(g + k->esp); k->esp += 4;
    k->ebx = rd32(g + k->esp); k->esp += 4;
    k->esp = k->ebp;
    k->ebp = rd32(g + k->esp); k->esp += 4;
    k->esp += 4;
}
void *sub_782380(void *state, uint32_t pc, void *memory) {
    if (!sa2v_skel_nat || !pc24((const u8 *)state) || !skn_link_safe((const u8 *)memory)) return tsx_782380(state, pc, memory);
    MARK(0x782380u);
    skn_k k; k.s = (u8 *)state; k.g = (u8 *)memory;
    skn_get(&k);
    extern int sa2v_vj_defer_pub __attribute__((weak));
    extern void sa2v_vj_flush_pub(void) __attribute__((weak));
    const int vj_dp_prev = (&sa2v_vj_defer_pub != NULL) ? sa2v_vj_defer_pub : 0;
    if (&sa2v_vj_defer_pub != NULL && !vj_dp_prev) sa2v_vj_defer_pub = 1;
    if (&sa2v_ar_in_skel) sa2v_ar_in_skel++;
    const int wc_own = (skn_wc.mode == 0);
    if (wc_own) skn_wc_begin(k.g, rd32(k.g + k.esp + 4u), 1, rd32(k.g + 0x01A55834u));
    skn_walk_link(&k);
    if (wc_own) skn_wc_end();
    if (&sa2v_ar_in_skel) { sa2v_ar_in_skel--; if (!sa2v_ar_in_skel && &sa2v_ar_chain_invalidate) sa2v_ar_chain_invalidate(); }
    if (&sa2v_vj_defer_pub != NULL && !vj_dp_prev) {
        sa2v_vj_defer_pub = 0;
        if (&sa2v_vj_flush_pub != NULL) sa2v_vj_flush_pub();
    }
    skn_put(&k);
    return memory;
}
static __attribute__((hot)) void skn_walk_shape_link(skn_k *k) {
    u8 *g = k->g;
    k->esp -= 4; wr32(g + k->esp, k->ebp); k->ebp = k->esp;
    k->esp &= ~7u;
    k->esp -= 4; wr32(g + k->esp, k->ecx);
    const uint32_t out_slot = k->esp;
    k->esp -= 4; wr32(g + k->esp, k->ebx);
    k->ebx = rd32(g + (uint32_t)(k->ebp + 8u));
    k->esp -= 4; wr32(g + k->esp, k->esi);
    k->esi = rd32(g + 0x01A557FCu);
    k->esp -= 4; wr32(g + k->esp, k->edi);
    do {
        k->eax = k->esi + 0x30u;
        if (k->eax <= rd32(g + 0x02670588u)) {
            memcpy(g + k->eax, g + k->esi, 0x30);
            k->ecx = 0; k->edi = k->esi + 0x60u;
            wr32(g + 0x01A557FCu, k->eax);
        }
        if (!skn_wc_step(g, k->ebx, 1)) {
            if (!pc24(k->s) || skn_node_link(k, k->ebx) == 1) {
                skn_wc.mode = 0;
                k->esp -= 4; wr32(g + k->esp, k->ebx);
                skn_call(k, sub_782610, 0x00782610u, 0x00784EA2u); MARK(0x784E70u);
                k->esp += 4;
            } else {
                skn_wc_record(g);
            }
        }
        k->eax = rd32(g + k->ebx);
        if (!(k->eax & 0x80u)) {
            const uint32_t mdl = rd32(g + (uint32_t)(k->ebx + 4u));
            k->esi = mdl;
            if (mdl && !(k->eax & 8u)) {
                /* Wave 34B: inline 0x7856A0 no-morph check + frustum cull + Core 1 OP_MORPH_LINK_XF offload */
                const uint32_t orig_vl0 = rd32(g + mdl);
                const uint32_t dfn = rd32(g + 0x01D19C0Cu);
                int did_fast_56a0 = 0, did_morph_vj = 0;
                if (!orig_vl0) {
                    wr32(g + out_slot, 0u);
                    did_fast_56a0 = 1;
                } else {
                    const uint8_t f1 = g[0x01D19CA4u], f0 = g[0x01D19C80u];
                    const uint32_t c1 = rd32(g + 0x01D19C90u), nc1 = rd32(g + 0x01D19C94u); uint32_t i1 = rd32(g + 0x01D19CA0u);
                    const uint32_t c0 = rd32(g + 0x01D19C6Cu), nc0 = rd32(g + 0x01D19C70u); uint32_t i0 = rd32(g + 0x01D19C7Cu);
                    uint32_t p1 = 0u, np1 = 0u, n1 = 0u, nn1 = 0u;
                    uint32_t p0 = 0u, np0 = 0u, n0 = 0u, nn0 = 0u;
                    if (f1 & 0x10u) { p1 = rd32(g + c1 + 4u * i1); if (p1) np1 = rd32(g + nc1 + 4u * i1); i1++; }
                    if (f1 & 0x20u) { n1 = rd32(g + c1 + 4u * i1); if (n1) nn1 = rd32(g + nc1 + 4u * i1); i1++; }
                    if (f0 & 0x10u) { p0 = rd32(g + c0 + 4u * i0); if (p0) np0 = rd32(g + nc0 + 4u * i0); i0++; }
                    if (f0 & 0x20u) { n0 = rd32(g + c0 + 4u * i0); if (n0) nn0 = rd32(g + nc0 + 4u * i0); i0++; }
                    if ((p1 | n1 | p0 | n0) == 0u) {
                        wr32(g + 0x01D19CA0u, i1);
                        wr32(g + 0x01D19C5Cu, 0x01D19C60u);
                        wr32(g + 0x01D19C7Cu, i0);
                        wr32(g + out_slot, orig_vl0);
                        did_fast_56a0 = 1;
                    } else if (rd32(g + 0x01A55844u) == 0u &&
                               (dfn == 0x0042D500u || dfn == 0x0042D650u || dfn == 0x0042E660u)) {
                        if (dfn != 0x0042D500u && (rd32(g + 0x025F02D8u) & 0x100u) &&
                            ldf(g + mdl + 0x14u) > 0.0f && ldf(g + 0x008AF004u) == 0.0f && skn_cull_42f640(g, mdl)) {
                            wr32(g + 0x01D19CA0u, i1);
                            wr32(g + 0x01D19C5Cu, 0x01D19C60u);
                            wr32(g + 0x01D19C7Cu, i0);
                            skn_shape_link_adv(g);
                            k->eax = (dfn == 0x0042E660u) ? 0u : 0xFFFFFFFFu;
                            k->edi = orig_vl0; k->esi = mdl;
                            did_morph_vj = 2;
                        } else {
                            extern int sa2v_vj_post_morph_link_vlist(uint8_t *, uint32_t, uint32_t,
                                uint32_t, uint32_t, uint32_t, uint32_t, float,
                                uint32_t, uint32_t, uint32_t, uint32_t, float,
                                float, uint32_t, int, int, const uint8_t *) __attribute__((weak));
                            extern void *sa2v_ncx_top __attribute__((weak));
                            extern int sa2v_nce_prof __attribute__((weak));
                            extern void *sa2v_rpk_cap __attribute__((weak));
                            extern int sa2v_ncx_nstale __attribute__((weak));
                            extern void sa2v_ncx_stale_call(uint8_t *, uint32_t, int) __attribute__((weak));
                            const int is_shd = rd32(g + 0x01A55798u) != 0u;
                            if (&sa2v_vj_post_morph_link_vlist &&
                                (!&sa2v_ncx_top || sa2v_ncx_top == NULL) &&
                                (!&sa2v_nce_prof || !sa2v_nce_prof) &&
                                (!&sa2v_rpk_cap || sa2v_rpk_cap == NULL)) {
                                if (&sa2v_ncx_nstale && sa2v_ncx_nstale != 0 && &sa2v_ncx_stale_call)
                                    sa2v_ncx_stale_call(g, mdl, is_shd);
                                if (sa2v_vj_post_morph_link_vlist(g, orig_vl0, rd32(g + 0x025EFE48u),
                                        p0, np0, n0, nn0, ldf(g + 0x01D19C74u),
                                        p1, np1, n1, nn1, ldf(g + 0x01D19C98u),
                                        ldf(g + 0x01D19BF8u), rd32(g + (uint32_t)(k->ebp + 0x0Cu)),
                                        is_shd, pc24(k->s), g + rd32(g + 0x01A557FCu))) {
                                    wr32(g + 0x01D19CA0u, i1);
                                    wr32(g + 0x01D19C5Cu, 0x01D19C60u);
                                    wr32(g + 0x01D19C7Cu, i0);
                                    did_morph_vj = 1;
                                }
                            }
                        }
                    }
                }
                if (did_morph_vj == 2) {
                } else if (did_morph_vj == 1) {
                    skn_shape_link_adv(g);
                    k->eax = 0u; k->edi = orig_vl0; k->esi = mdl;
                    if (rd32(g + mdl + 4u) != 0u) {
                        wr32(g + mdl, 0u);
                        if (!skn_draw_fast(k, mdl, dfn, 0x00784EDCu)) {
                            k->esp -= 4; wr32(g + k->esp, mdl);
                            skn_call(k, skn_dfn(dfn), dfn, 0x00784EDCu); MARK(0x784E70u);
                            k->esp += 4;
                        }
                        wr32(g + mdl, orig_vl0);
                    }
                } else {
                    if (!did_fast_56a0) {
                        k->eax = rd32(g + (uint32_t)(k->ebp + 0x0Cu));
                        k->esp -= 4; wr32(g + k->esp, k->eax);
                        k->esp -= 4; wr32(g + k->esp, out_slot);
                        k->esp -= 4; wr32(g + k->esp, mdl);
                        skn_call(k, sub_7856a0, 0x007856A0u, 0x00784EC5u); MARK(0x784E70u);
                        k->esp += 0x0Cu;
                    }
                    skn_shape_link_adv(g);
                    const uint32_t new_vl = rd32(g + out_slot);
                    const uint32_t orig_vl = rd32(g + mdl);
                    k->edx = new_vl; k->edi = orig_vl; k->esi = mdl;
                    wr32(g + mdl, new_vl);
                    if (!skn_draw_fast(k, mdl, dfn, 0x00784EDCu)) {
                        k->esp -= 4; wr32(g + k->esp, mdl);
                        skn_call(k, skn_dfn(dfn), dfn, 0x00784EDCu); MARK(0x784E70u);
                        k->esp += 4;
                    }
                    wr32(g + mdl, orig_vl);
                }
            } else {
                skn_shape_link_adv(g);
            }
        } else {
            k->ecx = rd32(g + (uint32_t)(k->ebx + 4u));
            if (k->ecx && !(k->eax & 8u)) {
                const uint32_t dfn = rd32(g + 0x01D19C0Cu);
                if (!skn_draw_fast(k, k->ecx, dfn, 0x00784EF9u)) {
                    k->esp -= 4; wr32(g + k->esp, k->ecx);
                    skn_call(k, skn_dfn(dfn), dfn, 0x00784EF9u); MARK(0x784E70u);
                    k->esp += 4;
                }
            }
        }
        k->eax = rd32(g + (uint32_t)(k->ebx + 0x2Cu));
        if (k->eax) {
            k->ecx = rd32(g + (uint32_t)(k->ebp + 0x0Cu));
            k->esp -= 4; wr32(g + k->esp, k->ecx);
            k->esp -= 4; wr32(g + k->esp, k->eax);
            if (pc24(k->s) && skn_link_safe(g)) { k->esp -= 4; wr32(g + k->esp, 0x00784F0Du); skn_walk_shape_link(k); }
            else { skn_call(k, tsx_784e70, 0x00784E70u, 0x00784F0Du); MARK(0x784E70u); }
            k->esp += 8;
        }
        k->esi = rd32(g + 0x01A557FCu);
        k->eax = k->esi - 0x30u;
        if (k->eax >= rd32(g + 0x0267053Cu)) { k->esi = k->eax; wr32(g + 0x01A557FCu, k->esi); }
        k->ebx = rd32(g + (uint32_t)(k->ebx + 0x30u));
    } while (k->ebx);
    k->edi = rd32(g + k->esp); k->esp += 4;
    k->esi = rd32(g + k->esp); k->esp += 4;
    k->ebx = rd32(g + k->esp); k->esp += 4;
    k->esp = k->ebp;
    k->ebp = rd32(g + k->esp); k->esp += 4;
    k->esp += 4;
}
void *sub_784e70(void *state, uint32_t pc, void *memory) {
    if (!sa2v_skel_nat || !pc24((const u8 *)state) || !skn_link_safe((const u8 *)memory)) return tsx_784e70(state, pc, memory);
    MARK(0x784E70u);
    skn_k k; k.s = (u8 *)state; k.g = (u8 *)memory;
    skn_get(&k);
    extern int sa2v_vj_defer_pub __attribute__((weak));
    extern void sa2v_vj_flush_pub(void) __attribute__((weak));
    const int vj_dp_prev = (&sa2v_vj_defer_pub != NULL) ? sa2v_vj_defer_pub : 0;
    if (&sa2v_vj_defer_pub != NULL && !vj_dp_prev) sa2v_vj_defer_pub = 1;
    if (&sa2v_ar_in_skel) sa2v_ar_in_skel++;
    const int wc_own = (skn_wc.mode == 0);
    if (wc_own) skn_wc_begin(k.g, rd32(k.g + k.esp + 4u), 1, 0u);
    skn_walk_shape_link(&k);
    if (wc_own) skn_wc_end();
    if (&sa2v_ar_in_skel) { sa2v_ar_in_skel--; if (!sa2v_ar_in_skel && &sa2v_ar_chain_invalidate) sa2v_ar_chain_invalidate(); }
    if (&sa2v_vj_defer_pub != NULL && !vj_dp_prev) {
        sa2v_vj_defer_pub = 0;
        if (&sa2v_vj_flush_pub != NULL) sa2v_vj_flush_pub();
    }
    skn_put(&k);
    return memory;
}
#if defined(__arm__)
/* Wave 16: Native GC-model motion tree walk 0x780920 (called by 0x7808B0 for Dry Lagoon turtles 0x642060, Metal Harbor, etc.).
 * Exact 1:1 port of 0x780920..0x7809AD reusing inline skn_node() bone transforms + native sub_42d790. */
static void skn_walk_gc(skn_k *k) {
    u8 *g = k->g;
    k->esp -= 4; wr32(g + k->esp, k->ebp); k->ebp = k->esp;
    k->esp &= ~7u;
    k->esp -= 4; wr32(g + k->esp, k->ecx);
    k->esp -= 4; wr32(g + k->esp, k->ebx);
    k->ebx = rd32(g + (uint32_t)(k->ebp + 8u));
    k->esp -= 4; wr32(g + k->esp, k->esi);
    k->esi = rd32(g + 0x01A557FCu);
    k->esp -= 4; wr32(g + k->esp, k->edi);
    do {
        k->eax = k->esi + 0x30u;
        if (k->eax <= rd32(g + 0x02670588u)) {
            memcpy(g + k->eax, g + k->esi, 0x30);
            k->ecx = 0; k->edi = k->esi + 0x60u;
            wr32(g + 0x01A557FCu, k->eax);
        }
        k->esi = k->ebx;
        if (!skn_wc_step(g, k->ebx, 0)) {
            if (!pc24(k->s) || skn_node(k, k->ebx) == 1) { skn_wc.mode = 0; skn_call(k, sub_781a20, 0x00781A20u, 0x00780953u); }
            else skn_wc_record(g);
        }
        int cb_ran = 0;
        k->eax = rd32(g + 0x01D19C48u);
        if (k->eax) {
            if (k->eax == 0x005D0330u && k->ebx != 0x01116F90u && k->ebx != 0x0110AEC0u) {
                /* Wave 19: Big Foot/Hot Shot/Flying Dog node callback 0x5D0330 is an exact no-op on 18/20 nodes */
            } else {
                skn_wc.mode = 0;
                k->esp -= 4; wr32(g + k->esp, k->ebx);
                skn_call(k, 0, k->eax, 0x0078095Fu);
                k->esp += 4;
                cb_ran = 1;
            }
        }
        k->eax = rd32(g + (uint32_t)(k->ebx + 4u));
        if (k->eax && !(g[k->ebx] & 8u)) {
            k->esp -= 4; wr32(g + k->esp, k->eax);
            skn_call(k, sub_42d790, 0x0042D790u, 0x00780974u);
            k->esp += 4;
        }
        /* Wave 19/33: Big Foot/Hot Shot/Flying Dog & Dry Lagoon KAME (0x00E071D0) Pass 2 set NJD_EVAL_BREAK (0x10) on root intending NOT to redraw limbs a 2nd time! */
        const int skip_ch = ((g[k->ebx] & 0x10u) != 0u && rd32(g + 0x01D19C48u) == 0u &&
                             (k->ebx == 0x00E071D0u || (uint32_t)((int16_t)(rd32(g + 0x01934B70u) & 0xFFFFu) - 0x3C) <= 2u));
        k->eax = skip_ch ? 0u : rd32(g + (uint32_t)(k->ebx + 0x2Cu));
        if (k->eax) {
            k->esp -= 4; wr32(g + k->esp, k->eax);
            if (pc24(k->s) && (!cb_ran || skn_ctx_safe(g))) { k->esp -= 4; wr32(g + k->esp, 0x00780984u); skn_walk_gc(k); }
            else skn_call(k, __real_sub_780920, 0x00780920u, 0x00780984u);
            k->esp += 4;
        }
        k->esi = rd32(g + 0x01A557FCu);
        k->eax = k->esi - 0x30u;
        if (k->eax >= rd32(g + 0x0267053Cu)) { k->esi = k->eax; wr32(g + 0x01A557FCu, k->esi); }
        k->ebx = rd32(g + (uint32_t)(k->ebx + 0x30u));
    } while (k->ebx);
    k->edi = rd32(g + k->esp); k->esp += 4;
    k->esi = rd32(g + k->esp); k->esp += 4;
    k->ebx = rd32(g + k->esp); k->esp += 4;
    k->esp = k->ebp;
    k->ebp = rd32(g + k->esp); k->esp += 4;
    k->esp += 4;
}
void *__wrap_sub_780920(void *state, uint32_t pc, void *memory) {
    if (!sa2v_skel_nat || !pc24((const u8 *)state) || !skn_ctx_safe((const u8 *)memory)) return __real_sub_780920(state, pc, memory);
    MARK(0x780920u);
    skn_k k; k.s = (u8 *)state; k.g = (u8 *)memory;
    skn_get(&k);
    const uint32_t cb_cur = rd32(k.g + 0x01D19C48u);
    const int wc_own = (skn_wc.mode == 0 && cb_cur == 0u);
    if (wc_own) skn_wc_begin(k.g, rd32(k.g + k.esp + 4u), 0, 0u);
    skn_walk_gc(&k);
    if (wc_own) skn_wc_end();
    skn_put(&k);
    return memory;
}
/* Wave 19: Native blended GC-model motion tree walk 0x7A4A20 (Big Foot, Hot Shot, Flying Dog, Mech bosses) */
static __attribute__((hot)) void skn_walk_gc_link(skn_k *k) {
    u8 *g = k->g;
    k->esp -= 4; wr32(g + k->esp, k->ecx);
    k->esp -= 4; wr32(g + k->esp, k->ebx);
    k->ebx = rd32(g + (uint32_t)(k->esp + 0x0Cu));
    k->esp -= 4; wr32(g + k->esp, k->esi);
    k->esi = rd32(g + 0x01A557FCu);
    k->esp -= 4; wr32(g + k->esp, k->edi);
    do {
        k->eax = k->esi + 0x30u;
        if (k->eax <= rd32(g + 0x02670588u)) {
            memcpy(g + k->eax, g + k->esi, 0x30);
            k->ecx = 0; k->edi = k->esi + 0x60u;
            wr32(g + 0x01A557FCu, k->eax);
        }
        if (!pc24(k->s) || skn_node_link(k, k->ebx) == 1) {
            k->esp -= 4; wr32(g + k->esp, k->ebx);
            skn_call(k, sub_782610, 0x00782610u, 0x007A4A4Fu); MARK(0x7A4A20u);
            k->esp += 4;
        }
        int cb_ran = 0;
        k->eax = rd32(g + 0x01D19C48u);
        if (k->eax) {
            if (k->eax == 0x005D0330u && k->ebx != 0x01116F90u && k->ebx != 0x0110AEC0u) {
                /* exact no-op on 18/20 nodes */
            } else {
                k->esp -= 4; wr32(g + k->esp, k->ebx);
                skn_call(k, 0, k->eax, 0x007A4A5Eu); MARK(0x7A4A20u);
                k->esp += 4;
                cb_ran = 1;
            }
        }
        k->eax = rd32(g + (uint32_t)(k->ebx + 4u));
        if (k->eax && !(g[k->ebx] & 8u)) {
            k->esp -= 4; wr32(g + k->esp, k->eax);
            skn_call(k, sub_42d790, 0x0042D790u, 0x007A4A73u); MARK(0x7A4A20u);
            k->esp += 4;
        }
        const int skip_ch = ((g[k->ebx] & 0x10u) != 0u && rd32(g + 0x01D19C48u) == 0u &&
                             (uint32_t)((int16_t)(rd32(g + 0x01934B70u) & 0xFFFFu) - 0x3C) <= 2u);
        k->eax = skip_ch ? 0u : rd32(g + (uint32_t)(k->ebx + 0x2Cu));
        if (k->eax) {
            k->esp -= 4; wr32(g + k->esp, k->eax);
            if (pc24(k->s) && (!cb_ran || skn_link_safe(g))) { k->esp -= 4; wr32(g + k->esp, 0x007A4A83u); skn_walk_gc_link(k); }
            else { skn_call(k, __real_sub_7a4a20, 0x007A4A20u, 0x007A4A83u); MARK(0x7A4A20u); }
            k->esp += 4;
        }
        k->esi = rd32(g + 0x01A557FCu);
        k->eax = k->esi - 0x30u;
        if (k->eax >= rd32(g + 0x0267053Cu)) { k->esi = k->eax; wr32(g + 0x01A557FCu, k->esi); }
        k->ebx = rd32(g + (uint32_t)(k->ebx + 0x30u));
    } while (k->ebx);
    k->edi = rd32(g + k->esp); k->esp += 4;
    k->esi = rd32(g + k->esp); k->esp += 4;
    k->ebx = rd32(g + k->esp); k->esp += 4;
    k->ecx = rd32(g + k->esp); k->esp += 4;
    k->esp += 4;
}
void *__wrap_sub_7a4a20(void *state, uint32_t pc, void *memory) {
    if (!sa2v_skel_nat || !pc24((const u8 *)state) || !skn_link_safe((const u8 *)memory)) return __real_sub_7a4a20(state, pc, memory);
    MARK(0x7A4A20u);
    skn_k k; k.s = (u8 *)state; k.g = (u8 *)memory;
    skn_get(&k);
    skn_walk_gc_link(&k);
    skn_put(&k);
    return memory;
}
#endif
#endif

extern uint64_t sa2v_relax_nframes(void) __attribute__((weak));
void sa2v_skelprof_dump(void (*sink)(const char *)) {
    if (!sink || !sa2v_skel_prof) return;
    double c = 0; { const uint64_t t0 = skp_now(); for (int i = 0; i < 4096; i++) (void)skp_now(); c = (double)(skp_now() - t0) / 4097.0; }
    const double fr = (&sa2v_relax_nframes && sa2v_relax_nframes()) ? (double)sa2v_relax_nframes() : 1.0;
    char b[700];
    snprintf(b, sizeof b, "SKELPROF clock %.2f us/read, %.0f frames; per depth-0 walk row keyed by the node callback [0x1A55834] (ms per frame, clock cost of its own reads removed):", c / 1e3, fr); sink(b);
    for (int i = 0; i < skp_nrows; i++) {
        const skp_row *r = &skp_rows[i];
        if (!r->walks) continue;
        const double wr = (double)r->walks, nd = (double)(r->nodes ? r->nodes : 1);
        const double inner = (double)r->reads * c;   /* all reads of the row, an upper bound of what sits inside t_walk */
        snprintf(b, sizeof b, "SKELPROF cb %08x: walks %llu (%.2f/frame) nodes/walk %.1f (callback nodes %.1f, draws %.1f, guest-math nodes %.2f) | walk %.3f ms/frame (%.1f us/walk, minus own reads %.1f) | math %.3f cb %.3f draw %.3f ms/frame (%.2f / %.2f / %.2f us per node, reads not removed)",
            r->cb, (unsigned long long)r->walks, r->walks / fr, (double)r->nodes / wr, (double)r->n_cb / wr, (double)r->n_draw / wr, (double)r->n_guest_math / wr,
            (double)r->t_walk / 1e6 / fr, (double)r->t_walk / 1e3 / wr, ((double)r->t_walk - inner / (double)(r->walks ? 1 : 1)) / 1e3 / wr,
            (double)r->t_math / 1e6 / fr, (double)r->t_cb / 1e6 / fr, (double)r->t_draw / 1e6 / fr, (double)r->t_math / 1e3 / nd, (double)r->t_cb / 1e3 / nd, (double)r->t_draw / 1e3 / nd);
        sink(b);
    }
}
