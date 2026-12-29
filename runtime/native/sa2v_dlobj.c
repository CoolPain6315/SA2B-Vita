/* sa2v_dlobj.c: deferred model-matrix uploads of 0x424350 (dlobj helper, 2026-10-30/31, branch dlobj from rc27 102fb51).
 *
 * Why (host tree probe on Dry Lagoon, stage 18; Vita CPUDISP 2026-10-30 23:14): the stage's two big object display callbacks
 * 0x6475A0 (112 calls/frame, 8.2 ms) and 0x6458A0 (31 calls, 5.4 ms) draw each instance through 0x716520 -> 0x42E6C0 ->
 * 0x42D340 + 0x42D500 with the light flag [0x1A55844] set. Per drawn instance 0x424350 (set the model matrix: transpose,
 * inverse 0x424FF0, transpose, three 4-register constant uploads VS c0-3 / PS c100-103 / VS c12-15 through the device
 * wrapper 0x866DE0, and rs+328h = the matrix) runs THREE times:
 *   0x42D340 (ret 0x42D3FF): the instance matrix M;
 *   0x42D500 flag path (ret 0x42D5EF): M' (0x426BA0 / 0x426BF0 of M), then the polygon list draws;
 *   0x42D500 flag path (ret 0x42D647): M again (the restore).
 * The first upload is overwritten by the second before any draw, and the restore by the next instance's 0x42D340 (host
 * share of 0x424350's subtree: 18.5 % of 0x6475A0, 10.3 % of 0x6458A0).
 *
 * What (dl_obj=1): at those three call sites 0x424350 does only its guest-memory write (rs+328h = the 16 matrix dwords) and
 * leaves the registers as the stock leaves them (EAX = 0 = the last upload's D3D_OK, ECX = 0 (rep movsd), EDX = 0Ch (the last
 * register argument 0x866DE0 loaded), EBX/ESI/EDI/EBP unchanged, ESP + 8, the status word's C0/C2/C3 cleared as the x86c
 * callees' epilogues leave them); the three uploads are kept PENDING (the matrix and the precision bit). A pending upload is
 *   - dropped when the next 0x424350 at one of the three sites comes first (it writes the same registers in full);
 *   - flushed (computed exactly as the guest: transposes as x87 float copies, 0x424FF0 = sa2v_native_ninja2.c's transcribed
 *     inverse, the same three Set*ShaderConstantF bodies of the front end in the same order) before anything that could
 *     observe those registers: every D3D9 COM method except the pure binds (SetRenderState / SetSamplerState /
 *     SetTextureStageState / SetTexture / SetStreamSource / SetIndices / SetVertexDeclaration / SetVertexShader /
 *     SetPixelShader, and Set{Vertex,Pixel}ShaderConstantF on other registers), every direct front-end draw / constant entry
 *     (sa2v_d3d9_fe_draw, sa2v_d3d9_fe_set_consts(_host), sa2v_d3d9_set_const_f when they overlap), and the natives that read
 *     the front end's state themselves (chunkdraw's CSKIP compare, land-fold verify, part_batch verify, ln3, the cull test,
 *     packets). The binds only write their own fields of the front end's state; constants are independent of them in D3D9.
 * So every draw, every constant read and every overlapping constant write sees the registers the stock leaves (VERIFIED by
 * dl_obj=2 on the host and the Vita, below). Not reproduced (as land_fold / part_batch): the dead stack frames of 0x424350 and
 * its callees below ESP, the front end's statistics (sets / sets_redundant) and its per-register dirty bits when the dropped
 * upload's values equal the next (diagnostic / redundant re-upload only).
 * Preconditions per call (else the stock body runs): the three sites; the wrapper's +F0h is 0x866DE0; its inner device's
 * +178h / +1B4h resolve to the front end's SetVertexShaderConstantF / SetPixelShaderConstantF on a live object with its tag;
 * no COM `after` hook, active trace (rt->trace), trap or glue clock (thunk_prof=1 only); in own-core mode the two slots are unlocked-callable; the matrix and rs+328h
 * inside the guest window and not partially overlapping.
 * Key: run.cfg dl_obj= (host env SA2V_DL_OBJ): 0 stock (one indirect call + a compare per 0x424350), 1 defer, 2 verify: the
 * stock runs; at every call the native computation is compared with the front end's registers after the stock uploads, and
 * the registers / status word / rs+328h with the values mode 1 leaves; at every flush point the front end's registers are
 * compared with what mode 1 would upload there (catches any writer of those registers that is not a flush point); 3: mode 1
 * plus a shadow of the 12 registers as the stock would hold them, compared with the front end at every backend call (catches
 * a reader that is not a flush point and a wrong replay). DLOBJ line: calls, deferred, dropped, flushed, refused, verify
 * compares / mismatches, shadow checks / bad, top flush reasons (source lines). Host difftest: tools/dlobj/diff.sh (VERIFIED
 * 2026-10-31: Dry Lagoon 786k real calls verify mism 0, flush checks 308k mism 0, shadow 1.19M bad 0; City Escape 65k / 24k /
 * 916k, 0; 5 mutants caught).
 * Live A/B (ab_live) dl_obj 0/1: a switch flushes nothing by itself; the next flush point resolves a pending upload. */
#include <stdint.h>
#include "sa2v_nce.h"
#include <string.h>
#include <math.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include <stdio.h>
#include <stdlib.h>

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
#  define N_SW  VITA_FPU_SW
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
#  define N_SW  HOST_FPU_SW
#endif
#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
#include "sa2v_rt.h"
#include "sa2v_com.h"
#include "sa2v_d3d9.h"
#include "sa2v_nrq.h"

typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline uint32_t fb(float v) { uint32_t u; memcpy(&u, &v, 4); return u; }
/* a float through the x87 (fld dword / fstp dword, as body_424fb0): the value, a NaN quieted (sa2v_native_logic.c's stf) */
static inline uint32_t x87cp(uint32_t u) {
    float v; memcpy(&v, &u, 4); const double t = (double)v; uint32_t o = fb((float)t);
    if ((o & 0x7F800000u) == 0x7F800000u && (o & 0x007FFFFFu)) o |= 0x00400000u;
    return o;
}
#define DLO_EDX 0x0Cu   /* EDX after the stock: the register argument 0x866DE0 loaded last (c12) */
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }

void sa2v_ninja2_inverse(const u8 *in16, u8 *out16, int p24, const u8 *g);   /* 0x424FF0 (sa2v_native_ninja2.c) */
int sa2v_d3d9_is_consts_fn(sa2v_com_fn fn, int ps);                          /* sa2v_d3d9.c */
extern uint64_t (*sa2v_glue_clock)(void);
extern int sa2v_com_unlocked_off;
extern int (*sa2v_dlo_hook)(u8 *s, u8 *g, int post);                          /* sa2v_native_logic.c's sub_424350 */

int sa2v_dl_obj;           /* run.cfg dl_obj= (main.c) / host env SA2V_DL_OBJ: 0 stock, 1 defer, 2 verify */
/* dl2 (2026-10-31): run.cfg dl_wide= (host env SA2V_DL_WIDE): 0 = the three sites above only; 1 = also the other callers of
 * 0x424350 seen on stages 18 / 13 / 25 / 5 (host histogram SA2V_DLO_HIST=1, 2026-10-31; each disassembled: a plain call whose
 * continuation reads nothing below ESP; 0x424350's effects do not depend on the caller):
 *   0x41FE23 (0x41FDE0: 0x426BF0 into a local, copy to the matrix table 0x1AF1160 + 40h * (n / 6), then 0x424350 of it; the
 *            object AND LandManager model path, ~250 calls / frame on Dry Lagoon);
 *   0x429121 (0x429108: 0x41FDE0, then at once 0x424350 of 0x1AF1160 again: the first upload is always dead);
 *   0x42D925, 0x42D9EE (0x42D8xx/9xx table-matrix draws), 0x780068, 0x4911A1, 0x423E15.
 * Takes effect only with dl_obj 1..3 (the mode decides defer / verify / shadow). Live A/B 0/1. */
