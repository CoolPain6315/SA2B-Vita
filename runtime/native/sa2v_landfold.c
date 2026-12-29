/* sa2v_landfold.c: land model matrix chain, native and (optionally) folded (helper land-elim, branch land-elim,
 * 2026-10-29; docs/LAND_ELIM.md). Hooked from the x86c bodies in sa2v_native_logic.c:
 *   body_42b5a0 at 0x42B5D9 (after the sphere-cull decision)  -> sa2v_lf_42b5a0()   (both modes)
 * and from the land walk's x86c body sub_492970 (sa2v_native_ninja2.c) at its calls of 0x427470 (ret 0x493FB6) and the
 * rotations 0x427680 / 0x4275B0 / 0x4274E0 (ret 0x493FCF / 0x493FE9 / 0x494002): sa2v_lf_translate() / sa2v_lf_rot() replace
 * the call when they return 1 (mode 2 only; the leaf-direct path of the CALL macro is skipped with it).
 *
 * run.cfg land_fold= (env SA2V_LAND_FOLD on the host):
 *   0  stock.
 *   1  EXACT: 0x42B5A0's matrix chain (0x41FDE0 / 0x424350 / 0x427040 / 0x427090 / 0x426BF0 / 0x426E40 x2 / 0x426BF0) computed
 *      natively in the guest's operation order and rounding (transposes are copies; the inverse is sa2v_native_ninja2.c's
 *      transcribed inv_core; the 3x4 multiply is its mm_f/mm_d). Same guest writes (0x1AF1160, 0x1AF14E0, rs+328h, the flag
 *      word, the matrices the COM constant calls read), same three constant calls (wrapper 0x866DE0: VS c0-3, PS c100-103,
 *      VS c12-15). Dead stack frames of the replaced callees are not written. Then the x86c body continues at 0x42B6DD
 *      (0x42BFF0 cache reset + shader select, 0x42BED0).
 *   2  FOLDED (rounding-level, R10.9: off in releases until Jast approves): mode 1 plus
 *      (a) the land walk's translate + Rz + Ry + Rx on the matrix stack top replaced by top = V x E, E = T(pos) Rz Ry Rx
 *          built once per object (cache keyed by the object address, validated on its 6 words every use);
 *      (b) the second inverse of 0x427040 (inverse of the transposed matrix) replaced by the first inverse's rows.
 *   5  verify mode 1: stock runs; the native results are compared with the stock's (guest memory + FE constants): mismatching
 *      words (must be 0).
 *   6  verify mode 2: stock runs; the folded top matrix and the mode-2 chain are compared with the stock's: max abs / rel
 *      deltas, and a vertex-displacement bound per model (|dR|max * 3 * radius + |dt|max) for the report.
 * Live-switchable 0/1/2 at a frame boundary (nothing is kept between models but the E cache, which is validated on use).
 * Preconditions per model: land pass (sa2v_cdw_land > 0), the FE direct-call conditions of chunkdraw (cdw_866de0 route). */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("fp-contract=off")
#endif
#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_ESP VITA_ESP
#  define N_CW  VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_ESP HOST_ESP
#  define N_CW  HOST_FPU_CW
#endif
typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) {   /* as the x87 stores it: a NaN comes out quiet */
    uint32_t u; memcpy(&u, &v, 4);
    if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u;
    wr32(p, u);
}
static inline float qf(float v) { uint32_t u; memcpy(&u, &v, 4); if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u; memcpy(&v, &u, 4); return v; }
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
#include "sa2v_native_trig.h"   /* njSin / njCos (the game's tables) for the folded E */

/* from sa2v_native_ninja2.c (exported for this file) */
void sa2v_ninja2_inverse(const u8 *in16, u8 *out16, int p24, const u8 *g);     /* 0x424FF0: out = inverse(in), the guest's fallback on failure */
void sa2v_ninja2_mul34(const u8 *a12, const u8 *b12, u8 *o12, int p24);        /* 0x426E40: o = a x b (3x4 affine, the guest's add order) */
/* from sa2v_chunkdraw.c */
void sa2v_lf_consts4(u8 *s, u8 *g, uint32_t esp, uint32_t kind, uint32_t reg, uint32_t data);   /* wrapper 0x866DE0 */
int sa2v_lf_fe_consts(int ps, uint32_t reg, float out[16]);                                     /* FE state read (verify) */
extern int sa2v_cdw_land;

int sa2v_land_fold;
int sa2v_land_side;            /* run.cfg land_side=: bit 1 declaration-rebuild memo (cdw_41bad0), bit 2 verify it (3) */
uint32_t sa2v_lf_side_n[8];    /* calls, memo hits, verify compares, verify mismatches, memo fills */
uint32_t sa2v_lf_redund[11][3], sa2v_lf_lastv[11];   /* census: per state type: applications, same value as the previous application, of those forced only by the reset words */
uint32_t sa2v_lf_n[16];
enum { LF_MODELS, LF_NATIVE, LF_STOCK, LF_FOLDED, LF_ECACHE_HIT, LF_ECACHE_MISS, LF_ROT_SKIP, LF_VCMP, LF_VBAD, LF_VTOP, LF_VTOPBAD, LF_TCALL, LF_TNOLAND, LF_TNULL, LF_SHGUEST };
static double lf_vmax_abs, lf_vmax_rel, lf_vmax_t, lf_vmax_r, lf_vmax_vert, lf_vsum_vert; static uint32_t lf_vcount_vert;
static uint32_t lf_tag;            /* mode 2: the matrix-stack top the fold was applied to (the rotations skip) */
static float lf_side_top[12]; static int lf_side_top_ok; static float lf_radius;   /* verify: the folded top */
static float lf_side[5][16]; static int lf_side_ok;   /* verify: A, B, 0x1AF1160, 0x1AF14E0, rs+328h */

/* ---- primitives (guest layouts: 3x4 = 12 floats, rows of (r0 r1 r2 t); 4x4 = 16 floats row-major) ---- */
static inline void tr4(const float *m, float *o, float c) {      /* 0x426BF0: 3x4 -> 4x4 transposed, column 3 = c, [15] = 1 */
    o[0] = m[0]; o[4] = m[1]; o[8] = m[2]; o[12] = m[3];
    o[1] = m[4]; o[5] = m[5]; o[9] = m[6]; o[13] = m[7];
    o[2] = m[8]; o[6] = m[9]; o[10] = m[10]; o[14] = m[11];
    o[3] = c; o[7] = c; o[11] = c; o[15] = 1.0f;
}
static inline void tr44(const float *s, float *o) {             /* 0x424FB0: 4x4 transpose */
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) o[4 * i + j] = s[4 * j + i];
}
static inline void tr43(const float *s, float *o) {             /* 0x426BA0: 4x4 -> 3x4 transposed (rows = the source's columns) */
    for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) o[4 * i + j] = s[4 * j + i];
}
static inline void tr3(const float *s, float *o, float c) {     /* 0x427090 (ecx != eax): 3x3 transpose, column 3 = c */
    o[0] = s[0]; o[4] = s[1]; o[8] = s[2];
    o[1] = s[4]; o[5] = s[5]; o[9] = s[6];
    o[2] = s[8]; o[6] = s[9]; o[10] = s[10];
    o[3] = c; o[7] = c; o[11] = c;
}
static inline void ldm(const u8 *p, float *o, int n) { for (int i = 0; i < n; i++) o[i] = qf(ldf(p + 4 * i)); }
static inline void stm(u8 *p, const float *m, int n) { for (int i = 0; i < n; i++) stf(p + 4 * i, m[i]); }

/* ---- the chain of 0x42B5A0 from the matrix-stack top (12 floats): outputs A (VS c0 / PS c100), B (VS c12), T0 (rs+328h),
 * M1160 (0x1AF1160), M14E0 (0x1AF14E0), and the 42B5A0 locals L8 (16) / L48 (12) / L78 (12) as the stock leaves them */
typedef struct { float A[16], B[16], T0[16], M1160[16], M14E0[16], L8[16], L48[12], L78[12]; } lf_out;
static void lf_chain(const u8 *g, const float *top, int p24, int folded, lf_out *o) {
    const float c = qf(ldf(g + 0x008AF004u)), a = qf(ldf(g + 0x00E9923Cu)), b = qf(ldf(g + 0x0165DFD4u));
    float inv[16], inv2[16], m3[12], n[12], tmp[12];
    tr4(top, o->T0, c);                                              /* 0x41FDE0: 0x426BF0 */
    tr44(o->T0, o->A);                                               /* 0x424350: 0x424FB0 */
    sa2v_ninja2_inverse((const u8 *)o->A, (u8 *)inv, p24, g);        /* 0x424FF0 */
    tr44(inv, o->B);                                                 /* 0x424FB0 */
    if (!folded) {
        sa2v_ninja2_inverse((const u8 *)o->T0, (u8 *)inv2, p24, g);  /* 0x427040: 0x426BF0 (= T0 again), 0x424FF0 */
        tr43(inv2, m3);                                              /* 0x426BA0 */
    } else {
        memcpy(m3, inv, 48);                                         /* tr43(inverse(T0)) == rows of inverse(A) up to rounding */
    }
    tr3(m3, n, c);                                                   /* 0x427090 -> L78 */
    tr4(n, o->M1160, c);                                             /* 0x426BF0 -> L8, copied to 0x1AF1160 */
    float A1[12] = {a, c, c, c, c, a, c, c, c, c, c, c};
    float B1[12] = {1.0f, c, c, b, c, 1.0f, c, b, c, c, 1.0f, 1.0f};
    sa2v_ninja2_mul34((const u8 *)A1, (const u8 *)n, (u8 *)tmp, p24);   /* 0x426E40(eax = A1, ecx = N, edx = N) */
    sa2v_ninja2_mul34((const u8 *)B1, (const u8 *)tmp, (u8 *)n, p24);   /* 0x426E40(eax = B1, ecx = N, edx = N) */
    tr4(n, o->M14E0, c);                                             /* 0x426BF0 -> L8, copied to 0x1AF14E0 */
    memcpy(o->L8, o->M14E0, 64); memcpy(o->L48, A1, 48); memcpy(o->L78, n, 48);
}

/* land bake (sa2v_landbake.c): the chain's outputs for a given matrix-stack top (the constants a model drawn with that top gets) */
void sa2v_lf_chain_pub(const u8 *g, const float *top, int p24, float A[16], float B[16], float M1160[16], float M14E0[16]) {
    lf_out o; lf_chain(g, top, p24, sa2v_land_fold >= 2, &o);
    memcpy(A, o.A, 64); memcpy(B, o.B, 64); memcpy(M1160, o.M1160, 64); memcpy(M14E0, o.M14E0, 64);
}
/* ---- nl_chain (branch native-land, 2026-11-23; docs/NATIVE_LAND.md section 14): the same chain, faster ----
 * run.cfg nl_chain= (host env SA2V_NL_CHAIN), ab_live key `nl_chain`; acts only where land_fold 1/2 runs the native chain, PC24 only:
 *   0 land_fold's chain as above;
 *   1 EXACT: float-only inverse (sa2v_nlchain_inv.h, generated from inv_core: bit-identical under PC24), a memo of the chain's outputs
 *     keyed by its inputs (matrix-stack top + the three globals; a pure function: an equal key = equal outputs, singular fallbacks are
 *     not memoised), the three constant uploads straight into the front end (sa2v_d3d9_fe_set_consts_host, as dl_obj does) when the
 *     wrapper call would take cdw_fe_call's direct route; the dead stack frames of 0x41FDE0 / 0x424350 are then not written;
 *   2 = 1 + the second inverse (0x427040: inverse of T0) replaced by the first inverse's rows (as land_fold=2 (b)): changes only
 *     0x1AF1160 / 0x1AF14E0 (matrix table slot 0, read by land_nat3's matrix handler -> VS / PS c160..) and 0x42B5A0's stack locals,
 *     rounding-level; render-only relaxation (Jast 2026-11-23 rule B), default 0;
 *   3 = 2 + the remaining inverse as an affine 3x3 inverse when A's last row is (0 0 0 1) (A = the top, so always on land): changes B
 *     (VS c12-15) too, rounding-level; render-only relaxation, default 0.
 * run.cfg nl_chain_vfy=1 (host SA2V_NL_CHAIN_VFY=1): also runs land_fold's chain and compares (NLC line: words differing, max abs / rel). */