int sa2v_dl_wide;
static inline int dlo_wide_site(uint32_t ret) {
    switch (ret) {
    case 0x0041FE23u: case 0x00429121u: case 0x0042D925u: case 0x0042D9EEu: case 0x00780068u: case 0x004911A1u: case 0x00423E15u:
    case 0x007595F4u: case 0x0075EB36u:
    /* Wave 49: all remaining verified-safe direct 0x424350 call sites (GUN Mech/Walker 0x780F83, Chao shadow/font/UI dead-first pairs) */
    case 0x00780F83u: case 0x006D805Du: case 0x006EEFC2u: case 0x006F13DEu: case 0x006FA7C9u: case 0x007735D8u:
    case 0x0077FE76u: case 0x00791CE0u: case 0x0063540Eu: case 0x0063CB53u: case 0x006BC34Du: case 0x00510D0Au: case 0x00517B94u:
    case 0x0041E881u: case 0x00543DA6u: case 0x00543DB7u: case 0x00558EEAu: case 0x00558EFAu: case 0x005594B3u: case 0x005594C3u:
    case 0x005598DDu: case 0x005598EDu: case 0x00559D66u: case 0x00559D77u: case 0x00583D26u: case 0x00583D37u:
    case 0x00584597u: case 0x005845A8u: case 0x00781D7Eu: case 0x00781D8Fu: return 1;
    default: return 0;
    }
}
uint32_t sa2v_dlo_n[13];
enum { DN_CALLS, DN_DEFER, DN_DROP, DN_FLUSH, DN_REFUSED, DN_VCALL, DN_VBAD, DN_VFLUSH, DN_VFBAD, DN_OTHER, DN_SITE2, DN_SITE3, DN_WIDE };
static struct { int on; uint32_t m[16]; int p24; u8 *g; sa2v_d3d9 *d; uint32_t t1[16], t2[16]; int taken; } P;   /* the pending upload; taken (D2, s.15): its matrix went out in an instance item */
static uint32_t TKfb[16]; static int TKfbv;   /* D2: the guest's fallback matrix [0x1AF1A50] as last handed to the item stream */
extern uint32_t sa2v_dlo_take_n[4];   /* (sa2v_d3d9.c) taken, fallback matrix changes, refused, late flushes of a taken upload */
#define NWHY 24
static struct { int why; uint32_t n; } W[NWHY];
static uint32_t dlo_first_bad;   /* verify: what the first mismatch was (bits) */

extern int sa2v_r24x __attribute__((weak));
/* T1 = transpose(M) (0x424FB0), N = inverse(T1) (0x424FF0), T2 = transpose(N) (0x424FB0), all as the guest's float copies */
static void dlo_compute(const uint32_t *m, int p24, const u8 *g, uint32_t *t1, uint32_t *t2) {
    if (__builtin_expect(p24 && &sa2v_r24x && sa2v_r24x >= 1, 1)) {
        /* rv1213z: pure-float32 transpose + direct affine inverse^T (strict-aliasing clean via memcpy) */
        t1[0]  = m[0];  t1[1]  = m[4];  t1[2]  = m[8];  t1[3]  = m[12];
        t1[4]  = m[1];  t1[5]  = m[5];  t1[6]  = m[9];  t1[7]  = m[13];
        t1[8]  = m[2];  t1[9]  = m[6];  t1[10] = m[10]; t1[11] = m[14];
        t1[12] = m[3];  t1[13] = m[7];  t1[14] = m[11]; t1[15] = m[15];
        float f[16]; memcpy(f, t1, 64);
        if (f[15] == 1.0f) {
            const int formB = (f[3] == 0.0f && f[7] == 0.0f && f[11] == 0.0f);
            const int formA = (f[12] == 0.0f && f[13] == 0.0f && f[14] == 0.0f);
            if (formB || formA) {
                const float m0 = f[0], m1 = f[1], m2 = f[2];
                const float m4 = f[4], m5 = f[5], m6 = f[6];
                const float m8 = f[8], m9 = f[9], m10 = f[10];
                const float c00 = m5 * m10 - m6 * m9;
                const float r0n = m0 * m0 + m1 * m1 + m2 * m2;
                const float r1n = m4 * m4 + m5 * m5 + m6 * m6;
                const float r2n = m8 * m8 + m9 * m9 + m10 * m10;
                const float d01 = m0 * m4 + m1 * m5 + m2 * m6;
                const float d02 = m0 * m8 + m1 * m9 + m2 * m10;
                const float d12 = m4 * m8 + m5 * m9 + m6 * m10;
                /* Wave 13: orthonormal 3x3 fast path (inverse == transpose, zero divide/cofactors — speeds up Core 2 Chao/UPO!) */
                if (fabsf(r0n - 1.0f) < 1e-4f && fabsf(r1n - 1.0f) < 1e-4f && fabsf(r2n - 1.0f) < 1e-4f &&
                    fabsf(d01) < 1e-4f && fabsf(d02) < 1e-4f && fabsf(d12) < 1e-4f) {
                    float o[16];
                    o[0] = m0; o[1] = m1; o[2] = m2;
                    o[4] = m4; o[5] = m5; o[6] = m6;
                    o[8] = m8; o[9] = m9; o[10] = m10;
                    if (formB) {
                        o[3]  = -(f[12] * m0 + f[13] * m1 + f[14] * m2);
                        o[7]  = -(f[12] * m4 + f[13] * m5 + f[14] * m6);
                        o[11] = -(f[12] * m8 + f[13] * m9 + f[14] * m10);
                        o[12] = 0.0f; o[13] = 0.0f; o[14] = 0.0f;
                    } else {
                        o[3] = 0.0f; o[7] = 0.0f; o[11] = 0.0f;
                        o[12] = -(m0 * f[3] + m4 * f[7] + m8 * f[11]);
                        o[13] = -(m1 * f[3] + m5 * f[7] + m9 * f[11]);
                        o[14] = -(m2 * f[3] + m6 * f[7] + m10 * f[11]);
                    }
                    o[15] = 1.0f;
                    memcpy(t2, o, 64);
                    return;
                }
                const float c01 = m6 * m8  - m4 * m10;
                const float c02 = m4 * m9  - m5 * m8;
                const float det = m0 * c00 + m1 * c01 + m2 * c02;
                const float adet = det < 0.0f ? -det : det;
                if (adet > 1.1920929e-7f) {
                    const float k = 1.0f / det;
                    const float i00 = c00 * k, i01 = (m2 * m9 - m1 * m10) * k, i02 = (m1 * m6 - m2 * m5) * k;
                    const float i10 = c01 * k, i11 = (m0 * m10 - m2 * m8) * k, i12 = (m2 * m4 - m0 * m6) * k;
                    const float i20 = c02 * k, i21 = (m1 * m8 - m0 * m9)  * k, i22 = (m0 * m5 - m1 * m4) * k;
                    float o[16];
                    /* store transpose(N) directly into t2 */
                    o[0] = i00; o[1] = i10; o[2] = i20;
                    o[4] = i01; o[5] = i11; o[6] = i21;
                    o[8] = i02; o[9] = i12; o[10] = i22;
                    if (formB) {
                        o[3]  = -(f[12] * i00 + f[13] * i10 + f[14] * i20);
                        o[7]  = -(f[12] * i01 + f[13] * i11 + f[14] * i21);
                        o[11] = -(f[12] * i02 + f[13] * i12 + f[14] * i22);
                        o[12] = 0.0f; o[13] = 0.0f; o[14] = 0.0f;
                    } else {
                        o[3] = 0.0f; o[7] = 0.0f; o[11] = 0.0f;
                        o[12] = -(i00 * f[3] + i01 * f[7] + i02 * f[11]);
                        o[13] = -(i10 * f[3] + i11 * f[7] + i12 * f[11]);
                        o[14] = -(i20 * f[3] + i21 * f[7] + i22 * f[11]);
                    }
                    o[15] = 1.0f;
                    memcpy(t2, o, 64);
                    return;
                } else {
                    uint32_t fb_[16]; memcpy(fb_, g + 0x01AF1A50u, 64);
                    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) t2[4 * i + j] = fb_[4 * j + i];
                    return;
                }
            }
        }
    }
    uint32_t n[16];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) t1[4 * i + j] = x87cp(m[4 * j + i]);
    sa2v_ninja2_inverse((const u8 *)t1, (u8 *)n, p24, g);
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) t2[4 * i + j] = x87cp(n[4 * j + i]);
}
static void dlo_why(int why) {
    for (int i = 0; i < NWHY; i++) { if (W[i].why == why) { W[i].n++; return; } if (!W[i].n) { W[i].why = why; W[i].n = 1; return; } }
}
static int dlo_cmp_fe(sa2v_d3d9 *d, const uint32_t *t1, const uint32_t *t2) {
    int bad = 0;
    if (memcmp(d->st.vsf[0], t1, 64)) bad |= 1;
    if (memcmp(d->st.psf[100], t1, 64)) bad |= 2;
    if (memcmp(d->st.vsf[12], t2, 64)) bad |= 4;
    return bad;
}
/* mode 3 (host / hardware check of mode 1 itself): SH = the 12 registers as the STOCK would hold them (VS c0-3 = r[0..3],
 * PS c100-103 = r[4..7], VS c12-15 = r[8..11]); updated at the deferred calls (with the stock's values) and by every other
 * write of those registers (front end hook, not for the flush's own replays); every backend call compares the front end
 * with it (a reader that is not a flush point, or a wrong replay, shows as a mismatch) */
static struct { uint32_t r[12][4]; uint32_t valid; int in_flush; uint32_t chk, bad, first; } SH;
static inline int sh_slot(int ps, uint32_t reg) { return ps ? (reg >= 100u && reg < 104u ? (int)(reg - 96u) : -1) : (reg < 4u ? (int)reg : reg >= 12u && reg < 16u ? (int)(reg - 4u) : -1); }
static void dlo_wr(int ps, uint32_t start, const uint8_t *src, uint32_t n) {
    if (SH.in_flush) return;
    for (uint32_t i = 0; i < n; i++) { const int k = sh_slot(ps, start + i); if (k >= 0) { memcpy(SH.r[k], src + 16u * i, 16); SH.valid |= 1u << k; } }
}
static void dlo_chk(sa2v_d3d9 *d) {
    if (SH.in_flush) return;   /* rc29: a particle_merge batch closed by the flush's own first setter is drawn with the pre-upload state = the stock's state at that point; the shadow already holds the new values (false positive) */
    SH.chk++;
    for (int k = 0; k < 12; k++) if (SH.valid & (1u << k)) {
        const float *fe = k < 4 ? d->st.vsf[k] : k < 8 ? d->st.psf[96 + k] : d->st.vsf[4 + k];
        if (memcmp(fe, SH.r[k], 16)) { SH.bad++; if (!SH.first) SH.first = SH.chk; return; }
    }
}
/* native render queue (rq_const bit 2, sa2v_nrq.h): cache of the computed matrices + the last flush's matrix and the front end's write generations of the 12 registers */
#define RQ_DC 64u
typedef struct { uint32_t key, epoch; int p24; uint32_t m[16], t1[16], t2[16]; } dlo_ce;
static dlo_ce DC[RQ_DC];
static struct { uint32_t m[16]; int p24; sa2v_d3d9 *d; uint32_t epoch, gen[12]; int valid; } LF;
static inline uint32_t dlo_hash(const uint32_t *m, int p24) {
    uint32_t h = 2166136261u ^ (uint32_t)p24;
    for (int i = 0; i < 16; i += 4) {
        h = (h ^ m[i])     * 16777619u;
        h = (h ^ m[i + 1]) * 16777619u;
        h = (h ^ m[i + 2]) * 16777619u;
        h = (h ^ m[i + 3]) * 16777619u;
    }
    return h ^ (h >> 15);
}
static inline void dlo_gens(const sa2v_d3d9 *d, uint32_t *o) {
    memcpy(o,     &d->cgen[0][0],   16);
    memcpy(o + 4, &d->cgen[1][100], 16);
    memcpy(o + 8, &d->cgen[0][12],  16);
}
static inline int dlo_eq64(const void *a, const void *b) {
    typedef uint32_t __attribute__((may_alias, aligned(1))) dlo_u32u;
    const dlo_u32u *pa = (const dlo_u32u *)a, *pb = (const dlo_u32u *)b;
    uint32_t d = 0;
    for (unsigned i = 0; i < 16u; i += 4u)
        d |= (pa[i] ^ pb[i]) | (pa[i + 1u] ^ pb[i + 1u]) | (pa[i + 2u] ^ pb[i + 2u]) | (pa[i + 3u] ^ pb[i + 3u]);
    return d == 0u;
}
static inline int dlo_eq48(const void *a, const void *b) {
    typedef uint32_t __attribute__((may_alias, aligned(1))) dlo_u32u;
    const dlo_u32u *pa = (const dlo_u32u *)a, *pb = (const dlo_u32u *)b;
    uint32_t d = 0;
    for (unsigned i = 0; i < 12u; i += 4u)
        d |= (pa[i] ^ pb[i]) | (pa[i + 1u] ^ pb[i + 1u]) | (pa[i + 2u] ^ pb[i + 2u]) | (pa[i + 3u] ^ pb[i + 3u]);
    return d == 0u;
}
static inline int dlo_is_id64(const void *p) {
    typedef uint32_t __attribute__((may_alias, aligned(1))) dlo_u32u;
    const dlo_u32u *w = (const dlo_u32u *)p;
    /* Wave 33: 1-word early reject skips 15 loads on 95%+ non-identity matrices */
    if (__builtin_expect(w[0] != 0x3F800000u, 1)) return 0;
    return (((w[5] ^ 0x3F800000u) | (w[10] ^ 0x3F800000u) | (w[15] ^ 0x3F800000u) |
             w[1] | w[2] | w[3] | w[4] | w[6] | w[7] | w[8] | w[9] | w[11] | w[12] | w[13] | w[14]) == 0u);
}
static inline int dlo_fe_is_id(const sa2v_d3d9 *d) {
    return dlo_is_id64(d->st.vsf[0]) && dlo_is_id64(d->st.psf[100]) && dlo_is_id64(d->st.vsf[12]);
}
static inline __attribute__((always_inline)) void dlo_cp64(void *dst, const void *src) {
#if defined(__ARM_NEON)
    const uint8_t *s_ = (const uint8_t *)src; uint8_t *d_ = (uint8_t *)dst;
    uint8x16_t q0 = vld1q_u8(s_), q1 = vld1q_u8(s_ + 16u), q2 = vld1q_u8(s_ + 32u), q3 = vld1q_u8(s_ + 48u);
    vst1q_u8(d_, q0); vst1q_u8(d_ + 16u, q1); vst1q_u8(d_ + 32u, q2); vst1q_u8(d_ + 48u, q3);
#else
    memcpy(dst, src, 64);
#endif
}
static inline __attribute__((always_inline)) void dlo_cp64_dual(void *d1, void *d2, const void *src) {
#if defined(__ARM_NEON)
    const uint8_t *s_ = (const uint8_t *)src; uint8_t *a_ = (uint8_t *)d1, *b_ = (uint8_t *)d2;
    uint8x16_t q0 = vld1q_u8(s_), q1 = vld1q_u8(s_ + 16u), q2 = vld1q_u8(s_ + 32u), q3 = vld1q_u8(s_ + 48u);
    vst1q_u8(a_, q0); vst1q_u8(a_ + 16u, q1); vst1q_u8(a_ + 32u, q2); vst1q_u8(a_ + 48u, q3);
    vst1q_u8(b_, q0); vst1q_u8(b_ + 16u, q1); vst1q_u8(b_ + 32u, q2); vst1q_u8(b_ + 48u, q3);
#else
    memcpy(d1, src, 64); memcpy(d2, src, 64);
#endif
}
/* the flush (front end: sa2v_dlo_flush_fn, through SA2V_DLO_FLUSH / SA2V_DLO_FLUSH_OV) */
static void dlo_flush(int why) {
    if (!P.on) return;
    P.on = 0; sa2v_dlo_pend = 0;
    dlo_why(why);
    if (!P.g) {   /* verify: the stock already uploaded; the front end must hold what mode 1 would upload now */
        sa2v_dlo_n[DN_VFLUSH]++;
        const int b = dlo_cmp_fe(P.d, P.t1, P.t2);
        if (b) { sa2v_dlo_n[DN_VFBAD]++; if (!dlo_first_bad) dlo_first_bad = 0x100u | (uint32_t)b; }
        return;
    }
    uint32_t t1[16], t2[16];
    const u8 *const cg = P.taken ? (const u8 *)((uintptr_t)(const void *)TKfb - (uintptr_t)0x01AF1A50u) : P.g;   /* D2: a taken upload flushed late = the registers the stock flush at its replay made (fallback matrix as of the take) */
    if (P.taken) { P.taken = 0; sa2v_dlo_take_n[3]++; }
    const int rqd = (sa2v_rq_const & RQC_DLO) != 0, rqv = (sa2v_rq_const & RQC_VERIFY) != 0, rqs = sa2v_rq_stat != 0;
    static const uint32_t ID44[16] = {
        0x3F800000u, 0u, 0u, 0u,  0u, 0x3F800000u, 0u, 0u,
        0u, 0u, 0x3F800000u, 0u,  0u, 0u, 0u, 0x3F800000u
    };
    int skip = 0; uint32_t g0[12];
    const int is_id = dlo_is_id64(P.m);
    if (!rqv && sa2v_dl_obj == 1) {
        if (is_id && dlo_fe_is_id(P.d)) {
            if (rqd) { RQ_N(RQN_DL_CALLS); RQ_N(RQN_DL_HIT); RQ_N(RQN_DL_SKIP); }
            sa2v_dlo_n[DN_FLUSH]++;
            return;
        }
        if (LF.valid && LF.d == P.d && LF.p24 == P.p24 && LF.m[12] == P.m[12] && dlo_eq64(LF.m, P.m) &&
            (is_id || (rqd && LF.epoch == sa2v_rq_epoch))) {
            dlo_gens(P.d, g0);
            if (dlo_eq48(LF.gen, g0)) {
                if (rqd) { RQ_N(RQN_DL_CALLS); RQ_N(RQN_DL_HIT); RQ_N(RQN_DL_SKIP); }
                sa2v_dlo_n[DN_FLUSH]++;
                return;
            }
        }
    }
    const uint32_t *pt1 = t1, *pt2 = t2;
    if (rqd) {   /* native render queue (docs/NATIVE_RQ.md): check last-flush exact match FIRST before hashing/probing DC */
        RQ_N(RQN_DL_CALLS);
        if (rqv || sa2v_dl_obj != 1) {
            dlo_gens(P.d, g0);
            if (LF.valid && LF.epoch == sa2v_rq_epoch && LF.d == P.d && LF.p24 == P.p24 && dlo_eq64(LF.m, P.m) && dlo_eq48(LF.gen, g0)) {
                if (!rqv) { RQ_N(RQN_DL_HIT); RQ_N(RQN_DL_SKIP); sa2v_dlo_n[DN_FLUSH]++; return; }
                skip = 1;
            }
        }
        if (is_id) {
            pt1 = ID44; pt2 = ID44; RQ_N(RQN_DL_HIT);
        } else {
            const uint32_t h = dlo_hash(P.m, P.p24); dlo_ce *e = &DC[h & (RQ_DC - 1u)];
            if (e->epoch == sa2v_rq_epoch && e->key == h && e->p24 == P.p24 && dlo_eq64(e->m, P.m)) {
                pt1 = e->t1; pt2 = e->t2; RQ_N(RQN_DL_HIT);
                if (rqv) { uint32_t a[16], b[16]; dlo_compute(P.m, P.p24, cg, a, b); if (!dlo_eq64(a, pt1) || !dlo_eq64(b, pt2)) RQ_N(RQN_DL_BAD); }
            } else {
                RQ_N(RQN_DL_MISS); { NCE_T0(); dlo_compute(P.m, P.p24, cg, t1, t2); NCE_T1(14); }
                dlo_cp64(e->m, P.m); dlo_cp64(e->t1, t1); dlo_cp64(e->t2, t2); e->key = h; e->p24 = P.p24; e->epoch = sa2v_rq_epoch;
            }
        }
    } else {
        if (is_id) { pt1 = ID44; pt2 = ID44; }
        else { NCE_T0(); dlo_compute(P.m, P.p24, cg, t1, t2); NCE_T1(14); }
        if (rqs) { dlo_gens(P.d, g0); if (LF.valid && dlo_eq64(LF.m, P.m) && LF.p24 == P.p24) RQ_N(RQN_DL_SAMEM); }
    }
    if (skip && !rqv) { RQ_N(RQN_DL_SKIP); sa2v_dlo_n[DN_FLUSH]++; return; }
    if (rqs || rqv) dlo_gens(P.d, g0);
    uint32_t g1[12];
    NCE_T0();
    SH.in_flush = 1;
    sa2v_d3d9_fe_set_dlo12(P.d, pt1, pt2, (rqd || rqs || (!rqv && sa2v_dl_obj == 1)) ? g1 : NULL);
    SH.in_flush = 0;
    NCE_T1(15);
    sa2v_dlo_n[DN_FLUSH]++;
    if (rqd || rqs || (!rqv && sa2v_dl_obj == 1)) {
        if (rqv || rqs) {
            const int same = dlo_eq48(g0, g1);
            if (rqd && skip && !same) RQ_N(RQN_DL_BAD);
            if (rqd && skip) RQ_N(RQN_DL_SKIP);
            if (rqs && same) RQ_N(RQN_DL_NOOP);
        }
        dlo_cp64(LF.m, P.m); LF.p24 = P.p24; LF.d = P.d; LF.epoch = sa2v_rq_epoch; memcpy(LF.gen, g1, sizeof g1); LF.valid = 1;
    }
}