int sa2v_nl_chain, sa2v_nl_chain_vfy;
uint32_t sa2v_nlc_n[10];
enum { NLC_CALLS, NLC_PC53, NLC_MEMO_HIT, NLC_MEMO_MISS, NLC_DIRECT, NLC_VIAWRAP, NLC_SING, NLC_AFFINE, NLC_VCMP, NLC_VBAD };
static double nlc_vabs[6], nlc_vrel[6]; static uint32_t nlc_vw[6];
#if !defined(__arm__)
__attribute__((constructor)) static void nlc_env(void) {
    const char *e = getenv("SA2V_NL_CHAIN"); if (e) sa2v_nl_chain = atoi(e);
    e = getenv("SA2V_NL_CHAIN_VFY"); if (e) sa2v_nl_chain_vfy = atoi(e);
}
#endif
#include "sa2v_nlchain_inv.h"
/* 0x424FF0 on float buffers (PC24): 0 = singular, out = the unit matrix at 0x1AF1A50 */
static int nlc_inverse(const float *in, float *out, const u8 *g) {
    float fr[0x78 / 4];
    if (!nlc_inv_f((const u8 *)in, fr)) { memcpy(out, g + 0x01AF1A50u, 64); return 0; }
    const float k = 1.0f / fr[0x28 / 4];
    for (int i = 0; i < 16; i++) out[i] = qf(fr[0x38 / 4 + i] * k);
    return 1;
}
/* affine inverse of a 4x4 whose last row is (0 0 0 1) (mode 3; Wave 17: orthonormal 3x3 fast path avoids divide + cofactors) */
static int nlc_inverse_aff(const float *a, float *o, const u8 *g) {
    const float a00 = a[0], a01 = a[1], a02 = a[2], a10 = a[4], a11 = a[5], a12 = a[6], a20 = a[8], a21 = a[9], a22 = a[10];
    const float t0 = a[3], t1 = a[7], t2 = a[11];
    const float r0n = a00 * a00 + a01 * a01 + a02 * a02;
    const float r1n = a10 * a10 + a11 * a11 + a12 * a12;
    const float r2n = a20 * a20 + a21 * a21 + a22 * a22;
    if (__builtin_expect(__builtin_fabsf(r0n - 1.0f) < 1e-4f && __builtin_fabsf(r1n - 1.0f) < 1e-4f && __builtin_fabsf(r2n - 1.0f) < 1e-4f &&
        __builtin_fabsf(a00 * a10 + a01 * a11 + a02 * a12) < 1e-4f &&
        __builtin_fabsf(a00 * a20 + a01 * a21 + a02 * a22) < 1e-4f &&
        __builtin_fabsf(a10 * a20 + a11 * a21 + a12 * a22) < 1e-4f, 1)) {
        o[0] = a00; o[1] = a10; o[2]  = a20; o[3]  = -(a00 * t0 + a10 * t1 + a20 * t2);
        o[4] = a01; o[5] = a11; o[6]  = a21; o[7]  = -(a01 * t0 + a11 * t1 + a21 * t2);
        o[8] = a02; o[9] = a12; o[10] = a22; o[11] = -(a02 * t0 + a12 * t1 + a22 * t2);
        o[12] = 0.0f; o[13] = 0.0f; o[14] = 0.0f; o[15] = 1.0f;
        return 1;
    }
    const float c00 = a11 * a22 - a12 * a21, c01 = a12 * a20 - a10 * a22, c02 = a10 * a21 - a11 * a20;
    const float det = a00 * c00 + a01 * c01 + a02 * c02;
    if (__builtin_fabsf(det) <= 0x1p-23f || det != det) { memcpy(o, g + 0x01AF1A50u, 64); return 0; }
    const float k = 1.0f / det;
    float m[9] = { c00 * k, (a02 * a21 - a01 * a22) * k, (a01 * a12 - a02 * a11) * k,
                   c01 * k, (a00 * a22 - a02 * a20) * k, (a02 * a10 - a00 * a12) * k,
                   c02 * k, (a01 * a20 - a00 * a21) * k, (a00 * a11 - a01 * a10) * k };
    for (int i = 0; i < 3; i++) {
        o[4 * i] = qf(m[3 * i]); o[4 * i + 1] = qf(m[3 * i + 1]); o[4 * i + 2] = qf(m[3 * i + 2]);
        o[4 * i + 3] = qf(-(m[3 * i] * t0 + m[3 * i + 1] * t1 + m[3 * i + 2] * t2));
    }
    o[12] = 0.0f; o[13] = 0.0f; o[14] = 0.0f; o[15] = 1.0f;
    return 1;
}
/* lf_chain (PC24) with the nl_chain inverses; returns 0 when an inverse was singular (not memoised) */
extern int sa2v_r24x __attribute__((weak));
static int nlc_chain(const u8 *g, const float *top, int mode, lf_out *o) {
    const float c = qf(ldf(g + 0x008AF004u)), a = qf(ldf(g + 0x00E9923Cu)), b = qf(ldf(g + 0x0165DFD4u));
    float inv[16], inv2[16], m3[12], n[12], tmp[12];
    int ok = 1;
    tr4(top, o->T0, c);
    tr44(o->T0, o->A);
    if (__builtin_expect(c == 0.0f && mode <= 3, 1)) {
        /* Exact algebraic collapse for PC24 when c==0 (A's last row is {0,0,0,1}):
         *   inv = inverse_aff(A), B = inv^T, inverse(T0) = inverse(A^T) = B -> m3 = top 3 rows of inv,
         *   n = tr3(m3, 0), M1160 = tr4(n, 0), B1*(A1*n) = {a*n0,a*n1,a*n2,b; a*n4,a*n5,a*n6,b; 0,0,0,1}. */
        ok = nlc_inverse_aff(o->A, inv, g);
        sa2v_nlc_n[NLC_AFFINE]++;
        tr44(inv, o->B);
        n[0] = inv[0]; n[4] = inv[1]; n[8]  = inv[2];
        n[1] = inv[4]; n[5] = inv[5]; n[9]  = inv[6];
        n[2] = inv[8]; n[6] = inv[9]; n[10] = inv[10];
        n[3] = 0.0f;   n[7] = 0.0f;   n[11] = 0.0f;
        tr4(n, o->M1160, 0.0f);
        o->L48[0] = a;    o->L48[1] = 0.0f; o->L48[2] = 0.0f; o->L48[3] = 0.0f;
        o->L48[4] = 0.0f; o->L48[5] = a;    o->L48[6] = 0.0f; o->L48[7] = 0.0f;
        o->L48[8] = 0.0f; o->L48[9] = 0.0f; o->L48[10] = 0.0f; o->L48[11] = 0.0f;
        o->L78[0] = a * n[0]; o->L78[1] = a * n[1]; o->L78[2] = a * n[2]; o->L78[3] = b;
        o->L78[4] = a * n[4]; o->L78[5] = a * n[5]; o->L78[6] = a * n[6]; o->L78[7] = b;
        o->L78[8] = 0.0f;     o->L78[9] = 0.0f;     o->L78[10] = 0.0f;    o->L78[11] = 1.0f;
        tr4(o->L78, o->M14E0, 0.0f);
        memcpy(o->L8, o->M14E0, 64);
        return ok;
    }
    if (mode >= 3 && o->A[12] == 0.0f && o->A[13] == 0.0f && o->A[14] == 0.0f && o->A[15] == 1.0f) { ok &= nlc_inverse_aff(o->A, inv, g); sa2v_nlc_n[NLC_AFFINE]++; }
    else ok &= nlc_inverse(o->A, inv, g);
    tr44(inv, o->B);
    if (mode == 1) { ok &= nlc_inverse(o->T0, inv2, g); tr43(inv2, m3); }
    else memcpy(m3, inv, 48);
    tr3(m3, n, c);
    tr4(n, o->M1160, c);
    float A1[12] = {a, c, c, c, c, a, c, c, c, c, c, c};
    float B1[12] = {1.0f, c, c, b, c, 1.0f, c, b, c, c, 1.0f, 1.0f};
    sa2v_ninja2_mul34((const u8 *)A1, (const u8 *)n, (u8 *)tmp, 1);
    sa2v_ninja2_mul34((const u8 *)B1, (const u8 *)tmp, (u8 *)n, 1);
    tr4(n, o->M14E0, c);
    memcpy(o->L8, o->M14E0, 64); memcpy(o->L48, A1, 48); memcpy(o->L78, n, 48);
    return ok;
}
#define NLC_MEMO 64u
static struct { uint32_t key[16]; lf_out o; } nlc_memo[NLC_MEMO];
static void nlc_vcmp(const float *w, const float *h, int n, int k) {   /* verify: w = land_fold's, h = nl_chain's */
    for (int i = 0; i < n; i++) {
        uint32_t wb, hb; memcpy(&wb, &w[i], 4); memcpy(&hb, &h[i], 4);
        if (wb == hb) continue;
        nlc_vw[k]++;
        const double d = (double)w[i] - (double)h[i], ad = d < 0 ? -d : d, m = (double)(w[i] < 0 ? -w[i] : w[i]);
        if (ad > nlc_vabs[k]) nlc_vabs[k] = ad;
        if (m > 1e-6 && ad / m > nlc_vrel[k]) nlc_vrel[k] = ad / m;
    }
}
void *sa2v_lf_fe_direct(u8 *g);   /* sa2v_chunkdraw.c: the front end when the wrapper's constant calls would go straight to it, else NULL */
void sa2v_lf_fe_set3(void *d, const float *A, const float *B);   /* sa2v_chunkdraw.c: the three uploads into that front end */
#include "sa2v_nltime.h"
/* sa2v_lf_42b5a0's mode 1/2 body with nl_chain >= 1 (p24 only) */
static void nlc_run(u8 *s, u8 *g, uint32_t esp_b, const float *top, int fmode) {
    const int mode = sa2v_nl_chain > 3 ? 3 : (fmode >= 2 && sa2v_nl_chain < 2 ? 2 : sa2v_nl_chain);   /* land_fold=2 already drops the 2nd inverse */
    sa2v_nlc_n[NLC_CALLS]++;
    uint32_t key[16];
    memcpy(key, top, 48); key[12] = rd32(g + 0x008AF004u); key[13] = rd32(g + 0x00E9923Cu); key[14] = rd32(g + 0x0165DFD4u); key[15] = (uint32_t)mode;
    uint32_t h = 2166136261u; for (int i = 0; i < 16; i++) { h ^= key[i]; h *= 16777619u; }
    const uint32_t sl = (h ^ (h >> 15)) & (NLC_MEMO - 1u);
    lf_out ob, *o;
    { NLT_T0();
      if (!memcmp(nlc_memo[sl].key, key, 64)) { o = &nlc_memo[sl].o; sa2v_nlc_n[NLC_MEMO_HIT]++; }
      else {
          sa2v_nlc_n[NLC_MEMO_MISS]++;
          if (nlc_chain(g, top, mode, &ob)) { memcpy(nlc_memo[sl].key, key, 64); memcpy(&nlc_memo[sl].o, &ob, sizeof ob); o = &nlc_memo[sl].o; }
          else { sa2v_nlc_n[NLC_SING]++; memset(nlc_memo[sl].key, 0, 64); nlc_memo[sl].key[15] = 0xFFFFFFFFu; o = &ob; }
      }
      NLT_T1(NLT_CMATH); }
    if (sa2v_nl_chain_vfy) {
        lf_out r; lf_chain(g, top, 1, 0, &r);   /* land_fold=1's exact chain: the stock values */
        nlc_vcmp(r.A, o->A, 16, 0); nlc_vcmp(r.B, o->B, 16, 1); nlc_vcmp(r.T0, o->T0, 16, 2); nlc_vcmp(r.M1160, o->M1160, 16, 3);
        nlc_vcmp(r.M14E0, o->M14E0, 16, 4); nlc_vcmp(r.L78, o->L78, 12, 5);
        sa2v_nlc_n[NLC_VCMP]++;
        if (memcmp(&r, o, sizeof r)) sa2v_nlc_n[NLC_VBAD]++;
    }
    { NLT_T0();
      void *d = sa2v_lf_fe_direct(g);
      if (d) {
          sa2v_lf_fe_set3(d, o->A, o->B);                         /* VS c0-3 = PS c100-103 = A, VS c12-15 = B */
          sa2v_nlc_n[NLC_DIRECT]++;
      } else {
          const uint32_t F1 = esp_b - 0x58u, F2 = esp_b - 0x138u;
          stm(g + F1 + 8u, o->T0, 16);
          stm(g + F2 + 0x10u, o->A, 16); stm(g + F2 + 0x90u, o->B, 16);
          sa2v_lf_consts4(s, g, F2, 0, 0, F2 + 0x10u);
          sa2v_lf_consts4(s, g, F2, 1, 0x64u, F2 + 0x10u);
          sa2v_lf_consts4(s, g, F2, 0, 0x0Cu, F2 + 0x90u);
          sa2v_nlc_n[NLC_VIAWRAP]++;
      }
      NLT_T1(NLT_CCONST); }
    const uint32_t rs = rd32(g + 0x01A557BCu);
    if (__builtin_expect(&sa2v_r24x && sa2v_r24x >= 1 && !sa2v_nl_chain_vfy, 1)) {
        /* Wave 14: skip dead stack writes esp_b+8 / +48 / +78 (verified never read after 0x42B6DD in sa2v_native_logic.c) */
        memcpy(g + rs + 0x328u, o->T0, 64);
        memcpy(g + 0x01AF1160u, o->M1160, 64);
        wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFEFFFFFu);
        memcpy(g + 0x01AF14E0u, o->M14E0, 64);
    } else {
        stm(g + rs + 0x328u, o->T0, 16);
        stm(g + esp_b + 0x78u, o->L78, 12);
        stm(g + 0x01AF1160u, o->M1160, 16);
        stm(g + esp_b + 0x48u, o->L48, 12);
        wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFEFFFFFu);
        stm(g + esp_b + 8u, o->L8, 16);
        stm(g + 0x01AF14E0u, o->M14E0, 16);
    }
}
int sa2v_nlc_line(char *b, int n) {
    extern uint32_t sa2v_lf_fe_why[8]; const uint32_t *y = sa2v_lf_fe_why;
    return snprintf(b, (size_t)n, "NLC nl_chain %d: chains %u (pc53 stock %u) memo hit %u miss %u singular %u affine %u | consts direct %u via wrapper %u (why %u/%u/%u/%u/%u/%u/%u/%u) | verify %u cmp %u differ; words differ / max abs / max rel: A %u %.3g %.3g B %u %.3g %.3g T0 %u %.3g %.3g M1160 %u %.3g %.3g M14E0 %u %.3g %.3g L78 %u %.3g %.3g",
                    sa2v_nl_chain, sa2v_nlc_n[NLC_CALLS], sa2v_nlc_n[NLC_PC53], sa2v_nlc_n[NLC_MEMO_HIT], sa2v_nlc_n[NLC_MEMO_MISS], sa2v_nlc_n[NLC_SING], sa2v_nlc_n[NLC_AFFINE],
                    sa2v_nlc_n[NLC_DIRECT], sa2v_nlc_n[NLC_VIAWRAP], y[0], y[1], y[2], y[3], y[4], y[5], y[6], y[7], sa2v_nlc_n[NLC_VCMP], sa2v_nlc_n[NLC_VBAD],
                    nlc_vw[0], nlc_vabs[0], nlc_vrel[0], nlc_vw[1], nlc_vabs[1], nlc_vrel[1], nlc_vw[2], nlc_vabs[2], nlc_vrel[2],
                    nlc_vw[3], nlc_vabs[3], nlc_vrel[3], nlc_vw[4], nlc_vabs[4], nlc_vrel[4], nlc_vw[5], nlc_vabs[5], nlc_vrel[5]);
}