/* ---- D2 (docs/NATIVE_S2.md s.15): the pending upload's matrix leaves core 0 inside an instance item; the submission thread computes the 12 registers.
 * sa2v_dlo_take (core 0, at a D1 replay's draw): 0 = nothing pending (the front end's registers are current); -1 = pending but not takeable (verify / shadow
 * modes): the caller draws inline; else 1 (| 2 when p24) with m[] = the matrix, | 4 when fbm[] = the guest's fallback matrix [0x1AF1A50] changed since it was
 * last handed out (the item stream must carry it first). The upload STAYS pending on core 0: the next reader / overlapping writer / inline draw flushes it as
 * always, the next 0x424350 drops it. peek = 1 (d2=2): nothing is counted as taken. */
static volatile uint32_t TKfpscr;
int sa2v_dlo_take(uint32_t *m, uint32_t *fbm, int peek) {
    if (!P.on) return 0;
    if (!P.g || sa2v_dl_obj != 1) { sa2v_dlo_take_n[2]++; return -1; }
    int r = 1 | (P.p24 ? 2 : 0);
    memcpy(m, P.m, 64);
    if (!P.taken && (!TKfbv || !dlo_eq64(TKfb, P.g + 0x01AF1A50u))) {   /* (a second strip of the same upload: the matrix as of the first take, as the one stock flush) */ memcpy(TKfb, P.g + 0x01AF1A50u, 64); TKfbv = 1; memcpy(fbm, TKfb, 64); r |= 4; sa2v_dlo_take_n[1]++; }
#if defined(__vita__) && defined(__arm__)
    { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f)); __atomic_store_n(&TKfpscr, f, __ATOMIC_RELAXED); }