/* body_42b5a0 at 0x42B5D9: esp_b = ESP after `push edi` (the frame's base). Returns 1 when the native chain ran (the body
 * continues at 0x42B6DD with eax = esp_b + 8, ecx = 0, esi = esp_b + 48h, edi = 0x1AF1520 as the stock leaves them). */
int sa2v_lf_42b5a0(u8 *s, u8 *g, uint32_t esp_b, int p24) {
    const int mode = sa2v_land_fold;
    if (!mode) { lf_tag = 0; return 0; }
    if (sa2v_cdw_land <= 0) {
        extern int sa2v_mbake __attribute__((weak));
        extern int sa2v_dl_obj __attribute__((weak));
        if (mode >= 5 || !sa2v_nl_chain || !p24 || (&sa2v_mbake && sa2v_mbake != 0) || (&sa2v_dl_obj && sa2v_dl_obj >= 2)) { lf_tag = 0; return 0; }
    }
    sa2v_lf_n[LF_MODELS]++;
    float top[12];
    if (__builtin_expect(&sa2v_r24x && sa2v_r24x >= 1 && !sa2v_nl_chain_vfy, 1)) memcpy(top, g + rd32(g + 0x01A557FCu), 48);
    else ldm(g + rd32(g + 0x01A557FCu), top, 12);
    const uint32_t rs = rd32(g + 0x01A557BCu);
    if (mode >= 5) {   /* verify: compare the folded top (mode 6), compute the chain to the side; the stock runs */
        if (lf_side_top_ok) {
            double mt = 0, mr = 0;
            for (int i = 0; i < 12; i++) {
                const double d = (double)lf_side_top[i] - (double)top[i], ad = d < 0 ? -d : d;
                if ((i & 3) == 3) { if (ad > mt) mt = ad; } else if (ad > mr) mr = ad;
            }
            const double vb = mr * 3.0 * (double)lf_radius + mt;
            if (mt > lf_vmax_t) lf_vmax_t = mt;
            if (mr > lf_vmax_r) lf_vmax_r = mr;
            if (vb > lf_vmax_vert) lf_vmax_vert = vb;
            lf_vsum_vert += vb; lf_vcount_vert++;
            sa2v_lf_n[LF_VTOP]++;
            if (mt != 0 || mr != 0) sa2v_lf_n[LF_VTOPBAD]++;
            lf_side_top_ok = 0;
        }
        lf_out o; lf_chain(g, top, p24, mode == 6, &o);
        memcpy(lf_side[0], o.A, 64); memcpy(lf_side[1], o.B, 64); memcpy(lf_side[2], o.M1160, 64); memcpy(lf_side[3], o.M14E0, 64);
        memcpy(lf_side[4], o.T0, 64); lf_side_ok = 1;
        lf_tag = 0;
        return 0;
    }
    lf_tag = 0;
    if (sa2v_nl_chain > 0) {
        if (p24) {
            nlc_run(s, g, esp_b, top, mode);
            sa2v_lf_n[LF_NATIVE]++;
            if (mode >= 2) sa2v_lf_n[LF_FOLDED]++;
            return 1;
        }
        sa2v_nlc_n[NLC_PC53]++;
    }
    lf_out o; lf_chain(g, top, p24, mode >= 2, &o);
    /* guest writes, in the stock order where observable */
    const uint32_t F1 = esp_b - 0x58u, F2 = esp_b - 0x138u;          /* 0x41FDE0's and 0x424350's frames */
    stm(g + F1 + 8u, o.T0, 16);                                       /* 0x41FDE0 local (0x424350's argument / rs copy source) */
    stm(g + F2 + 0x10u, o.A, 16); stm(g + F2 + 0x90u, o.B, 16);     /* the constant calls read these */
    sa2v_lf_consts4(s, g, F2, 0, 0, F2 + 0x10u);                     /* VS c0-3 */
    sa2v_lf_consts4(s, g, F2, 1, 0x64u, F2 + 0x10u);                 /* PS c100-103 */
    sa2v_lf_consts4(s, g, F2, 0, 0x0Cu, F2 + 0x90u);                 /* VS c12-15 */
    stm(g + rs + 0x328u, o.T0, 16);
    stm(g + esp_b + 0x78u, o.L78, 12);
    stm(g + 0x01AF1160u, o.M1160, 16);
    stm(g + esp_b + 0x48u, o.L48, 12);
    wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) & 0xFFEFFFFFu);
    stm(g + esp_b + 8u, o.L8, 16);
    stm(g + 0x01AF14E0u, o.M14E0, 16);
    sa2v_lf_n[LF_NATIVE]++;
    if (mode >= 2) sa2v_lf_n[LF_FOLDED]++;
    return 1;
}
/* body_42b5a0 at 0x42B6DD in verify modes (after the stock chain): compare the side results */
void sa2v_lf_42b5a0_check(const u8 *g, uint32_t esp_b) {
    (void)esp_b;
    if (!lf_side_ok) return;
    lf_side_ok = 0;
    float fe[3][16]; int ok = 1;
    ok &= sa2v_lf_fe_consts(0, 0, fe[0]); ok &= sa2v_lf_fe_consts(1, 0x64u, fe[1]); ok &= sa2v_lf_fe_consts(0, 0x0Cu, fe[2]);
    if (!ok) return;
    const u8 *mem[3] = {g + 0x01AF1160u, g + 0x01AF14E0u, g + rd32(g + 0x01A557BCu) + 0x328u};
    const float *want[5] = {lf_side[0], lf_side[1], lf_side[2], lf_side[3], lf_side[4]};
    const float *have[5] = {fe[0], fe[2], NULL, NULL, NULL};
    float hv[3][16]; for (int k = 0; k < 3; k++) ldm(mem[k], hv[k], 16);
    have[2] = hv[0]; have[3] = hv[1]; have[4] = hv[2];
    uint32_t bad = 0;
    for (int k = 0; k < 5; k++) for (int i = 0; i < 16; i++) {
        uint32_t wb, hb; memcpy(&wb, &want[k][i], 4); memcpy(&hb, &have[k][i], 4);
        if (wb != hb) {
            bad++;
            const double d = (double)want[k][i] - (double)have[k][i], ad = d < 0 ? -d : d;
            const double m = (double)(have[k][i] < 0 ? -have[k][i] : have[k][i]);
            if (ad > lf_vmax_abs) lf_vmax_abs = ad;
            if (m > 0 && ad / m > lf_vmax_rel) lf_vmax_rel = ad / m;
        }
    }
    /* PS c100-103 must equal VS c0-3 (the same matrix) */
    for (int i = 0; i < 16; i++) { uint32_t a_, b_; memcpy(&a_, &fe[0][i], 4); memcpy(&b_, &fe[1][i], 4); if (a_ != b_) bad++; }
    sa2v_lf_n[LF_VCMP]++;
    if (bad) sa2v_lf_n[LF_VBAD]++;
}

/* ---- mode 2: the folded entry transform ---- */
#define LF_EC 4096u
static struct { uint32_t obj; uint32_t key[6]; float E[12]; } lf_ec[LF_EC];
static inline uint32_t lf_eslot(uint32_t obj) { return ((obj >> 2) * 2654435761u) >> (32 - 12); }
/* E = T(pos) Rz(rz) Ry(ry) Rx(rx) as the walk applies them to the identity (0x427470, 0x427680, 0x4275B0, 0x4274E0) */
static void lf_build_E(u8 *g, uint32_t E_, uint32_t esi, const uint32_t key[6], int p24, float *m) {
    float px, py, pz; memcpy(&px, &key[0], 4); memcpy(&py, &key[1], 4); memcpy(&pz, &key[2], 4);
    const uint32_t rx = key[3], ry = key[4], rz = key[5];
    uint32_t ea, ec, ed;
    static const float I[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    memcpy(m, I, 48);
    for (int r = 0; r < 3; r++) m[4 * r + 3] = ((m[4 * r + 1] * py + m[4 * r] * px) + m[4 * r + 2] * pz) + m[4 * r + 3];
    if (rz) {   /* columns 0 and 1 */
        const float sn = trig_sin(g, E_, esi, rz, p24, &ea, &ec, &ed), cs = trig_cos(g, E_, esi, rz, p24, &ea, &ec, &ed);
        for (int r = 0; r < 3; r++) {
            const float m0 = m[4 * r], m1 = m[4 * r + 1];
            m[4 * r] = sn * m1 + cs * m0; m[4 * r + 1] = cs * m1 + (-sn) * m0;
        }
    }
    if (ry) {   /* columns 0 and 2 */
        const float sn = trig_sin(g, E_, esi, ry, p24, &ea, &ec, &ed), cs = trig_cos(g, E_, esi, ry, p24, &ea, &ec, &ed);
        for (int r = 0; r < 3; r++) {
            const float m0 = m[4 * r], m2 = m[4 * r + 2];
            m[4 * r] = cs * m0 + (-sn) * m2; m[4 * r + 2] = cs * m2 + sn * m0;
        }
    }
    if (rx) {   /* columns 1 and 2 */
        const float sn = trig_sin(g, E_, esi, rx, p24, &ea, &ec, &ed), cs = trig_cos(g, E_, esi, rx, p24, &ea, &ec, &ed);
        for (int r = 0; r < 3; r++) {
            const float m1 = m[4 * r + 1], m2 = m[4 * r + 2];
            m[4 * r + 1] = sn * m2 + cs * m1; m[4 * r + 2] = cs * m2 + (-sn) * m1;
        }
    }
}
/* the land walk at its `call 0x427470` (ret 0x493FB6): eax = the matrix-stack top (= V), ecx = the object (pos at +8,
 * rot x/y/z at +14h/+18h/+1Ch), ebx = the COL entry (radius at +0Ch), esp = the caller's ESP (the dead stack is below).
 * Returns 1 when the top was replaced by V x E (the call is skipped); 0 = stock. */
int sa2v_lf_translate(u8 *s, u8 *g, uint32_t esp, uint32_t eax, uint32_t ecx, uint32_t ebx, int p24) {
    const int mode = sa2v_land_fold;
    lf_tag = 0;
    sa2v_lf_n[LF_TCALL]++;
    if (mode != 2 && mode != 6) return 0;
    if (sa2v_cdw_land <= 0) { sa2v_lf_n[LF_TNOLAND]++; return 0; }
    if (!eax || !ecx) { sa2v_lf_n[LF_TNULL]++; return 0; }
    uint32_t key[6]; for (int i = 0; i < 6; i++) key[i] = rd32(g + ecx + 8u + 4u * i);
    const uint32_t sl = lf_eslot(ecx);
    if (lf_ec[sl].obj != ecx || memcmp(lf_ec[sl].key, key, 24) != 0) {
        lf_ec[sl].obj = ecx; memcpy(lf_ec[sl].key, key, 24);
        lf_build_E(g, esp - 0x44u, rd32(s + N_ESP), key, p24, lf_ec[sl].E);   /* the trig writes land in the dead stack below */
        sa2v_lf_n[LF_ECACHE_MISS]++;
    } else sa2v_lf_n[LF_ECACHE_HIT]++;
    float V[12], T[12]; ldm(g + eax, V, 12);
    sa2v_ninja2_mul34((const u8 *)V, (const u8 *)lf_ec[sl].E, (u8 *)T, p24);
    if (mode == 6) { memcpy(lf_side_top, T, 48); lf_side_top_ok = 1; lf_radius = qf(ldf(g + ebx + 0x0Cu)); return 0; }
    stm(g + eax, T, 12);
    lf_tag = eax;
    return 1;
}
/* the rotations 0x427680 / 0x4275B0 / 0x4274E0 at entry (ebx = the matrix): 1 = already folded, return at once */
int sa2v_lf_rot(uint32_t ebx) {
    if (lf_tag && ebx == lf_tag) { sa2v_lf_n[LF_ROT_SKIP]++; return 1; }
    return 0;
}

/* 0x42BFF0 natively (mode 1 and 2): the cache / force words, [0x193474C], then 0x41B1F0(1)'s common path (no shader call).
 * Returns 1 when done (the body resumes at 0x42B6E2 with eax = 1, ecx = 0); 0 = 0x424050 would run: the x86c body calls 0x42BFF0. */
/* 2026-11-23 (native-land, VERIFIED host AM 7/4 frames 779-786: land draws got shader pair 12 instead of 24): 0x41B1F0(eax) is NOT a
 * no-op for eax = 1. Disassembly: eax 0 -> 0x424050(0); eax 1 -> 0x424050(1 + [0x1AF1960]) for [0x1AF1960] <= 7 (jump table 0x41B2AC);
 * eax 2..5 -> 0x424050(7 + eax); else nothing. 0x424050(slot) (rebuilds the table when rs+644h, then the wrapper's +CCh 0x867040 =
 * +B0h vertex / +BCh pixel shader, each a D3D call only when it differs from the wrapper cache [[w+5Ch]] / [[w+5Ch]+4]) is a no-op exactly
 * when rs+644h == 0 and the slot's record [rs+648h+4*slot] holds the cached pair (+ECh vs, +F4h ps). The native now runs only then. */
static int lf_shader_noop(const u8 *g, uint32_t eax) {
    uint32_t slot;
    if (eax == 1u) { const uint32_t m = rd32(g + 0x01AF1960u); if (m > 7u) return 1; slot = 1u + m; }
    else if (eax >= 2u && eax <= 5u) slot = 7u + eax;
    else if (eax == 0u) slot = 0u;
    else return 1;
    const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    if (!rs || !dev || g[rs + 0x644u]) return 0;
    if (rd32(g + rd32(g + dev) + 0xCCu) != 0x00867040u) return 0;   /* another wrapper class: let the guest decide */
    const uint32_t rec = rd32(g + rs + 0x648u + 4u * slot), c = rd32(g + dev + 0x5Cu);
    if (!rec || !c) return 0;
    return rd32(g + rec + 0xECu) == rd32(g + c) && rd32(g + rec + 0xF4u) == rd32(g + c + 4u);
}
int sa2v_lf_42bff0(u8 *g) {
    const uint32_t b709 = rd32(g + 0x01A55708u) & 0xFF00u;
    if (b709 && rd32(g + 0x01A5579Cu) == 0) return 0;     /* [0x1A55709] != 0 and [0x1A5579C] == 0: 0x424050(0) runs */
    if (!lf_shader_noop(g, b709 ? rd32(g + 0x01A5579Cu) : 1u)) { sa2v_lf_n[LF_SHGUEST]++; return 0; }   /* 0x424050 would change the shaders: the guest's 0x42BFF0 */
    for (uint32_t a = 0x01934714u; a < 0x01934740u; a += 4) { wr32(g + a - 0x2Cu, 0); wr32(g + a, 0xFFFFFFFFu); }
    wr32(g + 0x0193474Cu, rd32(g + 0x025F02D8u));
    if (!b709) wr32(g + 0x01A5579Cu, 1);
    sa2v_lf_n[LF_STOCK]++;   /* counter reused: native 0x42BFF0 */
    return 1;
}
/* ---- land_mgr: the LandManager walk's models with no mesh set in the current pass (helper land-mgr, 2026-10-30) ----
 * LandManager (task 0x47C180; display 0x47C200 -> 0x47C2E0, delayed2 0x47C270 -> 0x47C2E0 again) draws the land of the hunting
 * and other stages that never use the land table display 0x492970. 0x47C2E0 calls 0x42B5A0 for EVERY visible COL entry in BOTH
 * passes ([0x25EFEE0] = 1 opaque only, 2 translucent only). In the delayed pass almost no model has a translucent mesh set, so
 * 0x42B5A0 runs its whole matrix chain (0x41FDE0 .. 0x426BF0, three FE constant calls) and 0x42BED0 then draws nothing.
 * Mode 1 DEFERS only that chain (0x42B5D9 .. 0x42B6DB) of such a model; 0x42BFF0 and 0x42BED0 still run (no sets: prologue,
 * 0x42BE10, nothing drawn). The chain reads only the matrix-stack top and three globals, and writes (non-stack) VS c0-3 / c12-15,
 * PS c100-103, rs+328h, 0x1AF1160, 0x1AF14E0 and [0x25F02D8] &= ~100000h (done at once). The deferred chain is
 *   (a) dropped when the next LandManager model's chain runs (it rewrites every one of those words; nothing draws in between:
 *       checked with the FE draw count), or replaced by that model's own deferral;
 *   (b) run at the next model that 0x42B400 culls ([0x25F02D8] & 100h; its chain does not run), from the saved top, with the
 *       saved precision. The light code between models (0x496160 / 0x496270: rep movsd into 0x1AF1160 + 40h*k) may have written
 *       0x1AF1160 or 0x1AF14E0 after the deferred chain's time: those two blocks get a signalling-NaN sentinel at the deferral
 *       (the x87 never stores one) and are written in (b) only while still all sentinel, so a later light write wins as in the
 *       stock order. Nothing reads them between (no draw; the light code only writes them).
 * The last entry of a pass is never deferred, so nothing is pending after a pass. Exact replay = sa2v_landfold.c's mode-1 chain
 * (bit-exact, VERIFIED 2026-10-29 docs/LAND_ELIM.md).
 * run.cfg land_mgr= (env SA2V_LAND_MGR on the host): 0 stock; 1 defer; 2 verify (stock runs; would-be deferrals are counted, the
 * no-draw-in-between check runs, and at (b) the replayed chain is compared with the stock's FE constants and rs+328h, which
 * nothing else writes: mismatching words must be 0). Live-switchable 0/1 at a frame boundary (nothing pending across passes). */
int sa2v_land_mgr;
uint32_t sa2v_lm_n[12];
enum { LM_MODELS, LM_SKIP, LM_WOULD, LM_LAST, LM_SETS, LM_VCHK, LM_VBAD, LM_DROP, LM_RUN, LM_KEPT, LM_RCMP, LM_RBAD };
static struct { int pend, p24; uint32_t d0, esp_b, top_p, glob[3]; float top[12]; } lm;
#define LM_SENT 0x7FBADBADu
uint32_t sa2v_lm_draws_now(void);   /* sa2v_chunkdraw.c */
static int lm_all_sent(const u8 *p) { for (int k = 0; k < 16; k++) if (rd32(p + 4 * k) != LM_SENT) return 0; return 1; }
static void lm_glob(const u8 *g, uint32_t o[3]) { o[0] = rd32(g + 0x008AF004u); o[1] = rd32(g + 0x00E9923Cu); o[2] = rd32(g + 0x0165DFD4u); }
/* (b): the deferred chain at a culled model; esp_b = its frame base (the same depth as the deferred model's frame) */
static void lm_run(u8 *s, u8 *g, uint32_t esp_b) {
    uint32_t gl[3]; lm_glob(g, gl);
    if (esp_b != lm.esp_b || rd32(g + 0x01A557FCu) != lm.top_p || memcmp(gl, lm.glob, sizeof gl)) sa2v_lm_n[LM_VBAD]++;   /* inputs moved */
    lf_out o; lf_chain(g, lm.top, lm.p24, 0, &o);
    const uint32_t rs = rd32(g + 0x01A557BCu);
    if (sa2v_land_mgr == 2) {   /* verify: the stock chain wrote these and nothing else has since */
        float fe[3][16]; int ok = sa2v_lf_fe_consts(0, 0, fe[0]) & sa2v_lf_fe_consts(1, 0x64u, fe[1]) & sa2v_lf_fe_consts(0, 0x0Cu, fe[2]);
        uint32_t bad = 0;
        for (int i = 0; i < 16; i++) {
            uint32_t w[4], h[4]; memcpy(&w[0], &o.A[i], 4); memcpy(&w[1], &o.A[i], 4); memcpy(&w[2], &o.B[i], 4); memcpy(&w[3], &o.T0[i], 4);
            memcpy(&h[0], &fe[0][i], 4); memcpy(&h[1], &fe[1][i], 4); memcpy(&h[2], &fe[2][i], 4); h[3] = rd32(g + rs + 0x328u + 4u * i);
            for (int k = 0; k < 4; k++) if ((k < 3 && !ok) || w[k] != h[k]) bad++;
        }
        sa2v_lm_n[LM_RCMP]++; if (bad) sa2v_lm_n[LM_RBAD]++;
        return;
    }
    const uint32_t F1 = esp_b - 0x58u, F2 = esp_b - 0x138u;          /* as sa2v_lf_42b5a0 (mode 1) */
    stm(g + F1 + 8u, o.T0, 16);
    stm(g + F2 + 0x10u, o.A, 16); stm(g + F2 + 0x90u, o.B, 16);
    sa2v_lf_consts4(s, g, F2, 0, 0, F2 + 0x10u);                     /* VS c0-3 */
    sa2v_lf_consts4(s, g, F2, 1, 0x64u, F2 + 0x10u);                 /* PS c100-103 */
    sa2v_lf_consts4(s, g, F2, 0, 0x0Cu, F2 + 0x90u);                 /* VS c12-15 */
    stm(g + rs + 0x328u, o.T0, 16);
    if (lm_all_sent(g + 0x01AF1160u)) stm(g + 0x01AF1160u, o.M1160, 16); else sa2v_lm_n[LM_KEPT]++;
    if (lm_all_sent(g + 0x01AF14E0u)) stm(g + 0x01AF14E0u, o.M14E0, 16); else sa2v_lm_n[LM_KEPT]++;
}
/* body_42b5a0 at 0x42B5D9 (the chain is next): esp_b = ESP there, ebp_ = the body's EBP ([ebp_+4] = return address; the
 * caller 0x47C2E0's locals [esp+14h] cursor / [esp+18h] entries left are at [ebp_+1Ch] / [ebp_+20h]), model = EBX.
 * Returns 1 when the chain is deferred (the body continues at 0x42B6DD). */
int sa2v_lm_skip(u8 *s, u8 *g, uint32_t esp_b, uint32_t ebp_, uint32_t model, int p24) {
    (void)s;
    if (lm.pend) {   /* (a) this model's chain rewrites the deferred chain's words: nothing may have drawn since */
        lm.pend = 0; sa2v_lm_n[LM_VCHK]++; sa2v_lm_n[LM_DROP]++;
        if (sa2v_lm_draws_now() != lm.d0) sa2v_lm_n[LM_VBAD]++;
    }
    const uint32_t ret = rd32(g + ebp_ + 4u);
    if (ret != 0x0047C434u && ret != 0x0047C5E4u) return 0;          /* not called by the LandManager walk 0x47C2E0 */
    sa2v_lm_n[LM_MODELS]++;
#if !defined(__arm__)
    static int fault = -1; if (fault < 0) fault = getenv("SA2V_LM_FAULT") ? atoi(getenv("SA2V_LM_FAULT")) : 0;   /* host mutant: defer the last entry too */
    if (!fault)
#endif
    if ((int32_t)rd32(g + ebp_ + 0x20u) <= 1) { sa2v_lm_n[LM_LAST]++; return 0; } /* the pass's last entry: never pending after it */
    const uint32_t pf = rd32(g + 0x025EFEE0u);
    uint16_t n0, n1; memcpy(&n0, g + model + 0x10u, 2); memcpy(&n1, g + model + 0x12u, 2);   /* opaque / translucent set counts */
    if (((pf & 1u) && n0) || ((pf & 2u) && n1)) { sa2v_lm_n[LM_SETS]++; return 0; }
    lm.pend = 1; lm.d0 = sa2v_lm_draws_now(); lm.p24 = p24; lm.esp_b = esp_b;
    lm.top_p = rd32(g + 0x01A557FCu); ldm(g + lm.top_p, lm.top, 12); lm_glob(g, lm.glob);
    if (sa2v_land_mgr != 1) { sa2v_lm_n[LM_WOULD]++; return 0; }
    for (int k = 0; k < 16; k++) { wr32(g + 0x01AF1160u + 4u * k, LM_SENT); wr32(g + 0x01AF14E0u + 4u * k, LM_SENT); }
    sa2v_lm_n[LM_SKIP]++;
    return 1;
}
/* host proof probe (research harness only sets it): at 0x42B6EB of the LAST entry of a LandManager pass, i.e. the moment the
 * whole pass's chain state is final, the FE snapshot hash + render-state memhash (sa2v_chunkdraw.c) */
void (*sa2v_lm_probe)(const u8 *g);
void sa2v_lm_probe_at(const u8 *g, uint32_t ebp_) {
    const uint32_t ret = rd32(g + ebp_ + 4u);
    if ((ret == 0x0047C434u || ret == 0x0047C5E4u) && (int32_t)rd32(g + ebp_ + 0x20u) <= 1) sa2v_lm_probe(g);
}
/* body_42b5a0 when 0x42B400 culled the model (its chain does not run): (b) */
void sa2v_lm_culled(u8 *s, u8 *g, uint32_t esp_b) {
    if (!lm.pend) return;
    lm.pend = 0; sa2v_lm_n[LM_VCHK]++; sa2v_lm_n[LM_RUN]++;
    if (sa2v_lm_draws_now() != lm.d0) sa2v_lm_n[LM_VBAD]++;
    lm_run(s, g, esp_b);
}
void sa2v_lf_report(void (*sink)(const char *)) {
    char line[680];
    if (sa2v_land_mgr) {
        snprintf(line, sizeof line, "LM land_mgr=%d models %u deferred %u would-defer %u kept: last %u has-sets %u; resolved %u: dropped %u run %u (light-written blocks kept %u); bad %u; verify replay cmp %u mismatching %u",
                 sa2v_land_mgr, sa2v_lm_n[LM_MODELS], sa2v_lm_n[LM_SKIP], sa2v_lm_n[LM_WOULD], sa2v_lm_n[LM_LAST], sa2v_lm_n[LM_SETS],
                 sa2v_lm_n[LM_VCHK], sa2v_lm_n[LM_DROP], sa2v_lm_n[LM_RUN], sa2v_lm_n[LM_KEPT], sa2v_lm_n[LM_VBAD], sa2v_lm_n[LM_RCMP], sa2v_lm_n[LM_RBAD]);
        sink(line);
    }
    if (sa2v_land_side) {
        snprintf(line, sizeof line, "LF land_side=%d decl rebuilds %u memo hits %u fills %u; verify compared %u mismatching %u", sa2v_land_side,
                 sa2v_lf_side_n[0], sa2v_lf_side_n[1], sa2v_lf_side_n[4], sa2v_lf_side_n[2], sa2v_lf_side_n[3]);
        sink(line);
    }
    if (sa2v_nl_chain || sa2v_nl_chain_vfy || sa2v_nlc_n[NLC_CALLS]) { sa2v_nlc_line(line, sizeof line); sink(line); }   /* NLC line (nl_chain) */
    if (!sa2v_land_fold) return;
    snprintf(line, sizeof line, "LF land_fold=%d models %u native %u (42BFF0 native %u) folded %u ecache hit %u miss %u rot_skip %u; verify chain cmp %u bad %u max_abs %.3g max_rel %.3g; top cmp %u diff %u max_dt %.3g max_dR %.3g vert_bound max %.4g mean %.4g; translate calls %u noland %u null %u; 42BFF0 via guest (shader change) %u",
             sa2v_land_fold, sa2v_lf_n[LF_MODELS], sa2v_lf_n[LF_NATIVE], sa2v_lf_n[LF_STOCK], sa2v_lf_n[LF_FOLDED], sa2v_lf_n[LF_ECACHE_HIT], sa2v_lf_n[LF_ECACHE_MISS],
             sa2v_lf_n[LF_ROT_SKIP], sa2v_lf_n[LF_VCMP], sa2v_lf_n[LF_VBAD], lf_vmax_abs, lf_vmax_rel, sa2v_lf_n[LF_VTOP], sa2v_lf_n[LF_VTOPBAD],
             lf_vmax_t, lf_vmax_r, lf_vmax_vert, lf_vcount_vert ? lf_vsum_vert / lf_vcount_vert : 0.0,
             sa2v_lf_n[LF_TCALL], sa2v_lf_n[LF_TNOLAND], sa2v_lf_n[LF_TNULL], sa2v_lf_n[LF_SHGUEST]);
    sink(line);
    char *q = line; q += snprintf(q, sizeof line, "LF redund (state: applied/same-value/forced-only):");
    for (int st = 0; st < 11; st++) if (sa2v_lf_redund[st][0]) q += snprintf(q, (size_t)(line + sizeof line - q), " %d:%u/%u/%u", st, sa2v_lf_redund[st][0], sa2v_lf_redund[st][1], sa2v_lf_redund[st][2]);
    sink(line);
}