#endif
    if (!peek) { sa2v_dlo_take_n[0]++; P.taken = 1; }
    return r;
}
/* the submission thread's side (sa2v_gfx_inst_mtx): the same function of (matrix, precision bit) as the flush, with the fallback matrix from the item stream
 * instead of guest memory, under the FPSCR core 0 had at the take (rounding / flush-to-zero bits are per thread on the Vita) */
static void dlo_inst_mtx(const uint32_t *m, int p24, const uint32_t *fbm, uint32_t *t1, uint32_t *t2) {
#if defined(__vita__) && defined(__arm__)
    /* neon2: compare only FPSCR control bits (FZ/DN/RMode = 0x03C00000), ignoring NZCV & sticky exception flags so we avoid 2x VFP pipeline flushes per D2 item */
    uint32_t f0; __asm__ volatile("vmrs %0, fpscr" : "=r"(f0));
    const uint32_t f1 = __atomic_load_n(&TKfpscr, __ATOMIC_RELAXED);
    const int chg = ((f1 ^ f0) & 0x03C00000u) != 0u;
    if (__builtin_expect(chg, 0)) __asm__ volatile("vmsr fpscr, %0" : : "r"((f0 & ~0x03C00000u) | (f1 & 0x03C00000u)));
#endif
    dlo_compute(m, p24, (const u8 *)((uintptr_t)(const void *)fbm - (uintptr_t)0x01AF1A50u), t1, t2);
#if defined(__vita__) && defined(__arm__)
    if (__builtin_expect(chg, 0)) __asm__ volatile("vmsr fpscr, %0" : : "r"(f0));
#endif
}

/* rpk chunk replay (sa2v_rpk.h): the pending upload's matrix for a packet entry (core 0; nothing changes, the upload stays pending as it is), and the 12 registers
 * from it on the packet thread: 1 = pending and usable (dl_obj=1), 0 = not (the caller draws inline). fbm = the guest's fallback matrix [0x1AF1A50] as of now. */
int sa2v_dlo_peek(uint32_t m[16], uint32_t fbm[16], int *p24) {
    if (!P.on || !P.g || sa2v_dl_obj != 1 || P.taken) return 0;
    memcpy(m, P.m, 64); memcpy(fbm, P.g + 0x01AF1A50u, 64); *p24 = P.p24;
#if defined(__vita__) && defined(__arm__)
    { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f)); __atomic_store_n(&TKfpscr, f, __ATOMIC_RELAXED); }
#endif
    return 1;
}
/* ce60-mbake (sa2v_mbake.c): the pending upload for a model-bake run. 0 = none / not usable (dl_obj != 1). m = its matrix, fbm = the fallback matrix the
 * stock flush would use now (as of the first take when already taken), p24 its precision bit. commit = 1: the upload is marked TAKEN (its late flush, if
 * any reader comes, uses that fallback matrix = the registers the stock flush made) and D2's last-sent fallback matrix is forgotten (the next D2 take
 * sends it again: this run carried it in its own header, not in the item stream). */
int sa2v_dlo_mbk(uint32_t m[16], uint32_t fbm[16], int *p24, int commit) {
    if (!P.on || !P.g || sa2v_dl_obj != 1) return 0;
    dlo_cp64(m, P.m); *p24 = P.p24;
    dlo_cp64(fbm, P.taken ? (const void *)TKfb : (const void *)(P.g + 0x01AF1A50u));
    if (commit) {
        if (!P.taken) { dlo_cp64(TKfb, P.g + 0x01AF1A50u); P.taken = 1; }
        TKfbv = 0; sa2v_dlo_take_n[0]++;
#if defined(__vita__) && defined(__arm__)
        { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f)); __atomic_store_n(&TKfpscr, f, __ATOMIC_RELAXED); }
#endif
    }
    return 1;
}
/* Wave 34B: zero-copy commit counterpart to sa2v_dlo_mbk(..., commit=0) */
void sa2v_dlo_mbk_commit(void) {
    if (!P.on || !P.g || sa2v_dl_obj != 1) return;
    if (!P.taken) { dlo_cp64(TKfb, P.g + 0x01AF1A50u); P.taken = 1; }
    TKfbv = 0; sa2v_dlo_take_n[0]++;
#if defined(__vita__) && defined(__arm__)
    { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f)); __atomic_store_n(&TKfpscr, f, __ATOMIC_RELAXED); }
#endif
}
void sa2v_dlo_regs(const uint32_t m[16], int p24, const uint32_t fbm[16], uint32_t t1[16], uint32_t t2[16]) { dlo_inst_mtx(m, p24, fbm, t1, t2); }   /* VS c0-3 = PS c100-103 = t1, VS c12-15 = t2 */
/* the preconditions (cached on the words they read; the object's liveness and tag are rechecked every call) */
static struct { uint32_t dev, vt, inner, ivt, t0, t1, res_gen; sa2v_com_obj *o; sa2v_rt *rt; sa2v_d3d9 *d; int ok; } C;
static int dlo_rsn, dlo_after_ok;   /* the last refusal's reason (DLOBJ line) */
#define RF(k) do { dlo_rsn = (k); return NULL; } while (0)
void sa2v_dlo_drop(void) {
    if (P.on && sa2v_dl_obj == 1) { P.on = 0; P.taken = 0; sa2v_dlo_pend = 0; sa2v_dlo_n[DN_DROP]++; }
}
int sa2v_dlo_pending_is_id(void) {
    static const uint32_t ID44[16] = {
        0x3F800000u, 0u, 0u, 0u,  0u, 0x3F800000u, 0u, 0u,
        0u, 0u, 0x3F800000u, 0u,  0u, 0u, 0u, 0x3F800000u
    };
    return !P.on || dlo_eq64(P.m, ID44);
}
static __attribute__((noinline, cold)) sa2v_d3d9 *dlo_ready_slow(u8 *g, sa2v_rt *rt) {
    if (!rt) RF(1);
    if (!rt->com || rt->trace || rt->trapped) RF(2);
    /* (no trace_fn test: the Vita's main.c always installs it; tracing is on only with rt->trace, refused above) */
    if (sa2v_glue_clock) RF(4);
    sa2v_com *c = (sa2v_com *)rt->com;
    sa2v_d3d9 *d = (sa2v_d3d9 *)c->d3d9;
    if (!d) RF(11);
    const uint32_t dev = rd32(g + 0x01A557C0u);
    if (dev < rt->lo || dev + 0x40u > rt->hi) RF(12);
    const uint32_t vt = rd32(g + dev), inner = rd32(g + dev + 0x38u);
    if (vt < rt->lo || vt + 0x100u > rt->hi || inner < rt->lo || inner + 8u > rt->hi) RF(13);
    if (rd32(g + vt + 0xF0u) != 0x00866DE0u) RF(14);
    const uint32_t ivt = rd32(g + inner);
    if (ivt < rt->lo || ivt + 0x1B8u > rt->hi) RF(15);
    const uint32_t t0 = rd32(g + ivt + 0x178u), t1 = rd32(g + ivt + 0x1B4u);
    if (!(C.ok && C.dev == dev && C.vt == vt && C.inner == inner && C.ivt == ivt && C.t0 == t0 && C.t1 == t1 && C.rt == rt && C.d == d)) {
        C.ok = 0;
        const uint32_t i0 = t0 - SA2V_COM_BASE, i1 = t1 - SA2V_COM_BASE;
        if (i0 >= SA2V_COM_END - SA2V_COM_BASE || i1 >= SA2V_COM_END - SA2V_COM_BASE || (i0 | i1) & (SA2V_COM_STRIDE - 1u)) RF(16);
        const unsigned ty0 = i0 / SA2V_COM_STRIDE / SA2V_COM_SLOTS, ty1 = i1 / SA2V_COM_STRIDE / SA2V_COM_SLOTS;
        struct sa2v_com_fast *f0 = &c->fast[0][0] + i0 / SA2V_COM_STRIDE, *f1 = &c->fast[0][0] + i1 / SA2V_COM_STRIDE;
        if (ty0 != ty1 || !sa2v_d3d9_is_consts_fn(f0->fn, 0) || !sa2v_d3d9_is_consts_fn(f1->fn, 1)) RF(17);
        const uint32_t off = inner - c->obj_base, oi = off / SA2V_COM_OBJ_STRIDE;
        if ((off & (SA2V_COM_OBJ_STRIDE - 1u)) || oi >= c->nobjs) RF(18);
        sa2v_com_obj *o = &c->objs[oi];
        if (o->type != ty0) RF(19);
        if (rt->hooks.rt_enter && (!f0->unlocked || !f1->unlocked)) RF(20);
        C.dev = dev; C.vt = vt; C.inner = inner; C.ivt = ivt; C.t0 = t0; C.t1 = t1; C.o = o; C.rt = rt; C.d = d; C.res_gen = d->res_gen; C.ok = 1;
    } else {
        C.res_gen = d->res_gen;
    }
    if (!C.o->live) RF(21);
    if (rd32(g + inner + 4u) != SA2V_COM_TAG) RF(23);
    if (c->after[C.o->type] && !dlo_after_ok) RF(24);   /* (host harness: its recorder's after hook; env SA2V_DL_OBJ_AFTER=1 accepts it) */
    if (rt->hooks.rt_enter && sa2v_com_unlocked_off) RF(22);
    return d;
}
static inline sa2v_d3d9 *dlo_ready(u8 *g, sa2v_rt *rt) {
    if (__builtin_expect(C.ok && rt == C.rt && rt && !(rt->trace | rt->trapped) && !sa2v_glue_clock &&
        C.d && C.o->live && rd32(g + 0x01A557C0u) == C.dev &&
        !((sa2v_com *)rt->com)->after[C.o->type] && (!rt->hooks.rt_enter || !sa2v_com_unlocked_off), 1)) {
        return C.d;
    }
    return dlo_ready_slow(g, rt);
}

/* what mode 1 leaves instead of the stock body (one function for mode 1 and the verify's compare): EAX / ECX / EDX, ESP, the
 * status word, and the 16 dwords for rs+328h */
typedef struct { uint32_t eax, ecx, edx, esp; uint16_t sw; uint32_t rs328[16]; } dlo_eff;
static void dlo_effects(dlo_eff *e, uint32_t E, uint16_t sw_in, const uint32_t *m) {
    e->eax = 0; e->ecx = 0; e->edx = DLO_EDX; e->esp = E + 8u;
    e->sw = (uint16_t)(sw_in & ~0x4500u);
    memcpy(e->rs328, m, 64);                       /* rep movsd: rs+328h = the matrix */
}
static struct { uint32_t E, regs[8], m[16], rs; uint16_t sw; int p24, hadp; sa2v_d3d9 *d; int armed; } V;   /* verify: the entry */
#if !defined(__arm__)
/* host diagnostic (env SA2V_DLO_HIST=1): the return addresses of the 0x424350 calls outside the sites, printed with the DLOBJ line */
static int dlo_hist;
static struct { uint32_t ret, n; } HI[32];
static void dlo_hist_add(uint32_t ret) {
    for (int i = 0; i < 32; i++) { if (HI[i].ret == ret) { HI[i].n++; return; } if (!HI[i].n) { HI[i].ret = ret; HI[i].n = 1; return; } }
}
#endif
extern sa2v_rt *sa2v_cur_rt;
static __attribute__((noinline, cold)) int dlo_424350_slow(u8 *s, u8 *g, int post) {
    const int mode = sa2v_dl_obj;
    if (post) {
        if (!V.armed) return 0;
        V.armed = 0;
        uint32_t t1[16], t2[16];
        dlo_compute(V.m, V.p24, g, t1, t2);
        int bad = dlo_cmp_fe(V.d, t1, t2);
        uint16_t sw; memcpy(&sw, s + N_SW, 2);
        dlo_eff e; dlo_effects(&e, V.E, V.sw, V.m);
        if (rd32(s + N_EAX) != e.eax || rd32(s + N_ECX) != e.ecx || rd32(s + N_EDX) != e.edx) bad |= 8;
        if (rd32(s + N_EBX) != V.regs[3] || rd32(s + N_EBP) != V.regs[4] || rd32(s + N_ESI) != V.regs[5] || rd32(s + N_EDI) != V.regs[6]) bad |= 16;
        if (rd32(s + N_ESP) != e.esp) bad |= 32;
        if (sw != e.sw) bad |= 64;
        if (memcmp(g + V.rs + 0x328u, e.rs328, 64)) bad |= 128;
        sa2v_dlo_n[DN_VCALL]++;
        if (bad) { sa2v_dlo_n[DN_VBAD]++; if (!dlo_first_bad) dlo_first_bad = (uint32_t)bad; }
        if (V.hadp) sa2v_dlo_n[DN_DROP]++;
        memcpy(P.m, V.m, 64); P.p24 = V.p24; P.g = NULL; P.d = V.d; memcpy(P.t1, t1, 64); memcpy(P.t2, t2, 64);
        P.on = 1; P.taken = 0; sa2v_dlo_pend = 1;
        return 0;
    }
    sa2v_dlo_chk = mode == 3;
    if (mode < 1 || mode > 3) return 0;
    const uint32_t E = rd32(s + N_ESP), ret = rd32(g + E);
    if (ret != 0x0042D3FFu && ret != 0x0042D5EFu && ret != 0x0042D647u && !(sa2v_dl_wide && dlo_wide_site(ret))) {
#if !defined(__arm__)
        if (dlo_hist) { dlo_hist_add(ret); if (!(sa2v_dlo_n[DN_OTHER] & 65535u)) { void dlo_host_tick(void); dlo_host_tick(); } }
#endif
        sa2v_dlo_n[DN_OTHER]++; return 0;
    }
    sa2v_dlo_n[DN_CALLS]++;
    if (ret == 0x0042D5EFu) sa2v_dlo_n[DN_SITE2]++; else if (ret == 0x0042D647u) sa2v_dlo_n[DN_SITE3]++; else if (ret != 0x0042D3FFu) sa2v_dlo_n[DN_WIDE]++;
    sa2v_rt *rt = sa2v_cur_rt;
#if !defined(__arm__)
    { extern sa2v_rt *g_rtp __attribute__((weak)); if (!rt && &g_rtp) rt = g_rtp; }
#endif
    sa2v_d3d9 *d = dlo_ready(g, rt);
    const uint32_t mp = rd32(s + N_EAX), rs = rd32(g + E + 4u);
    if (!d || mp < rt->lo || mp + 64u > rt->hi || rs < rt->lo || rs + 0x368u > rt->hi ||
        (mp != rs + 0x328u && mp < rs + 0x368u && mp + 64u > rs + 0x328u)) {
        sa2v_dlo_n[DN_REFUSED]++;
        if (d) dlo_rsn = 99;
        if (P.on) dlo_flush(__LINE__);
        return 0;
    }
    if (mode == 2) {
        V.E = E; V.rs = rs; V.d = d; V.p24 = pc24(s); memcpy(&V.sw, s + N_SW, 2);
        V.regs[3] = rd32(s + N_EBX); V.regs[4] = rd32(s + N_EBP); V.regs[5] = rd32(s + N_ESI); V.regs[6] = rd32(s + N_EDI);
        memcpy(V.m, g + mp, 64);
        V.hadp = P.on; P.on = 0; sa2v_dlo_pend = 0;
        V.armed = 1;
        sa2v_dlo_n[DN_DEFER]++;
        return 0;
    }
    if (P.on) sa2v_dlo_n[DN_DROP]++;
    uint32_t m3[16];
    memcpy(m3, g + mp, 64);
    memcpy(P.m, g + mp, 64); P.p24 = pc24(s); P.g = g; P.d = d;
    if (mp != rs + 0x328u) memcpy(g + rs + 0x328u, P.m, 64);
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    sw = (uint16_t)(sw & ~0x4500u);
    P.on = 1; P.taken = 0; sa2v_dlo_pend = 1;
    sa2v_dlo_n[DN_DEFER]++;
    wr32(s + N_EAX, 0u); wr32(s + N_ECX, 0u); wr32(s + N_EDX, DLO_EDX); wr32(s + N_ESP, E + 8u); memcpy(s + N_SW, &sw, 2);
    {
        uint32_t t1[16], t2[16]; dlo_compute(m3, pc24(s), g, t1, t2);
        memcpy(SH.r[0], t1, 64); memcpy(SH.r[4], t1, 64); memcpy(SH.r[8], t2, 64); SH.valid = 0xFFFu;
        if (memcmp(g + rs + 0x328u, m3, 64)) { SH.bad++; if (!SH.first) SH.first = SH.chk + 1u; }
    }
    return 1;
}
/* sub_424350's hook: Wave 34A lean mode-1 hot path (no 256B stack arrays, inline NEON dlo_cp64_dual, direct sa2v_cur_rt) */
static __attribute__((hot)) int dlo_424350(u8 *s, u8 *g, int post) {
    if (__builtin_expect(post || sa2v_dl_obj != 1, 0)) return dlo_424350_slow(s, g, post);
    sa2v_dlo_chk = 0;
    const uint32_t E = rd32(s + N_ESP), ret = rd32(g + E);
    if (ret != 0x0042D3FFu && ret != 0x0042D5EFu && ret != 0x0042D647u && !(sa2v_dl_wide && dlo_wide_site(ret))) {
#if !defined(__arm__)
        if (dlo_hist) { dlo_hist_add(ret); if (!(sa2v_dlo_n[DN_OTHER] & 65535u)) { void dlo_host_tick(void); dlo_host_tick(); } }
#endif
        sa2v_dlo_n[DN_OTHER]++; return 0;
    }
    sa2v_dlo_n[DN_CALLS]++;
#if !defined(__arm__)
    { void dlo_host_tick(void); if (!(sa2v_dlo_n[DN_CALLS] & 65535u)) dlo_host_tick(); }
#endif
    if (ret == 0x0042D5EFu) sa2v_dlo_n[DN_SITE2]++; else if (ret == 0x0042D647u) sa2v_dlo_n[DN_SITE3]++; else if (ret != 0x0042D3FFu) sa2v_dlo_n[DN_WIDE]++;
    sa2v_rt *rt = sa2v_cur_rt;
#if !defined(__arm__)
    { extern sa2v_rt *g_rtp __attribute__((weak)); if (!rt && &g_rtp) rt = g_rtp; }
#endif
    sa2v_d3d9 *d = dlo_ready(g, rt);
    const uint32_t mp = rd32(s + N_EAX), rs = rd32(g + E + 4u);
    if (__builtin_expect(!d || mp < rt->lo || mp + 64u > rt->hi || rs < rt->lo || rs + 0x368u > rt->hi ||
        (mp != rs + 0x328u && mp < rs + 0x368u && mp + 64u > rs + 0x328u), 0)) {
        sa2v_dlo_n[DN_REFUSED]++;
        if (d) dlo_rsn = 99;
        if (P.on) dlo_flush(__LINE__);
        return 0;
    }
    if (__builtin_expect(!(sa2v_rq_const & RQC_VERIFY) && dlo_is_id64(g + mp) && dlo_fe_is_id(d), 0)) {
        if (P.on) { sa2v_dlo_n[DN_DROP]++; P.on = 0; P.taken = 0; sa2v_dlo_pend = 0; }
        if (mp != rs + 0x328u) dlo_cp64(g + rs + 0x328u, g + mp);
        uint16_t sw; memcpy(&sw, s + N_SW, 2); sw = (uint16_t)(sw & ~0x4500u);
        sa2v_dlo_n[DN_DROP]++;
        wr32(s + N_EAX, 0u); wr32(s + N_ECX, 0u); wr32(s + N_EDX, DLO_EDX); wr32(s + N_ESP, E + 8u); memcpy(s + N_SW, &sw, 2);
        return 1;
    }
    if (P.on) sa2v_dlo_n[DN_DROP]++;
    if (mp != rs + 0x328u) dlo_cp64_dual(P.m, g + rs + 0x328u, g + mp);
    else dlo_cp64(P.m, g + mp);
    P.p24 = pc24(s); P.g = g; P.d = d;
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    sw = (uint16_t)(sw & ~0x4500u);
    P.on = 1; P.taken = 0; sa2v_dlo_pend = 1;
    sa2v_dlo_n[DN_DEFER]++;
    wr32(s + N_EAX, 0u); wr32(s + N_ECX, 0u); wr32(s + N_EDX, DLO_EDX); wr32(s + N_ESP, E + 8u); memcpy(s + N_SW, &sw, 2);
    return 1;
}

/* ---- renderer v2 Stage 2 (docs/RV2_STAGE1.md "Stage 2"): the matrix block of a served flagged 0x42D500 call without its five guest calls.
 * Stock (disassembly 0x426BA0 / 0x426BF0, float copies through the x87): before the walker S+48h = rs+328h, S+18h = 0x426BA0(S+48h) (12 floats, transposed),
 * S+48h = 0x426BF0(stack top) = M' (transposed 3x4, column 3 = [8AF004] x 3, [3Ch] = 1.0), 0x424350(M') at ret 0x42D5EF; after it S+48h = 0x426BF0(S+18h) = M'',
 * 0x424350(M'') at ret 0x42D647. With dl_obj=1 each 0x424350 = rs+328h <- the matrix, the upload pending (sa2v_dlo_set below), EAX 0 / ECX 0 / EDX 0Ch, C0/C2/C3 cleared.
 * Net guest effect: rs+328h = M'' (= rs+328h at entry with column 3 rewritten), the pending upload M''; the walker's draws take M'. S+18h..S+88h is dead stack. */
static void dlo_bf0(const uint32_t *src12, uint32_t f004, uint32_t *d16) {
    for (unsigned k = 0; k < 12; k++) d16[4u * (k & 3u) + (k >> 2)] = x87cp(src12[k]);
    d16[3] = d16[7] = d16[11] = x87cp(f004); d16[15] = 0x3F800000u;
}
void sa2v_dlo_rv2_calc(const u8 *g, uint32_t stacktop, uint32_t rs, uint32_t mp[16], uint32_t mpp[16]) {
    uint32_t st[12], r0[16], s18[12];
    for (unsigned k = 0; k < 12; k++) st[k] = rd32(g + stacktop + 4u * k);
    for (unsigned k = 0; k < 16; k++) r0[k] = rd32(g + rs + 0x328u + 4u * k);
    const uint32_t f004 = rd32(g + 0x008AF004u);
    dlo_bf0(st, f004, mp);
    for (unsigned k = 0; k < 12; k++) s18[k] = x87cp(r0[4u * (k & 3u) + (k >> 2)]);   /* 0x426BA0 */
    dlo_bf0(s18, f004, mpp);
}
/* one 0x424350 at a 0x42D500 site in mode 1, from native code: 1 = done (pending + rs+328h), 0 = refused (the caller must run the guest block) */
int sa2v_dlo_set(u8 *s, u8 *g, uint32_t rs, const uint32_t m[16]) {
    if (sa2v_dl_obj != 1) return 0;
    sa2v_rt *rt = sa2v_cur_rt;
#if !defined(__arm__)
    { extern sa2v_rt *g_rtp __attribute__((weak)); if (!rt && &g_rtp) rt = g_rtp; }
#endif
    sa2v_d3d9 *d = rt ? dlo_ready(g, rt) : NULL;
    if (!d || rs < rt->lo || rs + 0x368u > rt->hi) return 0;
    if (__builtin_expect(!(sa2v_rq_const & RQC_VERIFY) && dlo_is_id64(m) && dlo_fe_is_id(d), 0)) {
        if (P.on) { sa2v_dlo_n[DN_DROP]++; P.on = 0; P.taken = 0; sa2v_dlo_pend = 0; }
        dlo_cp64(g + rs + 0x328u, m);
        sa2v_dlo_n[DN_CALLS]++; sa2v_dlo_n[DN_DROP]++;
        return 1;
    }
    if (P.on) sa2v_dlo_n[DN_DROP]++;
    dlo_cp64_dual(P.m, g + rs + 0x328u, m);
    P.p24 = pc24(s); P.g = g; P.d = d; P.on = 1; P.taken = 0; sa2v_dlo_pend = 1;
    sa2v_dlo_n[DN_CALLS]++; sa2v_dlo_n[DN_DEFER]++;
    return 1;
}
void sa2v_dlobj_dump(void (*out)(const char *)) {
    if (!sa2v_dl_obj && !sa2v_dlo_n[DN_CALLS]) return;
    char b[480]; int k = snprintf(b, sizeof b, "DLOBJ mode %d wide %d (%u) calls %u (sites 2/3: %u %u; other %u) deferred %u dropped %u flushed %u refused %u verify %u mism %u flushchk %u mism %u first 0x%x rsn %d",
        sa2v_dl_obj, sa2v_dl_wide, (unsigned)sa2v_dlo_n[DN_WIDE], (unsigned)sa2v_dlo_n[DN_CALLS], (unsigned)sa2v_dlo_n[DN_SITE2], (unsigned)sa2v_dlo_n[DN_SITE3], (unsigned)sa2v_dlo_n[DN_OTHER],
        (unsigned)sa2v_dlo_n[DN_DEFER], (unsigned)sa2v_dlo_n[DN_DROP], (unsigned)sa2v_dlo_n[DN_FLUSH], (unsigned)sa2v_dlo_n[DN_REFUSED],
        (unsigned)sa2v_dlo_n[DN_VCALL], (unsigned)sa2v_dlo_n[DN_VBAD], (unsigned)sa2v_dlo_n[DN_VFLUSH], (unsigned)sa2v_dlo_n[DN_VFBAD], (unsigned)dlo_first_bad, dlo_rsn);
    if (SH.chk) k += snprintf(b + k, sizeof b - (size_t)k, " shadow %u bad %u first %u", (unsigned)SH.chk, (unsigned)SH.bad, (unsigned)SH.first);
    k += snprintf(b + k, sizeof b - (size_t)k, " why");
    for (int i = 0; i < NWHY && W[i].n && k < (int)sizeof b - 24; i++) k += snprintf(b + k, sizeof b - (size_t)k, " %d:%u", W[i].why, (unsigned)W[i].n);
    out(b);
#if !defined(__arm__)
    if (dlo_hist) { k = snprintf(b, sizeof b, "DLOBJ other rets"); for (int i = 0; i < 32 && HI[i].n && k < (int)sizeof b - 24; i++) k += snprintf(b + k, sizeof b - (size_t)k, " %x:%u", (unsigned)HI[i].ret, (unsigned)HI[i].n); out(b); }
#endif
}
/* the hooks (also called by main.c when it reads dl_obj=, in case a constructor did not run) */
void sa2v_dlobj_install(void) { sa2v_dlo_hook = dlo_424350; sa2v_dlo_flush_fn = dlo_flush; sa2v_dlo_chk_fn = dlo_chk; sa2v_dlo_wr_fn = dlo_wr;
    { extern void (*sa2v_gfx_inst_mtx)(const uint32_t *, int, const uint32_t *, uint32_t *, uint32_t *); extern int (*sa2v_dlo_take_fn)(uint32_t *, uint32_t *, int);
      sa2v_gfx_inst_mtx = dlo_inst_mtx; sa2v_dlo_take_fn = sa2v_dlo_take; } }
__attribute__((constructor)) static void dlobj_init(void) {
    sa2v_dlobj_install();
#if !defined(__arm__)
    const char *e = getenv("SA2V_DL_OBJ"); if (e) sa2v_dl_obj = atoi(e);
    e = getenv("SA2V_DL_WIDE"); if (e) sa2v_dl_wide = atoi(e);
    sa2v_dlo_chk = sa2v_dl_obj == 3;
    dlo_hist = getenv("SA2V_DLO_HIST") && atoi(getenv("SA2V_DLO_HIST"));
    dlo_after_ok = getenv("SA2V_DL_OBJ_AFTER") && atoi(getenv("SA2V_DL_OBJ_AFTER"));   /* host harness only: the recorder hook */
#endif
}
#if !defined(__arm__)
static void dlo_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((destructor)) static void dlobj_stats(void) { sa2v_dlobj_dump(dlo_out); }
void dlo_host_tick(void) { sa2v_dlobj_dump(dlo_out); }
#endif

/* ---- rv2f (docs/RV2_STAGE1.md "rv2f"): helpers for the whole-chain serve in sa2v_bfly.c ----
 * can: would sa2v_dlo_set accept now (decided before any guest write); bf0: 0x426BF0 of 12 words (the 0x42D340 matrix from 0x25F02A0);
 * calc2: sa2v_dlo_rv2_calc from values (verify predicts M' / M'' before the stock chain runs); pend: the pending upload (verify). */
int sa2v_dlo_can(u8 *g, uint32_t rs) {
    if (sa2v_dl_obj != 1) return 0;
    sa2v_rt *rt = sa2v_rt_current();
#if !defined(__arm__)
    { extern sa2v_rt *g_rtp __attribute__((weak)); if (!rt && &g_rtp) rt = g_rtp; }
#endif
    sa2v_d3d9 *d = rt ? dlo_ready(g, rt) : NULL;
    return d && rs >= rt->lo && rs + 0x368u <= rt->hi;
}
void sa2v_dlo_bf0(const uint32_t src12[12], uint32_t f004, uint32_t d16[16]) { dlo_bf0(src12, f004, d16); }
void sa2v_dlo_calc2(const uint32_t st[12], const uint32_t r0[16], uint32_t f004, uint32_t mp[16], uint32_t mpp[16]) {
    uint32_t s18[12];
    dlo_bf0(st, f004, mp);
    for (unsigned k = 0; k < 12; k++) s18[k] = x87cp(r0[4u * (k & 3u) + (k >> 2)]);
    dlo_bf0(s18, f004, mpp);
}
int sa2v_dlo_pendm(uint32_t m[16]) { if (!P.on) return 0; memcpy(m, P.m, 64); return 1; }
