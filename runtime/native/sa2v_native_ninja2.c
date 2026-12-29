/* Native replacements for more hot Ninja (chunk model) functions, after runtime/native/sa2v_native_ninja.c. Each
 * function defines the symbol sub_X, so the link uses it instead of the translated function. Proven bit-identical to
 * the translated code at PC24 (CW 0x007F, main thread) and PC53 (CW 0x027F) by
 * tools/x87sem/difftest/ninja2_native_diff.sh.
 *
 * Precision (as in sa2v_native_ninja.c): under PC24 every x87 result is rounded to a 24-bit significand. For an
 * operation whose operands are floats (+ - * / of two floats) that is exactly float arithmetic; results below float's
 * normal range (|v| < 2^-125) would differ (the x87 keeps the wide exponent), which matrices and vertices never reach.
 * Under PC53 the x87 keeps double intermediates and rounds to float at a float store; float +, -, * of two floats
 * rounded through double equal the float operation, so only multi-operation expressions need the double path.
 *
 * Not reproduced (dead after the return): the stack below ESP (call frames, saved registers, x87 CW temporaries)
 * except where noted, the x87 register contents (every function here leaves the x87 stack as it found it), FOP/FIP
 * and the status flags. */
#include <stdint.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include "sa2v_wq.h"
#include "sa2v_perdraw.h"   /* run.cfg perdraw= (SA2V_PD_CALL) */
#include <string.h>
#include <stdio.h>
#include "sa2v_stripprof.h"
#include "sa2v_wpf.h"   /* run.cfg wpf= (prefetch for the strip / vertex loops) */
#include "sa2v_skinjob.h"   /* run.cfg skin_job= (the weighted loops split between main and the vertex worker) */
#include "sa2v_nskin.h"     /* run.cfg ne_skin= (NEON weighted loops, branch native-char2) */
/* per-native call counters (host profiling tools read them; nobody on the Vita): compiled out there unless
 * SA2V_NATIVE_COUNTERS is defined (a load, add and store per call saved) */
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
#  define N_SW  VITA_FPU_SW
#  define N_ST0 VITA_ST0
#  define N_STS VITA_ST_STRIDE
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
#  define N_ST0 HOST_ST0
#  define N_STS HOST_ST_STRIDE
#endif

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

typedef uint8_t u8;
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
/* a guest address REG + c in the generated bodies: gp(g, REG) + c (tools/x87sem/difftest/basefold.py: one base pointer per
 * register value, constant offsets, so the compiler can tell the frame slots apart) */
static inline __attribute__((always_inline)) u8 *gp(u8 *g, uint32_t r) { return g + r; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) { *(f32a *)p = v; }
/* Inline form of njCalcPoint for the hot 0x47D160 collision callsite. Keep operation order and
 * the PC24/PC53 stores identical to sa2v_native_ninja.c; the destination stack writes remain visible. */
/* Inline form of njCalcPoint for the hot 0x47D160 collision callsite. Keep operation order and
 * the PC24/PC53 stores identical to sa2v_native_ninja.c; the destination stack writes remain visible. */
static inline uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
/* the Vita sampler's "current guest function" (defined in the glue; a weak default in runtime/com/sa2v_com.c):
 * translated code sets it at entry and after each call returns, so each native does the same with its own VA */
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }

/* PC24 rounding of a double result exactly as the translated code does it (tools/vita_ir_cleanup.py __sa2v_pc24 and
 * tools/x87sem/runtime/sa2v_x87_rt.c __sa2v_round24_wide): inside float's normal range a float conversion; outside it,
 * 24-bit rounding with the x87's wide exponent. Used where an operand is not a float (an integer). */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
/* |v| in [2^-125, 2^126) is the biased exponent field in [898, 1148]: one integer test on the double's bits instead of
 * the three double compares (each a VFP -> ARM flags transfer on the Vita); same predicate (NaN, infinities, zeros,
 * subnormals: r24_wide, which returns them unchanged), as in sa2v_native_misc.c / sa2v_native_snd.c */
static inline __attribute__((always_inline)) double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return r24_wide(v);
}
#include "sa2v_native_trig.h"   /* njSin / njCos table lookups */
#include "sa2v_vtxjob.h"         /* deferred vertex jobs (run.cfg vtx_jobs=): 0x42D500 / 0x42D190 / 0x42CAD0 hooks */
#include "sa2v_native_sqrt.h"   /* _CIsqrt's direct path (the CALL macros take it for `call 0x8290a0`) */
#include "sa2v_leafdirect.h"      /* P4-C: the matrix leaves without the guest call (run.cfg leaf_inline=, default 0) */

/* a float product under PC24, exactly: a result below float's normal range (stale stack garbage scaled by the
 * weight in 0x42ED60's copy mode, for one) is rounded to 24 bits at the x87's wide exponent first, then to float.
 * Float sums need no such care: a sum that small is exact. */
extern int sa2v_r24x __attribute__((weak));
static inline float mul24(float a, float b) {
    const double p = (double)a * b;
    const double m = p < 0 ? -p : p;
    return (m >= 0x1p-125 || m == 0) ? (float)p : (float)r24_wide(p);
}

/* njCalcPoint's arithmetic (guest 0x426CC0, see sa2v_native_ninja.c): M (3x4) times v, the guest's operation order */
static inline void calc_f(const u8 *m, const u8 *v, float out[3]) {
    float x = ldf(m + 0x04) * ldf(v + 4) + ldf(m + 0x00) * ldf(v + 0); x = x + ldf(m + 0x08) * ldf(v + 8);
    float y = ldf(m + 0x10) * ldf(v + 0) + ldf(m + 0x14) * ldf(v + 4); y = y + ldf(m + 0x18) * ldf(v + 8);
    float z = ldf(m + 0x20) * ldf(v + 0) + ldf(m + 0x24) * ldf(v + 4); z = z + ldf(m + 0x28) * ldf(v + 8);
    out[0] = ldf(m + 0x0C) + x; out[1] = ldf(m + 0x1C) + y; out[2] = ldf(m + 0x2C) + z;
}
static inline void calc_d(const u8 *m, const u8 *v, float out[3]) {
    double x = (double)ldf(m + 0x04) * ldf(v + 4) + (double)ldf(m + 0x00) * ldf(v + 0); x = x + (double)ldf(m + 0x08) * ldf(v + 8);
    double y = (double)ldf(m + 0x10) * ldf(v + 0) + (double)ldf(m + 0x14) * ldf(v + 4); y = y + (double)ldf(m + 0x18) * ldf(v + 8);
    double z = (double)ldf(m + 0x20) * ldf(v + 0) + (double)ldf(m + 0x24) * ldf(v + 4); z = z + (double)ldf(m + 0x28) * ldf(v + 8);
    const float fx = (float)x, fy = (float)y, fz = (float)z;     /* njCalcPoint stores each row to a float */
    out[0] = (float)((double)ldf(m + 0x0C) + fx); out[1] = (float)((double)ldf(m + 0x1C) + fy);
    out[2] = (float)((double)ldf(m + 0x2C) + fz);
}
/* the 3x3 part times a normal at v (the vertex loops' inline code, as in 0x42E440) */
static inline void norm_f(const u8 *m, const u8 *v, float out[3]) {
    const float n0 = ldf(v), n1 = ldf(v + 4), n2 = ldf(v + 8);
    float nx = ldf(m + 0x04) * n1 + ldf(m + 0x00) * n0; nx = nx + ldf(m + 0x08) * n2;
    float ny = ldf(m + 0x10) * n0 + ldf(m + 0x14) * n1; ny = ny + ldf(m + 0x18) * n2;
    float nz = ldf(m + 0x20) * n0 + ldf(m + 0x24) * n1; nz = nz + ldf(m + 0x28) * n2;
    out[0] = nx; out[1] = ny; out[2] = nz;
}
static inline void norm_d(const u8 *m, const u8 *v, float out[3]) {
    const double n0 = ldf(v), n1 = ldf(v + 4), n2 = ldf(v + 8);
    out[0] = (float)(((double)ldf(m + 0x04) * n1 + (double)ldf(m + 0x00) * n0) + (double)ldf(m + 0x08) * n2);
    out[1] = (float)(((double)ldf(m + 0x10) * n0 + (double)ldf(m + 0x14) * n1) + (double)ldf(m + 0x18) * n2);
    out[2] = (float)(((double)ldf(m + 0x20) * n0 + (double)ldf(m + 0x24) * n1) + (double)ldf(m + 0x28) * n2);
}

uint32_t sa2v_native_ninja2_calls[6];
/* deferred vertex jobs (sa2v_vtxjob.h; set by sa2v_vtxjob.c, NULL = off). n2_vj_def: the 0x42D500 call in progress sends
 * its vertex list to jobs (0x42D190 then calls the hooks' 0x42E440 / 0x42ED60). VJ_SYNC: before this thread reads or
 * writes the vertex array itself (rule V2). */
const sa2v_vj_hooks *volatile sa2v_vj_hooks_p;
static int n2_vj_def;
#define VJ_SYNC() do { const sa2v_vj_hooks *vj_ = sa2v_vj_hooks_p; if (vj_) vj_->sync(); } while (0)
/* chunk_fuse (sa2v_chunkfuse.c, run.cfg chunk_fuse=0/1/2): see the notes at sub_42cad0 and sub_420480; strong definitions in sa2v_chunkfuse.c, the weak ones keep this file linkable on its own (host difftests) */
__attribute__((weak)) int sa2v_chunk_fuse;               /* (strong definitions: sa2v_chunkfuse.c; the weak ones keep this file linkable on its own, as in the host difftests) */
__attribute__((weak)) unsigned sa2v_cf_an[16], sa2v_cf_cnt[32];
/* chunk_merge (chunk-pipe 2026-11-06; run.cfg chunk_merge=0/1/2, state in sa2v_chunkfuse.c): see sub_42cad0. cm_defer_leaf: set by the interpreter right before a mergeable strip drawer
 * (0x42E750 / 0x42F2B0), consumed by it: the drawer skips its final flush 0x41C620 (the next strip call keeps accumulating, exactly as the strips inside one call do). */
__attribute__((weak)) int sa2v_chunk_merge;
__attribute__((weak)) unsigned sa2v_chunk_merge_cnt[16];
__attribute__((weak)) uint64_t sa2v_cf_state_fp(const void *memory) { (void)memory; return 0; }
__attribute__((weak)) void sa2v_cm_tick(void) {}
__attribute__((weak)) int sa2v_skins_hook_idle(void *memory) { (void)memory; return 0; }
__attribute__((weak)) int sa2v_skins_cull_match(void *memory, uint32_t tl) { (void)tl; return !sa2v_skins_hook_idle(memory); }
__attribute__((weak)) int sa2v_skins_strip_hook_would_act(void *memory, unsigned type, unsigned flags) { (void)memory; (void)type; (void)flags; return 1; }   /* sa2v_skins.c: could the strip hook change the cull state for this strip (its own early-out tests) */
#ifndef CM_MUT
#define CM_MUT 0   /* host difftest self-check: 1 texture pointer ignored, 2 drawer type ignored, 3 no flush at the end of the list, 4 no flush at a non-strip chunk, 5 material word ignored */
#endif
static int cm_defer_leaf, cm_v_cand, cm_cont; static uint64_t cm_last_fp;
int sa2v_e750_cm_idle(void) { return !cm_defer_leaf && !cm_v_cand && !cm_cont; }   /* cpk_e750: no chunk_merge state is pending for this drawer call */
static inline void cm_vrecord(const u8 *g) {   /* verify (key 2): called by a strip drawer right before its flush */
    if (sa2v_chunk_merge != 2) return;
    const uint64_t fp = sa2v_cf_state_fp(g);
    if (cm_v_cand) { sa2v_chunk_merge_cnt[6]++; if (fp != cm_last_fp) sa2v_chunk_merge_cnt[7]++; }
    cm_last_fp = fp; cm_v_cand = 0;
}
__attribute__((weak)) int sa2v_cf_leaf(void *state, void *memory, void *regs_, uint32_t esp, uint32_t ret, int k) { (void)state; (void)memory; (void)regs_; (void)esp; (void)ret; (void)k; return 0; }

/* guest 0x0042ED60, weighted chunk vertex loop. In: eax -> {dst base, src, count}; ebx the mode; a dword flag at
 * [E+4] (E = ESP at entry); plain `ret`. Source entries are 1Ch bytes: position, normal (6 floats), then a dword
 * (weight << 16 | index). For each of `count` entries: with the flag, the position through njCalcPoint with the
 * current matrix [0x01A557FC] and the normal through its 3x3 part go to the frame's six float temporaries
 * (normal at E-18h.., position at E-0Ch..); without it the six source dwords are copied to dst base (always the same
 * place) and the temporaries keep their previous values (garbage on the first entry, as in the guest). Then
 * w = (dword >> 16) * (double)(1/255.f) (the constant at 0x9057C0), rounded to float, scales all six temporaries (each rounded
 * to float), and they go to dst base + index * 20h: mode 0 stores them (position, normal), mode 1 adds them, mode 2
 * adds them and writes -1 at +18h, any other mode writes nothing. Registers out: ECX past the last entry; when count
 * > 0, EAX the last destination and EDX the scaled n2 bits (mode 0) or the last weight (other modes); count <= 0
 * leaves EAX/EDX. The temporaries E-1Ch (weight) .. E-4 are written back (the copy mode reads them on the next
 * call, so they are reproduced). */
void *sub_42ed60(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42ED60U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), st = rd32(s + N_EAX);
    uint32_t src = rd32(g + st + 4);
    const int32_t n = (int32_t)rd32(g + st + 8);
    if (n > 0) {
        const uint32_t dstb = rd32(g + st), mode = rd32(s + N_EBX);
        const int xform = rd32(g + E + 4) != 0, p24 = pc24(s);
        const u8 *m = g + rd32(g + 0x01A557FCu);
        /* t[0..2] normal (E-18h, -14h, -10h), t[3..5] position (E-0Ch, -8, -4) */
        float t[6];
        for (int k = 0; k < 6; k++) t[k] = ldf(g + E - 0x18 + 4 * k);
        float w = 0;
        uint32_t eax = 0, edx = 0;
        const int wf = (sa2v_wpf & 8) != 0;
        if (wf) { sa2v_wpf_cnt[4]++; for (uint32_t k = 0; k < 8 && (int32_t)k < n; k++) __builtin_prefetch(g + src + 0x1Cu * k, 0, 3); }
        /* skin_job (sa2v_skinjob.h): 1 = the op split between this thread and the vertex worker (the same values, slots disjoint); 2 = verify (this loop is the reference) */
        int skj_done = 0, skj_v = 0;
        if (SKJ_WANT(xform, mode, n)) {
            if (sa2v_skin_job == 1) {
                sa2v_skj_out so;
                if (sa2v_skj_run(SKJ_KIND_MAIN, g, src, n, dstb, mode, p24, m, &so)) {
                    for (int k = 0; k < 6; k++) t[k] = so.t[k];
                    w = so.w; edx = so.word >> 16; eax = dstb + ((so.word & 0xFFFFu) << 5);
                    if (mode == 0) edx = fbits(t[2]);
                    src += 0x1Cu * (uint32_t)n; skj_done = 1;
                }
            } else skj_v = sa2v_skj_vbegin(SKJ_KIND_MAIN, g, src, n, dstb, mode);
        }
        if (!skj_done && sa2v_nskin_any) {   /* ne_skin (sa2v_nskin.h): the NEON weighted loop; 0 = refused, the loop below runs */
            uint32_t word;
            if (sa2v_nskin_2c(g, g + dstb, src, n, mode, m, t, &w, &word, NSKIN_PASS_MAIN | (xform ? 0 : 4) | (p24 ? 0 : 8))) {
                edx = mode == 0 ? fbits(t[2]) : word >> 16; eax = dstb + ((word & 0xFFFFu) << 5);
                src += 0x1Cu * (uint32_t)n; skj_done = 1;
            }
        }
        const uint32_t skj_src0 = src;
        if (!skj_done)
        for (int32_t i = 0; i < n; i++) {
            const u8 *v = g + src;
            if (wf) __builtin_prefetch(g + src + 0x1Cu * 8u, 0, 3);
            if (xform) {
                if (p24) { calc_f(m, v, t + 3); norm_f(m, v + 0x0C, t); }
                else { calc_d(m, v, t + 3); norm_d(m, v + 0x0C, t); }
            } else {
                u8 *o = g + dstb;
                for (int k = 0; k < 6; k++) wr32(o + 4 * k, rd32(v + 4 * k));
            }
            const uint32_t word = rd32(g + src + 0x18);
            src += 0x1C;
            edx = word >> 16;
            w = (float)edx * (1.0f / 255.0f);      /* (double)edx * (double)(1/255.f) is exact; one rounding to float */
            eax = dstb + ((word & 0xFFFFu) << 5);
            if (p24 && sa2v_r24x != 3) for (int k = 0; k < 6; k++) t[k] = mul24(t[k], w);
            else for (int k = 0; k < 6; k++) t[k] = t[k] * w;
            u8 *o = g + eax;
            if (mode == 0) {
                stf(o, t[3]); stf(o + 4, t[4]); stf(o + 8, t[5]);
                stf(o + 0x0C, t[0]); stf(o + 0x10, t[1]); stf(o + 0x14, t[2]);
                edx = fbits(t[2]);
            } else if (mode == 1 || mode == 2) {
                stf(o, ldf(o) + t[3]); stf(o + 4, t[4] + ldf(o + 4)); stf(o + 8, ldf(o + 8) + t[5]);
                stf(o + 0x0C, t[0] + ldf(o + 0x0C)); stf(o + 0x10, ldf(o + 0x10) + t[1]);
                stf(o + 0x14, ldf(o + 0x14) + t[2]);
                if (mode == 2) wr32(o + 0x18, 0xFFFFFFFFu);
            }
        }
        if (skj_v) { sa2v_skj_out ro; for (int k = 0; k < 6; k++) ro.t[k] = t[k]; ro.w = w; ro.word = rd32(g + src - 0x1Cu + 0x18); sa2v_skj_vend(SKJ_KIND_MAIN, g, skj_src0, n, dstb, mode, p24, m, &ro); }
        stf(g + E - 0x1C, w);
        for (int k = 0; k < 6; k++) stf(g + E - 0x18 + 4 * k, t[k]);
        wr32(s + N_EAX, eax); wr32(s + N_EDX, edx);
    }
    wr32(s + N_ECX, src);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls[0]);
    return memory;
}

/* guest 0x0042ECD0, position-only chunk vertex loop. In: eax -> {dst, src, count}; ebx nonzero = transform; plain
 * `ret`, no stack arguments. Source stride 10h (position, then a dword), destination stride 20h: the position
 * through njCalcPoint with [0x01A557FC] (ebx != 0) or copied, then the source dword to dst+18h. Registers out: ECX/EDX
 * past the last vertex; EAX the last copied dword (count > 0) or unchanged. */
void *sub_42ecd0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42ECD0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), st = rd32(s + N_EAX);
    uint32_t src = rd32(g + st + 4), dst = rd32(g + st), eax = st;
    const int32_t n = (int32_t)rd32(g + st + 8);
    const int xform = rd32(s + N_EBX) != 0, p24 = pc24(s);
    const u8 *m = g + rd32(g + 0x01A557FCu);
#if defined(__ARM_NEON)
    if (__builtin_expect(xform && p24 && n > 0 && &sa2v_r24x && sa2v_r24x >= 1, 1)) {
        const float32x4_t r0 = vld1q_f32((const float *)(const void *)(m + 0));
        const float32x4_t r1 = vld1q_f32((const float *)(const void *)(m + 16));
        const float32x4_t r2 = vld1q_f32((const float *)(const void *)(m + 32));
        const float32x4_t z0 = vdupq_n_f32(0.0f);
        const float32x4x2_t t0 = vtrnq_f32(r0, r1), t1 = vtrnq_f32(r2, z0);
        const float32x4_t c0 = vcombine_f32(vget_low_f32(t0.val[0]), vget_low_f32(t1.val[0]));
        const float32x4_t c1 = vcombine_f32(vget_low_f32(t0.val[1]), vget_low_f32(t1.val[1]));
        const float32x4_t c2 = vcombine_f32(vget_high_f32(t0.val[0]), vget_high_f32(t1.val[0]));
        const float32x4_t c3 = vcombine_f32(vget_high_f32(t0.val[1]), vget_high_f32(t1.val[1]));
        for (int32_t i = 0; i < n; i++, src += 0x10, dst += 0x20) {
            u8 *o = g + dst; const u8 *v = g + src;
            const float32x4_t res = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(c3, c0, ldf(v)), c1, ldf(v + 4)), c2, ldf(v + 8));
            float p[4]; vst1q_f32(p, res);
            stf(o, p[0]); stf(o + 4, p[1]); stf(o + 8, p[2]);
            eax = rd32(v + 0x0C);
            wr32(o + 0x18, eax);
        }
    } else
#endif
    for (int32_t i = 0; i < n; i++, src += 0x10, dst += 0x20) {
        u8 *o = g + dst; const u8 *v = g + src;
        if (xform) {
            float p[3];
            if (p24) calc_f(m, v, p); else calc_d(m, v, p);
            stf(o, p[0]); stf(o + 4, p[1]); stf(o + 8, p[2]);
        } else {
            wr32(o, rd32(v)); wr32(o + 4, rd32(v + 4)); wr32(o + 8, rd32(v + 8));
        }
        eax = rd32(v + 0x0C);
        wr32(o + 0x18, eax);
    }
    wr32(s + N_EAX, eax); wr32(s + N_ECX, src); wr32(s + N_EDX, dst);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls[1]);
    return memory;
}

/* guest 0x0042C2C0, keyframe search (cdecl, plain `ret`). In: esi the key array, edi its stride; stack [E+4] count,
 * [E+8] float time, [E+0Ch] out: pointer to the key at or before the time, [E+10h] out: pointer to the next key (the
 * first one when at the end), [E+14h] out: float fraction. Keys start with a uint32 frame number. The time is
 * truncated to an integer (fistp with RC forced to truncate, low dword compared unsigned) and binary-searched when
 * count > 1. fraction = (time - key0) / (key1 - key0) if key1 - key0 > 0 (signed), else time - key0 (key0 read as
 * unsigned). The argument slots are reused: [E+4] = key1 - key0, then [E+0Ch] = key0 (positive span) or [E+4] = key0
 * (otherwise). Registers out: positive span EAX = span, EDX = fraction pointer; otherwise EAX = fraction pointer,
 * EDX = key0; ECX = the next-key out pointer. */
void *sub_42c2c0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42C2C0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), keys = rd32(s + N_ESI), stride = rd32(s + N_EDI);
    const uint32_t n = rd32(g + E + 4);
    const float t = ldf(g + E + 8);
    uint32_t lo = 0, hi = n;
    if (n > 1) {
        const uint32_t ti = (t >= -0x1p63f && t < 0x1p63f) ? (uint32_t)(uint64_t)(int64_t)t : 0u;   /* else indefinite */
        do {
            const uint32_t mid = (hi + lo) >> 1;
            if (ti >= rd32(g + (uint32_t)(keys + mid * stride))) lo = mid; else hi = mid;
        } while (hi - lo > 1);
    }
    const uint32_t plo = keys + lo * stride;
    const uint32_t phi = lo < n - 1 ? keys + (lo + 1) * stride : keys;
    wr32(g + rd32(g + E + 0x0C), plo);
    const uint32_t ohi = rd32(g + E + 0x10);
    const uint32_t key0 = rd32(g + plo);
    wr32(g + ohi, phi);
    const uint32_t span = rd32(g + phi) - key0;
    wr32(g + E + 4, span);
    const int p24 = pc24(s);
    double k = (double)(int32_t)key0;
    if ((int32_t)key0 < 0) { k = k + 4294967296.0; if (p24) k = r24(k); }
    double r = (double)t - k;
    if (p24) r = r24(r);
    if ((int32_t)span > 0) {
        wr32(g + E + 0x0C, key0);
        double q = r / (double)(int32_t)span;
        if (p24) q = r24(q);
        const uint32_t fp = rd32(g + E + 0x14);
        stf(g + fp, (float)q);
        wr32(s + N_EAX, span); wr32(s + N_EDX, fp);
    } else {
        wr32(g + E + 4, key0);
        const uint32_t fp = rd32(g + E + 0x14);
        stf(g + fp, (float)r);
        wr32(s + N_EAX, fp); wr32(s + N_EDX, key0);
    }
    wr32(s + N_ECX, ohi);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls[2]);
    return memory;
}

/* guest 0x00426E40, njMultiMatrix: out = A * B for 3x4 matrices (rows of 4 floats, row-vector convention:
 * out[i][j] = a_i0*B[0][j] + a_i1*B[1][j] + a_i2*B[2][j] (+ a_i3 for j = 3)). In: eax A, ecx B, edx out; plain
 * `ret`. Any null pointer: nothing happens. A == out or B == out: that operand is first copied to the frame (E-30h).
 * Elements are stored row by row, each as soon as computed (the guest re-reads A and B for each element, so partial
 * overlaps behave the same). Registers out: EAX = (A or the frame copy) + 38h, ECX = B or the frame copy,
 * EDX = out + 30h. */
static inline float mm_f(const u8 *a, const u8 *b, int j) {
    float x = ldf(a + 4) * ldf(b + 0x10 + 4 * j) + ldf(a) * ldf(b + 4 * j);
    return x + ldf(b + 0x20 + 4 * j) * ldf(a + 8);
}
static inline double mm_d(const u8 *a, const u8 *b, int j) {
    double x = (double)ldf(a + 4) * ldf(b + 0x10 + 4 * j) + (double)ldf(a) * ldf(b + 4 * j);
    return x + (double)ldf(b + 0x20 + 4 * j) * ldf(a + 8);
}
#if defined(__ARM_NEON)
static inline void mm34_neon(const u8 *pa, const u8 *pb, u8 *o) {
    const float32x4_t b0 = vld1q_f32((const float *)(const void *)pb);
    const float32x4_t b1 = vld1q_f32((const float *)(const void *)(pb + 16));
    const float32x4_t b2 = vld1q_f32((const float *)(const void *)(pb + 32));
    static const uint32_t wmask[4] = { 0u, 0u, 0u, 0xFFFFFFFFu };
    const uint32x4_t mw = vld1q_u32(wmask);
    for (int i = 0; i < 3; i++, pa += 16, o += 16) {
        const float32x4_t ar = vld1q_f32((const float *)(const void *)pa);
        float32x4_t acc = vaddq_f32(vmulq_lane_f32(b1, vget_low_f32(ar), 1),
                                    vmulq_lane_f32(b0, vget_low_f32(ar), 0));
        acc = vaddq_f32(acc, vmulq_lane_f32(b2, vget_high_f32(ar), 0));
        acc = vaddq_f32(acc, vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(ar), mw)));
        vst1q_f32((float *)(void *)o, acc);
    }
}
#endif
void *sub_426e40(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x426E40U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), A = rd32(s + N_EAX), B = rd32(s + N_ECX), O = rd32(s + N_EDX);
    if (A && B && O) {
        const u8 *pa = g + A, *pb = g + B;
        const uint32_t abase = (A == O) ? (E - 0x30) : A;
        const uint32_t bbase = (B == O) ? (E - 0x30) : B;
        u8 *o = g + O;
        if (pc24(s)) {
#if defined(__ARM_NEON)
            const int no_ovl = (A == O || ((uint32_t)(O - A) >= 48u && (uint32_t)(A - O) >= 48u)) &&
                               (B == O || ((uint32_t)(O - B) >= 48u && (uint32_t)(B - O) >= 48u));
            if (__builtin_expect(no_ovl, 1)) {
                mm34_neon(pa, pb, o);
            } else
#endif
            {
                float ca[12], cb[12];
                if (A == O) { memcpy(ca, g + A, 48); pa = (const u8 *)ca; }
                if (B == O) { memcpy(cb, g + B, 48); pb = (const u8 *)cb; }
                for (int i = 0; i < 3; i++, pa += 16, o += 16) {
                    stf(o, mm_f(pa, pb, 0)); stf(o + 4, mm_f(pa, pb, 1)); stf(o + 8, mm_f(pa, pb, 2));
                    stf(o + 12, mm_f(pa, pb, 3) + ldf(pa + 12));
                }
            }
        } else {
            float ca[12], cb[12];
            if (A == O) { memcpy(ca, g + A, 48); pa = (const u8 *)ca; }
            if (B == O) { memcpy(cb, g + B, 48); pb = (const u8 *)cb; }
            for (int i = 0; i < 3; i++, pa += 16, o += 16) {
                stf(o, (float)mm_d(pa, pb, 0)); stf(o + 4, (float)mm_d(pa, pb, 1)); stf(o + 8, (float)mm_d(pa, pb, 2));
                stf(o + 12, (float)(mm_d(pa, pb, 3) + ldf(pa + 12)));
            }
        }
        wr32(s + N_EAX, abase + 0x38); wr32(s + N_ECX, bbase); wr32(s + N_EDX, O + 0x30);
    }
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls[3]);
    return memory;
}

/* ---- functions that call other guest functions: the callees run as translated (or native) code on a guest frame
 * built exactly as the guest builds it (arguments pushed, the return address after the guest's call instruction,
 * every register as the guest has it at the call); all registers are read back after the callee returns. */
typedef void *gfn(void *, uint32_t, void *);
gfn sub_41c790, sub_41bcf0, sub_41c620, sub_7ab860;
typedef struct { uint32_t eax, ecx, edx, ebx, ebp, esi, edi; } regs;
static void get_regs(const u8 *s, regs *r) {
    r->eax = rd32(s + N_EAX); r->ecx = rd32(s + N_ECX); r->edx = rd32(s + N_EDX); r->ebx = rd32(s + N_EBX);
    r->ebp = rd32(s + N_EBP); r->esi = rd32(s + N_ESI); r->edi = rd32(s + N_EDI);
}
static void put_regs(u8 *s, const regs *r) {
    wr32(s + N_EAX, r->eax); wr32(s + N_ECX, r->ecx); wr32(s + N_EDX, r->edx); wr32(s + N_EBX, r->ebx);
    wr32(s + N_EBP, r->ebp); wr32(s + N_ESI, r->esi); wr32(s + N_EDI, r->edi);
}
/* `call va` with ESP = esp before the call (the return address goes to esp - 4) */
static void gcall_f(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, gfn *f, uint32_t va, uint32_t self) {
    wr32(g + esp - 4, ret);
    put_regs(s, r);
    wr32(s + N_ESP, esp - 4);
    f(s, va, g);
    MARK(self);
    get_regs(s, r);
}
#define gcall(s, g, r, esp, ret, f, va) gcall_f(s, g, r, esp, ret, f, va, SELF)
static void strip_start(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, uint32_t self);
static inline void mm_inl(u8 *g, regs *r, uint32_t esp, uint32_t ret);
extern int sa2v_strip_inl;
#define gcall_strip(s, g, r, esp, ret) strip_start(s, g, r, esp, ret, SELF)
#define gcall_mm(s, g, r, esp, ret) do { if (sa2v_strip_inl == 1) mm_inl(g, r, esp, ret); else gcall(s, g, r, esp, ret, sub_7ab860, 0x007AB860u); } while (0)
static inline uint32_t rd16s(const u8 *p) { int16_t v; memcpy(&v, p, 2); return (uint32_t)(int32_t)v; }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }

/* guest 0x0042E1E0, chunk strip expansion (cdecl, plain `ret`). In: eax the strip list, ebx nonzero = UVs in 1/16
 * units (shifted right 4), [E+4] the vertex array (20h per vertex), [E+8] the strip count (masked to 3FFFh in
 * place, then counted down to 0 in place). Calls 0x41C790(list) first (nonzero: return at once); then for each
 * strip: count (int16, negative = reversed winding) -> 0x41BCF0(eax = count); for each of |count| entries (index,
 * u, v as int16): the vertex's 6 dwords and then u, v * (1/255.f) (each rounded to float; exact products) are
 * appended to the vertex buffer [0x1933EF8] + [0x1933F0C] (offset += 18h, then += 8); after the strip, when
 * [0x1933F04] > 2 (signed, after -2) and [0x1933F10] != 0, memcpy(base+[F10], base+[F10]+size, size) via 0x7AB860
 * with size = [[0x174F7E8] + 24h]. Finally 0x41C620(list). [0x174F7E8] = [0x174F80C] (ebx != 0) or [0x174F810].
 * Registers out: as the guest leaves them (EAX/ECX/EDX tracked through the callees; EBP/ESI/EDI restored from the
 * frame). Frame cells E-4 (list), E-8 (last v), E-0Ch (vertex counter, 0 at the end) and the saved registers are
 * written; the callees' frames below are theirs. */
#ifndef NINJA2_DIFFTEST_FAKE_DRAW   /* the 0x42CAD0 difftest replaces these callees with recording fakes */
/* Defined as cdx_42e1e0 (Phase 2 stage 2c): sub_42e1e0 is runtime/native/sa2v_chunkpkt_hook.c, which calls this body
 * unchanged unless chunkdraw bit 131072 (CDW_CHUNKPKT) is set; every sub_42e1e0 call (0x42CAD0 below, the table) reaches
 * the hook. Difftests that compile this file alone pass -Dcdx_42e1e0=<their name> (ninja2_native_diff.sh). */
void *cdx_42e1e0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42E1E0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    wr32(g + E + 8, rd32(g + E + 8) & 0x3FFFu);
    wr32(g + E - 0x14, r.ebp); wr32(g + E - 0x18, r.esi); wr32(g + E - 0x1C, r.edi);
    r.esi = r.eax;
    wr32(g + E - 4, r.esi);
    if (r.ebx) { r.eax = rd32(g + 0x0174F80Cu); wr32(g + 0x0174F7E8u, r.eax); }
    else { r.ecx = rd32(g + 0x0174F810u); wr32(g + 0x0174F7E8u, r.ecx); }
    wr32(g + E - 0x20, r.esi);
    gcall(s, g, &r, E - 0x20, 0x0042E216u, sub_41c790, 0x0041C790u);
    if (r.eax == 0) {
        const float K = 1.0f / 255.0f;            /* the double at 0x9057C0 is (double)(1/255.f) */
        uint32_t strips;
        do {
            r.edi = rd16s(g + r.esi); r.eax = r.edi;
            wr32(g + E - 0x0C, r.edi);
            r.esi += 2;
            gcall_strip(s, g, &r, E - 0x1C, 0x0042E232u);
            uint32_t cnt = rd32(g + E - 0x0C);
            if ((int32_t)r.edi < 0) { r.edi = 0u - r.edi; cnt = r.edi; }
            const uint32_t vb = rd32(g + E + 4);
            /* the buffer base [0x1933EF8] and write offset [0x1933F0C] stay in locals over the strip (no call inside
             * the loop can observe them; the guest reads and writes the offset three times per entry): the offset is
             * written back after the loop with its final value, the base is never written here (fps helper 2026-10-27) */
            const uint32_t base = rd32(g + 0x01933EF8u);
            uint32_t off = rd32(g + 0x01933F0Cu);
            do {
                const u8 *e = g + r.esi;
                const uint32_t idx = rd16s(e), u = rd16z(e + 2), v = rd16z(e + 4);
                const u8 *vs = g + (idx << 5) + vb;
                u8 *o = g + base + off;
                uint32_t d = 0;
                for (int k = 0; k < 6; k++) { d = rd32(vs + 4 * k); wr32(o + 4 * k, d); if (k == 4) r.ebp = d; }
                off += 0x18u;
                r.esi += 6;
                r.eax = off + base;
                int32_t su, sv;
                if (r.ebx) { su = (int16_t)u >> 4; sv = (int16_t)v >> 4; } else { su = (int16_t)u; sv = (int16_t)v; }
                r.edx = (uint32_t)su; r.ecx = (uint32_t)sv;
                stf(o + 0x18, (float)su * K);
                stf(o + 0x1C, (float)sv * K);
                off += 8u;
                cnt -= 1;
            } while (cnt != 0);
            wr32(g + E - 8, r.ecx);
            wr32(g + 0x01933F0Cu, off);
            r.edi = 1;
            wr32(g + E - 0x0C, 0);
            const uint32_t f04 = rd32(g + 0x01933F04u);
            r.ecx = f04 ? f04 - 2 : 0;
            r.edx = rd32(g + 0x0174F7E8u);
            r.eax = rd32(g + r.edx + 0x24);
            if ((int32_t)r.ecx > 0) {
                r.ecx = rd32(g + 0x01933F10u);
                if (r.ecx) {
                    r.edx = rd32(g + 0x01933EF8u);
                    wr32(g + E - 0x20, r.eax);
                    r.ecx += r.edx; r.eax += r.ecx;
                    wr32(g + E - 0x24, r.eax); wr32(g + E - 0x28, r.ecx);
                    gcall_mm(s, g, &r, E - 0x28, 0x0042E347u);
                }
            }
            strips = rd32(g + E + 8) - r.edi;
            wr32(g + E + 8, strips);
        } while (strips != 0);
        r.ecx = rd32(g + E - 4);
        wr32(g + E - 0x20, r.ecx);
        gcall(s, g, &r, E - 0x20, 0x0042E35Eu, sub_41c620, 0x0041C620u);
    }
    r.edi = rd32(g + E - 0x1C); r.esi = rd32(g + E - 0x18); r.ebp = rd32(g + E - 0x14);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls[4]);
    return memory;
}
#endif

/* guest 0x00424FF0, njInvertMatrix (in: ecx the source, ebx the destination; 4x4 floats, the last row read too;
 * plain `ret`). Cofactors of the 2x2 minors, det, then |det| <= 2^-23 (float constant 0x89E8B4): the 16 dwords at
 * 0x01AF1A50 (the unit matrix) are copied to the destination, EAX = ebx, ECX = 0, EDX unchanged. Otherwise the
 * adjugate (frame E-44h..E-8) is scaled in place by s = (float)(1/det) through 0x425350 (each element times s,
 * rounded to float) and copied to the destination: EAX = ebx, ECX = 0, EDX = 0 (0x425350's counter). The source is
 * only read before the destination is written (in == out works).
 * inv_core below is transcribed instruction by instruction from the guest's x87 code (0x424FF3-0x425116 and
 * 0x425166-0x425317) by a stack-tracking script: each tN is one x87 register value, R() rounds an arithmetic result as
 * the precision control does (PC24: to float; PC53: kept double), FR(o) is the frame's float temporary at [esp+o]
 * (esp after the two pushes), IN(o) the source float at [ecx+o]. */
#define IN(o) ldf(in + (o))
#define FR(o) fr[(o) >> 2]
#define R(x) (p24 ? (double)(float)(x) : (x))
static inline __attribute__((always_inline)) int inv_core(const u8 *in, float *fr, const int p24) {
    double t0 = (double)IN(0x0); double t1 = R(t0 * (double)IN(0x14)); double t2 = (double)IN(0x10);
    double t3 = R(t2 * (double)IN(0x4)); double t4 = R(t1 - t3); FR(0x18) = (float)t4; double t5 = (double)IN(0x18);
    double t6 = R(t5 * (double)IN(0x0)); double t7 = (double)IN(0x10); double t8 = R(t7 * (double)IN(0x8));
    double t9 = R(t6 - t8); FR(0x30) = (float)t9; double t10 = (double)IN(0x1c); double t11 = R(t10 * (double)IN(0x0));
    double t12 = (double)IN(0x10); double t13 = R(t12 * (double)IN(0xc)); double t14 = R(t11 - t13);
    FR(0x24) = (float)t14; double t15 = (double)IN(0x18); double t16 = R(t15 * (double)IN(0x4));
    double t17 = (double)IN(0x14); double t18 = R(t17 * (double)IN(0x8)); double t19 = R(t16 - t18);
    FR(0x20) = (float)t19; double t20 = (double)IN(0x1c); double t21 = R(t20 * (double)IN(0x4));
    double t22 = (double)IN(0x14); double t23 = R(t22 * (double)IN(0xc)); double t24 = R(t21 - t23);
    FR(0x1c) = (float)t24; double t25 = (double)IN(0x1c); double t26 = R(t25 * (double)IN(0x8));
    double t27 = (double)IN(0x18); double t28 = R(t27 * (double)IN(0xc)); double t29 = R(t26 - t28);
    FR(0x14) = (float)t29; double t30 = (double)IN(0x34); double t31 = R(t30 * (double)IN(0x20));
    double t32 = (double)IN(0x30); double t33 = R(t32 * (double)IN(0x24)); double t34 = R(t31 - t33);
    FR(0x10) = (float)t34; double t35 = (double)IN(0x38); double t36 = R(t35 * (double)IN(0x20));
    double t37 = (double)IN(0x30); double t38 = R(t37 * (double)IN(0x28)); double t39 = R(t36 - t38);
    FR(0x8) = (float)t39; double t40 = (double)IN(0x3c); double t41 = R(t40 * (double)IN(0x20));
    double t42 = (double)IN(0x30); double t43 = R(t42 * (double)IN(0x2c)); double t44 = R(t41 - t43);
    FR(0xc) = (float)t44; double t45 = (double)IN(0x38); double t46 = R(t45 * (double)IN(0x24));
    double t47 = (double)IN(0x34); double t48 = R(t47 * (double)IN(0x28)); double t49 = R(t46 - t48);
    FR(0x34) = (float)t49; double t50 = (double)IN(0x3c); double t51 = R(t50 * (double)IN(0x24));
    double t52 = (double)IN(0x34); double t53 = R(t52 * (double)IN(0x2c)); double t54 = R(t51 - t53);
    FR(0x2c) = (float)t54; double t55 = (double)IN(0x3c); double t56 = R(t55 * (double)IN(0x28));
    double t57 = (double)IN(0x38); double t58 = R(t57 * (double)IN(0x2c)); double t59 = R(t56 - t58);
    FR(0x28) = (float)t59; double t60 = (double)FR(0x28); double t61 = (double)FR(0x18); double t62 = R(t60 * t61);
    double t63 = (double)FR(0x2c); double t64 = (double)FR(0x30); double t65 = R(t63 * t64); double t66 = R(t62 - t65);
    double t67 = (double)FR(0x34); double t68 = R(t67 * (double)FR(0x24)); double t69 = R(t66 + t68);
    double t70 = (double)FR(0xc); double t71 = R(t70 * (double)FR(0x20)); double t72 = R(t69 + t71);
    double t73 = (double)FR(0x8); double t74 = R(t73 * (double)FR(0x1c)); double t75 = R(t72 - t74);
    double t76 = (double)FR(0x10); double t77 = R(t76 * (double)FR(0x14)); double t78 = R(t75 + t77);
    FR(0x28) = (float)t78;
    /* 0x425116-0x425146: |det| <= 2^-23 (float at 0x89E8B4; a NaN passes) -> singular */
    if (__builtin_fabsf(FR(0x28)) <= 0x1p-23f) return 0;
    double t79 = R(t60 * (double)IN(0x14)); double t80 = (double)IN(0x18); double t81 = R(t80 * t63);
    double t82 = R(t79 - t81); double t83 = (double)IN(0x1c); double t84 = R(t83 * t67); double t85 = R(t82 + t84);
    FR(0x38) = (float)t85; double t86 = (double)IN(0x18); double t87 = R(t86 * (double)FR(0xc));
    double t88 = R(t60 * (double)IN(0x10)); double t89 = R(t87 - t88); double t90 = (double)IN(0x1c);
    double t91 = R(t90 * (double)FR(0x8)); double t92 = R(t89 - t91); FR(0x48) = (float)t92;
    double t93 = R(t63 * (double)IN(0x10)); double t94 = (double)FR(0xc); double t95 = R(t94 * (double)IN(0x14));
    double t96 = R(t93 - t95); double t97 = (double)IN(0x1c); double t98 = R(t97 * (double)FR(0x10));
    double t99 = R(t96 + t98); FR(0x58) = (float)t99; double t100 = (double)FR(0x8);
    double t101 = R(t100 * (double)IN(0x14)); double t102 = R(t67 * (double)IN(0x10)); double t103 = R(t101 - t102);
    double t104 = (double)IN(0x18); double t105 = R(t104 * (double)FR(0x10)); double t106 = R(t103 - t105);
    FR(0x68) = (float)t106; double t107 = R(t63 * (double)IN(0x8)); double t108 = R(t60 * (double)IN(0x4));
    double t109 = R(t107 - t108); double t110 = R(t67 * (double)IN(0xc)); double t111 = R(t109 - t110);
    FR(0x3c) = (float)t111; double t112 = (double)IN(0x0); double t113 = R(t60 * t112); double t114 = (double)FR(0xc);
    double t115 = R(t114 * (double)IN(0x8)); double t116 = R(t113 - t115); double t117 = (double)FR(0x8);
    double t118 = R(t117 * (double)IN(0xc)); double t119 = R(t116 + t118); FR(0x4c) = (float)t119;
    double t120 = (double)IN(0x4); double t121 = R(t114 * t120); double t122 = (double)IN(0x0);
    double t123 = R(t63 * t122); double t124 = R(t121 - t123); double t125 = (double)FR(0x10);
    double t126 = R(t125 * (double)IN(0xc)); double t127 = R(t124 - t126); FR(0x5c) = (float)t127;
    double t128 = (double)IN(0x0); double t129 = R(t67 * t128); double t130 = (double)FR(0x8);
    double t131 = R(t130 * (double)IN(0x4)); double t132 = R(t129 - t131); double t133 = R(t125 * (double)IN(0x8));
    double t134 = R(t132 + t133); FR(0x6c) = (float)t134; double t135 = (double)IN(0x34);
    double t136 = (double)FR(0x14); double t137 = R(t135 * t136); double t138 = (double)IN(0x38);
    double t139 = (double)FR(0x1c); double t140 = R(t138 * t139); double t141 = R(t137 - t140);
    double t142 = (double)IN(0x3c); double t143 = (double)FR(0x20); double t144 = R(t142 * t143);
    double t145 = R(t144 + t141); FR(0x40) = (float)t145; double t146 = (double)IN(0x38);
    double t147 = (double)FR(0x24); double t148 = R(t146 * t147); double t149 = (double)IN(0x30);
    double t150 = R(t136 * t149); double t151 = R(t148 - t150); double t152 = (double)IN(0x3c);
    double t153 = R(t152 * t64); double t154 = R(t151 - t153); FR(0x50) = (float)t154;
    double t155 = R(t139 * (double)IN(0x30)); double t156 = (double)IN(0x34); double t157 = R(t156 * t147);
    double t158 = R(t155 - t157); double t159 = (double)IN(0x3c); double t160 = R(t159 * t61);
    double t161 = R(t158 + t160); FR(0x60) = (float)t161; double t162 = (double)IN(0x34); double t163 = R(t162 * t64);
    double t164 = R(t143 * (double)IN(0x30)); double t165 = R(t163 - t164); double t166 = (double)IN(0x38);
    double t167 = R(t166 * t61); double t168 = R(t165 - t167); FR(0x70) = (float)t168;
    double t169 = R(t139 * (double)IN(0x28)); double t170 = (double)FR(0x14); double t171 = R(t170 * (double)IN(0x24));
    double t172 = R(t169 - t171); double t173 = R(t143 * (double)IN(0x2c)); double t174 = R(t172 - t173);
    FR(0x44) = (float)t174; double t175 = (double)IN(0x20); double t176 = R(t175 * (double)FR(0x14));
    double t177 = R(t147 * (double)IN(0x28)); double t178 = R(t176 - t177); double t179 = R(t64 * (double)IN(0x2c));
    double t180 = R(t178 + t179); FR(0x54) = (float)t180; double t181 = (double)IN(0x24); double t182 = R(t147 * t181);
    double t183 = (double)IN(0x20); double t184 = R(t139 * t183); double t185 = R(t182 - t184);
    double t186 = R(t61 * (double)IN(0x2c)); double t187 = R(t185 - t186); FR(0x64) = (float)t187;
    double t188 = R(t143 * (double)IN(0x20)); double t189 = (double)IN(0x24); double t190 = R(t64 * t189);
    double t191 = R(t188 - t190); double t192 = (double)IN(0x28); double t193 = R(t61 * t192);
    double t194 = R(t193 + t191); FR(0x74) = (float)t194;
    return 1;
}
#undef IN
#undef FR
#undef R
/* 2026-12-13: fast pure-float32 3x3 affine inverse for PC24 (sa2v_r24x == 3).
 * Handles both Form A (row 3 == 0,0,0,1) and Form B (col 3 == 0,0,0,1, e.g. dlo_compute's transposed MV).
 * Returns: 1 = inverted into o, 0 = singular (caller copies fallback), -1 = not affine (caller runs inv_core). */
extern int sa2v_r24x __attribute__((weak));
static inline int inv_affine_f32(const u8 *in, u8 *o) {
    const float m15 = ldf(in + 60);
    if (m15 != 1.0f) return -1;
    const float m3 = ldf(in + 12), m7 = ldf(in + 28), m11 = ldf(in + 44);
    const float m12 = ldf(in + 48), m13 = ldf(in + 52), m14 = ldf(in + 56);
    const int formB = (m3 == 0.0f && m7 == 0.0f && m11 == 0.0f);
    const int formA = (m12 == 0.0f && m13 == 0.0f && m14 == 0.0f);
    if (!formB && !formA) return -1;
    const float m0 = ldf(in + 0),  m1 = ldf(in + 4),  m2  = ldf(in + 8);
    const float m4 = ldf(in + 16), m5 = ldf(in + 20), m6  = ldf(in + 24);
    const float m8 = ldf(in + 32), m9 = ldf(in + 36), m10 = ldf(in + 40);
    const float c00 = m5 * m10 - m6 * m9;
    const float c01 = m6 * m8  - m4 * m10;
    const float c02 = m4 * m9  - m5 * m8;
    const float det = m0 * c00 + m1 * c01 + m2 * c02;
    const float adet = det < 0.0f ? -det : det;
    if (!(adet > 1.1920929e-7f)) return 0;
    const float k = 1.0f / det;
    const float i00 = c00 * k, i01 = (m2 * m9 - m1 * m10) * k, i02 = (m1 * m6 - m2 * m5) * k;
    const float i10 = c01 * k, i11 = (m0 * m10 - m2 * m8) * k, i12 = (m2 * m4 - m0 * m6) * k;
    const float i20 = c02 * k, i21 = (m1 * m8 - m0 * m9)  * k, i22 = (m0 * m5 - m1 * m4) * k;
    stf(o + 0,  i00); stf(o + 4,  i01); stf(o + 8,  i02);
    stf(o + 16, i10); stf(o + 20, i11); stf(o + 24, i12);
    stf(o + 32, i20); stf(o + 36, i21); stf(o + 40, i22);
    if (formB) {
        stf(o + 12, 0.0f); stf(o + 28, 0.0f); stf(o + 44, 0.0f);
        stf(o + 48, -(m12 * i00 + m13 * i10 + m14 * i20));
        stf(o + 52, -(m12 * i01 + m13 * i11 + m14 * i21));
        stf(o + 56, -(m12 * i02 + m13 * i12 + m14 * i22));
    } else {
        stf(o + 12, -(i00 * m3 + i01 * m7 + i02 * m11));
        stf(o + 28, -(i10 * m3 + i11 * m7 + i12 * m11));
        stf(o + 44, -(i20 * m3 + i21 * m7 + i22 * m11));
        stf(o + 48, 0.0f); stf(o + 52, 0.0f); stf(o + 56, 0.0f);
    }
    stf(o + 60, 1.0f);
    return 1;
}
void *sub_424ff0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x424FF0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), out = rd32(s + N_EBX);
    const u8 *in = g + rd32(s + N_ECX);
    u8 *o = g + out;
    const int p24 = pc24(s);
    int af = -1;
    if (p24 && sa2v_r24x == 3) af = inv_affine_f32(in, o);
    if (af == 1) {
        wr32(s + N_EDX, 0);
    } else if (af == 0) {
        for (int i = 0; i < 16; i++) wr32(o + 4 * i, rd32(g + 0x01AF1A50u + 4 * i));
    } else {
        float fr[0x78 / 4];
        const int ok = p24 ? inv_core(in, fr, 1) : inv_core(in, fr, 0);
        if (ok) {
            const float k = p24 ? (float)(1.0f / fr[0x28 / 4]) : (float)(1.0 / (double)fr[0x28 / 4]);
            for (int i = 0; i < 16; i++) stf(o + 4 * i, fr[0x38 / 4 + i] * k);
            wr32(s + N_EDX, 0);
        } else {
            for (int i = 0; i < 16; i++) wr32(o + 4 * i, rd32(g + 0x01AF1A50u + 4 * i));
        }
    }
    wr32(s + N_EAX, out); wr32(s + N_ECX, 0);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls[5]);
    return memory;
}

/* land-elim exports (runtime/native/sa2v_landfold.c): 0x424FF0's inverse and 0x426E40's 3x4 multiply on plain buffers */
void sa2v_ninja2_inverse(const u8 *in, u8 *out, int p24, const u8 *g) {
    if (p24 && sa2v_r24x == 3) {
        const int af = inv_affine_f32(in, out);
        if (af == 1) return;
        if (af == 0) { for (int i = 0; i < 16; i++) wr32(out + 4 * i, rd32(g + 0x01AF1A50u + 4 * i)); return; }
    }
    float fr[0x78 / 4];
    const int ok = p24 ? inv_core(in, fr, 1) : inv_core(in, fr, 0);
    if (ok) {
        const float k = p24 ? (float)(1.0f / fr[0x28 / 4]) : (float)(1.0 / (double)fr[0x28 / 4]);
        for (int i = 0; i < 16; i++) stf(out + 4 * i, fr[0x38 / 4 + i] * k);
    } else {
        for (int i = 0; i < 16; i++) wr32(out + 4 * i, rd32(g + 0x01AF1A50u + 4 * i));
    }
}
void sa2v_ninja2_mul34(const u8 *pa, const u8 *pb, u8 *o, int p24) {
    if (p24) {
#if defined(__ARM_NEON)
        mm34_neon(pa, pb, o);
#else
        for (int i = 0; i < 3; i++, pa += 16, o += 16) {
            stf(o, mm_f(pa, pb, 0)); stf(o + 4, mm_f(pa, pb, 1)); stf(o + 8, mm_f(pa, pb, 2));
            stf(o + 12, mm_f(pa, pb, 3) + ldf(pa + 12));
        }
#endif
    } else {
        for (int i = 0; i < 3; i++, pa += 16, o += 16) {
            stf(o, (float)mm_d(pa, pb, 0)); stf(o + 4, (float)mm_d(pa, pb, 1)); stf(o + 8, (float)mm_d(pa, pb, 2));
            stf(o + 12, (float)(mm_d(pa, pb, 3) + ldf(pa + 12)));
        }
    }
}

/* ---- batch 2 ---- */
uint32_t sa2v_native_ninja2_calls2[4];
/* a float moved by fld/fstp: the x87 quiets a signalling NaN (sets the quiet bit, keeps the payload) */
static inline uint32_t x87_quiet(uint32_t b) {
    return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b;
}

#include "sa2v_strip750.h"   /* strip750_loop: the 0x42E750 entry loop, literal / fast / verify (run.cfg strip_fast=) */

/* guest 0x0042E750, chunk strip expansion with positions only (cdecl, plain `ret`); the sibling of 0x42E1E0.
 * In: ecx the strip list, ebx nonzero = UVs in 1/16 units, [E+4] the vertex array (20h per vertex: position at 0,
 * a dword at 18h), [E+8] = strip count (bits 0-13; masked in place, then counted down to 0) | skip << 14 (bits 14-15:
 * 2*skip extra bytes after each 6-byte entry). Calls 0x41C790(list) (nonzero: return at once); per strip
 * 0x41BCF0(eax = int16 count); per entry (index, u, v): position (3 floats through fld/fstp), the vertex's dword at
 * 18h, then u, v * (1/255.f) appended at [0x1933EF8] + [0x1933F0C] (offset += 0Ch, += 4, += 8); after each strip
 * the same degenerate-vertex memcpy as 0x42E1E0 (0x7AB860); finally 0x41C620(list). [0x174F7E8] = [0x174F800]
 * (ebx != 0) or [0x174F804]. Registers out: as the guest leaves them (EAX/ECX/EDX tracked through the callees;
 * EBP/ESI/EDI restored from the frame). Frame cells E-4 (list), E-8 (2*skip), E-0Ch/E-10h (temporaries),
 * E-14h (vertex counter) and the saved registers are written. */
#ifndef NINJA2_DIFFTEST_FAKE_DRAW   /* the 0x42CAD0 difftest replaces these callees with recording fakes */
void *cdx_42e750(void *state, uint32_t pc, void *memory) {   /* sub_42e750 is the cpk_e750 hook in sa2v_chunkpkt_hook.c (calls this body unless the compact draw applies) */
    (void)pc;
    const uint32_t SELF = 0x42E750U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    r.eax = rd32(g + E + 8);
    wr32(g + E - 0x1C, r.ebp); wr32(g + E - 0x20, r.esi); wr32(g + E - 0x24, r.edi);
    r.edi = (r.eax >> 14) & 3;
    r.eax &= 0x3FFFu;
    r.esi = r.ecx;
    wr32(g + E - 4, r.esi);
    wr32(g + E + 8, r.eax);
    if (r.ebx) { r.eax = rd32(g + 0x0174F800u); wr32(g + 0x0174F7E8u, r.eax); }
    else { r.ecx = rd32(g + 0x0174F804u); wr32(g + 0x0174F7E8u, r.ecx); }
    wr32(g + E - 0x28, r.esi);
    gcall(s, g, &r, E - 0x28, 0x0042E793u, sub_41c790, 0x0041C790u);
    if (r.eax == 0) {
        const float K = 1.0f / 255.0f;            /* the double at 0x9057C0 is (double)(1/255.f) */
        r.edx = r.edi + r.edi;
        wr32(g + E - 8, r.edx);
        uint32_t strips;
        do {
            r.edi = rd16s(g + r.esi); r.eax = r.edi;
            wr32(g + E - 0x14, r.edi);
            r.esi += 2;
            if (cm_cont) { cm_cont = 0; r.eax = (uint32_t)(int32_t)(int16_t)r.eax; if ((int32_t)r.eax < 0) r.eax = 0u - r.eax; }   /* chunk_merge: the first strip of a continued run is joined as a lone strip would start (the sign flag only matters inside one call) */
            gcall_strip(s, g, &r, E - 0x24, 0x0042E7B6u);
            uint32_t cnt = rd32(g + E - 0x14);
            if ((int32_t)r.edi < 0) { r.edi = 0u - r.edi; cnt = r.edi; }
            const uint32_t vb = rd32(g + E + 4), skip = rd32(g + E - 8);
            strip750_loop(g, &r, E, cnt, vb, skip, K);   /* the entry loop: literal (default), fast (strip_fast=1) or both compared (2) */
            wr32(g + E - 0x14, 0);
            const uint32_t f04 = rd32(g + 0x01933F04u);
            r.ecx = f04 ? f04 - 2 : 0;
            r.edx = rd32(g + 0x0174F7E8u);
            r.eax = rd32(g + r.edx + 0x24);
            if ((int32_t)r.ecx > 0) {
                r.ecx = rd32(g + 0x01933F10u);
                if (r.ecx) {
                    r.edx = rd32(g + 0x01933EF8u);
                    wr32(g + E - 0x28, r.eax);
                    r.ecx += r.edx; r.eax += r.ecx;
                    wr32(g + E - 0x2C, r.eax); wr32(g + E - 0x30, r.ecx);
                    gcall_mm(s, g, &r, E - 0x30, 0x0042E8EBu);
                }
            }
            strips = rd32(g + E + 8) - r.edi;
            wr32(g + E + 8, strips);
        } while (strips != 0);
        cm_vrecord(g);
        if (cm_defer_leaf) cm_defer_leaf = 0;   /* chunk_merge: the flush happens later (one submit for the run) */
        else {
        r.ecx = rd32(g + E - 4);
        wr32(g + E - 0x28, r.ecx);
        gcall(s, g, &r, E - 0x28, 0x0042E902u, sub_41c620, 0x0041C620u);
        }
    }
    r.edi = rd32(g + E - 0x24); r.esi = rd32(g + E - 0x20); r.ebp = rd32(g + E - 0x1C);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls2[0]);
    return memory;
}
#endif

/* guest 0x0041BCF0, strip start in the vertex buffer (plain `ret`, no stack arguments). In: eax = the strip's int16
 * vertex count (<= 0: reversed winding, |count| used). Globals: [0x1933EF8] buffer base, [0x1933F0C] write offset,
 * [0x1933F04] vertices so far, [0x1933F10] strip start offset, [0x1933F14] winding, [0x174F7E8] -> vertex format
 * (+24h: vertex size). First strip ([F04] == 0): [F14] = winding, [F00] = [F10] = 0, [F04] += count (sign-extended
 * low 16 bits), [EFC] = 98h, [F08] = [F0C]; EAX = [F0C], ECX = count, EDX = [0x174F7E8]. Otherwise, when [F04] - 2 > 0,
 * degenerate vertices joining the strips are made with memcpy 0x7AB860 (one or two copies of the previous vertex
 * depending on the parity of [F04] - 2 and the winding; [F04] and [F0C] advance per copy); then [F10] = [F0C],
 * [F14] = winding, [F0C] += size, [F04] += 1 + count; EAX = new [F04], ECX = [0x174F7E8], EDX = count.
 * EBX/EBP/ESI/EDI restored from the frame. */
void *sub_41bcf0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x41BCF0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    wr32(g + E - 4, r.ebx); wr32(g + E - 8, r.ebp); wr32(g + E - 0x0C, r.esi); wr32(g + E - 0x10, r.edi);
    r.ebx = r.eax; r.ecx = 0; r.ebp = 1;
    if ((int16_t)r.ebx > 0) r.edi = 0;
    else { r.ebx = (0u - r.ebx) & 0xFFFFu; r.edi = 1; }
    const uint32_t f04 = rd32(g + 0x01933F04u);
    r.eax = f04 ? f04 - 2 : 0;
    r.edx = rd32(g + 0x0174F7E8u);
    r.esi = rd32(g + r.edx + 0x24);
    if (f04 == 0) {
        r.eax = rd32(g + 0x01933F0Cu);
        wr32(g + 0x01933F14u, r.edi);
        wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F10u, 0);
        r.ecx = (uint32_t)(int32_t)(int16_t)r.ebx;
        wr32(g + 0x01933F04u, rd32(g + 0x01933F04u) + r.ecx);
        wr32(g + 0x01933EFCu, 0x98);
        wr32(g + 0x01933F08u, r.eax);
    } else {
        if ((int32_t)r.eax > 0) {
            const int odd = (r.eax & 1) != 0;
            r.eax = rd32(g + 0x01933F0Cu);
            wr32(g + E - 0x14, r.esi);                       /* push esi */
            r.edx = r.eax - r.esi;
            const int two = odd ? r.edi == 0 : r.edi != 0;
            r.ecx = rd32(g + 0x01933EF8u);
            r.edx += r.ecx; r.eax += r.ecx;
            wr32(g + E - 0x18, r.edx); wr32(g + E - 0x1C, r.eax);
            if (two) {
                gcall(s, g, &r, E - 0x1C, 0x0041BD6Bu, sub_7ab860, 0x007AB860u);
                r.eax = rd32(g + 0x01933F0Cu); r.ecx = rd32(g + 0x01933EF8u);
                wr32(g + 0x01933F04u, rd32(g + 0x01933F04u) + r.ebp);
                r.eax += r.esi;
                r.edx = r.eax - r.esi;
                wr32(g + E - 0x20, r.esi);
                r.edx += r.ecx;
                wr32(g + 0x01933F0Cu, r.eax);
                wr32(g + E - 0x24, r.edx);
                r.eax += r.ecx;
                wr32(g + E - 0x28, r.eax);
                gcall(s, g, &r, E - 0x28, 0x0041BD93u, sub_7ab860, 0x007AB860u);
            } else {
                gcall(s, g, &r, E - 0x1C, 0x0041BDAFu, sub_7ab860, 0x007AB860u);
            }
            wr32(g + 0x01933F0Cu, rd32(g + 0x01933F0Cu) + r.esi);
            wr32(g + 0x01933F04u, rd32(g + 0x01933F04u) + r.ebp);
        }
        r.eax = rd32(g + 0x01933F0Cu);
        r.ecx = rd32(g + 0x0174F7E8u);
        wr32(g + 0x01933F10u, r.eax);
        wr32(g + 0x01933F14u, r.edi);
        r.eax += rd32(g + r.ecx + 0x24);
        wr32(g + 0x01933F0Cu, r.eax);
        r.eax = rd32(g + 0x01933F04u);
        r.edx = (uint32_t)(int32_t)(int16_t)r.ebx;
        r.eax += r.ebp + r.edx;
        wr32(g + 0x01933F04u, r.eax);
    }
    r.edi = rd32(g + E - 0x10); r.esi = rd32(g + E - 0x0C); r.ebp = rd32(g + E - 8); r.ebx = rd32(g + E - 4);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls2[1]);
    return memory;
}

/* ---- fps-char strip_inl: 0x41BCF0 and its memmove 0x7AB860 without the guest-call marshalling (run.cfg strip_inl=0/1/2) ----
 * 0 = the guest calls as before, 1 = the same code run inline on the caller's registers, 2 = verify (both, compared, the
 * guest result kept). The core below is a copy of sub_41bcf0's body; the only change is mm_inl() for the two-or-three
 * memmove calls (same stack cells written, same ECX/EDX as sub_7ab860 through sa2v_mm_core). */
int sa2v_strip_inl;
unsigned sa2v_strip_inl_cnt[6];   /* inline calls, verify runs, verify mismatches, verify skipped (window), memmove inline calls */
void sa2v_mm_core(u8 *g, uint32_t dst, uint32_t src, uint32_t n, uint32_t *pecx, uint32_t *pedx);
static inline void mm_inl(u8 *g, regs *r, uint32_t esp, uint32_t ret) {
    wr32(g + esp - 4, ret);
    const uint32_t dst = rd32(g + esp), src = rd32(g + esp + 4), n = rd32(g + esp + 8);
    uint32_t ecx, edx;
    sa2v_mm_core(g, dst, src, n, &ecx, &edx);
    r->eax = dst; r->ecx = ecx; r->edx = edx;
    sa2v_strip_inl_cnt[4]++;
}
static void sc41_core(u8 *g, uint32_t E, regs *r_) {
    regs r = *r_;
    wr32(g + E - 4, r.ebx); wr32(g + E - 8, r.ebp); wr32(g + E - 0x0C, r.esi); wr32(g + E - 0x10, r.edi);
    r.ebx = r.eax; r.ecx = 0; r.ebp = 1;
    if ((int16_t)r.ebx > 0) r.edi = 0;
    else { r.ebx = (0u - r.ebx) & 0xFFFFu; r.edi = 1; }
    const uint32_t f04 = rd32(g + 0x01933F04u);
    r.eax = f04 ? f04 - 2 : 0;
    r.edx = rd32(g + 0x0174F7E8u);
    r.esi = rd32(g + r.edx + 0x24);
    if (f04 == 0) {
        r.eax = rd32(g + 0x01933F0Cu);
        wr32(g + 0x01933F14u, r.edi);
        wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F10u, 0);
        r.ecx = (uint32_t)(int32_t)(int16_t)r.ebx;
        wr32(g + 0x01933F04u, rd32(g + 0x01933F04u) + r.ecx);
        wr32(g + 0x01933EFCu, 0x98);
        wr32(g + 0x01933F08u, r.eax);
    } else {
        if ((int32_t)r.eax > 0) {
            const int odd = (r.eax & 1) != 0;
            r.eax = rd32(g + 0x01933F0Cu);
            wr32(g + E - 0x14, r.esi);                       /* push esi */
            r.edx = r.eax - r.esi;
            const int two = odd ? r.edi == 0 : r.edi != 0;
            r.ecx = rd32(g + 0x01933EF8u);
            r.edx += r.ecx; r.eax += r.ecx;
            wr32(g + E - 0x18, r.edx); wr32(g + E - 0x1C, r.eax);
            if (two) {
                mm_inl(g, &r, E - 0x1C, 0x0041BD6Bu);
                r.eax = rd32(g + 0x01933F0Cu); r.ecx = rd32(g + 0x01933EF8u);
                wr32(g + 0x01933F04u, rd32(g + 0x01933F04u) + r.ebp);
                r.eax += r.esi;
                r.edx = r.eax - r.esi;
                wr32(g + E - 0x20, r.esi);
                r.edx += r.ecx;
                wr32(g + 0x01933F0Cu, r.eax);
                wr32(g + E - 0x24, r.edx);
                r.eax += r.ecx;
                wr32(g + E - 0x28, r.eax);
                mm_inl(g, &r, E - 0x28, 0x0041BD93u);
            } else {
                mm_inl(g, &r, E - 0x1C, 0x0041BDAFu);
            }
            wr32(g + 0x01933F0Cu, rd32(g + 0x01933F0Cu) + r.esi);
            wr32(g + 0x01933F04u, rd32(g + 0x01933F04u) + r.ebp);
        }
        r.eax = rd32(g + 0x01933F0Cu);
        r.ecx = rd32(g + 0x0174F7E8u);
        wr32(g + 0x01933F10u, r.eax);
        wr32(g + 0x01933F14u, r.edi);
        r.eax += rd32(g + r.ecx + 0x24);
        wr32(g + 0x01933F0Cu, r.eax);
        r.eax = rd32(g + 0x01933F04u);
        r.edx = (uint32_t)(int32_t)(int16_t)r.ebx;
        r.eax += r.ebp + r.edx;
        wr32(g + 0x01933F04u, r.eax);
    }
    r.edi = rd32(g + E - 0x10); r.esi = rd32(g + E - 0x0C); r.ebp = rd32(g + E - 8); r.ebx = rd32(g + E - 4);
    *r_ = r;
}
#define SC_WIN 0x80u
/* the call site: `call 0x41BCF0` with ESP = esp before the call (return address at esp - 4) */
static void strip_start(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, uint32_t self) {
    if (sa2v_strip_inl == 0) { gcall_f(s, g, r, esp, ret, sub_41bcf0, 0x0041BCF0u, self); return; }
    const uint32_t E = esp - 4;
    wr32(g + E, ret);
    if (sa2v_strip_inl == 1) { sa2v_strip_inl_cnt[0]++; sc41_core(g, E, r); return; }
    /* verify: snapshot, guest path, restore, inline path, compare, put the guest result back */
    const uint32_t base = rd32(g + 0x01933EF8u), f0c = rd32(g + 0x01933F0Cu), vfmt = rd32(g + 0x0174F7E8u);
    const uint32_t gl_lo = 0x01933EF8u, gl_n = 8u * 4u, st_lo = E - 0x40u, st_n = 0x48u, w_lo = base + f0c, w_n = SC_WIN;
    if (!base || w_lo + w_n < w_lo || !vfmt || rd32(g + vfmt + 0x24) * 2u > SC_WIN) { gcall_f(s, g, r, esp, ret, sub_41bcf0, 0x0041BCF0u, self); sa2v_strip_inl_cnt[3]++; return; }
    u8 g0[32], s0[0x48], w0[SC_WIN], g1[32], s1[0x48], w1[SC_WIN];
    memcpy(g0, g + gl_lo, gl_n); memcpy(s0, g + st_lo, st_n); memcpy(w0, g + w_lo, w_n);
    const regs r0 = *r;
    gcall_f(s, g, r, esp, ret, sub_41bcf0, 0x0041BCF0u, self);
    const regs rg = *r;
    memcpy(g1, g + gl_lo, gl_n); memcpy(s1, g + st_lo, st_n); memcpy(w1, g + w_lo, w_n);
    memcpy(g + gl_lo, g0, gl_n); memcpy(g + st_lo, s0, st_n); memcpy(g + w_lo, w0, w_n);
    regs ri = r0; wr32(g + E, ret);
    sc41_core(g, E, &ri);
    sa2v_strip_inl_cnt[1]++;
    if (memcmp(g1, g + gl_lo, gl_n) || memcmp(s1, g + st_lo, st_n) || memcmp(w1, g + w_lo, w_n) ||
        ri.eax != rg.eax || ri.ecx != rg.ecx || ri.edx != rg.edx || ri.ebx != rg.ebx || ri.ebp != rg.ebp || ri.esi != rg.esi || ri.edi != rg.edi)
        sa2v_strip_inl_cnt[2]++;
    memcpy(g + gl_lo, g1, gl_n); memcpy(g + st_lo, s1, st_n); memcpy(g + w_lo, w1, w_n);
    *r = rg;
}

#ifndef NINJA2_DIFFTEST_FAKE_DRAW
/* ---- chunk_strip (chunk-pipe 2026-11-06; run.cfg chunk_strip=0/1/2): guest 0x0042F2B0 as C, the slot-reading strip drawer of 0x42CAD0's non-vertex-job branch (64.9k calls per
 * second-frame-block in the garden, 17.4 us each of which the flush + submit is ~10 us; the translated body is the rest). cdecl (vertex array, strip count | skip << 14), eax =
 * the strip list, plain `ret`. The guest's frame (E = entry ESP): [E-4] ecx, then replaced by the list, [E-8] ebx, [E-0Ch] ebp, [E-10h] esi, [E-14h] edi, [E+8] the strip count
 * (masked, counted down in place); [0x174F7E8] = [0x174F7F0]; 0x41C790(list) (nonzero: out); per strip 0x41BCF0 (inline core with strip_inl), the entries (index word, then
 * 2 * skip words: stride 2 + 2 * skip) copied as six dwords [vertex + 0 .. 14h] to [0x1933EF8] + [0x1933F0C] (+= 18h each), the degenerate-vertex memmove of 0x42E750; finally
 * 0x41C620(list); the registers EBX / EBP / ESI / EDI / ECX (= the list: the slot [E-4] was overwritten) come back from the frame.
 * Key 0 = the translated body (tsx_42f2b0), 1 = this with the entry loop on locals (guarded as strip750: destination clear of the globals and the frame, else the literal
 * loop), 2 = verify of that loop against the literal one on the same state (snapshot / restore; the flush is not part of it, it draws). */
#ifndef S2B0_MUT
#define S2B0_MUT 0   /* host difftest self-check: 1 a dword not copied, 2 offset step 14h, 3 wrong flush argument, 4 memmove skipped */
#endif
int sa2v_chunk_strip;
unsigned sa2v_chunk_strip_cnt[8];   /* 0 fast loops, 1 literal (guard), 2 verify runs, 3 mismatches, 4 skipped, 5 strips, 6 vertices */
__attribute__((weak)) void *tsx_42f2b0(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; return memory; }
static void s2b0_ref(u8 *g, regs *r, uint32_t E) {
    (void)E;
    do {
        r->eax = rd16s(g + r->esi);
        r->edx = rd32(g + 0x01933F0Cu); r->ecx = rd32(g + 0x01933EF8u); r->ecx += r->edx;
        r->eax <<= 5;
        r->edx = rd32(g + r->eax + r->ebp); r->eax += r->ebp;
        wr32(g + r->ecx, r->edx);
        r->edx = rd32(g + r->eax + 4); wr32(g + r->ecx + 4, r->edx);
        r->edx = rd32(g + r->eax + 8); wr32(g + r->ecx + 8, r->edx);
        r->edx = rd32(g + r->eax + 0x0C); wr32(g + r->ecx + 0x0C, r->edx);
        r->edx = rd32(g + r->eax + 0x10); wr32(g + r->ecx + 0x10, r->edx);
        r->eax = rd32(g + r->eax + 0x14); wr32(g + r->ecx + 0x14, r->eax);
        wr32(g + 0x01933F0Cu, rd32(g + 0x01933F0Cu) + 0x18);
        r->esi += r->ebx; r->edi -= 1;
    } while (r->edi != 0);
}
static void s2b0_fast(u8 *g, regs *r) {
    const uint32_t base = rd32(g + 0x01933EF8u), step = r->ebx, vb = r->ebp;
    uint32_t off = rd32(g + 0x01933F0Cu), esi = r->esi, n = r->edi, vtx = 0, o = 0;
    wpf_strip(g, base + off, n * 24u, esi, step, vb, n);
    do {
        vtx = vb + ((uint32_t)(int32_t)(int16_t)rd16z(g + esi) << 5);
        o = base + off;
        wr32(g + o, rd32(g + vtx)); wr32(g + o + 4, rd32(g + vtx + 4)); wr32(g + o + 8, rd32(g + vtx + 8));
        wr32(g + o + 0x0C, rd32(g + vtx + 0x0C)); if (S2B0_MUT != 1) wr32(g + o + 0x10, rd32(g + vtx + 0x10)); wr32(g + o + 0x14, rd32(g + vtx + 0x14));
        off += S2B0_MUT == 2 ? 0x14 : 0x18; esi += step;
    } while (--n);
    r->eax = rd32(g + vtx + 0x14); r->edx = rd32(g + vtx + 0x10); r->ecx = o; r->esi = esi; r->edi = 0;
    wr32(g + 0x01933F0Cu, off);
}
static void s2b0_loop(u8 *g, regs *r, uint32_t E, int mode, unsigned *C) {
    const uint32_t cnt = r->edi, base = rd32(g + 0x01933EF8u), off0 = rd32(g + 0x01933F0Cu);
    const uint64_t bytes = (uint64_t)cnt * 24u, dst0 = (uint64_t)base + off0;
    C[6] += cnt;
    if (!base || bytes > 0x1000000u || dst0 + bytes < dst0 ||
        !(dst0 + bytes <= 0x1933EF0u || dst0 >= 0x1933F30u) || !(dst0 + bytes <= (uint64_t)(E - 0x40u) || dst0 >= (uint64_t)E + 0x10u)) { C[1]++; s2b0_ref(g, r, E); return; }
    if (mode == 1) { C[0]++; s2b0_fast(g, r); return; }
    enum { SCR = 0x10000 };
    static u8 pre[SCR], fa[SCR];
    if (bytes > SCR) { C[4]++; s2b0_ref(g, r, E); return; }
    const uint32_t d = (uint32_t)dst0, f0c0 = off0;
    const regs r0 = *r; regs rf = r0, rr = r0;
    memcpy(pre, g + d, (size_t)bytes);
    s2b0_fast(g, &rf);
    const uint32_t off_f = rd32(g + 0x01933F0Cu);
    memcpy(fa, g + d, (size_t)bytes);
    memcpy(g + d, pre, (size_t)bytes); wr32(g + 0x01933F0Cu, f0c0);
    s2b0_ref(g, &rr, E);
    C[2]++;
    if (memcmp(&rr, &rf, sizeof rr) || rd32(g + 0x01933F0Cu) != off_f || memcmp(fa, g + d, (size_t)bytes)) C[3]++;
    *r = rr;
}
/* ---- strip_env (costfps 2026-11-16; run.cfg strip_env=0/1/2): guest 0x0042F0B0, the environment-mapped (strip flag 40h) type-41h strip drawer of 0x42CAD0
 * (Metal Knuckles' chrome: 31.7k of its 38.9k strips). Byte for byte the code of 0x42F2B0 shifted by -200h (VERIFIED: tools/profile/dis_x86_range.py, the two
 * 0x10E-byte bodies differ only in `lea ebx, [edi + edi + 6]` (entry stride 6 + 2 * skip: index, u, v, then the skipped words; the u / v words are not read)
 * and the rel32 of their five calls, which name the same targets 0x41C790 / 0x41BCF0 / 0x7AB860 / 0x41C620), so it runs the same body with stride 6 and the
 * return addresses 0x42F0E4 / 0x42F100 / 0x42F19D / 0x42F1B5. The chunk_merge state is not touched (0x42CAD0 never defers this drawer's flush).
 * Key 0 = the translated body (tsx_42f0b0), 1 = native (entry loop on locals, guarded as chunk_strip), 2 = verify of that loop against the literal one. */
int sa2v_strip_env;
int sa2v_wpf;   /* run.cfg wpf= (sa2v_wpf.h): bits 1 destination, 2 strip list, 4 slots, 8 weighted source; default 0 */
unsigned sa2v_wpf_cnt[6];
uint32_t sa2v_wpf_hi[2];
volatile uint32_t sa2v_wpf_sink;
unsigned sa2v_strip_env_cnt[8];   /* as sa2v_chunk_strip_cnt: 0 fast loops, 1 literal (guard), 2 verify runs, 3 mismatches, 4 skipped, 5 strips, 6 vertices */
static void *s2b0_body(void *state, void *memory, const int env);
__attribute__((weak)) void *tsx_42f0b0(void *state, uint32_t pc, void *memory) { (void)pc; return s2b0_body(state, memory, 1); }   /* strong: the renamed translated body; a build without it runs the native (exact) */
static void *s2b0_body(void *state, void *memory, const int env);
static void *s2b0_drawer(void *state, void *memory, const int env);
/* ---- cpk_slot (costfps 2026-11-16; run.cfg cpk_slot=0/1/2): the compact (indexed) draw of sa2v_chunkpkt.c for the two slot-reading strip drawers 0x42F2B0
 * (kind 2) / 0x42F0B0 (kind 3), as cpk_e750 does for 0x42E750. The strip topology (index list with the joining degenerates, the slot of each distinct vertex) is the
 * shared topology cache's; a vertex is the slot's first 6 dwords as the drawers copy them (mov, no rounding). Taken only when no chunk_merge state is pending, after
 * the vertex-job queue is idle (the slots are read on this thread), and when sa2v_cpk_build2 accepts (display-list flag clear, no strip open, vertex size 24, more
 * than 8 and at most SA2V_CPK_MAXV expanded vertices, no negative slot, no zero count); otherwise the drawer runs unchanged. Taken: the drawer's prologue (the same
 * frame cells, [0x174F7E8] = [0x174F7F0], 0x41C790), the final values of everything its strip loop and its callees 0x41BCF0 / memmove write in the globals
 * (F04 F08 F0C F10 F14 F00 EFC) and in its frame ([E+8] = 0), the guest UP buffer NOT written (K3, sa2v_chunkpkt.h), the pending compact draw, 0x41C620 (its chain
 * issues DrawPrimitiveUP; the front end takes the pending draw and hands the backend the indexed form of the same strip: the same triangles), the epilogue.
 * Not reproduced (dead, as for 0x42E1E0 / 0x42E750): the stack cells below the frame that 0x41BCF0 / memmove would have written. 2 = verify: the compact form is
 * built, the drawer runs, its expansion is compared with the bytes the drawer wrote (nexp * 24), F0C and [E+8] (CPKSLOT line). */
int sa2v_cpk_slot = 1;   /* default on 2026-11-16: pt29 A/B Metal Knuckles AM +13.5 % fps / +13 % low1 (sig), stock AM 0 %, Metal Rouge DL +0.7 % / low1 +7 %; verify cf2-am 37415 ok 0 bad. run.cfg cpk_slot=0 = rollback */
unsigned sa2v_cpk_slot_cnt[12];   /* 0 calls, 1 compact, 2 chunk_merge pending, 3 refused, 4 verify ok, 5 verify bad bytes, 6 verify bad globals, 7 expanded (low 32), 8 unique (low 32), 9 refused small, 10 refused big */
#include "sa2v_chunkpkt.h"
#include "sa2v_rv2.h"          /* renderer v2: hook at 0x42D500 (rv2=) */
#include "sa2v_nce.h"          /* NCE: the native chunk engine (run.cfg nce=): 0x42D500 / 0x42CAD0 / 0x42E750 hooks */
#include "sa2v_ncx.h"
extern void (*sa2v_cnk_strip_hook)(void *state, void *memory, unsigned type, unsigned flags, int phase);
extern int sa2v_cpk_e750;
/* weak defaults (strong ones: sa2v_nce.c, sa2v_chunkpkt_hook.c, sa2v_vtxjob.c): the single-file difftest builds link this file alone; with nce off nothing below is reached */
__attribute__((weak)) int sa2v_nce_mode, sa2v_cpk_e750, sa2v_vj_clip, sa2v_nce_prof, sa2v_cpk_allow_small;
__attribute__((weak)) nce_ctx *sa2v_nce_top;
__attribute__((weak)) ncx_ctx *sa2v_ncx_top; __attribute__((weak)) int sa2v_ncx_mode;
__attribute__((weak)) int sa2v_ncx_begin(const uint8_t *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state) { (void)g; (void)model; (void)vlist; (void)varr; (void)state; return 0; }
#ifndef __arm__
uint64_t sa2v_f29_wc[4];   /* host sizing (ncx_f29): cycles / calls of the 0x42D500 bodies ncx_f29 may take, and of the ones it served */
#endif
__attribute__((weak)) int sa2v_ncx_f29; __attribute__((weak)) int sa2v_ncx_begin_f29(const uint8_t *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state) { (void)g; (void)model; (void)vlist; (void)varr; (void)state; return 0; }   /* ncx_f29 (sa2v_ncx.h) */
__attribute__((weak)) int sa2v_ncx_last_bad;
__attribute__((weak)) uint32_t sa2v_ncx_skip_vl, sa2v_ncx_skip_pl, sa2v_ncx_skip_pass;
#if !defined(__arm__) && !defined(__vita__)
/* host census (SA2V_SHD_CENSUS=1, 2026-12-05 animrp): the shadow-pass calls of 0x42D500 ([1A55798] != 0) per (model, ncx_shd outcome):
 * count and host cycles of the branch (walker 0x42CF30 + 0x41C070, or the NCX shadow pieces). Printed at exit as SHDC lines. */
#include <x86intrin.h>
#include <stdlib.h>
static int n2_shc_on; static uint32_t n2_shc_tot;
static void n2_shc_dump(void);
static struct { uint32_t model; int shd, gd; uint32_t n; uint64_t cyc; } n2_shc[256]; static unsigned n2_shc_n;
static void n2_shc_add(uint32_t model, int shd, int gd, uint64_t cyc) {
    unsigned i = 0; for (; i < n2_shc_n; i++) if (n2_shc[i].model == model && n2_shc[i].shd == shd && n2_shc[i].gd == gd) break;
    if (i == n2_shc_n) { if (n2_shc_n == 256u) return; n2_shc_n++; n2_shc[i].model = model; n2_shc[i].shd = shd; n2_shc[i].gd = gd; }
    n2_shc[i].n++; n2_shc[i].cyc += cyc;
    if (++n2_shc_tot % 2000u == 0) n2_shc_dump();   /* (the harness may _exit: the last block in the log is the total) */
}
__attribute__((constructor)) static void n2_shc_init(void) { n2_shc_on = getenv("SA2V_SHD_CENSUS") != NULL; }
static void n2_shc_dump(void) {
    fprintf(stderr, "SHDC block total %u\n", n2_shc_tot);
    for (unsigned i = 0; i < n2_shc_n; i++) fprintf(stderr, "SHDC model %08x shd %d gdraw %d calls %u cyc %llu\n", n2_shc[i].model, n2_shc[i].shd, n2_shc[i].gd, n2_shc[i].n, (unsigned long long)n2_shc[i].cyc);
}
#endif
__attribute__((weak)) int sa2v_ncx_shd; __attribute__((weak)) int sa2v_ncx_shd_begin(uint8_t *g, uint32_t model, uint32_t vlist, uint32_t varr, const void *state) { (void)g; (void)model; (void)vlist; (void)varr; (void)state; return 0; }
__attribute__((weak)) int sa2v_ncx_shd_gdraw(uint8_t *g) { (void)g; return 0; } __attribute__((weak)) void sa2v_ncx_shd_pre(uint8_t *g) { (void)g; }
__attribute__((weak)) void sa2v_ncx_shd_mid(uint8_t *g) { (void)g; } __attribute__((weak)) void sa2v_ncx_shd_end(uint8_t *g) { (void)g; }
__attribute__((weak)) unsigned sa2v_ncx_nstale; __attribute__((weak)) void sa2v_ncx_stale_call(uint8_t *g, uint32_t model, int kind) { (void)g; (void)model; (void)kind; }
__attribute__((weak)) void sa2v_ncx_end(void) {}
__attribute__((weak)) void sa2v_ncx_other_drawer(void) {}
__attribute__((weak)) int sa2v_ncx_40; __attribute__((weak)) int sa2v_ncx_k40_ok(void) { return 0; } __attribute__((weak)) int sa2v_d3d9_ncx_k40;   /* ncx_40 (sa2v_ncx.h) */
__attribute__((weak)) void sa2v_ncx_note(ncx_ctx *c, const uint8_t *g, const sa2v_cpk_in *in, const sa2v_cpk_draw *d, const sa2v_cpk_globals *gl) { (void)c; (void)g; (void)in; (void)d; (void)gl; }
__attribute__((weak)) int sa2v_ncx_match(ncx_ctx *c, const sa2v_cpk_in *in, sa2v_cpk_draw *d) { (void)c; (void)in; (void)d; return 0; }
__attribute__((weak)) void sa2v_ncx_served(ncx_ctx *c, int drawn, uint32_t why) { (void)c; (void)drawn; (void)why; }
__attribute__((weak)) void sa2v_ncx_k40_chain(const uint8_t *g, uint32_t w, uint32_t decl, int phase) { (void)g; (void)w; (void)decl; (void)phase; }
__attribute__((weak)) int sa2v_d3d9_ncx_draw_up(const void *cd, uint32_t decl_addr, int set_decl, const float *m12, int dry, uint32_t *why) { (void)cd; (void)decl_addr; (void)set_decl; (void)m12; (void)dry; *why = 0; return 0; }
#if !defined(__arm__) && !defined(__vita__)
__attribute__((weak)) uint64_t sa2v_nce_hostt[2 * NCE_NT];
#endif
__attribute__((weak)) int sa2v_nce_begin(const uint8_t *g, uint32_t model, int inel, uint32_t vlist, uint32_t varr) { (void)g; (void)model; (void)inel; (void)vlist; (void)varr; return 0; }
__attribute__((weak)) void sa2v_nce_end(int tok) { (void)tok; }
__attribute__((weak)) int sa2v_nce_leaf_dec(nce_ctx *c) { (void)c; return 0; }
__attribute__((weak)) int sa2v_nce_lv_begin(nce_ctx *c) { (void)c; return 0; }
__attribute__((weak)) int sa2v_nce_l730_dec(nce_ctx *c, uint32_t ebx) { (void)c; (void)ebx; return 0; }
__attribute__((weak)) void sa2v_nce_l730_done(nce_ctx *c, int ran) { (void)c; (void)ran; }
__attribute__((weak)) int sa2v_nce_lm_dec(nce_ctx *c, unsigned which, uint32_t eax, uint32_t arg, const uint32_t *r4) { (void)c; (void)which; (void)eax; (void)arg; (void)r4; return 0; }
__attribute__((weak)) int sa2v_nce_walk_ok(nce_ctx *c, uint32_t plist) { (void)c; (void)plist; return 0; }
__attribute__((weak)) void sa2v_nce_walk_note(int ev_ok, int st_ok) { (void)ev_ok; (void)st_ok; }
__attribute__((weak)) void sa2v_nce_lm_replay(uint8_t *g, unsigned which) { (void)g; (void)which; }
__attribute__((weak)) void sa2v_nce_lm_done(nce_ctx *c, unsigned which, const uint32_t *r4) { (void)c; (void)which; (void)r4; }
__attribute__((weak)) void sa2v_nce_lv_end(nce_ctx *c, unsigned which) { (void)c; (void)which; }
#define NCE_LEAF() (__builtin_expect(sa2v_nce_top != NULL, 0) && sa2v_nce_leaf_dec(sa2v_nce_top))   /* NCE leaf elision: skip this state leaf (sa2v_nce.c) */
__attribute__((weak)) void sa2v_nce_note_vp_flush(void) {}
__attribute__((weak)) int sa2v_d1_mode;
__attribute__((weak)) int sa2v_d1_begin(uint8_t *g, uint32_t model) { (void)g; (void)model; return 0; }
__attribute__((weak)) void sa2v_d1_end(uint8_t *g, int tok) { (void)g; (void)tok; }
__attribute__((weak)) int sa2v_rv2_begin(uint8_t *g, uint32_t model) { (void)g; (void)model; return 0; }
__attribute__((weak)) void sa2v_rv2_end(uint8_t *g, int tok) { (void)g; (void)tok; }
__attribute__((weak)) int sa2v_rv2_draw_pending(uint8_t *g) { (void)g; return 0; }
__attribute__((weak)) uint32_t sa2v_rv2_mx[4];
__attribute__((weak)) int sa2v_anim_replay;   /* anim replay class A (sa2v_animreplay.c): the walker of an NCX-served unflagged call as a learnt program */
__attribute__((weak)) int sa2v_ar_begin(void *state, uint8_t *g, uint32_t model, uint32_t esp, uint32_t *ecx, uint32_t *edx) { (void)state; (void)g; (void)model; (void)esp; (void)ecx; (void)edx; return 0; }
__attribute__((weak)) void sa2v_ar_end(void *state, uint8_t *g, int tok, uint32_t esp, uint32_t ecx, uint32_t edx) { (void)state; (void)g; (void)tok; (void)esp; (void)ecx; (void)edx; }
__attribute__((weak)) int sa2v_anim_replay_c;   /* anim replay class C (sa2v_animreplay_b.c): walks whose strips go to the other drawers (0x42F0B0 / 42F2B0 / 42F3C0 / 42E750 / 42E910) */
__attribute__((weak)) int sa2v_anim_replay_b;   /* anim replay class B (sa2v_animreplay_b.c): the walker of an unflagged call NCX does not serve, between its strip calls */
__attribute__((weak)) int sa2v_arb_begin(void *state, uint8_t *g, uint32_t model, uint32_t esp, uint32_t *ecx, uint32_t *edx) { (void)state; (void)g; (void)model; (void)esp; (void)ecx; (void)edx; return 0; }
__attribute__((weak)) void sa2v_arb_end(void *state, uint8_t *g, int tok, uint32_t ecx, uint32_t edx) { (void)state; (void)g; (void)tok; (void)ecx; (void)edx; }
void sa2v_dlo_rv2_calc(const uint8_t *g, uint32_t stacktop, uint32_t rs, uint32_t mp[16], uint32_t mpp[16]);
int sa2v_dlo_set(uint8_t *s, uint8_t *g, uint32_t rs, const uint32_t m[16]);
extern int sa2v_dl_obj;
__attribute__((weak)) void sa2v_nce_note_fallback_strip(void) {}
__attribute__((weak)) int sa2v_chunkpkt_mode_now(void) { return 0; }
extern int sa2v_cpk_build2(const uint8_t *, const sa2v_cpk_in *, uint32_t, sa2v_cpk_draw *, sa2v_cpk_globals *, int) __attribute__((weak));
extern void sa2v_cpk_expand(const sa2v_cpk_draw *, uint8_t *) __attribute__((weak));
extern void sa2v_chunkpkt_set_pending(const sa2v_cpk_draw *) __attribute__((weak));
extern int sa2v_chunkpkt_clear_pending(void) __attribute__((weak));   /* (weak: host difftests link this file without sa2v_chunkpkt.c; cpk_slot is then never taken) */
static void *s2b0_compact(void *state, void *memory, const int env) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    sa2v_cpk_slot_cnt[0]++;
    if (!env && (cm_defer_leaf || cm_v_cand || cm_cont)) { sa2v_cpk_slot_cnt[2]++; return NULL; }
    ncx_ctx *const xc = (sa2v_ncx_40 && sa2v_ncx_top && !sa2v_ncx_top->failed && sa2v_cpk_slot == 1) ? sa2v_ncx_top : NULL;   /* ncx_40 (sa2v_ncx.h): type-40h (0x42F2B0) and env-mapped 41h/42h (0x42F0B0) strips */
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    const uint32_t cw = rd32(g + E + 8), list = r.eax, skip = (cw >> 14) & 3u, fmt = rd32(g + 0x0174F7F0u);
    sa2v_cpk_in in = {0};
    in.list = list; in.nstrip = cw & 0x3FFFu; in.varr = rd32(g + E + 4); in.uv16 = 0;
    in.base = rd32(g + 0x01933EF8u); in.off = rd32(g + 0x01933F0Cu); in.kind = env ? 3u : 2u; in.skip = skip;
    extern int sa2v_shd_job __attribute__((weak));
    extern int sa2v_vj_has_pending(void) __attribute__((weak));
    const int vj_elig = (&sa2v_shd_job && sa2v_shd_job && sa2v_cpk_slot == 1 && (!xc || xc->mode == NCX_SERVE) && sa2v_vj_mode() == 1);
    const int vj_defer = vj_elig && (!&sa2v_vj_has_pending || sa2v_vj_has_pending());
    if (!vj_elig) VJ_SYNC();   /* (if vj_elig && !vj_defer, queue is already empty) */
    sa2v_cpk_draw d; sa2v_cpk_globals gl;
    if (xc || vj_elig) sa2v_cpk_allow_small = 1;   /* (NCX / 3D cpk_slot: small 3D strips are built too, never HUD) */
    const int why = sa2v_cpk_build2(g, &in, rd32(g + fmt + 0x24u), &d, &gl, vj_defer);
    if (xc || vj_elig) sa2v_cpk_allow_small = 0;
    if (why) { if (vj_defer) VJ_SYNC(); sa2v_cpk_slot_cnt[3]++; if (why == SA2V_CPK_R_SMALL) sa2v_cpk_slot_cnt[9]++; if (why == SA2V_CPK_R_BIG) sa2v_cpk_slot_cnt[10]++; return NULL; }   /* (s2b0_body: the engaged call leaves the engine) */
    int x_try = 0;
    if (__builtin_expect(xc != NULL, 0)) {   /* as the 0x42E750 hook: learn / verify note the strip, serve / verify match it against the entry */
        xc->remat = 0;
        if (xc->mode == NCX_LEARN || xc->mode == NCX_VERIFY) sa2v_ncx_note(xc, g, &in, &d, &gl);
        if (xc->mode != NCX_LEARN) x_try = sa2v_ncx_match(xc, &in, &d);
        const uint32_t w = rd32(g + 0x01A557C0u), decl = rd32(g + fmt + 0x1Cu);
        if (d.nexp <= 8u) {   /* served only when the front end will take it (checked dry first); every other case is the stock drawer (the compact path refuses small strips) */
            int go = 0; uint32_t xwhy = 0;
            if (x_try) {
                sa2v_d3d9_ncx_k40 = 1;
                const int ok = !g[0x01A5570Au] && w && decl && rd32(g + rd32(g + w) + 0x54u) == 0x867D60u && sa2v_d3d9_ncx_draw_up(&d, decl, 0, NCX_M12(xc), 1, &xwhy);
                sa2v_d3d9_ncx_k40 = 0;
                if (xc->mode == NCX_SERVE) { go = ok; if (!go) sa2v_ncx_served(xc, 0, xwhy); } else sa2v_ncx_served(xc, ok, xwhy);   /* (verify: the dry result) */
            }
            if (!go) { VJ_SYNC(); return s2b0_drawer(state, memory, env); }
        }
        if (xc->remat) { xc->remat = 0; VJ_SYNC(); sa2v_cpk_allow_small = 1; const int why_r = sa2v_cpk_build2(g, &in, rd32(g + fmt + 0x24u), &d, &gl, 0); sa2v_cpk_allow_small = 0; if (why_r) return s2b0_drawer(state, memory, env); }   /* (piece 2: its slots were just written late) */
    }
    if (vj_defer && !d.vtx && d.nvtx && !x_try) d.fill = sa2v_vj_gather24_fill(g, in.varr, d.nvtx, d.slot);
    sa2v_cpk_slot_cnt[7] += d.nexp; sa2v_cpk_slot_cnt[8] += d.nvtx;
    if (sa2v_cpk_slot == 2) {   /* verify: the drawer runs (and draws); its expansion is compared */
        static uint8_t ex[SA2V_CPK_MAXV * 24u];
        const sa2v_cpk_draw dv = d;   /* (the drawer's own 0x42E1E0-free path does not touch the cpk scratch) */
        sa2v_cpk_expand(&dv, ex);
        void *ret = s2b0_drawer(state, memory, env);
        const int bytes_ok = memcmp(ex, g + in.base + gl.f08, d.nexp * 24u) == 0;
        const int glob_ok = rd32(g + 0x01933F0Cu) == gl.f0c && rd32(g + E + 8) == 0;
        if (bytes_ok && glob_ok) sa2v_cpk_slot_cnt[4]++; else { if (!bytes_ok) sa2v_cpk_slot_cnt[5]++; if (!glob_ok) sa2v_cpk_slot_cnt[6]++; }
        return ret;
    }
    const uint32_t SELF = env ? 0x42F0B0U : 0x42F2B0U; MARK(SELF);
    const uint32_t D = env ? 0x200u : 0u;
    wr32(g + E - 4, r.ecx); wr32(g + E - 8, r.ebx); wr32(g + E - 0x0C, r.ebp);
    r.ebp = in.varr;
    wr32(g + E - 0x10, r.esi); r.esi = list;
    wr32(g + E - 0x14, r.edi); r.edi = skip;
    wr32(g + E + 8, cw & 0x3FFFu);
    r.eax = fmt;
    wr32(g + E - 0x18, r.esi); wr32(g + E - 4, r.esi);
    wr32(g + 0x0174F7E8u, r.eax);
    if (!g[0x01A5570Au]) r.eax = 0u;
    else gcall(s, g, &r, E - 0x18, 0x0042F2E4u - D, sub_41c790, 0x0041C790u);
    if (r.eax == 0) {   /* always (sa2v_cpk_build2 refuses a set display-list flag); kept as the guest's test */
        wr32(g + 0x01933F14u, gl.f14); wr32(g + 0x01933F00u, gl.f00); wr32(g + 0x01933F10u, gl.f10);
        wr32(g + 0x01933F04u, gl.f04); wr32(g + 0x01933EFCu, gl.efc); wr32(g + 0x01933F08u, gl.f08);
        wr32(g + 0x01933F0Cu, gl.f0c);
        wr32(g + E + 8, 0);
        int direct = 0, chk = 0;
        if (__builtin_expect(x_try, 0)) {   /* ncx_40: the strip from the static model-space block with the node matrix (and the composed texgen rows) in the shader; the guest chain's effects as nce_chain */
            const uint32_t w = rd32(g + 0x01A557C0u); uint32_t xwhy = 0; int xd = 0;
            if (!g[0x01A5570Au] && w && rd32(g + rd32(g + w) + 0x54u) == 0x867D60u) {
                const uint32_t decl = rd32(g + fmt + 0x1Cu), cached = g[w + 0x374u] && rd32(g + w + 0x60u) == decl;
                if (decl) {
                    sa2v_d3d9_ncx_k40 = 1;
                    xd = sa2v_d3d9_ncx_draw_up(&d, decl, !cached, NCX_M12(xc), xc->mode == NCX_VERIFY, &xwhy);
                    sa2v_d3d9_ncx_k40 = 0;
                    if (xd && xc->mode == NCX_SERVE) {
                        direct = 1;
                        wr32(g + w + 0x60u, decl); wr32(g + w + 0x64u, 0);
                        wr32(g + 0x01933EFCu, 0); wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F04u, 0); wr32(g + 0x01933F08u, 0); wr32(g + 0x01933F10u, 0); wr32(g + 0x01933F14u, 0);
                    }
                }
            }
            sa2v_ncx_served(xc, xd, xwhy);
#if !defined(__arm__) && !defined(__vita__)
            if (xd && xc->mode == NCX_VERIFY) { void sa2v_ncx_vsdump(const ncx_ctx *c, const sa2v_cpk_draw *d); sa2v_ncx_vsdump(xc, &d); }
#endif
            if (!direct) {   /* refused (or verify): the stock compact draw */
                d.gpu = 0; d.gbase = 0; d.gstart = 0;
                if (xc->remat) { xc->remat = 0; VJ_SYNC(); sa2v_cpk_globals gl2; sa2v_cpk_allow_small = 1; const int why_r = sa2v_cpk_build2(g, &in, rd32(g + fmt + 0x24u), &d, &gl2, 0); sa2v_cpk_allow_small = 0; if (why_r) { d.vtx = NULL; d.nvtx = 0; } }
                else if (vj_defer && !d.vtx && d.nvtx && !d.fill) d.fill = sa2v_vj_gather24_fill(g, in.varr, d.nvtx, d.slot);
                if (xc->mode == NCX_VERIFY && xd) { sa2v_ncx_k40_chain(g, w, rd32(g + fmt + 0x1Cu), 0); chk = 1; }   /* verify: the stock chain's guest effects against the replay */
            }
        }
        if (!direct) {
        sa2v_chunkpkt_set_pending(&d);
        sa2v_cpk_slot_cnt[1]++;
        r.ebx = (env ? 6u : 2u) + 2u * skip; r.edi = 0; r.eax = 24u; r.edx = fmt;
        r.ecx = rd32(g + E - 4);
        wr32(g + E - 0x18, r.ecx);
        gcall(s, g, &r, E - 0x18, 0x0042F3B5u - D, sub_41c620, 0x0041C620u);
        sa2v_chunkpkt_clear_pending();
        if (__builtin_expect(chk, 0)) sa2v_ncx_k40_chain(g, rd32(g + 0x01A557C0u), rd32(g + fmt + 0x1Cu), 1);
        } else sa2v_cpk_slot_cnt[1]++;
    }
    r.edi = rd32(g + E - 0x14); r.esi = rd32(g + E - 0x10); r.ebp = rd32(g + E - 0x0C); r.ebx = rd32(g + E - 8); r.ecx = rd32(g + E - 4);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    return memory;
}
static void *s2b0_body(void *state, void *memory, const int env) {
    if (sa2v_cpk_slot && sa2v_cpk_build2 && sa2v_chunkpkt_set_pending) { void *r = s2b0_compact(state, memory, env); if (r) return r; }
    VJ_SYNC();
    if (__builtin_expect(sa2v_ncx_top != NULL, 0) && !sa2v_ncx_top->failed) sa2v_ncx_other_drawer();   /* ncx_40: the stock drawer reads the slots: the engaged call leaves the engine */
    return s2b0_drawer(state, memory, env);
}
static void *s2b0_plain(void *state, uint32_t pc, void *memory) {
    if (!sa2v_chunk_strip) { VJ_SYNC(); return tsx_42f2b0(state, pc, memory); }
    (void)pc;
    return s2b0_body(state, memory, 0);
}
#if !defined(__arm__) && !defined(__vita__)
__attribute__((weak)) uint64_t (*sa2v_cfk_clock)(void); __attribute__((weak)) uint64_t sa2v_cfk_ns[8]; __attribute__((weak)) uint32_t sa2v_cfk_calls[8];   /* (strong: tools/costfps/census.c) */
#define CFK_T0() const uint64_t cfk_t0_ = sa2v_cfk_clock ? sa2v_cfk_clock() : 0
#define CFK_T1(i) do { if (cfk_t0_) { sa2v_cfk_ns[i] += sa2v_cfk_clock() - cfk_t0_; sa2v_cfk_calls[i]++; } } while (0)
#else
#define CFK_T0() do { } while (0)
#define CFK_T1(i) do { } while (0)
#endif
static void *s2b0_env(void *state, uint32_t pc, void *memory) {
    if (!sa2v_strip_env) { VJ_SYNC(); return tsx_42f0b0(state, pc, memory); }
    (void)pc;
    return s2b0_body(state, memory, 1);
}
void *sub_42f0b0(void *state, uint32_t pc, void *memory) { CFK_T0(); void *r = s2b0_env(state, pc, memory); CFK_T1(0); return r; }
void *sub_42f2b0(void *state, uint32_t pc, void *memory) { CFK_T0(); void *r = s2b0_plain(state, pc, memory); CFK_T1(3); return r; }
static void *s2b0_drawer(void *state, void *memory, const int env) {
    const uint32_t SELF = env ? 0x42F0B0U : 0x42F2B0U; MARK(SELF);
    const uint32_t D = env ? 0x200u : 0u;   /* return addresses: 0x42F0B0 = 0x42F2B0 - 200h */
    const int mode = env ? sa2v_strip_env : sa2v_chunk_strip;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    wr32(g + E - 4, r.ecx); wr32(g + E - 8, r.ebx); wr32(g + E - 0x0C, r.ebp);
    r.ebp = rd32(g + E + 4);
    wr32(g + E - 0x10, r.esi); r.esi = r.eax;
    r.eax = rd32(g + E + 8);
    wr32(g + E - 0x14, r.edi); r.edi = r.eax; r.eax &= 0x3FFFu;
    wr32(g + E + 8, r.eax);
    r.eax = rd32(g + 0x0174F7F0u);
    r.edi = (r.edi >> 14) & 3;
    wr32(g + E - 0x18, r.esi); wr32(g + E - 4, r.esi);
    wr32(g + 0x0174F7E8u, r.eax);
    if (!g[0x01A5570Au]) r.eax = 0u;
    else gcall(s, g, &r, E - 0x18, 0x0042F2E4u - D, sub_41c790, 0x0041C790u);
    if (r.eax == 0) {
        r.ebx = r.edi + r.edi + (env ? 6u : 2u);
        uint32_t left;
        do {
            r.edi = rd16s(g + r.esi); r.eax = r.edi;
            r.esi += 2;
            if (!env && cm_cont) { cm_cont = 0; if ((int32_t)r.eax < 0) r.eax = 0u - r.eax; }   /* chunk_merge: see 0x42E750 */
            gcall_strip(s, g, &r, E - 0x14, 0x0042F300u - D);
            if ((int32_t)r.edi < 0) r.edi = 0u - r.edi;
            s2b0_loop(g, &r, E, mode, env ? sa2v_strip_env_cnt : sa2v_chunk_strip_cnt);
            (env ? sa2v_strip_env_cnt : sa2v_chunk_strip_cnt)[5]++;
            const uint32_t f04 = rd32(g + 0x01933F04u);
            r.ecx = f04 ? f04 - 2 : 0;
            r.edx = rd32(g + 0x0174F7E8u);
            r.eax = rd32(g + r.edx + 0x24);
            if ((int32_t)r.ecx > 0) {
                r.ecx = rd32(g + 0x01933F10u);
                if (r.ecx) {
                    r.edx = rd32(g + 0x01933EF8u);
                    wr32(g + E - 0x18, r.eax);
                    r.ecx += r.edx; r.eax += r.ecx;
                    wr32(g + E - 0x1C, r.eax); wr32(g + E - 0x20, r.ecx);
                    if (S2B0_MUT != 4) gcall_mm(s, g, &r, E - 0x20, 0x0042F39Du - D);
                }
            }
            left = rd32(g + E + 8) - 1u;
            wr32(g + E + 8, left);
        } while (left != 0);
        if (!env) cm_vrecord(g);
        if (!env && cm_defer_leaf) cm_defer_leaf = 0;
        else {
        r.ecx = rd32(g + E - 4) + (S2B0_MUT == 3);
        wr32(g + E - 0x18, r.ecx);
        gcall(s, g, &r, E - 0x18, 0x0042F3B5u - D, sub_41c620, 0x0041C620u);
        }
    }
    r.edi = rd32(g + E - 0x14); r.esi = rd32(g + E - 0x10); r.ebp = rd32(g + E - 0x0C); r.ebx = rd32(g + E - 8); r.ecx = rd32(g + E - 4);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    return memory;
}
#endif
/* guest 0x0042D190, chunk vertex list walker (plain `ret`; returns EAX = 0). In: eax the vertex chunk list, [E+4]
 * the destination vertex array, [E+8] a flag passed on. Each chunk starts with a dword (type in bits 0-7, a byte in
 * bits 8-14, the chunk length in dwords in bits 16-31) and a dword (first index | count << 16); type FFh ends the
 * list. The walker builds {dst = [E+4] + first*20h, src = the chunk data, count} at E-0Ch and calls, with eax -> it:
 * type 29h 0x42E440(flag), 2Ch 0x42ED60(flag) with ebx = bits 8-14, 2Ah 0x42F4F0(flag) after [0x19346DC] |= 2,
 * 23h 0x42ECD0 with ebx = flag after [0x19346DC] |= 3; others are skipped. Registers out: EAX 0, ECX/EDX as the
 * guest leaves them, EBX/EBP/ESI/EDI restored from the frame. */
gfn sub_42e440, sub_42ed60, sub_42f4f0, sub_42ecd0;
void *sub_42d190(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42D190U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    gfn *f29 = sub_42e440, *f2c = sub_42ed60;
    if (n2_vj_def) { const sa2v_vj_hooks *vj = sa2v_vj_hooks_p; f29 = vj->xf29; f2c = vj->xf2c; }   /* (inline: 0x42D500's begin waited) */
    regs r; get_regs(s, &r);
    wr32(g + E - 0x10, r.ebp);
    r.ebp = rd32(g + E + 4);
    wr32(g + E - 0x14, r.esi);
    r.esi = r.eax;
    r.eax = rd32(g + r.esi);
    if ((r.eax & 0xFF) != 0xFF) {
        wr32(g + E - 0x18, r.ebx); wr32(g + E - 0x1C, r.edi);
        do {
            r.ebx = r.eax & 0x7FFFu;
            r.edi = r.eax >> 16;
            r.esi += 4;
            r.eax = rd32(g + r.esi);
            r.ecx = r.eax >> 16;
            r.edx = ((r.eax & 0xFFFFu) << 5) + r.ebp;
            r.esi += 4;
            r.eax = r.ebx & 0xFF;
            wr32(g + E - 4, r.ecx); wr32(g + E - 8, r.esi); wr32(g + E - 0x0C, r.edx);
            if (r.eax == 0x29) {
                r.eax = rd32(g + E + 8); wr32(g + E - 0x20, r.eax); r.eax = E - 0x0C;
                gcall(s, g, &r, E - 0x20, 0x0042D1F5u, f29, 0x0042E440u);
            } else if (r.eax == 0x2C) {
                r.ecx = rd32(g + E + 8); r.ebx = (r.ebx >> 8) & 0xFF; wr32(g + E - 0x20, r.ecx); r.eax = E - 0x0C;
                gcall(s, g, &r, E - 0x20, 0x0042D216u, f2c, 0x0042ED60u);
            } else if (r.eax == 0x2A) {
                r.edx = rd32(g + E + 8); wr32(g + 0x019346DCu, rd32(g + 0x019346DCu) | 2);
                wr32(g + E - 0x20, r.edx); r.eax = E - 0x0C;
                if (n2_vj_def) VJ_SYNC();
                gcall(s, g, &r, E - 0x20, 0x0042D235u, sub_42f4f0, 0x0042F4F0u);
            } else if (r.eax == 0x23) {
                r.ebx = rd32(g + E + 8); wr32(g + 0x019346DCu, rd32(g + 0x019346DCu) | 3); r.eax = E - 0x0C;
                extern int sa2v_vj_post_xf23(uint8_t *g, uint32_t dst, uint32_t src, int32_t n, int xform, int p24, const uint8_t *m) __attribute__((weak));
                if (n2_vj_def && &sa2v_vj_post_xf23 && sa2v_vj_post_xf23(g, r.edx, r.esi, (int32_t)r.ecx, r.ebx != 0, pc24(s), g + rd32(g + 0x01A557FCu))) {
                    const int32_t n_ = (int32_t)r.ecx;
                    r.eax = n_ > 0 ? rd32(g + r.esi + (uint32_t)n_ * 0x10u - 4u) : (E - 0x0Cu);
                    r.ecx = r.esi + (n_ > 0 ? (uint32_t)n_ * 0x10u : 0u);
                    r.edx = r.edx + (n_ > 0 ? (uint32_t)n_ * 0x20u : 0u);
                } else {
                    if (n2_vj_def) VJ_SYNC();
                    gcall(s, g, &r, E - 0x1C, 0x0042D253u, sub_42ecd0, 0x0042ECD0u);
                }
            }
            r.esi = r.esi + 4 * r.edi - 4;
            r.eax = rd32(g + r.esi);
        } while ((r.eax & 0xFF) != 0xFF);
        r.edi = rd32(g + E - 0x1C); r.ebx = rd32(g + E - 0x18);
    }
    r.esi = rd32(g + E - 0x14); r.eax = 0; r.ebp = rd32(g + E - 0x10);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls2[2]);
    return memory;
}
/* NCE (sa2v_nce.h): the vertex pass a served call skipped, run once, now: the stock call 0x42D190(list, [0x25EFE48], copy mode) exactly as 0x42D500's flagged path
 * makes it. esp_free = a stack address below every live frame of the caller; the caller's registers are put back (eax / ecx / edx are free at a call). */
void sa2v_nce_vp_flush(void *state, void *memory, uint32_t esp_free) {
    nce_ctx *c = sa2v_nce_top;
    if (!c || !c->vp_pending) return;
    NCE_T0();
    c->vp_pending = 0;
    sa2v_nce_note_vp_flush();
    VJ_SYNC();
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    regs r, sv; get_regs(s, &sv); r = sv;
    const uint32_t SELF = 0x42D500U; MARK(SELF);
    r.eax = c->vlist;
    wr32(g + esp_free - 4, 0); wr32(g + esp_free - 8, c->varr);
    gcall(s, g, &r, esp_free - 8, 0x0042D59Eu, sub_42d190, 0x0042D190u);
    put_regs(s, &sv);
    NCE_T1(35);
}

/* guest 0x0042DDF0, keyframed vector (cdecl, plain `ret`). In: [E+4] keys (stride 10h: uint32 frame, 3 floats),
 * [E+8] key count, [E+0Ch] float time, [E+10h] the output vector. Calls 0x42C2C0(count, time, &lo, &hi, &f) with
 * esi = keys, edi = 10h (the pointers are frame cells E-0Ch, E-8, E-4), then out[k] = (hi[k] - lo[k]) * f + lo[k]
 * for the three floats (x87 precision: PC24 float, PC53 double rounded at each store). Registers out: EAX = lo,
 * ECX = hi, EDX = out; ESI/EDI restored. */
void *sub_42ddf0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42DDF0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    const uint32_t tb = x87_quiet(rd32(g + E + 0x0C));
    wr32(g + E - 0x10, r.esi);
    r.esi = rd32(g + E + 4);
    wr32(g + E - 0x14, r.edi);
    wr32(g + E - 0x18, E - 4);
    r.eax = rd32(g + E + 8);
    r.ecx = E - 8; wr32(g + E - 0x1C, r.ecx);
    r.edx = E - 0x0C; wr32(g + E - 0x20, r.edx);
    wr32(g + E - 0x24, tb);
    wr32(g + E - 0x28, r.eax);
    r.edi = 0x10;
    gcall(s, g, &r, E - 0x28, 0x0042DE1Fu, sub_42c2c0, 0x0042C2C0u);
    r.eax = rd32(g + E - 0x0C); r.ecx = rd32(g + E - 8);
    r.edx = rd32(g + E + 0x10);
    const u8 *lo = g + r.eax, *hi = g + r.ecx;
    u8 *o = g + r.edx;
    const float f = ldf(g + E - 4);
    if (pc24(s)) {
        stf(o, mul24(ldf(hi + 4) - ldf(lo + 4), f) + ldf(lo + 4));
        stf(o + 4, mul24(ldf(hi + 8) - ldf(lo + 8), f) + ldf(lo + 8));
        stf(o + 8, mul24(ldf(hi + 12) - ldf(lo + 12), f) + ldf(lo + 12));
    } else {
        stf(o, (float)(((double)ldf(hi + 4) - ldf(lo + 4)) * f + ldf(lo + 4)));
        stf(o + 4, (float)(((double)ldf(hi + 8) - ldf(lo + 8)) * f + ldf(lo + 8)));
        stf(o + 8, (float)(((double)ldf(hi + 12) - ldf(lo + 12)) * f + ldf(lo + 12)));
    }
    r.edi = rd32(g + E - 0x14); r.esi = rd32(g + E - 0x10);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls2[3]);
    return memory;
}

/* ---- batch 3 ---- */
uint32_t sa2v_native_ninja2_calls3[2];
gfn sub_7a7e65, sub_41be30;

/* guest 0x0041C790, chunk display-list cache (cdecl, one argument, plain `ret`). If the byte [0x1A5570A] is 0:
 * EAX = 0, nothing else. Otherwise the argument's value (a strip list pointer) is looked up in the std::map at
 * 0x1AF1860 (the guest calls 0x421240, a lower_bound over the red-black tree: node left 0, right 8, key 0Ch, the nil
 * flag byte 31h; [map+18h] the head; [map] the container proxy; that call is done inline here, frame and all).
 * Not found: EAX = 0 (ECX = E-8, EDX = the proxy, as 0x421240 leaves them). Found: for every node of the
 * std::list at [node+24h] (next at 0, data at 8) 0x41BE30(&data, 1) is called; then [node+2Ch] = [0x1A5578C]
 * (the frame counter), EAX = 1, ECX = that value. MSVC checked-iterator tests call 0x7A7E65 (invalid parameter)
 * on failure, exactly where the guest does, with the guest's registers. EBX/EBP/ESI/EDI restored from the frame. */
uint32_t sa2v_native_ninja2_calls5[12];
/* guest 0x00421240's body (std::map<uint32_t, ...>::lower_bound + find, MSVC checked iterators): edi = the map, `ret 8`
 * with ([E2+4] = &result pair, [E2+8] = &key); E2 = ESP at its entry (return address at [E2]). Writes its frame
 * (saved EBX/EBP/ESI, the iterator pair) and the 2-dword result {proxy, node or head}; registers as the guest leaves
 * them (EAX = ECX = &result, EDX = proxy, EBX/EBP/ESI restored, EDI unchanged); ESP is the caller's business. */
static void lb421240(u8 *s, u8 *g, regs *r, uint32_t E2, uint32_t SELF) {
    r->ecx = rd32(g + r->edi + 0x18);
    r->eax = rd32(g + r->ecx + 4);
    wr32(g + E2 - 0x1C, r->ebx); wr32(g + E2 - 0x20, r->ebp);
    r->ebp = rd32(g + E2 + 8);
    wr32(g + E2 - 0x24, r->esi);
    r->esi = r->ecx;
    if (g[r->eax + 0x31] == 0) {
        r->ecx = rd32(g + r->ebp);
        do {
            if (rd32(g + r->eax + 0x0C) >= r->ecx) { r->esi = r->eax; r->eax = rd32(g + r->eax); }
            else r->eax = rd32(g + r->eax + 8);
        } while (g[r->eax + 0x31] == 0);
    }
    r->eax = rd32(g + r->edi);
    r->ebx = rd32(g + r->edi + 0x18);
    wr32(g + E2 - 0x10, r->esi); wr32(g + E2 - 0x14, r->eax);
    if (r->eax == 0) gcall(s, g, r, E2 - 0x24, 0x0042128Eu, sub_7a7e65, 0x007A7E65u);
    uint32_t pr = E2 - 0x14;
    if (r->esi == r->ebx || rd32(g + r->ebp) < rd32(g + r->esi + 0x0C)) {
        r->ecx = rd32(g + r->edi + 0x18); r->edx = rd32(g + r->edi);
        wr32(g + E2 - 8, r->ecx); wr32(g + E2 - 0x0C, r->edx);
        pr = E2 - 0x0C;
    }
    r->edx = rd32(g + pr);
    r->ecx = rd32(g + E2 + 4);
    r->eax = rd32(g + pr + 4);
    r->esi = rd32(g + E2 - 0x24); r->ebp = rd32(g + E2 - 0x20);
    wr32(g + r->ecx + 4, r->eax); wr32(g + r->ecx, r->edx);
    r->eax = r->ecx;
    r->ebx = rd32(g + E2 - 0x1C);

}
static void *cache_draw(void *state, void *memory, const uint32_t SELF, const uint32_t flag, const uint32_t map) {
    MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    wr32(g + E - 0x0C, r.ebx); wr32(g + E - 0x10, r.ebp); wr32(g + E - 0x14, r.esi); wr32(g + E - 0x18, r.edi);
    if (g[flag] == 0) { r.eax = 0; goto out; }
    /* push &arg; push &result (E-8); edi = map; call 0x421240 (stdcall, ret 8) */
    r.eax = E + 4; wr32(g + E - 0x1C, r.eax);
    r.ecx = E - 8; wr32(g + E - 0x20, r.ecx);
    r.edi = map;
    wr32(g + E - 0x24, (SELF + (0x0041C7B8u - 0x0041C790u)));
    lb421240(s, g, &r, E - 0x24, SELF);
    r.esi = rd32(g + E - 8);
    r.edi = rd32(g + (map + 0x18));
    if (r.esi == 0 || r.esi != rd32(g + map)) gcall(s, g, &r, E - 0x18, (SELF + (0x0041C7D3u - 0x0041C790u)), sub_7a7e65, 0x007A7E65u);
    r.ebp = rd32(g + E - 4);
    if (r.ebp == r.edi) { r.eax = 0; goto out; }
#define DEREF(ret) do { if (r.esi == 0) { gcall(s, g, &r, E - 0x18, (ret), sub_7a7e65, 0x007A7E65u); r.eax = 0; } \
                        else r.eax = rd32(g + r.esi); } while (0)
    DEREF((SELF + (0x0041C7E8u - 0x0041C790u)));
    if (r.ebp == rd32(g + r.eax + 0x18)) gcall(s, g, &r, E - 0x18, (SELF + (0x0041C7F4u - 0x0041C790u)), sub_7a7e65, 0x007A7E65u);
    r.edx = rd32(g + r.ebp + 0x24);
    r.ebx = rd32(g + r.edx);
    r.esi = rd32(g + r.ebp + 0x10);
    for (;;) {
        r.edi = rd32(g + r.ebp + 0x24);
        r.eax = rd32(g + r.ebp + 0x10);
        if (r.esi == 0 || r.esi != r.eax) gcall(s, g, &r, E - 0x18, (SELF + (0x0041C813u - 0x0041C790u)), sub_7a7e65, 0x007A7E65u);
        if (r.ebx == r.edi) break;
        DEREF((SELF + (0x0041C820u - 0x0041C790u)));
        if (r.ebx == rd32(g + r.eax + 0x14)) gcall(s, g, &r, E - 0x18, (SELF + (0x0041C82Cu - 0x0041C790u)), sub_7a7e65, 0x007A7E65u);
        r.eax = r.ebx + 8;
        wr32(g + E - 0x1C, 1); wr32(g + E - 0x20, r.eax);
        gcall(s, g, &r, E - 0x20, (SELF + (0x0041C837u - 0x0041C790u)), sub_41be30, 0x0041BE30u);
        DEREF((SELF + (0x0041C843u - 0x0041C790u)));
        if (r.ebx == rd32(g + r.eax + 0x14)) gcall(s, g, &r, E - 0x18, (SELF + (0x0041C84Fu - 0x0041C790u)), sub_7a7e65, 0x007A7E65u);
        r.ebx = rd32(g + r.ebx);
    }
#undef DEREF
    r.eax = rd32(g + E - 8);
    if (r.eax == 0) { gcall(s, g, &r, E - 0x18, (SELF + (0x0041C86Cu - 0x0041C790u)), sub_7a7e65, 0x007A7E65u); r.eax = 0; }
    else r.eax = rd32(g + r.eax);
    if (r.ebp == rd32(g + r.eax + 0x18)) gcall(s, g, &r, E - 0x18, (SELF + (0x0041C878u - 0x0041C790u)), sub_7a7e65, 0x007A7E65u);
    r.ecx = rd32(g + 0x01A5578Cu);
    wr32(g + r.ebp + 0x2C, r.ecx);
    r.eax = 1;
out:
    r.edi = rd32(g + E - 0x18); r.esi = rd32(g + E - 0x14); r.ebp = rd32(g + E - 0x10); r.ebx = rd32(g + E - 0x0C);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    return memory;
}
void *sub_41c790(void *state, uint32_t pc, void *memory) {
    (void)pc;
    NCOUNT(sa2v_native_ninja2_calls3[0]);
    return cache_draw(state, memory, 0x41C790U, 0x01A5570Au, 0x01AF1860u);
}
/* guest 0x0041C8A0: the same code as 0x41C790 for the second cache (flag byte 0x93BEB3, map 0x1AF10C4) */
void *sub_41c8a0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    NCOUNT(sa2v_native_ninja2_calls5[0]);
    return cache_draw(state, memory, 0x41C8A0U, 0x0093BEB3u, 0x01AF10C4u);
}
/* guest 0x00421240 standalone (see lb421240): stdcall, `ret 8` */
void *sub_421240(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x421240U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    lb421240(s, g, &r, E, SELF);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 12);
    NCOUNT(sa2v_native_ninja2_calls5[1]);
    return memory;
}

/* guest 0x0042D500, chunk model draw (cdecl, one argument: the model {vertex chunk list, polygon chunk list};
 * plain `ret`, returns EAX = 0; EBP frame with the stack aligned to 8). Steps, each exactly as the guest:
 * flag = [0x1A55844], cleared if 0x41C740(model) returns nonzero; push the current matrix (12 dwords copied from
 * [0x1A557FC] to +30h and the pointer advanced, if that stays <= [0x2670588]); vertex list: 0x42D270(ebx = [0x25EFE48],
 * eax = !flag, ecx = list) when [0x1A55798] != 0, else 0x42D190(eax = list; [0x25EFE48], !flag); pop the matrix
 * (pointer -30h if >= [0x267053C]); with the flag: 16 dwords from [0x1A557BC]+328h to the frame, 0x426BA0,
 * 0x426BF0, 0x424350(edx) (stdcall); polygon list: [0x174F7E8] = [0x174F7EC], 0x42CF30(list, [0x25EFE48]),
 * 0x41C070 when [0x1A55798] != 0, else 0x42CAD0(list, [0x25EFE48]); with the flag: 0x426BF0, 0x424350([0x1A557BC]).
 * Registers out: EAX 0, ECX/EDX as the guest leaves them, EBX/ESI/EDI/EBP restored from the frame. */
gfn sub_41c740, sub_42d270, sub_426ba0, sub_426bf0, sub_424350, sub_42cf30, sub_41c070, sub_42cad0;
__attribute__((weak)) void (*sa2v_chain_prof)(int stage);   /* strong in sa2v_bfly.c (bfly_prof=2): stage marks of one sampled chunk draw: 2 = 0x42D500 entered, 3 = polygon list begins, 4 = polygon list done, 5 = 0x42D500 leaves */
#define CHP(n) do { if (__builtin_expect(sa2v_chain_prof != NULL, 0)) sa2v_chain_prof(n); } while (0)
__attribute__((weak)) int sa2v_rpk_novj;   /* strong in sa2v_rpk.c: 1 while a representative is being recorded: this call's vertex work runs inline, so the UP bytes are final when the draw is recorded (Vita m110: deferred vertex jobs filled them after the recorder's copy, 8 wrong geometries in the first group) */
__attribute__((weak)) int (*sa2v_rpk_cap)(const uint8_t *g, uint32_t model);   /* strong in sa2v_rpk.c: set by a group's capture code around one instance's stock call chain (weak here: builds without the packet layer link) */
/* sa2v_wssky.c: the opening event's backdrop poster models are widened here (only while its 0x780870 wrapper is active) */
extern int sa2v_ws_sky_active;
void sa2v_ws_sky_chunk(uint8_t *g, uint32_t model, int enter);
static void *n2_42d500_body(void *state, uint32_t pc, void *memory);
#ifndef __arm__
volatile uint32_t sa2v_gc_model;   /* chao-draw: HOST ONLY (tools/profile/prof_glue.c SA2V_GEOM_TRACE): the model of the 0x42D500 call in flight */
#endif
void *sub_42d500(void *state, uint32_t pc, void *memory) {
    CHP(6);   /* the function entry, registers and stack as the caller left them */
    if (!sa2v_ws_sky_active) {
#ifndef __arm__
        const uint32_t pm = sa2v_gc_model; sa2v_gc_model = rd32((u8 *)memory + rd32((u8 *)state + N_ESP) + 4);
        void *r = n2_42d500_body(state, pc, memory);
        sa2v_gc_model = pm;
        return r;
#else
        return n2_42d500_body(state, pc, memory);
#endif
    }
    uint8_t *g = (uint8_t *)memory;
    const uint32_t model = rd32(g + rd32((u8 *)state + N_ESP) + 4);
    sa2v_ws_sky_chunk(g, model, 1);
    void *r = n2_42d500_body(state, pc, memory);
    sa2v_ws_sky_chunk(g, model, 0);
    return r;
}
/* ncx_vw (run.cfg, 0/1 live, 2 verify): guest 0x0042D270, the display-list-mode vertex walker (eax = the transform flag, ecx = the vertex list, [E+4] = the vertex array; plain `ret`), as a native
 * dispatch loop: the translated function is 60 instructions around four kernels that are native already (0x42E520 positions, 0x42EF90 weighted positions, 0x42F5F0, 0x42ECD0). Statements, frame cells
 * (E-10h ebx, E-14h esi, E-18h ebp, E-1Ch edi, the chunk record {slot pointer, data, count} at E-0Ch / E-8 / E-4, the pushed flag at E-20h for 2Ch) and the registers at every call are the guest's.
 * ncx_vw=2 (vw_verify): the slots the list writes, [19346DC], the registers and the frame are saved, the translated function runs, its results are kept aside, everything is put back, the twin runs,
 * and the two results are compared (NCXW2 line: calls ok / bad). */
#include <stdlib.h>   /* (vw_verify's two scratch buffers, allocated on first use: verify mode only) */
gfn sub_42e520, sub_42ef90, sub_42f5f0;
static void *n2_42d270_tw(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42D270U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    wr32(g + E - 0x10, r.ebx); wr32(g + E - 0x14, r.esi);
    r.esi = r.ecx; r.ebx = r.eax;
    r.eax = rd32(g + r.esi);
    if ((r.eax & 0xFF) != 0xFF) {
        wr32(g + E - 0x18, r.ebp); wr32(g + E - 0x1C, r.edi);
        do {
            r.edi = r.eax;
            r.eax >>= 16;
            r.esi += 4;
            r.ebp = r.eax;
            r.eax = rd32(g + r.esi);
            r.edx = r.eax & 0xFFFFu;
            r.edi &= 0x7FFFu;
            r.ecx = r.eax;
            r.edx = (r.edx << 5) + rd32(g + E + 4);
            r.eax = r.edi;
            r.esi += 4;
            r.ecx >>= 16;
            r.eax &= 0xFF;
            wr32(g + E - 4, r.ecx - (uint32_t)(sa2v_ncx_vw_mut && r.ecx > 1u)); wr32(g + E - 8, r.esi); wr32(g + E - 0x0C, r.edx);
            if (r.eax == 0x29) {
                r.eax = E - 0x0C;
                { NCE_T0(); gcall(s, g, &r, E - 0x1C, 0x0042D2D0u, sub_42e520, 0x0042E520u); NCE_T1(74); }
            } else if (r.eax == 0x2C) {
                r.edi = (uint32_t)((int32_t)r.edi >> 8);
                wr32(g + E - 0x20, r.ebx);
                r.edi &= 0xFF;
                r.eax = E - 0x0C;
                { NCE_T0(); gcall(s, g, &r, E - 0x20, 0x0042D2EAu, sub_42ef90, 0x0042EF90u); NCE_T1(73); }
            } else if (r.eax == 0x2A) {
                wr32(g + 0x019346DCu, rd32(g + 0x019346DCu) | 2);
                r.eax = E - 0x0C;
                gcall(s, g, &r, E - 0x1C, 0x0042D304u, sub_42f5f0, 0x0042F5F0u);
            } else if (r.eax == 0x23) {
                wr32(g + 0x019346DCu, rd32(g + 0x019346DCu) | 3);
                r.eax = E - 0x0C;
                gcall(s, g, &r, E - 0x1C, 0x0042D31Bu, sub_42ecd0, 0x0042ECD0u);
            }
            r.eax = rd32(g + r.esi + 4 * r.ebp - 4);
            r.esi = r.esi + 4 * r.ebp - 4;
        } while ((r.eax & 0xFF) != 0xFF);
        r.edi = rd32(g + E - 0x1C); r.ebp = rd32(g + E - 0x18);
    }
    r.esi = rd32(g + E - 0x14); r.eax = 0; r.ebx = rd32(g + E - 0x10);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    return memory;
}
uint32_t sa2v_ncx_vw_st[4];   /* verify: calls ok, bad, skipped (bounds unknown / too large); twin calls */
int sa2v_ncx_vw_mut;          /* host mutant (SA2V_NCX_VW_MUT=1): the twin passes a wrong count to the kernel */
static int vw_bounds(const u8 *g, uint32_t p, uint32_t *lo_, uint32_t *hi_) {
    uint32_t lo = 0xFFFFFFFFu, hi = 0;
    for (unsigned n = 0; ; n++) {
        if (n >= 64u) return 0;
        const uint32_t w = rd32(g + p), t = w & 0xFFu;
        if (t == 0xFFu) break;
        const uint32_t w2 = rd32(g + p + 4), first = w2 & 0xFFFFu, cnt = w2 >> 16, size = w >> 16;
        if (t == 0x2Cu) { if (size != 1u + 7u * cnt) return 0; for (uint32_t i = 0; i < cnt; i++) { const uint32_t sl = first + (rd32(g + p + 8 + i * 0x1Cu + 0x18u) & 0xFFFFu); if (sl < lo) lo = sl; if (sl + 1u > hi) hi = sl + 1u; } }
        else if (t == 0x29u || t == 0x23u || t == 0x2Au) { if (first < lo) lo = first; if (first + cnt > hi) hi = first + cnt; }
        else return 0;
        p += 4u + 4u * size;
    }
    if (hi <= lo) { lo = 0; hi = 0; }
    *lo_ = lo; *hi_ = hi;
    return hi - lo <= 4096u;
}
static void vw_verify(u8 *s, u8 *g, regs *r, uint32_t esp) {
    static u8 *sv, *ra; if (!sv) { sv = malloc(4096u * 0x20u); ra = malloc(4096u * 0x20u); }
    uint32_t lo = 0, hi = 0;
    const uint32_t SELF = 0x42D500U, varr = rd32(g + esp);
    if (!sv || !ra || !vw_bounds(g, r->ecx, &lo, &hi)) { sa2v_ncx_vw_st[2]++; gcall(s, g, r, esp, 0x0042D587u, sub_42d270, 0x0042D270u); return; }
    const uint32_t nb = (hi - lo) * 0x20u, base = varr + lo * 0x20u, f0 = rd32(g + 0x019346DCu);
    const regs r0 = *r; u8 fr0[0x40], frA[0x40];
    memcpy(sv, g + base, nb); memcpy(fr0, g + esp - 0x40, 0x40);
    gcall(s, g, r, esp, 0x0042D587u, sub_42d270, 0x0042D270u);
    const regs rA = *r; const uint32_t fA = rd32(g + 0x019346DCu);
    memcpy(ra, g + base, nb); memcpy(frA, g + esp - 0x40, 0x40);
    memcpy(g + base, sv, nb); memcpy(g + esp - 0x40, fr0, 0x40); wr32(g + 0x019346DCu, f0); *r = r0;
    gcall(s, g, r, esp, 0x0042D587u, n2_42d270_tw, 0x0042D270u);
    const int ok = !memcmp(ra, g + base, nb) && !memcmp(frA + 0x18, g + esp - 0x28, 0x28) && fA == rd32(g + 0x019346DCu) && !memcmp(&rA, r, sizeof rA);   /* (the frame: E-24h .. E, E = esp - 4: the walker's own cells and the return slots) */
    sa2v_ncx_vw_st[ok ? 0 : 1]++;
}
/* rv2f (sa2v_bfly.c): the gates of the flagged NCE-served path of n2_42d500_body that do not depend on the call (inel bit 4, NCX nesting, profiling hooks) */
int sa2v_n2_rv2f_ok(void) {
#if !defined(__arm__) && !defined(__vita__)
    if (sa2v_rv2_ecen | sa2v_rv2_mut) return 0;
#endif
    return sa2v_ncx_top == NULL && sa2v_vj_clip != 1 && sa2v_cpk_e750 == 1 && !sa2v_ws_sky_active && (sa2v_chunkpkt_mode_now() & CPK_ON) && !sa2v_nce_prof && sa2v_rpk_cap == NULL;
}
/* rv1214x: exact fast path for shadow-pass plists that store a chunk-4 cache pointer or end with 0xFF without drawing strips.
 * Prevents NCXG sg_bad[0] pollution, eliminates sa2v_cpk_sync() Core 0 stalls, and skips translated sub_42cf30 + sub_41c070. */
static inline int n2_shd_plist_nodraw(u8 *g, uint32_t plist, int apply) {
    if (rd32(g + 0x01933F04u) != 0u) return 0;
    uint32_t p = plist;
    for (unsigned n = 0; n < 32u; n++) {
        if (p < 0x00400000u || p >= 0x0C000000u) return 0;
        const uint32_t hdr = rd16z(g + p), t = hdr & 0xFFu;
        if (t == 0xFFu) {
            if (apply) wr32(g + 0x01A55840u, 0u);
            return 1;
        }
        p += 2u;
        if (t < 8u) {
            if (t == 4u) {
                if (apply) {
                    wr32(g + 0x01A55840u, 0u);
                    wr32(g + 0x025F0108u, rd32(g + 0x025F0108u) + 1u);
                    wr32(g + 0x02670340u + 4u * (hdr >> 8), p);
                }
                return 1;
            }
            if (t == 5u) return 0;
        } else if (t < 0x10u) {
            p += 2u;
        } else if (t < 0x40u) {
            const int32_t sz = rd16s(g + p);
            if (sz < 0) return 0;
            p += 2u + 2u * (uint32_t)sz;
        } else {
            return 0;
        }
    }
    return 0;
}
/* Wave 26: direct C shadow vertex-list post (0x42D270 for 0x29/0x2C chunks straight to Core 1 vtxjob).
 * Skips get_regs/put_regs, double gcall(n2_42d270_tw -> sub_42ef90/e520), dead Core 0 last-vertex calc_f+mul24, and per-bone atomic publish! */
static inline int n2_42d270_shd_direct(u8 *s, u8 *g, uint32_t vl0, uint32_t varr) {
    extern int sa2v_shd_job __attribute__((weak));
    extern int sa2v_vj_raw_fast __attribute__((weak));
    extern int sa2v_vj_post_ef90(uint8_t *, uint32_t, uint32_t, int32_t, uint32_t, int, const uint8_t *) __attribute__((weak));
    extern int sa2v_vj_post_e520(uint8_t *, uint32_t, uint32_t, int32_t, int, const uint8_t *) __attribute__((weak));
    if (__builtin_expect(!(&sa2v_shd_job && sa2v_shd_job && sa2v_ncx_vw == 1 && &sa2v_vj_raw_fast && sa2v_vj_raw_fast == 1 &&
        &sa2v_vj_post_ef90 && &sa2v_vj_post_e520), 0)) return 0;
    /* Wave 34B: 1-chunk single-pass fast path (95%+ of skeletal bones have 1 chunk followed by 0xFF) */
    const uint32_t w0 = rd32(g + vl0), t0 = w0 & 0xFFu;
    if (__builtin_expect(t0 == 0xFFu, 0)) return 1;
    const uint32_t sz0 = w0 >> 16;
    if (__builtin_expect(g[vl0 + 4u + 4u * sz0] == 0xFFu, 1)) {
        const uint32_t w2 = rd32(g + vl0 + 4u), cnt = w2 >> 16;
        if (cnt > 0u && cnt < 4096u) {
            const uint32_t dst = varr + ((w2 & 0xFFFFu) << 5), src = vl0 + 8u;
            const u8 *m = g + rd32(g + 0x01A557FCu);
            if (t0 == 0x29u) return sa2v_vj_post_e520(g, dst, src, (int32_t)cnt, pc24(s), m);
            if (t0 == 0x2Cu) {
                const uint32_t mode = ((w0 & 0x7FFFu) >> 8) & 0xFFu;
                if (mode <= 2u) return sa2v_vj_post_ef90(g, dst, src, (int32_t)cnt, mode, pc24(s), m);
            }
        }
        return 0;
    }
    /* Multi-chunk pre-validate so we never partially post before a fallback */
    uint32_t p = vl0;
    for (unsigned nc = 0; ; nc++) {
        if (nc >= 32u) return 0;
        const uint32_t w = rd32(g + p), t = w & 0xFFu;
        if (t == 0xFFu) break;
        const uint32_t w2 = rd32(g + p + 4u), cnt = w2 >> 16, sz = w >> 16;
        if (cnt == 0u || cnt >= 4096u) return 0;
        if (t == 0x29u) {
        } else if (t == 0x2Cu) {
            const uint32_t mode = ((w & 0x7FFFu) >> 8) & 0xFFu;
            if (mode > 2u) return 0;
        } else {
            return 0;
        }
        p += 4u + 4u * sz;
    }
    const u8 *m = g + rd32(g + 0x01A557FCu);
    const int p24 = pc24(s);
    p = vl0;
    for (;;) {
        const uint32_t w = rd32(g + p), t = w & 0xFFu;
        if (t == 0xFFu) break;
        const uint32_t w2 = rd32(g + p + 4u), dst = varr + ((w2 & 0xFFFFu) << 5), cnt = w2 >> 16, sz = w >> 16;
        const uint32_t src = p + 8u;
        if (t == 0x29u) {
            if (!sa2v_vj_post_e520(g, dst, src, (int32_t)cnt, p24, m)) return 0;
        } else {
            const uint32_t mode = ((w & 0x7FFFu) >> 8) & 0xFFu;
            if (!sa2v_vj_post_ef90(g, dst, src, (int32_t)cnt, mode, p24, m)) return 0;
        }
        p += 4u + 4u * sz;
    }
    return 1;
}
/* Wave 28: direct C main-pass vertex-list post (0x42D190 for 0x29/0x2C chunks straight to Core 1 vtxjob).
 * Skips get_regs/put_regs, double gcall(sub_42d190 -> vj_xf29/vj_xf2c), dead Core 0 e2c() math, and vj->begin/end! */
static inline int n2_42d190_direct(u8 *s, u8 *g, uint32_t vl0, uint32_t varr) {
    extern int sa2v_vj_post_xf29(uint8_t *, uint32_t, uint32_t, int32_t, int, const uint8_t *) __attribute__((weak));
    extern int sa2v_vj_post_xf2c(uint8_t *, uint32_t, uint32_t, int32_t, uint32_t, int, const uint8_t *) __attribute__((weak));
    extern int sa2v_vj_raw_fast __attribute__((weak));
    extern int sa2v_vtx_garden_inline __attribute__((weak));
    extern int sa2v_chunkdraw_mode __attribute__((weak));
    int cpk_m = sa2v_chunkpkt_mode;
    if (&sa2v_chunkdraw_mode && (sa2v_chunkdraw_mode & (int)CDW_CHUNKPKT)) cpk_m |= CPK_ON;
    if (__builtin_expect(!sa2v_vj_hooks_p || sa2v_rpk_novj || !&sa2v_vj_raw_fast || sa2v_vj_raw_fast != 1 ||
        cpk_m != CPK_ON || !&sa2v_vj_post_xf29 || !&sa2v_vj_post_xf2c ||
        ((&sa2v_vtx_garden_inline && sa2v_vtx_garden_inline && (int16_t)(rd32(g + 0x01934B70u) & 0xFFFFu) == 90) && sa2v_vj_mode() != 1), 0)) return 0;
    /* Wave 34B: 1-chunk single-pass fast path */
    const uint32_t w0 = rd32(g + vl0), t0 = w0 & 0xFFu;
    if (__builtin_expect(t0 == 0xFFu, 0)) return 1;
    const uint32_t sz0 = w0 >> 16;
    if (__builtin_expect(g[vl0 + 4u + 4u * sz0] == 0xFFu, 1)) {
        const uint32_t w2 = rd32(g + vl0 + 4u), cnt = w2 >> 16;
        if (cnt > 0u && cnt < 4096u) {
            const uint32_t dst = varr + ((w2 & 0xFFFFu) << 5), src = vl0 + 8u;
            const u8 *m = g + rd32(g + 0x01A557FCu);
            if (t0 == 0x29u) return sa2v_vj_post_xf29(g, dst, src, (int32_t)cnt, pc24(s), m);
            if (t0 == 0x2Cu) {
                const uint32_t mode = ((w0 & 0x7FFFu) >> 8) & 0xFFu;
                if (mode <= 2u) return sa2v_vj_post_xf2c(g, dst, src, (int32_t)cnt, mode, pc24(s), m);
            }
        }
        return 0;
    }
    uint32_t p = vl0;
    for (unsigned nc = 0; ; nc++) {
        if (nc >= 32u) return 0;
        const uint32_t w = rd32(g + p), t = w & 0xFFu;
        if (t == 0xFFu) break;
        const uint32_t w2 = rd32(g + p + 4u), cnt = w2 >> 16, sz = w >> 16;
        if (cnt == 0u || cnt >= 4096u) return 0;
        if (t == 0x29u) {
        } else if (t == 0x2Cu) {
            const uint32_t mode = ((w & 0x7FFFu) >> 8) & 0xFFu;
            if (mode > 2u) return 0;
        } else {
            return 0;
        }
        p += 4u + 4u * sz;
    }
    const u8 *m = g + rd32(g + 0x01A557FCu);
    const int p24 = pc24(s);
    p = vl0;
    for (;;) {
        const uint32_t w = rd32(g + p), t = w & 0xFFu;
        if (t == 0xFFu) break;
        const uint32_t w2 = rd32(g + p + 4u), dst = varr + ((w2 & 0xFFFFu) << 5), cnt = w2 >> 16, sz = w >> 16;
        const uint32_t src = p + 8u;
        if (t == 0x29u) {
            if (!sa2v_vj_post_xf29(g, dst, src, (int32_t)cnt, p24, m)) return 0;
        } else {
            const uint32_t mode = ((w & 0x7FFFu) >> 8) & 0xFFu;
            if (!sa2v_vj_post_xf2c(g, dst, src, (int32_t)cnt, mode, p24, m)) return 0;
        }
        p += 4u + 4u * sz;
    }
    return 1;
}
/* Wave 18/26/28: direct lean entry for unflagged vertex-only weighted bones (plist == 0), skipping guest frame + get_regs/put_regs */
int sa2v_n2_42d500_vonly(void *state, void *memory, uint32_t model) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(rd32(g + 0x01A55844u) != 0u || rd32(g + model + 4u) != 0u || sa2v_nce_prof || sa2v_ncx_top != NULL, 0)) return 0;
    const uint32_t vl0 = rd32(g + model);
    if (!vl0) return 1;
    if (__builtin_expect(sa2v_ncx_nstale != 0, 0)) sa2v_ncx_stale_call(g, model, rd32(g + 0x01A55798u) != 0);
    const int is_shd_pass = rd32(g + 0x01A55798u) != 0;
    if (is_shd_pass) {
        if (n2_42d270_shd_direct(s, g, vl0, rd32(g + 0x025EFE48u))) return 1;
    } else {
        if (n2_42d190_direct(s, g, vl0, rd32(g + 0x025EFE48u))) return 1;
    }
    const sa2v_vj_hooks *vj = sa2v_vj_hooks_p;
    extern int sa2v_shd_job __attribute__((weak));
    const int vj_def = (vj && __builtin_expect(!sa2v_rpk_novj, 1) && !(is_shd_pass && &sa2v_shd_job && sa2v_shd_job))
        ? vj->begin(state, memory, is_shd_pass ? 0 : 1) : 0;
    const int vj_prev = n2_vj_def;
    n2_vj_def = vj_def;
    regs r; get_regs(s, &r);
    const uint32_t SELF = 0x0042D500u;
    const uint32_t S = (rd32(s + N_ESP) - 0x40u) & ~7u;
    r.ecx = vl0;
    r.ebx = rd32(g + 0x025EFE48u);
    if (is_shd_pass) {
        r.eax = 1u;
        wr32(g + S - 4, r.ebx);
        if (__builtin_expect(sa2v_ncx_vw == 2, 0)) vw_verify(s, g, &r, S - 4);
        else gcall(s, g, &r, S - 4, 0x0042D587u, sa2v_ncx_vw == 1 ? n2_42d270_tw : sub_42d270, 0x0042D270u);
    } else {
        r.edx = 1u;
        r.eax = vl0;
        wr32(g + S - 4, 1u); wr32(g + S - 8, r.ebx);
        gcall(s, g, &r, S - 8, 0x0042D59Eu, sub_42d190, 0x0042D190u);
    }
    n2_vj_def = vj_prev;
    if (vj_def) {
        extern int sa2v_vj_defer_pub __attribute__((weak));
        if (!(&sa2v_vj_defer_pub != NULL && sa2v_vj_defer_pub)) vj->flush();
        vj->end();
    }
    return 1;
}
/* Wave 23: inline exact MSVC9 std::_Tree lookup for 0x41C740(model) ([0x1AF10FC] = _Myhead, +4 = root, +0xC = key, +0x11 = _Isnil) */
static inline int n2_41c740_has(const u8 *g, uint32_t model) {
    const uint32_t head = rd32(g + 0x01AF10FCu);
    if (!head) return 0;
    uint32_t cur = rd32(g + head + 4u), res = head;
    for (unsigned step = 0; step < 32u && cur && !g[cur + 0x11u]; step++) {
        if (rd32(g + cur + 0x0Cu) < model) cur = rd32(g + cur + 8u);
        else { res = cur; cur = rd32(g + cur); }
    }
    return (res != head && !(model < rd32(g + res + 0x0Cu)));
}
/* Wave 14/23: direct lean serve-only entry for unflagged AND f29 rigid NCX + AnimReplay models */
int sa2v_ar_try_serve(void *state, uint8_t *g, uint32_t model, uint32_t *ecx, uint32_t *edx) __attribute__((weak));
extern uint32_t sa2v_fr_anim_cur __attribute__((weak));
int sa2v_n2_42d500_fast(void *state, void *memory, uint32_t model, uint32_t *out_ecx, uint32_t *out_edx) {
    u8 *g = (u8 *)memory;
    if (__builtin_expect(!&sa2v_ar_try_serve || (&sa2v_fr_anim_cur && sa2v_fr_anim_cur) ||
        rd32(g + 0x01A55798u) != 0u || rd32(g + 0x01A55844u) != 0u ||
        sa2v_ws_sky_active || sa2v_nce_prof || sa2v_ncx_top != NULL ||
        sa2v_ncx_mode != 1 || sa2v_anim_replay != 1 || sa2v_chunkpkt_mode_now() != CPK_ON ||
        sa2v_rpk_cap != NULL, 0)) return 0;
    const uint32_t vl0 = rd32(g + model), pl0 = rd32(g + model + 4u);
    if (!vl0 || !pl0 || (rd32(g + vl0) & 0xFFu) == 0x2Cu) return 0;
    const int ncx_tok = sa2v_ncx_try_serve(g, model, vl0, rd32(g + 0x025EFE48u), state, 0);
    if (__builtin_expect(ncx_tok == 3, 1)) {
        const uint32_t sv_6dc = rd32(g + 0x019346DCu);
        const int is23 = (sa2v_ncx_top != NULL && sa2v_ncx_top->k750 != 0);
        if (is23) wr32(g + 0x019346DCu, sv_6dc | 3u);
        sa2v_nce_cur_state = state;
        const int ok = sa2v_ar_try_serve(state, g, model, out_ecx, out_edx);
        if (ok) { sa2v_ncx_end(); NCOUNT(sa2v_native_ninja2_calls3[1]); return 1; }
        if (is23) wr32(g + 0x019346DCu, sv_6dc);
        sa2v_ncx_abort_serve();
        return 0;
    }
    if (ncx_tok & 1) sa2v_ncx_abort_serve();
    return 0;
}
/* Wave 36: direct lean serve-only entry for flagged (0x42E6C0) type-29h rigid NCX + AnimReplay models */
extern int  sa2v_dlo_can(u8 *g, uint32_t rs) __attribute__((weak));
extern void sa2v_dlo_bf0(const uint32_t src12[12], uint32_t f004, uint32_t d16[16]) __attribute__((weak));
extern void sa2v_dlo_calc2(const uint32_t st[12], const uint32_t r0[16], uint32_t f004, uint32_t mp[16], uint32_t mpp[16]) __attribute__((weak));

__attribute__((hot))
int sa2v_n2_42d500_fast_f29(void *state, void *memory, uint32_t model, uint32_t rs, int write_79c,
                            uint32_t *out_ecx, uint32_t *out_edx) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(!&sa2v_ar_try_serve || !&sa2v_dlo_can || !&sa2v_dlo_bf0 || !&sa2v_dlo_calc2 ||
        (&sa2v_fr_anim_cur && sa2v_fr_anim_cur) ||
        rd32(g + 0x01A55798u) != 0u || sa2v_ws_sky_active || sa2v_nce_prof || sa2v_ncx_top != NULL ||
        sa2v_ncx_mode != 1 || sa2v_ncx_f29 == 0 || sa2v_anim_replay != 1 || sa2v_dl_obj != 1 ||
        sa2v_chunkpkt_mode_now() != CPK_ON || sa2v_rpk_cap != NULL, 0)) return 0;
    const uint32_t vl0 = rd32(g + model), pl0 = rd32(g + model + 4u);
    if (!vl0 || !pl0 || (rd32(g + vl0) & 0xFFu) != 0x29u) return 0;
    const uint32_t top = rd32(g + 0x01A557FCu);
    if (top < 0x10000u || !sa2v_dlo_can(g, rs)) return 0;
    const int ncx_tok = sa2v_ncx_try_serve(g, model, vl0, rd32(g + 0x025EFE48u), state, 1);
    if (__builtin_expect(ncx_tok != 3, 0)) {
        if (ncx_tok & 1) sa2v_ncx_abort_serve();
        return 0;
    }
    uint32_t m_base[12], m_top[12], T_base[16], M_p[16], M_pp[16];
    const uint32_t f004_u = rd32(g + 0x008AF004u);
    memcpy(m_base, g + 0x025F02A0u, 48);
    memcpy(m_top, g + top, 48);
    /* Wave 64B: cache T_base across consecutive f29 draws in the same view/pass (matches sa2v_bfly.c:653-661) */
    static uint32_t f29_c_mb[12], f29_c_tb[16], f29_c_f004;
    static int f29_c_ok;
    if (__builtin_expect(f29_c_ok && f29_c_f004 == f004_u && memcmp(f29_c_mb, m_base, 48) == 0, 1)) {
        memcpy(T_base, f29_c_tb, 64);
    } else {
        sa2v_dlo_bf0(m_base, f004_u, T_base);
        memcpy(f29_c_mb, m_base, 48); memcpy(f29_c_tb, T_base, 64); f29_c_f004 = f004_u; f29_c_ok = 1;
    }
    sa2v_dlo_calc2(m_top, T_base, f004_u, M_p, M_pp);
    wr32(g + 0x01A55844u, 1u);
    wr32(g + 0x0174F604u, 0u);  wr32(g + 0x0174F608u, 9u);   wr32(g + 0x0174F60Cu, 1u); wr32(g + 0x0174F610u, 4u); g[0x0174F614u] = 0;
    wr32(g + 0x0174F618u, 0u);  wr32(g + 0x0174F61Cu, 0xAu); wr32(g + 0x0174F620u, 0u); wr32(g + 0x0174F624u, 4u); g[0x0174F628u] = 0;
    wr32(g + 0x0174F62Cu, 0u);  wr32(g + 0x0174F630u, 0xBu); wr32(g + 0x0174F634u, 1u); wr32(g + 0x0174F638u, 5u); g[0x0174F63Cu] = 0;
    wr32(g + 0x01A55838u, 0u);  wr32(g + 0x019346DCu, 0u);   wr32(g + 0x01A5583Cu, 0xFFFFFFFFu);
    memcpy(g + 0x01AF1160u, T_base, 64);
    if (write_79c) wr32(g + 0x01A5579Cu, 1u);
    if (sa2v_dlo_set(s, g, rs, M_p)) {
        sa2v_nce_cur_state = state;
        if (sa2v_ar_try_serve(state, g, model, out_ecx, out_edx)) {
            sa2v_dlo_set(s, g, rs, M_pp);
            wr32(g + 0x01A55844u, 0u);
            sa2v_ncx_end();
            NCOUNT(sa2v_native_ninja2_calls3[1]);
            return 1;
        }
        sa2v_dlo_set(s, g, rs, T_base);
    }
    wr32(g + 0x01A55844u, 0u);
    sa2v_ncx_abort_serve();
    return 0;
}
/* Wave 26: direct lean serve-only entry for shadow-pass bones with plist != 0 (shd == 16 / 6 / 2 / 8), skipping sub_42d500 frame, matrix stack push/pop, and get_regs/put_regs */
__attribute__((hot))
int sa2v_n2_42d500_shd_fast(void *state, void *memory, uint32_t model) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(rd32(g + 0x01A55798u) == 0u || rd32(g + 0x01A55844u) != 0u ||
        sa2v_ws_sky_active || sa2v_nce_prof || sa2v_ncx_top != NULL || sa2v_ncx_shd != 1 || sa2v_rpk_cap != NULL, 0)) return 0;
    const uint32_t vl0 = rd32(g + model), pl0 = rd32(g + model + 4u);
    if (!pl0) return 0;
    const uint32_t varr = rd32(g + 0x025EFE48u);
    if (n2_shd_plist_nodraw(g, pl0, 0)) {
        if (__builtin_expect(sa2v_ncx_nstale != 0, 0)) sa2v_ncx_stale_call(g, model, 1);
        if (!vl0 || n2_42d270_shd_direct(s, g, vl0, varr)) {
            n2_shd_plist_nodraw(g, pl0, 1);
            NCOUNT(sa2v_native_ninja2_calls3[1]);
            return 1;
        }
        return 0;
    }
    const int shd = sa2v_ncx_shd_begin(g, model, vl0, varr, s);
    if (shd == 6) { NCOUNT(sa2v_native_ninja2_calls3[1]); return 1; }
    if (shd == 8) {
        if (__builtin_expect(sa2v_ncx_nstale != 0, 0)) sa2v_ncx_stale_call(g, model, 1);
        if (vl0 && !n2_42d270_shd_direct(s, g, vl0, varr)) {
            extern void sa2v_ncx_shd_abort(void) __attribute__((weak));
            if (&sa2v_ncx_shd_abort) sa2v_ncx_shd_abort();
            return 0;
        }
        if (sa2v_ncx_shd_gdraw(g)) { NCOUNT(sa2v_native_ninja2_calls3[1]); return 1; }
        extern void sa2v_ncx_shd_abort(void) __attribute__((weak));
        if (&sa2v_ncx_shd_abort) sa2v_ncx_shd_abort();
        return 0;
    }
    if (shd == 2) {
        if (__builtin_expect(sa2v_ncx_nstale != 0, 0)) sa2v_ncx_stale_call(g, model, 1);
        if (!vl0 || n2_42d270_shd_direct(s, g, vl0, varr)) { NCOUNT(sa2v_native_ninja2_calls3[1]); return 1; }
        /* (shd == 2 already emitted its GPU draw; run stock 0x42D270 fallback for vl0 so slots stay exact) */
        regs r; get_regs(s, &r);
        const uint32_t SELF = 0x0042D500u, S = (rd32(s + N_ESP) - 0x40u) & ~7u;
        r.ecx = vl0; r.ebx = varr; r.eax = 1u;
        wr32(g + S - 4, r.ebx);
        gcall(s, g, &r, S - 4, 0x0042D587u, sa2v_ncx_vw == 1 ? n2_42d270_tw : sub_42d270, 0x0042D270u);
        NCOUNT(sa2v_native_ninja2_calls3[1]);
        return 1;
    }
    if (shd == 1) {
        extern void sa2v_ncx_shd_abort(void) __attribute__((weak));
        if (&sa2v_ncx_shd_abort) sa2v_ncx_shd_abort();
    }
    return 0;
}
/* Wave 31: main-pass chunk-4 cache-plist / 0xFF no-draw fast path (skips sub_42d500 + sub_42cad0 on ~8-9 bones/walk) */
__attribute__((hot))
int sa2v_n2_42d500_main_nodraw(void *state, void *memory, uint32_t model) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(rd32(g + 0x01A55798u) != 0u || rd32(g + 0x01A55844u) != 0u ||
        sa2v_ws_sky_active || sa2v_nce_prof || sa2v_ncx_top != NULL || sa2v_rpk_cap != NULL, 0)) return 0;
    const uint32_t vl0 = rd32(g + model), pl0 = rd32(g + model + 4u);
    if (!pl0) return 0;
    const uint16_t hdr = (uint16_t)rd16z(g + pl0);
    const uint32_t t = hdr & 0xFFu;
    if (t != 4u && t != 0xFFu) return 0;
    const uint32_t varr = rd32(g + 0x025EFE48u);
    if (__builtin_expect(sa2v_ncx_nstale != 0, 0)) sa2v_ncx_stale_call(g, model, 0);
    if (vl0 && !n2_42d190_direct(s, g, vl0, varr)) return 0;
    wr32(g + 0x01A55840u, 0u);
    if (t == 4u) {
        wr32(g + 0x025F0108u, rd32(g + 0x025F0108u) + 1u);
        wr32(g + 0x02670340u + 4u * (uint32_t)(hdr >> 8), pl0 + 2u);
    }
    NCOUNT(sa2v_native_ninja2_calls3[1]);
    return 1;
}
static void *n2_42d500_body(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42D500U; MARK(SELF);
    int ncx_known_bad = 0;
#if defined(__arm__)
    {
        u8 *s0 = (u8 *)state, *g0 = (u8 *)memory;
        const uint32_t E0 = rd32(s0 + N_ESP), mdl0 = rd32(g0 + E0 + 4u);
        const uint32_t vl_f = rd32(g0 + mdl0), pl_f = rd32(g0 + mdl0 + 4u);
        const uint32_t pass_f = rd32(g0 + 0x0174B03Cu);
        if (vl_f && pl_f && sa2v_ncx_skip_vl == vl_f && sa2v_ncx_skip_pl == pl_f && sa2v_ncx_skip_pass == pass_f) {
            ncx_known_bad = 1;
        } else {
            uint32_t oecx = 0, oedx = 0;
            if (sa2v_n2_42d500_fast(state, memory, mdl0, &oecx, &oedx)) {
                wr32(s0 + N_EAX, 0u); wr32(s0 + N_ECX, oecx); wr32(s0 + N_EDX, oedx); wr32(s0 + N_ESP, E0 + 4u);
                return memory;
            }
            if (vl_f && pl_f && sa2v_ncx_skip_vl == vl_f && sa2v_ncx_skip_pl == pl_f && sa2v_ncx_skip_pass == pass_f)
                ncx_known_bad = 1;
        }
    }
#endif
    const int np_s = __builtin_expect(sa2v_nce_prof != 0, 0) ? sa2v_np_begin() : 0;   /* nce_prof=N: this call is timed section by section (sa2v_nce.h) */
    sa2v_nce_cur_state = state;
    NCE_T0();
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
#ifdef SA2V_STRIPPROF
    const int sp_sh = rd32(g + 0x01A55798u) != 0; uint64_t sp_e0 = SPR_NOW(), sp_e1 = 0, sp_e2 = 0, sp_e3 = 0, sp_e4 = 0;
#endif
    const uint32_t B = E - 4;
    wr32(g + B, r.ebp);
    r.ebp = B;
    const uint32_t A = B & ~7u, S = A - 0x88;
    wr32(g + A - 0x80, r.ebx); wr32(g + A - 0x84, r.esi); wr32(g + A - 0x88, r.edi);
    const uint32_t model = rd32(g + E + 4);
    r.ebx = rd32(g + 0x01A55844u);
    /* Fast path for unflagged vertex-only weighted bone calls (plist == 0, ~22-44 calls/f on Sonic/Rouge/Shadow/Chao):
     * skips matrix stack push/pop (0x42D190/0x42D270 only reads top-of-stack), nce_begin, ncx_begin, ncx_shd_begin, and plist/rv2/d1/ar checks. */
    if (__builtin_expect(!r.ebx && !rd32(g + model + 4) && !sa2v_nce_prof && sa2v_ncx_top == NULL, 0)) {
        const uint32_t vl0 = rd32(g + model);
        if (vl0) {
            if (__builtin_expect(sa2v_ncx_nstale != 0, 0)) sa2v_ncx_stale_call(g, model, rd32(g + 0x01A55798u) != 0);
            const sa2v_vj_hooks *vj = sa2v_vj_hooks_p;
            extern int sa2v_shd_job __attribute__((weak));
            const int is_shd_pass = rd32(g + 0x01A55798u) != 0;
            const int vj_def = (vj && __builtin_expect(!sa2v_rpk_novj, 1) && !(is_shd_pass && &sa2v_shd_job && sa2v_shd_job))
                ? vj->begin(state, memory, is_shd_pass ? 0 : 1) : 0;
            const int vj_prev = n2_vj_def;
            n2_vj_def = vj_def;
            r.ecx = vl0;
            r.ebx = rd32(g + 0x025EFE48u);
            if (is_shd_pass) {
                r.eax = 1u;
                wr32(g + S - 4, r.ebx);
                if (__builtin_expect(sa2v_ncx_vw == 2, 0)) vw_verify(s, g, &r, S - 4);
                else gcall(s, g, &r, S - 4, 0x0042D587u, sa2v_ncx_vw == 1 ? n2_42d270_tw : sub_42d270, 0x0042D270u);
            } else {
                r.edx = 1u;
                r.eax = vl0;
                wr32(g + S - 4, 1u); wr32(g + S - 8, r.ebx);
                gcall(s, g, &r, S - 8, 0x0042D59Eu, sub_42d190, 0x0042D190u);
            }
            n2_vj_def = vj_prev;
            if (vj_def) {
                extern int sa2v_vj_defer_pub __attribute__((weak));
                if (!(&sa2v_vj_defer_pub != NULL && sa2v_vj_defer_pub)) vj->flush();
                vj->end();
            }
        }
        r.edi = rd32(g + S); r.esi = rd32(g + S + 4); r.ebx = rd32(g + S + 8);
        r.eax = 0;
        r.ebp = rd32(g + B);
        put_regs(s, &r);
        wr32(s + N_ESP, E + 4);
        NCOUNT(sa2v_native_ninja2_calls3[1]);
        return memory;
    }
    wr32(g + S + 0x10, r.ebx);
    RV2_ENTER(g);   /* renderer v2 (sa2v_rv2.h): host E-read census brackets the call */
#ifndef __arm__
    if (sa2v_ncx_top != NULL) sa2v_ncx_od_why = 6u;
#endif
    if (__builtin_expect(sa2v_ncx_top != NULL, 0)) sa2v_ncx_other_drawer();   /* NCX: a 0x42D500 call inside an engaged one: the outer call leaves the engine */
#ifndef __arm__
    if (__builtin_expect(sa2v_ncx_census_on != 0, 0)) sa2v_ncx_census(g, model, rd32(g + E), r.ebx != 0, rd32(g + 0x01A55798u) != 0);
#endif
    if (r.ebx) {
        /* Wave 34A: wire existing exact inline MSVC9 std::_Tree lookup n2_41c740_has instead of gcall(sub_41c740) */
        if (n2_41c740_has(g, model)) { wr32(g + S + 0x10, 0); r.ebx = 0u; r.eax = 1u; }
        else r.eax = 0u;
    }
    r.esi = rd32(g + 0x01A557FCu);
    r.eax = r.esi + 0x30;
    if (r.eax <= rd32(g + 0x02670588u)) {
        memcpy(g + r.eax, g + r.esi, 48u);
        r.ecx = 0; r.edi = r.eax + 0x30;
        r.esi = r.eax;
        wr32(g + 0x01A557FCu, r.esi);
    }
    if (r.ebx) wr32(g + S + 0x14, r.esi);
    CHP(2);
    int nce_tok = 0, nce_skip = 0, inel = 0;
    if (__builtin_expect(sa2v_nce_mode != 0 || np_s != 0, 0)) {   /* NCE: a flagged call of a model whose geometry is static (sa2v_nce.h) skips the vertex copy pass below */
        const uint32_t vl0 = rd32(g + model);
        inel = (rd32(g + S + 0x10) != 0 ? 0 : 1) | (rd32(g + 0x01A55798u) == 0 ? 0 : 2) |
                         ((sa2v_vj_clip != 1 && (sa2v_cpk_e750 == 1 || sa2v_cpk_e750 == 3) && !sa2v_ws_sky_active && (sa2v_chunkpkt_mode_now() & CPK_ON)) ? 0 : 4) | (rd32(g + model + 4) != 0 ? 0 : 8);
        if (sa2v_nce_mode != 0 && __builtin_expect(sa2v_rpk_cap == NULL, 1)
#if defined(__arm__)
            && inel == 0 && vl0 && (rd32(g + vl0) & 0xFFu) == 0x23u
#endif
        ) { NCE_T0(); nce_tok = sa2v_nce_begin(g, model, inel, vl0, rd32(g + 0x025EFE48u)); NCE_T1(10); }   /* (rpk capture: the call draws nothing, so the engine is not engaged for it) */
        nce_skip = (nce_tok & 2) != 0;
    }
    int ncx_tok = 0;
    if (!ncx_known_bad && __builtin_expect(sa2v_ncx_mode != 0, 0) && rd32(g + S + 0x10) == 0 && rd32(g + 0x01A55798u) == 0 && !sa2v_ws_sky_active && sa2v_chunkpkt_mode_now() == CPK_ON) {   /* NCX: an unflagged (CPU-transformed) call of a rigid model (sa2v_ncx.h) */
        const uint32_t vl0 = rd32(g + model);
        if (vl0 && rd32(g + model + 4) && (rd32(g + vl0) & 0xFFu) != 0x2Cu) { NCE_T0(); ncx_tok = sa2v_ncx_begin(g, model, vl0, rd32(g + 0x025EFE48u), s); NCE_T1(62); }
    }
#ifndef __arm__
    const int f29c_ = rd32(g + S + 0x10) != 0 && rd32(g + 0x01A55798u) == 0 && !(nce_tok & 2) && sa2v_nce_top == NULL && rd32(g + model) && rd32(g + model + 4);   /* (host sizing: the calls ncx_f29 may take, in both arms) */
#endif
    if (ncx_tok) {
    } else if (__builtin_expect(sa2v_ncx_f29 != 0, 0) && sa2v_ncx_mode != 0 && rd32(g + S + 0x10) != 0 && rd32(g + 0x01A55798u) == 0 && !(nce_tok & 2) && sa2v_nce_top == NULL &&
               !sa2v_ws_sky_active && sa2v_chunkpkt_mode_now() == CPK_ON && __builtin_expect(sa2v_rpk_cap == NULL, 1)) {   /* ncx_f29 (sa2v_ncx.h): a FLAGGED call NCE did not take (a rigid type-29h model): the static block, no matrix override */
        const uint32_t vl0 = rd32(g + model);
        if (vl0 && rd32(g + model + 4) && (rd32(g + vl0) & 0xFFu) != 0x2Cu) { NCE_T0(); ncx_tok = sa2v_ncx_begin_f29(g, model, vl0, rd32(g + 0x025EFE48u), s); NCE_T1(62); }
    }
#ifndef __arm__
    const int f29_srv_ = (ncx_tok & 1) && sa2v_ncx_top && sa2v_ncx_top->f29 && sa2v_ncx_top->mode == NCX_SERVE;
#endif
#ifndef __arm__
    { static int cs = -1; static struct { uint32_t model, ret, n, fl, ntok[4], xtok[4], inel[16]; } t[1024]; static unsigned tn, tot; if (cs < 0) cs = getenv("SA2V_D500_CS") != NULL;   /* (host census rv2fgap: per model 0x42D500 outcomes) */
      if (cs) { unsigned i = 0; const uint32_t rt_ = rd32(g + E); for (; i < tn && (t[i].model != model || t[i].ret != rt_); i++) {} if (i == tn && tn < 1024) { t[tn].model = model; t[tn].ret = rt_; tn++; }
        if (i < 1024) { t[i].n++; t[i].fl += rd32(g + S + 0x10) != 0; t[i].ntok[nce_tok & 3]++; t[i].xtok[ncx_tok & 3]++; t[i].inel[inel & 15]++; }
        if (!(++tot % 50000u)) { fprintf(stderr, "D500CS dump at %u\n", tot); for (unsigned j = 0; j < tn; j++) fprintf(stderr, "D500CS ret %06x model %08x calls %u flagged %u nce tok0 %u tok1 %u served %u | ncx tok0 %u tok1 %u served %u | inel1 %u inel4 %u inel8 %u\n", t[j].ret, t[j].model, t[j].n, t[j].fl, t[j].ntok[0], t[j].ntok[1], t[j].ntok[2] + t[j].ntok[3], t[j].xtok[0], t[j].xtok[1], t[j].xtok[2] + t[j].xtok[3], t[j].inel[1], t[j].inel[4] + t[j].inel[5], t[j].inel[8] + t[j].inel[9]); } } }
#endif
    const int np_x = np_s && (ncx_tok & 1) && sa2v_ncx_top && sa2v_ncx_top->mode == NCX_SERVE;   /* (profile category 7: an unflagged call NCX serves) */
    const int ncx_skip = (ncx_tok & 2) != 0;   /* piece 2 (ncx_vskip): the CPU transform of this served call is not run */
    if (__builtin_expect(sa2v_ncx_nstale != 0, 0) && !(ncx_tok & 6) && !nce_skip) { NCE_T0(); sa2v_ncx_stale_call(g, model, rd32(g + 0x01A55798u) != 0); NCE_T1(63); }   /* slots skipped earlier: this call's writes trim them, its reads get them first */
    const sa2v_vj_hooks *vj = sa2v_vj_hooks_p;
    int vj_def = 0;
    int shd = 0;   /* NCX piece 3 (ncx_shd): the shadow pass of a rigid model the main pass serves (sa2v_ncx.h): 1 = stock + learn / verify hooks, 2 = drawn (no walker, no 0x41C070), 6 = and no vertex pass, 16 = chunk-4/0xFF no-draw */
    if (rd32(g + S + 0x10) == 0 && rd32(g + 0x01A55798u) != 0 && !sa2v_ws_sky_active) {
        const uint32_t pl0 = rd32(g + model + 4);
        if (pl0) {
            if (sa2v_ncx_shd != 2 && n2_shd_plist_nodraw(g, pl0, 0)) {
                shd = 16;
            } else if (__builtin_expect(sa2v_ncx_shd != 0, 0)) {
                const uint32_t vl0 = rd32(g + model);
                NCE_T0(); shd = sa2v_ncx_shd_begin(g, model, vl0, rd32(g + 0x025EFE48u), s); NCE_T1(64);
            }
        }
    }
    int vj_direct_done = 0;
    {
        extern int sa2v_shd_job __attribute__((weak));
        const int is_shd_pass = rd32(g + 0x01A55798u) != 0;
        const uint32_t vl_chk = rd32(g + model);
        if (!is_shd_pass && !rd32(g + S + 0x10) && !nce_skip && !ncx_skip && vl_chk && !sa2v_nce_prof &&
            n2_42d190_direct(s, g, vl_chk, rd32(g + 0x025EFE48u))) {
            vj_direct_done = 1;
        } else if (vj && !nce_skip && !ncx_skip && __builtin_expect(!sa2v_rpk_novj, 1) && !(is_shd_pass && &sa2v_shd_job && sa2v_shd_job)) {
            NCE_T0(); vj_def = vj->begin(state, memory, is_shd_pass ? 0 : rd32(g + S + 0x10) == 0 ? 1 : (sa2v_vj_clip == 2 && (sa2v_nce_top != NULL || sa2v_ncx_top != NULL)) ? 0 : 2); NCE_T1(44);
        }
    }
    const int vj_prev = n2_vj_def;
    r.ecx = rd32(g + rd32(g + E + 4));
    r.ebx = rd32(g + 0x025EFE48u);
    n2_vj_def = vj_def;
#ifdef SA2V_STRIPPROF
    sp_e1 = SPR_NOW();
#endif
    if (r.ecx) {
        if (vj_direct_done) {
        } else if (nce_skip) {   /* served: the slots are not written (nobody reads them: every strip of the call comes from the static geometry); the flag bits the pass sets are */
            wr32(g + 0x019346DCu, rd32(g + 0x019346DCu) | sa2v_nce_top->fbits);
        } else if (ncx_skip) {   /* Wave 54: type-23h chunks set [0x19346DC] |= 3u; type-29h sets no bits; slots materialise lazily if read */
            if (sa2v_ncx_top && sa2v_ncx_top->k750) wr32(g + 0x019346DCu, rd32(g + 0x019346DCu) | 3u);
        } else if (shd == 6) {   /* (the positions are written late only if something reads them) */
        } else if (rd32(g + 0x01A55798u) != 0) {
            NCE_T0();
            r.eax = rd32(g + S + 0x10) == 0;
            wr32(g + S - 4, r.ebx);
            if (__builtin_expect(sa2v_ncx_vw == 2, 0)) vw_verify(s, g, &r, S - 4);
            else gcall(s, g, &r, S - 4, 0x0042D587u, sa2v_ncx_vw == 1 ? n2_42d270_tw : sub_42d270, 0x0042D270u);
            NCE_T1(65);
        } else {
            NCE_T0();
            r.edx = rd32(g + S + 0x10) == 0;
            r.eax = r.ecx;
            wr32(g + S - 4, r.edx); wr32(g + S - 8, r.ebx);
            gcall(s, g, &r, S - 8, 0x0042D59Eu, sub_42d190, 0x0042D190u);
            NCE_T1(0);
        }
    }
    n2_vj_def = vj_prev;
    if (vj_def) {
        extern int sa2v_vj_defer_pub __attribute__((weak));
        if (!(&sa2v_vj_defer_pub != NULL && sa2v_vj_defer_pub)) { NCE_T0(); vj->flush(); NCE_T1(40); }
    }
#ifdef SA2V_STRIPPROF
    sp_e2 = SPR_NOW();
#endif
    r.eax = r.esi - 0x30;
    if (r.eax >= rd32(g + 0x0267053Cu)) wr32(g + 0x01A557FCu, r.eax);
    /* renderer v2 Stage 2 (rv2=6 serve, 4 verify): decided before the matrix block. rv2e_ 1 = a sealed entry is served at the walker site; then the matrix block runs
     * natively (sa2v_dlobj.c sa2v_dlo_rv2_calc / sa2v_dlo_set, rv2mx_ = 1); 2 / 3 = stock walker recorded / compared (rv2=4 also checks the native matrices) */
    int rv2e_ = 0, rv2mx_ = 0; uint32_t rv2m1_[16], rv2m2_[16];
    if (__builtin_expect(sa2v_rv2_mode == 6 || sa2v_rv2_mode == 4, 0) && nce_skip && rd32(g + S + 0x10) != 0 && rd32(g + 0x01A55798u) == 0 && sa2v_rpk_cap == NULL) {
        rv2e_ = sa2v_rv2_begin(g, model);
        if (rv2e_ == 1 || rv2e_ == 3) sa2v_dlo_rv2_calc(g, rd32(g + S + 0x14), rd32(g + 0x01A557BCu), rv2m1_, rv2m2_);
#ifndef __arm__
        { static int mu = -1; if (mu < 0) { const char *ev = getenv("SA2V_RV2_SMUT"); mu = ev ? atoi(ev) : 0; }   /* host mutants: 5 one bit of M', 6 M' left pending after the call instead of M'' */
          if (rv2e_ == 1 && mu == 5) rv2m1_[5] ^= 1u; if (rv2e_ == 1 && mu == 6) memcpy(rv2m2_, rv2m1_, 64); }
#endif
        if (rv2e_ == 1) { if (sa2v_dlo_set(s, g, rd32(g + 0x01A557BCu), rv2m1_)) { rv2mx_ = 1; sa2v_rv2_mx[0]++; } else sa2v_rv2_mx[1]++; }
    } else if (ncx_skip && rd32(g + S + 0x10) != 0 && rd32(g + 0x01A55798u) == 0 && sa2v_dl_obj == 1 && sa2v_rpk_cap == NULL) {
        sa2v_dlo_rv2_calc(g, rd32(g + S + 0x14), rd32(g + 0x01A557BCu), rv2m1_, rv2m2_);
        if (sa2v_dlo_set(s, g, rd32(g + 0x01A557BCu), rv2m1_)) rv2mx_ = 1;
    }
    if (rd32(g + S + 0x10) != 0 && rv2mx_) {
        /* (the guest block's stores to S+18h..S+88h are dead stack) */
    } else if (rd32(g + S + 0x10) != 0) {
        r.edx = rd32(g + 0x01A557BCu);
        r.esi = r.edx + 0x328;
        for (int k = 0; k < 16; k++) wr32(g + S + 0x48 + 4 * k, rd32(g + r.esi + 4 * k));
        NCE_T0();
        r.ecx = 0; r.edi = S + 0x88; r.esi += 0x40;
        r.eax = S + 0x18; r.ecx = S + 0x48;
        gcall(s, g, &r, S, 0x0042D5DCu, sub_426ba0, 0x00426BA0u);
        r.ecx = rd32(g + S + 0x14); r.eax = S + 0x48;
        gcall(s, g, &r, S, 0x0042D5E9u, sub_426bf0, 0x00426BF0u);
        wr32(g + S - 4, r.edx);
        gcall(s, g, &r, S - 4, 0x0042D5EFu, sub_424350, 0x00424350u);
        NCE_T1(4);
        if (rv2e_ == 3 && sa2v_dl_obj == 1) { if (memcmp(g + rd32(g + 0x01A557BCu) + 0x328u, rv2m1_, 64)) sa2v_rv2_mx[3]++; else sa2v_rv2_mx[2]++; }   /* rv2=4: rs+328h = the native M' */
    }
#ifdef SA2V_STRIPPROF
    sp_e3 = SPR_NOW();
#endif
    r.eax = rd32(g + rd32(g + E + 4) + 4);
    if (r.eax) {
        wr32(g + S - 4, r.ebx); wr32(g + S - 8, r.eax);
        if (rd32(g + 0x01A55798u) != 0) {
            r.ecx = rd32(g + 0x0174F7ECu); wr32(g + 0x0174F7E8u, r.ecx);
            NCE_T0();
            int gd_ = 0;
#if !defined(__arm__) && !defined(__vita__)
            const uint64_t n2_shc_t0 = n2_shc_on ? __rdtsc() : 0;
#endif
            if (shd == 16) gd_ = n2_shd_plist_nodraw(g, r.eax, 1);
            else if (shd == 8) { NCE_T0(); gd_ = sa2v_ncx_shd_gdraw(g); NCE_T1(66); }
            if (!(shd & 2) && !gd_) {   /* (8: piece 4, the slot positions as one indexed UP draw instead of the walker + 0x41C070) */
            if (shd == 1) sa2v_ncx_shd_pre(g);
            else if (shd == 0) { extern void (*sa2v_cpk_sync)(void) __attribute__((weak)); if (&sa2v_cpk_sync && sa2v_cpk_sync) sa2v_cpk_sync(); }
            gcall(s, g, &r, S - 8, 0x0042D615u, sub_42cf30, 0x0042CF30u);
            if (shd == 1) sa2v_ncx_shd_mid(g);
            gcall(s, g, &r, S, 0x0042D61Du, sub_41c070, 0x0041C070u);
            if (shd == 1) sa2v_ncx_shd_end(g);
            }
#if !defined(__arm__) && !defined(__vita__)
            if (n2_shc_on) n2_shc_add(model, shd, gd_, __rdtsc() - n2_shc_t0);
#endif
            NCE_T1(43);
        } else {
            NCE_T0();
            CHP(3);
            int d1_ = 0;   /* D1 (sa2v_nce.c): a served emitter instance whose model was already drawn this frame replays the recorded material slots: no walker */
            /* rpk capture (sa2v_rpk.h chunk replay): the instance's matrix M' is pending in dl_obj here; the capture takes it into a packet entry and the polygon list
             * (state leaves, strips, draws) is not walked on this thread at all. 0 = not captured: the stock walk. */
            if (__builtin_expect(sa2v_rpk_cap != NULL, 0) && sa2v_rpk_cap(g, model)) d1_ = 1;
            else {
            int rv2_ = rv2e_;   /* renderer v2 Stage 1 (sa2v_nce.c "RV2 serve"): 1 = drawn from the cooked entry (no walker, no D1), 2 / 3 = stock walker recorded / compared */
            if (rv2_ == 1) sa2v_rv2_draw_pending(g);   /* (rv2=6: decided above) */
            else if (!rv2_ && __builtin_expect(sa2v_rv2_mode >= 3 && sa2v_rv2_mode != 6 && sa2v_rv2_mode != 4, 0) && nce_skip) rv2_ = sa2v_rv2_begin(g, model);
            else if (!rv2_ && __builtin_expect(sa2v_rv2_mode == 4, 0) && nce_skip && !rd32(g + S + 0x10)) rv2_ = sa2v_rv2_begin(g, model);
            if (!rv2_ && __builtin_expect(sa2v_d1_mode != 0, 0) && nce_skip) d1_ = sa2v_d1_begin(g, model);
            int ar_ = 0;   /* anim replay (sa2v_animreplay.c): 1 = the call's walk served from its program (no walker), 2 / 3 = stock walk recorded / verified */
            if (!rv2_ && !d1_ && __builtin_expect(sa2v_anim_replay != 0, 0) && (ncx_tok & 1) && !nce_skip) ar_ = sa2v_ar_begin(s, g, model, S - 8, &r.ecx, &r.edx);
            int arb_ = 0;   /* anim replay class B (sa2v_animreplay_b.c): same tokens, for the unflagged calls class A does not take (the strips stay the hook's, NCX's included) */
            if (!rv2_ && !d1_ && !ar_ && __builtin_expect((sa2v_anim_replay_b | sa2v_anim_replay_c) != 0, 0) && !nce_skip) {
                const uint32_t vl_b = rd32(g + model);
                const int ncx_owns_prob = (sa2v_ncx_mode != 0 && !sa2v_anim_replay_c && rd32(g + S + 0x10) == 0 &&
                                           vl_b != 0u && (rd32(g + vl_b) & 0xFFu) != 0x2Cu &&
                                           !ncx_known_bad && !sa2v_ncx_last_bad);
                if (!ncx_owns_prob) arb_ = sa2v_arb_begin(s, g, model, S - 8, &r.ecx, &r.edx);
            }
            if (d1_ != 1 && rv2_ != 1 && ar_ != 1 && arb_ != 1) gcall(s, g, &r, S - 8, 0x0042D624u, sub_42cad0, 0x0042CAD0u);
            if (ar_ >= 2) sa2v_ar_end(s, g, ar_, S - 8, r.ecx, r.edx);
            if (arb_ >= 2) sa2v_arb_end(s, g, arb_, r.ecx, r.edx);
            if (d1_ >= 2) sa2v_d1_end(g, d1_);
            if (rv2_ >= 2) sa2v_rv2_end(g, rv2_);
            }
            CHP(4);
            NCE_T1(3);
        }
    }
#ifdef SA2V_STRIPPROF
    sp_e4 = SPR_NOW();
#endif
    if (vj_def) { NCE_T0(); vj->end(); NCE_T1(48); }                    /* rule V3: this call's transforms read no guest memory after it returns */
    if (rd32(g + S + 0x10) != 0 && rv2mx_ && sa2v_dlo_set(s, g, rd32(g + 0x01A557BCu), rv2m2_)) {   /* Stage 2: M'' pending + rs+328h, the registers / status word 0x424350 leaves */
        r.ecx = 0; r.edx = 0x0Cu; uint16_t sw_; memcpy(&sw_, s + N_SW, 2); sw_ = (uint16_t)(sw_ & ~0x4500u); memcpy(s + N_SW, &sw_, 2);
    } else if (rd32(g + S + 0x10) != 0) {
        NCE_T0();
        r.ecx = S + 0x18; r.eax = S + 0x48;
        if (rv2mx_) { for (int k = 0; k < 12; k++) wr32(g + S + 0x18 + 4 * k, rd32(g + rd32(g + 0x01A557BCu) + 0x328u + 4u * (4u * (k & 3) + (k >> 2)))); }   /* (refused after a native before-block: S+18h as 0x426BA0 would have left it; unreachable while dl_obj stays 1) */
        gcall(s, g, &r, S, 0x0042D63Bu, sub_426bf0, 0x00426BF0u);
        r.edx = rd32(g + 0x01A557BCu);
        wr32(g + S - 4, r.edx);
        gcall(s, g, &r, S - 4, 0x0042D647u, sub_424350, 0x00424350u);
        NCE_T1(5);
        if (rv2e_ == 3 && sa2v_dl_obj == 1) { if (memcmp(g + rd32(g + 0x01A557BCu) + 0x328u, rv2m2_, 64) || r.ecx != 0 || r.edx != 0x0Cu) sa2v_rv2_mx[3]++; else sa2v_rv2_mx[2]++; }   /* rv2=4: rs+328h = the native M'' */
    }
    const int np_cat = np_s ? (inel ? ((inel & 8) ? ((inel & 2) ? 9 : 5) : (inel & 2) ? ((shd & 2) || shd == 8 ? 8 : 4) : (inel & 4) ? 6 : np_x ? 7 : 0) : (sa2v_nce_top && sa2v_nce_top->mode == NCE_SERVE) ? 2 : sa2v_nce_mode ? 3 : 1) : 0;
    if (__builtin_expect(nce_tok != 0, 0)) sa2v_nce_end(nce_tok);
    if (__builtin_expect((ncx_tok & 1) != 0, 0)) { NCE_T0(); sa2v_ncx_end(); NCE_T1(67); }
    NCE_T1(2);
#ifndef __arm__
    if (rv2e_ == 1) { extern uint64_t sa2v_rv2_wc[8]; sa2v_rv2_wc[4] += __rdtsc() - nce_t0_; sa2v_rv2_wc[5]++; }   /* (host sizing: the 0x42D500 body of a Stage 2 serve) */
    if (f29c_) { const uint64_t dt_ = __rdtsc() - nce_t0_; sa2v_f29_wc[0] += dt_; sa2v_f29_wc[1]++; if ((ncx_tok & 1) && f29_srv_) { sa2v_f29_wc[2] += dt_; sa2v_f29_wc[3]++; } }   /* (host sizing, NCXF29 line: candidate calls and the ones ncx_f29 served) */
#endif
    RV2_LEAVE();
    if (np_s) sa2v_np_end(np_cat);
    CHP(5);
    r.edi = rd32(g + S); r.esi = rd32(g + S + 4); r.ebx = rd32(g + S + 8);
#ifdef SA2V_STRIPPROF
    { const uint64_t sp_e5 = SPR_NOW(); const int o = sp_sh ? 16 : 8;
      SPR_ADD(o, sp_e5 - sp_e0); SPR_ADD(o + 1, sp_e1 - sp_e0); SPR_ADD(o + 2, sp_e2 - sp_e1); SPR_ADD(o + 3, sp_e3 - sp_e2); SPR_ADD(o + 4, sp_e4 - sp_e3); SPR_ADD(o + 5, sp_e5 - sp_e4); }
#endif
    r.eax = 0;
    r.ebp = rd32(g + B);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls3[1]);
    return memory;
}

/* ---- batch 4 ---- */
uint32_t sa2v_native_ninja2_calls4[8];
void *__remill_function_call(void *, uint32_t, void *);
gfn sub_8287c0, sub_424fb0;
/* The x87 register stack as our semantics keep it (tools/x87sem/make_sa2v_x87.py): TOP in status-word bits 11-13,
 * ST(i) in physical slot (TOP + i) & 7, each slot a double in its first 8 bytes. Used to hand a value to a callee or
 * a caller in ST0. */
static inline void x87_push(u8 *s, double v) {
    uint16_t sw; memcpy(&sw, s + N_SW, 2);
    const unsigned top = ((sw >> 11) + 7u) & 7u;
    sw = (uint16_t)((sw & ~0x3800u) | (top << 11)); memcpy(s + N_SW, &sw, 2);
    memcpy(s + N_ST0 + N_STS * top, &v, 8);
}
/* an indirect `call target` (COM methods and the like) through the runtime's dispatcher, with ESP = esp before the
 * call; returns ESP after it (the callee pops its own arguments) */
static uint32_t icall_f(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, uint32_t target, uint32_t self) {
    wr32(g + esp - 4, ret);
    put_regs(s, r);
    wr32(s + N_ESP, esp - 4);
    SA2V_PD_CALL(s, target, g);   /* run.cfg perdraw= (sa2v_perdraw.c) */
    MARK(self);
    get_regs(s, r);
    return rd32(s + N_ESP);
}
#define icall(s, g, r, esp, ret, target) icall_f(s, g, r, esp, ret, target, SELF)

/* guest 0x0042DEF0, keyframed integer (cdecl, plain `ret`). In: [E+4] keys (stride 8: uint32 frame, int32 value of
 * which the low 16 bits make the span), [E+8] count, [E+0Ch] float time, [E+10h] int out. Calls 0x42C2C0 (esi keys,
 * edi 8; lo/hi/fraction in frame cells E-0Ch/E-8/E-4), then (int16)(hi.v - lo.v) * f + lo.v (int32) on the x87
 * (PC24: each result rounded to 24 bits) is converted by _ftol 0x8287C0 (called with it in ST0) and stored to the
 * output. Registers out: EAX the value, EDX the output pointer, ECX from _ftol; ESI/EDI restored. */
void *sub_42def0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42DEF0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    const uint32_t tb = x87_quiet(rd32(g + E + 0x0C));
    wr32(g + E - 0x10, r.esi);
    r.esi = rd32(g + E + 4);
    wr32(g + E - 0x14, r.edi);
    r.eax = E - 4; wr32(g + E - 0x18, r.eax);
    r.eax = rd32(g + E + 8);
    r.ecx = E - 8; wr32(g + E - 0x1C, r.ecx);
    r.edx = E - 0x0C; wr32(g + E - 0x20, r.edx);
    wr32(g + E - 0x24, tb);
    wr32(g + E - 0x28, r.eax);
    r.edi = 8;
    gcall(s, g, &r, E - 0x28, 0x0042DF1Fu, sub_42c2c0, 0x0042C2C0u);
    r.ecx = rd32(g + E - 8); r.eax = rd32(g + E - 0x0C);
    const uint16_t dx = (uint16_t)(rd16z(g + r.ecx + 4) - rd16z(g + r.eax + 4));
    r.edx = (r.edx & 0xFFFF0000u) | dx;
    r.eax += 4;
    r.ecx = (uint32_t)(int32_t)(int16_t)dx;
    wr32(g + E - 8, r.ecx);
    const int p24 = pc24(s);
    double v = (double)(int32_t)r.ecx * (double)ldf(g + E - 4);
    if (p24) v = r24(v);
    v = v + (double)(int32_t)rd32(g + r.eax);
    if (p24) v = r24(v);
    x87_push(s, v);
    gcall(s, g, &r, E - 0x14, 0x0042DF4Bu, sub_8287c0, 0x008287C0u);
    r.edx = rd32(g + E + 0x10);
    r.edi = rd32(g + E - 0x14);
    wr32(g + r.edx, r.eax);
    r.esi = rd32(g + E - 0x10);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls4[0]);
    return memory;
}

/* guest 0x00420480 (cdecl, one argument; plain `ret`): three calls of the render device wrapper's method at vtable
 * +5Ch on the object [0x1A557C0] (ecx = the object; the method pops its two arguments): (7, arg == 1), then
 * (8, the value paired with ESI in the 10-entry table at 0x174BBF0 {key, value}, or 0), then (9, the same for EDI).
 * Registers out: as the last call leaves them. */
__attribute__((weak)) int sa2v_cf_420480(void *state, void *memory) { (void)state; (void)memory; return 0; }   /* chunk_fuse (sa2v_chunkfuse.c): the three wrapper calls direct */
void *sub_420480(void *state, uint32_t pc, void *memory) {
    (void)pc;
    if (sa2v_chunk_fuse && sa2v_cf_420480(state, memory)) return memory;
    const uint32_t SELF = 0x420480U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    uint32_t sp = E;
    const uint32_t x = rd32(g + E + 4) == 1;
    r.ecx = rd32(g + 0x01A557C0u); r.eax = rd32(g + r.ecx); r.edx = rd32(g + r.eax + 0x5C);
    wr32(g + sp - 4, x); wr32(g + sp - 8, 7);
    sp = icall(s, g, &r, sp - 8, 0x0042049Cu, r.edx);
    uint32_t i;
    for (i = 0; i < 10; i++) if (rd32(g + 0x0174BBF0u + 8 * i) == r.esi) break;
    r.eax = i < 10 ? rd32(g + 0x0174BBF4u + 8 * i) : 0;
    r.ecx = rd32(g + 0x01A557C0u); r.edx = rd32(g + r.ecx);
    wr32(g + sp - 4, r.eax); r.eax = rd32(g + r.edx + 0x5C); wr32(g + sp - 8, 8);
    sp = icall(s, g, &r, sp - 8, 0x004204C1u, r.eax);
    for (i = 0; i < 10; i++) if (rd32(g + 0x0174BBF0u + 8 * i) == r.edi) break;
    r.eax = i < 10 ? rd32(g + 0x0174BBF4u + 8 * i) : 0;
    r.ecx = rd32(g + 0x01A557C0u); r.edx = rd32(g + r.ecx);
    wr32(g + sp - 4, r.eax); r.eax = rd32(g + r.edx + 0x5C); wr32(g + sp - 8, 9);
    sp = icall(s, g, &r, sp - 8, i < 10 ? 0x00420505u : 0x004204E4u, r.eax);
    put_regs(s, &r);
    wr32(s + N_ESP, sp + 4);
    NCOUNT(sa2v_native_ninja2_calls4[1]);
    return memory;
}

/* guest 0x00424480 (stdcall, one int argument, `ret 4`; ebx = the slot). Calls 0x424FB0(eax = a 4x4 frame buffer),
 * copies the 16 dwords to [0x1A557BC] + 3E8h + slot * 40h, calls the device wrapper's method +F0h twice
 * (0 / 1, 4 * slot + 0A0h, &matrix), stores (float)(arg + 0.5) (x87: PC24 rounds the sum to 24 bits) in the frame
 * and, for slot 0, calls method +F8h (0, 8Ch, &that float, 1). Registers out: as the last call leaves them, ESI/EDI
 * restored. ESP as the callees leave it, + 50h + 4 + 4. */
#ifndef NINJA2_DIFFTEST_FAKE_DRAW   /* the 0x42CAD0 difftest replaces these callees with recording fakes */
__attribute__((weak)) int sa2v_cf_424480(void *state, void *memory) { (void)state; (void)memory; return 0; }
void *sub_424480(void *state, uint32_t pc, void *memory) {
    (void)pc;
    if (sa2v_chunk_fuse && sa2v_cf_424480(state, memory)) return memory;
    const uint32_t SELF = 0x424480U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    wr32(g + E - 0x4C, r.esi); wr32(g + E - 0x50, r.edi);
    uint32_t sp = E - 0x50;
    r.eax = sp + 0x10;
    gcall(s, g, &r, sp, 0x0042448Eu, sub_424fb0, 0x00424FB0u);
    r.ecx = rd32(g + 0x01A557BCu);
    r.eax = r.ebx << 6;
    r.edi = r.eax + r.ecx + 0x3E8;
    for (int k = 0; k < 16; k++) wr32(g + r.edi + 4 * k, rd32(g + sp + 0x10 + 4 * k));
    r.ecx = 0; r.esi = sp + 0x50; r.edi += 0x40;
    r.ecx = rd32(g + 0x01A557C0u); r.edx = rd32(g + rd32(g + r.ecx) + 0xF0);
    r.eax = sp + 0x10;
    wr32(g + sp - 4, r.eax);
    r.esi = 4 * r.ebx + 0xA0;
    wr32(g + sp - 8, r.esi); wr32(g + sp - 0x0C, 0);
    sp = icall(s, g, &r, sp - 0x0C, 0x004244CAu, r.edx);
    r.ecx = rd32(g + 0x01A557C0u); r.eax = rd32(g + rd32(g + r.ecx) + 0xF0);
    r.edx = sp + 0x10;
    wr32(g + sp - 4, r.edx); wr32(g + sp - 8, r.esi); wr32(g + sp - 0x0C, 1);
    sp = icall(s, g, &r, sp - 0x0C, 0x004244E2u, r.eax);
    double v = (double)(int32_t)rd32(g + sp + 0x54) + 0.5;     /* the double at 0x904E98 */
    if (pc24(s)) v = r24(v);
    stf(g + sp + 0x0C, (float)v);
    if (r.ebx == 0) {
        r.ecx = rd32(g + 0x01A557C0u); r.edx = rd32(g + rd32(g + r.ecx) + 0xF8);
        wr32(g + sp - 4, 1);
        r.eax = sp - 4 + 0x10;
        wr32(g + sp - 8, r.eax); wr32(g + sp - 0x0C, 0x8C); wr32(g + sp - 0x10, r.ebx);
        sp = icall(s, g, &r, sp - 0x10, 0x00424511u, r.edx);
    }
    r.edi = rd32(g + sp); r.esi = rd32(g + sp + 4);
    put_regs(s, &r);
    wr32(s + N_ESP, sp + 8 + 0x48 + 8);
    NCOUNT(sa2v_native_ninja2_calls4[2]);
    return memory;
}
#endif

/* guest 0x0042AAB0, njSin-style table lookup (ecx = the angle; result in ST0; plain `ret`). index = (angle >> 4)
 * & 0FFFh, quadrant = index & 0C00h, frac = angle & 15; the quarter-wave tables around 0x8AAF88..0x8B0F88 give
 * a = T(index) and, when frac != 0, b = T(index + 1) (negated in quadrants 800h/C00h); the result is a (frac 0) or
 * a + (b - a) * (frac * 0.0625) with float rounding at the guest's float stores (PC24: each step 24 bits; PC53:
 * the last multiply-add in double). Registers out: EAX/ECX/EDX as the guest leaves them (see the code); the result
 * is pushed on the x87 stack. */
void *sub_42aab0(void *state, uint32_t pc, void *memory) {   /* the body: trig_sin (sa2v_native_trig.h) */
    (void)pc;
    const uint32_t SELF = 0x42AAB0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    uint32_t eax, ecx, edx;
    const float res = trig_sin(g, E, rd32(s + N_ESI), rd32(s + N_ECX), pc24(s), &eax, &ecx, &edx);
    x87_push(s, (double)res);
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls4[3]);
    return memory;
}

/* fistp m32 with the rounding control forced to truncate: the integer, or the x87 "integer indefinite" */
static inline uint32_t fist_trunc(double v) {
    return (v > -2147483649.0 && v < 2147483648.0) ? (uint32_t)(int32_t)v : 0x80000000u;
}

/* guest 0x0042DA00, colour clamp and pack (ecx -> 4 floats, edx -> 4 bytes; plain `ret`). Each float c is replaced
 * by 1.0 if 1 < c, by 0.0 (the float at 0x8AF004) if c < 0, else kept (a NaN kept, quieted, as fld/fst do); then
 * bytes edx[3], [0], [1], [2] = low byte of trunc(c0, c1, c2, c3 * 255.0) (the double at 0x905028; PC24 rounds the
 * product to 24 bits first; an invalid conversion gives 80000000h, byte 0). Registers out: EAX = the x87 control
 * word | 0C00h, ECX = the last byte, EDX unchanged. */
void *sub_42da00(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42DA00U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), C = rd32(s + N_ECX), D = rd32(s + N_EDX);
    const float zero = ldf(g + 0x008AF004u);
    float v[4];
    for (int k = 0; k < 4; k++) {
        const float c = ldf(g + C + 4 * k);
        uint32_t b;
        if (1.0f < c) b = 0x3F800000u;
        else if (0.0f > c) b = x87_quiet(fbits(zero));
        else b = x87_quiet(fbits(c));
        wr32(g + C + 4 * k, b);
        memcpy(&v[k], &b, 4);
    }
    const int p24 = pc24(s);
    static const int pos[4] = {3, 0, 1, 2};
    uint32_t last = 0;
    for (int k = 0; k < 4; k++) {
        double x = (double)v[k] * 255.0;
        if (p24) x = r24(x);
        last = fist_trunc(x) & 0xFFu;
        g[D + pos[k]] = (u8)last;
    }
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    wr32(s + N_EAX, (uint32_t)cw | 0x0C00u);
    wr32(s + N_ECX, last);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls4[4]);
    return memory;
}

/* guest 0x0041FA60, material render states (cdecl, one argument; edi -> the material; plain `ret`). The material's
 * five dwords (or the overrides at 0x1A557A8.. selected by the bits of the byte [0x1A557A4]) are mapped through the
 * tables at 0x174BC40 (3 {key, value}) and 0x174BC58 (6 {key, value}) into [0x1A557BC] + 62Ch/630h/620h/624h
 * (argument > 1: 62Ch = 3, 638h = 0, 630h = 3), [+63Ch] = the material's first dword; then the device wrapper's
 * method +ECh(1, argument, first dword, &[+620h]) (callee-cleanup), then 0x4243F0(eax = edx = texture
 * [[0x1A55790] + 4 * index] or 0) if the material's [+18h] != -1, else ([0x1AF1960] &= ~4, and if that changed,
 * 0x41B1F0(1) and 0x41B1F0([0x1A5579C])). Registers out: ECX/EBX/EBP/ESI from the frame (ECX = the value pushed on
 * entry), EAX/EDX as the callees leave them. */
gfn sub_4243f0, sub_41b1f0;
__attribute__((weak)) int sa2v_cf_41fa60h(void *state, void *memory) { (void)state; (void)memory; return 0; }   /* chunk_fuse>=5 (sa2v_chunkfuse.c): cdw_41fa60 on the direct route */
/* lst_fa (branch native-lst, sa2v_lstfa.inc in sa2v_chunkdraw.c): run.cfg lst_fa= 0 off, 1 the lean 0x41FA60 (land_nat3's state-8 tail), 2 verify;
 * nl_time > 0 times every call. Key off and timer off: one OR of two loads, a test, a direct call of the old entry below. */
int sa2v_lst_fa;
__attribute__((weak)) int sa2v_nl_time;                  /* (strong: sa2v_nltime.c; weak here keeps this file linkable on its own, as sa2v_chunk_fuse above) */
void *sa2v_41fa60_old(void *state, uint32_t pc, void *memory);
__attribute__((weak)) void *sa2v_lfa_41fa60(void *state, uint32_t pc, void *memory) { return sa2v_41fa60_old(state, pc, memory); }
void *sub_41fa60(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect((sa2v_lst_fa != 0) | (sa2v_nl_time > 0), 0)) return sa2v_lfa_41fa60(state, pc, memory);
    return sa2v_41fa60_old(state, pc, memory);
}
void *sa2v_41fa60_old(void *state, uint32_t pc, void *memory) {
    (void)pc;
    if (sa2v_chunk_fuse >= 5 && sa2v_cf_41fa60h(state, memory)) return memory;
    const uint32_t SELF = 0x41FA60U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    wr32(g + E - 4, r.ecx);
    const uint8_t al = g[0x01A557A4u];
    r.eax = (r.eax & 0xFFFFFF00u) | al;
    r.ecx = rd32(g + 0x01A557A8u);
    wr32(g + E - 8, r.ebx);
    r.ebx = rd32(g + r.edi);
    wr32(g + E - 0x0C, r.ebp); wr32(g + E - 0x10, r.esi);
    if (!(al & 1)) r.ecx = rd32(g + r.edi + 4);
    r.edx = (al & 2) ? rd32(g + 0x01A557ACu) : rd32(g + r.edi + 8);
    r.esi = (al & 4) ? rd32(g + 0x01A557B0u) : rd32(g + r.edi + 0x0C);
    r.ebp = (al & 8) ? rd32(g + 0x01A557B4u) : rd32(g + r.edi + 0x10);
    uint32_t i;
    if ((int32_t)rd32(g + E + 4) > 1) {
        r.ecx = rd32(g + 0x01A557BCu);
        r.eax = 3;
        wr32(g + r.ecx + 0x62C, r.eax); wr32(g + r.ecx + 0x638, 0);
    } else {
        for (i = 0; i < 3; i++) if (rd32(g + 0x0174BC40u + 8 * i) == r.ecx) break;
        r.eax = i < 3 ? rd32(g + 0x0174BC44u + 8 * i) : 0;
        r.ecx = rd32(g + 0x01A557BCu);
        wr32(g + r.ecx + 0x62C, r.eax);
        for (i = 0; i < 3; i++) if (rd32(g + 0x0174BC40u + 8 * i) == r.edx) break;
        r.eax = i < 3 ? rd32(g + 0x0174BC44u + 8 * i) : 0;
    }
    wr32(g + r.ecx + 0x630, r.eax);
    for (i = 0; i < 6; i++) if (rd32(g + 0x0174BC58u + 8 * i) == r.esi) break;
    r.eax = i < 6 ? rd32(g + 0x0174BC5Cu + 8 * i) : 0;
    r.edx = r.ecx + 0x620;
    wr32(g + r.edx, r.eax);
    for (i = 0; i < 6; i++) if (rd32(g + 0x0174BC58u + 8 * i) == r.ebp) break;
    r.eax = i < 6 ? rd32(g + 0x0174BC5Cu + 8 * i) : 0;
    uint32_t sp = E - 0x10;
    wr32(g + sp - 4, r.edx);
    r.edx = rd32(g + sp - 4 + 0x18);
    wr32(g + r.ecx + 0x624, r.eax);
    wr32(g + r.ecx + 0x63C, r.ebx);
    r.ecx = rd32(g + 0x01A557C0u);
    r.eax = rd32(g + rd32(g + r.ecx) + 0xEC);
    wr32(g + sp - 8, r.ebx); wr32(g + sp - 0x0C, r.edx); wr32(g + sp - 0x10, 1);
    sp = icall(s, g, &r, sp - 0x10, 0x0041FB66u, r.eax);
    r.eax = rd32(g + r.edi + 0x18);
    if (r.eax != 0xFFFFFFFFu) {
        r.ecx = rd32(g + 0x01A55790u);
        if (r.ecx) { r.eax = rd32(g + r.ecx + 4 * r.eax); r.edx = r.eax; gcall(s, g, &r, sp, 0x0041FB82u, sub_4243f0, 0x004243F0u); }
        else { r.eax = 0; r.edx = 0; gcall(s, g, &r, sp, 0x0041FBBDu, sub_4243f0, 0x004243F0u); }
    } else {
        r.eax = rd32(g + 0x01AF1960u);
        r.esi = rd32(g + 0x01A5579Cu);
        r.ecx = r.eax;
        r.eax &= ~4u;
        wr32(g + 0x01AF1960u, r.eax);
        if (r.ecx != r.eax) {
            r.eax = 1; gcall(s, g, &r, sp, 0x0041FBE5u, sub_41b1f0, 0x0041B1F0u);
            r.eax = r.esi; gcall(s, g, &r, sp, 0x0041FBECu, sub_41b1f0, 0x0041B1F0u);
        }
    }
    r.esi = rd32(g + sp); r.ebp = rd32(g + sp + 4); r.ebx = rd32(g + sp + 8); r.ecx = rd32(g + sp + 12);
    put_regs(s, &r);
    wr32(s + N_ESP, sp + 16 + 4);
    NCOUNT(sa2v_native_ninja2_calls4[5]);
    return memory;
}

/* guest 0x005FA060 (eax = an index; plain `ret`; EBP frame aligned to 8). For each of the [table + 20h*index + 4]
 * entries j (table = [0x1DB0FD4], entry stride 2Ch from [table + 20h*index]) and each of the 64 slots at
 * 0x1DB0100 (stride 10h: state at +0, a value at +4, a limit at +8, a counter at +0Ch): if the slot's state is 1
 * and the entry's first dword equals [[0x204FE34] + 4*slot], a record {entry dwords 0, 1, 2, the float
 * [0x1DB0FC4], 0x5F8FD0(&entry) (cdecl), the entry's +24h, the slot value} is built in the frame and passed to
 * 0x601F90 (cdecl); the slot's counter is incremented and the slot switched off (state 0) once it exceeds the
 * limit. Registers out: EAX/ECX/EDX as the guest leaves them; EBX/ESI/EDI/EBP restored. */
gfn sub_5f8fd0, sub_601f90;
void *sub_5fa060(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x5FA060U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    const uint32_t B = E - 4;
    wr32(g + B, r.ebp);
    r.ebp = B;
    const uint32_t A = B & ~7u, S = A - 0x38;
    wr32(g + A - 0x30, r.ebx); wr32(g + A - 0x34, r.esi); wr32(g + A - 0x38, r.edi);
    r.edi = r.eax << 5;
    r.eax = rd32(g + 0x01DB0FD4u);
    r.ebx = 0;
    wr32(g + S + 0x10, r.ebx);
    if ((int32_t)rd32(g + r.edi + r.eax + 4) > 0) {
        do {
            wr32(g + S + 0x0C, 0);
            for (r.esi = 0x01DB010Cu; (int32_t)r.esi < 0x01DB050C; r.esi += 0x10) {
                if (rd32(g + r.esi - 0x0C) == 1) {
                    r.ecx = rd32(g + 0x01DB0FD4u); r.edx = rd32(g + r.edi + r.ecx);
                    r.eax = rd32(g + r.ebx + r.edx);
                    r.ecx = rd32(g + 0x0204FE34u); r.edx = rd32(g + S + 0x0C);
                    if (r.eax == rd32(g + r.edx + r.ecx)) {
                        r.eax = rd32(g + 0x01DB0FD4u);
                        const uint32_t fb = x87_quiet(rd32(g + 0x01DB0FC4u));
                        r.ecx = rd32(g + r.edi + r.eax);
                        wr32(g + S + 0x20, fb);
                        r.edx = rd32(g + r.ebx + r.ecx);
                        r.eax = r.ebx + r.ecx;
                        r.ecx = rd32(g + r.eax + 4);
                        wr32(g + S + 0x14, r.edx);
                        r.edx = rd32(g + r.eax + 8);
                        wr32(g + S - 4, r.eax);
                        wr32(g + S + 0x18, r.ecx); wr32(g + S + 0x1C, r.edx);
                        gcall(s, g, &r, S - 4, 0x005FA0E8u, sub_5f8fd0, 0x005F8FD0u);
                        wr32(g + S + 0x24, r.eax);
                        r.eax = rd32(g + 0x01DB0FD4u); r.ecx = rd32(g + r.edi + r.eax);
                        r.edx = rd32(g + r.ecx + r.ebx + 0x24);
                        r.eax = rd32(g + r.esi - 8);
                        r.ecx = S + 0x14;
                        wr32(g + S - 4, r.ecx);
                        wr32(g + S + 0x28, r.edx); wr32(g + S + 0x2C, r.eax);
                        gcall(s, g, &r, S - 4, 0x005FA110u, sub_601f90, 0x00601F90u);
                        wr32(g + r.esi, rd32(g + r.esi) + 1);
                        r.eax = rd32(g + r.esi);
                        if ((int32_t)r.eax > (int32_t)rd32(g + r.esi - 4)) wr32(g + r.esi - 0x0C, 0);
                    }
                }
                wr32(g + S + 0x0C, rd32(g + S + 0x0C) + 4);
            }
            r.eax = rd32(g + S + 0x10) + 1;
            r.edx = rd32(g + 0x01DB0FD4u);
            r.ebx += 0x2C;
            wr32(g + S + 0x10, r.eax);
        } while ((int32_t)r.eax < (int32_t)rd32(g + r.edi + r.edx + 4));
    }
    r.edi = rd32(g + S); r.esi = rd32(g + S + 4); r.ebx = rd32(g + S + 8);
    r.ebp = rd32(g + B);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls4[6]);
    return memory;
}

/* guest 0x0042CAD0, the polygon chunk interpreter (cdecl (chunk stream, flag), plain `ret`; EBP frame aligned to 8,
 * 0xE0 bytes). Walks 16-bit chunk words until FFh: types 1 (blend bits to [0x25F0264] unless [0x25F02D8] & 8000h),
 * 4 (stores the stream position in the table 0x2670340 and returns), 5 (recursion into a stored stream, with
 * [0x25F0108] counted), 8-0Fh (0x42C4D0 / 0x42C5B0, one data word), 10h-3Fh (material: 0x42C3F0, data skipped),
 * 40h-FEh (strips: the material word decoded into [0x1A55838]/[0x1A5583C] with 0x42C730/0x42CA20, strip groups
 * collected in the frame (count = arg >> 14) and drawn by 0x42F0B0/0x42F2B0/0x42F3C0 (40h) or 0x42E1E0/0x42E750/
 * 0x42E910 (41h/42h) after 0x56E470/0x56E4D0/0x424480/0x42C660/0x41FC30/0x41FCA0 set-up), exactly as the guest's
 * branches (see the comments at each step). Registers out: as the guest leaves them; EBX/ESI/EDI/EBP from the frame. */
#ifndef NINJA2_DIFFTEST_NO_CAD0   /* the main difftest binary leaves 0x42CAD0 out (it has its own binary) */
/* Strip draw hook (NULL = none): called with phase 0 right before a strip group of type 40h..42h is drawn (0x42CCE4,
 * flags = the strip header's flag byte | the texture id of the last TID chunk << 8) and with phase 1 after it (0x42CEC2). Set by sa2v_skins.c: backface culling
 * of skinned player models built for it (inverted-hull cel shading, docs/SKINS.md). Touches no register of `r`. */
void (*sa2v_cnk_strip_hook)(void *state, void *memory, unsigned type, unsigned flags, int phase);
static unsigned cnk_hook_tid;   /* texture id of the last tiny TID chunk (flags bits 8..20 of the strip hook) */
gfn sub_42e1e0, sub_42e750, sub_424480;
gfn sub_42cad0, sub_42c4d0, sub_42c5b0, sub_42c3f0, sub_42c730, sub_42ca20, sub_56e4d0, sub_42f0b0, sub_42c660,
    sub_41fc30, sub_42e910, sub_41fca0, sub_42f2b0, sub_56e470, sub_42f3c0;
extern int sa2v_cdw_route_42c730(void *state, void *memory, uint32_t ebx, uint32_t S) __attribute__((weak));
extern int sa2v_cdw_route_42ca20(void *state, void *memory, uint32_t ebx, uint32_t S) __attribute__((weak));
extern int sa2v_cdw_route_42c4d0(void *state, void *memory, uint32_t tid_word, uint32_t cx_word, uint32_t S) __attribute__((weak));
/* anim replay class C (sa2v_animreplay_b.c): while a walk is recorded / verified, the walker's other strip drawers go through these wrappers
 * (entry phase 0 / exit phase 1, drawer id 1 0x42F2B0, 2 0x42F3C0, 3 0x42F0B0, 4 0x42E750, 5 0x42E910; 0x42E1E0 = id 0 through sa2v_arb_strip_fn). */
void (*sa2v_arb_draw_fn)(void *state, void *memory, int phase, int id);
#define ARBW(id_, fn_) static void *arbw_##fn_(void *s_, uint32_t pc_, void *g_) { void (*const f_)(void *, void *, int, int) = sa2v_arb_draw_fn; \
    if (f_) f_(s_, g_, 0, id_); void *r_ = fn_(s_, pc_, g_); if (f_) f_(s_, g_, 1, id_); return r_; }
ARBW(1, sub_42f2b0) ARBW(2, sub_42f3c0) ARBW(3, sub_42f0b0) ARBW(4, sub_42e750) ARBW(5, sub_42e910)
#define ARBD(fn_) (__builtin_expect(sa2v_arb_draw_fn != NULL, 0) ? arbw_##fn_ : fn_)
/* The current-matrix group of a 40h-flagged strip (id 6: type 40h, 0x42CE0F..0x42CE47 before 0x42F2B0; id 7: types 41h / 42h, 0x42CD03..0x42CD25
 * before 0x42F0B0): 0x56E4D0, the current matrix [0x1AF14E0] copied to the frame, 0x424480 (slot 0) and, id 6 only, 0x41FCA0 when [0x1AEDE08] != 0.
 * Its input is the live matrix, so class C keeps it live like a drawer: the hook sees the walker's registers and ESP = S - 0Ch (a drawer's entry ESP at
 * this level); sa2v_arb_mgroup is the same group for the replay (plain guest calls: chunk_fuse's routes are exact twins of them). */
#define ARB_GRP(ph_, id_) do { void (*const f_)(void *, void *, int, int) = sa2v_arb_draw_fn; \
    if (__builtin_expect(f_ != NULL, 0)) { const uint32_t e_ = rd32(s + N_ESP); put_regs(s, &r); wr32(s + N_ESP, S - 0x0Cu); f_(s, g, ph_, id_); wr32(s + N_ESP, e_); } } while (0)
uint32_t sa2v_arb_route;   /* set at each strip of a recorded walk: 1 plain 0x42E1E0 route, 2 the 0x42E750 route (r.edx = 0, [0x19346DC] bit 1), 4 the skin hook could act; 80h fresh */
/* the walker's NCX test at a strip (0x42CAD0 above its drawers): an engaged NCX call leaves the engine at a strip that is not on its route */
void sa2v_arb_ncx_route(uint32_t rt) {
    if (sa2v_ncx_top == NULL) return;
    const int x750 = sa2v_ncx_top->k750 && sa2v_cpk_e750 == 1;
    if (!((x750 ? (rt & 2u) : (rt & 1u)) && !(rt & 4u))) sa2v_ncx_other_drawer();
}
void sa2v_arb_mgroup(void *state, void *memory, int id) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    regs r; get_regs(s, &r);
    const uint32_t S = rd32(s + N_ESP) + 0x0Cu, SELF = 0x42CAD0U;
    if (id == 6) {
        gcall(s, g, &r, S, 0x0042CE14u, sub_56e4d0, 0x0056E4D0u);
        for (int k = 0; k < 16; k++) wr32(g + S + 0xA0 + 4 * k, rd32(g + 0x01AF14E0u + 4 * k));
        r.ecx = 0; r.esi = 0x01AF1520u; r.edi = S + 0xE0;
        wr32(g + S - 4, 1);
        r.edx = S + 0xA0;
        r.ebx = 0;
        gcall(s, g, &r, S - 4, 0x0042CE37u, sub_424480, 0x00424480u);
        if (rd32(g + 0x01AEDE08u) != r.ebx) {
            wr32(g + S - 4, 3); wr32(g + S - 8, r.ebx);
            gcall(s, g, &r, S - 8, 0x0042CE47u, sub_41fca0, 0x0041FCA0u);
        }
    } else {
        gcall(s, g, &r, S, 0x0042CD08u, sub_56e4d0, 0x0056E4D0u);
        for (int k = 0; k < 16; k++) wr32(g + S + 0x60 + 4 * k, rd32(g + 0x01AF14E0u + 4 * k));
        r.ecx = 0; r.esi = 0x01AF1520u; r.edi = S + 0xA0;
        wr32(g + S - 4, 1);
        r.edx = S + 0x60;
        r.ebx = 0;
        gcall(s, g, &r, S - 4, 0x0042CD25u, sub_424480, 0x00424480u);
    }
    put_regs(s, &r); wr32(s + N_ESP, S - 0x0Cu);
}
#ifdef SA2V_STRIPPROF
static inline int sp_leaf_id(uint32_t va) {
    switch (va) { case 0x424480: return 40; case 0x56E4D0: return 41; case 0x56E470: return 42; case 0x42F2B0: return 43; case 0x42F0B0: return 44; case 0x42F3C0: return 45;
    case 0x42E750: return 46; case 0x42E910: return 47; case 0x41FCA0: return 48; case 0x41FC30: return 49; case 0x42C660: return 50; case 0x42C4D0: return 51;
    case 0x42C5B0: return 52; case 0x42C3F0: return 53; case 0x42C730: return 54; case 0x42CA20: return 55; case 0x42E1E0: return 56; default: return 57; }
}
#undef gcall
#define gcall(s, g, r, esp, ret, f, va) do { const uint64_t t_ = SPR_NOW(); gcall_f(s, g, r, esp, ret, f, va, SELF); SPR_ADD(sp_leaf_id(va), SPR_NOW() - t_); } while (0)
#endif
/* chunk_fuse (sa2v_chunkfuse.c, run.cfg chunk_fuse=0/1/2): the three constant-upload leaves 0x56E4D0 / 0x56E470 / 0x424480 called without the
 * guest-call protocol and with their uploads on chunkdraw's direct route (unchanged ones not issued); 2 = each compared with the reference.
 * Not taken (device methods not the known wrappers, arguments outside the exact range) = the guest call as before. Counters: sa2v_cf_an. */
/* chunk_fuse>=3: before a slot-reading strip drawer (0x42E750 kind 0, 0x42F2B0 / 0x42F3C0 kind 1) wait only for the vertex-job ops that write the slots its strip list
 * references (sa2v_vtxjob.c sync_range), not for the whole queue. The scan follows the drawers' own list walk: [S+10h] = strip count (bits 0-13) | skip << 14 (bits 14-15),
 * per strip an int16 count (|count| entries, 0 / over 8192 total / a negative index = full sync), per entry an int16 vertex index at the entry start, entry stride
 * 6 + 2 * skip (0x42E750: index, u, v) or 2 + 2 * skip (0x42F2B0 / 0x42F3C0: index, skipped words); the slot is vb + 20h * index, vb = [B+0Ch]. chunk_fuse=4
 * checks it: a hash of every referenced slot (bytes 0..1Bh, what the drawers read) after the range sync and again after a full sync must agree. */
static int cf_vscan2(const u8 *g, uint32_t list, uint32_t cw, uint32_t vb, int kind, uint32_t *lo, uint32_t *hi, uint64_t *hash, uint32_t *end);
/* cpk_cache (sa2v_chunkpkt.c; weak: host difftests link this file alone) */
extern int sa2v_cpk_cache __attribute__((weak));
int sa2v_cpk_vrange(const uint8_t *g, int kind, uint32_t list, uint32_t cw, uint32_t vb, uint32_t *lo, uint32_t *hi,
                    int (*scan)(const uint8_t *, uint32_t, uint32_t, uint32_t, int, uint32_t *, uint32_t *, uint32_t *)) __attribute__((weak));
static int cf_vscan(const u8 *g, uint32_t list, uint32_t cw, uint32_t vb, int kind, uint32_t *lo, uint32_t *hi, uint64_t *hash) { return cf_vscan2(g, list, cw, vb, kind, lo, hi, hash, NULL); }
static int cf_vscan_end(const uint8_t *g, uint32_t list, uint32_t cw, uint32_t vb, int kind, uint32_t *lo, uint32_t *hi, uint32_t *end) { return cf_vscan2(g, list, cw, vb, kind, lo, hi, NULL, end); }
static int cf_vscan2(const u8 *g, uint32_t list, uint32_t cw, uint32_t vb, int kind, uint32_t *lo, uint32_t *hi, uint64_t *hash, uint32_t *end) {
    const uint32_t n = cw & 0x3FFFu, skip = (cw >> 14) & 3u, stride = (kind ? 2u : 6u) + 2u * skip;
    int32_t mn = 0x7FFFFFFF, mx = -1; uint32_t total = 0, p = list;
    uint64_t h = 1469598103934665603ull;
    if (!n) return 0;
    for (uint32_t k = 0; k < n; k++) {
        int32_t c = (int32_t)(int16_t)rd16z(g + p); p += 2;
        if (c < 0) c = -c;
        if (c == 0 || total + (uint32_t)c > 8192u) return 0;
        total += (uint32_t)c;
        for (int32_t i = 0; i < c; i++, p += stride) {
            const int32_t ix = (int16_t)rd16z(g + p);
            if (ix < 0) return 0;
            if (ix < mn) mn = ix;
            if (ix > mx) mx = ix;
            if (hash) { const u8 *q = g + vb + ((uint32_t)ix << 5); for (int b = 0; b < 0x1C; b += 4) h = (h ^ rd32(q + b)) * 1099511628211ull; }
        }
    }
    *lo = vb + ((uint32_t)mn << 5); *hi = vb + (((uint32_t)mx + 1u) << 5);
    if (hash) *hash = h;
    if (end) *end = p;
    return 1;
}
#if !defined(__arm__) && !defined(__vita__)
uint64_t sa2v_cf_vscan_host[4];   /* host census (tools/cpkcache): range scans, ns in them (sa2v_cpk_clock) */
extern uint64_t (*sa2v_cpk_clock)(void) __attribute__((weak));
#endif
static void cf_vsync(const u8 *g, int cfk, int kind, uint32_t list, uint32_t cw, uint32_t vb) {
    const sa2v_vj_hooks *vj = sa2v_vj_hooks_p;
    if (!vj) return;
    if (&sa2v_cpk_cache && sa2v_cpk_cache && cfk != 4 && cfk != 6) {   /* cpk_cache: the range through the sealed cache (sa2v_chunkpkt.c sa2v_cpk_vrange) */
        uint32_t lo, hi;
#if !defined(__arm__) && !defined(__vita__)
        const uint64_t t0 = &sa2v_cpk_clock && sa2v_cpk_clock ? sa2v_cpk_clock() : 0;
#endif
        const int ok = sa2v_cpk_vrange(g, kind, list, cw, vb, &lo, &hi, cf_vscan_end);
#if !defined(__arm__) && !defined(__vita__)
        if (t0) { sa2v_cf_vscan_host[0]++; sa2v_cf_vscan_host[1] += sa2v_cpk_clock() - t0; }
#endif
        sa2v_cf_an[8]++;
        if (!ok || !vj->sync_range) { sa2v_cf_an[9]++; vj->sync(); return; }
        vj->sync_range(lo, hi); return;
    }
#if !defined(__arm__) && !defined(__vita__)
    if (&sa2v_cpk_clock && sa2v_cpk_clock && cfk != 4 && cfk != 6) {
        uint32_t lo, hi; const uint64_t t0 = sa2v_cpk_clock(); const int ok = cf_vscan(g, list, cw, vb, kind, &lo, &hi, NULL);
        sa2v_cf_vscan_host[0]++; sa2v_cf_vscan_host[1] += sa2v_cpk_clock() - t0;
        sa2v_cf_an[8]++;
        if (!ok || !vj->sync_range) { sa2v_cf_an[9]++; vj->sync(); return; }
        vj->sync_range(lo, hi); return;
    }
#endif
    uint32_t lo, hi; uint64_t h1 = 0, h2 = 0;
    const int ver = cfk == 4 || cfk == 6;
    sa2v_cf_an[8]++;
    if (!cf_vscan(g, list, cw, vb, kind, &lo, &hi, ver ? &h1 : NULL) || !vj->sync_range) { sa2v_cf_an[9]++; vj->sync(); return; }
    if (!ver) { vj->sync_range(lo, hi); return; }
    vj->sync_range(lo, hi);
    cf_vscan(g, list, cw, vb, kind, &lo, &hi, &h1);          /* (after the range sync) */
    vj->sync();
    cf_vscan(g, list, cw, vb, kind, &lo, &hi, &h2);          /* (after everything is done) */
    sa2v_cf_an[10]++;
    if (h1 != h2) sa2v_cf_an[11]++;
}
#define CF_VSYNC(kind, list) do { if (cfk >= 3) cf_vsync(g, cfk, kind, list, rd32(g + S + 0x10), rd32(g + B + 0x0C)); else VJ_SYNC(); } while (0)
#define CF_LEAF(k, esp, ret, f, va) do { if (!(cfk && sa2v_cf_leaf(s, g, &r, esp, ret, k))) { cf_miss = 1; gcall(s, g, &r, esp, ret, f, va); } } while (0)

/* ---- nce_walk (sa2v_nce.h): the restricted twin of the chunk loop below for a served call ---------------------------------------------------------------------------------------
 * Grammar (sa2v_nce_walk_ok: model walk_ok at build, plist bytes hashed per call, [25F02D8] bit 800h clear, [19346DC] bit 2 set, no chunk_merge, no strip hook): chunk types 0 1 2 3 6 7,
 * tiny 8..Fh, 10h..3Fh, strips 41h / 42h without the skin bit and with no extra pass bits, end 00FFh. The statements per chunk are the loop's own (copied), without the analytics, merge,
 * skin / multi-pass and 0x40 / 0x42E1E0 branches. nce_walk=2: the stock loop runs for real while its leaf sites log an event (kind, args); then the guest-visible state is put back to its
 * start, this twin runs DRY (leaf calls not made, same events logged, same stores), and the event lists plus the walker's own state (globals, S frame cells) are compared; the stock result is
 * put back. kinds: 1 0x42C4D0 (eax, arg), 2 0x42C3F0 (ptr, arg), 3 0x42C730 (ebx), 4 0x42CA20 (ebx), 5 0x56E4D0, 6 0x424480, 7 strip draw (cw, [B+0Ch], list). */
static uint32_t nw_lg[2][192][4]; static unsigned nw_ln[2]; static int nw_cur = -1;
#define NW_EV(k, a, b, c) do { if (__builtin_expect(nw_cur >= 0, 0) && nw_ln[nw_cur] < 192) { uint32_t *e_ = nw_lg[nw_cur][nw_ln[nw_cur]++]; e_[0] = (k); e_[1] = (a); e_[2] = (b); e_[3] = (c); } } while (0)
static void nce_walk_twin(u8 *s, u8 *g, regs r, const uint32_t S, const uint32_t B, const int cfk, const int dry) {
    const uint32_t SELF = 0x42CAD0U; int cf_miss = 0; (void)cf_miss;
#define CX ((uint16_t)r.ecx)
#define DI ((uint16_t)r.edi)
#define SETCX(v) (r.ecx = (r.ecx & 0xFFFF0000u) | (uint16_t)(v))
    if (CX == 0xFF) return;
    goto top2;
    for (;;) {
        SETCX(rd16z(g + S + 0x0C));
top2:
        r.edi = r.eax & 0xFF;
        r.esi += 2;
        if ((int16_t)DI < 8) {
            if (DI == 1) {
                r.edx = 0;
                if (!(rd32(g + 0x025F02D8u) & 0x8000)) { r.eax &= 0x3F00; wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8); wr32(g + 0x025F0264u, r.eax); }
            }
        } else if ((int16_t)DI < 0x10) {
            NCE_T0();
            r.eax = rd16s(g + r.esi);
            if (DI == 8 || DI == 9) cnk_hook_tid = r.eax & 0x1FFFu;
            r.ecx = (uint32_t)(int32_t)(int16_t)CX;
            wr32(g + S - 4, r.ecx);
            NW_EV(1, r.eax, r.ecx, 0);
            if (!dry) { { const uint32_t r4_[4] = { r.ebx, r.esi, r.edi, r.ebp }; const int sk_ = sa2v_nce_top ? sa2v_nce_lm_dec(sa2v_nce_top, NCE_LM_4D0, r.eax, r.ecx, r4_) : 0; if (sk_) sa2v_nce_lm_replay(g, NCE_LM_4D0); else { NCE_T0(); if (!(&sa2v_cdw_route_42c4d0 && sa2v_cdw_route_42c4d0(s, g, r.eax, r.ecx, S))) gcall(s, g, &r, S - 4, 0x0042CBA7u, sub_42c4d0, 0x0042C4D0u); NCE_T1(8); if (sa2v_nce_top) { const uint32_t o_[4] = { r.ebx, r.esi, r.edi, r.ebp }; sa2v_nce_lm_done(sa2v_nce_top, NCE_LM_4D0, o_); } } }   /* NCE: memoised on its input chain + footprint (nce_l4d0) */   /* (0x42C4D0 is never elided: verify showed it changes the device for ~7 % of repeated groups: texture state not covered by the signature) */ }
            r.esi += 2;
            NCE_T1(49);
        } else if ((int16_t)DI < 0x40) {
            NCE_T0();
            r.edi = rd16s(g + r.esi);
            r.esi += 2;
            if (!(rd32(g + 0x025F02D8u) & 0x8000)) { r.eax &= 0x3F00; wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8); wr32(g + 0x025F0264u, r.eax); }
            r.edx = (uint32_t)(int32_t)(int16_t)CX;
            wr32(g + S - 4, r.edx);
            r.ecx = r.esi;
            NW_EV(2, r.esi, r.edx, 0);
            if (!dry) { if (!NCE_LEAF()) { const uint32_t r4_[4] = { r.ebx, r.esi, r.edi, r.ebp }; const int sk_ = sa2v_nce_top ? sa2v_nce_lm_dec(sa2v_nce_top, NCE_LM_3F0, r.esi, r.edx, r4_) : 0; if (!sk_) { const int lv_ = sa2v_nce_top ? sa2v_nce_lv_begin(sa2v_nce_top) : 0; NCE_T0(); CF_LEAF(4, S - 4, 0x0042CBF3u, sub_42c3f0, 0x0042C3F0u); NCE_T1(9); if (lv_) sa2v_nce_lv_end(sa2v_nce_top, 1); if (sa2v_nce_top) { const uint32_t o_[4] = { r.ebx, r.esi, r.edi, r.ebp }; sa2v_nce_lm_done(sa2v_nce_top, NCE_LM_3F0, o_); } } }   /* NCE: nce_l3f0 memo */ }
            r.eax = r.esi + 2 * r.edi;
            wr32(g + B + 8, r.eax);
            r.esi = r.eax;
            NCE_T1(50);
        } else {
            NCE_T0();
            r.edx = rd16z(g + r.esi);
            r.esi += 2;
            wr32(g + S + 0x18, r.edx);
            r.edx = rd16s(g + r.esi);
            wr32(g + S + 0x10, r.edx);
            r.esi += 2;
            wr32(g + B + 8, r.esi);
            SETCX((uint16_t)((int16_t)CX >> 8));
            r.ebx = (uint32_t)(int32_t)(int16_t)CX;
            r.eax = r.ebx ^ rd32(g + 0x01A55838u);
            { const uint16_t w = CX; memcpy(g + S + 0x0C, &w, 2); }
            r.eax |= rd32(g + 0x01A5583Cu);
            wr32(g + 0x01A55838u, r.ebx);
            wr32(g + 0x01A5583Cu, 0);
            if (r.eax & 1) { NW_EV(3, r.ebx, 0, 0); if (!dry) { if (r.eax & 1) { const int sk_ = sa2v_nce_top ? sa2v_nce_l730_dec(sa2v_nce_top, r.ebx) : 0; if (!sk_) { NCE_T0(); if (!(&sa2v_cdw_route_42c730 && sa2v_cdw_route_42c730(s, g, r.ebx, S))) gcall(s, g, &r, S, 0x0042CC9Eu, sub_42c730, 0x0042C730u); NCE_T1(6); if (sa2v_nce_top) sa2v_nce_l730_done(sa2v_nce_top, 1); } }   /* NCE: memoised on its globals + footprint */   /* (0x42C730 uploads the light vectors through the instance matrix: never elided) */ } }
            r.ebx |= rd32(g + 0x01A5583Cu);
            wr32(g + S - 4, r.ebx);
            NW_EV(4, r.ebx, 0, 0);
            if (!dry) { if (!NCE_LEAF()) { const uint32_t r4_[4] = { r.ebx, r.esi, r.edi, r.ebp }; const int sk_ = sa2v_nce_top ? sa2v_nce_lm_dec(sa2v_nce_top, NCE_LM_CA20, r.eax, r.ebx, r4_) : 0; if (!sk_) { const int lv_ = sa2v_nce_top ? sa2v_nce_lv_begin(sa2v_nce_top) : 0; NCE_T0(); if (!(&sa2v_cdw_route_42ca20 && sa2v_cdw_route_42ca20(s, g, r.ebx, S))) gcall(s, g, &r, S - 4, 0x0042CCAAu, sub_42ca20, 0x0042CA20u); NCE_T1(7); if (lv_) sa2v_nce_lv_end(sa2v_nce_top, 2); if (sa2v_nce_top) { const uint32_t o_[4] = { r.ebx, r.esi, r.edi, r.ebp }; sa2v_nce_lm_done(sa2v_nce_top, NCE_LM_CA20, o_); } } }   /* NCE: nce_lca20 memo */ }
            r.edx = 0;
            /* 0x42CCE4 .. the draw of a 41h / 42h strip (plain route) */
            cf_miss = 0;
            r.eax = (uint32_t)(int32_t)(int16_t)DI;
            NW_EV(5, 0, 0, 0);
            if (!dry) { { const uint32_t r4_[4] = { r.ebx, r.esi, r.edi, r.ebp }; const int sk_ = sa2v_nce_top ? sa2v_nce_lm_dec(sa2v_nce_top, NCE_LM_56, 0, 0, r4_) : 0;
if (!sk_) { NCE_T0(); CF_LEAF(0, S, 0x0042CD47u, sub_56e4d0, 0x0056E4D0u); NCE_T1(16); if (sa2v_nce_top) { const uint32_t o_[4] = { r.ebx, r.esi, r.edi, r.ebp }; sa2v_nce_lm_done(sa2v_nce_top, NCE_LM_56, o_); } } }   /* NCE: nce_l56e4d0 memo */ }
            wr32(g + S - 4, 2);
            r.edx = 0x01AF1A10u;
            r.ebx = 0;
            NW_EV(6, 0, 0, 0);
            if (!dry) { { const uint32_t r4_[4] = { r.ebx, r.esi, r.edi, r.ebp }; const int sk_ = sa2v_nce_top ? sa2v_nce_lm_dec(sa2v_nce_top, NCE_LM_4244, 0x01AF1A10u, 2u << 8, r4_) : 0;
if (!sk_) { NCE_T0(); CF_LEAF(2, S - 4, 0x0042CD55u, sub_424480, 0x00424480u); NCE_T1(17); if (sa2v_nce_top) { const uint32_t o_[4] = { r.ebx, r.esi, r.edi, r.ebp }; sa2v_nce_lm_done(sa2v_nce_top, NCE_LM_4244, o_); } } }   /* NCE: nce_l424480 memo */ }
            r.ecx = rd32(g + S + 0x10); r.edx = rd32(g + B + 0x0C);
            r.ebx = (r.ebx & 0xFFFFFF00u) | (DI == 0x42);
            wr32(g + S - 4, r.ecx); wr32(g + S - 8, r.edx);
            r.ecx = r.esi;
            NW_EV(7, rd32(g + S + 0x10), rd32(g + B + 0x0C), r.esi);
            if (!dry) {
                extern int sa2v_shd_job __attribute__((weak));
                if (!(sa2v_nce_top && sa2v_nce_top->mode == NCE_SERVE) && !(&sa2v_shd_job && sa2v_shd_job && sa2v_cpk_e750 == 1 && sa2v_vj_mode() == 1)) CF_VSYNC(0, r.ecx);
                gcall(s, g, &r, S - 8, 0x0042CD75u, ARBD(sub_42e750), 0x0042E750u);
            }
            r.ebx = 0;
            wr32(g + S + 0x14, r.ebx);
            wr32(g + 0x01A55840u, r.ebx);
            r.edx = rd32(g + S + 0x18);
            r.eax = r.esi + 2 * r.edx - 2;
            wr32(g + B + 8, r.eax);
            r.esi = r.eax;
            NCE_T1(51);
        }
        r.eax = rd16z(g + r.esi);
        r.ecx = 0xFF;
        wr32(g + S + 0x0C, r.eax);
        if ((uint16_t)r.eax == 0xFF) break;
    }
#undef CX
#undef DI
#undef SETCX
}
/* nce_walk=2: snapshot / compare of the walker's own state */
typedef struct { uint32_t w[5]; uint8_t cell[0x48]; } nw_state;
static nw_state nw_s0, nw_sf, nw_st;
static void nw_cap(nw_state *o, const u8 *g, uint32_t S, uint32_t B) { o->w[0] = rd32(g + 0x01A55838u); o->w[1] = rd32(g + 0x01A5583Cu); o->w[2] = rd32(g + 0x025F0264u); o->w[3] = rd32(g + 0x01A55840u); o->w[4] = rd32(g + B + 8); memcpy(o->cell, g + S, 0x48); }
static void nw_put(const nw_state *o, u8 *g, uint32_t S, uint32_t B) { wr32(g + 0x01A55838u, o->w[0]); wr32(g + 0x01A5583Cu, o->w[1]); wr32(g + 0x025F0264u, o->w[2]); wr32(g + 0x01A55840u, o->w[3]); wr32(g + B + 8, o->w[4]); memcpy(g + S, o->cell, 0x48); }
static void nw_verify_begin(u8 *g, uint32_t S, uint32_t B) { nw_cap(&nw_s0, g, S, B); nw_ln[0] = nw_ln[1] = 0; nw_cur = 0; }
static void nw_verify_end(u8 *s, u8 *g, regs r0, uint32_t S, uint32_t B, int cfk) {
    nw_cap(&nw_sf, g, S, B);
    nw_cur = 1; nw_put(&nw_s0, g, S, B);
    nce_walk_twin(s, g, r0, S, B, cfk, 1);
    nw_cap(&nw_st, g, S, B); nw_cur = -1;
    const int ev_ok = nw_ln[0] == nw_ln[1] && !memcmp(nw_lg[0], nw_lg[1], nw_ln[0] * 16u);
    const int st_ok = !memcmp(nw_sf.w, nw_st.w, sizeof nw_sf.w) && !memcmp(nw_sf.cell, nw_st.cell, 0x48);
    sa2v_nce_walk_note(ev_ok, st_ok);
#if !defined(__arm__)
    if (getenv("SA2V_NCE_DBG") && (!ev_ok || !st_ok)) {
        static int n; if (n++ < 6) {
            fprintf(stderr, "NCEDBG walk verify: events %s (stock %u twin %u) state %s\n", ev_ok ? "ok" : "DIFFER", nw_ln[0], nw_ln[1], st_ok ? "ok" : "DIFFER");
            for (unsigned i = 0; i < nw_ln[0] || i < nw_ln[1]; i++) { const uint32_t *a = i < nw_ln[0] ? nw_lg[0][i] : NULL, *b = i < nw_ln[1] ? nw_lg[1][i] : NULL; if (a && b && !memcmp(a, b, 16)) continue; fprintf(stderr, "  ev %u: stock %s%x %x %x %x | twin %s%x %x %x %x\n", i, a ? "" : "(none) ", a ? a[0] : 0, a ? a[1] : 0, a ? a[2] : 0, a ? a[3] : 0, b ? "" : "(none) ", b ? b[0] : 0, b ? b[1] : 0, b ? b[2] : 0, b ? b[3] : 0); break; }
            for (unsigned i = 0; i < 5; i++) if (nw_sf.w[i] != nw_st.w[i]) fprintf(stderr, "  word %u: stock %08x twin %08x\n", i, nw_sf.w[i], nw_st.w[i]);
            for (unsigned i = 0; i < 0x48; i += 4) if (memcmp(nw_sf.cell + i, nw_st.cell + i, 4)) fprintf(stderr, "  S+%02x: stock %08x twin %08x\n", i, rd32(nw_sf.cell + i), rd32(nw_st.cell + i));
        }
    }
#endif
    nw_put(&nw_sf, g, S, B);
}
void *sub_42cad0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42CAD0U; MARK(SELF);
    NCE_T0();
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const int cfk = sa2v_chunk_fuse;
    int cf_miss = 0;
    uint32_t cf_tex = 0xFFFFFFFFu, cf_mat = 0xFFFFFFFFu;
    if (cfk) sa2v_cf_an[7]++;
    /* chunk_merge (0 off, 1 on, 2 verify): consecutive strip chunks of one pass whose set-up cannot differ (same drawer family and type, the same material word with no pending bits,
     * the same texture pointer [0x1A55840], no other chunk between, no skin hook, display-list cache off) go into ONE submit: the drawer skips its final flush 0x41C620, the next
     * strip call keeps accumulating through 0x41BCF0's own join of consecutive strips (degenerate vertices, parity and winding as the strips inside one call), and the pending draw is
     * flushed before the first chunk / draw that is anything else, and at the end of the list (the flush happens at the same point of the chunk stream as the unmerged one's, state-wise).
     * Key 2 runs unmerged and compares the device-state fingerprint (sa2v_cf_state_fp) of each draw that WOULD have merged with its predecessor's. */
    const int cmk = sa2v_chunk_merge;
    int cm_pend = 0; uint32_t cm_fam = 0, cm_type = 0, cm_ptr = 0, cm_list = 0;
    if (cmk) { sa2v_chunk_merge_cnt[5]++; sa2v_cm_tick(); }
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    const uint32_t B = E - 4;
    wr32(g + B, r.ebp);
    r.ebp = B;
    const uint32_t A = B & ~7u, S = A - 0xE0;
    wr32(g + A - 0xD8, r.ebx); wr32(g + A - 0xDC, r.esi);
    r.esi = rd32(g + B + 8);
    r.eax = rd16z(g + r.esi);
    r.ebx = 0;
    r.edx = 0xFF;
    r.ecx = (r.ecx & 0xFFFF0000u) | (r.eax & 0xFFFFu);
    wr32(g + A - 0xE0, r.edi);
    wr32(g + S + 0x14, r.ebx);
    wr32(g + 0x01A55840u, r.ebx);
    wr32(g + S + 0x0C, r.eax);
#define CX ((uint16_t)r.ecx)
#define DI ((uint16_t)r.edi)
#define SETCX(v) (r.ecx = (r.ecx & 0xFFFF0000u) | (uint16_t)(v))
#define CM_FLUSH(why) do { if (cmk == 1 && cm_pend) { const regs sv_ = r; wr32(g + S - 0x30, cm_list); gcall(s, g, &r, S - 0x30, 0x0042CEC2u, sub_41c620, 0x0041C620u); r = sv_; sa2v_chunk_merge_cnt[why]++; } cm_pend = 0; } while (0)
#ifdef SA2V_STRIPPROF
    int sp_cls = -1; uint64_t sp_t = 0;
#define SP_CLOSE() do { if (sp_cls >= 0) { SPR_ADD(24 + sp_cls, SPR_NOW() - sp_t); sp_cls = -1; } } while (0)
#else
#define SP_CLOSE() ((void)0)
#endif
    NCE_T1(52);   /* (poly pass entry .. here: the prologue) */
    int nw_ver = 0; const regs nw_r0 = r;   /* (the state after the prologue: what the twin starts from) */
    const uint32_t nw_slot_ = sa2v_cnk_strip_hook ? rd32(g + 0x02670544u) : 0u;
    if (__builtin_expect(sa2v_nce_walk != 0 && sa2v_nce_top != NULL, 0) && !cmk && (!sa2v_cnk_strip_hook || !sa2v_skins_cull_match(g, nw_slot_ ? rd32(g + nw_slot_ + 0x20u) : 0u)) && sa2v_nce_walk_ok(sa2v_nce_top, rd32(g + B + 8))) {   /* NCE nce_walk (see nce_walk_twin) */
        if (sa2v_nce_walk == 1) { NCE_T0(); nce_walk_twin(s, g, r, S, B, cfk, 0); NCE_T1(53); goto out; }
        if (sa2v_nce_walk == 2) { nw_verify_begin(g, S, B); nw_ver = 1; }   /* (3: the gate only, research) */
    }
    if (CX == 0xFF) goto out;
    goto top2;
    for (;;) {
        SETCX(rd16z(g + S + 0x0C));
top2:
#ifdef SA2V_STRIPPROF
        { const uint64_t n_ = SPR_NOW(); if (sp_cls >= 0) SPR_ADD(24 + sp_cls, n_ - sp_t); const uint32_t d_ = r.eax & 0xFF; sp_cls = (int16_t)d_ < 8 ? 0 : (int16_t)d_ < 0x10 ? 1 : (int16_t)d_ < 0x40 ? 2 : 3; sp_t = n_; }
#endif
        r.edi = r.eax & 0xFF;
        r.esi += 2;
        NCE_CNT(DI >= 0x40 ? 45 : DI >= 0x10 ? 46 : 47);
        if (cm_pend && (int16_t)DI < 0x40 && CM_MUT != 4) CM_FLUSH(3);   /* any non-strip chunk: the pending draw goes out first */
        if (cfk) sa2v_cf_an[0]++;
        if ((int16_t)DI < 8) {
            const int32_t t = (int16_t)DI;
            r.edi = 1;
            if (t == 1) {
                r.edx = 0;
                if (!(rd32(g + 0x025F02D8u) & 0x8000)) {
                    r.eax &= 0x3F00;
                    wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8);
                    wr32(g + 0x025F0264u, r.eax);
                }
            } else if (t == 4) {
                r.edx = (uint32_t)CX >> 8;
                wr32(g + 0x025F0108u, rd32(g + 0x025F0108u) + r.edi);
                wr32(g + 0x02670340u + 4 * r.edx, r.esi);
                goto out;
            } else if (t == 5) {
                r.edx = 0;
                r.eax = rd32(g + B + 0x0C);
                r.ecx = (uint32_t)CX >> 8;
                r.edx = rd32(g + 0x02670340u + 4 * r.ecx);
                wr32(g + S - 4, r.eax); wr32(g + S - 8, r.edx);
                gcall(s, g, &r, S - 8, 0x0042CB5Au, sub_42cad0, 0x0042CAD0u);
                wr32(g + 0x025F0108u, rd32(g + 0x025F0108u) - r.edi);
            } else {
                r.edx = (uint32_t)(t - 1 - 3 - 1);
            }
        } else if ((int16_t)DI < 0x10) {
            r.eax = rd16s(g + r.esi);
            if (DI == 8 || DI == 9) cnk_hook_tid = r.eax & 0x1FFFu;   /* tiny TID chunk: texture id (strip hook only) */
            if (cfk) { const uint32_t k_ = (CX << 16) | (r.eax & 0xFFFFu); sa2v_cf_an[1]++; if (k_ == cf_tex) sa2v_cf_an[2]++; cf_tex = k_; }
            r.ecx = (uint32_t)(int32_t)(int16_t)CX;
            if (rd32(g + S + 0x14) == 0) {
                wr32(g + S - 4, r.ecx);
                NW_EV(1, r.eax, r.ecx, 0);
                { const uint32_t r4_[4] = { r.ebx, r.esi, r.edi, r.ebp }; const int sk_ = sa2v_nce_top ? sa2v_nce_lm_dec(sa2v_nce_top, NCE_LM_4D0, r.eax, r.ecx, r4_) : 0; if (sk_) sa2v_nce_lm_replay(g, NCE_LM_4D0); else { NCE_T0(); if (!(&sa2v_cdw_route_42c4d0 && sa2v_cdw_route_42c4d0(s, g, r.eax, r.ecx, S))) gcall(s, g, &r, S - 4, 0x0042CBA7u, sub_42c4d0, 0x0042C4D0u); NCE_T1(8); if (sa2v_nce_top) { const uint32_t o_[4] = { r.ebx, r.esi, r.edi, r.ebp }; sa2v_nce_lm_done(sa2v_nce_top, NCE_LM_4D0, o_); } } }   /* NCE: memoised on its input chain + footprint (nce_l4d0) */   /* (0x42C4D0 is never elided: verify showed it changes the device for ~7 % of repeated groups: texture state not covered by the signature) */
            } else {
                gcall(s, g, &r, S, 0x0042CBB7u, sub_42c5b0, 0x0042C5B0u);
            }
            r.esi += 2;
        } else if ((int16_t)DI < 0x40) {
            r.edi = rd16s(g + r.esi);
            r.esi += 2;
            if (cfk) { const uint32_t k_ = (CX << 16) | (r.edi & 0xFFFFu); sa2v_cf_an[3]++; if (k_ == cf_mat) sa2v_cf_an[4]++; cf_mat = k_; }
            if (!(rd32(g + 0x025F02D8u) & 0x8000)) {
                r.eax &= 0x3F00;
                wr32(g + 0x01A5583Cu, rd32(g + 0x01A5583Cu) | 8);
                wr32(g + 0x025F0264u, r.eax);
            }
            r.edx = (uint32_t)(int32_t)(int16_t)CX;
            wr32(g + S - 4, r.edx);
            r.ecx = r.esi;
            NW_EV(2, r.esi, r.edx, 0);
            if (!NCE_LEAF()) { const uint32_t r4_[4] = { r.ebx, r.esi, r.edi, r.ebp }; const int sk_ = sa2v_nce_top ? sa2v_nce_lm_dec(sa2v_nce_top, NCE_LM_3F0, r.esi, r.edx, r4_) : 0; if (!sk_) { const int lv_ = sa2v_nce_top ? sa2v_nce_lv_begin(sa2v_nce_top) : 0; NCE_T0(); CF_LEAF(4, S - 4, 0x0042CBF3u, sub_42c3f0, 0x0042C3F0u); NCE_T1(9); if (lv_) sa2v_nce_lv_end(sa2v_nce_top, 1); if (sa2v_nce_top) { const uint32_t o_[4] = { r.ebx, r.esi, r.edi, r.ebp }; sa2v_nce_lm_done(sa2v_nce_top, NCE_LM_3F0, o_); } } }   /* NCE: nce_l3f0 memo */
            r.eax = r.esi + 2 * r.edi;
            wr32(g + B + 8, r.eax);
            r.esi = r.eax;
        } else {
            r.edx = rd16z(g + r.esi);
            r.esi += 2;
            wr32(g + S + 0x18, r.edx);
            r.edx = rd16s(g + r.esi);
            wr32(g + S + 0x10, r.edx);
            r.edx = rd32(g + S + 0x14);
            r.esi += 2;
            wr32(g + B + 8, r.esi);
            int draw = 1;
            if ((int32_t)r.edx > 0) {
                r.eax = DI == 0x42;
                r.ecx = r.ebx;
                wr32(g + S + 0x20 + 4 * r.ebx, r.esi);
                r.ebx++;
                wr32(g + S + 0x3C + 4 * r.ebx, r.eax);
                if ((int32_t)r.ecx < (int32_t)r.edx) { draw = 0; goto next; }
                r.ecx = rd16z(g + S + 0x1C);
                wr32(g + S + 0x0C, r.ecx);
            } else {
                if (rd32(g + 0x025F02D8u) & 0x800) {
                    r.edx = (rd32(g + 0x025F0268u) & r.eax) | rd32(g + 0x025F02D4u);
                    r.eax = r.edx & 0xFFFFu;
                    wr32(g + S + 0x0C, r.eax);
                    SETCX(r.eax);
                }
                SETCX((uint16_t)((int16_t)CX >> 8));
                r.ebx = (uint32_t)(int32_t)(int16_t)CX;
                r.eax = r.ebx ^ rd32(g + 0x01A55838u);
                { const uint16_t w = CX; memcpy(g + S + 0x0C, &w, 2); }
                r.eax |= rd32(g + 0x01A5583Cu);
                wr32(g + 0x01A55838u, r.ebx);
                wr32(g + 0x01A5583Cu, 0);
                if (cm_pend) {   /* the set-up calls below must not run while a draw is pending unless they are provably no-ops */
                    const int same = (r.eax == 0 || CM_MUT == 5) && (DI == cm_type || CM_MUT == 2) && (rd32(g + 0x01A55840u) == cm_ptr || CM_MUT == 1) && rd32(g + S + 0x14) == 0 && (rd32(g + S + 0x10) >> 14) == 0;
                    if (!same) CM_FLUSH(2);
                }
                if (cfk) { sa2v_cf_an[5]++; if (!(r.eax & 1)) sa2v_cf_an[6]++; }
                if (r.eax & 1) { NW_EV(3, r.ebx, 0, 0); const int sk_ = sa2v_nce_top ? sa2v_nce_l730_dec(sa2v_nce_top, r.ebx) : 0; if (!sk_) { NCE_T0(); if (!(&sa2v_cdw_route_42c730 && sa2v_cdw_route_42c730(s, g, r.ebx, S))) gcall(s, g, &r, S, 0x0042CC9Eu, sub_42c730, 0x0042C730u); NCE_T1(6); if (sa2v_nce_top) sa2v_nce_l730_done(sa2v_nce_top, 1); } }   /* NCE: memoised on its globals + footprint */   /* (0x42C730 uploads the light vectors through the instance matrix: never elided) */
                r.ebx |= rd32(g + 0x01A5583Cu);
                wr32(g + S - 4, r.ebx);
                NW_EV(4, r.ebx, 0, 0);
                if (!NCE_LEAF()) { const uint32_t r4_[4] = { r.ebx, r.esi, r.edi, r.ebp }; const int sk_ = sa2v_nce_top ? sa2v_nce_lm_dec(sa2v_nce_top, NCE_LM_CA20, r.eax, r.ebx, r4_) : 0; if (!sk_) { const int lv_ = sa2v_nce_top ? sa2v_nce_lv_begin(sa2v_nce_top) : 0; NCE_T0(); if (!(&sa2v_cdw_route_42ca20 && sa2v_cdw_route_42ca20(s, g, r.ebx, S))) gcall(s, g, &r, S - 4, 0x0042CCAAu, sub_42ca20, 0x0042CA20u); NCE_T1(7); if (lv_) sa2v_nce_lv_end(sa2v_nce_top, 2); if (sa2v_nce_top) { const uint32_t o_[4] = { r.ebx, r.esi, r.edi, r.ebp }; sa2v_nce_lm_done(sa2v_nce_top, NCE_LM_CA20, o_); } } }   /* NCE: nce_lca20 memo */
                r.eax = rd32(g + S + 0x10) >> 14;
                if (r.eax) {
                    r.ecx = DI == 0x42;
                    wr32(g + S + 0x14, r.eax);
                    wr32(g + S + 0x20, r.esi);
                    r.ebx = 1;
                    wr32(g + S + 0x40, r.ecx);
                    r.ecx = rd16z(g + S + 0x0C);
                    wr32(g + S + 0x1C, r.ecx);
                    draw = 0; goto next;
                }
                r.edx = rd32(g + S + 0x14);
            }
            /* 0x42CCE4 */
            cf_miss = 0;
            int cm_cand = 0, cm_would = 0; uint32_t cm_famn = 0;
            if (cmk) {
                const uint8_t wf = g[S + 0x0C];
                if (DI == 0x40) cm_famn = ((wf & 0x40) || !(g[0x019346DCu] & 2)) ? 1u : 0u;                                 /* 0x42F2B0 (0x42F3C0 and 0x42F0B0 are not merged) */
                else if (!(wf & 0x40) && rd32(g + S + 0x14) == 0 && (g[0x019346DCu] & 2)) cm_famn = 2u;                      /* 0x42E750 */
                if (cm_famn == 1 && !sa2v_chunk_strip) cm_famn = 0;                                                         /* the translated 0x42F2B0 flushes by itself */
                /* why a strip draw is not mergeable is counted: 11 other drawer (hook 0x42E1E0, 0x42F3C0, groups, translated 0x42F2B0), 12 the skin hook could act, 13 multi-group / display-list cache / cursor cap, 14 a strip shorter than 3 vertices */
                int why = 0;
                if (!cm_famn) why = 11;
                else if (sa2v_cnk_strip_hook && sa2v_skins_strip_hook_would_act(g, DI, g[S + 0x0C] | (cnk_hook_tid << 8))) why = 12;
                else if (rd32(g + S + 0x14) != 0 || g[0x01A5570Au] != 0 || rd32(g + 0x01A55798u) != 0 || rd32(g + 0x01933F0Cu) >= 0x01000000u) why = 13;
                else {   /* every strip of the call must have at least 3 vertices (shorter ones join differently) and the list must stay inside the chunk */
                    const uint32_t nst = rd32(g + S + 0x10) & 0x3FFFu, stride = cm_famn == 1 ? 2u : 6u;
                    uint32_t pp = (cm_famn == 1 && (g[S + 0x0C] & 0x40)) ? rd32(g + B + 8) : r.esi;
                    if (!nst) why = 14;
                    for (uint32_t k = 0; k < nst && !why; k++) { int32_t c = (int16_t)rd16z(g + pp); if (c < 0) c = -c; if (c < 3 || c > 4096) why = 14; pp += 2 + (uint32_t)c * stride; }
                }
                cm_cand = why == 0;
                if (why) sa2v_chunk_merge_cnt[why]++;
                if (cm_cand) sa2v_chunk_merge_cnt[0]++; else sa2v_chunk_merge_cnt[10]++;
                cm_would = cm_pend && cm_cand && cm_fam == cm_famn;
                if (cm_pend && !cm_would) CM_FLUSH(2);
                cm_defer_leaf = (cmk == 1) && cm_cand; cm_v_cand = cm_would; cm_cont = (cmk == 1) && cm_would;
                if (cm_would) sa2v_chunk_merge_cnt[1]++;                                                                    /* a submit saved (key 1) / that would be saved (key 2) */
            }
            const unsigned hk_type = DI, hk_flags = g[S + 0x0C] | (cnk_hook_tid << 8);
            if (sa2v_cnk_strip_hook) { NCE_T0(); sa2v_cnk_strip_hook(s, g, hk_type, hk_flags, 0); NCE_T1(38); }
            if (__builtin_expect(sa2v_nce_top != NULL, 0) && (int16_t)DI >= 0x40) {   /* NCE: only the 0x42E750 route is served; any other drawer reads the slots */
                const int will750 = (DI == 0x41 || DI == 0x42) && !(g[S + 0x0C] & 0x40) && r.edx == 0 && (g[0x019346DCu] & 2) &&
                                    !(sa2v_cnk_strip_hook && sa2v_skins_strip_hook_would_act(g, DI, hk_flags));   /* (the skin cull hook is installed on the Vita whenever skins=1: only a strip it could act on leaves the engine) */
                if (!will750) {
                    nce_ctx *nc_ = sa2v_nce_top;
                    if (nc_->mode == NCE_BUILD) nc_->failed = 1;
                    else if (nc_->mode == NCE_SERVE) { sa2v_nce_vp_flush(s, g, S - 0x20); nc_->mode = NCE_FALLBACK; sa2v_nce_note_fallback_strip(); }
                }
            }
            if (__builtin_expect(sa2v_arb_draw_fn != NULL, 0) && (int16_t)DI >= 0x40) {   /* anim replay B/C: this strip's route bits for the NCX test below (sa2v_arb_ncx_route repeats it in a replay) */
                const int t4_ = (DI == 0x41 || DI == 0x42) && !(g[S + 0x0C] & 0x40), b2_ = (g[0x019346DCu] & 2) != 0;
                sa2v_arb_route = 0x80u | (t4_ && !b2_ ? 1u : 0u) | (t4_ && r.edx == 0 && b2_ ? 2u : 0u) | (sa2v_cnk_strip_hook && sa2v_skins_strip_hook_would_act(g, DI, hk_flags) ? 4u : 0u);
            }
            if (__builtin_expect(sa2v_ncx_top != NULL, 0) && (int16_t)DI >= 0x40) {   /* NCX: only the plain 0x42E1E0 route is served */
                /* (ncx_t23: a type-23h model's strips go to 0x42E750 instead: the same test NCE uses for that route; [0x19346DC] bit 1 is set by its own vertex pass, which always runs) */
                const int x750 = sa2v_ncx_top->k750 && sa2v_cpk_e750 == 1;
                const int x40_2b0 = DI == 0x40 && !cmk && sa2v_chunk_strip;
                const int x40_0b0 = (DI == 0x41 || DI == 0x42) && (g[S + 0x0C] & 0x40) && sa2v_strip_env;
                extern int sa2v_d3d9_set_rs_direct(uint32_t state, uint32_t value) __attribute__((weak));
                const int sk_block = (sa2v_cnk_strip_hook && !(&sa2v_d3d9_set_rs_direct != NULL) && sa2v_skins_strip_hook_would_act(g, DI, hk_flags));
                const int x40 = (x40_2b0 || x40_0b0) && sa2v_ncx_40 && sa2v_cpk_slot == 1 && !(g[0x019346DCu] & 2) && sa2v_ncx_k40_ok() &&
                                !sk_block;   /* ncx_40: 0x42F2B0 (kind 2) & env 0x42F0B0 (kind 3) of type-29h models */
                if (!x40 && !((DI == 0x41 || DI == 0x42) && !(g[S + 0x0C] & 0x40) && (x750 ? (r.edx == 0 && (g[0x019346DCu] & 2)) : !(g[0x019346DCu] & 2)) && !sk_block)) {
#ifndef __arm__
                    sa2v_ncx_od_why = !(DI == 0x41 || DI == 0x42) ? 0x100u | (DI & 0xFFu) : (g[S + 0x0C] & 0x40) ? 2u : (g[0x019346DCu] & 2) ? 3u : 4u;
#endif
                    sa2v_ncx_other_drawer();
                }
            }
            r.eax = (uint32_t)(int32_t)(int16_t)DI;
            int pop8 = 1;
            if (r.eax == 0x40) {
                if (g[S + 0x0C] & 0x40) {
                    ARB_GRP(0, 6);
                    CF_LEAF(0, S, 0x0042CE14u, sub_56e4d0, 0x0056E4D0u);
                    for (int k = 0; k < 16; k++) wr32(g + S + 0xA0 + 4 * k, rd32(g + 0x01AF14E0u + 4 * k));
                    r.ecx = 0; r.esi = 0x01AF1520u; r.edi = S + 0xE0;
                    wr32(g + S - 4, 1);
                    r.edx = S + 0xA0;
                    r.ebx = 0;
                    CF_LEAF(2, S - 4, 0x0042CE37u, sub_424480, 0x00424480u);
                    if (rd32(g + 0x01AEDE08u) != r.ebx) {
                        wr32(g + S - 4, 3); wr32(g + S - 8, r.ebx);
                        gcall(s, g, &r, S - 8, 0x0042CE47u, sub_41fca0, 0x0041FCA0u);
                    }
                    ARB_GRP(1, 6);
                    r.ecx = rd32(g + S + 0x10); r.edx = rd32(g + B + 0x0C); r.eax = rd32(g + B + 8);
                    wr32(g + S - 4, r.ecx); wr32(g + S - 8, r.edx);
                    { NCE_T0(); extern int sa2v_shd_job __attribute__((weak));
                      if (!(&sa2v_shd_job && sa2v_shd_job && sa2v_cpk_slot == 1 && sa2v_chunk_strip && sa2v_vj_mode() == 1)) CF_VSYNC(1, r.eax);
                      gcall(s, g, &r, S - 8, 0x0042CE5Bu, ARBD(sub_42f2b0), 0x0042F2B0u); NCE_T1(42); }
                    r.esi = rd32(g + B + 8);
                } else {
                    const int z = r.edx == 0;
                    CF_LEAF(1, S, z ? 0x0042CE69u : 0x0042CE94u, sub_56e470, 0x0056E470u);
                    if (g[0x019346DCu] & 2) {
                        if (z) { r.eax = rd32(g + S + 0x10); r.ecx = rd32(g + B + 0x0C); wr32(g + S - 4, r.eax); wr32(g + S - 8, r.ecx); }
                        else { r.ecx = rd32(g + S + 0x10); r.edx = rd32(g + B + 0x0C); wr32(g + S - 4, r.ecx); wr32(g + S - 8, r.edx); }
                        r.eax = r.esi;
                        { NCE_T0(); CF_VSYNC(1, r.eax); gcall(s, g, &r, S - 8, z ? 0x0042CE82u : 0x0042CEADu, ARBD(sub_42f3c0), 0x0042F3C0u); NCE_T1(42); }
                    } else {
                        if (z) { r.edx = rd32(g + S + 0x10); r.eax = rd32(g + B + 0x0C); wr32(g + S - 4, r.edx); wr32(g + S - 8, r.eax); }
                        else { r.eax = rd32(g + S + 0x10); r.ecx = rd32(g + B + 0x0C); wr32(g + S - 4, r.eax); wr32(g + S - 8, r.ecx); }
                        r.eax = r.esi;
                        { NCE_T0(); extern int sa2v_shd_job __attribute__((weak));
                          if (!(&sa2v_shd_job && sa2v_shd_job && sa2v_cpk_slot == 1 && sa2v_vj_mode() == 1)) CF_VSYNC(1, r.eax);
                          gcall(s, g, &r, S - 8, 0x0042CEBFu, ARBD(sub_42f2b0), 0x0042F2B0u); NCE_T1(42); }
                    }
                }
            } else if ((r.eax -= 0x41) <= 1) {
                if (g[S + 0x0C] & 0x40) {
                    ARB_GRP(0, 7);
                    CF_LEAF(0, S, 0x0042CD08u, sub_56e4d0, 0x0056E4D0u);
                    for (int k = 0; k < 16; k++) wr32(g + S + 0x60 + 4 * k, rd32(g + 0x01AF14E0u + 4 * k));
                    r.ecx = 0; r.esi = 0x01AF1520u; r.edi = S + 0xA0;
                    wr32(g + S - 4, 1);
                    r.edx = S + 0x60;
                    r.ebx = 0;
                    CF_LEAF(2, S - 4, 0x0042CD25u, sub_424480, 0x00424480u);
                    ARB_GRP(1, 7);
                    r.edx = rd32(g + S + 0x10); r.eax = rd32(g + B + 0x0C);
                    wr32(g + S - 4, r.edx); wr32(g + S - 8, r.eax);
                    r.eax = rd32(g + B + 8);
                    { NCE_T0(); extern int sa2v_shd_job __attribute__((weak));
                      if (!(&sa2v_shd_job && sa2v_shd_job && sa2v_cpk_slot == 1 && sa2v_strip_env && sa2v_vj_mode() == 1)) VJ_SYNC();
                      gcall(s, g, &r, S - 8, 0x0042CD36u, ARBD(sub_42f0b0), 0x0042F0B0u); NCE_T1(42); }
                    r.esi = rd32(g + B + 8);
                } else if (r.edx == 0) {
                    NW_EV(5, 0, 0, 0);
                    { const uint32_t r4_[4] = { r.ebx, r.esi, r.edi, r.ebp }; const int sk_ = sa2v_nce_top ? sa2v_nce_lm_dec(sa2v_nce_top, NCE_LM_56, 0, 0, r4_) : 0;
                      if (!sk_) { NCE_T0(); CF_LEAF(0, S, 0x0042CD47u, sub_56e4d0, 0x0056E4D0u); NCE_T1(16); if (sa2v_nce_top) { const uint32_t o_[4] = { r.ebx, r.esi, r.edi, r.ebp }; sa2v_nce_lm_done(sa2v_nce_top, NCE_LM_56, o_); } } }   /* NCE: nce_l56e4d0 memo */
                    wr32(g + S - 4, 2);
                    r.edx = 0x01AF1A10u;
                    r.ebx = 0;
                    NW_EV(6, 0, 0, 0);
                    { const uint32_t r4_[4] = { r.ebx, r.esi, r.edi, r.ebp }; const int sk_ = sa2v_nce_top ? sa2v_nce_lm_dec(sa2v_nce_top, NCE_LM_4244, 0x01AF1A10u, 2u << 8, r4_) : 0;
                      if (!sk_) { NCE_T0(); CF_LEAF(2, S - 4, 0x0042CD55u, sub_424480, 0x00424480u); NCE_T1(17); if (sa2v_nce_top) { const uint32_t o_[4] = { r.ebx, r.esi, r.edi, r.ebp }; sa2v_nce_lm_done(sa2v_nce_top, NCE_LM_4244, o_); } } }   /* NCE: nce_l424480 memo */
                    if (g[0x019346DCu] & 2) {
                        r.ecx = rd32(g + S + 0x10); r.edx = rd32(g + B + 0x0C);
                        r.ebx = (r.ebx & 0xFFFFFF00u) | (DI == 0x42);
                        wr32(g + S - 4, r.ecx); wr32(g + S - 8, r.edx);
                        r.ecx = r.esi;
                        NW_EV(7, rd32(g + S + 0x10), rd32(g + B + 0x0C), r.esi);
                        { extern int sa2v_shd_job __attribute__((weak));
                          if (!(sa2v_nce_top && sa2v_nce_top->mode == NCE_SERVE) && !(&sa2v_shd_job && sa2v_shd_job && sa2v_cpk_e750 == 1 && sa2v_vj_mode() == 1)) CF_VSYNC(0, r.ecx); }   /* (served or deferred e750: no slot read on main; fallback syncs itself) */
                        gcall(s, g, &r, S - 8, 0x0042CD75u, ARBD(sub_42e750), 0x0042E750u);
                    } else {
                        r.eax = rd32(g + S + 0x10); r.ecx = rd32(g + B + 0x0C);
                        r.ebx = (r.ebx & 0xFFFFFF00u) | (DI == 0x42);
                        wr32(g + S - 4, r.eax); wr32(g + S - 8, r.ecx);
                        r.eax = r.esi;
                        { NCE_T0(); gcall(s, g, &r, S - 8, 0x0042CD91u, sub_42e1e0, 0x0042E1E0u); NCE_T1(41); }
                    }
                } else {
                    r.ebx = r.edx;
                    gcall(s, g, &r, S, 0x0042CD9Du, sub_42c660, 0x0042C660u);
                    r.ebx = 0;
                    if ((int32_t)rd32(g + S + 0x14) >= 0) {
                        do {
                            r.eax = r.ebx + 4; r.ecx = 0x3C; r.edx = r.ebx;
                            gcall(s, g, &r, S, 0x0042CDB4u, sub_41fc30, 0x0041FC30u);
                            r.ebx++;
                        } while ((int32_t)r.ebx <= (int32_t)rd32(g + S + 0x14));
                    }
                    if (g[0x019346DCu] & 2) {
                        r.eax = rd32(g + S + 0x10); r.ecx = rd32(g + B + 0x0C); r.edi = rd32(g + S + 0x14);
                        r.edx = S + 0x40;
                        wr32(g + S - 4, r.edx); wr32(g + S - 8, r.eax); wr32(g + S - 0x0C, r.ecx);
                        r.esi = S + 0x20;
                        { NCE_T0(); VJ_SYNC(); gcall(s, g, &r, S - 0x0C, 0x0042CDDFu, ARBD(sub_42e910), 0x0042E910u); NCE_T1(42); }
                        r.esi = rd32(g + B + 8);
                        pop8 = 0;
                    } else {
                        r.edx = rd32(g + S + 0x10); r.eax = rd32(g + B + 0x0C);
                        r.ebx = DI == 0x42;
                        wr32(g + S - 4, r.edx); wr32(g + S - 8, r.eax);
                        r.eax = r.esi;
                        { NCE_T0(); gcall(s, g, &r, S - 8, 0x0042CE03u, sub_42e1e0, 0x0042E1E0u); NCE_T1(41); }
                    }
                }
            } else {
                pop8 = 0;
            }
            (void)pop8;
            if (cmk) { cm_defer_leaf = 0; cm_pend = cm_cand; if (cm_cand) { cm_fam = cm_famn; cm_type = DI; cm_ptr = rd32(g + 0x01A55840u); cm_list = r.esi; } }
            if (sa2v_cnk_strip_hook) { NCE_T0(); sa2v_cnk_strip_hook(s, g, hk_type, hk_flags, 1); NCE_T1(39); }
            if (cfk) { sa2v_cf_cnt[17]++; if (!cf_miss) sa2v_cf_cnt[18]++; }
            /* 0x42CEC2 */
            r.ebx = 0;
            wr32(g + S + 0x14, r.ebx);
            wr32(g + 0x01A55840u, r.ebx);
next:
            (void)draw;
            r.edx = rd32(g + S + 0x18);
            r.eax = r.esi + 2 * r.edx - 2;
            wr32(g + B + 8, r.eax);
            r.esi = r.eax;
        }
        /* 0x42CEDB */
        r.eax = rd16z(g + r.esi);
        r.ecx = 0xFF;
        wr32(g + S + 0x0C, r.eax);
        if ((uint16_t)r.eax == 0xFF) break;
    }
out:
    if (__builtin_expect(nw_ver, 0)) nw_verify_end(s, g, nw_r0, S, B, cfk);
    SP_CLOSE();
    if (cm_pend && CM_MUT != 3) CM_FLUSH(4);
    r.edi = rd32(g + S); r.esi = rd32(g + S + 4); r.ebx = rd32(g + S + 8);
    r.ebp = rd32(g + B);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls4[7]);
    return memory;
#undef CX
#undef DI
#undef SETCX
}
#ifdef SA2V_STRIPPROF
#undef gcall
#define gcall(s, g, r, esp, ret, f, va) gcall_f(s, g, r, esp, ret, f, va, SELF)
#endif
#endif

/* ---- batch 5 (City Escape) ---- */
gfn sub_41b930, sub_426cc0;

/* guest 0x0042BDB0, render-state list apply (eax -> {entries, count}; plain `ret`). Each 8-byte entry {byte state,
 * dword value}: diff = (cache[0x19346E8 + 4*state] ^ value) | force[0x1934714 + 4*state]; the cache takes the
 * value and the force flag is cleared; if diff != 0 the handler [0x174B334 + 4*state](value, diff) is called
 * (indirect, cdecl). Registers out: as the last handler leaves them; EBX/ESI/EDI restored. */
void *sub_42bdb0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42BDB0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    wr32(g + E - 4, r.ebx); r.ebx = rd32(g + r.eax + 4);
    wr32(g + E - 8, r.esi); r.esi = rd32(g + r.eax);
    uint32_t sp = E - 8;
    if ((int32_t)r.ebx > 0) {
        wr32(g + E - 0x0C, r.edi); sp = E - 0x0C;
        do {
            r.eax = g[r.esi]; r.ecx = rd32(g + r.esi + 4);
            r.edx = 0x019346E8u + 4 * r.eax; r.edi = 0x01934714u + 4 * r.eax;
            r.eax = (rd32(g + r.edx) ^ r.ecx) | rd32(g + r.edi);
            wr32(g + r.edx, r.ecx); wr32(g + r.edi, 0);
            if (r.eax) {
                r.ecx = g[r.esi]; r.edx = rd32(g + r.esi + 4);
                wr32(g + sp - 4, r.eax);
                r.eax = rd32(g + 0x0174B334u + 4 * r.ecx);
                wr32(g + sp - 8, r.edx);
                sp = icall(s, g, &r, sp - 8, 0x0042BDF5u, r.eax) + 8;
            }
            r.ebx--; r.esi += 8;
        } while ((int32_t)r.ebx > 0);
        r.edi = rd32(g + sp); sp += 4;
    }
    r.esi = rd32(g + sp); r.ebx = rd32(g + sp + 4);
    put_regs(s, &r);
    wr32(s + N_ESP, sp + 8 + 4);
    NCOUNT(sa2v_native_ninja2_calls5[2]);
    return memory;
}

/* guest 0x0041BAD0, vertex declaration build (plain `ret`, 30Ch frame). If the byte [0x174F818] is set: calls
 * 0x41B930, turns the [0x174F7E4] stream descriptors at 0x174F6F8 (stride 14h: type, flag) into 24-byte elements in
 * the frame (offset, type code, method, usage, usage index as the guest's rules), terminates the list (stream FFh),
 * calls the device wrapper's method +9Ch(&elements, count + 1), stores its result in [0x174F7E8] and clears the
 * byte. Registers out: as the call leaves them; EBX/EBP/ESI/EDI restored. */
void *sub_41bad0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x41BAD0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    const uint32_t S0 = E - 0x30C;
    wr32(g + S0, r.ebx);
    r.ebx = 0;
    uint32_t sp = S0;
    if (g[0x0174F818u] != 0) {
        gcall(s, g, &r, S0, 0x0041BAEAu, sub_41b930, 0x0041B930u);
        r.edx = rd32(g + 0x0174F7E4u);
        wr32(g + S0 + 4, r.ebx);
        if ((int32_t)r.edx > 0) {
            const uint32_t S1 = S0 - 0x0C;
            wr32(g + S0 - 4, r.ebp); wr32(g + S0 - 8, r.esi); wr32(g + S0 - 0x0C, r.edi);
            r.ecx = S1 + 0x28; r.edi = 0x0174F6F8u;
            wr32(g + S1 + 0x14, r.edx);
            do {
                r.eax = rd32(g + S1 + 0x10);
                r.esi = rd32(g + r.edi + 4);
                wr32(g + r.ecx - 0x0C, r.eax);
                r.eax = rd32(g + r.edi);
                r.edx = 0;
                wr32(g + r.ecx - 0x10, r.ebx);
                if (r.eax == 9) { r.edx = r.esi == 1 ? 2 : r.esi == 0 ? 1 : 0; }
                else if (r.eax == 0x0A) r.edx = 2;
                else if ((r.ebp = r.eax - 0x0D) <= 7) { r.edx = r.esi == 0 ? 0 : r.esi == 1 ? 1 : 0; }
                else if ((r.ebp = r.eax - 0x0B) <= 1) { if (r.esi == 1) r.edx = 4; }
                wr32(g + r.ecx - 8, r.edx); wr32(g + r.ecx - 4, r.ebx); wr32(g + r.ecx + 4, r.ebx);
                if (r.eax == 9) wr32(g + r.ecx, r.ebx);
                else if (r.eax == 0x0A) wr32(g + r.ecx, 3);
                else if (r.eax == 0x0B || r.eax == 0x0C) { wr32(g + r.ecx, 9); r.eax -= 0x0B; wr32(g + r.ecx + 4, r.eax); }
                else if ((int32_t)r.eax >= 0x0D && (int32_t)r.eax <= 0x14) { wr32(g + r.ecx, 5); r.eax -= 0x0D; wr32(g + r.ecx + 4, r.eax); }
                r.eax = (r.edx == 0 || r.edx == 4) ? 4 : r.edx == 1 ? 8 : r.edx == 2 ? 0x0C : r.edx == 3 ? 0x10 : 0;
                wr32(g + S1 + 0x10, rd32(g + S1 + 0x10) + r.eax);
                r.edi += 0x14; r.ecx += 0x18;
                wr32(g + S1 + 0x14, rd32(g + S1 + 0x14) - 1);
            } while (rd32(g + S1 + 0x14) != 0);
            r.edx = rd32(g + 0x0174F7E4u);
            r.edi = rd32(g + S0 - 0x0C); r.esi = rd32(g + S0 - 8); r.ebp = rd32(g + S0 - 4);
        }
        r.ecx = rd32(g + 0x01A557C0u);
        r.eax = r.edx * 24;
        wr32(g + S0 + r.eax + 0x0C, 0xFF); wr32(g + S0 + r.eax + 0x10, r.ebx); wr32(g + S0 + r.eax + 0x14, r.ebx);
        wr32(g + S0 + r.eax + 0x18, r.ebx); wr32(g + S0 + r.eax + 0x1C, r.ebx);
        r.edx++;
        wr32(g + S0 + r.eax + 0x20, r.ebx);
        r.eax = rd32(g + rd32(g + r.ecx) + 0x9C);
        wr32(g + S0 - 4, r.edx);
        r.edx = S0 + 0x0C;
        wr32(g + S0 - 8, r.edx);
        sp = icall(s, g, &r, S0 - 8, 0x0041BC42u, r.eax);
        wr32(g + 0x0174F7E8u, r.eax);
        g[0x0174F818u] = (u8)r.ebx;
    }
    r.ebx = rd32(g + sp);
    put_regs(s, &r);
    wr32(s + N_ESP, sp + 4 + 0x308 + 4);
    NCOUNT(sa2v_native_ninja2_calls5[3]);
    return memory;
}

/* guest 0x00488340, sphere-point distance test (ecx -> point {x, y, z}; cdecl (cx, cy, cz, r2); plain `ret`):
 * with dx = cx - x etc. each stored back into its argument slot as a float and squared (float stores in between as
 * the guest's), EAX = 1 when the running sum dx^2 [+ dy^2 [+ dz^2]] stays <= r2 at each of the three tests, else 0
 * (r2 < dx^2 ends early). The sums add the unstored square: PC53 rounds the sum once from double. ECX = the bits of x
 * (`pop ecx` takes back the slot the guest stored x in). */
/* the body (E = ESP at entry, P = ECX): returns EAX; ECX out = the dword at E - 4. Also inlined into 0x488630's loop. */
static inline __attribute__((always_inline)) uint32_t sph_488340(u8 *g, const uint32_t E, const uint32_t P, const int p24) {
    wr32(g + E - 4, x87_quiet(rd32(g + P)));
    uint32_t eax = 0;
    float d = ldf(g + E + 4) - ldf(g + E - 4);
    stf(g + E + 4, d);
    float q = p24 ? mul24(d, d) : d * d;
    stf(g + E + 4, q);
    const float sq = ldf(g + E + 4), r2 = ldf(g + E + 0x10);
    if (!(r2 < sq)) {
        d = ldf(g + E + 8) - ldf(g + P + 4);
        stf(g + E + 8, d);
        const float dd = ldf(g + E + 8);
        const float t = p24 ? (float)r24(r24((double)dd * dd) + sq) : (float)((double)dd * dd + sq);
        stf(g + E + 4, t);
        if (!(t > r2)) {
            d = ldf(g + E + 0x0C) - ldf(g + P + 8);
            stf(g + E + 0x0C, d);
            const float de = ldf(g + E + 0x0C);
            const float u = p24 ? (float)r24(r24((double)de * de) + t) : (float)((double)de * de + t);
            stf(g + E + 4, u);
            if (!(u > r2)) eax = 1;
        }
    }
    return eax;
}
#ifdef SA2V_WQ_CENSUS
#define sub_488340 wq_real_488340
#endif
void *sub_488340(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x488340U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), P = rd32(s + N_ECX);
    const uint32_t eax = sph_488340(g, E, P, pc24(s));
    wr32(s + N_EAX, eax); wr32(s + N_ECX, rd32(g + E - 4));   /* pop ecx: the slot now holds x */
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls5[4]);
    return memory;
}
#ifdef SA2V_WQ_CENSUS
#undef sub_488340
WQ_WRAPPER(488340, WQC_SPHERE)
#endif

/* x87 FCOM condition codes in status-word bits (C0 100h, C2 400h, C3 4000h) */
static inline unsigned cmpcc(double a, double b) {
    if (__builtin_isunordered(a, b)) return 0x4500u;
    return a < b ? 0x0100u : a > b ? 0u : 0x4000u;
}
/* The two sphere-in-frustum tests below are transcribed path by path from the guest's x87 code by a symbolic
 * stack tracker (each tN one x87 value, R() the precision rounding, cmpcc the FCOM/FNSTSW/TEST/Jcc result); every
 * frame store is kept (the guest stores and reloads floats on purpose). EXIT(eax, esp_delta) leaves the function. */
#include "sa2v_lean.h"   /* LEAN_R / LEAN_DISPATCH (fastr24, docs/LEAN_ROUND.md) */
#include "sa2v_x87w.h"   /* x87-twins: exact lean twins with redo (run.cfg x87w=, docs/X87_TWINS.md) */
#define R(x) X87W_R(p24, x)   /* p24: 0 PC53, 1 exact r24, 2 lean (the x87w twin below; same values as LEAN_R for 0 / 1) */
#define EXIT(v, d) (*eax_out = (uint32_t)(v), (uint32_t)(d))

/* guest 0x0042B400 (esi -> an object: centre at +14h, radius at +20h; plain `ret`): the centre through njCalcPoint with
 * [0x1A557FC] into the frame, then EAX = 0 if the sphere is outside the view volume (near/far at 0x2670560/64,
 * side planes from 0x2670300/04 and 0x2670568..74), else 1. ECX/EDX as njCalcPoint leaves them. */
static inline __attribute__((always_inline)) uint32_t cull_42b400(u8 *g, const uint32_t E, const uint32_t ESI, const int p24, uint32_t *eax_out) {
    const double t0 = (double)ldf(g + (ESI + (uint32_t)(32)));
    stf(g + (E + (uint32_t)(-20)), (float)t0);
    const double t1 = (double)ldf(g + (E + (uint32_t)(-20)));
    const double t2 = (double)ldf(g + (E + (uint32_t)(-4)));
    const double t3 = R(t1 - t2);
    const double t4 = (double)ldf(g + 0x2670564u);
    const unsigned cc5 = cmpcc(t4, t3);
    if (((cc5 >> 8) & 0x1) == 0) {
        return EXIT(0x1, 4);
    }
    const double t6 = -t2;
    const double t7 = R(t6 - t1);
    const double t8 = (double)ldf(g + 0x2670560u);
    const unsigned cc9 = cmpcc(t8, t7);
    if (!__builtin_parity((cc9 >> 8) & 0x5)) {
        stf(g + (E + (uint32_t)(-16)), (float)t3);
        const double t10 = (double)ldf(g + (E + (uint32_t)(-12)));
        const double t11 = R(t10 - t1);
        const double t12 = (double)ldf(g + 0x2670300u);
        const double t13 = R(t11 * t12);
        stf(g + (E + (uint32_t)(-20)), (float)t13);
        const double t14 = (double)ldf(g + (E + (uint32_t)(-20)));
        const double t15 = (double)ldf(g + 0x2670568u);
        const double t16 = (double)ldf(g + (E + (uint32_t)(-16)));
        const double t17 = R(t15 * t16);
        const unsigned cc18 = cmpcc(t14, t17);
        if (!(((cc18 >> 8) & 0x41) == 0)) {
            const double t19 = R(t10 + t1);
            const double t20 = R(t12 * t19);
            stf(g + (E + (uint32_t)(-16)), (float)t20);
            const double t21 = (double)ldf(g + (E + (uint32_t)(-16)));
            const double t22 = (double)ldf(g + 0x267056cu);
            const double t23 = R(t22 * t16);
            const unsigned cc24 = cmpcc(t23, t21);
            if (((cc24 >> 8) & 0x41) == 0) {
                return EXIT(0x1, 4);
            }
            const double t25 = (double)ldf(g + (E + (uint32_t)(-8)));
            const double t26 = R(t25 + t1);
            const double t27 = (double)ldf(g + 0x2670304u);
            const double t28 = R(t26 * t27);
            stf(g + (E + (uint32_t)(-16)), (float)t28);
            const double t29 = (double)ldf(g + (E + (uint32_t)(-16)));
            const double t30 = (double)ldf(g + 0x2670570u);
            const double t31 = R(t30 * t16);
            const unsigned cc32 = cmpcc(t31, t29);
            if (!__builtin_parity((cc32 >> 8) & 0x5)) {
                const double t33 = R(t25 - t1);
                const double t34 = R(t33 * t27);
                stf(g + (E + (uint32_t)(-16)), (float)t34);
                const double t35 = (double)ldf(g + (E + (uint32_t)(-16)));
                const double t36 = (double)ldf(g + 0x2670574u);
                const double t37 = R(t16 * t36);
                const unsigned cc38 = cmpcc(t35, t37);
                if (!(!__builtin_parity((cc38 >> 8) & 0x5))) {
                    return EXIT(0x1, 4);
                }
                return EXIT(0, 4);
            }
            return EXIT(0x1, 4);
        }
        return EXIT(0x1, 4);
    }
    return EXIT(0x1, 4);
}
/* guest 0x004926D0 (ecx -> a point, esi -> optional float out (view z), [E+4] radius; plain `ret`): the same test for
 * a point transformed by [0x1A557FC]; the view z is stored to [esi] when esi != 0. */
static inline __attribute__((always_inline)) uint32_t cull_4926d0(u8 *g, const uint32_t E, const uint32_t ESI, const int p24, uint32_t *eax_out) {
    const double t0 = (double)ldf(g + (E + (uint32_t)(-4)));
    if (ESI == 0) {
        const double t1 = (double)ldf(g + (E + (uint32_t)(4)));
        const double t2 = R(t1 - t0);
        const double t3 = (double)ldf(g + 0x2670564u);
        const unsigned cc4 = cmpcc(t3, t2);
        if (((cc4 >> 8) & 0x1) == 0) {
            return EXIT(0x1, 4);
        }
        const double t5 = -t0;
        const double t6 = R(t5 - t1);
        const double t7 = (double)ldf(g + 0x2670560u);
        const unsigned cc8 = cmpcc(t7, t6);
        if (!(!__builtin_parity((cc8 >> 8) & 0x5))) {
            return EXIT(0x1, 4);
        }
        stf(g + (E + (uint32_t)(-16)), (float)t2);
        const double t9 = (double)ldf(g + (E + (uint32_t)(-12)));
        const double t10 = R(t9 - t1);
        const double t11 = (double)ldf(g + 0x2670300u);
        const double t12 = R(t10 * t11);
        stf(g + (E + (uint32_t)(4)), (float)t12);
        const double t13 = (double)ldf(g + (E + (uint32_t)(4)));
        const double t14 = (double)ldf(g + 0x2670568u);
        const double t15 = (double)ldf(g + (E + (uint32_t)(-16)));
        const double t16 = R(t14 * t15);
        const unsigned cc17 = cmpcc(t13, t16);
        if (!(((cc17 >> 8) & 0x41) == 0)) {
            const double t18 = R(t9 + t1);
            const double t19 = R(t11 * t18);
            stf(g + (E + (uint32_t)(4)), (float)t19);
            const double t20 = (double)ldf(g + (E + (uint32_t)(4)));
            const double t21 = (double)ldf(g + 0x267056cu);
            const double t22 = R(t21 * t15);
            const unsigned cc23 = cmpcc(t22, t20);
            if (!(((cc23 >> 8) & 0x41) == 0)) {
                const double t24 = (double)ldf(g + (E + (uint32_t)(-8)));
                const double t25 = R(t24 + t1);
                const double t26 = (double)ldf(g + 0x2670304u);
                const double t27 = R(t25 * t26);
                stf(g + (E + (uint32_t)(4)), (float)t27);
                const double t28 = (double)ldf(g + (E + (uint32_t)(4)));
                const double t29 = (double)ldf(g + 0x2670570u);
                const double t30 = R(t29 * t15);
                const unsigned cc31 = cmpcc(t30, t28);
                if (!__builtin_parity((cc31 >> 8) & 0x5)) {
                    const double t32 = R(t24 - t1);
                    const double t33 = R(t32 * t26);
                    stf(g + (E + (uint32_t)(4)), (float)t33);
                    const double t34 = (double)ldf(g + (E + (uint32_t)(4)));
                    const double t35 = (double)ldf(g + 0x2670574u);
                    const double t36 = R(t15 * t35);
                    const unsigned cc37 = cmpcc(t34, t36);
                    if (!(!__builtin_parity((cc37 >> 8) & 0x5))) {
                        return EXIT(0x1, 4);
                    }
                    return EXIT(0, 4);
                }
                return EXIT(0x1, 4);
            }
            return EXIT(0x1, 4);
        }
        return EXIT(0x1, 4);
    }
    stf(g + (ESI + (uint32_t)(0)), (float)t0);
    const double t38 = (double)ldf(g + (E + (uint32_t)(4)));
    const double t39 = R(t38 - t0);
    const double t40 = (double)ldf(g + 0x2670564u);
    const unsigned cc41 = cmpcc(t40, t39);
    if (((cc41 >> 8) & 0x1) == 0) {
        return EXIT(0x1, 4);
    }
    const double t42 = -t0;
    const double t43 = R(t42 - t38);
    const double t44 = (double)ldf(g + 0x2670560u);
    const unsigned cc45 = cmpcc(t44, t43);
    if (!(!__builtin_parity((cc45 >> 8) & 0x5))) {
        return EXIT(0x1, 4);
    }
    stf(g + (E + (uint32_t)(-16)), (float)t39);
    const double t46 = (double)ldf(g + (E + (uint32_t)(-12)));
    const double t47 = R(t46 - t38);
    const double t48 = (double)ldf(g + 0x2670300u);
    const double t49 = R(t47 * t48);
    stf(g + (E + (uint32_t)(4)), (float)t49);
    const double t50 = (double)ldf(g + (E + (uint32_t)(4)));
    const double t51 = (double)ldf(g + 0x2670568u);
    const double t52 = (double)ldf(g + (E + (uint32_t)(-16)));
    const double t53 = R(t51 * t52);
    const unsigned cc54 = cmpcc(t50, t53);
    if (!(((cc54 >> 8) & 0x41) == 0)) {
        const double t55 = R(t46 + t38);
        const double t56 = R(t48 * t55);
        stf(g + (E + (uint32_t)(4)), (float)t56);
        const double t57 = (double)ldf(g + (E + (uint32_t)(4)));
        const double t58 = (double)ldf(g + 0x267056cu);
        const double t59 = R(t58 * t52);
        const unsigned cc60 = cmpcc(t59, t57);
        if (!(((cc60 >> 8) & 0x41) == 0)) {
            const double t61 = (double)ldf(g + (E + (uint32_t)(-8)));
            const double t62 = R(t61 + t38);
            const double t63 = (double)ldf(g + 0x2670304u);
            const double t64 = R(t62 * t63);
            stf(g + (E + (uint32_t)(4)), (float)t64);
            const double t65 = (double)ldf(g + (E + (uint32_t)(4)));
            const double t66 = (double)ldf(g + 0x2670570u);
            const double t67 = R(t66 * t52);
            const unsigned cc68 = cmpcc(t67, t65);
            if (!__builtin_parity((cc68 >> 8) & 0x5)) {
                const double t69 = R(t61 - t38);
                const double t70 = R(t69 * t63);
                stf(g + (E + (uint32_t)(4)), (float)t70);
                const double t71 = (double)ldf(g + (E + (uint32_t)(4)));
                const double t72 = (double)ldf(g + 0x2670574u);
                const double t73 = R(t52 * t72);
                const unsigned cc74 = cmpcc(t71, t73);
                if (!(!__builtin_parity((cc74 >> 8) & 0x5))) {
                    return EXIT(0x1, 4);
                }
                return EXIT(0, 4);
            }
            return EXIT(0x1, 4);
        }
        return EXIT(0x1, 4);
    }
    return EXIT(0x1, 4);
}
#undef R
#undef EXIT

/* x87-twins (run.cfg x87w bit 1 = 0x42B400, bit 2 = 0x4926D0; sa2v_x87w.h): the PC24 cull run as its lean twin (p24 = 2) behind the
 * FPSCR gate, exact by redo. The twin's only memory writes are the guest frame / output words below (cull_42b400: [E-14h], [E-10h];
 * cull_4926d0: [E-10h], [E+4], and [ESI] when ESI != 0): they are saved first and put back before a redo, so a tripped call leaves
 * exactly what the exact body leaves. Verify (bit 0x100): the twin, then the words back, then the exact body; EAX / ESP delta /
 * words compared (X87W line). */
static inline __attribute__((always_inline)) uint32_t cull_run(const int which, u8 *g, const uint32_t E, const uint32_t ESI, const int p24, uint32_t *eax) {
    return which == 0 ? cull_42b400(g, E, ESI, p24, eax) : cull_4926d0(g, E, ESI, p24, eax);
}
static inline __attribute__((always_inline)) uint32_t cull_pc24(const int which, u8 *g, const uint32_t E, const uint32_t ESI, uint32_t *eax) {
    if (X87W_ON(which == 0 ? X87W_CULL400 : X87W_CULL6D0)) {
        uint32_t f0; X87W_CSR(f0);
        if (__builtin_expect(!(f0 & X87W_GATE), 1)) {
            uint32_t a[3], v[3]; int n = 2;
            if (which == 0) { a[0] = E - 20; a[1] = E - 16; } else { a[0] = E - 16; a[1] = E + 4; if (ESI) { a[2] = ESI; n = 3; } }
            for (int i = 0; i < n; i++) v[i] = rd32(g + a[i]);
            uint32_t ea = 0, d = cull_run(which, g, E, ESI, 2, &ea), f1;
            X87W_CSR2(f1, d, ea);
            if (__builtin_expect(!X87W_TRIP(f1), 1)) {
                if (!X87W_ON(X87W_VERIFY)) { X87W_CNT(which, 0); *eax = ea; return d; }
                uint32_t l[3];
                for (int i = 0; i < n; i++) l[i] = rd32(g + a[i]);
                for (int i = n - 1; i >= 0; i--) wr32(g + a[i], v[i]);
                uint32_t ex = 0; const uint32_t d2 = cull_run(which, g, E, ESI, 1, &ex);
                int bad = d2 != d || ex != ea;
                for (int i = 0; i < n; i++) bad |= rd32(g + a[i]) != l[i];
                X87W_CNT(which, 3); if (bad) X87W_CNT(which, 4);
                *eax = ex; return d2;
            }
            X87W_SETCSR(f0);
            for (int i = n - 1; i >= 0; i--) wr32(g + a[i], v[i]);
            X87W_CNT(which, 2);
        } else X87W_CNT(which, 1);
    }
    return cull_run(which, g, E, ESI, 1, eax);
}

void *sub_42b400(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42B400U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    extern int sa2v_d3d9_lbk_dryrun __attribute__((weak));
    if (&sa2v_d3d9_lbk_dryrun && __builtin_expect(sa2v_d3d9_lbk_dryrun, 0)) {
        wr32(s + N_EAX, 0u);   /* 0 = visible (EXIT(0, 4)): never frustum-cull during LBKPRE / LBKPRE_LM dry-run */
        wr32(s + N_ESP, E + 4u);
        return memory;
    }
    regs r; get_regs(s, &r);
    r.eax = rd32(g + 0x01A557FCu);
    wr32(g + E - 0x18, 0);
    r.ecx = r.esi + 0x14; r.edx = E - 0x0C;
    if (sa2v_leaf_inline) { wr32(g + E - 0x1C, 0x0042B416u); lfd_426cc0(g, E - 0x1C, pc24(s), r.eax, r.ecx, r.edx); }   /* P4-C */
    else gcall(s, g, &r, E - 0x18, 0x0042B416u, sub_426cc0, 0x00426CC0u);
    uint32_t eax;
    const uint32_t d = pc24(s) ? cull_pc24(0, g, E, r.esi, &eax) : cull_42b400(g, E, r.esi, 0, &eax);   /* x87w bit 1: lean twin */
    r.eax = eax;
    put_regs(s, &r);
    wr32(s + N_ESP, E + d);
    NCOUNT(sa2v_native_ninja2_calls5[5]);
    return memory;
}
void *sub_4926d0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x4926D0U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    r.eax = rd32(g + 0x01A557FCu);
    wr32(g + E - 0x14, 0);
    r.edx = E - 0x0C;
    if (sa2v_leaf_inline) { wr32(g + E - 0x18, 0x004926E3u); lfd_426cc0(g, E - 0x18, pc24(s), r.eax, r.ecx, r.edx); }   /* P4-C */
    else gcall(s, g, &r, E - 0x14, 0x004926E3u, sub_426cc0, 0x00426CC0u);
    uint32_t eax;
    const uint32_t d = pc24(s) ? cull_pc24(1, g, E, r.esi, &eax) : cull_4926d0(g, E, r.esi, 0, &eax);   /* x87w bit 2: lean twin */
    extern int sa2v_d3d9_lbk_dryrun __attribute__((weak));
    if (&sa2v_d3d9_lbk_dryrun && __builtin_expect(sa2v_d3d9_lbk_dryrun, 0)) eax = 0u;   /* keep [esi] view-z store, force visible during LBKPRE dry-run */
    r.eax = eax;
    put_regs(s, &r);
    wr32(s + N_ESP, E + d);
    NCOUNT(sa2v_native_ninja2_calls5[6]);
    return memory;
}

/* guest 0x0041F620 (cdecl (a1, a2, a3, a4 byte flags, a5); eax = mode, edx = a selector; plain `ret`): builds two
 * float records out of 0.0 (the float at 0x8AF004) and 1.0 chosen by the arguments (some written back into the
 * argument slots E+4/E+8/E+10h, the float at 0x165DFD4 for edx == 1) and passes them to 0x4241E0 (stdcall, 6
 * dwords): once with eax = the mode (modes other than 4/5), or twice (mode 4: eax 0 then 2; mode 5: eax 1 then 3).
 * The values are only copied (fld/fstp, so a signalling NaN comes out quiet). Registers out: as the last call
 * leaves them. */
gfn sub_4241e0;
void *n2_41f620(void *state, uint32_t pc, void *memory) {   /* entered from sa2v_chunkglue.c sub_41f620 (chunk_glue= route) */
    (void)pc;
    const uint32_t SELF = 0x41F620U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), S = E - 0x18;
    regs r; get_regs(s, &r);
    const uint32_t Z = x87_quiet(rd32(g + 0x008AF004u)), ONE = 0x3F800000u;
    const uint8_t cl = g[E + 0x10];
    r.ecx = (r.ecx & 0xFFFFFF00u) | cl;
    wr32(g + S + 4, rd32(g + E + 4) == 1 ? ONE : Z);
    wr32(g + S, rd32(g + E + 8) == 0 ? ONE : Z);
    wr32(g + E + 8, rd32(g + E + 0x0C) == 0 ? ONE : Z);
    wr32(g + E + 4, rd32(g + E + 0x14) == 0 ? Z : ONE);
    wr32(g + E + 0x10, r.edx == 0 ? Z : r.edx == 1 ? x87_quiet(rd32(g + 0x0165DFD4u)) : ONE);
    wr32(g + S + 8, (cl & 1) ? ONE : Z);
    wr32(g + S + 0x0C, (cl & 2) ? ONE : Z);
    wr32(g + S + 0x10, (cl & 4) ? ONE : Z);
    wr32(g + S + 0x14, (cl & 8) ? ONE : Z);
    const uint32_t mode = r.eax;
    /* one call: the six argument dwords (copied as the guest's fld/fstp pairs), the record pointer, eax */
#define CALL_4241E0(ret) do { \
        wr32(g + S - 4, x87_quiet(rd32(g + E + 0x10))); wr32(g + S - 8, x87_quiet(rd32(g + E + 4))); \
        wr32(g + S - 0x0C, S + 8); wr32(g + S - 0x10, x87_quiet(rd32(g + E + 8))); \
        wr32(g + S - 0x14, x87_quiet(rd32(g + S))); wr32(g + S - 0x18, x87_quiet(rd32(g + S + 4))); \
        gcall(s, g, &r, S - 0x18, (ret), sub_4241e0, 0x004241E0u); } while (0)
    if (mode == 4) {
        r.eax = 0;
        CALL_4241E0(0x0041F729u);
        r.eax = 2; r.ecx = S + 8;
        CALL_4241E0(0x0041F764u);
    } else if (mode == 5) {
        r.edx = S + 8; r.eax = 1;
        CALL_4241E0(0x0041F7A8u);
        r.eax = 3;
        CALL_4241E0(0x0041F764u);
    } else {
        r.ecx = S + 8;
        CALL_4241E0(0x0041F764u);
    }
#undef CALL_4241E0
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls5[7]);
    return memory;
}

/* guest 0x00488630, nearby-item sweep (no arguments, plain `ret`). The player position (the object [0x1DEA6C0] or
 * [0x1A5A784]; none: EAX = 0, return) is copied to the frame; for each of the word [0x1DDE270] entries at 0x1DDE280
 * (stride 10h: count byte, flags word, entity, data pointer) with flags bit 15 set and bit 0 clear: the radius is the
 * kind's float (kind flags bit 0), 0x165E098 (bit 1, no test) or 0x1613D04; unless kind bit 2 with [0x1A5A33C] == 0,
 * 0x488340(ecx = the entry's position, pos, radius) must accept; then 0x46F610(byte kind, ...) makes an object
 * (EDI = 0: skip), the entry is counted and marked, the object's +30h/+34h links set, its record filled from the
 * entry (flags bit 1: from the data block, with the allocator check call [[0x1D19CAC] + 4](block - 4, 0x8B9774,
 * 286h) and bit 1 cleared), and [entry + 0Ch] = radius + 100. The position stays on the x87 stack across the loop
 * in the guest (copies of the frame floats only), so no x87 state crosses the calls here. Registers out: as the
 * guest leaves them (EBX/EBP/ESI/EDI restored from the frame). */
gfn sub_46f610, sub_488340;
#ifdef SA2V_WQ_CENSUS
#define sub_488630 wq_real_488630
#endif
void *sub_488630(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x488630U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    r.eax = rd32(g + 0x01DEA6C0u);
    if (!r.eax) r.eax = rd32(g + 0x01A5A784u);
    if (r.eax) {
        wr32(g + E - 0x18, r.esi);
        wr32(g + E - 0x0C, x87_quiet(rd32(g + r.eax + 0x14)));
        r.esi = 0x01DDE280u;
        wr32(g + E - 0x10, x87_quiet(rd32(g + r.eax + 0x18)));
        const uint32_t pzb = x87_quiet(rd32(g + r.eax + 0x1C));
        r.eax = rd16s(g + 0x01DDE270u) - 1;
        wr32(g + E - 8, pzb);
        wr32(g + E - 4, r.eax);
        if ((int32_t)r.eax >= 0) {
            const uint32_t T = E - 0x24;
            wr32(g + E - 0x1C, r.ebx); wr32(g + E - 0x20, r.ebp); wr32(g + E - 0x24, r.edi);
            /* the position copies (quiet: written quiet above, x87_quiet is idempotent) and the loop counter [E-4] are kept
             * in locals; the counter goes to the frame before each guest call and comes back after it, as the guest keeps it */
            uint32_t pz = rd32(g + E - 8), py = rd32(g + E - 0x10), px = rd32(g + E - 0x0C);
            int32_t cnt = (int32_t)r.eax;
            const int p24 = pc24(s);
            do {
                {   /* prefetch (no effect on results): the entity of the entry 4 ahead (kind word, position) and the entries */
                    const uint32_t pe = rd32(g + r.esi + 0x48);
                    __builtin_prefetch(g + pe); __builtin_prefetch(g + pe + 0x14); __builtin_prefetch(g + r.esi + 0x80);
                }
                r.ebx = rd16s(g + r.esi + 2);
                if ((int32_t)r.ebx >= 0 || (r.ebx & 1)) { r.esi += 0x10; goto next; }
                r.ebp = rd32(g + r.esi + 8);
                r.edx = ((rd16z(g + r.ebp) & 0x7FFFu) << 4) + rd32(g + rd32(g + 0x01DDE268u) + 4);
                r.eax = rd16s(g + r.edx + 2);
                int test = 1;
                uint32_t rad;
                if (r.eax & 1) rad = x87_quiet(rd32(g + r.edx + 4));
                else if (r.eax & 2) { rad = x87_quiet(rd32(g + 0x0165E098u)); test = 0; }
                else rad = x87_quiet(rd32(g + 0x01613D04u));
                wr32(g + E - 0x14, rad);
                if (test && (r.eax & 4) && rd32(g + 0x01A5A33Cu) == 0) test = 0;
                if (test) {
                    wr32(g + T - 4, rad);
                    wr32(g + T - 8, pz); wr32(g + T - 0x0C, py); wr32(g + T - 0x10, px);
                    r.ecx = (r.ebx & 2) ? rd32(g + r.esi + 0x0C) + 0x0C : r.ebp + 8;
                    /* call 0x488340, inlined: its return address, its frame writes, EAX, and ECX = its `pop ecx` */
                    wr32(g + T - 0x14, 0x0048871Cu);
                    r.eax = sph_488340(g, T - 0x14, r.ecx, p24);
                    r.ecx = rd32(g + T - 0x18);
                    if (r.eax == 0) { r.esi += 0x10; goto next; }   /* nothing called: the frame copies are unchanged */
                }
                wr32(g + E - 4, (uint32_t)cnt);
                r.eax = (r.eax & 0xFFFF0000u) | g[r.edx];
                r.ecx = g[r.edx + 1];
                r.edi = rd32(g + r.edx + 8);
                r.eax &= 0xFFFFu;
                wr32(g + T - 4, r.eax);
                r.eax = rd32(g + r.edx + 0x0C);
                gcall(s, g, &r, T - 4, 0x00488746u, sub_46f610, 0x0046F610u);
                r.edi = r.eax;
                if (r.edi == 0) goto reload;
                g[r.esi] = (u8)(g[r.esi] + 1);
                { const uint16_t w = (uint16_t)(rd16z(g + r.esi + 2) | 1); memcpy(g + r.esi + 2, &w, 2); }
                r.ecx = rd32(g + r.edi + 0x34);
                wr32(g + r.edi + 0x30, r.esi);
                if (r.ecx) {
                    if (r.ebx & 2) {
                        r.eax = rd32(g + r.esi + 0x0C);
                        r.edx = rd32(g + r.eax + 0x0C); wr32(g + r.ecx + 0x14, r.edx);
                        r.edx = rd32(g + r.eax + 0x10); r.eax += 0x0C; wr32(g + r.ecx + 0x18, r.edx);
                        r.eax = rd32(g + r.eax + 8); wr32(g + r.ecx + 0x1C, r.eax);
                        r.eax = rd32(g + r.esi + 0x0C);
                        r.edx = rd32(g + r.eax); wr32(g + r.ecx + 8, r.edx);
                        r.edx = rd32(g + r.eax + 4); wr32(g + r.ecx + 0x0C, r.edx);
                        r.eax = rd32(g + r.eax + 8); wr32(g + r.ecx + 0x10, r.eax);
                        r.eax = rd32(g + r.esi + 0x0C);
                        r.edx = rd32(g + r.eax + 0x18); r.eax += 0x18; wr32(g + r.ecx + 0x20, r.edx);
                        r.edx = rd32(g + r.eax + 4); r.ecx += 0x20; wr32(g + r.ecx + 4, r.edx);
                        r.eax = rd32(g + r.eax + 8); wr32(g + r.ecx + 8, r.eax);
                        r.eax = rd32(g + r.esi + 0x0C);
                        r.ecx = rd32(g + 0x01D19CACu);
                        r.eax -= 4;
                        wr32(g + T - 4, 0x286);
                        wr32(g + r.eax, 0x89ABCDEFu);
                        r.edx = rd32(g + r.ecx + 4);
                        wr32(g + T - 8, 0x008B9774u); wr32(g + T - 0x0C, r.eax);
                        icall(s, g, &r, T - 0x0C, 0x004887D6u, r.edx);
                        { const uint16_t w = (uint16_t)(rd16z(g + r.esi + 2) & 0xFFFDu); memcpy(g + r.esi + 2, &w, 2); }
                    } else {
                        r.eax = rd32(g + r.ebp + 8); wr32(g + r.ecx + 0x14, r.eax);
                        r.edx = rd32(g + r.ebp + 0x0C); wr32(g + r.ecx + 0x18, r.edx);
                        r.eax = rd32(g + r.ebp + 0x10); wr32(g + r.ecx + 0x1C, r.eax);
                        r.edx = rd16s(g + r.ebp + 2); wr32(g + r.ecx + 8, r.edx);
                        r.eax = rd16s(g + r.ebp + 4); wr32(g + r.ecx + 0x0C, r.eax);
                        r.edx = rd16s(g + r.ebp + 6);
                        r.eax = r.ebp + 0x14;
                        wr32(g + r.ecx + 0x10, r.edx);
                        r.edx = rd32(g + r.eax); r.ecx += 0x20; wr32(g + r.ecx, r.edx);
                        r.edx = rd32(g + r.eax + 4); wr32(g + r.ecx + 4, r.edx);
                        r.eax = rd32(g + r.eax + 8); wr32(g + r.ecx + 8, r.eax);
                    }
                }
                wr32(g + r.esi + 4, r.edi);
                stf(g + r.esi + 0x0C, ldf(g + E - 0x14) + 100.0f);   /* + the double 100.0 at 0x904E30: exact either way */
reload:
                py = x87_quiet(rd32(g + E - 0x10)); r.esi += 0x10; px = x87_quiet(rd32(g + E - 0x0C)); pz = x87_quiet(rd32(g + E - 8));
                cnt = (int32_t)rd32(g + E - 4);
next:
                cnt--;
            } while (cnt >= 0);
            wr32(g + E - 4, (uint32_t)cnt);
            r.edi = rd32(g + E - 0x24); r.ebp = rd32(g + E - 0x20); r.ebx = rd32(g + E - 0x1C);
        }
        r.esi = rd32(g + E - 0x18);
    }
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    NCOUNT(sa2v_native_ninja2_calls5[8]);
    return memory;
}
#ifdef SA2V_WQ_CENSUS
#undef sub_488630
WQ_WRAPPER(488630, WQC_SETSWEEP)
#endif

/* ---- batch 6: functions translated by a register/x87 tracker (scratch tool x86c.py) ----
 * The body of each is the guest's code instruction by instruction: integer registers are C variables, the x87 stack
 * a double array x[] whose depth is fixed at every instruction (checked at each join), branch targets are labels,
 * Jcc conditions come from the last flag-setting instruction (FCOM results through FNSTSW AX as the guest's AH),
 * R() is the precision rounding (PC24: 24-bit; PC53: double), every memory access is the guest's. Calls go through
 * the guest stack as the guest makes them; the x87 values a callee takes or returns (ftol, _CIsqrt, atan2, ...) pass
 * through the state's x87 slots (TOP in the status word, ST(i) at slot TOP + i), exactly how the translated code
 * keeps them. `call 0x8290a0` (_CIsqrt) takes its direct path inline when it applies (sa2v_native_sqrt.h: the
 * same guest stack writes, registers, x87 slot and status word as the call, without the state round trip). */
/* the generated bodies declare a temporary per instruction and a label per branch target */
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-label"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wtype-limits"
#endif
uint32_t sa2v_native_ninja2_calls6[8];
/* parity of the low 8 bits (x86 PF after TEST AH, imm): 1 when the count of set bits is odd */
static inline int par8(uint32_t v) { v ^= v >> 4; return (int)((0x6996u >> (v & 0xFu)) & 1u); }
static inline double ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }
static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }
#if defined(SA2V_CE40_PROF) && !defined(COVX)
/* DIAG build only (cmake -DSA2V_CE40_PROF=ON): where a call of the land query 0x48CE40 spends its time on the Vita. Clock reads at ten labels of the generated
 * body (the exact one and the x87w twin share the labels); the time between two marks goes to the section of the earlier mark; callees are inside their
 * section. CE40PROF line at stop: per section us a call with the clock read (calibrated) taken off, and marks a call. */
uint64_t sa2v_plat_mono_us(void);
enum { C4_ENTRY, C4_FOUND, C4_POLY, C4_FRAME, C4_POST, C4_EDGE, C4_AFTEREDGE, C4_HIT, C4_HITEND, C4_FINAL, C4_N };
static uint64_t c4_us[C4_N], c4_last, c4_calls, c4_cal; static uint32_t c4_n[C4_N]; static int c4_cur = -1;
static __attribute__((noinline)) void c4_mark(int sct) {
    const uint64_t t = sa2v_plat_mono_us();
    if (c4_cur >= 0) c4_us[c4_cur] += t - c4_last;
    if (sct >= 0) { c4_n[sct]++; if (sct == C4_ENTRY) c4_calls++; }
    c4_cur = sct; c4_last = t;
}
static inline __attribute__((always_inline)) void c4_covx(uint32_t a) {
    const int sct = a == 0x48ce40u ? C4_ENTRY : a == 0x48ce9au ? C4_FOUND : a == 0x48ceeau ? C4_POLY : a == 0x48cfe7u ? C4_FRAME : a == 0x48d1fcu ? C4_POST : a == 0x48d2f8u ? C4_EDGE
                  : a == 0x48d361u ? C4_AFTEREDGE : a == 0x48d8c2u ? C4_HIT : a == 0x48dbaau ? C4_HITEND : a == 0x48dbd7u ? C4_FINAL : -1;
    if (sct >= 0) c4_mark(sct);
}
/* the same for the polygon sweep 0x48C290 (C290PROF line): entry + object list search, object found, the pre-test scan (fastnat) from its start, a polygon
 * that passed (plane, hit record, angles), back in the scan after it, the end */
enum { C2_ENTRY, C2_FOUND, C2_SCAN, C2_HIT, C2_NEXT, C2_END, C2_N };
static uint64_t c2_us[C2_N], c2_last, c2_calls; static uint32_t c2_n[C2_N]; static int c2_cur = -1;
static __attribute__((noinline)) void c2_mark(int sct) {
    const uint64_t t = sa2v_plat_mono_us();
    if (c2_cur >= 0) c2_us[c2_cur] += t - c2_last;
    if (sct >= 0) { c2_n[sct]++; if (sct == C2_ENTRY) c2_calls++; }
    c2_cur = sct; c2_last = t;
}
static inline __attribute__((always_inline)) void c2_covx(uint32_t a) {
    const int sct = a == 0x48c290u ? C2_ENTRY : a == 0x48c2d9u ? C2_FOUND : a == 0x48c2efu ? C2_SCAN : a == 0x48c40eu ? C2_HIT : a == 0x48c5bfu ? C2_NEXT : a == 0x48c5d1u ? C2_END : -1;
    if (sct >= 0) c2_mark(sct);
}
#define COVX(a) do { c4_covx(a); c2_covx(a); } while (0)
#define CE40P_END() do { if (c4_cur >= 0) c4_mark(-1); } while (0)
#define C290P_END() do { if (c2_cur >= 0) c2_mark(-1); } while (0)
void sa2v_c290prof_line(char *b, int n) {
    static const char *const nm[C2_N] = { "entry + object list search", "object found, setup", "pre-test scan", "a polygon that passed: plane, hit, angles", "scan after a pass / hold", "end, results out" };
    if (!c4_cal) { uint64_t a0 = sa2v_plat_mono_us(), a1 = a0; for (int k = 0; k < 256; k++) a1 = sa2v_plat_mono_us(); c4_cal = (a1 - a0) * 1000u / 256u + 1u; }
    int k = snprintf(b, (size_t)n, "C290PROF calls %llu, clock %.2f us a read (taken off) | us a call (marks a call):", (unsigned long long)c2_calls, (double)c4_cal / 1000.0);
    const double c = c2_calls ? (double)c2_calls : 1.0; double tot = 0;
    for (int i = 0; i < C2_N && k < n - 90; i++) { const double us = ((double)c2_us[i] - (double)c2_n[i] * (double)c4_cal / 1000.0) / c; tot += us; k += snprintf(b + k, (size_t)(n - k), " %s %.2f (%.2f);", nm[i], us, c2_n[i] / c); }
    if (k < n - 30) snprintf(b + k, (size_t)(n - k), " total %.2f", tot);
}
void sa2v_ce40prof_line(char *b, int n) {
    static const char *const nm[C4_N] = { "entry + object list search", "object found, setup", "polygon loop head (per polygon)", "frame block / memo", "after the frame: probe transforms, plane tests",
                                          "edge loop pass", "after the edge loop", "hit: contact, normal, angles", "after a hit", "after the loop: results out" };
    if (!c4_cal) { uint64_t a0 = sa2v_plat_mono_us(), a1 = a0; for (int k = 0; k < 256; k++) a1 = sa2v_plat_mono_us(); c4_cal = (a1 - a0) * 1000u / 256u + 1u; }   /* ns a read */
    int k = snprintf(b, (size_t)n, "CE40PROF calls %llu, clock %.2f us a read (taken off: one read per mark) | us a call (marks a call):", (unsigned long long)c4_calls, (double)c4_cal / 1000.0);
    const double c = c4_calls ? (double)c4_calls : 1.0; double tot = 0;
    for (int i = 0; i < C4_N && k < n - 90; i++) { const double us = ((double)c4_us[i] - (double)c4_n[i] * (double)c4_cal / 1000.0) / c; tot += us; k += snprintf(b + k, (size_t)(n - k), " %s %.2f (%.2f);", nm[i], us, c4_n[i] / c); }
    if (k < n - 30) snprintf(b + k, (size_t)(n - k), " total %.2f", tot);
}
#endif
#ifndef CE40P_END
#define CE40P_END() ((void)0)
#endif
#ifndef C290P_END
#define C290P_END() ((void)0)
#endif
#if !defined(__arm__) && defined(SA2V_COVX_HIST) && !defined(COVX)
/* host label histogram (compile this file with -DSA2V_COVX_HIST; env SA2V_COVX_LO / _HI = the address range, hex): how often each label of the generated natives
 * in the range is reached; COVXH lines every 2^19 hits (the harness leaves with _exit) */
#include <stdio.h>
#include <stdlib.h>
static uint32_t covx_lo, covx_hi, covx_n[0x4000]; static uint64_t covx_tot; static int covx_init;
static void covx_hit(uint32_t a) {
    if (!covx_init) { covx_init = 1; const char *e = getenv("SA2V_COVX_LO"); covx_lo = e ? (uint32_t)strtoul(e, 0, 16) : 0; e = getenv("SA2V_COVX_HI"); covx_hi = e ? (uint32_t)strtoul(e, 0, 16) : 0; }
    if (a - covx_lo >= covx_hi - covx_lo || a - covx_lo >= 0x4000u) return;
    covx_n[a - covx_lo]++;
    if (!(++covx_tot & 0x7FFFFu)) { for (unsigned i = 0; i < 0x4000u; i++) if (covx_n[i]) fprintf(stderr, "COVXH %06x %u\n", covx_lo + i, covx_n[i]); fprintf(stderr, "COVXH end %llu\n", (unsigned long long)covx_tot); }
}
#define COVX(a) covx_hit(a)
#endif
#ifndef COVX
#define COVX(a)                 /* a coverage hook for the difftest (empty in the game) */
#endif
#include "sa2v_landskip.h"      /* 0x48CE40 certain-miss skips (run.cfg land_skip=, default 0) */
#include "sa2v_fastnat.h"       /* 0x48C290 float pre-test scan (run.cfg fastnat=, default 0) */
#include "sa2v_collmemo.h"      /* 0x48CE40 polygon-frame memo (run.cfg ce40_memo=, default 0) */
#define R(x) LEAN_R(p24, x)
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    double x[8]; uint16_t sw0; memcpy(&sw0, s + N_SW, 2); \
    const unsigned top0 = (sw0 >> 11) & 7u; uint32_t swbase = sw0 & ~0x7D00u, ax_sw = 0; (void)ax_sw; (void)x; \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s;
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp); \
    { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); }
/* call fn (guest va) with d0 x87 values in ST0.. on the way in and d1 on the way out */
#define CALL(fn, va, ret, d0, d1) do { \
        CG_HOOK(fn, va, ret, d0, d1)   /* cam_glue (sa2v_camglue.h, run.cfg cam_glue=, default 0) */ \
        LFD_HOOK(va, ret)   /* P4-C, only with -DSA2V_LEAF_DIRECT_X86C (sa2v_leafdirect.h) */ \
        if ((va) == 0x8290a0u && (d0) == 1 && (d1) == 1) {   /* _CIsqrt: its direct path without the guest call */ \
            double r_; uint16_t sw_ = (uint16_t)(swbase | (((top0 - 1u) & 7u) << 11)); \
            if (cis_direct(s, g, (uint32_t)(esp - 4), x[0], sw_, &r_, &eax, &ecx, &edx, &sw_, ebx, ebp, esi, edi)) { \
                wr32(g + (uint32_t)(esp - 4), (ret)); \
                memcpy(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), &r_, 8); memcpy(s + N_SW, &sw_, 2); \
                swbase = sw_ & ~0x7D00u; x[0] = r_; break; \
            } \
        } \
        for (unsigned i_ = 0; i_ < (d0); i_++) memcpy(s + N_ST0 + N_STS * ((top0 - (d0) + i_) & 7u), &x[i_], 8); \
        { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - (d0)) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + esp - 4, (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        fn(s, (va), g); MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x7D00u; } \
        for (unsigned i_ = 0; i_ < (d1); i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - (d1) + i_) & 7u), 8); \
    } while (0)
extern int sa2v_land_fold;   /* land-elim (runtime/native/sa2v_landfold.c) */
int sa2v_lf_translate(u8 *s, u8 *g, uint32_t esp, uint32_t eax, uint32_t ecx, uint32_t ebx, int p24);
int sa2v_lf_rot(uint32_t ebx);
gfn sub_420510, sub_429710, sub_42a870, sub_42b5a0, sub_42f770, sub_495eb0, sub_495ff0, sub_496160, sub_496310, sub_427470,
    sub_426e40, sub_4926d0;
gfn sub_48af70, sub_77f3a0, sub_8290a0, sub_859b6a, sub_86bc80, sub_86bf10, sub_426d50, sub_427040, sub_4274e0,
    sub_4275b0, sub_427680, sub_77fc30, sub_7a62f0, sub_7acde0;
#include "sa2v_camglue.h"        /* cam_glue: 0x77F3A0 + the matrix leaves without the guest call (run.cfg cam_glue=, default 0) */







/* Land-table grid hook (Phase 5, runtime/native/sa2v_landgrid.c, run.cfg coll_grid=, default 0): at the head of the
 * land loop (0x47D550: EBX = the entry, [ESP + 24h] = the entries left) the grid may move EBX and the counter over
 * entries it proves to miss (exactness argument in sa2v_landgrid.c). Weak definitions (key 0, no skip), replaced by
 * sa2v_landgrid.c's when it is linked; key off = a load and a branch per entry. Inserted by
 * tools/x87sem/x86c/regen.sh after the label. */
__attribute__((weak)) int sa2v_coll_grid;
__attribute__((weak)) uint32_t sa2v_landgrid_skip(const u8 *g, uint32_t ebx, uint32_t esp, int direct) {
    (void)g; (void)ebx; (void)esp; (void)direct; return 0;
}
/* direct: _CIsqrt takes its direct path now (round to nearest, precision exception masked, PE flag clear: see
 * sa2v_native_sqrt.h); only then may entries be skipped (the guest path may call the CRT's error handler) */
#define LANDGRID_HOOK() do { \
        if (sa2v_coll_grid) { \
            const int d_ = (rd16z(s + N_CW) & 0xC20u) == 0x20u && !(s[N_SWF + 9] & 1u); \
            const uint32_t k_ = sa2v_landgrid_skip(g, ebx, esp, d_); \
            if (k_) { ebx += 0x20u * k_; wr32((gp(g, esp) + 0x24), rd32((gp(g, esp) + 0x24)) - k_); } \
        } \
    } while (0)
/* guest 0x0048C290, collision against the polygon list of the object with id ECX (edi -> the probe {pos, ...};
 * EBP frame aligned to 8; plain `ret`): sets the probe's height window (+1Ch/+3Ch = y +/- the double at 0x905B98),
 * walks the list [0x1A5A400] for id ECX, then each polygon of its chain: distance tests against the radius at
 * 0x905B90, edge cross products, 0x48AF70 for the plane, the hit kept per side (+0Ch/+2Ch records) with the normal
 * normalised (_CIsqrt 0x8290A0, 0x77F3A0), angles through 0x859B6A (atan2) and 0x86BC80 (asin) converted by _ftol
 * 0x8287C0. EAX = 1 if anything was hit. */
static inline __attribute__((always_inline)) void body_48c290(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
    FN290_DECL   /* (fastnat; regen.sh inserts it) */
        L_48c290: COVX(0x48c290);
        /* 48c290 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 48c291 mov ebp, esp */
        ebp = esp;
        /* 48c293 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 48c296 sub esp, 0x28 */
        const uint32_t t2 = (uint32_t)(esp - 0x28u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 48c299 fld dword ptr [edi + 0x4] */
        const double t4 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c29c xor edx, edx */
        edx = 0u;
        /* 48c29e fld qword ptr [0x905b98] */
        const double t5 = ldd(g + (uint32_t)(0x905b98u));
        /* 48c2a4 mov dword ptr [edi + 0xc], edx */
        wr32((gp(g, edi) + 0xc), edx);
        /* 48c2a7 fadd st(1), st */
        const double t6 = R(t4 + t5);
        /* 48c2a9 mov dword ptr [edi + 0x2c], edx */
        wr32((gp(g, edi) + 0x2c), edx);
        /* 48c2ac fxch st(1) */
        /* 48c2ae push ebx */
        const uint32_t t7 = ebx;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 48c2af push esi */
        const uint32_t t8 = esi;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 48c2b0 fstp dword ptr [edi + 0x1c] */
        stf((gp(g, edi) + 0x1c), (float)t6);
        /* 48c2b3 mov dword ptr [esp + 0x14], edx */
        wr32((gp(g, esp) + 0x14), edx);
        /* 48c2b7 fsubr dword ptr [edi + 0x4] */
        const double t9 = R((double)ldf((gp(g, edi) + 0x4)) - t5);
        /* 48c2ba fstp dword ptr [edi + 0x3c] */
        stf((gp(g, edi) + 0x3c), (float)t9);
        /* 48c2bd mov eax, dword ptr [0x1a5a400] */
        eax = rd32(g + (uint32_t)(0x1a5a400u));
        /* 48c2c2 cmp eax, edx */
        const uint32_t t10 = eax;
        const uint32_t t11 = edx;
        /* 48c2c4 je 0x48c2d1 */
        if (t10 == t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_48c2d1;
        }
        /* Wave 25: O(1) direct-mapped cache for [0x1A5A400] id -> node (skips 20-50 cold guest pointer chases per 0x48C290 call) */
        {
            static struct { uint32_t gen, head0, id, node; } idc[64];
            const uint32_t cur_gen = sa2v_sc_gen;
            const unsigned sl = (ecx * 2654435761u) >> 26;
            if (__builtin_expect(idc[sl].gen == cur_gen && idc[sl].head0 == eax && idc[sl].id == ecx && idc[sl].node != 0u, 1)) {
                const uint32_t cn = idc[sl].node;
                if (__builtin_expect(rd32(gp(g, cn) + 0x8) == ecx, 1)) {
                    eax = cn; fl_z = 1; fl_s = 0; goto L_48c2d9;
                }
            }
            const uint32_t head0_ = eax;
            uint32_t walk = head0_;
            while (walk != edx) {
                if (rd32(gp(g, walk) + 0x8) == ecx) {
                    idc[sl].gen = cur_gen; idc[sl].head0 = head0_; idc[sl].id = ecx; idc[sl].node = walk;
                    eax = walk; fl_z = 1; fl_s = 0; goto L_48c2d9;
                }
                walk = rd32(gp(g, walk));
            }
            eax = walk; fl_z = 1; fl_s = 0; goto L_48c2d1;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_48c2c6;
        L_48c2d1: COVX(0x48c2d1);
        /* 48c2d1 xor eax, eax */
        eax = 0u;
        /* 48c2d3 pop esi */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        esi = t12;
        /* 48c2d4 pop ebx */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebx = t13;
        /* 48c2d5 mov esp, ebp */
        esp = ebp;
        /* 48c2d7 pop ebp */
        const uint32_t t14 = rd32(gp(g, esp));
        esp += 4;
        ebp = t14;
        /* 48c2d8 ret  */
        esp += 4;
        goto out;
        L_48c2c6: COVX(0x48c2c6);
        /* 48c2c6 cmp dword ptr [eax + 0x8], ecx */
        const uint32_t t15 = rd32((gp(g, eax) + 0x8));
        const uint32_t t16 = ecx;
        /* 48c2c9 je 0x48c2d9 */
        if (t15 == t16) {
        fl_z = (uint32_t)t15 == (uint32_t)t16; fl_s = ((int32_t)(uint32_t)(t15 - t16) < 0);
        goto L_48c2d9;
        }
        fl_z = (uint32_t)t15 == (uint32_t)t16; fl_s = ((int32_t)(uint32_t)(t15 - t16) < 0);
        goto L_48c2cb;
        L_48c2d9: COVX(0x48c2d9);
        /* 48c2d9 mov ebx, dword ptr [eax + 0x10] */
        ebx = rd32((gp(g, eax) + 0x10));
        /* 48c2dc mov eax, dword ptr [eax + 0xc] */
        eax = rd32((gp(g, eax) + 0xc));
        /* 48c2df mov dword ptr [esp + 0x10], ebx */
        wr32((gp(g, esp) + 0x10), ebx);
        /* 48c2e3 mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 48c2e7 cmp ebx, edx */
        const uint32_t t17 = ebx;
        const uint32_t t18 = edx;
        /* 48c2e9 je 0x48c5d1 */
        if (t17 == t18) {
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_48c5d1;
        }
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_48c2ef;
        L_48c2cb: COVX(0x48c2cb);
        /* 48c2cb mov eax, dword ptr [eax] */
        eax = rd32(gp(g, eax));
        /* 48c2cd cmp eax, edx */
        const uint32_t t19 = eax;
        const uint32_t t20 = edx;
        /* 48c2cf jne 0x48c2c6 */
        if (t19 != t20) {
        fl_z = (uint32_t)t19 == (uint32_t)t20; fl_s = ((int32_t)(uint32_t)(t19 - t20) < 0);
        goto L_48c2c6;
        }
        fl_z = (uint32_t)t19 == (uint32_t)t20; fl_s = ((int32_t)(uint32_t)(t19 - t20) < 0);
        goto L_48c2d1;
        L_48c5d1: COVX(0x48c5d1);
        /* 48c5d1 mov eax, dword ptr [esp + 0x14] */
        eax = rd32((gp(g, esp) + 0x14));
        /* 48c5d5 pop esi */
        const uint32_t t21 = rd32(gp(g, esp));
        esp += 4;
        esi = t21;
        /* 48c5d6 pop ebx */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        ebx = t22;
        /* 48c5d7 mov esp, ebp */
        esp = ebp;
        /* 48c5d9 pop ebp */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        ebp = t23;
        /* 48c5da ret  */
        esp += 4;
        goto out;
        L_48c2ef: COVX(0x48c2ef);
        /* 48c2ef fld dword ptr [0x905b90] */
        const double t24 = (double)ldf(g + (uint32_t)(0x905b90u));
        /* 48c2f5 fldz  */
        { const double n0_ = 0.0; const double n1_ = t24; x[0] = n0_; x[1] = n1_; }
        goto L_48c2f7;
        L_48c2f7: COVX(0x48c2f7);
        FN290_HEAD();   /* (fastnat; regen.sh inserts it) */
        /* 48c2f7 fld dword ptr [edi] */
        const double t25 = (double)ldf(gp(g, edi));
        /* 48c2f9 lea esi, [ebx + 0x18] */
        esi = (uint32_t)(ebx + 0x18u);
        /* 48c2fc fsub dword ptr [esi] */
        const double t26 = R(t25 - (double)ldf(gp(g, esi)));
        /* 48c2fe fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t26);
        /* 48c302 fld dword ptr [esp + 0xc] */
        const double t27 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c306 fmul st(0), st */
        const double t28 = R(t27 * t27);
        /* 48c308 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t28);
        /* 48c30c fld dword ptr [esp + 0xc] */
        const double t29 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c310 fcom st(2) */
        const unsigned t30 = cmpcc(t29, x[1]);
        /* 48c312 fnstsw ax */
        ax_sw = swbase | t30 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c314 test ah, 0x41 */
        /* 48c317 je 0x48c5bd */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t29; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c5bd;
        }
        { const double n0_ = t29; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c31d;
        L_48c5bd: COVX(0x48c5bd);
        /* 48c5bd fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_48c5bf;
        L_48c31d: COVX(0x48c31d);
        /* 48c31d fld dword ptr [edi + 0x8] */
        const double t31 = (double)ldf((gp(g, edi) + 0x8));
        /* 48c320 fsub dword ptr [ebx + 0x20] */
        const double t32 = R(t31 - (double)ldf((gp(g, ebx) + 0x20)));
        /* 48c323 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t32);
        /* 48c327 fld dword ptr [esp + 0xc] */
        const double t33 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c32b fmul st(0), st */
        const double t34 = R(t33 * t33);
        /* 48c32d faddp st(1), st */
        const double t35 = R(x[0] + t34);
        /* 48c32f fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t35);
        /* 48c333 fld dword ptr [esp + 0xc] */
        const double t36 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c337 fcom st(2) */
        const unsigned t37 = cmpcc(t36, x[2]);
        /* 48c339 fnstsw ax */
        ax_sw = swbase | t37 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c33b test ah, 0x41 */
        /* 48c33e je 0x48c5bd */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t36; x[0] = n0_; }
        goto L_48c5bd;
        }
        { const double n0_ = t36; x[0] = n0_; }
        goto L_48c344;
        L_48c5bf: COVX(0x48c5bf);
        /* 48c5bf mov ebx, dword ptr [ebx] */
        ebx = rd32(gp(g, ebx));
        /* 48c5c1 mov dword ptr [esp + 0x10], ebx */
        wr32((gp(g, esp) + 0x10), ebx);
        /* 48c5c5 test ebx, ebx */
        const uint32_t t38 = (ebx & ebx);
        /* 48c5c7 jne 0x48c2f7 */
        if (t38 != 0) {
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_48c2f7;
        }
        fl_z = t38 == 0; fl_s = ((int32_t)t38 < 0);
        goto L_48c5cd;
        L_48c344: COVX(0x48c344);
        /* 48c344 fld dword ptr [edi + 0x4] */
        const double t39 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c347 fsub dword ptr [ebx + 0x1c] */
        const double t40 = R(t39 - (double)ldf((gp(g, ebx) + 0x1c)));
        /* 48c34a fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t40);
        /* 48c34e fld dword ptr [esp + 0xc] */
        const double t41 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c352 fmul st(0), st */
        const double t42 = R(t41 * t41);
        /* 48c354 faddp st(1), st */
        const double t43 = R(x[0] + t42);
        /* 48c356 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t43);
        /* 48c35a fld dword ptr [esp + 0xc] */
        const double t44 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c35e fcomp st(2) */
        const unsigned t45 = cmpcc(t44, x[2]);
        /* 48c360 fnstsw ax */
        ax_sw = swbase | t45 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c362 test ah, 0x41 */
        /* 48c365 je 0x48c5bf */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_48c5bf;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_48c36b;
        L_48c5cd: COVX(0x48c5cd);
        FN290_AT(0);   /* (fastnat; regen.sh inserts it) */
        /* 48c5cd fstp st(1) */
        /* 48c5cf fstp st(0) */
        goto L_48c5d1;
        L_48c36b: COVX(0x48c36b);
        /* 48c36b fld dword ptr [ebx + 0x2c] */
        const double t46 = (double)ldf((gp(g, ebx) + 0x2c));
        /* 48c36e lea edx, [ebx + 0x24] */
        edx = (uint32_t)(ebx + 0x24u);
        /* 48c371 fsub dword ptr [esi + 0x8] */
        const double t47 = R(t46 - (double)ldf((gp(g, esi) + 0x8)));
        /* 48c374 lea ecx, [ebx + 0x30] */
        ecx = (uint32_t)(ebx + 0x30u);
        /* 48c377 fld dword ptr [edi] */
        const double t48 = (double)ldf(gp(g, edi));
        /* 48c379 fsub dword ptr [esi] */
        const double t49 = R(t48 - (double)ldf(gp(g, esi)));
        /* 48c37b fmulp st(1), st */
        const double t50 = R(t47 * t49);
        /* 48c37d fld dword ptr [edi + 0x8] */
        const double t51 = (double)ldf((gp(g, edi) + 0x8));
        /* 48c380 fsub dword ptr [esi + 0x8] */
        const double t52 = R(t51 - (double)ldf((gp(g, esi) + 0x8)));
        /* 48c383 fld dword ptr [edx] */
        const double t53 = (double)ldf(gp(g, edx));
        /* 48c385 fsub dword ptr [esi] */
        const double t54 = R(t53 - (double)ldf(gp(g, esi)));
        /* 48c387 fmulp st(1), st */
        const double t55 = R(t52 * t54);
        /* 48c389 fsubp st(1), st */
        const double t56 = R(t50 - t55);
        /* 48c38b fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t56);
        /* 48c38f fld dword ptr [edi] */
        const double t57 = (double)ldf(gp(g, edi));
        /* 48c391 fsub dword ptr [edx] */
        const double t58 = R(t57 - (double)ldf(gp(g, edx)));
        /* 48c393 fld dword ptr [ecx + 0x8] */
        const double t59 = (double)ldf((gp(g, ecx) + 0x8));
        /* 48c396 fsub dword ptr [edx + 0x8] */
        const double t60 = R(t59 - (double)ldf((gp(g, edx) + 0x8)));
        /* 48c399 fmulp st(1), st */
        const double t61 = R(t58 * t60);
        /* 48c39b fld dword ptr [edi + 0x8] */
        const double t62 = (double)ldf((gp(g, edi) + 0x8));
        /* 48c39e fsub dword ptr [edx + 0x8] */
        const double t63 = R(t62 - (double)ldf((gp(g, edx) + 0x8)));
        /* 48c3a1 fld dword ptr [ecx] */
        const double t64 = (double)ldf(gp(g, ecx));
        /* 48c3a3 fsub dword ptr [edx] */
        const double t65 = R(t64 - (double)ldf(gp(g, edx)));
        /* 48c3a5 fmulp st(1), st */
        const double t66 = R(t63 * t65);
        /* 48c3a7 fsubp st(1), st */
        const double t67 = R(t61 - t66);
        /* 48c3a9 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t67);
        /* 48c3ad fld dword ptr [esp + 0xc] */
        const double t68 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c3b1 fld st(0) */
        /* 48c3b3 fld dword ptr [esp + 0x18] */
        const double t69 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c3b7 fld st(0) */
        /* 48c3b9 fmulp st(2), st */
        const double t70 = R(t68 * t69);
        /* 48c3bb fxch st(1) */
        /* 48c3bd fcomp st(3) */
        const unsigned t71 = cmpcc(t70, x[0]);
        /* 48c3bf fnstsw ax */
        ax_sw = swbase | t71 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c3c1 test ah, 0x5 */
        /* 48c3c4 jnp 0x48c5bb */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t69; const double n1_ = t68; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48c5bb;
        }
        { const double n0_ = t69; const double n1_ = t68; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48c3ca;
        L_48c5bb: COVX(0x48c5bb);
        /* 48c5bb fstp st(1) */
        { const double n1_ = x[2]; const double n2_ = x[3]; x[1] = n1_; x[2] = n2_; }
        goto L_48c5bd;
        L_48c3ca: COVX(0x48c3ca);
        /* 48c3ca fld dword ptr [esi + 0x8] */
        const double t72 = (double)ldf((gp(g, esi) + 0x8));
        /* 48c3cd fsub dword ptr [ecx + 0x8] */
        const double t73 = R(t72 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 48c3d0 fld dword ptr [edi] */
        const double t74 = (double)ldf(gp(g, edi));
        /* 48c3d2 fsub dword ptr [ecx] */
        const double t75 = R(t74 - (double)ldf(gp(g, ecx)));
        /* 48c3d4 fmulp st(1), st */
        const double t76 = R(t73 * t75);
        /* 48c3d6 fld dword ptr [esi] */
        const double t77 = (double)ldf(gp(g, esi));
        /* 48c3d8 fsub dword ptr [ecx] */
        const double t78 = R(t77 - (double)ldf(gp(g, ecx)));
        /* 48c3da fld dword ptr [edi + 0x8] */
        const double t79 = (double)ldf((gp(g, edi) + 0x8));
        /* 48c3dd fsub dword ptr [ecx + 0x8] */
        const double t80 = R(t79 - (double)ldf((gp(g, ecx) + 0x8)));
        /* 48c3e0 fmulp st(1), st */
        const double t81 = R(t78 * t80);
        /* 48c3e2 fsubp st(1), st */
        const double t82 = R(t76 - t81);
        /* 48c3e4 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t82);
        /* 48c3e8 fld dword ptr [esp + 0x18] */
        const double t83 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c3ec fld st(0) */
        /* 48c3ee fmulp st(3), st */
        const double t84 = R(x[1] * t83);
        /* 48c3f0 fxch st(2) */
        /* 48c3f2 fcomp st(3) */
        const unsigned t85 = cmpcc(t84, x[2]);
        /* 48c3f4 fnstsw ax */
        ax_sw = swbase | t85 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c3f6 test ah, 0x5 */
        /* 48c3f9 jnp 0x48c5bb */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n1_ = t83; x[1] = n1_; }
        goto L_48c5bb;
        }
        { const double n1_ = t83; x[1] = n1_; }
        goto L_48c3ff;
        L_48c3ff: COVX(0x48c3ff);
        /* 48c3ff fmulp st(1), st */
        const double t86 = R(x[1] * x[0]);
        /* 48c401 fcomp st(1) */
        const unsigned t87 = cmpcc(t86, x[2]);
        /* 48c403 fnstsw ax */
        ax_sw = swbase | t87 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c405 test ah, 0x5 */
        /* 48c408 jnp 0x48c5bf */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_48c5bf;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_48c40e;
        L_48c40e: COVX(0x48c40e);
        FN290_AT(1);   /* (fastnat; regen.sh inserts it) */
        /* 48c40e fstp st(1) */
        /* 48c410 lea eax, [esp + 0x24] */
        eax = (uint32_t)(esp + 0x24u);
        /* 48c414 fstp st(0) */
        /* 48c416 call 0x48af70 */
        CALL(sub_48af70, 0x48af70u, 0x48c41bu, 0, 0);
        /* 48c41b fld dword ptr [esp + 0x28] */
        const double t88 = (double)ldf((gp(g, esp) + 0x28));
        /* 48c41f fld st(0) */
        /* 48c421 fmul st(0), st */
        const double t89 = R(t88 * t88);
        /* 48c423 fld qword ptr [0x904ff8] */
        const double t90 = ldd(g + (uint32_t)(0x904ff8u));
        /* 48c429 fcomp st(1) */
        const unsigned t91 = cmpcc(t90, t89);
        /* 48c42b fnstsw ax */
        ax_sw = swbase | t91 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c42d test ah, 0x41 */
        /* 48c430 je 0x48c49c */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t89; const double n1_ = t88; x[0] = n0_; x[1] = n1_; }
        goto L_48c49c;
        }
        { const double n0_ = t89; const double n1_ = t88; x[0] = n0_; x[1] = n1_; }
        goto L_48c432;
        L_48c49c: COVX(0x48c49c);
        /* 48c49c mov ebx, dword ptr [esp + 0x10] */
        ebx = rd32((gp(g, esp) + 0x10));
        /* 48c4a0 fstp st(1) */
        /* 48c4a2 fstp st(0) */
        /* 48c4a4 fldz  */
        /* 48c4a6 fld dword ptr [0x905b90] */
        const double t92 = (double)ldf(g + (uint32_t)(0x905b90u));
        /* 48c4ac fxch st(1) */
        /* 48c4ae jmp 0x48c5bf */
        { const double n0_ = 0.0; const double n1_ = t92; x[0] = n0_; x[1] = n1_; }
        goto L_48c5bf;
        L_48c432: COVX(0x48c432);
        /* 48c432 fld dword ptr [esi + 0x4] */
        const double t93 = (double)ldf((gp(g, esi) + 0x4));
        /* 48c435 fmul st, st(2) */
        const double t94 = R(t93 * x[1]);
        /* 48c437 fld dword ptr [esi] */
        const double t95 = (double)ldf(gp(g, esi));
        /* 48c439 fld dword ptr [esp + 0x24] */
        const double t96 = (double)ldf((gp(g, esp) + 0x24));
        /* 48c43d fld st(0) */
        /* 48c43f fmulp st(2), st */
        const double t97 = R(t95 * t96);
        /* 48c441 fxch st(2) */
        /* 48c443 faddp st(1), st */
        const double t98 = R(t97 + t94);
        /* 48c445 fld dword ptr [esi + 0x8] */
        const double t99 = (double)ldf((gp(g, esi) + 0x8));
        /* 48c448 fld dword ptr [esp + 0x2c] */
        const double t100 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48c44c fld st(0) */
        /* 48c44e fmulp st(2), st */
        const double t101 = R(t99 * t100);
        /* 48c450 fxch st(2) */
        /* 48c452 faddp st(1), st */
        const double t102 = R(t101 + t98);
        /* 48c454 fchs  */
        const double t103 = -t102;
        /* 48c456 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t103);
        /* 48c45a fld dword ptr [esp + 0x18] */
        const double t104 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c45e fld dword ptr [edi] */
        const double t105 = (double)ldf(gp(g, edi));
        /* 48c460 fmul st, st(3) */
        const double t106 = R(t105 * t96);
        /* 48c462 fld dword ptr [edi + 0x8] */
        const double t107 = (double)ldf((gp(g, edi) + 0x8));
        /* 48c465 fmul st, st(3) */
        const double t108 = R(t107 * t100);
        /* 48c467 faddp st(1), st */
        const double t109 = R(t106 + t108);
        /* 48c469 faddp st(1), st */
        const double t110 = R(t104 + t109);
        /* 48c46b fdivrp st(4), st */
        const double t111 = R(t110 / x[1]);
        /* 48c46d fxch st(3) */
        /* 48c46f fchs  */
        const double t112 = -t111;
        /* 48c471 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t112);
        /* 48c475 fld dword ptr [esp + 0xc] */
        const double t113 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c479 fld dword ptr [edi + 0x4] */
        const double t114 = (double)ldf((gp(g, edi) + 0x4));
        /* 48c47c fcomp st(1) */
        const unsigned t115 = cmpcc(t114, t113);
        /* 48c47e fnstsw ax */
        ax_sw = swbase | t115 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c480 test ah, 0x41 */
        /* 48c483 jne 0x48c4b3 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t113; const double n1_ = t96; const double n2_ = x[0]; const double n3_ = t100; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48c4b3;
        }
        { const double n0_ = t113; const double n1_ = t96; const double n2_ = x[0]; const double n3_ = t100; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48c485;
        L_48c4b3: COVX(0x48c4b3);
        /* 48c4b3 cmp dword ptr [edi + 0x2c], 0x0 */
        const uint32_t t116 = rd32((gp(g, edi) + 0x2c));
        const uint32_t t117 = 0x0u;
        /* 48c4b7 lea ebx, [edi + 0x2c] */
        ebx = (uint32_t)(edi + 0x2cu);
        /* 48c4ba je 0x48c4ca */
        if (t116 == t117) {
        fl_z = (uint32_t)t116 == (uint32_t)t117; fl_s = ((int32_t)(uint32_t)(t116 - t117) < 0);
        goto L_48c4ca;
        }
        fl_z = (uint32_t)t116 == (uint32_t)t117; fl_s = ((int32_t)(uint32_t)(t116 - t117) < 0);
        goto L_48c4bc;
        L_48c485: COVX(0x48c485);
        /* 48c485 cmp dword ptr [edi + 0xc], 0x0 */
        const uint32_t t118 = rd32((gp(g, edi) + 0xc));
        const uint32_t t119 = 0x0u;
        /* 48c489 lea ebx, [edi + 0xc] */
        ebx = (uint32_t)(edi + 0xcu);
        /* 48c48c je 0x48c4ca */
        if (t118 == t119) {
        fl_z = (uint32_t)t118 == (uint32_t)t119; fl_s = ((int32_t)(uint32_t)(t118 - t119) < 0);
        goto L_48c4ca;
        }
        fl_z = (uint32_t)t118 == (uint32_t)t119; fl_s = ((int32_t)(uint32_t)(t118 - t119) < 0);
        goto L_48c48e;
        L_48c4ca: COVX(0x48c4ca);
        /* 48c4ca fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c4cc;
        L_48c4bc: COVX(0x48c4bc);
        /* 48c4bc fld dword ptr [edi + 0x3c] */
        const double t120 = (double)ldf((gp(g, edi) + 0x3c));
        /* 48c4bf fcompp  */
        const unsigned t121 = cmpcc(t120, x[0]);
        /* 48c4c1 fnstsw ax */
        ax_sw = swbase | t121 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c4c3 test ah, 0x41 */
        /* 48c4c6 jne 0x48c49a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c49a;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c4c8;
        L_48c48e: COVX(0x48c48e);
        /* 48c48e fld dword ptr [edi + 0x1c] */
        const double t122 = (double)ldf((gp(g, edi) + 0x1c));
        /* 48c491 fcompp  */
        const unsigned t123 = cmpcc(t122, x[0]);
        /* 48c493 fnstsw ax */
        ax_sw = swbase | t123 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c495 test ah, 0x5 */
        /* 48c498 jnp 0x48c4cc */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c4cc;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48c49a;
        L_48c4cc: COVX(0x48c4cc);
        /* 48c4cc test ebx, ebx */
        const uint32_t t124 = (ebx & ebx);
        /* 48c4ce je 0x48c49a */
        if (t124 == 0) {
        fl_z = t124 == 0; fl_s = ((int32_t)t124 < 0);
        goto L_48c49a;
        }
        fl_z = t124 == 0; fl_s = ((int32_t)t124 < 0);
        goto L_48c4d0;
        L_48c49a: COVX(0x48c49a);
        /* 48c49a fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_48c49c;
        L_48c4c8: COVX(0x48c4c8);
        /* 48c4c8 jmp 0x48c4cc */
        goto L_48c4cc;
        L_48c4d0: COVX(0x48c4d0);
        /* 48c4d0 fmul st(0), st */
        const double t125 = R(x[0] * x[0]);
        /* 48c4d2 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t125);
        /* 48c4d6 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[1]);
        /* 48c4da fmul st(0), st */
        const double t126 = R(x[2] * x[2]);
        /* 48c4dc fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t126);
        /* 48c4e0 fld dword ptr [esp + 0x18] */
        const double t127 = (double)ldf((gp(g, esp) + 0x18));
        /* 48c4e4 fadd dword ptr [esp + 0x14] */
        const double t128 = R(t127 + (double)ldf((gp(g, esp) + 0x14)));
        /* 48c4e8 fadd dword ptr [esp + 0x1c] */
        const double t129 = R(t128 + (double)ldf((gp(g, esp) + 0x1c)));
        /* 48c4ec fldz  */
        /* 48c4ee fcom st(1) */
        const unsigned t130 = cmpcc(0.0, t129);
        /* 48c4f0 fnstsw ax */
        ax_sw = swbase | t130 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c4f2 test ah, 0x5 */
        /* 48c4f5 jp 0x48c4fb */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t129; x[0] = n0_; x[1] = n1_; }
        goto L_48c4fb;
        }
        { const double n0_ = 0.0; const double n1_ = t129; x[0] = n0_; x[1] = n1_; }
        goto L_48c4f7;
        L_48c4fb: COVX(0x48c4fb);
        /* 48c4fb fstp st(1) */
        goto L_48c4fd;
        L_48c4f7: COVX(0x48c4f7);
        /* 48c4f7 fstp st(0) */
        /* 48c4f9 jmp 0x48c4fd */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_48c4fd;
        L_48c4fd: COVX(0x48c4fd);
        /* 48c4fd call 0x8290a0 */
        CALL(sub_8290a0, 0x8290a0u, 0x48c502u, 1, 1);
        /* 48c502 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 48c506 fld dword ptr [esp + 0x1c] */
        const double t131 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48c50a fld dword ptr [0x8af004] */
        const double t132 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48c510 fucom st(1) */
        const unsigned t133 = cmpcc(t132, t131);
        /* 48c512 fnstsw ax */
        ax_sw = swbase | t133 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48c514 fstp st(1) */
        /* 48c516 test ah, 0x44 */
        /* 48c519 jp 0x48c52b */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t132; x[0] = n0_; }
        goto L_48c52b;
        }
        { const double n0_ = t132; x[0] = n0_; }
        goto L_48c51b;
        L_48c52b: COVX(0x48c52b);
        /* 48c52b fstp st(0) */
        /* 48c52d lea esi, [esp + 0x24] */
        esi = (uint32_t)(esp + 0x24u);
        /* 48c531 call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x48c536u, 0, 1);
        /* 48c536 fstp st(0) */
        goto L_48c538;
        L_48c51b: COVX(0x48c51b);
        /* 48c51b fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)x[0]);
        /* 48c51f fld1  */
        /* 48c521 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)1.0);
        /* 48c525 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)x[0]);
        /* 48c529 jmp 0x48c538 */
        goto L_48c538;
        L_48c538: COVX(0x48c538);
        /* 48c538 mov ecx, dword ptr [esp + 0x20] */
        ecx = rd32((gp(g, esp) + 0x20));
        /* 48c53c fld dword ptr [esp + 0xc] */
        const double t134 = (double)ldf((gp(g, esp) + 0xc));
        /* 48c540 mov edx, dword ptr [esp + 0x24] */
        edx = rd32((gp(g, esp) + 0x24));
        /* 48c544 fstp dword ptr [ebx + 0x10] */
        stf((gp(g, ebx) + 0x10), (float)t134);
        /* 48c547 mov eax, dword ptr [esp + 0x28] */
        eax = rd32((gp(g, esp) + 0x28));
        /* 48c54b fld dword ptr [esp + 0x24] */
        const double t135 = (double)ldf((gp(g, esp) + 0x24));
        /* 48c54f fld dword ptr [esp + 0x28] */
        const double t136 = (double)ldf((gp(g, esp) + 0x28));
        /* 48c553 mov dword ptr [ebx + 0x4], ecx */
        wr32((gp(g, ebx) + 0x4), ecx);
        /* 48c556 mov ecx, dword ptr [esp + 0x2c] */
        ecx = rd32((gp(g, esp) + 0x2c));
        /* 48c55a mov dword ptr [ebx + 0x14], edx */
        wr32((gp(g, ebx) + 0x14), edx);
        /* 48c55d mov dword ptr [ebx + 0x18], eax */
        wr32((gp(g, ebx) + 0x18), eax);
        /* 48c560 mov dword ptr [esp + 0x14], 0x1 */
        wr32((gp(g, esp) + 0x14), 0x1u);
        /* 48c568 mov dword ptr [ebx], 0x1 */
        wr32(gp(g, ebx), 0x1u);
        /* 48c56e mov dword ptr [ebx + 0x1c], ecx */
        wr32((gp(g, ebx) + 0x1c), ecx);
        /* 48c571 call 0x859b6a */
        { const double n0_ = t136; const double n1_ = t135; x[0] = n0_; x[1] = n1_; }
        CALL(sub_859b6a, 0x859b6au, 0x48c576u, 2, 1);
        /* 48c576 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 48c57a fld dword ptr [esp + 0x1c] */
        const double t137 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48c57e fmul qword ptr [0x905658] */
        const double t138 = R(t137 * ldd(g + (uint32_t)(0x905658u)));
        /* 48c584 call 0x8287c0 */
        { const double n0_ = t138; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x48c589u, 1, 0);
        /* 48c589 fld dword ptr [esp + 0x2c] */
        const double t139 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48c58d mov dword ptr [ebx + 0xc], eax */
        wr32((gp(g, ebx) + 0xc), eax);
        /* 48c590 call 0x86bc80 */
        { const double n0_ = t139; x[0] = n0_; }
        CALL(sub_86bc80, 0x86bc80u, 0x48c595u, 1, 1);
        /* 48c595 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 48c599 fld dword ptr [esp + 0x1c] */
        const double t140 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48c59d fmul qword ptr [0x904db8] */
        const double t141 = R(t140 * ldd(g + (uint32_t)(0x904db8u)));
        /* 48c5a3 call 0x8287c0 */
        { const double n0_ = t141; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x48c5a8u, 1, 0);
        /* 48c5a8 fldz  */
        /* 48c5aa fld dword ptr [0x905b90] */
        const double t142 = (double)ldf(g + (uint32_t)(0x905b90u));
        /* 48c5b0 mov dword ptr [ebx + 0x8], eax */
        wr32((gp(g, ebx) + 0x8), eax);
        /* 48c5b3 mov ebx, dword ptr [esp + 0x10] */
        ebx = rd32((gp(g, esp) + 0x10));
        /* 48c5b7 fxch st(1) */
        /* 48c5b9 jmp 0x48c5bf */
        { const double n0_ = 0.0; const double n1_ = t142; x[0] = n0_; x[1] = n1_; }
        goto L_48c5bf;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_48c290_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_48c290(s, g, SELF, 0); }
static __attribute__((noinline, hot)) void body_48c290_lean(u8 *s, u8 *g, const uint32_t SELF) { body_48c290(s, g, SELF, 2); }
#ifdef SA2V_WQ_CENSUS
#define sub_48c290 wq_real_48c290
#endif
/* ---- Wave 31 Part 3: Direct C 0x48C290 (single-pass bmask + inline normal/plane/trig, zero guest CALLs) ---- */
extern volatile uint32_t sa2v_be80_mut_gen __attribute__((weak));
static struct { uint32_t gen, mgen, head0, id, node; } sa2v_c290_idc[64];
static struct { uint32_t gen, mgen, head0, id, pb0, pb1, pb2; int32_t ret; uint32_t res[16]; } sa2v_c290_memo[512];

__attribute__((hot))
int sa2v_c290_direct(u8 *s, u8 *g, uint32_t obj_id, uint32_t edi) {
    if (__builtin_expect(sa2v_fastnat != 1 || !sa2v_sensor_cache || !pc24(s), 0)) return -1;
    const uint32_t pb0 = rd32(g + edi), pb1 = rd32(g + edi + 4u), pb2 = rd32(g + edi + 8u);
    if (__builtin_expect(((pb0 & 0x7FFFFFFFu) >= 0x4E800000u) | ((pb1 & 0x7FFFFFFFu) >= 0x4E800000u) | ((pb2 & 0x7FFFFFFFu) >= 0x4E800000u), 0)) return -1;

    const uint32_t head0 = rd32(g + 0x1A5A400u);
    const uint32_t cur_gen = sa2v_sc_gen;
    const uint32_t cur_mgen = (&sa2v_be80_mut_gen != NULL) ? sa2v_be80_mut_gen : cur_gen;
    const unsigned msl = (((obj_id * 2654435761u) ^ (pb0 >> 8) ^ (pb1 >> 4) ^ pb2) * 2654435761u) >> 23;
    if (__builtin_expect(sa2v_c290_memo[msl].gen == cur_gen && sa2v_c290_memo[msl].mgen == cur_mgen &&
                         sa2v_c290_memo[msl].head0 == head0 &&
                         sa2v_c290_memo[msl].id == obj_id && sa2v_c290_memo[msl].pb0 == pb0 &&
                         sa2v_c290_memo[msl].pb1 == pb1 && sa2v_c290_memo[msl].pb2 == pb2, 0)) {
        const int32_t mret = sa2v_c290_memo[msl].ret;
        if (mret) memcpy(g + edi + 0x0Cu, sa2v_c290_memo[msl].res, 64u);
        else {
            const float mp1 = ldf(g + edi + 4u);
            wr32(g + edi + 0x0Cu, 0u);
            wr32(g + edi + 0x2Cu, 0u);
            stf(g + edi + 0x1Cu, (float)((double)mp1 + 220.0));
            stf(g + edi + 0x3Cu, (float)((double)mp1 - 220.0));
        }
        return mret;
    }

    const float p0 = ldf(g + edi), p1 = ldf(g + edi + 4u), p2 = ldf(g + edi + 8u);
    wr32(g + edi + 0x0Cu, 0u);
    wr32(g + edi + 0x2Cu, 0u);
    stf(g + edi + 0x1Cu, (float)((double)p1 + 220.0));
    stf(g + edi + 0x3Cu, (float)((double)p1 - 220.0));
    if (!head0) return 0;

    uint32_t node = 0u;
    const unsigned sl = (obj_id * 2654435761u) >> 26;
    if (__builtin_expect(sa2v_c290_idc[sl].gen == cur_gen && sa2v_c290_idc[sl].mgen == cur_mgen &&
                         sa2v_c290_idc[sl].head0 == head0 &&
                         sa2v_c290_idc[sl].id == obj_id && sa2v_c290_idc[sl].node != 0u, 1)) {
        const uint32_t cn = sa2v_c290_idc[sl].node;
        if (__builtin_expect(rd32(g + cn + 8u) == obj_id, 1)) node = cn;
    }
    if (!node) {
        for (uint32_t w = head0; w != 0u; w = rd32(g + w)) {
            if (rd32(g + w + 8u) == obj_id) {
                sa2v_c290_idc[sl].gen = cur_gen; sa2v_c290_idc[sl].mgen = cur_mgen; sa2v_c290_idc[sl].head0 = head0;
                sa2v_c290_idc[sl].id = obj_id;   sa2v_c290_idc[sl].node = w;
                node = w;
                break;
            }
        }
        if (!node) return 0;
    }

    const uint32_t poly_head = rd32(g + node + 0x10u);
    if (!poly_head) return 0;
    const uint32_t obj_attr = rd32(g + node + 0x0Cu);

    const float r = ldf(g + 0x905B90u); /* 48400.0f */
    const uint32_t rb = fn_bits(r);
    if (__builtin_expect(rb >= 0x7F800000u || r >= 0x1p60f, 0)) return -1;

    uint32_t start_idx = 0u;
    const sa2v_sc_chain *ch = sa2v_sc_chain_get_sub(g, poly_head, &start_idx);
    if (__builtin_expect(ch && !ch->ok_finite, 0)) return -1;

    int any_hit = 0;
    int has_fl = 0, has_cl = 0;
    float best_fl_y = 0.0f, best_fl_nx = 0.0f, best_fl_ny = 1.0f, best_fl_nz = 0.0f;
    float best_cl_y = 0.0f, best_cl_nx = 0.0f, best_cl_ny = 1.0f, best_cl_nz = 0.0f;
    const double ny2_min = ldd(g + 0x904FF8u);

    if (__builtin_expect(!ch, 0)) {
        /* Wave 32B/33/34A: walk uncached/held moving chains (<= 2048 polys) directly in pure f32 instead of 52 KB body_48c290_lean */
        uint32_t cur = poly_head, steps = 0u;
        while (cur) {
            if (++steps > 2048u || cur < 0x10000u || cur >= 0x0C000000u) return -1;
            const u8 *nd = g + cur;
            cur = rd32(nd);
            if (cur) __builtin_prefetch(g + cur, 0, 0);
            const uint32_t w6 = rd32(nd + 0x18u), w7 = rd32(nd + 0x1Cu), w8 = rd32(nd + 0x20u);
            if (__builtin_expect(!(scc_fin30_ok(w6) & scc_fin30_ok(w7) & scc_fin30_ok(w8)), 0)) return -1;
            float a0, a1, a2; memcpy(&a0, &w6, 4); memcpy(&a1, &w7, 4); memcpy(&a2, &w8, 4);
            const float dx = p0 - a0, sx = dx * dx;
            if (sx > r) continue;
            const float dz = p2 - a2, sxz = sx + dz * dz;
            if (sxz > r) continue;
            const float dy = p1 - a1, sxyz = sxz + dy * dy;
            if (sxyz > r) continue;

            const uint32_t w9 = rd32(nd + 0x24u), w11 = rd32(nd + 0x2Cu), w12 = rd32(nd + 0x30u), w14 = rd32(nd + 0x38u);
            if (__builtin_expect(!(scc_fin30_ok(w9) & scc_fin30_ok(w11) & scc_fin30_ok(w12) & scc_fin30_ok(w14)), 0)) return -1;
            const float b0 = ldf(nd + 0x24u), b1 = ldf(nd + 0x28u), b2 = ldf(nd + 0x2Cu);
            const float c0 = ldf(nd + 0x30u), c1 = ldf(nd + 0x34u), c2 = ldf(nd + 0x38u);
            const float gf = (b2 - a2) * (p0 - a0) - (p2 - a2) * (b0 - a0);
            const float nf = (p0 - b0) * (c2 - b2) - (p2 - b2) * (c0 - b0);
            if (nf * gf < 0.0f) continue;
            const float xf = (a2 - c2) * (p0 - c0) - (a0 - c0) * (p2 - c2);
            if (nf * xf < 0.0f || gf * xf < 0.0f) continue;
            if (__builtin_expect(!(gf == gf && nf == nf && xf == xf), 0)) return -1;

            const float e1x = b0 - a0, e1y = b1 - a1, e1z = b2 - a2;
            const float d2x = a0 - c0, d2y = a1 - c1, d2z = a2 - c2;
            const float nx = e1z * d2y - e1y * d2z;
            const float ny = e1x * d2z - e1z * d2x;
            const float nz = e1y * d2x - e1x * d2y;
            if ((double)(ny * ny) < ny2_min) continue;

            const float d_plane = -(((a0 * nx) + (a1 * ny)) + (a2 * nz));
            const float y_hit = -(((p0 * nx + p2 * nz) + d_plane) / ny);
            if (__builtin_expect(!(y_hit == y_hit), 0)) return -1;

            if (p1 <= y_hit) {
                if (!has_cl || y_hit < best_cl_y) {
                    has_cl = 1; any_hit = 1;
                    best_cl_y = y_hit; best_cl_nx = nx; best_cl_ny = ny; best_cl_nz = nz;
                }
            } else {
                if (!has_fl || y_hit > best_fl_y) {
                    has_fl = 1; any_hit = 1;
                    best_fl_y = y_hit; best_fl_nx = nx; best_fl_ny = ny; best_fl_nz = nz;
                }
            }
        }
        goto c290_finish;
    }

    if (p0 < ch->min_x) { const float d = p0 - ch->min_x; if (d * d > r) goto c290_finish; }
    else if (p0 > ch->max_x) { const float d = p0 - ch->max_x; if (d * d > r) goto c290_finish; }
    if (p2 < ch->min_z) { const float d = p2 - ch->min_z; if (d * d > r) goto c290_finish; }
    else if (p2 > ch->max_z) { const float d = p2 - ch->max_z; if (d * d > r) goto c290_finish; }
    if (p1 < ch->min_y) { const float d = p1 - ch->min_y; if (d * d > r) goto c290_finish; }
    else if (p1 > ch->max_y) { const float d = p1 - ch->max_y; if (d * d > r) goto c290_finish; }

    const sa2v_scc_tri *tris = &sa2v_scc_tris[ch->off];

    if (ch->bmask < 0) {
        /* Wave 32: handle small (<16-tri) & unbinned chains directly instead of falling back to 52 KB body_48c290_lean */
        const uint32_t nn = ch->nn;
        for (uint32_t i = start_idx; i < nn; i++) {
            const sa2v_scc_tri *tr = &tris[i];
            const float a0 = tr->v0x, a1 = tr->v0y, a2 = tr->v0z;
            const float dx = p0 - a0, sx = dx * dx;
            if (sx > r) continue;
            const float dz = p2 - a2, sxz = sx + dz * dz;
            if (sxz > r) continue;
            const float dy = p1 - a1, sxyz = sxz + dy * dy;
            if (sxyz > r) continue;

            const float b0 = tr->v1x, b1 = tr->v1y, b2 = tr->v1z;
            const float c0 = tr->v2x, c1 = tr->v2y, c2 = tr->v2z;
            const float gf = (b2 - a2) * (p0 - a0) - (p2 - a2) * (b0 - a0);
            const float nf = (p0 - b0) * (c2 - b2) - (p2 - b2) * (c0 - b0);
            if (nf * gf < 0.0f) continue;
            const float xf = (a2 - c2) * (p0 - c0) - (a0 - c0) * (p2 - c2);
            if (nf * xf < 0.0f || gf * xf < 0.0f) continue;
            if (__builtin_expect(!(gf == gf && nf == nf && xf == xf), 0)) return -1;

            const float e1x = b0 - a0, e1y = b1 - a1, e1z = b2 - a2;
            const float d2x = a0 - c0, d2y = a1 - c1, d2z = a2 - c2;
            const float nx = e1z * d2y - e1y * d2z;
            const float ny = e1x * d2z - e1z * d2x;
            const float nz = e1y * d2x - e1x * d2y;
            if ((double)(ny * ny) < ny2_min) continue;

            const float d_plane = -(((a0 * nx) + (a1 * ny)) + (a2 * nz));
            const float y_hit = -(((p0 * nx + p2 * nz) + d_plane) / ny);
            if (__builtin_expect(!(y_hit == y_hit), 0)) return -1;

            if (p1 <= y_hit) {
                if (!has_cl || y_hit < best_cl_y) {
                    has_cl = 1; any_hit = 1;
                    best_cl_y = y_hit; best_cl_nx = nx; best_cl_ny = ny; best_cl_nz = nz;
                }
            } else {
                if (!has_fl || y_hit > best_fl_y) {
                    has_fl = 1; any_hit = 1;
                    best_fl_y = y_hit; best_fl_nx = nx; best_fl_ny = ny; best_fl_nz = nz;
                }
            }
        }
    } else {
    const sa2v_sc_bmask *bm = &sa2v_scc_bmasks[ch->bmask];
    const uint32_t cx = scc_bm_bin_n(p0, bm->mn_x, bm->mx_x, bm->inv_x, SCC_BM_XZBINS);
    const uint32_t cz = scc_bm_bin_n(p2, bm->mn_z, bm->mx_z, bm->inv_z, SCC_BM_XZBINS);
    if (__builtin_expect((cx == SCC_BM_XZBINS || cz == SCC_BM_XZBINS) && !bm->any_not_xz, 0)) goto c290_finish;
    const uint32_t *bxp = bm->bx[cx], *bzp = bm->bz[cz], *mnxz = bm->m_not_xz, *mwall = bm->m_wall;
    const uint32_t w0 = start_idx >> 5, first_mask = ~((1u << (start_idx & 31u)) - 1u);
    const uint32_t nw = bm->nw;

    const float dr_f = (rb == 0x473D1000u) ? 220.0f : __builtin_sqrtf(r);
    const int use_y = bm->inv_y > 0.0f && (bm->mx_y - bm->mn_y) > 2.0f * dr_f;
    uint32_t cy0 = 0u, cy1 = SCC_BM_YBINS - 1u;
    int y_mode = 0;
    if (use_y) {
        const float ypad = (__builtin_fabsf(p1) + dr_f) * 1e-4f + 1.0f;
        const float ylo = p1 - dr_f - ypad, yhi = p1 + dr_f + ypad;
        if (yhi < bm->mn_y || ylo > bm->mx_y) { y_mode = 2; }
        else {
            const float f0 = (ylo - bm->mn_y) * bm->inv_y;
            const float f1 = (yhi - bm->mn_y) * bm->inv_y;
            cy0 = (f0 <= 0.0f) ? 0u : (f0 >= (float)(SCC_BM_YBINS - 1u) ? (SCC_BM_YBINS - 1u) : (uint32_t)f0);
            cy1 = (f1 <= 0.0f) ? 0u : (f1 >= (float)(SCC_BM_YBINS - 1u) ? (SCC_BM_YBINS - 1u) : (uint32_t)f1);
            if (cy0 <= cy1 && (cy1 - cy0) <= 5u) y_mode = 1;
        }
    }

    for (uint32_t w = w0; w < nw; w++) {
        uint32_t cand = ((bxp[w] & bzp[w]) | mnxz[w]) & ~mwall[w];
        if (w == w0) cand &= first_mask;
        if (y_mode && cand) {
            if (y_mode == 2) cand &= (mnxz[w] | (bm->m_not_xy[w] & bm->m_not_yz[w] & bm->m_not_zx[w]));
            else if ((cand & (cand - 1u)) != 0u) {
                uint32_t ym = mnxz[w] | (bm->m_not_xy[w] & bm->m_not_yz[w] & bm->m_not_zx[w]);
                for (uint32_t cy = cy0; cy <= cy1; cy++) ym |= bm->by[cy][w];
                cand &= ym;
            }
        }
        while (cand) {
            const uint32_t k = (uint32_t)__builtin_ctz(cand); cand &= cand - 1u;
            const sa2v_scc_tri *tr = &tris[(w << 5) | k];
            const float a0 = tr->v0x, a1 = tr->v0y, a2 = tr->v0z;
            const float dx = p0 - a0, sx = dx * dx;
            if (sx > r) continue;
            const float dz = p2 - a2, sxz = sx + dz * dz;
            if (sxz > r) continue;
            const float dy = p1 - a1, sxyz = sxz + dy * dy;
            if (sxyz > r) continue;

            const float b0 = tr->v1x, b1 = tr->v1y, b2 = tr->v1z;
            const float c0 = tr->v2x, c1 = tr->v2y, c2 = tr->v2z;
            const float gf = (b2 - a2) * (p0 - a0) - (p2 - a2) * (b0 - a0);
            const float nf = (p0 - b0) * (c2 - b2) - (p2 - b2) * (c0 - b0);
            if (nf * gf < 0.0f) continue;
            const float xf = (a2 - c2) * (p0 - c0) - (a0 - c0) * (p2 - c2);
            if (nf * xf < 0.0f || gf * xf < 0.0f) continue;
            if (__builtin_expect(!(gf == gf && nf == nf && xf == xf), 0)) return -1;

            const float e1x = b0 - a0, e1y = b1 - a1, e1z = b2 - a2;
            const float d2x = a0 - c0, d2y = a1 - c1, d2z = a2 - c2;
            const float nx = e1z * d2y - e1y * d2z;
            const float ny = e1x * d2z - e1z * d2x;
            const float nz = e1y * d2x - e1x * d2y;
            if ((double)(ny * ny) < ny2_min) continue;

            const float d_plane = -(((a0 * nx) + (a1 * ny)) + (a2 * nz));
            const float y_hit = -(((p0 * nx + p2 * nz) + d_plane) / ny);
            if (__builtin_expect(!(y_hit == y_hit), 0)) return -1;

            if (p1 <= y_hit) {
                if (!has_cl || y_hit < best_cl_y) {
                    has_cl = 1; any_hit = 1;
                    best_cl_y = y_hit; best_cl_nx = nx; best_cl_ny = ny; best_cl_nz = nz;
                }
            } else {
                if (!has_fl || y_hit > best_fl_y) {
                    has_fl = 1; any_hit = 1;
                    best_fl_y = y_hit; best_fl_nx = nx; best_fl_ny = ny; best_fl_nz = nz;
                }
            }
        }
    }
    }

c290_finish:
    if (has_fl) {
        float nx = best_fl_nx, ny = best_fl_ny, nz = best_fl_nz;
        const float l2 = (ny * ny + nx * nx) + nz * nz;
        const float len = (l2 > 0.0f) ? __builtin_sqrtf(l2) : 0.0f;
        if (len == 0.0f) { nx = 0.0f; ny = 1.0f; nz = 0.0f; }
        else { const float inv = 1.0f / len; nx *= inv; ny *= inv; nz *= inv; }
        const float a_atan = atan2f(nx, ny);
        const float a_asin = asinf(nz < -1.0f ? -1.0f : (nz > 1.0f ? 1.0f : nz));
        const int32_t angz = (int32_t)(a_atan * -10430.3804f);
        const int32_t angx = (int32_t)(a_asin *  10430.3804f);
        wr32(g + edi + 0x0Cu, 1u);
        wr32(g + edi + 0x10u, obj_attr);
        wr32(g + edi + 0x14u, (uint32_t)angx);
        wr32(g + edi + 0x18u, (uint32_t)angz);
        stf (g + edi + 0x1Cu, best_fl_y);
        stf (g + edi + 0x20u, nx); stf(g + edi + 0x24u, ny); stf(g + edi + 0x28u, nz);
    }
    if (has_cl) {
        float nx = best_cl_nx, ny = best_cl_ny, nz = best_cl_nz;
        const float l2 = (ny * ny + nx * nx) + nz * nz;
        const float len = (l2 > 0.0f) ? __builtin_sqrtf(l2) : 0.0f;
        if (len == 0.0f) { nx = 0.0f; ny = 1.0f; nz = 0.0f; }
        else { const float inv = 1.0f / len; nx *= inv; ny *= inv; nz *= inv; }
        const float a_atan = atan2f(nx, ny);
        const float a_asin = asinf(nz < -1.0f ? -1.0f : (nz > 1.0f ? 1.0f : nz));
        const int32_t angz = (int32_t)(a_atan * -10430.3804f);
        const int32_t angx = (int32_t)(a_asin *  10430.3804f);
        wr32(g + edi + 0x2Cu, 1u);
        wr32(g + edi + 0x30u, obj_attr);
        wr32(g + edi + 0x34u, (uint32_t)angx);
        wr32(g + edi + 0x38u, (uint32_t)angz);
        stf (g + edi + 0x3Cu, best_cl_y);
        stf (g + edi + 0x40u, nx); stf(g + edi + 0x44u, ny); stf(g + edi + 0x48u, nz);
    }
    sa2v_c290_memo[msl].gen = cur_gen; sa2v_c290_memo[msl].mgen = cur_mgen; sa2v_c290_memo[msl].head0 = head0; sa2v_c290_memo[msl].id = obj_id;
    sa2v_c290_memo[msl].pb0 = pb0; sa2v_c290_memo[msl].pb1 = pb1; sa2v_c290_memo[msl].pb2 = pb2;
    sa2v_c290_memo[msl].ret = any_hit;
    if (any_hit) memcpy(sa2v_c290_memo[msl].res, g + edi + 0x0Cu, 64u);
    return any_hit;
}

void *sa2v_c290_fallback(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x48C290U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) {
        LEAN_DISPATCH(LEAN_G_LAND, body_48c290_lean(s, g, SELF), body_48c290(s, g, SELF, 1));
    } else body_48c290_pc53(s, g, SELF);
    C290P_END();
    NCOUNT(sa2v_native_ninja2_calls6[0]);
    return memory;
}

void *sub_48c290(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x48C290U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) {
        const int dr = sa2v_c290_direct(s, g, rd32(s + N_ECX), rd32(s + N_EDI));
        if (__builtin_expect(dr >= 0, 1)) {
            wr32(s + N_EAX, (uint32_t)dr);
            wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
            C290P_END();
            NCOUNT(sa2v_native_ninja2_calls6[0]);
            return memory;
        }
        LEAN_DISPATCH(LEAN_G_LAND, body_48c290_lean(s, g, SELF), body_48c290(s, g, SELF, 1));
    } else body_48c290_pc53(s, g, SELF);
    C290P_END();
    NCOUNT(sa2v_native_ninja2_calls6[0]);
    return memory;
}
#ifdef SA2V_WQ_CENSUS
#undef sub_48c290
WQ_WRAPPER(48c290, WQC_SENSOR_C290)
#endif

/* guest 0x0047D160, collision candidate gathering for the players (no arguments; EBP frame aligned to 8; plain `ret`):
 * the one or two player positions ([0x1DEA6C0]/[0x1DEA6C4] +14h, else [0x1DD92B0]) are tested against the task list
 * [0x1A5A2E0] (word count [0x19459D4], 12-byte entries {flags, task, object}, walked from the end): objects with a
 * live handler and flag bit 100h at [[obj+34h]+4] get a centre (model centre + task position, or through a pushed
 * matrix with the task's rotations 0x4275B0/0x4274E0/0x427680 and njCalcPoint), and a sphere test with the model
 * radius + [0x171CAA4]; hits are appended to [0x1A5A2D0]/[0x1A5A2DC] (count [0x1A5A2C8] <= 80h, total word
 * [0x1DE9484] < 400h). With [0x171CAAC] == 1 the same is done for the 20h-byte items of [0x19459DC] (distance by
 * _CIsqrt 0x8290A0), hits copied to [0x1A5A2D4]. */
static inline __attribute__((always_inline)) void body_47d160(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_47d160: COVX(0x47d160);
        /* 47d160 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 47d161 mov ebp, esp */
        ebp = esp;
        /* 47d163 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 47d166 sub esp, 0x48 */
        const uint32_t t2 = (uint32_t)(esp - 0x48u);
        const uint32_t t3 = esp;
        esp = t2;
        /* 47d169 mov eax, dword ptr [0x1dd92b0] */
        eax = rd32(g + (uint32_t)(0x1dd92b0u));
        /* 47d16e mov ecx, dword ptr [eax] */
        ecx = rd32(gp(g, eax));
        /* 47d170 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 47d173 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 47d176 push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 47d177 push ebp */
        const uint32_t t5 = ebp;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 47d178 mov ebp, dword ptr [0x1a5a2dc] */
        ebp = rd32(g + (uint32_t)(0x1a5a2dcu));
        /* 47d17e mov dword ptr [esp + 0x40], eax */
        wr32((gp(g, esp) + 0x40), eax);
        /* 47d182 mov eax, dword ptr [0x1dea6c0] */
        eax = rd32(g + (uint32_t)(0x1dea6c0u));
        /* 47d187 push esi */
        const uint32_t t6 = esi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 47d188 push edi */
        const uint32_t t7 = edi;
        esp -= 4; wr32(gp(g, esp), t7);
        /* 47d189 mov dword ptr [esp + 0x40], ecx */
        wr32((gp(g, esp) + 0x40), ecx);
        /* 47d18d mov dword ptr [esp + 0x44], edx */
        wr32((gp(g, esp) + 0x44), edx);
        /* 47d191 mov dword ptr [esp + 0x20], 0x1 */
        wr32((gp(g, esp) + 0x20), 0x1u);
        /* 47d199 test eax, eax */
        const uint32_t t8 = (eax & eax);
        /* 47d19b je 0x47d1da */
        if (t8 == 0) {
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_47d1da;
        }
        fl_z = t8 == 0; fl_s = ((int32_t)t8 < 0);
        goto L_47d19d;
        L_47d1da: COVX(0x47d1da);
        /* 47d1da mov eax, dword ptr [0x1dea6c4] */
        eax = rd32(g + (uint32_t)(0x1dea6c4u));
        /* 47d1df test eax, eax */
        const uint32_t t9 = (eax & eax);
        /* 47d1e1 je 0x47d1f8 */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_47d1f8;
        }
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_47d1e3;
        L_47d19d: COVX(0x47d19d);
        /* 47d19d mov ecx, dword ptr [eax + 0x14] */
        ecx = rd32((gp(g, eax) + 0x14));
        /* 47d1a0 mov edx, dword ptr [eax + 0x18] */
        edx = rd32((gp(g, eax) + 0x18));
        /* 47d1a3 mov eax, dword ptr [eax + 0x1c] */
        eax = rd32((gp(g, eax) + 0x1c));
        /* 47d1a6 mov dword ptr [esp + 0x48], eax */
        wr32((gp(g, esp) + 0x48), eax);
        /* 47d1aa mov eax, dword ptr [0x1dea6c4] */
        eax = rd32(g + (uint32_t)(0x1dea6c4u));
        /* 47d1af mov dword ptr [esp + 0x40], ecx */
        wr32((gp(g, esp) + 0x40), ecx);
        /* 47d1b3 mov dword ptr [esp + 0x44], edx */
        wr32((gp(g, esp) + 0x44), edx);
        /* 47d1b7 test eax, eax */
        const uint32_t t10 = (eax & eax);
        /* 47d1b9 je 0x47d1f8 */
        if (t10 == 0) {
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_47d1f8;
        }
        fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
        goto L_47d1bb;
        L_47d1f8: COVX(0x47d1f8);
        /* 47d1f8 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d1fe xor ecx, ecx */
        ecx = 0u;
        /* 47d200 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 47d203 mov word ptr [0x1de9484], cx */
        wr16(g + (uint32_t)(0x1de9484u), (ecx & 0xFFFFu));
        /* 47d20a mov dword ptr [0x1a5a2c8], ecx */
        wr32(g + (uint32_t)(0x1a5a2c8u), ecx);
        /* 47d210 cmp eax, dword ptr [0x2670588] */
        const uint32_t t11 = eax;
        const uint32_t t12 = rd32(g + (uint32_t)(0x2670588u));
        /* 47d216 ja 0x47d226 */
        if (t11 > t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_47d226;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_47d218;
        L_47d1e3: COVX(0x47d1e3);
        /* 47d1e3 mov ecx, dword ptr [eax + 0x14] */
        ecx = rd32((gp(g, eax) + 0x14));
        /* 47d1e6 mov edx, dword ptr [eax + 0x18] */
        edx = rd32((gp(g, eax) + 0x18));
        /* 47d1e9 mov eax, dword ptr [eax + 0x1c] */
        eax = rd32((gp(g, eax) + 0x1c));
        /* 47d1ec mov dword ptr [esp + 0x40], ecx */
        wr32((gp(g, esp) + 0x40), ecx);
        /* 47d1f0 mov dword ptr [esp + 0x44], edx */
        wr32((gp(g, esp) + 0x44), edx);
        /* 47d1f4 mov dword ptr [esp + 0x48], eax */
        wr32((gp(g, esp) + 0x48), eax);
        goto L_47d1f8;
        L_47d1bb: COVX(0x47d1bb);
        /* 47d1bb mov ecx, dword ptr [eax + 0x14] */
        ecx = rd32((gp(g, eax) + 0x14));
        /* 47d1be mov edx, dword ptr [eax + 0x18] */
        edx = rd32((gp(g, eax) + 0x18));
        /* 47d1c1 mov eax, dword ptr [eax + 0x1c] */
        eax = rd32((gp(g, eax) + 0x1c));
        /* 47d1c4 mov dword ptr [esp + 0x4c], ecx */
        wr32((gp(g, esp) + 0x4c), ecx);
        /* 47d1c8 mov dword ptr [esp + 0x50], edx */
        wr32((gp(g, esp) + 0x50), edx);
        /* 47d1cc mov dword ptr [esp + 0x54], eax */
        wr32((gp(g, esp) + 0x54), eax);
        /* 47d1d0 mov dword ptr [esp + 0x20], 0x2 */
        wr32((gp(g, esp) + 0x20), 0x2u);
        /* 47d1d8 jmp 0x47d1f8 */
        goto L_47d1f8;
        L_47d226: COVX(0x47d226);
        /* 47d226 movsx eax, word ptr [0x19459d4] */
        eax = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x19459d4u));
        /* 47d22d lea edx, [eax + 2*eax] */
        edx = (uint32_t)(eax + 2*eax);
        /* 47d230 mov eax, dword ptr [0x1a5a2e0] */
        eax = rd32(g + (uint32_t)(0x1a5a2e0u));
        /* 47d235 lea esi, [eax + 4*edx - 0xc] */
        esi = (uint32_t)(eax + 4*edx + 0xfffffff4u);
        /* 47d239 cmp esi, eax */
        const uint32_t t13 = esi;
        const uint32_t t14 = eax;
        /* 47d23b jb 0x47d4b1 */
        if (t13 < t14) {
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_47d4b1;
        }
        fl_z = (uint32_t)t13 == (uint32_t)t14; fl_s = ((int32_t)(uint32_t)(t13 - t14) < 0);
        goto L_47d241;
        L_47d218: COVX(0x47d218);
        /* 47d218 mov ecx, 0xc */
        ecx = 0xcu;
        /* 47d21d mov edi, eax */
        edi = eax;
        /* 47d21f rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 47d221 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_47d226;
        L_47d4b1: COVX(0x47d4b1);
        /* 47d4b1 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d4b6 add eax, -0x30 */
        const uint32_t t15 = (uint32_t)(eax + 0xffffffd0u);
        eax = t15;
        /* 47d4b9 cmp eax, dword ptr [0x267053c] */
        const uint32_t t16 = eax;
        const uint32_t t17 = rd32(g + (uint32_t)(0x267053cu));
        /* 47d4bf jb 0x47d4c6 */
        if (t16 < t17) {
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_47d4c6;
        }
        fl_z = (uint32_t)t16 == (uint32_t)t17; fl_s = ((int32_t)(uint32_t)(t16 - t17) < 0);
        goto L_47d4c1;
        L_47d241: COVX(0x47d241);
        /* 47d241 mov eax, dword ptr [0x1a5a2d0] */
        eax = rd32(g + (uint32_t)(0x1a5a2d0u));
        /* 47d246 mov dword ptr [esp + 0x28], eax */
        wr32((gp(g, esp) + 0x28), eax);
        goto L_47d24a;
        L_47d4c6: COVX(0x47d4c6);
        /* 47d4c6 cmp dword ptr [0x171caac], 0x1 */
        const uint32_t t18 = rd32(g + (uint32_t)(0x171caacu));
        const uint32_t t19 = 0x1u;
        /* 47d4cd mov ecx, dword ptr [0x1a5a2d4] */
        ecx = rd32(g + (uint32_t)(0x1a5a2d4u));
        /* 47d4d3 mov dword ptr [0x1a5a2cc], 0x0 */
        wr32(g + (uint32_t)(0x1a5a2ccu), 0x0u);
        /* 47d4dd mov dword ptr [esp + 0x2c], ecx */
        wr32((gp(g, esp) + 0x2c), ecx);
        /* 47d4e1 jne 0x47d6a8 */
        if (t18 != t19) {
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_47d6a8;
        }
        fl_z = (uint32_t)t18 == (uint32_t)t19; fl_s = ((int32_t)(uint32_t)(t18 - t19) < 0);
        goto L_47d4e7;
        L_47d4c1: COVX(0x47d4c1);
        /* 47d4c1 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_47d4c6;
        L_47d24a: COVX(0x47d24a);
        /* 47d24a mov eax, dword ptr [esi + 0x8] */
        eax = rd32((gp(g, esi) + 0x8));
        /* 47d24d mov edi, dword ptr [esi + 0x4] */
        edi = rd32((gp(g, esi) + 0x4));
        /* 47d250 mov edx, 0x46f720 */
        edx = 0x46f720u;
        /* 47d255 cmp dword ptr [eax + 0x10], edx */
        const uint32_t t20 = rd32((gp(g, eax) + 0x10));
        const uint32_t t21 = edx;
        /* 47d258 je 0x47d4a2 */
        if (t20 == t21) {
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_47d4a2;
        }
        fl_z = (uint32_t)t20 == (uint32_t)t21; fl_s = ((int32_t)(uint32_t)(t20 - t21) < 0);
        goto L_47d25e;
        L_47d6a8: COVX(0x47d6a8);
        /* 47d6a8 pop edi */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        edi = t22;
        /* 47d6a9 pop esi */
        const uint32_t t23 = rd32(gp(g, esp));
        esp += 4;
        esi = t23;
        /* 47d6aa pop ebp */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        ebp = t24;
        /* 47d6ab pop ebx */
        const uint32_t t25 = rd32(gp(g, esp));
        esp += 4;
        ebx = t25;
        /* 47d6ac mov esp, ebp */
        esp = ebp;
        /* 47d6ae pop ebp */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        ebp = t26;
        /* 47d6af ret  */
        esp += 4;
        goto out;
        L_47d4e7: COVX(0x47d4e7);
        /* 47d4e7 mov ecx, dword ptr [0x19459dc] */
        ecx = rd32(g + (uint32_t)(0x19459dcu));
        /* 47d4ed test ecx, ecx */
        const uint32_t t27 = (ecx & ecx);
        /* 47d4ef je 0x47d6a8 */
        if (t27 == 0) {
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_47d6a8;
        }
        fl_z = t27 == 0; fl_s = ((int32_t)t27 < 0);
        goto L_47d4f5;
        L_47d4a2: COVX(0x47d4a2);
        /* 47d4a2 sub esi, 0xc */
        const uint32_t t28 = (uint32_t)(esi - 0xcu);
        const uint32_t t29 = esi;
        esi = t28;
        /* 47d4a5 cmp esi, dword ptr [0x1a5a2e0] */
        const uint32_t t30 = esi;
        const uint32_t t31 = rd32(g + (uint32_t)(0x1a5a2e0u));
        /* 47d4ab jae 0x47d24a */
        if (t30 >= t31) {
        fl_z = (uint32_t)t30 == (uint32_t)t31; fl_s = ((int32_t)(uint32_t)(t30 - t31) < 0);
        goto L_47d24a;
        }
        fl_z = (uint32_t)t30 == (uint32_t)t31; fl_s = ((int32_t)(uint32_t)(t30 - t31) < 0);
        goto L_47d4b1;
        L_47d25e: COVX(0x47d25e);
        /* 47d25e mov ecx, dword ptr [eax + 0x8] */
        ecx = rd32((gp(g, eax) + 0x8));
        /* 47d261 test ecx, ecx */
        const uint32_t t32 = (ecx & ecx);
        /* 47d263 je 0x47d26e */
        if (t32 == 0) {
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_47d26e;
        }
        fl_z = t32 == 0; fl_s = ((int32_t)t32 < 0);
        goto L_47d265;
        L_47d4f5: COVX(0x47d4f5);
        /* 47d4f5 movsx eax, word ptr [ecx + 0x2] */
        eax = (uint32_t)(int32_t)(int16_t)rd16z((gp(g, ecx) + 0x2));
        /* 47d4f9 mov ebx, dword ptr [ecx + 0x10] */
        ebx = rd32((gp(g, ecx) + 0x10));
        /* 47d4fc test eax, eax */
        const uint32_t t33 = (eax & eax);
        /* 47d4fe jl 0x47d533 */
        if (((int32_t)t33 < 0)) {
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_47d533;
        }
        fl_z = t33 == 0; fl_s = ((int32_t)t33 < 0);
        goto L_47d500;
        L_47d26e: COVX(0x47d26e);
        /* 47d26e mov eax, dword ptr [eax + 0x34] */
        eax = rd32((gp(g, eax) + 0x34));
        /* 47d271 mov ecx, 0x100 */
        ecx = 0x100u;
        /* 47d276 test word ptr [eax + 0x4], cx */
        const uint32_t t34 = (rd16z((gp(g, eax) + 0x4)) & (ecx & 0xFFFFu));
        /* 47d27a je 0x47d4a2 */
        if (t34 == 0) {
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_47d4a2;
        }
        fl_z = t34 == 0; fl_s = ((int32_t)t34 < 0);
        goto L_47d280;
        L_47d265: COVX(0x47d265);
        /* 47d265 cmp dword ptr [ecx + 0x10], edx */
        const uint32_t t35 = rd32((gp(g, ecx) + 0x10));
        const uint32_t t36 = edx;
        /* 47d268 je 0x47d4a2 */
        if (t35 == t36) {
        fl_z = (uint32_t)t35 == (uint32_t)t36; fl_s = ((int32_t)(uint32_t)(t35 - t36) < 0);
        goto L_47d4a2;
        }
        fl_z = (uint32_t)t35 == (uint32_t)t36; fl_s = ((int32_t)(uint32_t)(t35 - t36) < 0);
        goto L_47d26e;
        L_47d533: COVX(0x47d533);
        /* 47d533 movsx eax, word ptr [ecx] */
        eax = (uint32_t)(int32_t)(int16_t)rd16z(gp(g, ecx));
        /* 47d536 mov dword ptr [esp + 0x24], eax */
        wr32((gp(g, esp) + 0x24), eax);
        goto L_47d53a;
        L_47d500: COVX(0x47d500);
        /* 47d500 movsx ecx, word ptr [ecx] */
        ecx = (uint32_t)(int32_t)(int16_t)rd16z(gp(g, ecx));
        /* 47d503 mov edx, eax */
        edx = eax;
        /* 47d505 shl edx, 0x5 */
        const uint32_t t37 = (uint32_t)(edx << 5);
        edx = t37;
        /* 47d508 add ebx, edx */
        const uint32_t t38 = (uint32_t)(ebx + edx);
        ebx = t38;
        /* 47d50a sub ecx, eax */
        const uint32_t t39 = (uint32_t)(ecx - eax);
        const uint32_t t40 = ecx;
        ecx = t39;
        /* 47d50c mov dword ptr [esp + 0x24], ecx */
        wr32((gp(g, esp) + 0x24), ecx);
        /* 47d510 jmp 0x47d53a */
        fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
        goto L_47d53a;
        L_47d280: COVX(0x47d280);
        /* 47d280 test dword ptr [esi], 0x10000000 */
        const uint32_t t41 = (rd32(gp(g, esi)) & 0x10000000u);
        /* 47d286 jne 0x47d2b4 */
        if (t41 != 0) {
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_47d2b4;
        }
        fl_z = t41 == 0; fl_s = ((int32_t)t41 < 0);
        goto L_47d288;
        L_47d53a: COVX(0x47d53a);
        /* 47d53a cmp dword ptr [esp + 0x24], 0x0 */
        const uint32_t t42 = rd32((gp(g, esp) + 0x24));
        const uint32_t t43 = 0x0u;
        /* 47d53f jle 0x47d6a8 */
        if ((int32_t)t42 <= (int32_t)t43) {
        fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
        goto L_47d6a8;
        }
        fl_z = (uint32_t)t42 == (uint32_t)t43; fl_s = ((int32_t)(uint32_t)(t42 - t43) < 0);
        goto L_47d545;
        L_47d2b4: COVX(0x47d2b4);
        /* 47d2b4 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d2b9 test eax, eax */
        const uint32_t t44 = (eax & eax);
        /* 47d2bb je 0x47d2d9 */
        if (t44 == 0) {
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_47d2d9;
        }
        fl_z = t44 == 0; fl_s = ((int32_t)t44 < 0);
        goto L_47d2bd;
        L_47d288: COVX(0x47d288);
        /* 47d288 mov ebx, dword ptr [edi + 0x4] */
        ebx = rd32((gp(g, edi) + 0x4));
        /* 47d28b fld dword ptr [ebx + 0x18] */
        const double t45 = (double)ldf((gp(g, ebx) + 0x18));
        /* 47d28e lea ecx, [ebx + 0x18] */
        ecx = (uint32_t)(ebx + 0x18u);
        /* 47d291 fadd dword ptr [edi + 0x8] */
        const double t46 = R(t45 + (double)ldf((gp(g, edi) + 0x8)));
        /* 47d294 lea eax, [edi + 0x8] */
        eax = (uint32_t)(edi + 0x8u);
        /* 47d297 add ecx, 0x4 */
        const uint32_t t47 = (uint32_t)(ecx + 0x4u);
        ecx = t47;
        /* 47d29a add eax, 0x4 */
        const uint32_t t48 = (uint32_t)(eax + 0x4u);
        eax = t48;
        /* 47d29d fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t46);
        /* 47d2a1 fld dword ptr [ecx] */
        const double t49 = (double)ldf(gp(g, ecx));
        /* 47d2a3 fadd dword ptr [eax] */
        const double t50 = R(t49 + (double)ldf(gp(g, eax)));
        /* 47d2a5 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t50);
        /* 47d2a9 fld dword ptr [ecx + 0x4] */
        const double t51 = (double)ldf((gp(g, ecx) + 0x4));
        /* 47d2ac fadd dword ptr [eax + 0x4] */
        const double t52 = R(t51 + (double)ldf((gp(g, eax) + 0x4)));
        /* 47d2af jmp 0x47d39c */
        { const double n0_ = t52; x[0] = n0_; }
        fl_z = t48 == 0; fl_s = ((int32_t)t48 < 0);
        goto L_47d39c;
        L_47d545: COVX(0x47d545);
        /* 47d545 jmp 0x47d550 */
        goto L_47d550;
        L_47d2d9: COVX(0x47d2d9);
        /* 47d2d9 test byte ptr [edi], 0x20 */
        const uint32_t t53 = ((uint32_t)g[(uint32_t)(edi)] & 0x20u);
        /* 47d2dc je 0x47d31f */
        if (t53 == 0) {
        fl_z = t53 == 0; fl_s = ((int8_t)t53 < 0);
        goto L_47d31f;
        }
        fl_z = t53 == 0; fl_s = ((int8_t)t53 < 0);
        goto L_47d2de;
        L_47d2bd: COVX(0x47d2bd);
        /* 47d2bd push 0x30 */
        const uint32_t t54 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t54);
        /* 47d2bf push 0x0 */
        const uint32_t t55 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t55);
        /* 47d2c1 push eax */
        const uint32_t t56 = eax;
        esp -= 4; wr32(gp(g, esp), t56);
        /* 47d2c2 call 0x7acde0 */
        CALL(sub_7acde0, 0x7acde0u, 0x47d2c7u, 0, 0);
        /* 47d2c7 fld1  */
        /* 47d2c9 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d2ce fst dword ptr [eax] */
        stf(gp(g, eax), (float)1.0);
        /* 47d2d0 fst dword ptr [eax + 0x14] */
        stf((gp(g, eax) + 0x14), (float)1.0);
        /* 47d2d3 add esp, 0xc */
        const uint32_t t57 = (uint32_t)(esp + 0xcu);
        esp = t57;
        /* 47d2d6 fstp dword ptr [eax + 0x28] */
        stf((gp(g, eax) + 0x28), (float)1.0);
        fl_z = t57 == 0; fl_s = ((int32_t)t57 < 0);
        goto L_47d2d9;
        L_47d39c: COVX(0x47d39c);
        /* 47d39c mov edx, dword ptr [esp + 0x20] */
        edx = rd32((gp(g, esp) + 0x20));
        /* 47d3a0 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 47d3a4 fld dword ptr [0x171caa4] */
        const double t58 = (double)ldf(g + (uint32_t)(0x171caa4u));
        /* 47d3aa fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t58);
        /* 47d3ae test edx, edx */
        const uint32_t t59 = (edx & edx);
        /* 47d3b0 jle 0x47d4a2 */
        if ((int32_t)t59 <= 0) {
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_47d4a2;
        }
        fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
        goto L_47d3b6;
        L_47d550: COVX(0x47d550);
        LANDGRID_HOOK();   /* (Phase 5 land grid; regen.sh inserts it) */
        /* 47d550 mov eax, dword ptr [ebx + 0x1c] */
        eax = rd32((gp(g, ebx) + 0x1c));
        /* 47d553 test eax, 0x2003 */
        const uint32_t t60 = (eax & 0x2003u);
        /* 47d558 je 0x47d694 */
        if (t60 == 0) {
        fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
        goto L_47d694;
        }
        fl_z = t60 == 0; fl_s = ((int32_t)t60 < 0);
        goto L_47d55e;
        L_47d31f: COVX(0x47d31f);
        /* 47d31f mov eax, dword ptr [edi + 0x1c] */
        eax = rd32((gp(g, edi) + 0x1c));
        /* 47d322 test eax, eax */
        const uint32_t t61 = (eax & eax);
        /* 47d324 je 0x47d335 */
        if (t61 == 0) {
        fl_z = t61 == 0; fl_s = ((int32_t)t61 < 0);
        goto L_47d335;
        }
        fl_z = t61 == 0; fl_s = ((int32_t)t61 < 0);
        goto L_47d326;
        L_47d2de: COVX(0x47d2de);
        /* 47d2de mov eax, dword ptr [edi + 0x18] */
        eax = rd32((gp(g, edi) + 0x18));
        /* 47d2e1 test eax, eax */
        const uint32_t t62 = (eax & eax);
        /* 47d2e3 je 0x47d2f4 */
        if (t62 == 0) {
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_47d2f4;
        }
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_47d2e5;
        L_47d3b6: COVX(0x47d3b6);
        /* 47d3b6 fld dword ptr [esp + 0x24] */
        const double t63 = (double)ldf((gp(g, esp) + 0x24));
        /* 47d3ba lea ecx, [esp + 0x44] */
        ecx = (uint32_t)(esp + 0x44u);
        /* 47d3be fld dword ptr [esp + 0x1c] */
        const double t64 = (double)ldf((gp(g, esp) + 0x1c));
        /* 47d3c2 fld dword ptr [esp + 0x18] */
        const double t65 = (double)ldf((gp(g, esp) + 0x18));
        { const double n0_ = t65; const double n1_ = t64; const double n2_ = t63; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_47d3c6;
        L_47d694: COVX(0x47d694);
        /* 47d694 mov eax, dword ptr [esp + 0x24] */
        eax = rd32((gp(g, esp) + 0x24));
        /* 47d698 dec eax */
        const uint32_t t66 = (uint32_t)(eax - 1u);
        eax = t66;
        /* 47d699 add ebx, 0x20 */
        const uint32_t t67 = (uint32_t)(ebx + 0x20u);
        ebx = t67;
        /* 47d69c mov dword ptr [esp + 0x24], eax */
        wr32((gp(g, esp) + 0x24), eax);
        /* 47d6a0 test eax, eax */
        const uint32_t t68 = (eax & eax);
        /* 47d6a2 jg 0x47d550 */
        if ((int32_t)t68 > 0) {
        fl_z = t68 == 0; fl_s = ((int32_t)t68 < 0);
        goto L_47d550;
        }
        fl_z = t68 == 0; fl_s = ((int32_t)t68 < 0);
        goto L_47d6a8;
        L_47d55e: COVX(0x47d55e);
        /* 47d55e mov edi, dword ptr [esp + 0x20] */
        edi = rd32((gp(g, esp) + 0x20));
        /* 47d562 fld dword ptr [0x171caa4] */
        const double t69 = (double)ldf(g + (uint32_t)(0x171caa4u));
        /* 47d568 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t69);
        /* 47d56c test edi, edi */
        const uint32_t t70 = (edi & edi);
        /* 47d56e jle 0x47d694 */
        if ((int32_t)t70 <= 0) {
        fl_z = t70 == 0; fl_s = ((int32_t)t70 < 0);
        goto L_47d694;
        }
        fl_z = t70 == 0; fl_s = ((int32_t)t70 < 0);
        goto L_47d574;
        L_47d335: COVX(0x47d335);
        /* 47d335 mov eax, dword ptr [edi + 0x18] */
        eax = rd32((gp(g, edi) + 0x18));
        /* 47d338 test eax, eax */
        const uint32_t t71 = (eax & eax);
        /* 47d33a je 0x47d34b */
        if (t71 == 0) {
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_47d34b;
        }
        fl_z = t71 == 0; fl_s = ((int32_t)t71 < 0);
        goto L_47d33c;
        L_47d326: COVX(0x47d326);
        /* 47d326 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d32c push eax */
        const uint32_t t72 = eax;
        esp -= 4; wr32(gp(g, esp), t72);
        /* 47d32d call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47d332u, 0, 0);
        /* 47d332 add esp, 0x4 */
        const uint32_t t73 = (uint32_t)(esp + 0x4u);
        esp = t73;
        fl_z = t73 == 0; fl_s = ((int32_t)t73 < 0);
        goto L_47d335;
        L_47d2f4: COVX(0x47d2f4);
        /* 47d2f4 mov eax, dword ptr [edi + 0x14] */
        eax = rd32((gp(g, edi) + 0x14));
        /* 47d2f7 test eax, eax */
        const uint32_t t74 = (eax & eax);
        /* 47d2f9 je 0x47d30a */
        if (t74 == 0) {
        fl_z = t74 == 0; fl_s = ((int32_t)t74 < 0);
        goto L_47d30a;
        }
        fl_z = t74 == 0; fl_s = ((int32_t)t74 < 0);
        goto L_47d2fb;
        L_47d2e5: COVX(0x47d2e5);
        /* 47d2e5 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d2eb push eax */
        const uint32_t t75 = eax;
        esp -= 4; wr32(gp(g, esp), t75);
        /* 47d2ec call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47d2f1u, 0, 0);
        /* 47d2f1 add esp, 0x4 */
        const uint32_t t76 = (uint32_t)(esp + 0x4u);
        esp = t76;
        fl_z = t76 == 0; fl_s = ((int32_t)t76 < 0);
        goto L_47d2f4;
        L_47d3c6: COVX(0x47d3c6);
        /* 47d3c6 fld dword ptr [ecx - 0x4] */
        const double t77 = (double)ldf((gp(g, ecx) - 0x4));
        /* 47d3c9 fsub st, st(3) */
        const double t78 = R(t77 - x[2]);
        /* 47d3cb fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t78);
        /* 47d3cf fld dword ptr [ecx] */
        const double t79 = (double)ldf(gp(g, ecx));
        /* 47d3d1 fsub st, st(2) */
        const double t80 = R(t79 - x[1]);
        /* 47d3d3 fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t80);
        /* 47d3d7 fld dword ptr [ecx + 0x4] */
        const double t81 = (double)ldf((gp(g, ecx) + 0x4));
        /* 47d3da fsub st, st(1) */
        const double t82 = R(t81 - x[0]);
        /* 47d3dc fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t82);
        /* 47d3e0 fld dword ptr [ebx + 0x24] */
        const double t83 = (double)ldf((gp(g, ebx) + 0x24));
        /* 47d3e3 fadd dword ptr [esp + 0x14] */
        const double t84 = R(t83 + (double)ldf((gp(g, esp) + 0x14)));
        /* 47d3e7 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t84);
        /* 47d3eb fld dword ptr [esp + 0x2c] */
        const double t85 = (double)ldf((gp(g, esp) + 0x2c));
        /* 47d3ef fld dword ptr [esp + 0x24] */
        const double t86 = (double)ldf((gp(g, esp) + 0x24));
        /* 47d3f3 fld dword ptr [esp + 0x1c] */
        const double t87 = (double)ldf((gp(g, esp) + 0x1c));
        /* 47d3f7 fld dword ptr [esp + 0x18] */
        const double t88 = (double)ldf((gp(g, esp) + 0x18));
        /* 47d3fb fld st(2) */
        /* 47d3fd fmulp st(3), st */
        const double t89 = R(t86 * t86);
        /* 47d3ff fld st(3) */
        /* 47d401 fmulp st(4), st */
        const double t90 = R(t85 * t85);
        /* 47d403 fxch st(2) */
        /* 47d405 faddp st(3), st */
        const double t91 = R(t90 + t89);
        /* 47d407 fmul st(0), st */
        const double t92 = R(t87 * t87);
        /* 47d409 faddp st(2), st */
        const double t93 = R(t91 + t92);
        /* 47d40b fxch st(1) */
        /* 47d40d fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t93);
        /* 47d411 fld dword ptr [esp + 0x2c] */
        const double t94 = (double)ldf((gp(g, esp) + 0x2c));
        /* 47d415 fld st(1) */
        /* 47d417 fmulp st(2), st */
        const double t95 = R(t88 * t88);
        /* 47d419 fxch st(1) */
        /* 47d41b fstp dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)t95);
        /* 47d41f fld dword ptr [esp + 0x2c] */
        const double t96 = (double)ldf((gp(g, esp) + 0x2c));
        /* 47d423 fcompp  */
        const unsigned t97 = cmpcc(t96, t94);
        /* 47d425 fnstsw ax */
        ax_sw = swbase | t97 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47d427 test ah, 0x41 */
        /* 47d42a je 0x47d446 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_47d446;
        }
        goto L_47d42c;
        L_47d574: COVX(0x47d574);
        /* 47d574 and eax, 0x2002 */
        const uint32_t t98 = (uint32_t)(eax & 0x2002u);
        eax = t98;
        /* 47d579 mov dword ptr [esp + 0x30], eax */
        wr32((gp(g, esp) + 0x30), eax);
        /* 47d57d lea esi, [esp + 0x44] */
        esi = (uint32_t)(esp + 0x44u);
        /* 47d581 jmp 0x47d587 */
        fl_z = t98 == 0; fl_s = ((int32_t)t98 < 0);
        goto L_47d587;
        L_47d34b: COVX(0x47d34b);
        /* 47d34b mov eax, dword ptr [edi + 0x14] */
        eax = rd32((gp(g, edi) + 0x14));
        /* 47d34e test eax, eax */
        const uint32_t t99 = (eax & eax);
        /* 47d350 je 0x47d361 */
        if (t99 == 0) {
        fl_z = t99 == 0; fl_s = ((int32_t)t99 < 0);
        goto L_47d361;
        }
        fl_z = t99 == 0; fl_s = ((int32_t)t99 < 0);
        goto L_47d352;
        L_47d33c: COVX(0x47d33c);
        /* 47d33c mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d342 push eax */
        const uint32_t t100 = eax;
        esp -= 4; wr32(gp(g, esp), t100);
        /* 47d343 call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x47d348u, 0, 0);
        /* 47d348 add esp, 0x4 */
        const uint32_t t101 = (uint32_t)(esp + 0x4u);
        esp = t101;
        fl_z = t101 == 0; fl_s = ((int32_t)t101 < 0);
        goto L_47d34b;
        L_47d30a: COVX(0x47d30a);
        /* 47d30a mov eax, dword ptr [edi + 0x1c] */
        eax = rd32((gp(g, edi) + 0x1c));
        /* 47d30d test eax, eax */
        const uint32_t t102 = (eax & eax);
        /* 47d30f je 0x47d361 */
        if (t102 == 0) {
        fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
        goto L_47d361;
        }
        fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
        goto L_47d311;
        L_47d2fb: COVX(0x47d2fb);
        /* 47d2fb mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d301 push eax */
        const uint32_t t103 = eax;
        esp -= 4; wr32(gp(g, esp), t103);
        /* 47d302 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47d307u, 0, 0);
        /* 47d307 add esp, 0x4 */
        const uint32_t t104 = (uint32_t)(esp + 0x4u);
        esp = t104;
        fl_z = t104 == 0; fl_s = ((int32_t)t104 < 0);
        goto L_47d30a;
        L_47d446: COVX(0x47d446);
        /* 47d446 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 47d448 fstp st(2) */
        /* 47d44a mov eax, dword ptr [esp + 0x28] */
        eax = rd32((gp(g, esp) + 0x28));
        /* 47d44e fstp st(0) */
        /* 47d450 inc word ptr [0x1de9484] */
        const uint32_t t105 = (uint32_t)(rd16z(g + (uint32_t)(0x1de9484u)) + 1u);
        wr16(g + (uint32_t)(0x1de9484u), t105);
        /* 47d457 fstp st(0) */
        /* 47d459 mov dword ptr [eax], edx */
        wr32(gp(g, eax), edx);
        /* 47d45b mov ecx, dword ptr [esi + 0x4] */
        ecx = rd32((gp(g, esi) + 0x4));
        /* 47d45e mov dword ptr [eax + 0x4], ecx */
        wr32((gp(g, eax) + 0x4), ecx);
        /* 47d461 mov edx, dword ptr [esi + 0x8] */
        edx = rd32((gp(g, esi) + 0x8));
        /* 47d464 mov ecx, dword ptr [0x1a5a2c8] */
        ecx = rd32(g + (uint32_t)(0x1a5a2c8u));
        /* 47d46a mov dword ptr [eax + 0x8], edx */
        wr32((gp(g, eax) + 0x8), edx);
        /* 47d46d mov dword ptr [ebp + 0x4], edi */
        wr32((gp(g, ebp) + 0x4), edi);
        /* 47d470 mov edx, dword ptr [esi + 0x8] */
        edx = rd32((gp(g, esi) + 0x8));
        /* 47d473 mov dword ptr [ebp + 0x8], edx */
        wr32((gp(g, ebp) + 0x8), edx);
        /* 47d476 mov edx, dword ptr [esi] */
        edx = rd32(gp(g, esi));
        /* 47d478 inc ecx */
        const uint32_t t106 = (uint32_t)(ecx + 1u);
        ecx = t106;
        /* 47d479 mov dword ptr [ebp], edx */
        wr32(gp(g, ebp), edx);
        /* 47d47c add eax, 0xc */
        const uint32_t t107 = (uint32_t)(eax + 0xcu);
        eax = t107;
        /* 47d47f add ebp, 0xc */
        const uint32_t t108 = (uint32_t)(ebp + 0xcu);
        ebp = t108;
        /* 47d482 cmp ecx, 0x80 */
        const uint32_t t109 = ecx;
        const uint32_t t110 = 0x80u;
        /* 47d488 mov dword ptr [0x1a5a2c8], ecx */
        wr32(g + (uint32_t)(0x1a5a2c8u), ecx);
        /* 47d48e mov dword ptr [esp + 0x28], eax */
        wr32((gp(g, esp) + 0x28), eax);
        /* 47d492 jge 0x47d4b1 */
        if ((int32_t)t109 >= (int32_t)t110) {
        fl_z = (uint32_t)t109 == (uint32_t)t110; fl_s = ((int32_t)(uint32_t)(t109 - t110) < 0);
        goto L_47d4b1;
        }
        fl_z = (uint32_t)t109 == (uint32_t)t110; fl_s = ((int32_t)(uint32_t)(t109 - t110) < 0);
        goto L_47d494;
        L_47d42c: COVX(0x47d42c);
        /* 47d42c fld dword ptr [0x16d4f38] */
        const double t111 = (double)ldf(g + (uint32_t)(0x16d4f38u));
        /* 47d432 dec edx */
        const uint32_t t112 = (uint32_t)(edx - 1u);
        edx = t112;
        /* 47d433 add ecx, 0xc */
        const uint32_t t113 = (uint32_t)(ecx + 0xcu);
        ecx = t113;
        /* 47d436 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t111);
        /* 47d43a test edx, edx */
        const uint32_t t114 = (edx & edx);
        /* 47d43c jg 0x47d3c6 */
        if ((int32_t)t114 > 0) {
        fl_z = t114 == 0; fl_s = ((int32_t)t114 < 0);
        goto L_47d3c6;
        }
        fl_z = t114 == 0; fl_s = ((int32_t)t114 < 0);
        goto L_47d43e;
        L_47d587: COVX(0x47d587);
        /* 47d587 fld dword ptr [ebx] */
        const double t115 = (double)ldf(gp(g, ebx));
        /* 47d589 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t115);
        /* 47d58d fld dword ptr [ebx + 0x4] */
        const double t116 = (double)ldf((gp(g, ebx) + 0x4));
        /* 47d590 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t116);
        /* 47d594 fld dword ptr [ebx + 0x8] */
        const double t117 = (double)ldf((gp(g, ebx) + 0x8));
        /* 47d597 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t117);
        /* 47d59b fld dword ptr [esp + 0x18] */
        const double t118 = (double)ldf((gp(g, esp) + 0x18));
        /* 47d59f fsub dword ptr [esi - 0x4] */
        const double t119 = R(t118 - (double)ldf((gp(g, esi) - 0x4)));
        /* 47d5a2 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t119);
        /* 47d5a6 fld dword ptr [esp + 0x14] */
        const double t120 = (double)ldf((gp(g, esp) + 0x14));
        /* 47d5aa fsub dword ptr [esi] */
        const double t121 = R(t120 - (double)ldf(gp(g, esi)));
        /* 47d5ac fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t121);
        /* 47d5b0 fld dword ptr [esp + 0x1c] */
        const double t122 = (double)ldf((gp(g, esp) + 0x1c));
        /* 47d5b4 fsub dword ptr [esi + 0x4] */
        const double t123 = R(t122 - (double)ldf((gp(g, esi) + 0x4)));
        /* 47d5b7 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t123);
        /* 47d5bb fld dword ptr [esp + 0x18] */
        const double t124 = (double)ldf((gp(g, esp) + 0x18));
        /* 47d5bf fmul st(0), st */
        const double t125 = R(t124 * t124);
        /* 47d5c1 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t125);
        /* 47d5c5 fld dword ptr [esp + 0x14] */
        const double t126 = (double)ldf((gp(g, esp) + 0x14));
        /* 47d5c9 fmul st(0), st */
        const double t127 = R(t126 * t126);
        /* 47d5cb fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t127);
        /* 47d5cf fld dword ptr [esp + 0x1c] */
        const double t128 = (double)ldf((gp(g, esp) + 0x1c));
        /* 47d5d3 fmul st(0), st */
        const double t129 = R(t128 * t128);
        /* 47d5d5 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t129);
        /* 47d5d9 test eax, eax */
        const uint32_t t130 = (eax & eax);
        /* 47d5db je 0x47d5e7 */
        if (t130 == 0) {
        fl_z = t130 == 0; fl_s = ((int32_t)t130 < 0);
        goto L_47d5e7;
        }
        fl_z = t130 == 0; fl_s = ((int32_t)t130 < 0);
        goto L_47d5dd;
        L_47d361: COVX(0x47d361);
        /* 47d361 mov ebx, dword ptr [edi + 0x4] */
        ebx = rd32((gp(g, edi) + 0x4));
        /* 47d364 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d369 push 0x0 */
        const uint32_t t131 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t131);
        /* 47d36b lea ecx, [ebx + 0x18] */
        ecx = (uint32_t)(ebx + 0x18u);
        /* 47d36e lea edx, [esp + 0x38] */
        edx = (uint32_t)(esp + 0x38u);
        /* 47d372 call 0x426cc0 */
        CALL(sub_426cc0, 0x426cc0u, 0x47d377u, 0, 0);
        /* 47d377 fld dword ptr [esp + 0x38] */
        const double t132 = (double)ldf((gp(g, esp) + 0x38));
        /* 47d37b fadd dword ptr [edi + 0x8] */
        const double t133 = R(t132 + (double)ldf((gp(g, edi) + 0x8)));
        /* 47d37e lea eax, [edi + 0x8] */
        eax = (uint32_t)(edi + 0x8u);
        /* 47d381 add esp, 0x4 */
        const uint32_t t134 = (uint32_t)(esp + 0x4u);
        esp = t134;
        /* 47d384 add eax, 0x4 */
        const uint32_t t135 = (uint32_t)(eax + 0x4u);
        eax = t135;
        /* 47d387 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t133);
        /* 47d38b fld dword ptr [esp + 0x38] */
        const double t136 = (double)ldf((gp(g, esp) + 0x38));
        /* 47d38f fadd dword ptr [eax] */
        const double t137 = R(t136 + (double)ldf(gp(g, eax)));
        /* 47d391 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t137);
        /* 47d395 fld dword ptr [eax + 0x4] */
        const double t138 = (double)ldf((gp(g, eax) + 0x4));
        /* 47d398 fadd dword ptr [esp + 0x3c] */
        const double t139 = R(t138 + (double)ldf((gp(g, esp) + 0x3c)));
        { const double n0_ = t139; x[0] = n0_; }
        fl_z = t135 == 0; fl_s = ((int32_t)t135 < 0);
        goto L_47d39c;
        L_47d352: COVX(0x47d352);
        /* 47d352 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d358 push eax */
        const uint32_t t140 = eax;
        esp -= 4; wr32(gp(g, esp), t140);
        /* 47d359 call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x47d35eu, 0, 0);
        goto L_47d35e;
        L_47d311: COVX(0x47d311);
        /* 47d311 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d317 push eax */
        const uint32_t t141 = eax;
        esp -= 4; wr32(gp(g, esp), t141);
        /* 47d318 call 0x427680 */
        CALL(sub_427680, 0x427680u, 0x47d31du, 0, 0);
        /* 47d31d jmp 0x47d35e */
        goto L_47d35e;
        L_47d494: COVX(0x47d494);
        /* 47d494 mov eax, 0x400 */
        eax = 0x400u;
        /* 47d499 cmp word ptr [0x1de9484], ax */
        const uint32_t t142 = rd16z(g + (uint32_t)(0x1de9484u));
        const uint32_t t143 = (eax & 0xFFFFu);
        /* 47d4a0 jge 0x47d512 */
        if ((int16_t)(uint16_t)t142 >= (int16_t)(uint16_t)t143) {
        fl_z = (uint16_t)t142 == (uint16_t)t143; fl_s = ((int16_t)(uint16_t)(t142 - t143) < 0);
        goto L_47d512;
        }
        fl_z = (uint16_t)t142 == (uint16_t)t143; fl_s = ((int16_t)(uint16_t)(t142 - t143) < 0);
        goto L_47d4a2;
        L_47d43e: COVX(0x47d43e);
        /* 47d43e fstp st(2) */
        /* 47d440 fstp st(0) */
        /* 47d442 fstp st(0) */
        /* 47d444 jmp 0x47d4a2 */
        goto L_47d4a2;
        L_47d5e7: COVX(0x47d5e7);
        /* 47d5e7 fld dword ptr [esp + 0x14] */
        const double t144 = (double)ldf((gp(g, esp) + 0x14));
        /* 47d5eb fadd dword ptr [esp + 0x18] */
        const double t145 = R(t144 + (double)ldf((gp(g, esp) + 0x18)));
        /* 47d5ef fadd dword ptr [esp + 0x1c] */
        const double t146 = R(t145 + (double)ldf((gp(g, esp) + 0x1c)));
        /* 47d5f3 fldz  */
        /* 47d5f5 fcom st(1) */
        const unsigned t147 = cmpcc(0.0, t146);
        /* 47d5f7 fnstsw ax */
        ax_sw = swbase | t147 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47d5f9 test ah, 0x5 */
        /* 47d5fc jp 0x47d602 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t146; x[0] = n0_; x[1] = n1_; }
        goto L_47d602;
        }
        { const double n0_ = 0.0; const double n1_ = t146; x[0] = n0_; x[1] = n1_; }
        goto L_47d5fe;
        L_47d5dd: COVX(0x47d5dd);
        /* 47d5dd fld dword ptr [0x8af004] */
        const double t148 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 47d5e3 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t148);
        goto L_47d5e7;
        L_47d35e: COVX(0x47d35e);
        /* 47d35e add esp, 0x4 */
        const uint32_t t149 = (uint32_t)(esp + 0x4u);
        esp = t149;
        fl_z = t149 == 0; fl_s = ((int32_t)t149 < 0);
        goto L_47d361;
        L_47d512: COVX(0x47d512);
        /* 47d512 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 47d517 add eax, -0x30 */
        const uint32_t t150 = (uint32_t)(eax + 0xffffffd0u);
        eax = t150;
        /* 47d51a cmp eax, dword ptr [0x267053c] */
        const uint32_t t151 = eax;
        const uint32_t t152 = rd32(g + (uint32_t)(0x267053cu));
        /* 47d520 jb 0x47d6a8 */
        if (t151 < t152) {
        fl_z = (uint32_t)t151 == (uint32_t)t152; fl_s = ((int32_t)(uint32_t)(t151 - t152) < 0);
        goto L_47d6a8;
        }
        fl_z = (uint32_t)t151 == (uint32_t)t152; fl_s = ((int32_t)(uint32_t)(t151 - t152) < 0);
        goto L_47d526;
        L_47d602: COVX(0x47d602);
        /* 47d602 fstp st(1) */
        goto L_47d604;
        L_47d5fe: COVX(0x47d5fe);
        /* 47d5fe fstp st(0) */
        /* 47d600 jmp 0x47d604 */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_47d604;
        L_47d526: COVX(0x47d526);
        /* 47d526 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        /* 47d52b pop edi */
        const uint32_t t153 = rd32(gp(g, esp));
        esp += 4;
        edi = t153;
        /* 47d52c pop esi */
        const uint32_t t154 = rd32(gp(g, esp));
        esp += 4;
        esi = t154;
        /* 47d52d pop ebp */
        const uint32_t t155 = rd32(gp(g, esp));
        esp += 4;
        ebp = t155;
        /* 47d52e pop ebx */
        const uint32_t t156 = rd32(gp(g, esp));
        esp += 4;
        ebx = t156;
        /* 47d52f mov esp, ebp */
        esp = ebp;
        /* 47d531 pop ebp */
        const uint32_t t157 = rd32(gp(g, esp));
        esp += 4;
        ebp = t157;
        /* 47d532 ret  */
        esp += 4;
        goto out;
        L_47d604: COVX(0x47d604);
        /* 47d604 call 0x8290a0 */
        CALL(sub_8290a0, 0x8290a0u, 0x47d609u, 1, 1);
        /* 47d609 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 47d60d fld dword ptr [esp + 0x1c] */
        const double t158 = (double)ldf((gp(g, esp) + 0x1c));
        /* 47d611 fsub dword ptr [esp + 0x28] */
        const double t159 = R(t158 - (double)ldf((gp(g, esp) + 0x28)));
        /* 47d615 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t159);
        /* 47d619 fld dword ptr [esp + 0x28] */
        const double t160 = (double)ldf((gp(g, esp) + 0x28));
        /* 47d61d fld dword ptr [ebx + 0xc] */
        const double t161 = (double)ldf((gp(g, ebx) + 0xc));
        /* 47d620 fcompp  */
        const unsigned t162 = cmpcc(t161, t160);
        /* 47d622 fnstsw ax */
        ax_sw = swbase | t162 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 47d624 test ah, 0x41 */
        /* 47d627 je 0x47d641 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        goto L_47d641;
        }
        goto L_47d629;
        L_47d641: COVX(0x47d641);
        /* 47d641 mov eax, dword ptr [esp + 0x2c] */
        eax = rd32((gp(g, esp) + 0x2c));
        /* 47d645 inc word ptr [0x1de9484] */
        const uint32_t t163 = (uint32_t)(rd16z(g + (uint32_t)(0x1de9484u)) + 1u);
        wr16(g + (uint32_t)(0x1de9484u), t163);
        /* 47d64c mov edi, eax */
        edi = eax;
        /* 47d64e mov ecx, 0x8 */
        ecx = 0x8u;
        /* 47d653 mov esi, ebx */
        esi = ebx;
        /* 47d655 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 47d657 mov ecx, dword ptr [ebx + 0x1c] */
        ecx = rd32((gp(g, ebx) + 0x1c));
        /* 47d65a add eax, 0x20 */
        const uint32_t t164 = (uint32_t)(eax + 0x20u);
        eax = t164;
        /* 47d65d mov dword ptr [esp + 0x2c], eax */
        wr32((gp(g, esp) + 0x2c), eax);
        /* 47d661 mov eax, dword ptr [0x1a5a2cc] */
        eax = rd32(g + (uint32_t)(0x1a5a2ccu));
        /* 47d666 mov dword ptr [ebp], ecx */
        wr32(gp(g, ebp), ecx);
        /* 47d669 mov dword ptr [ebp + 0x8], 0x0 */
        wr32((gp(g, ebp) + 0x8), 0x0u);
        /* 47d670 mov edx, dword ptr [ebx + 0x10] */
        edx = rd32((gp(g, ebx) + 0x10));
        /* 47d673 inc eax */
        const uint32_t t165 = (uint32_t)(eax + 1u);
        eax = t165;
        /* 47d674 mov dword ptr [ebp + 0x4], edx */
        wr32((gp(g, ebp) + 0x4), edx);
        /* 47d677 add ebp, 0xc */
        const uint32_t t166 = (uint32_t)(ebp + 0xcu);
        ebp = t166;
        /* 47d67a cmp eax, 0x80 */
        const uint32_t t167 = eax;
        const uint32_t t168 = 0x80u;
        /* 47d67f mov dword ptr [0x1a5a2cc], eax */
        wr32(g + (uint32_t)(0x1a5a2ccu), eax);
        /* 47d684 jge 0x47d6a8 */
        if ((int32_t)t167 >= (int32_t)t168) {
        fl_z = (uint32_t)t167 == (uint32_t)t168; fl_s = ((int32_t)(uint32_t)(t167 - t168) < 0);
        goto L_47d6a8;
        }
        fl_z = (uint32_t)t167 == (uint32_t)t168; fl_s = ((int32_t)(uint32_t)(t167 - t168) < 0);
        goto L_47d686;
        L_47d629: COVX(0x47d629);
        /* 47d629 fld dword ptr [0x16d4f38] */
        const double t169 = (double)ldf(g + (uint32_t)(0x16d4f38u));
        /* 47d62f dec edi */
        const uint32_t t170 = (uint32_t)(edi - 1u);
        edi = t170;
        /* 47d630 add esi, 0xc */
        const uint32_t t171 = (uint32_t)(esi + 0xcu);
        esi = t171;
        /* 47d633 fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)t169);
        /* 47d637 test edi, edi */
        const uint32_t t172 = (edi & edi);
        /* 47d639 jg 0x47d583 */
        if ((int32_t)t172 > 0) {
        fl_z = t172 == 0; fl_s = ((int32_t)t172 < 0);
        goto L_47d583;
        }
        fl_z = t172 == 0; fl_s = ((int32_t)t172 < 0);
        goto L_47d63f;
        L_47d686: COVX(0x47d686);
        /* 47d686 mov eax, 0x400 */
        eax = 0x400u;
        /* 47d68b cmp word ptr [0x1de9484], ax */
        const uint32_t t173 = rd16z(g + (uint32_t)(0x1de9484u));
        const uint32_t t174 = (eax & 0xFFFFu);
        /* 47d692 jge 0x47d6a8 */
        if ((int16_t)(uint16_t)t173 >= (int16_t)(uint16_t)t174) {
        fl_z = (uint16_t)t173 == (uint16_t)t174; fl_s = ((int16_t)(uint16_t)(t173 - t174) < 0);
        goto L_47d6a8;
        }
        fl_z = (uint16_t)t173 == (uint16_t)t174; fl_s = ((int16_t)(uint16_t)(t173 - t174) < 0);
        goto L_47d694;
        L_47d583: COVX(0x47d583);
        /* 47d583 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        goto L_47d587;
        L_47d63f: COVX(0x47d63f);
        /* 47d63f jmp 0x47d694 */
        goto L_47d694;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_47d160_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_47d160(s, g, SELF, 0); }
#ifdef SA2V_WQ_CENSUS
#define sub_47d160 wq_real_47d160
#endif
volatile uint32_t sa2v_d160_gen;
void *sub_47d160(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x47D160U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_47d160(s, g, SELF, 1); else body_47d160_pc53(s, g, SELF);
    sa2v_d160_gen++;
    NCOUNT(sa2v_native_ninja2_calls6[1]);
    return memory;
}
#ifdef SA2V_WQ_CENSUS
#undef sub_47d160
WQ_WRAPPER(47d160, WQC_D160)
#endif

/* guest 0x0048CE40, collision of a probe against the polygon list of the object with id EAX (cdecl (probe); EBP
 * frame aligned to 8; plain `ret`): for each polygon of the object's chain: the polygon in probe space (pushed matrix,
 * 0x427040, 0x4274E0/0x4275B0 rotations, 0x426D50 transforms), the edge and plane tests, the contact point, normal
 * (0x77F3A0, 0x77FC30, _CIsqrt) and angles (atan2 0x859B6A, acos 0x86BF10, asin 0x86BC80, _ftol 0x8287C0); up to
 * 80h hits (9Ch bytes each) collected at 0x194A274, the nearest copied into the probe (+28h..+84h) and all of them
 * to 0x1DDB660. EAX = the hit count (0 when the id is not listed). */
static inline __attribute__((always_inline)) void body_48ce40(u8 *s, u8 *g, const uint32_t SELF, const int p24, const int lsk) {
    X86C_PROLOGUE uint32_t lq_limp = 0; (void)lq_limp; CM_DECL
        L_48ce40: COVX(0x48ce40);
        /* 48ce40 push ebp */
        const uint32_t t0 = ebp;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 48ce41 mov ebp, esp */
        ebp = esp;
        /* 48ce43 and esp, -0x8 */
        const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
        esp = t1;
        /* 48ce46 sub esp, 0xec */
        const uint32_t t2 = (uint32_t)(esp - 0xecu);
        const uint32_t t3 = esp;
        esp = t2;
        /* 48ce4c push ebx */
        const uint32_t t4 = ebx;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 48ce4d mov ebx, dword ptr [ebp + 0x8] */
        ebx = rd32((gp(g, ebp) + 0x8));
        /* 48ce50 push esi */
        const uint32_t t5 = esi;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 48ce51 mov esi, eax */
        esi = eax;
        /* 48ce53 lea eax, [ebx + 0x10] */
        eax = (uint32_t)(ebx + 0x10u);
        /* 48ce56 push edi */
        const uint32_t t6 = edi;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 48ce57 mov dword ptr [0x19471b0], 0x0 */
        wr32(g + (uint32_t)(0x19471b0u), 0x0u);
        /* 48ce61 mov dword ptr [esp + 0x7c], eax */
        wr32((gp(g, esp) + 0x7c), eax);
        /* 48ce65 call 0x77fc30 */
        CALL(sub_77fc30, 0x77fc30u, 0x48ce6au, 0, 1);
        /* 48ce6a fstp dword ptr [esp + 0x80] */
        stf((gp(g, esp) + 0x80), (float)x[0]);
        /* 48ce71 fld dword ptr [ebx] */
        const double t7 = (double)ldf(gp(g, ebx));
        /* 48ce73 mov eax, dword ptr [0x1a5a400] */
        eax = rd32(g + (uint32_t)(0x1a5a400u));
        /* 48ce78 fmul qword ptr [0x904e98] */
        const double t8 = R(t7 * ldd(g + (uint32_t)(0x904e98u)));
        /* 48ce7e fstp dword ptr [esp + 0x78] */
        stf((gp(g, esp) + 0x78), (float)t8);
        /* 48ce82 test eax, eax */
        const uint32_t t9 = (eax & eax);
        /* 48ce84 je 0x48ce91 */
        if (t9 == 0) {
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_48ce91;
        }
        fl_z = t9 == 0; fl_s = ((int32_t)t9 < 0);
        goto L_48ce86;
        L_48ce91: COVX(0x48ce91);
        /* 48ce91 xor eax, eax */
        eax = 0u;
        /* 48ce93 pop edi */
        const uint32_t t10 = rd32(gp(g, esp));
        esp += 4;
        edi = t10;
        /* 48ce94 pop esi */
        const uint32_t t11 = rd32(gp(g, esp));
        esp += 4;
        esi = t11;
        /* 48ce95 pop ebx */
        const uint32_t t12 = rd32(gp(g, esp));
        esp += 4;
        ebx = t12;
        /* 48ce96 mov esp, ebp */
        esp = ebp;
        /* 48ce98 pop ebp */
        const uint32_t t13 = rd32(gp(g, esp));
        esp += 4;
        ebp = t13;
        /* 48ce99 ret  */
        esp += 4;
        goto out;
        L_48ce86: COVX(0x48ce86);
        /* 48ce86 cmp dword ptr [eax + 0x8], esi */
        const uint32_t t14 = rd32((gp(g, eax) + 0x8));
        const uint32_t t15 = esi;
        /* 48ce89 je 0x48ce9a */
        if (t14 == t15) {
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_48ce9a;
        }
        fl_z = (uint32_t)t14 == (uint32_t)t15; fl_s = ((int32_t)(uint32_t)(t14 - t15) < 0);
        goto L_48ce8b;
        L_48ce9a: COVX(0x48ce9a);
        /* 48ce9a mov edx, dword ptr [eax + 0x24] */
        edx = rd32((gp(g, eax) + 0x24));
        /* 48ce9d mov eax, dword ptr [eax + 0x1c] */
        eax = rd32((gp(g, eax) + 0x1c));
        /* 48cea0 mov dword ptr [esp + 0x20], eax */
        wr32((gp(g, esp) + 0x20), eax);
        /* 48cea4 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 48cea9 add eax, 0x30 */
        const uint32_t t16 = (uint32_t)(eax + 0x30u);
        eax = t16;
        /* 48ceac mov dword ptr [esp + 0x4c], edx */
        wr32((gp(g, esp) + 0x4c), edx);
        /* 48ceb0 cmp eax, dword ptr [0x2670588] */
        const uint32_t t17 = eax;
        const uint32_t t18 = rd32(g + (uint32_t)(0x2670588u));
        /* 48ceb6 ja 0x48cecc */
        if (t17 > t18) {
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_48cecc;
        }
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_48ceb8;
        L_48ce8b: COVX(0x48ce8b);
        /* 48ce8b mov eax, dword ptr [eax] */
        eax = rd32(gp(g, eax));
        /* 48ce8d test eax, eax */
        const uint32_t t19 = (eax & eax);
        /* 48ce8f jne 0x48ce86 */
        if (t19 != 0) {
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_48ce86;
        }
        fl_z = t19 == 0; fl_s = ((int32_t)t19 < 0);
        goto L_48ce91;
        L_48cecc: COVX(0x48cecc);
        /* 48cecc test edx, edx */
        const uint32_t t20 = (edx & edx);
        /* 48cece jle 0x48dbd7 */
        if ((int32_t)t20 <= 0) {
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_48dbd7;
        }
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_48ced4;
        L_48ceb8: COVX(0x48ceb8);
        /* 48ceb8 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 48cebe mov ecx, 0xc */
        ecx = 0xcu;
        /* 48cec3 mov edi, eax */
        edi = eax;
        /* 48cec5 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 48cec7 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_48cecc;
        L_48dbd7: COVX(0x48dbd7);
        /* 48dbd7 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 48dbdc mov ecx, dword ptr [0x19471b0] */
        ecx = rd32(g + (uint32_t)(0x19471b0u));
        /* 48dbe2 add eax, -0x30 */
        const uint32_t t21 = (uint32_t)(eax + 0xffffffd0u);
        eax = t21;
        /* 48dbe5 cmp eax, dword ptr [0x267053c] */
        const uint32_t t22 = eax;
        const uint32_t t23 = rd32(g + (uint32_t)(0x267053cu));
        /* 48dbeb jb 0x48dbf2 */
        if (t22 < t23) {
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        goto L_48dbf2;
        }
        fl_z = (uint32_t)t22 == (uint32_t)t23; fl_s = ((int32_t)(uint32_t)(t22 - t23) < 0);
        goto L_48dbed;
        L_48ced4: COVX(0x48ced4); LQ_PRE_48CE40
        /* 48ced4 mov edi, 0x1dda46c */
        edi = 0x1dda46cu;
        /* 48ced9 mov dword ptr [esp + 0x30], 0x194a274 */
        wr32((gp(g, esp) + 0x30), 0x194a274u);
        /* 48cee1 mov dword ptr [esp + 0x5c], edi */
        wr32((gp(g, esp) + 0x5c), edi);
        /* 48cee5 jmp 0x48ceea */
        goto L_48ceea;
        L_48dbf2: COVX(0x48dbf2);
        /* 48dbf2 cmp ecx, 0x1 */
        const uint32_t t24 = ecx;
        const uint32_t t25 = 0x1u;
        /* 48dbf5 jl 0x48ce91 */
        if ((int32_t)t24 < (int32_t)t25) {
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_48ce91;
        }
        fl_z = (uint32_t)t24 == (uint32_t)t25; fl_s = ((int32_t)(uint32_t)(t24 - t25) < 0);
        goto L_48dbfb;
        L_48dbed: COVX(0x48dbed);
        /* 48dbed mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_48dbf2;
        L_48ceea: COVX(0x48ceea); LQ_SKIP_48CE40
        /* 48ceea mov edx, dword ptr [esp + 0x20] */
        edx = rd32((gp(g, esp) + 0x20));
        /* 48ceee mov eax, dword ptr [edx] */
        eax = rd32(gp(g, edx));
        /* 48cef0 fld dword ptr [eax + 0x18] */
        const double t26 = (double)ldf((gp(g, eax) + 0x18));
        /* 48cef3 mov ecx, dword ptr [esp + 0x7c] */
        ecx = rd32((gp(g, esp) + 0x7c));
        /* 48cef7 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t26);
        /* 48cefb inc dword ptr [0x1dd9490] */
        const uint32_t t27 = (uint32_t)(rd32(g + (uint32_t)(0x1dd9490u)) + 1u);
        wr32(g + (uint32_t)(0x1dd9490u), t27);
        /* 48cf01 fld dword ptr [eax + 0x1c] */
        const double t28 = (double)ldf((gp(g, eax) + 0x1c));
        /* 48cf04 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t28);
        /* 48cf08 fld dword ptr [eax + 0x20] */
        const double t29 = (double)ldf((gp(g, eax) + 0x20));
        /* 48cf0b fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t29);
        /* 48cf0f fld dword ptr [eax + 0x24] */
        const double t30 = (double)ldf((gp(g, eax) + 0x24));
        /* 48cf12 fld dword ptr [esp + 0x18] */
        const double t31 = (double)ldf((gp(g, esp) + 0x18));
        /* 48cf16 fld st(0) */
        /* 48cf18 fsubp st(2), st */
        const double t32 = R(t30 - t31);
        /* 48cf1a fxch st(1) */
        /* 48cf1c fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t32);
        /* 48cf20 fld dword ptr [eax + 0x28] */
        const double t33 = (double)ldf((gp(g, eax) + 0x28));
        /* 48cf23 fld dword ptr [esp + 0x14] */
        const double t34 = (double)ldf((gp(g, esp) + 0x14));
        /* 48cf27 fld st(0) */
        /* 48cf29 fsubp st(2), st */
        const double t35 = R(t33 - t34);
        /* 48cf2b fxch st(1) */
        /* 48cf2d fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t35);
        /* 48cf31 fld dword ptr [eax + 0x2c] */
        const double t36 = (double)ldf((gp(g, eax) + 0x2c));
        /* 48cf34 fld dword ptr [esp + 0x10] */
        const double t37 = (double)ldf((gp(g, esp) + 0x10));
        /* 48cf38 fld st(0) */
        /* 48cf3a fsubp st(2), st */
        const double t38 = R(t36 - t37);
        /* 48cf3c fxch st(1) */
        /* 48cf3e fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t38);
        /* 48cf42 fld dword ptr [esp + 0xc] */
        const double t39 = (double)ldf((gp(g, esp) + 0xc));
        /* 48cf46 fstp dword ptr [0x194a218] */
        stf(g + (uint32_t)(0x194a218u), (float)t39);
        /* 48cf4c fld dword ptr [esp + 0x14] */
        const double t40 = (double)ldf((gp(g, esp) + 0x14));
        /* 48cf50 fstp dword ptr [0x194a21c] */
        stf(g + (uint32_t)(0x194a21cu), (float)t40);
        /* 48cf56 fld dword ptr [esp + 0x10] */
        const double t41 = (double)ldf((gp(g, esp) + 0x10));
        /* 48cf5a fstp dword ptr [0x194a220] */
        stf(g + (uint32_t)(0x194a220u), (float)t41);
        /* 48cf60 fld dword ptr [eax + 0x30] */
        const double t42 = (double)ldf((gp(g, eax) + 0x30));
        /* 48cf63 fsub st, st(3) */
        const double t43 = R(t42 - t31);
        /* 48cf65 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t43);
        /* 48cf69 fld dword ptr [eax + 0x34] */
        const double t44 = (double)ldf((gp(g, eax) + 0x34));
        /* 48cf6c fsub st, st(2) */
        const double t45 = R(t44 - t34);
        /* 48cf6e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t45);
        /* 48cf72 fld dword ptr [eax + 0x38] */
        const double t46 = (double)ldf((gp(g, eax) + 0x38));
        /* 48cf75 fsub st, st(1) */
        const double t47 = R(t46 - t37);
        /* 48cf77 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t47);
        /* 48cf7b fld dword ptr [esp + 0xc] */
        const double t48 = (double)ldf((gp(g, esp) + 0xc));
        /* 48cf7f fstp dword ptr [0x194a224] */
        stf(g + (uint32_t)(0x194a224u), (float)t48);
        /* 48cf85 fld dword ptr [esp + 0x14] */
        const double t49 = (double)ldf((gp(g, esp) + 0x14));
        /* 48cf89 fstp dword ptr [0x194a228] */
        stf(g + (uint32_t)(0x194a228u), (float)t49);
        /* 48cf8f fld dword ptr [esp + 0x10] */
        const double t50 = (double)ldf((gp(g, esp) + 0x10));
        /* 48cf93 fstp dword ptr [0x194a22c] */
        stf(g + (uint32_t)(0x194a22cu), (float)t50);
        /* 48cf99 mov eax, dword ptr [ecx] */
        eax = rd32(gp(g, ecx));
        /* 48cf9b fld dword ptr [ebx + 0x4] */
        const double t51 = (double)ldf((gp(g, ebx) + 0x4));
        /* 48cf9e mov edx, dword ptr [ecx + 0x4] */
        edx = rd32((gp(g, ecx) + 0x4));
        /* 48cfa1 fsubrp st(3), st */
        const double t52 = R(t51 - t31);
        /* 48cfa3 mov dword ptr [esp + 0x40], eax */
        wr32((gp(g, esp) + 0x40), eax);
        /* 48cfa7 mov eax, dword ptr [ecx + 0x8] */
        eax = rd32((gp(g, ecx) + 0x8));
        /* 48cfaa fxch st(2) */
        /* 48cfac mov dword ptr [esp + 0x44], edx */
        wr32((gp(g, esp) + 0x44), edx);
        /* 48cfb0 fstp dword ptr [esp + 0x60] */
        stf((gp(g, esp) + 0x60), (float)t52);
        /* 48cfb4 mov dword ptr [esp + 0x48], eax */
        wr32((gp(g, esp) + 0x48), eax);
        /* 48cfb8 fsubr dword ptr [ebx + 0x8] */
        const double t53 = R((double)ldf((gp(g, ebx) + 0x8)) - t34);
        /* 48cfbb fstp dword ptr [esp + 0x64] */
        stf((gp(g, esp) + 0x64), (float)t53);
        /* 48cfbf fsubr dword ptr [ebx + 0xc] */
        const double t54 = R((double)ldf((gp(g, ebx) + 0xc)) - t37);
        /* 48cfc2 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 48cfc8 fstp dword ptr [esp + 0x68] */
        stf((gp(g, esp) + 0x68), (float)t54);
        /* 48cfcc test ebx, ebx */
        const uint32_t t55 = (ebx & ebx);
        /* 48cfce je 0x48cfe7 */
        if (t55 == 0) {
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_48cfe7;
        }
        fl_z = t55 == 0; fl_s = ((int32_t)t55 < 0);
        goto L_48cfd0;
        L_48dbfb: COVX(0x48dbfb);
        /* 48dbfb fld dword ptr [0x194a2c8] */
        const double t56 = (double)ldf(g + (uint32_t)(0x194a2c8u));
        /* 48dc01 xor edx, edx */
        edx = 0u;
        /* 48dc03 lea esi, [edx + 0x1] */
        esi = (uint32_t)(edx + 0x1u);
        /* 48dc06 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t56);
        /* 48dc0a cmp ecx, esi */
        const uint32_t t57 = ecx;
        const uint32_t t58 = esi;
        /* 48dc0c jle 0x48dc35 */
        if ((int32_t)t57 <= (int32_t)t58) {
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_48dc35;
        }
        fl_z = (uint32_t)t57 == (uint32_t)t58; fl_s = ((int32_t)(uint32_t)(t57 - t58) < 0);
        goto L_48dc0e;
        L_48cfe7: COVX(0x48cfe7); CM_PRE_48CE40
        /* 48cfe7 lea eax, [esp + 0x24] */
        eax = (uint32_t)(esp + 0x24u);
        /* 48cfeb mov ecx, 0x194a224 */
        ecx = 0x194a224u;
        /* 48cff0 mov edx, 0x194a218 */
        edx = 0x194a218u;
        /* 48cff5 mov esi, 0x194a20c */
        esi = 0x194a20cu;
        /* 48cffa call 0x48af70 */
        CALL(sub_48af70, 0x48af70u, 0x48cfffu, 0, 0);
        /* 48cfff fld dword ptr [esp + 0x24] */
        const double t59 = (double)ldf((gp(g, esp) + 0x24));
        /* 48d003 fmul st(0), st */
        const double t60 = R(t59 * t59);
        /* 48d005 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t60);
        /* 48d009 fld dword ptr [esp + 0x28] */
        const double t61 = (double)ldf((gp(g, esp) + 0x28));
        /* 48d00d fmul st(0), st */
        const double t62 = R(t61 * t61);
        /* 48d00f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t62);
        /* 48d013 fld dword ptr [esp + 0x2c] */
        const double t63 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48d017 fmul st(0), st */
        const double t64 = R(t63 * t63);
        /* 48d019 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t64);
        /* 48d01d fld dword ptr [esp + 0x18] */
        const double t65 = (double)ldf((gp(g, esp) + 0x18));
        /* 48d021 fadd dword ptr [esp + 0xc] */
        const double t66 = R(t65 + (double)ldf((gp(g, esp) + 0xc)));
        /* 48d025 fadd dword ptr [esp + 0x14] */
        const double t67 = R(t66 + (double)ldf((gp(g, esp) + 0x14)));
        /* 48d029 fldz  */
        /* 48d02b fcom st(1) */
        const unsigned t68 = cmpcc(0.0, t67);
        /* 48d02d fnstsw ax */
        ax_sw = swbase | t68 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d02f test ah, 0x5 */
        /* 48d032 jp 0x48d038 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t67; x[0] = n0_; x[1] = n1_; }
        goto L_48d038;
        }
        { const double n0_ = 0.0; const double n1_ = t67; x[0] = n0_; x[1] = n1_; }
        goto L_48d034;
        L_48cfd0: COVX(0x48cfd0);
        /* 48cfd0 push 0x30 */
        const uint32_t t69 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t69);
        /* 48cfd2 push 0x0 */
        const uint32_t t70 = 0x0u;
        esp -= 4; wr32(gp(g, esp), t70);
        /* 48cfd4 push ebx */
        const uint32_t t71 = ebx;
        esp -= 4; wr32(gp(g, esp), t71);
        /* 48cfd5 call 0x7acde0 */
        CALL(sub_7acde0, 0x7acde0u, 0x48cfdau, 0, 0);
        /* 48cfda fld1  */
        /* 48cfdc fst dword ptr [ebx] */
        stf(gp(g, ebx), (float)1.0);
        /* 48cfde add esp, 0xc */
        const uint32_t t72 = (uint32_t)(esp + 0xcu);
        esp = t72;
        /* 48cfe1 fst dword ptr [ebx + 0x14] */
        stf((gp(g, ebx) + 0x14), (float)1.0);
        /* 48cfe4 fstp dword ptr [ebx + 0x28] */
        stf((gp(g, ebx) + 0x28), (float)1.0);
        fl_z = t72 == 0; fl_s = ((int32_t)t72 < 0);
        goto L_48cfe7;
        L_48dc35: COVX(0x48dc35);
        /* 48dc35 mov eax, ecx */
        eax = ecx;
        /* 48dc37 mov dword ptr [esp + 0x18], 0x1ddb660 */
        wr32((gp(g, esp) + 0x18), 0x1ddb660u);
        /* 48dc3f test ecx, ecx */
        const uint32_t t73 = (ecx & ecx);
        /* 48dc41 jle 0x48dc72 */
        if ((int32_t)t73 <= 0) {
        fl_z = t73 == 0; fl_s = ((int32_t)t73 < 0);
        goto L_48dc72;
        }
        fl_z = t73 == 0; fl_s = ((int32_t)t73 < 0);
        goto L_48dc43;
        L_48dc0e: COVX(0x48dc0e);
        /* 48dc0e mov edi, 0x194a364 */
        edi = 0x194a364u;
        goto L_48dc13;
        L_48d038: COVX(0x48d038);
        /* 48d038 fstp st(1) */
        goto L_48d03a;
        L_48d034: COVX(0x48d034);
        /* 48d034 fstp st(0) */
        /* 48d036 jmp 0x48d03a */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_48d03a;
        L_48dc72: COVX(0x48dc72);
        /* 48dc72 mov word ptr [ebx + 0x2a], dx */
        wr16((gp(g, ebx) + 0x2a), (edx & 0xFFFFu));
        /* 48dc76 imul edx, edx, 0x9c */
        const uint32_t t74 = (uint32_t)(edx * 0x9cu);
        edx = t74;
        /* 48dc7c add edx, 0x194a274 */
        const uint32_t t75 = (uint32_t)(edx + 0x194a274u);
        edx = t75;
        /* 48dc82 mov eax, edx */
        eax = edx;
        /* 48dc84 mov word ptr [ebx + 0x28], cx */
        wr16((gp(g, ebx) + 0x28), (ecx & 0xFFFFu));
        /* 48dc88 mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 48dc8a mov dword ptr [ebx + 0x34], edx */
        wr32((gp(g, ebx) + 0x34), edx);
        /* 48dc8d mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 48dc90 mov dword ptr [ebx + 0x38], edx */
        wr32((gp(g, ebx) + 0x38), edx);
        /* 48dc93 mov edx, dword ptr [eax + 0x8] */
        edx = rd32((gp(g, eax) + 0x8));
        /* 48dc96 mov dword ptr [ebx + 0x3c], edx */
        wr32((gp(g, ebx) + 0x3c), edx);
        /* 48dc99 mov edx, dword ptr [eax + 0xc] */
        edx = rd32((gp(g, eax) + 0xc));
        /* 48dc9c mov dword ptr [ebx + 0x40], edx */
        wr32((gp(g, ebx) + 0x40), edx);
        /* 48dc9f mov edx, dword ptr [eax + 0x10] */
        edx = rd32((gp(g, eax) + 0x10));
        /* 48dca2 mov dword ptr [ebx + 0x44], edx */
        wr32((gp(g, ebx) + 0x44), edx);
        /* 48dca5 mov edx, dword ptr [eax + 0x14] */
        edx = rd32((gp(g, eax) + 0x14));
        /* 48dca8 mov dword ptr [ebx + 0x48], edx */
        wr32((gp(g, ebx) + 0x48), edx);
        /* 48dcab mov edx, dword ptr [eax + 0x18] */
        edx = rd32((gp(g, eax) + 0x18));
        /* 48dcae mov dword ptr [ebx + 0x4c], edx */
        wr32((gp(g, ebx) + 0x4c), edx);
        /* 48dcb1 mov edx, dword ptr [eax + 0x1c] */
        edx = rd32((gp(g, eax) + 0x1c));
        /* 48dcb4 mov dword ptr [ebx + 0x50], edx */
        wr32((gp(g, ebx) + 0x50), edx);
        /* 48dcb7 mov edx, dword ptr [eax + 0x38] */
        edx = rd32((gp(g, eax) + 0x38));
        /* 48dcba mov dword ptr [ebx + 0x6c], edx */
        wr32((gp(g, ebx) + 0x6c), edx);
        /* 48dcbd mov edx, dword ptr [eax + 0x3c] */
        edx = rd32((gp(g, eax) + 0x3c));
        /* 48dcc0 mov dword ptr [ebx + 0x70], edx */
        wr32((gp(g, ebx) + 0x70), edx);
        /* 48dcc3 mov edx, dword ptr [eax + 0x40] */
        edx = rd32((gp(g, eax) + 0x40));
        /* 48dcc6 mov dword ptr [ebx + 0x74], edx */
        wr32((gp(g, ebx) + 0x74), edx);
        /* 48dcc9 mov edx, dword ptr [eax + 0x44] */
        edx = rd32((gp(g, eax) + 0x44));
        /* 48dccc mov dword ptr [ebx + 0x78], edx */
        wr32((gp(g, ebx) + 0x78), edx);
        /* 48dccf mov edx, dword ptr [eax + 0x48] */
        edx = rd32((gp(g, eax) + 0x48));
        /* 48dcd2 mov dword ptr [ebx + 0x7c], edx */
        wr32((gp(g, ebx) + 0x7c), edx);
        /* 48dcd5 mov edx, dword ptr [eax + 0x4c] */
        edx = rd32((gp(g, eax) + 0x4c));
        /* 48dcd8 mov dword ptr [ebx + 0x80], edx */
        wr32((gp(g, ebx) + 0x80), edx);
        /* 48dcde cmp ecx, 0x1 */
        const uint32_t t76 = ecx;
        const uint32_t t77 = 0x1u;
        /* 48dce1 jne 0x48dd17 */
        if (t76 != t77) {
        fl_z = (uint32_t)t76 == (uint32_t)t77; fl_s = ((int32_t)(uint32_t)(t76 - t77) < 0);
        goto L_48dd17;
        }
        fl_z = (uint32_t)t76 == (uint32_t)t77; fl_s = ((int32_t)(uint32_t)(t76 - t77) < 0);
        goto L_48dce3;
        L_48dc43: COVX(0x48dc43);
        /* 48dc43 mov dword ptr [esp + 0x30], 0x194a274 */
        wr32((gp(g, esp) + 0x30), 0x194a274u);
        goto L_48dc4b;
        L_48dc13: COVX(0x48dc13);
        /* 48dc13 fld dword ptr [edi] */
        const double t78 = (double)ldf(gp(g, edi));
        /* 48dc15 fld dword ptr [esp + 0x4c] */
        const double t79 = (double)ldf((gp(g, esp) + 0x4c));
        /* 48dc19 fcompp  */
        const unsigned t80 = cmpcc(t79, t78);
        /* 48dc1b fnstsw ax */
        ax_sw = swbase | t80 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48dc1d test ah, 0x41 */
        /* 48dc20 jne 0x48dc2a */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_48dc2a;
        }
        goto L_48dc22;
        L_48d03a: COVX(0x48d03a);
        /* 48d03a call 0x8290a0 */
        CALL(sub_8290a0, 0x8290a0u, 0x48d03fu, 1, 1);
        /* 48d03f fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 48d043 fld dword ptr [esp + 0x18] */
        const double t81 = (double)ldf((gp(g, esp) + 0x18));
        /* 48d047 fld dword ptr [0x8af004] */
        const double t82 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48d04d fucom st(1) */
        const unsigned t83 = cmpcc(t82, t81);
        /* 48d04f fnstsw ax */
        ax_sw = swbase | t83 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d051 fstp st(1) */
        /* 48d053 test ah, 0x44 */
        /* 48d056 jp 0x48d068 */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t82; x[0] = n0_; }
        goto L_48d068;
        }
        { const double n0_ = t82; x[0] = n0_; }
        goto L_48d058;
        L_48dd17: COVX(0x48dd17);
        /* 48dd17 mov eax, dword ptr [0x194a294] */
        eax = rd32(g + (uint32_t)(0x194a294u));
        /* 48dd1c mov dword ptr [ebx + 0x54], eax */
        wr32((gp(g, ebx) + 0x54), eax);
        /* 48dd1f mov edx, dword ptr [0x194a298] */
        edx = rd32(g + (uint32_t)(0x194a298u));
        /* 48dd25 mov dword ptr [ebx + 0x58], edx */
        wr32((gp(g, ebx) + 0x58), edx);
        /* 48dd28 mov eax, dword ptr [0x194a29c] */
        eax = rd32(g + (uint32_t)(0x194a29cu));
        /* 48dd2d mov dword ptr [ebx + 0x5c], eax */
        wr32((gp(g, ebx) + 0x5c), eax);
        /* 48dd30 mov edx, dword ptr [0x194a2a0] */
        edx = rd32(g + (uint32_t)(0x194a2a0u));
        /* 48dd36 mov dword ptr [ebx + 0x60], edx */
        wr32((gp(g, ebx) + 0x60), edx);
        /* 48dd39 mov eax, dword ptr [0x194a2a4] */
        eax = rd32(g + (uint32_t)(0x194a2a4u));
        /* 48dd3e mov dword ptr [ebx + 0x64], eax */
        wr32((gp(g, ebx) + 0x64), eax);
        /* 48dd41 mov edx, dword ptr [0x194a2a8] */
        edx = rd32(g + (uint32_t)(0x194a2a8u));
        /* 48dd47 dec ecx */
        const uint32_t t84 = (uint32_t)(ecx - 1u);
        ecx = t84;
        /* 48dd48 mov dword ptr [ebx + 0x68], edx */
        wr32((gp(g, ebx) + 0x68), edx);
        /* 48dd4b test ecx, ecx */
        const uint32_t t85 = (ecx & ecx);
        /* 48dd4d jle 0x48dda3 */
        if ((int32_t)t85 <= 0) {
        fl_z = t85 == 0; fl_s = ((int32_t)t85 < 0);
        goto L_48dda3;
        }
        fl_z = t85 == 0; fl_s = ((int32_t)t85 < 0);
        goto L_48dd4f;
        L_48dce3: COVX(0x48dce3);
        /* 48dce3 mov ecx, dword ptr [eax + 0x20] */
        ecx = rd32((gp(g, eax) + 0x20));
        /* 48dce6 mov dword ptr [ebx + 0x54], ecx */
        wr32((gp(g, ebx) + 0x54), ecx);
        /* 48dce9 mov edx, dword ptr [eax + 0x24] */
        edx = rd32((gp(g, eax) + 0x24));
        /* 48dcec mov dword ptr [ebx + 0x58], edx */
        wr32((gp(g, ebx) + 0x58), edx);
        /* 48dcef mov ecx, dword ptr [eax + 0x28] */
        ecx = rd32((gp(g, eax) + 0x28));
        /* 48dcf2 add eax, 0x2c */
        const uint32_t t86 = (uint32_t)(eax + 0x2cu);
        eax = t86;
        /* 48dcf5 mov dword ptr [ebx + 0x5c], ecx */
        wr32((gp(g, ebx) + 0x5c), ecx);
        /* 48dcf8 mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 48dcfa add ebx, 0x60 */
        const uint32_t t87 = (uint32_t)(ebx + 0x60u);
        ebx = t87;
        /* 48dcfd mov dword ptr [ebx], edx */
        wr32(gp(g, ebx), edx);
        /* 48dcff mov ecx, dword ptr [eax + 0x4] */
        ecx = rd32((gp(g, eax) + 0x4));
        /* 48dd02 mov dword ptr [ebx + 0x4], ecx */
        wr32((gp(g, ebx) + 0x4), ecx);
        /* 48dd05 mov edx, dword ptr [eax + 0x8] */
        edx = rd32((gp(g, eax) + 0x8));
        /* 48dd08 mov dword ptr [ebx + 0x8], edx */
        wr32((gp(g, ebx) + 0x8), edx);
        /* 48dd0b mov eax, 0x1 */
        eax = 0x1u;
        /* 48dd10 pop edi */
        const uint32_t t88 = rd32(gp(g, esp));
        esp += 4;
        edi = t88;
        /* 48dd11 pop esi */
        const uint32_t t89 = rd32(gp(g, esp));
        esp += 4;
        esi = t89;
        /* 48dd12 pop ebx */
        const uint32_t t90 = rd32(gp(g, esp));
        esp += 4;
        ebx = t90;
        /* 48dd13 mov esp, ebp */
        esp = ebp;
        /* 48dd15 pop ebp */
        const uint32_t t91 = rd32(gp(g, esp));
        esp += 4;
        ebp = t91;
        /* 48dd16 ret  */
        esp += 4;
        goto out;
        L_48dc4b: COVX(0x48dc4b);
        /* 48dc4b mov esi, dword ptr [esp + 0x30] */
        esi = rd32((gp(g, esp) + 0x30));
        /* 48dc4f mov edi, dword ptr [esp + 0x18] */
        edi = rd32((gp(g, esp) + 0x18));
        /* 48dc53 add dword ptr [esp + 0x30], 0x9c */
        const uint32_t t92 = (uint32_t)(rd32((gp(g, esp) + 0x30)) + 0x9cu);
        wr32((gp(g, esp) + 0x30), t92);
        /* 48dc5b add dword ptr [esp + 0x18], 0x58 */
        const uint32_t t93 = (uint32_t)(rd32((gp(g, esp) + 0x18)) + 0x58u);
        wr32((gp(g, esp) + 0x18), t93);
        /* 48dc60 dec eax */
        const uint32_t t94 = (uint32_t)(eax - 1u);
        eax = t94;
        /* 48dc61 mov ecx, 0x16 */
        ecx = 0x16u;
        /* 48dc66 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 48dc68 test eax, eax */
        const uint32_t t95 = (eax & eax);
        /* 48dc6a jg 0x48dc4b */
        if ((int32_t)t95 > 0) {
        fl_z = t95 == 0; fl_s = ((int32_t)t95 < 0);
        goto L_48dc4b;
        }
        fl_z = t95 == 0; fl_s = ((int32_t)t95 < 0);
        goto L_48dc6c;
        L_48dc2a: COVX(0x48dc2a);
        /* 48dc2a inc esi */
        const uint32_t t96 = (uint32_t)(esi + 1u);
        esi = t96;
        /* 48dc2b add edi, 0x9c */
        const uint32_t t97 = (uint32_t)(edi + 0x9cu);
        edi = t97;
        /* 48dc31 cmp esi, ecx */
        const uint32_t t98 = esi;
        const uint32_t t99 = ecx;
        /* 48dc33 jl 0x48dc13 */
        if ((int32_t)t98 < (int32_t)t99) {
        fl_z = (uint32_t)t98 == (uint32_t)t99; fl_s = ((int32_t)(uint32_t)(t98 - t99) < 0);
        goto L_48dc13;
        }
        fl_z = (uint32_t)t98 == (uint32_t)t99; fl_s = ((int32_t)(uint32_t)(t98 - t99) < 0);
        goto L_48dc35;
        L_48dc22: COVX(0x48dc22);
        /* 48dc22 fld dword ptr [edi] */
        const double t100 = (double)ldf(gp(g, edi));
        /* 48dc24 mov edx, esi */
        edx = esi;
        /* 48dc26 fstp dword ptr [esp + 0x4c] */
        stf((gp(g, esp) + 0x4c), (float)t100);
        goto L_48dc2a;
        L_48d068: COVX(0x48d068);
        /* 48d068 fstp st(0) */
        /* 48d06a lea esi, [esp + 0x24] */
        esi = (uint32_t)(esp + 0x24u);
        /* 48d06e call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x48d073u, 0, 1);
        /* 48d073 fstp st(0) */
        /* 48d075 fld dword ptr [0x8af004] */
        const double t101 = (double)ldf(g + (uint32_t)(0x8af004u));
        { const double n0_ = t101; x[0] = n0_; }
        goto L_48d07b;
        L_48d058: COVX(0x48d058);
        /* 48d058 fst dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)x[0]);
        /* 48d05c fld1  */
        /* 48d05e fstp dword ptr [esp + 0x28] */
        stf((gp(g, esp) + 0x28), (float)1.0);
        /* 48d062 fst dword ptr [esp + 0x2c] */
        stf((gp(g, esp) + 0x2c), (float)x[0]);
        /* 48d066 jmp 0x48d07b */
        goto L_48d07b;
        L_48dda3: COVX(0x48dda3);
        /* 48dda3 fild dword ptr [0x19471b0] */
        const double t102 = (double)(int32_t)rd32(g + (uint32_t)(0x19471b0u));
        /* 48dda9 pop edi */
        const uint32_t t103 = rd32(gp(g, esp));
        esp += 4;
        edi = t103;
        /* 48ddaa fld1  */
        /* 48ddac pop esi */
        const uint32_t t104 = rd32(gp(g, esp));
        esp += 4;
        esi = t104;
        /* 48ddad fdivrp st(1), st */
        const double t105 = R(1.0 / t102);
        /* 48ddaf mov eax, 0x1 */
        eax = 0x1u;
        /* 48ddb4 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t105);
        /* 48ddb8 fld dword ptr [esp + 0x14] */
        const double t106 = (double)ldf((gp(g, esp) + 0x14));
        /* 48ddbc fld st(0) */
        /* 48ddbe fmul dword ptr [ebx + 0x54] */
        const double t107 = R(t106 * (double)ldf((gp(g, ebx) + 0x54)));
        /* 48ddc1 fstp dword ptr [ebx + 0x54] */
        stf((gp(g, ebx) + 0x54), (float)t107);
        /* 48ddc4 fld st(0) */
        /* 48ddc6 fmul dword ptr [ebx + 0x58] */
        const double t108 = R(t106 * (double)ldf((gp(g, ebx) + 0x58)));
        /* 48ddc9 fstp dword ptr [ebx + 0x58] */
        stf((gp(g, ebx) + 0x58), (float)t108);
        /* 48ddcc fld st(0) */
        /* 48ddce fmul dword ptr [ebx + 0x5c] */
        const double t109 = R(t106 * (double)ldf((gp(g, ebx) + 0x5c)));
        /* 48ddd1 fstp dword ptr [ebx + 0x5c] */
        stf((gp(g, ebx) + 0x5c), (float)t109);
        /* 48ddd4 fld st(0) */
        /* 48ddd6 fmul dword ptr [ebx + 0x60] */
        const double t110 = R(t106 * (double)ldf((gp(g, ebx) + 0x60)));
        /* 48ddd9 fstp dword ptr [ebx + 0x60] */
        stf((gp(g, ebx) + 0x60), (float)t110);
        /* 48dddc fld st(0) */
        /* 48ddde fmul dword ptr [ebx + 0x64] */
        const double t111 = R(t106 * (double)ldf((gp(g, ebx) + 0x64)));
        /* 48dde1 fstp dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)t111);
        /* 48dde4 fmul dword ptr [ebx + 0x68] */
        const double t112 = R(t106 * (double)ldf((gp(g, ebx) + 0x68)));
        /* 48dde7 fstp dword ptr [ebx + 0x68] */
        stf((gp(g, ebx) + 0x68), (float)t112);
        /* 48ddea pop ebx */
        const uint32_t t113 = rd32(gp(g, esp));
        esp += 4;
        ebx = t113;
        /* 48ddeb mov esp, ebp */
        esp = ebp;
        /* 48dded pop ebp */
        const uint32_t t114 = rd32(gp(g, esp));
        esp += 4;
        ebp = t114;
        /* 48ddee ret  */
        esp += 4;
        goto out;
        L_48dd4f: COVX(0x48dd4f);
        /* 48dd4f mov eax, 0x194a334 */
        eax = 0x194a334u;
        goto L_48dd54;
        L_48dc6c: COVX(0x48dc6c);
        /* 48dc6c mov ecx, dword ptr [0x19471b0] */
        ecx = rd32(g + (uint32_t)(0x19471b0u));
        goto L_48dc72;
        L_48d07b: COVX(0x48d07b);
        /* 48d07b fld dword ptr [esp + 0x28] */
        const double t115 = (double)ldf((gp(g, esp) + 0x28));
        /* 48d07f fcom qword ptr [0x905768] */
        const unsigned t116 = cmpcc(t115, ldd(g + (uint32_t)(0x905768u)));
        /* 48d085 fnstsw ax */
        ax_sw = swbase | t116 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d087 fld dword ptr [esp + 0x24] */
        const double t117 = (double)ldf((gp(g, esp) + 0x24));
        /* 48d08b test ah, 0x41 */
        /* 48d08e je 0x48d166 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t117; const double n1_ = t115; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48d166;
        }
        { const double n0_ = t117; const double n1_ = t115; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48d094;
        L_48dd54: COVX(0x48dd54);
        /* 48dd54 fld dword ptr [eax - 0x4] */
        const double t118 = (double)ldf((gp(g, eax) - 0x4));
        /* 48dd57 dec ecx */
        const uint32_t t119 = (uint32_t)(ecx - 1u);
        ecx = t119;
        /* 48dd58 fadd dword ptr [ebx + 0x54] */
        const double t120 = R(t118 + (double)ldf((gp(g, ebx) + 0x54)));
        /* 48dd5b add eax, 0x9c */
        const uint32_t t121 = (uint32_t)(eax + 0x9cu);
        eax = t121;
        /* 48dd60 fstp dword ptr [ebx + 0x54] */
        stf((gp(g, ebx) + 0x54), (float)t120);
        /* 48dd63 fld dword ptr [eax - 0x9c] */
        const double t122 = (double)ldf((gp(g, eax) - 0x9c));
        /* 48dd69 fadd dword ptr [ebx + 0x58] */
        const double t123 = R(t122 + (double)ldf((gp(g, ebx) + 0x58)));
        /* 48dd6c fstp dword ptr [ebx + 0x58] */
        stf((gp(g, ebx) + 0x58), (float)t123);
        /* 48dd6f fld dword ptr [eax - 0x98] */
        const double t124 = (double)ldf((gp(g, eax) - 0x98));
        /* 48dd75 fadd dword ptr [ebx + 0x5c] */
        const double t125 = R(t124 + (double)ldf((gp(g, ebx) + 0x5c)));
        /* 48dd78 fstp dword ptr [ebx + 0x5c] */
        stf((gp(g, ebx) + 0x5c), (float)t125);
        /* 48dd7b fld dword ptr [eax - 0x94] */
        const double t126 = (double)ldf((gp(g, eax) - 0x94));
        /* 48dd81 fadd dword ptr [ebx + 0x60] */
        const double t127 = R(t126 + (double)ldf((gp(g, ebx) + 0x60)));
        /* 48dd84 fstp dword ptr [ebx + 0x60] */
        stf((gp(g, ebx) + 0x60), (float)t127);
        /* 48dd87 fld dword ptr [eax - 0x90] */
        const double t128 = (double)ldf((gp(g, eax) - 0x90));
        /* 48dd8d fadd dword ptr [ebx + 0x64] */
        const double t129 = R(t128 + (double)ldf((gp(g, ebx) + 0x64)));
        /* 48dd90 fstp dword ptr [ebx + 0x64] */
        stf((gp(g, ebx) + 0x64), (float)t129);
        /* 48dd93 fld dword ptr [eax - 0x8c] */
        const double t130 = (double)ldf((gp(g, eax) - 0x8c));
        /* 48dd99 fadd dword ptr [ebx + 0x68] */
        const double t131 = R(t130 + (double)ldf((gp(g, ebx) + 0x68)));
        /* 48dd9c fstp dword ptr [ebx + 0x68] */
        stf((gp(g, ebx) + 0x68), (float)t131);
        /* 48dd9f test ecx, ecx */
        const uint32_t t132 = (ecx & ecx);
        /* 48dda1 jg 0x48dd54 */
        if ((int32_t)t132 > 0) {
        fl_z = t132 == 0; fl_s = ((int32_t)t132 < 0);
        goto L_48dd54;
        }
        fl_z = t132 == 0; fl_s = ((int32_t)t132 < 0);
        goto L_48dda3;
        L_48d166: COVX(0x48d166);
        /* 48d166 fstp st(1) */
        /* 48d168 fstp st(1) */
        /* 48d16a jmp 0x48d174 */
        goto L_48d174;
        L_48d094: COVX(0x48d094);
        /* 48d094 fld dword ptr [esp + 0x2c] */
        const double t133 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48d098 fabs  */
        const double t134 = __builtin_fabs(t133);
        /* 48d09a fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t134);
        /* 48d09e fld dword ptr [0x15f706c] */
        const double t135 = (double)ldf(g + (uint32_t)(0x15f706cu));
        /* 48d0a4 fld dword ptr [esp + 0x18] */
        const double t136 = (double)ldf((gp(g, esp) + 0x18));
        /* 48d0a8 fcom st(1) */
        const unsigned t137 = cmpcc(t136, t135);
        /* 48d0aa fnstsw ax */
        ax_sw = swbase | t137 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d0ac test ah, 0x5 */
        /* 48d0af jp 0x48d0d7 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t136; const double n1_ = t135; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48d0d7;
        }
        { const double n0_ = t136; const double n1_ = t135; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48d0b1;
        L_48d174: COVX(0x48d174);
        /* 48d174 xor esi, esi */
        esi = 0u;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_48d176;
        L_48d0d7: COVX(0x48d0d7);
        /* 48d0d7 fxch st(3) */
        /* 48d0d9 fcom qword ptr [0x905760] */
        const unsigned t138 = cmpcc(x[3], ldd(g + (uint32_t)(0x905760u)));
        /* 48d0df fnstsw ax */
        ax_sw = swbase | t138 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d0e1 test ah, 0x5 */
        /* 48d0e4 jnp 0x48d157 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_48d157;
        }
        { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_48d0e6;
        L_48d0b1: COVX(0x48d0b1);
        /* 48d0b1 fld st(2) */
        /* 48d0b3 fabs  */
        const double t139 = __builtin_fabs(x[2]);
        /* 48d0b5 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t139);
        /* 48d0b9 fld dword ptr [esp + 0x18] */
        const double t140 = (double)ldf((gp(g, esp) + 0x18));
        /* 48d0bd fcomp st(2) */
        const unsigned t141 = cmpcc(t140, x[1]);
        /* 48d0bf fnstsw ax */
        ax_sw = swbase | t141 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d0c1 test ah, 0x5 */
        /* 48d0c4 jp 0x48d0d7 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_48d0d7;
        }
        goto L_48d0c6;
        L_48d176: COVX(0x48d176);
        /* 48d176 fstp st(0) */
        /* 48d178 mov dword ptr [esp + 0xc], esi */
        wr32((gp(g, esp) + 0xc), esi);
        goto L_48d17c;
        L_48d157: COVX(0x48d157);
        /* 48d157 fstp st(0) */
        /* 48d159 fstp st(0) */
        /* 48d15b fstp st(2) */
        /* 48d15d fstp st(0) */
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48d15f;
        L_48d0e6: COVX(0x48d0e6);
        /* 48d0e6 fxch st(3) */
        /* 48d0e8 fcomp st(1) */
        const unsigned t142 = cmpcc(x[3], x[1]);
        /* 48d0ea fnstsw ax */
        ax_sw = swbase | t142 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d0ec test ah, 0x5 */
        /* 48d0ef jp 0x48d111 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48d111;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48d0f1;
        L_48d0c6: COVX(0x48d0c6);
        /* 48d0c6 fxch st(3) */
        /* 48d0c8 fcom st(4) */
        const unsigned t143 = cmpcc(x[3], x[4]);
        /* 48d0ca fnstsw ax */
        ax_sw = swbase | t143 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d0cc test ah, 0x41 */
        /* 48d0cf je 0x48d16c */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_48d16c;
        }
        { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_48d0d5;
        L_48d17c: COVX(0x48d17c);
        /* 48d17c push esi */
        const uint32_t t144 = esi;
        esp -= 4; wr32(gp(g, esp), t144);
        /* 48d17d call 0x4274e0 */
        CALL(sub_4274e0, 0x4274e0u, 0x48d182u, 0, 0);
        /* 48d182 mov ecx, dword ptr [esp + 0x10] */
        ecx = rd32((gp(g, esp) + 0x10));
        /* 48d186 add esp, 0x4 */
        const uint32_t t145 = (uint32_t)(esp + 0x4u);
        esp = t145;
        /* 48d189 push ecx */
        const uint32_t t146 = ecx;
        esp -= 4; wr32(gp(g, esp), t146);
        /* 48d18a call 0x4275b0 */
        CALL(sub_4275b0, 0x4275b0u, 0x48d18fu, 0, 0);
        CM_POST_48CE40
        /* 48d18f mov edx, 0x194a218 */
        edx = 0x194a218u;
        /* 48d194 add esp, 0x4 */
        const uint32_t t147 = (uint32_t)(esp + 0x4u);
        esp = t147;
        /* 48d197 mov ecx, edx */
        ecx = edx;
        /* 48d199 call 0x426d50 */
        CALL(sub_426d50, 0x426d50u, 0x48d19eu, 0, 0);
        /* 48d19e mov edx, 0x194a224 */
        edx = 0x194a224u;
        /* 48d1a3 mov ecx, edx */
        ecx = edx;
        /* 48d1a5 call 0x426d50 */
        CALL(sub_426d50, 0x426d50u, 0x48d1aau, 0, 0);
        /* 48d1aa lea edx, [esp + 0x60] */
        edx = (uint32_t)(esp + 0x60u);
        /* 48d1ae mov ecx, edx */
        ecx = edx;
        /* 48d1b0 call 0x426d50 */
        CALL(sub_426d50, 0x426d50u, 0x48d1b5u, 0, 0);
        /* 48d1b5 lea edx, [esp + 0x40] */
        edx = (uint32_t)(esp + 0x40u);
        /* 48d1b9 mov ecx, edx */
        ecx = edx;
        /* 48d1bb call 0x426d50 */
        CALL(sub_426d50, 0x426d50u, 0x48d1c0u, 0, 0);
        /* 48d1c0 mov ebx, dword ptr [esp + 0x20] */
        ebx = rd32((gp(g, esp) + 0x20));
        /* 48d1c4 mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 48d1c6 mov edx, dword ptr [ebp + 0x8] */
        edx = rd32((gp(g, ebp) + 0x8));
        /* 48d1c9 mov eax, dword ptr [eax + 0x3c] */
        eax = rd32((gp(g, eax) + 0x3c));
        /* 48d1cc fld dword ptr [edx] */
        const double t148 = (double)ldf(gp(g, edx));
        /* 48d1ce and eax, 0x800000 */
        const uint32_t t149 = (uint32_t)(eax & 0x800000u);
        eax = t149;
        /* 48d1d3 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t148);
        /* 48d1d7 mov dword ptr [esp + 0x1c], eax */
        wr32((gp(g, esp) + 0x1c), eax);
        /* 48d1db je 0x48d1fc */
        if (t149 == 0) {
        fl_z = t149 == 0; fl_s = ((int32_t)t149 < 0);
        goto L_48d1fc;
        }
        fl_z = t149 == 0; fl_s = ((int32_t)t149 < 0);
        goto L_48d1dd;
        L_48d15f: COVX(0x48d15f);
        /* 48d15f mov esi, 0xffff8000 */
        esi = 0xffff8000u;
        /* 48d164 jmp 0x48d176 */
        goto L_48d176;
        L_48d111: COVX(0x48d111);
        /* 48d111 fstp st(0) */
        /* 48d113 fstp st(2) */
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48d115;
        L_48d0f1: COVX(0x48d0f1);
        /* 48d0f1 fxch st(1) */
        /* 48d0f3 fabs  */
        const double t150 = __builtin_fabs(x[1]);
        /* 48d0f5 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t150);
        /* 48d0f9 fcomp dword ptr [esp + 0x18] */
        const unsigned t151 = cmpcc(x[0], (double)ldf((gp(g, esp) + 0x18)));
        /* 48d0fd fnstsw ax */
        ax_sw = swbase | t151 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d0ff test ah, 0x41 */
        /* 48d102 jne 0x48d115 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_48d115;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_48d104;
        L_48d16c: COVX(0x48d16c);
        /* 48d16c fstp st(0) */
        /* 48d16e fstp st(0) */
        /* 48d170 fstp st(2) */
        /* 48d172 fstp st(0) */
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48d174;
        L_48d0d5: COVX(0x48d0d5);
        /* 48d0d5 fxch st(3) */
        { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
        goto L_48d0d7;
        L_48d1fc: COVX(0x48d1fc);
        /* 48d1fc fld dword ptr [esp + 0x40] */
        const double t152 = (double)ldf((gp(g, esp) + 0x40));
        /* 48d200 mov eax, dword ptr [esp + 0x40] */
        eax = rd32((gp(g, esp) + 0x40));
        /* 48d204 fmul st(0), st */
        const double t153 = R(t152 * t152);
        /* 48d206 mov ecx, dword ptr [esp + 0x44] */
        ecx = rd32((gp(g, esp) + 0x44));
        /* 48d20a mov edx, dword ptr [esp + 0x48] */
        edx = rd32((gp(g, esp) + 0x48));
        /* 48d20e mov dword ptr [esp + 0x50], eax */
        wr32((gp(g, esp) + 0x50), eax);
        /* 48d212 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t153);
        /* 48d216 mov dword ptr [esp + 0x54], ecx */
        wr32((gp(g, esp) + 0x54), ecx);
        /* 48d21a fld dword ptr [esp + 0x44] */
        const double t154 = (double)ldf((gp(g, esp) + 0x44));
        /* 48d21e mov dword ptr [esp + 0x58], edx */
        wr32((gp(g, esp) + 0x58), edx);
        /* 48d222 fmul st(0), st */
        const double t155 = R(t154 * t154);
        /* 48d224 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t155);
        /* 48d228 fld dword ptr [esp + 0x48] */
        const double t156 = (double)ldf((gp(g, esp) + 0x48));
        /* 48d22c fmul st(0), st */
        const double t157 = R(t156 * t156);
        /* 48d22e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t157);
        /* 48d232 fld dword ptr [esp + 0x20] */
        const double t158 = (double)ldf((gp(g, esp) + 0x20));
        /* 48d236 fadd dword ptr [esp + 0xc] */
        const double t159 = R(t158 + (double)ldf((gp(g, esp) + 0xc)));
        /* 48d23a fadd dword ptr [esp + 0x14] */
        const double t160 = R(t159 + (double)ldf((gp(g, esp) + 0x14)));
        /* 48d23e fldz  */
        /* 48d240 fcom st(1) */
        const unsigned t161 = cmpcc(0.0, t160);
        /* 48d242 fnstsw ax */
        ax_sw = swbase | t161 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d244 test ah, 0x5 */
        /* 48d247 jp 0x48d24d */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = 0.0; const double n1_ = t160; x[0] = n0_; x[1] = n1_; }
        goto L_48d24d;
        }
        { const double n0_ = 0.0; const double n1_ = t160; x[0] = n0_; x[1] = n1_; }
        goto L_48d249;
        L_48d1dd: COVX(0x48d1dd);
        /* 48d1dd fld dword ptr [0x8af004] */
        const double t162 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48d1e3 fcomp dword ptr [esp + 0x64] */
        const unsigned t163 = cmpcc(t162, (double)ldf((gp(g, esp) + 0x64)));
        /* 48d1e7 fnstsw ax */
        ax_sw = swbase | t163 | (((top0 - 0u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d1e9 test ah, 0x41 */
        /* 48d1ec jne 0x48d1fc */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        goto L_48d1fc;
        }
        goto L_48d1ee;
        L_48d115: COVX(0x48d115);
        /* 48d115 fstp st(1) */
        goto L_48d117;
        L_48d104: COVX(0x48d104);
        /* 48d104 fcom st(1) */
        const unsigned t164 = cmpcc(x[0], x[1]);
        /* 48d106 fnstsw ax */
        ax_sw = swbase | t164 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d108 fstp st(1) */
        /* 48d10a test ah, 0x5 */
        /* 48d10d jnp 0x48d15f */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        goto L_48d15f;
        }
        goto L_48d10f;
        L_48d24d: COVX(0x48d24d);
        /* 48d24d fstp st(1) */
        goto L_48d24f;
        L_48d249: COVX(0x48d249);
        /* 48d249 fstp st(0) */
        /* 48d24b jmp 0x48d24f */
        { const double n0_ = x[1]; x[0] = n0_; }
        goto L_48d24f;
        L_48d1ee: COVX(0x48d1ee);
        /* 48d1ee fld dword ptr [esp + 0x18] */
        const double t165 = (double)ldf((gp(g, esp) + 0x18));
        /* 48d1f2 fmul qword ptr [0x904dd0] */
        const double t166 = R(t165 * ldd(g + (uint32_t)(0x904dd0u)));
        /* 48d1f8 fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)t166);
        goto L_48d1fc;
        L_48d117: COVX(0x48d117);
        /* 48d117 call 0x86bf10 */
        CALL(sub_86bf10, 0x86bf10u, 0x48d11cu, 1, 1);
        /* 48d11c fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 48d120 fld dword ptr [esp + 0x18] */
        const double t167 = (double)ldf((gp(g, esp) + 0x18));
        /* 48d124 fmul qword ptr [0x905658] */
        const double t168 = R(t167 * ldd(g + (uint32_t)(0x905658u)));
        /* 48d12a call 0x8287c0 */
        { const double n0_ = t168; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x48d12fu, 1, 0);
        /* 48d12f fld dword ptr [esp + 0x24] */
        const double t169 = (double)ldf((gp(g, esp) + 0x24));
        /* 48d133 fld dword ptr [esp + 0x2c] */
        const double t170 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48d137 mov esi, eax */
        esi = eax;
        /* 48d139 call 0x859b6a */
        { const double n0_ = t170; const double n1_ = t169; x[0] = n0_; x[1] = n1_; }
        CALL(sub_859b6a, 0x859b6au, 0x48d13eu, 2, 1);
        /* 48d13e fstp dword ptr [esp + 0x18] */
        stf((gp(g, esp) + 0x18), (float)x[0]);
        /* 48d142 fld dword ptr [esp + 0x18] */
        const double t171 = (double)ldf((gp(g, esp) + 0x18));
        /* 48d146 fmul qword ptr [0x905658] */
        const double t172 = R(t171 * ldd(g + (uint32_t)(0x905658u)));
        /* 48d14c call 0x8287c0 */
        { const double n0_ = t172; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x48d151u, 1, 0);
        /* 48d151 mov dword ptr [esp + 0xc], eax */
        wr32((gp(g, esp) + 0xc), eax);
        /* 48d155 jmp 0x48d17c */
        goto L_48d17c;
        L_48d10f: COVX(0x48d10f);
        /* 48d10f jmp 0x48d117 */
        goto L_48d117;
        L_48d24f: COVX(0x48d24f);
        /* 48d24f call 0x8290a0 */
        CALL(sub_8290a0, 0x8290a0u, 0x48d254u, 1, 1);
        /* 48d254 fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 48d258 fld dword ptr [esp + 0x20] */
        const double t173 = (double)ldf((gp(g, esp) + 0x20));
        /* 48d25c fld dword ptr [0x8af004] */
        const double t174 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48d262 fucom st(1) */
        const unsigned t175 = cmpcc(t174, t173);
        /* 48d264 fnstsw ax */
        ax_sw = swbase | t175 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d266 fstp st(1) */
        /* 48d268 test ah, 0x44 */
        /* 48d26b jp 0x48d27b */
        if (!par8(((ax_sw >> 8) & 0x44u))) {
        { const double n0_ = t174; x[0] = n0_; }
        goto L_48d27b;
        }
        { const double n0_ = t174; x[0] = n0_; }
        goto L_48d26d;
        L_48d27b: COVX(0x48d27b);
        /* 48d27b fstp st(0) */
        /* 48d27d lea esi, [esp + 0x50] */
        esi = (uint32_t)(esp + 0x50u);
        /* 48d281 call 0x77f3a0 */
        CALL(sub_77f3a0, 0x77f3a0u, 0x48d286u, 0, 1);
        /* 48d286 fstp st(0) */
        /* 48d288 fld dword ptr [0x8af004] */
        const double t176 = (double)ldf(g + (uint32_t)(0x8af004u));
        { const double n0_ = t176; x[0] = n0_; }
        goto L_48d28e;
        L_48d26d: COVX(0x48d26d);
        /* 48d26d fst dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)x[0]);
        /* 48d271 fst dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)x[0]);
        /* 48d275 fst dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)x[0]);
        /* 48d279 jmp 0x48d28e */
        goto L_48d28e;
        L_48d28e: COVX(0x48d28e);
        /* 48d28e fld dword ptr [esp + 0x50] */
        const double t177 = (double)ldf((gp(g, esp) + 0x50));
        /* 48d292 mov eax, dword ptr [esp + 0x60] */
        eax = rd32((gp(g, esp) + 0x60));
        /* 48d296 fld dword ptr [esp + 0x78] */
        const double t178 = (double)ldf((gp(g, esp) + 0x78));
        /* 48d29a mov ecx, dword ptr [esp + 0x64] */
        ecx = rd32((gp(g, esp) + 0x64));
        /* 48d29e fld st(0) */
        /* 48d2a0 mov edx, dword ptr [esp + 0x68] */
        edx = rd32((gp(g, esp) + 0x68));
        /* 48d2a4 fmulp st(2), st */
        const double t179 = R(t177 * t178);
        /* 48d2a6 mov dword ptr [esp + 0x34], eax */
        wr32((gp(g, esp) + 0x34), eax);
        /* 48d2aa fxch st(1) */
        /* 48d2ac mov dword ptr [esp + 0x38], ecx */
        wr32((gp(g, esp) + 0x38), ecx);
        /* 48d2b0 mov dword ptr [esp + 0x3c], edx */
        wr32((gp(g, esp) + 0x3c), edx);
        /* 48d2b4 fstp dword ptr [esp + 0x50] */
        stf((gp(g, esp) + 0x50), (float)t179);
        /* 48d2b8 fld dword ptr [esp + 0x54] */
        const double t180 = (double)ldf((gp(g, esp) + 0x54));
        /* 48d2bc fmul st, st(1) */
        const double t181 = R(t180 * t178);
        /* 48d2be fstp dword ptr [esp + 0x54] */
        stf((gp(g, esp) + 0x54), (float)t181);
        /* 48d2c2 fmul dword ptr [esp + 0x58] */
        const double t182 = R(t178 * (double)ldf((gp(g, esp) + 0x58)));
        /* 48d2c6 fstp dword ptr [esp + 0x58] */
        stf((gp(g, esp) + 0x58), (float)t182);
        /* 48d2ca fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)x[0]);
        /* 48d2ce fld dword ptr [0x194a220] */
        const double t183 = (double)ldf(g + (uint32_t)(0x194a220u));
        /* 48d2d4 fld dword ptr [0x194a21c] */
        const double t184 = (double)ldf(g + (uint32_t)(0x194a21cu));
        /* 48d2da fld dword ptr [0x194a218] */
        const double t185 = (double)ldf(g + (uint32_t)(0x194a218u));
        /* 48d2e0 fld dword ptr [0x194a214] */
        const double t186 = (double)ldf(g + (uint32_t)(0x194a214u));
        /* 48d2e6 fld dword ptr [0x194a20c] */
        const double t187 = (double)ldf(g + (uint32_t)(0x194a20cu));
        /* 48d2ec fld qword ptr [0x906318] */
        const double t188 = ldd(g + (uint32_t)(0x906318u));
        /* 48d2f2 jmp 0x48d2f8 */
        { const double n0_ = t188; const double n1_ = t187; const double n2_ = t186; const double n3_ = t185; const double n4_ = t184; const double n5_ = t183; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d2f8;
        L_48d2f8: COVX(0x48d2f8);
        /* 48d2f8 fld dword ptr [esp + 0x20] */
        const double t189 = (double)ldf((gp(g, esp) + 0x20));
        /* 48d2fc mov esi, 0x1 */
        esi = 0x1u;
        /* 48d301 fld dword ptr [esp + 0x80] */
        const double t190 = (double)ldf((gp(g, esp) + 0x80));
        /* 48d308 fcompp  */
        const unsigned t191 = cmpcc(t190, t189);
        /* 48d30a fnstsw ax */
        ax_sw = swbase | t191 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d30c test ah, 0x41 */
        /* 48d30f jp 0x48d33d */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        goto L_48d33d;
        }
        goto L_48d311;
        L_48d33d: COVX(0x48d33d);
        /* 48d33d fld dword ptr [esp + 0x38] */
        const double t192 = (double)ldf((gp(g, esp) + 0x38));
        /* 48d341 mov eax, dword ptr [ebp + 0x8] */
        eax = rd32((gp(g, ebp) + 0x8));
        /* 48d344 fabs  */
        const double t193 = __builtin_fabs(t192);
        /* 48d346 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t193);
        /* 48d34a fld dword ptr [esp + 0xc] */
        const double t194 = (double)ldf((gp(g, esp) + 0xc));
        /* 48d34e fld dword ptr [eax] */
        const double t195 = (double)ldf(gp(g, eax));
        /* 48d350 fcompp  */
        const unsigned t196 = cmpcc(t195, t194);
        /* 48d352 fnstsw ax */
        ax_sw = swbase | t196 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d354 fld dword ptr [esp + 0x3c] */
        const double t197 = (double)ldf((gp(g, esp) + 0x3c));
        /* 48d358 test ah, 0x1 */
        /* 48d35b jne 0x48d8be */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = t197; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_48d8be;
        }
        { const double n0_ = t197; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; const double n6_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; x[6] = n6_; }
        goto L_48d361;
        L_48d311: COVX(0x48d311);
        /* 48d311 fld dword ptr [esp + 0x40] */
        const double t198 = (double)ldf((gp(g, esp) + 0x40));
        /* 48d315 xor esi, esi */
        esi = 0u;
        /* 48d317 fadd dword ptr [esp + 0x60] */
        const double t199 = R(t198 + (double)ldf((gp(g, esp) + 0x60)));
        /* 48d31b inc dword ptr [0x1dd948c] */
        const uint32_t t200 = (uint32_t)(rd32(g + (uint32_t)(0x1dd948cu)) + 1u);
        wr32(g + (uint32_t)(0x1dd948cu), t200);
        /* 48d321 fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t199);
        /* 48d325 fld dword ptr [esp + 0x44] */
        const double t201 = (double)ldf((gp(g, esp) + 0x44));
        /* 48d329 fadd dword ptr [esp + 0x64] */
        const double t202 = R(t201 + (double)ldf((gp(g, esp) + 0x64)));
        /* 48d32d fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t202);
        /* 48d331 fld dword ptr [esp + 0x48] */
        const double t203 = (double)ldf((gp(g, esp) + 0x48));
        /* 48d335 fadd dword ptr [esp + 0x68] */
        const double t204 = R(t203 + (double)ldf((gp(g, esp) + 0x68)));
        /* 48d339 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t204);
        fl_z = t200 == 0; fl_s = ((int32_t)t200 < 0);
        goto L_48d33d;
        L_48d8be: COVX(0x48d8be);
        /* 48d8be fstp st(5) */
        /* 48d8c0 jmp 0x48d879 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[0]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d879;
        L_48d361: COVX(0x48d361);
        /* 48d361 cmp dword ptr [ebp + 0xc], 0x0 */
        const uint32_t t205 = rd32((gp(g, ebp) + 0xc));
        const uint32_t t206 = 0x0u;
        /* 48d365 je 0x48d585 */
        if (t205 == t206) {
        fl_z = (uint32_t)t205 == (uint32_t)t206; fl_s = ((int32_t)(uint32_t)(t205 - t206) < 0);
        goto L_48d585;
        }
        fl_z = (uint32_t)t205 == (uint32_t)t206; fl_s = ((int32_t)(uint32_t)(t205 - t206) < 0);
        goto L_48d36b;
        L_48d879: COVX(0x48d879);
        /* 48d879 fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_48d87b;
        L_48d585: COVX(0x48d585);
        /* 48d585 fstp st(1) */
        /* 48d587 fstp st(4) */
        /* 48d589 fld dword ptr [esp + 0x34] */
        const double t207 = (double)ldf((gp(g, esp) + 0x34));
        /* 48d58d fsub st, st(1) */
        const double t208 = R(t207 - x[2]);
        /* 48d58f fld st(5) */
        /* 48d591 fsub st, st(3) */
        const double t209 = R(x[6] - x[3]);
        /* 48d593 fmulp st(1), st */
        const double t210 = R(t208 * t209);
        /* 48d595 fld st(2) */
        /* 48d597 fsubp st(5), st */
        const double t211 = R(x[0] - x[3]);
        /* 48d599 fld st(3) */
        /* 48d59b fsub st, st(2) */
        const double t212 = R(x[4] - x[2]);
        /* 48d59d fmulp st(5), st */
        const double t213 = R(t211 * t212);
        /* 48d59f fsubrp st(4), st */
        const double t214 = R(t210 - t213);
        /* 48d5a1 fxch st(3) */
        /* 48d5a3 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t214);
        /* 48d5a7 fld dword ptr [esp + 0x34] */
        const double t215 = (double)ldf((gp(g, esp) + 0x34));
        /* 48d5ab fsub st, st(2) */
        const double t216 = R(t215 - x[4]);
        /* 48d5ad fld dword ptr [0x194a22c] */
        const double t217 = (double)ldf(g + (uint32_t)(0x194a22cu));
        /* 48d5b3 fsub st, st(5) */
        const double t218 = R(t217 - x[6]);
        /* 48d5b5 fmulp st(1), st */
        const double t219 = R(t216 * t218);
        /* 48d5b7 fld dword ptr [esp + 0x3c] */
        const double t220 = (double)ldf((gp(g, esp) + 0x3c));
        /* 48d5bb fsub st, st(5) */
        const double t221 = R(t220 - x[6]);
        /* 48d5bd fld dword ptr [0x194a224] */
        const double t222 = (double)ldf(g + (uint32_t)(0x194a224u));
        /* 48d5c3 fsub st, st(4) */
        const double t223 = R(t222 - x[4]);
        /* 48d5c5 fmulp st(1), st */
        const double t224 = R(t221 * t223);
        /* 48d5c7 fsubp st(1), st */
        const double t225 = R(t219 - t224);
        /* 48d5c9 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t225);
        /* 48d5cd fld dword ptr [esp + 0x34] */
        const double t226 = (double)ldf((gp(g, esp) + 0x34));
        /* 48d5d1 fsub dword ptr [0x194a224] */
        const double t227 = R(t226 - (double)ldf(g + (uint32_t)(0x194a224u)));
        /* 48d5d7 fld st(1) */
        /* 48d5d9 fld dword ptr [0x194a22c] */
        const double t228 = (double)ldf(g + (uint32_t)(0x194a22cu));
        /* 48d5df fld st(0) */
        /* 48d5e1 fsubp st(2), st */
        const double t229 = R(x[3] - t228);
        /* 48d5e3 fxch st(2) */
        /* 48d5e5 fmulp st(1), st */
        const double t230 = R(t229 * t227);
        /* 48d5e7 fld dword ptr [esp + 0x3c] */
        const double t231 = (double)ldf((gp(g, esp) + 0x3c));
        /* 48d5eb fsubrp st(2), st */
        const double t232 = R(t231 - t228);
        /* 48d5ed fld st(4) */
        /* 48d5ef fsub dword ptr [0x194a224] */
        const double t233 = R(x[2] - (double)ldf(g + (uint32_t)(0x194a224u)));
        /* 48d5f5 fmulp st(2), st */
        const double t234 = R(t232 * t233);
        /* 48d5f7 fsubrp st(1), st */
        const double t235 = R(t230 - t234);
        /* 48d5f9 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t235);
        /* 48d5fd fld dword ptr [esp + 0x14] */
        const double t236 = (double)ldf((gp(g, esp) + 0x14));
        /* 48d601 fld st(0) */
        /* 48d603 fld dword ptr [esp + 0x10] */
        const double t237 = (double)ldf((gp(g, esp) + 0x10));
        /* 48d607 fld st(0) */
        /* 48d609 fmulp st(2), st */
        const double t238 = R(t236 * t237);
        /* 48d60b fldz  */
        /* 48d60d fcom st(2) */
        const unsigned t239 = cmpcc(0.0, t238);
        /* 48d60f fnstsw ax */
        ax_sw = swbase | t239 | (((top0 - 8u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d611 fstp st(2) */
        /* 48d613 test ah, 0x41 */
        /* 48d616 jp 0x48d85f */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = t237; const double n1_ = 0.0; const double n2_ = t236; const double n5_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[5] = n5_; }
        goto L_48d85f;
        }
        { const double n0_ = t237; const double n1_ = 0.0; const double n2_ = t236; const double n5_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[5] = n5_; }
        goto L_48d61c;
        L_48d36b: COVX(0x48d36b);
        /* 48d36b fstp st(0) */
        /* 48d36d fld st(3) */
        /* 48d36f fadd st, st(2) */
        const double t240 = R(x[4] + x[2]);
        /* 48d371 fadd dword ptr [0x194a224] */
        const double t241 = R(t240 + (double)ldf(g + (uint32_t)(0x194a224u)));
        /* 48d377 fmul st, st(1) */
        const double t242 = R(t241 * x[1]);
        /* 48d379 fstp dword ptr [esp + 0x84] */
        stf((gp(g, esp) + 0x84), (float)t242);
        /* 48d380 fld st(4) */
        /* 48d382 fadd dword ptr [0x194a210] */
        const double t243 = R(x[5] + (double)ldf(g + (uint32_t)(0x194a210u)));
        /* 48d388 fadd dword ptr [0x194a228] */
        const double t244 = R(t243 + (double)ldf(g + (uint32_t)(0x194a228u)));
        /* 48d38e fmul st, st(1) */
        const double t245 = R(t244 * x[1]);
        /* 48d390 fstp dword ptr [esp + 0x88] */
        stf((gp(g, esp) + 0x88), (float)t245);
        /* 48d397 fld st(5) */
        /* 48d399 fadd st, st(3) */
        const double t246 = R(x[6] + x[3]);
        /* 48d39b fadd dword ptr [0x194a22c] */
        const double t247 = R(t246 + (double)ldf(g + (uint32_t)(0x194a22cu)));
        /* 48d3a1 fmulp st(1), st */
        const double t248 = R(x[1] * t247);
        /* 48d3a3 fstp dword ptr [esp + 0x8c] */
        stf((gp(g, esp) + 0x8c), (float)t248);
        /* 48d3aa fld dword ptr [esp + 0x84] */
        const double t249 = (double)ldf((gp(g, esp) + 0x84));
        /* 48d3b1 fld st(0) */
        /* 48d3b3 fsubp st(2), st */
        const double t250 = R(x[2] - t249);
        /* 48d3b5 fxch st(1) */
        /* 48d3b7 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t250);
        /* 48d3bb fld dword ptr [esp + 0x10] */
        const double t251 = (double)ldf((gp(g, esp) + 0x10));
        /* 48d3bf fmul st(0), st */
        const double t252 = R(t251 * t251);
        /* 48d3c1 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t252);
        /* 48d3c5 fld dword ptr [0x194a210] */
        const double t253 = (double)ldf(g + (uint32_t)(0x194a210u));
        /* 48d3cb fld dword ptr [esp + 0x88] */
        const double t254 = (double)ldf((gp(g, esp) + 0x88));
        /* 48d3d2 fld st(0) */
        /* 48d3d4 fsubp st(2), st */
        const double t255 = R(t253 - t254);
        /* 48d3d6 fxch st(1) */
        /* 48d3d8 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t255);
        /* 48d3dc fld dword ptr [esp + 0x10] */
        const double t256 = (double)ldf((gp(g, esp) + 0x10));
        /* 48d3e0 fmul st(0), st */
        const double t257 = R(t256 * t256);
        /* 48d3e2 fadd dword ptr [esp + 0xc] */
        const double t258 = R(t257 + (double)ldf((gp(g, esp) + 0xc)));
        /* 48d3e6 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t258);
        /* 48d3ea fld dword ptr [esp + 0x8c] */
        const double t259 = (double)ldf((gp(g, esp) + 0x8c));
        /* 48d3f1 fld st(0) */
        /* 48d3f3 fsubp st(4), st */
        const double t260 = R(x[3] - t259);
        /* 48d3f5 fxch st(3) */
        /* 48d3f7 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t260);
        /* 48d3fb fld dword ptr [esp + 0x10] */
        const double t261 = (double)ldf((gp(g, esp) + 0x10));
        /* 48d3ff fmul st(0), st */
        const double t262 = R(t261 * t261);
        /* 48d401 fadd dword ptr [esp + 0xc] */
        const double t263 = R(t262 + (double)ldf((gp(g, esp) + 0xc)));
        /* 48d405 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t263);
        /* 48d409 fld st(3) */
        /* 48d40b fsub st, st(2) */
        const double t264 = R(x[4] - t249);
        /* 48d40d fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t264);
        /* 48d411 fld dword ptr [esp + 0x10] */
        const double t265 = (double)ldf((gp(g, esp) + 0x10));
        /* 48d415 fmul st(0), st */
        const double t266 = R(t265 * t265);
        /* 48d417 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t266);
        /* 48d41b fld st(0) */
        /* 48d41d fsubp st(5), st */
        const double t267 = R(x[5] - t254);
        /* 48d41f fxch st(4) */
        /* 48d421 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t267);
        /* 48d425 fld dword ptr [esp + 0x10] */
        const double t268 = (double)ldf((gp(g, esp) + 0x10));
        /* 48d429 fmul st(0), st */
        const double t269 = R(t268 * t268);
        /* 48d42b fadd dword ptr [esp + 0x14] */
        const double t270 = R(t269 + (double)ldf((gp(g, esp) + 0x14)));
        /* 48d42f fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t270);
        /* 48d433 fld st(4) */
        /* 48d435 fsub st, st(2) */
        const double t271 = R(x[6] - t259);
        /* 48d437 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t271);
        /* 48d43b fld dword ptr [esp + 0x10] */
        const double t272 = (double)ldf((gp(g, esp) + 0x10));
        /* 48d43f fmul st(0), st */
        const double t273 = R(t272 * t272);
        /* 48d441 fadd dword ptr [esp + 0x14] */
        const double t274 = R(t273 + (double)ldf((gp(g, esp) + 0x14)));
        /* 48d445 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t274);
        /* 48d449 fld dword ptr [esp + 0x14] */
        const double t275 = (double)ldf((gp(g, esp) + 0x14));
        /* 48d44d fld dword ptr [esp + 0xc] */
        const double t276 = (double)ldf((gp(g, esp) + 0xc));
        /* 48d451 fcom st(1) */
        const unsigned t277 = cmpcc(t276, t275);
        /* 48d453 fnstsw ax */
        ax_sw = swbase | t277 | (((top0 - 7u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d455 fstp st(1) */
        /* 48d457 test ah, 0x5 */
        /* 48d45a jp 0x48d46a */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t276; const double n1_ = t249; const double n2_ = t259; const double n3_ = x[4]; const double n4_ = t254; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d46a;
        }
        { const double n0_ = t276; const double n1_ = t249; const double n2_ = t259; const double n3_ = x[4]; const double n4_ = t254; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d45c;
        L_48d87b: COVX(0x48d87b);
        /* 48d87b test esi, esi */
        const uint32_t t278 = (esi & esi);
        /* 48d87d je 0x48dbb0 */
        if (t278 == 0) {
        fl_z = t278 == 0; fl_s = ((int32_t)t278 < 0);
        goto L_48dbb0;
        }
        fl_z = t278 == 0; fl_s = ((int32_t)t278 < 0);
        goto L_48d883;
        L_48d85f: COVX(0x48d85f);
        /* 48d85f fstp st(1) */
        /* 48d861 fstp st(1) */
        /* 48d863 jmp 0x48d867 */
        { const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; const double n4_ = x[6]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48d867;
        L_48d61c: COVX(0x48d61c);
        /* 48d61c fld dword ptr [esp + 0xc] */
        const double t279 = (double)ldf((gp(g, esp) + 0xc));
        /* 48d620 fmulp st(3), st */
        const double t280 = R(x[2] * t279);
        /* 48d622 fxch st(2) */
        /* 48d624 fcomp st(1) */
        const unsigned t281 = cmpcc(t280, x[1]);
        /* 48d626 fnstsw ax */
        ax_sw = swbase | t281 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d628 test ah, 0x1 */
        /* 48d62b jne 0x48d865 */
        if (((ax_sw >> 8) & 0x1u) != 0) {
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d865;
        }
        { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; const double n5_ = x[6]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d631;
        L_48d46a: COVX(0x48d46a);
        /* 48d46a fld dword ptr [0x194a224] */
        const double t282 = (double)ldf(g + (uint32_t)(0x194a224u));
        /* 48d470 fsubrp st(2), st */
        const double t283 = R(t282 - x[1]);
        /* 48d472 fxch st(1) */
        /* 48d474 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t283);
        /* 48d478 fld dword ptr [esp + 0x10] */
        const double t284 = (double)ldf((gp(g, esp) + 0x10));
        /* 48d47c fmul st(0), st */
        const double t285 = R(t284 * t284);
        /* 48d47e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t285);
        /* 48d482 fld dword ptr [0x194a228] */
        const double t286 = (double)ldf(g + (uint32_t)(0x194a228u));
        /* 48d488 fsubrp st(4), st */
        const double t287 = R(t286 - x[4]);
        /* 48d48a fxch st(3) */
        /* 48d48c fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t287);
        /* 48d490 fld dword ptr [esp + 0x10] */
        const double t288 = (double)ldf((gp(g, esp) + 0x10));
        /* 48d494 fmul st(0), st */
        const double t289 = R(t288 * t288);
        /* 48d496 fadd dword ptr [esp + 0x14] */
        const double t290 = R(t289 + (double)ldf((gp(g, esp) + 0x14)));
        /* 48d49a fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t290);
        /* 48d49e fsubr dword ptr [0x194a22c] */
        const double t291 = R((double)ldf(g + (uint32_t)(0x194a22cu)) - x[2]);
        /* 48d4a4 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t291);
        /* 48d4a8 fld dword ptr [esp + 0x10] */
        const double t292 = (double)ldf((gp(g, esp) + 0x10));
        /* 48d4ac fmul st(0), st */
        const double t293 = R(t292 * t292);
        /* 48d4ae fadd dword ptr [esp + 0x14] */
        const double t294 = R(t293 + (double)ldf((gp(g, esp) + 0x14)));
        /* 48d4b2 fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t294);
        /* 48d4b6 fld dword ptr [esp + 0x14] */
        const double t295 = (double)ldf((gp(g, esp) + 0x14));
        /* 48d4ba fcom st(2) */
        const unsigned t296 = cmpcc(t295, x[0]);
        /* 48d4bc fnstsw ax */
        ax_sw = swbase | t296 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d4be test ah, 0x41 */
        /* 48d4c1 jne 0x48d554 */
        if (((ax_sw >> 8) & 0x41u) != 0) {
        { const double n0_ = t295; const double n1_ = x[3]; const double n2_ = x[0]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48d554;
        }
        { const double n0_ = t295; const double n1_ = x[3]; const double n2_ = x[0]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48d4c7;
        L_48d45c: COVX(0x48d45c);
        /* 48d45c fstp st(0) */
        /* 48d45e fld dword ptr [esp + 0x14] */
        const double t297 = (double)ldf((gp(g, esp) + 0x14));
        /* 48d462 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t297);
        /* 48d466 fld dword ptr [esp + 0xc] */
        const double t298 = (double)ldf((gp(g, esp) + 0xc));
        { const double n0_ = t298; x[0] = n0_; }
        goto L_48d46a;
        L_48dbb0: COVX(0x48dbb0);
        /* 48dbb0 fstp st(1) */
        /* 48dbb2 fstp st(1) */
        /* 48dbb4 fstp st(0) */
        /* 48dbb6 fstp st(2) */
        /* 48dbb8 fstp st(1) */
        /* 48dbba fstp st(0) */
        goto L_48dbbc;
        L_48d883: COVX(0x48d883);
        /* 48d883 fld dword ptr [esp + 0x34] */
        const double t299 = (double)ldf((gp(g, esp) + 0x34));
        /* 48d887 fadd dword ptr [esp + 0x50] */
        const double t300 = R(t299 + (double)ldf((gp(g, esp) + 0x50)));
        /* 48d88b fstp dword ptr [esp + 0x34] */
        stf((gp(g, esp) + 0x34), (float)t300);
        /* 48d88f fld dword ptr [esp + 0x38] */
        const double t301 = (double)ldf((gp(g, esp) + 0x38));
        /* 48d893 fadd dword ptr [esp + 0x54] */
        const double t302 = R(t301 + (double)ldf((gp(g, esp) + 0x54)));
        /* 48d897 fstp dword ptr [esp + 0x38] */
        stf((gp(g, esp) + 0x38), (float)t302);
        /* 48d89b fld dword ptr [esp + 0x58] */
        const double t303 = (double)ldf((gp(g, esp) + 0x58));
        /* 48d89f faddp st(5), st */
        const double t304 = R(x[4] + t303);
        /* 48d8a1 fxch st(4) */
        /* 48d8a3 fstp dword ptr [esp + 0x3c] */
        stf((gp(g, esp) + 0x3c), (float)t304);
        /* 48d8a7 fld dword ptr [esp + 0x20] */
        const double t305 = (double)ldf((gp(g, esp) + 0x20));
        /* 48d8ab fadd dword ptr [esp + 0x78] */
        const double t306 = R(t305 + (double)ldf((gp(g, esp) + 0x78)));
        /* 48d8af fstp dword ptr [esp + 0x20] */
        stf((gp(g, esp) + 0x20), (float)t306);
        /* 48d8b3 fld dword ptr [0x194a21c] */
        const double t307 = (double)ldf(g + (uint32_t)(0x194a21cu));
        /* 48d8b9 jmp 0x48d2f4 */
        { const double n0_ = t307; const double n4_ = x[0]; x[0] = n0_; x[4] = n4_; }
        goto L_48d2f4;
        L_48d867: COVX(0x48d867);
        /* 48d867 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48d869;
        L_48d865: COVX(0x48d865);
        /* 48d865 fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48d867;
        L_48d631: COVX(0x48d631);
        /* 48d631 fld dword ptr [esp + 0xc] */
        const double t308 = (double)ldf((gp(g, esp) + 0xc));
        /* 48d635 fmulp st(2), st */
        const double t309 = R(x[1] * t308);
        /* 48d637 fcompp  */
        const unsigned t310 = cmpcc(x[0], t309);
        /* 48d639 fnstsw ax */
        ax_sw = swbase | t310 | (((top0 - 4u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d63b test ah, 0x41 */
        /* 48d63e jp 0x48d869 */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48d869;
        }
        { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; const double n3_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48d644;
        L_48d554: COVX(0x48d554);
        /* 48d554 fstp st(0) */
        /* 48d556 jmp 0x48d4d5 */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48d4d5;
        L_48d4c7: COVX(0x48d4c7);
        /* 48d4c7 fstp st(2) */
        /* 48d4c9 fxch st(1) */
        /* 48d4cb fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)x[0]);
        /* 48d4cf fld dword ptr [esp + 0xc] */
        const double t311 = (double)ldf((gp(g, esp) + 0xc));
        /* 48d4d3 fxch st(1) */
        { const double n0_ = x[1]; const double n1_ = t311; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48d4d5;
        L_48dbbc: COVX(0x48dbbc);
        /* 48dbbc mov eax, dword ptr [esp + 0x4c] */
        eax = rd32((gp(g, esp) + 0x4c));
        /* 48dbc0 dec eax */
        const uint32_t t312 = (uint32_t)(eax - 1u);
        eax = t312;
        /* 48dbc1 add ebx, 0x4 */
        const uint32_t t313 = (uint32_t)(ebx + 0x4u);
        ebx = t313;
        /* 48dbc4 mov dword ptr [esp + 0x4c], eax */
        wr32((gp(g, esp) + 0x4c), eax);
        /* 48dbc8 mov dword ptr [esp + 0x20], ebx */
        wr32((gp(g, esp) + 0x20), ebx);
        /* 48dbcc test eax, eax */
        const uint32_t t314 = (eax & eax);
        /* 48dbce jg 0x48cee7 */
        if ((int32_t)t314 > 0) {
        fl_z = t314 == 0; fl_s = ((int32_t)t314 < 0);
        goto L_48cee7;
        }
        fl_z = t314 == 0; fl_s = ((int32_t)t314 < 0);
        goto L_48dbd4;
        L_48d2f4: COVX(0x48d2f4);
        /* 48d2f4 fxch st(4) */
        /* 48d2f6 fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[2] = n2_; x[4] = n4_; }
        goto L_48d2f8;
        L_48d869: COVX(0x48d869);
        /* 48d869 fld dword ptr [esp + 0x3c] */
        const double t315 = (double)ldf((gp(g, esp) + 0x3c));
        /* 48d86d fld qword ptr [0x906318] */
        const double t316 = ldd(g + (uint32_t)(0x906318u));
        /* 48d873 fxch st(1) */
        /* 48d875 fxch st(4) */
        /* 48d877 fxch st(1) */
        { const double n0_ = t316; const double n1_ = x[2]; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = t315; const double n5_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d879;
        L_48d644: COVX(0x48d644);
        /* 48d644 fstp st(2) */
        /* 48d646 fstp st(1) */
        { const double n0_ = x[1]; const double n1_ = x[3]; x[0] = n0_; x[1] = n1_; }
        goto L_48d648;
        L_48d4d5: COVX(0x48d4d5);
        /* 48d4d5 fld dword ptr [esp + 0x3c] */
        const double t317 = (double)ldf((gp(g, esp) + 0x3c));
        /* 48d4d9 xor ecx, ecx */
        ecx = 0u;
        /* 48d4db fld dword ptr [esp + 0x38] */
        const double t318 = (double)ldf((gp(g, esp) + 0x38));
        /* 48d4df mov edx, 0x194a210 */
        edx = 0x194a210u;
        { const double n0_ = t318; const double n1_ = t317; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_48d4e4;
        L_48cee7: COVX(0x48cee7);
        /* 48cee7 mov ebx, dword ptr [ebp + 0x8] */
        ebx = rd32((gp(g, ebp) + 0x8));
        goto L_48ceea;
        L_48dbd4: COVX(0x48dbd4);
        /* 48dbd4 mov ebx, dword ptr [ebp + 0x8] */
        ebx = rd32((gp(g, ebp) + 0x8));
        goto L_48dbd7;
        L_48d648: COVX(0x48d648);
        /* 48d648 inc dword ptr [0x1dd9470] */
        const uint32_t t319 = (uint32_t)(rd32(g + (uint32_t)(0x1dd9470u)) + 1u);
        wr32(g + (uint32_t)(0x1dd9470u), t319);
        /* 48d64e fstp st(1) */
        /* 48d650 cmp byte ptr [0x174afc3], 0x1 */
        const uint32_t t320 = (uint32_t)g[(uint32_t)(0x174afc3u)];
        const uint32_t t321 = 0x1u;
        /* 48d657 fstp st(0) */
        /* 48d659 jne 0x48d8c2 */
        if ((uint8_t)t320 != (uint8_t)t321) {
        fl_z = (uint8_t)t320 == (uint8_t)t321; fl_s = ((int8_t)(uint8_t)(t320 - t321) < 0);
        goto L_48d8c2;
        }
        fl_z = (uint8_t)t320 == (uint8_t)t321; fl_s = ((int8_t)(uint8_t)(t320 - t321) < 0);
        goto L_48d65f;
        L_48d4e4: COVX(0x48d4e4);
        /* 48d4e4 fld dword ptr [edx - 0x4] */
        const double t322 = (double)ldf((gp(g, edx) - 0x4));
        /* 48d4e7 fsub dword ptr [esp + 0x34] */
        const double t323 = R(t322 - (double)ldf((gp(g, esp) + 0x34)));
        /* 48d4eb fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t323);
        /* 48d4ef fld dword ptr [esp + 0xc] */
        const double t324 = (double)ldf((gp(g, esp) + 0xc));
        /* 48d4f3 fmul st(0), st */
        const double t325 = R(t324 * t324);
        /* 48d4f5 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t325);
        /* 48d4f9 fld dword ptr [esp + 0xc] */
        const double t326 = (double)ldf((gp(g, esp) + 0xc));
        /* 48d4fd fcom st(4) */
        const unsigned t327 = cmpcc(t326, x[3]);
        /* 48d4ff fnstsw ax */
        ax_sw = swbase | t327 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d501 test ah, 0x1 */
        /* 48d504 je 0x48d55b */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        { const double n0_ = t326; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d55b;
        }
        { const double n0_ = t326; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d506;
        L_48d8c2: COVX(0x48d8c2);
        /* 48d8c2 fld dword ptr [esp + 0x2c] */
        const double t328 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48d8c6 fld dword ptr [esp + 0x28] */
        const double t329 = (double)ldf((gp(g, esp) + 0x28));
        /* 48d8ca fld dword ptr [esp + 0x24] */
        const double t330 = (double)ldf((gp(g, esp) + 0x24));
        /* 48d8ce jmp 0x48d7ad */
        { const double n0_ = t330; const double n1_ = t329; const double n2_ = t328; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        goto L_48d7ad;
        L_48d65f: COVX(0x48d65f);
        /* 48d65f mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 48d661 mov ecx, dword ptr [eax + 0x18] */
        ecx = rd32((gp(g, eax) + 0x18));
        /* 48d664 mov dword ptr [0x19471b4], ecx */
        wr32(g + (uint32_t)(0x19471b4u), ecx);
        /* 48d66a fld dword ptr [0x19471b4] */
        const double t331 = (double)ldf(g + (uint32_t)(0x19471b4u));
        /* 48d670 mov edx, dword ptr [eax + 0x1c] */
        edx = rd32((gp(g, eax) + 0x1c));
        /* 48d673 fld dword ptr [esp + 0x24] */
        const double t332 = (double)ldf((gp(g, esp) + 0x24));
        /* 48d677 mov dword ptr [0x19471b8], edx */
        wr32(g + (uint32_t)(0x19471b8u), edx);
        /* 48d67d fld st(0) */
        /* 48d67f mov eax, dword ptr [eax + 0x20] */
        eax = rd32((gp(g, eax) + 0x20));
        /* 48d682 faddp st(2), st */
        const double t333 = R(t331 + t332);
        /* 48d684 mov dword ptr [0x19471bc], eax */
        wr32(g + (uint32_t)(0x19471bcu), eax);
        /* 48d689 fxch st(1) */
        /* 48d68b mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 48d68d mov ecx, dword ptr [eax + 0x24] */
        ecx = rd32((gp(g, eax) + 0x24));
        /* 48d690 add eax, 0x24 */
        const uint32_t t334 = (uint32_t)(eax + 0x24u);
        eax = t334;
        /* 48d693 mov dword ptr [0x19471c0], ecx */
        wr32(g + (uint32_t)(0x19471c0u), ecx);
        /* 48d699 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 48d69c mov dword ptr [0x19471c4], edx */
        wr32(g + (uint32_t)(0x19471c4u), edx);
        /* 48d6a2 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 48d6a5 mov dword ptr [0x19471c8], eax */
        wr32(g + (uint32_t)(0x19471c8u), eax);
        /* 48d6aa mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 48d6ac mov ecx, dword ptr [eax + 0x30] */
        ecx = rd32((gp(g, eax) + 0x30));
        /* 48d6af add eax, 0x30 */
        const uint32_t t335 = (uint32_t)(eax + 0x30u);
        eax = t335;
        /* 48d6b2 mov dword ptr [0x19471cc], ecx */
        wr32(g + (uint32_t)(0x19471ccu), ecx);
        /* 48d6b8 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 48d6bb mov dword ptr [0x19471d0], edx */
        wr32(g + (uint32_t)(0x19471d0u), edx);
        /* 48d6c1 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 48d6c4 fstp dword ptr [0x19471b4] */
        stf(g + (uint32_t)(0x19471b4u), (float)t333);
        /* 48d6ca fld dword ptr [0x19471c0] */
        const double t336 = (double)ldf(g + (uint32_t)(0x19471c0u));
        /* 48d6d0 mov edx, dword ptr [0x1a557fc] */
        edx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 48d6d6 fadd st, st(1) */
        const double t337 = R(t336 + t332);
        /* 48d6d8 mov dword ptr [0x19471d4], eax */
        wr32(g + (uint32_t)(0x19471d4u), eax);
        /* 48d6dd lea eax, [edx - 0x30] */
        eax = (uint32_t)(edx + 0xffffffd0u);
        /* 48d6e0 mov ecx, 0xc */
        ecx = 0xcu;
        /* 48d6e5 fstp dword ptr [0x19471c0] */
        stf(g + (uint32_t)(0x19471c0u), (float)t337);
        /* 48d6eb mov esi, edx */
        esi = edx;
        /* 48d6ed fld dword ptr [0x19471cc] */
        const double t338 = (double)ldf(g + (uint32_t)(0x19471ccu));
        /* 48d6f3 mov edi, 0x194a1d8 */
        edi = 0x194a1d8u;
        /* 48d6f8 fadd st, st(1) */
        const double t339 = R(t338 + t332);
        /* 48d6fa fstp dword ptr [0x19471cc] */
        stf(g + (uint32_t)(0x19471ccu), (float)t339);
        /* 48d700 fld dword ptr [esp + 0x28] */
        const double t340 = (double)ldf((gp(g, esp) + 0x28));
        /* 48d704 fld st(0) */
        /* 48d706 fadd dword ptr [0x19471b8] */
        const double t341 = R(t340 + (double)ldf(g + (uint32_t)(0x19471b8u)));
        /* 48d70c fstp dword ptr [0x19471b8] */
        stf(g + (uint32_t)(0x19471b8u), (float)t341);
        /* 48d712 fld st(0) */
        /* 48d714 fadd dword ptr [0x19471c4] */
        const double t342 = R(t340 + (double)ldf(g + (uint32_t)(0x19471c4u)));
        /* 48d71a fstp dword ptr [0x19471c4] */
        stf(g + (uint32_t)(0x19471c4u), (float)t342);
        /* 48d720 fld st(0) */
        /* 48d722 fadd dword ptr [0x19471d0] */
        const double t343 = R(t340 + (double)ldf(g + (uint32_t)(0x19471d0u)));
        /* 48d728 fstp dword ptr [0x19471d0] */
        stf(g + (uint32_t)(0x19471d0u), (float)t343);
        /* 48d72e fld dword ptr [0x19471bc] */
        const double t344 = (double)ldf(g + (uint32_t)(0x19471bcu));
        /* 48d734 fld dword ptr [esp + 0x2c] */
        const double t345 = (double)ldf((gp(g, esp) + 0x2c));
        /* 48d738 fld st(0) */
        /* 48d73a faddp st(2), st */
        const double t346 = R(t344 + t345);
        /* 48d73c fxch st(1) */
        /* 48d73e fstp dword ptr [0x19471bc] */
        stf(g + (uint32_t)(0x19471bcu), (float)t346);
        /* 48d744 fld dword ptr [0x19471c8] */
        const double t347 = (double)ldf(g + (uint32_t)(0x19471c8u));
        /* 48d74a fadd st, st(1) */
        const double t348 = R(t347 + t345);
        /* 48d74c fstp dword ptr [0x19471c8] */
        stf(g + (uint32_t)(0x19471c8u), (float)t348);
        /* 48d752 fld dword ptr [0x19471d4] */
        const double t349 = (double)ldf(g + (uint32_t)(0x19471d4u));
        /* 48d758 fadd st, st(1) */
        const double t350 = R(t349 + t345);
        /* 48d75a fstp dword ptr [0x19471d4] */
        stf(g + (uint32_t)(0x19471d4u), (float)t350);
        /* 48d760 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 48d762 cmp eax, dword ptr [0x267053c] */
        const uint32_t t351 = eax;
        const uint32_t t352 = rd32(g + (uint32_t)(0x267053cu));
        /* 48d768 jb 0x48d772 */
        if (t351 < t352) {
        { const double n0_ = t345; const double n1_ = t340; const double n2_ = t332; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = (uint32_t)t351 == (uint32_t)t352; fl_s = ((int32_t)(uint32_t)(t351 - t352) < 0);
        goto L_48d772;
        }
        { const double n0_ = t345; const double n1_ = t340; const double n2_ = t332; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = (uint32_t)t351 == (uint32_t)t352; fl_s = ((int32_t)(uint32_t)(t351 - t352) < 0);
        goto L_48d76a;
        L_48d55b: COVX(0x48d55b);
        /* 48d55b fstp st(0) */
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48d55d;
        L_48d506: COVX(0x48d506);
        /* 48d506 fld dword ptr [edx + 0x4] */
        const double t353 = (double)ldf((gp(g, edx) + 0x4));
        /* 48d509 fsub st, st(3) */
        const double t354 = R(t353 - x[2]);
        /* 48d50b fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t354);
        /* 48d50f fld dword ptr [esp + 0xc] */
        const double t355 = (double)ldf((gp(g, esp) + 0xc));
        /* 48d513 fmul st(0), st */
        const double t356 = R(t355 * t355);
        /* 48d515 faddp st(1), st */
        const double t357 = R(x[0] + t356);
        /* 48d517 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t357);
        /* 48d51b fld dword ptr [esp + 0xc] */
        const double t358 = (double)ldf((gp(g, esp) + 0xc));
        /* 48d51f fcom st(4) */
        const unsigned t359 = cmpcc(t358, x[4]);
        /* 48d521 fnstsw ax */
        ax_sw = swbase | t359 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d523 test ah, 0x1 */
        /* 48d526 je 0x48d55b */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        { const double n0_ = t358; x[0] = n0_; }
        goto L_48d55b;
        }
        { const double n0_ = t358; x[0] = n0_; }
        goto L_48d528;
        L_48d7ad: COVX(0x48d7ad);
        /* 48d7ad fxch st(2) */
        { const double n0_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[2] = n2_; }
        goto L_48d7af;
        L_48d772: COVX(0x48d772);
        /* 48d772 lea esi, [edx + 0x30] */
        esi = (uint32_t)(edx + 0x30u);
        /* 48d775 cmp esi, dword ptr [0x2670588] */
        const uint32_t t360 = esi;
        const uint32_t t361 = rd32(g + (uint32_t)(0x2670588u));
        /* 48d77b ja 0x48d8d3 */
        if (t360 > t361) {
        fl_z = (uint32_t)t360 == (uint32_t)t361; fl_s = ((int32_t)(uint32_t)(t360 - t361) < 0);
        goto L_48d8d3;
        }
        fl_z = (uint32_t)t360 == (uint32_t)t361; fl_s = ((int32_t)(uint32_t)(t360 - t361) < 0);
        goto L_48d781;
        L_48d76a: COVX(0x48d76a);
        /* 48d76a mov edx, eax */
        edx = eax;
        /* 48d76c mov dword ptr [0x1a557fc], edx */
        wr32(g + (uint32_t)(0x1a557fcu), edx);
        goto L_48d772;
        L_48d55d: COVX(0x48d55d);
        /* 48d55d inc ecx */
        const uint32_t t362 = (uint32_t)(ecx + 1u);
        ecx = t362;
        /* 48d55e add edx, 0xc */
        const uint32_t t363 = (uint32_t)(edx + 0xcu);
        edx = t363;
        /* 48d561 cmp ecx, 0x3 */
        const uint32_t t364 = ecx;
        const uint32_t t365 = 0x3u;
        /* 48d564 jl 0x48d4e4 */
        if ((int32_t)t364 < (int32_t)t365) {
        fl_z = (uint32_t)t364 == (uint32_t)t365; fl_s = ((int32_t)(uint32_t)(t364 - t365) < 0);
        goto L_48d4e4;
        }
        fl_z = (uint32_t)t364 == (uint32_t)t365; fl_s = ((int32_t)(uint32_t)(t364 - t365) < 0);
        goto L_48d56a;
        L_48d528: COVX(0x48d528);
        /* 48d528 fld dword ptr [edx] */
        const double t366 = (double)ldf(gp(g, edx));
        /* 48d52a fsub st, st(2) */
        const double t367 = R(t366 - x[1]);
        /* 48d52c fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t367);
        /* 48d530 fld dword ptr [esp + 0xc] */
        const double t368 = (double)ldf((gp(g, esp) + 0xc));
        /* 48d534 fmul st(0), st */
        const double t369 = R(t368 * t368);
        /* 48d536 faddp st(1), st */
        const double t370 = R(x[0] + t369);
        /* 48d538 fstp dword ptr [esp + 0xc] */
        stf((gp(g, esp) + 0xc), (float)t370);
        /* 48d53c fld dword ptr [esp + 0xc] */
        const double t371 = (double)ldf((gp(g, esp) + 0xc));
        /* 48d540 fcomp st(4) */
        const unsigned t372 = cmpcc(t371, x[4]);
        /* 48d542 fnstsw ax */
        ax_sw = swbase | t372 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d544 test ah, 0x1 */
        /* 48d547 je 0x48d55d */
        if (((ax_sw >> 8) & 0x1u) == 0) {
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48d55d;
        }
        { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48d549;
        L_48d7af: COVX(0x48d7af);
        /* 48d7af mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 48d7b1 fld dword ptr [esp + 0x64] */
        const double t373 = (double)ldf((gp(g, esp) + 0x64));
        /* 48d7b5 mov ecx, dword ptr [eax + 0x18] */
        ecx = rd32((gp(g, eax) + 0x18));
        /* 48d7b8 fst dword ptr [esp + 0xf0] */
        stf((gp(g, esp) + 0xf0), (float)t373);
        /* 48d7bf mov dword ptr [edi - 0xc], ecx */
        wr32((gp(g, edi) - 0xc), ecx);
        /* 48d7c2 fld dword ptr [esp + 0x44] */
        const double t374 = (double)ldf((gp(g, esp) + 0x44));
        /* 48d7c6 mov edx, dword ptr [eax + 0x1c] */
        edx = rd32((gp(g, eax) + 0x1c));
        /* 48d7c9 fadd st, st(1) */
        const double t375 = R(t374 + t373);
        /* 48d7cb add eax, 0x18 */
        const uint32_t t376 = (uint32_t)(eax + 0x18u);
        eax = t376;
        /* 48d7ce mov dword ptr [edi - 0x8], edx */
        wr32((gp(g, edi) - 0x8), edx);
        /* 48d7d1 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 48d7d4 fstp dword ptr [esp + 0xf4] */
        stf((gp(g, esp) + 0xf4), (float)t375);
        /* 48d7db mov dword ptr [edi - 0x4], eax */
        wr32((gp(g, edi) - 0x4), eax);
        /* 48d7de mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 48d7e0 mov ecx, dword ptr [eax + 0x24] */
        ecx = rd32((gp(g, eax) + 0x24));
        /* 48d7e3 add eax, 0x24 */
        const uint32_t t377 = (uint32_t)(eax + 0x24u);
        eax = t377;
        /* 48d7e6 mov dword ptr [edi], ecx */
        wr32(gp(g, edi), ecx);
        /* 48d7e8 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 48d7eb mov esi, dword ptr [esp + 0x2c] */
        esi = rd32((gp(g, esp) + 0x2c));
        /* 48d7ef mov dword ptr [edi + 0x4], edx */
        wr32((gp(g, edi) + 0x4), edx);
        /* 48d7f2 mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 48d7f5 mov dword ptr [edi + 0x8], eax */
        wr32((gp(g, edi) + 0x8), eax);
        /* 48d7f8 mov eax, dword ptr [ebx] */
        eax = rd32(gp(g, ebx));
        /* 48d7fa mov ecx, dword ptr [eax + 0x30] */
        ecx = rd32((gp(g, eax) + 0x30));
        /* 48d7fd add eax, 0x30 */
        const uint32_t t378 = (uint32_t)(eax + 0x30u);
        eax = t378;
        /* 48d800 mov dword ptr [edi + 0xc], ecx */
        wr32((gp(g, edi) + 0xc), ecx);
        /* 48d803 mov edx, dword ptr [eax + 0x4] */
        edx = rd32((gp(g, eax) + 0x4));
        /* 48d806 mov ecx, dword ptr [esp + 0x24] */
        ecx = rd32((gp(g, esp) + 0x24));
        /* 48d80a mov dword ptr [edi + 0x10], edx */
        wr32((gp(g, edi) + 0x10), edx);
        /* 48d80d mov eax, dword ptr [eax + 0x8] */
        eax = rd32((gp(g, eax) + 0x8));
        /* 48d810 mov edx, dword ptr [esp + 0x28] */
        edx = rd32((gp(g, esp) + 0x28));
        /* 48d814 mov dword ptr [edi + 0x14], eax */
        wr32((gp(g, edi) + 0x14), eax);
        /* 48d817 add edi, 0x24 */
        const uint32_t t379 = (uint32_t)(edi + 0x24u);
        edi = t379;
        /* 48d81a mov dword ptr [esp + 0x5c], edi */
        wr32((gp(g, esp) + 0x5c), edi);
        /* 48d81e xor edi, edi */
        edi = 0u;
        /* 48d820 mov dword ptr [esp + 0xa8], ecx */
        wr32((gp(g, esp) + 0xa8), ecx);
        /* 48d827 mov dword ptr [esp + 0xac], edx */
        wr32((gp(g, esp) + 0xac), edx);
        /* 48d82e mov dword ptr [esp + 0xb0], esi */
        wr32((gp(g, esp) + 0xb0), esi);
        /* 48d835 cmp dword ptr [esp + 0x1c], edi */
        const uint32_t t380 = rd32((gp(g, esp) + 0x1c));
        const uint32_t t381 = edi;
        /* 48d839 je 0x48d8fd */
        if (t380 == t381) {
        { const double n0_ = t373; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = (uint32_t)t380 == (uint32_t)t381; fl_s = ((int32_t)(uint32_t)(t380 - t381) < 0);
        goto L_48d8fd;
        }
        { const double n0_ = t373; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        fl_z = (uint32_t)t380 == (uint32_t)t381; fl_s = ((int32_t)(uint32_t)(t380 - t381) < 0);
        goto L_48d83f;
        L_48d8d3: COVX(0x48d8d3);
        /* 48d8d3 mov edi, dword ptr [esp + 0x5c] */
        edi = rd32((gp(g, esp) + 0x5c));
        /* 48d8d7 jmp 0x48d7af */
        goto L_48d7af;
        L_48d781: COVX(0x48d781);
        /* 48d781 push 0x30 */
        const uint32_t t382 = 0x30u;
        esp -= 4; wr32(gp(g, esp), t382);
        /* 48d783 fstp st(1) */
        /* 48d785 push 0x194a1d8 */
        const uint32_t t383 = 0x194a1d8u;
        esp -= 4; wr32(gp(g, esp), t383);
        /* 48d78a fstp st(0) */
        /* 48d78c push esi */
        const uint32_t t384 = esi;
        esp -= 4; wr32(gp(g, esp), t384);
        /* 48d78d fstp st(0) */
        /* 48d78f call 0x7a62f0 */
        CALL(sub_7a62f0, 0x7a62f0u, 0x48d794u, 0, 0);
        /* 48d794 fld dword ptr [esp + 0x38] */
        const double t385 = (double)ldf((gp(g, esp) + 0x38));
        /* 48d798 fld dword ptr [esp + 0x34] */
        const double t386 = (double)ldf((gp(g, esp) + 0x34));
        /* 48d79c mov edi, dword ptr [esp + 0x68] */
        edi = rd32((gp(g, esp) + 0x68));
        /* 48d7a0 fld dword ptr [esp + 0x30] */
        const double t387 = (double)ldf((gp(g, esp) + 0x30));
        /* 48d7a4 add esp, 0xc */
        const uint32_t t388 = (uint32_t)(esp + 0xcu);
        esp = t388;
        /* 48d7a7 mov dword ptr [0x1a557fc], esi */
        wr32(g + (uint32_t)(0x1a557fcu), esi);
        { const double n0_ = t387; const double n1_ = t386; const double n2_ = t385; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
        fl_z = t388 == 0; fl_s = ((int32_t)t388 < 0);
        goto L_48d7ad;
        L_48d56a: COVX(0x48d56a);
        /* 48d56a fstp st(3) */
        /* 48d56c fstp st(2) */
        /* 48d56e fld qword ptr [0x906318] */
        const double t389 = ldd(g + (uint32_t)(0x906318u));
        /* 48d574 fld dword ptr [0x194a20c] */
        const double t390 = (double)ldf(g + (uint32_t)(0x194a20cu));
        /* 48d57a fld dword ptr [0x194a214] */
        const double t391 = (double)ldf(g + (uint32_t)(0x194a214u));
        /* 48d580 jmp 0x48d87b */
        { const double n0_ = t391; const double n1_ = t390; const double n2_ = t389; const double n3_ = x[2]; const double n4_ = x[1]; const double n5_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d87b;
        L_48d549: COVX(0x48d549);
        /* 48d549 fstp st(3) */
        /* 48d54b fstp st(2) */
        /* 48d54d fstp st(2) */
        /* 48d54f jmp 0x48d648 */
        { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
        goto L_48d648;
        L_48d8fd: COVX(0x48d8fd);
        /* 48d8fd fstp st(2) */
        /* 48d8ff fstp st(0) */
        /* 48d901 fstp st(1) */
        /* 48d903 fstp st(0) */
        /* 48d905 fld dword ptr [0x8af004] */
        const double t392 = (double)ldf(g + (uint32_t)(0x8af004u));
        { const double n0_ = t392; x[0] = n0_; }
        goto L_48d90b;
        L_48d83f: COVX(0x48d83f);
        /* 48d83f fld dword ptr [0x8af004] */
        const double t393 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48d845 fcom st(1) */
        const unsigned t394 = cmpcc(t393, x[0]);
        /* 48d847 fnstsw ax */
        ax_sw = swbase | t394 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d849 fstp st(1) */
        /* 48d84b test ah, 0x41 */
        /* 48d84e jp 0x48d8dc */
        if (!par8(((ax_sw >> 8) & 0x41u))) {
        { const double n0_ = t393; x[0] = n0_; }
        goto L_48d8dc;
        }
        { const double n0_ = t393; x[0] = n0_; }
        goto L_48d854;
        L_48d90b: COVX(0x48d90b);
        /* 48d90b mov dword ptr [esp + 0xbc], esi */
        wr32((gp(g, esp) + 0xbc), esi);
        /* 48d912 mov dword ptr [esp + 0xb8], edx */
        wr32((gp(g, esp) + 0xb8), edx);
        /* 48d919 mov dword ptr [esp + 0xb4], ecx */
        wr32((gp(g, esp) + 0xb4), ecx);
        goto L_48d920;
        L_48d8dc: COVX(0x48d8dc);
        /* 48d8dc fxch st(3) */
        /* 48d8de fchs  */
        const double t395 = -x[3];
        /* 48d8e0 fstp dword ptr [esp + 0xb4] */
        stf((gp(g, esp) + 0xb4), (float)t395);
        /* 48d8e7 fxch st(1) */
        /* 48d8e9 fchs  */
        const double t396 = -x[2];
        /* 48d8eb fstp dword ptr [esp + 0xb8] */
        stf((gp(g, esp) + 0xb8), (float)t396);
        /* 48d8f2 fchs  */
        const double t397 = -x[1];
        /* 48d8f4 fstp dword ptr [esp + 0xbc] */
        stf((gp(g, esp) + 0xbc), (float)t397);
        /* 48d8fb jmp 0x48d920 */
        goto L_48d920;
        L_48d854: COVX(0x48d854);
        /* 48d854 fstp st(2) */
        /* 48d856 fstp st(0) */
        /* 48d858 fstp st(1) */
        /* 48d85a jmp 0x48d90b */
        goto L_48d90b;
        L_48d920: COVX(0x48d920);
        /* 48d920 fld dword ptr [esp + 0xbc] */
        const double t398 = (double)ldf((gp(g, esp) + 0xbc));
        /* 48d927 fcom qword ptr [0x905768] */
        const unsigned t399 = cmpcc(t398, ldd(g + (uint32_t)(0x905768u)));
        /* 48d92d fnstsw ax */
        ax_sw = swbase | t399 | (((top0 - 2u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d92f test ah, 0x41 */
        /* 48d932 je 0x48da2f */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = t398; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_48da2f;
        }
        { const double n0_ = t398; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
        goto L_48d938;
        L_48da2f: COVX(0x48da2f);
        /* 48da2f mov dword ptr [esp + 0xa0], 0x4000 */
        wr32((gp(g, esp) + 0xa0), 0x4000u);
        goto L_48da3a;
        L_48d938: COVX(0x48d938);
        /* 48d938 fld dword ptr [esp + 0xb4] */
        const double t400 = (double)ldf((gp(g, esp) + 0xb4));
        /* 48d93f fld st(0) */
        /* 48d941 fabs  */
        const double t401 = __builtin_fabs(t400);
        /* 48d943 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t401);
        /* 48d947 fld dword ptr [0x15f706c] */
        const double t402 = (double)ldf(g + (uint32_t)(0x15f706cu));
        /* 48d94d fld dword ptr [esp + 0x1c] */
        const double t403 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48d951 fcom st(1) */
        const unsigned t404 = cmpcc(t403, t402);
        /* 48d953 fnstsw ax */
        ax_sw = swbase | t404 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d955 fld dword ptr [esp + 0xb8] */
        const double t405 = (double)ldf((gp(g, esp) + 0xb8));
        /* 48d95c test ah, 0x5 */
        /* 48d95f jp 0x48d987 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = t405; const double n1_ = t403; const double n2_ = t402; const double n3_ = t400; const double n4_ = x[0]; const double n5_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d987;
        }
        { const double n0_ = t405; const double n1_ = t403; const double n2_ = t402; const double n3_ = t400; const double n4_ = x[0]; const double n5_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
        goto L_48d961;
        L_48da3a: COVX(0x48da3a);
        /* 48da3a fstp st(0) */
        /* 48da3c mov dword ptr [esp + 0xa4], edi */
        wr32((gp(g, esp) + 0xa4), edi);
        /* 48da43 fstp st(0) */
        goto L_48da45;
        L_48d987: COVX(0x48d987);
        /* 48d987 fxch st(4) */
        /* 48d989 fcom qword ptr [0x905760] */
        const unsigned t406 = cmpcc(x[4], ldd(g + (uint32_t)(0x905760u)));
        /* 48d98f fnstsw ax */
        ax_sw = swbase | t406 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d991 test ah, 0x5 */
        /* 48d994 jnp 0x48da12 */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[4] = n4_; }
        goto L_48da12;
        }
        { const double n0_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[4] = n4_; }
        goto L_48d996;
        L_48d961: COVX(0x48d961);
        /* 48d961 fld st(0) */
        /* 48d963 fabs  */
        const double t407 = __builtin_fabs(x[0]);
        /* 48d965 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t407);
        /* 48d969 fld dword ptr [esp + 0x1c] */
        const double t408 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48d96d fcomp st(3) */
        const unsigned t409 = cmpcc(t408, x[2]);
        /* 48d96f fnstsw ax */
        ax_sw = swbase | t409 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d971 test ah, 0x5 */
        /* 48d974 jp 0x48d987 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_48d987;
        }
        goto L_48d976;
        L_48da45: COVX(0x48da45);
        /* 48da45 mov ecx, dword ptr [0x1a557fc] */
        ecx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 48da4b push ecx */
        const uint32_t t410 = ecx;
        esp -= 4; wr32(gp(g, esp), t410);
        /* 48da4c call 0x427040 */
        CALL(sub_427040, 0x427040u, 0x48da51u, 0, 0);
        /* 48da51 fld dword ptr [esp + 0x64] */
        const double t411 = (double)ldf((gp(g, esp) + 0x64));
        /* 48da55 fstp dword ptr [esp + 0x94] */
        stf((gp(g, esp) + 0x94), (float)t411);
        /* 48da5c add esp, 0x4 */
        const uint32_t t412 = (uint32_t)(esp + 0x4u);
        esp = t412;
        /* 48da5f fld dword ptr [0x8af004] */
        const double t413 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48da65 lea edx, [esp + 0xc0] */
        edx = (uint32_t)(esp + 0xc0u);
        /* 48da6c fstp dword ptr [esp + 0x94] */
        stf((gp(g, esp) + 0x94), (float)t413);
        /* 48da73 lea ecx, [esp + 0x90] */
        ecx = (uint32_t)(esp + 0x90u);
        /* 48da7a fld dword ptr [esp + 0x68] */
        const double t414 = (double)ldf((gp(g, esp) + 0x68));
        /* 48da7e fstp dword ptr [esp + 0x98] */
        stf((gp(g, esp) + 0x98), (float)t414);
        /* 48da85 call 0x426d50 */
        CALL(sub_426d50, 0x426d50u, 0x48da8au, 0, 0);
        /* 48da8a mov esi, dword ptr [ebx] */
        esi = rd32(gp(g, ebx));
        /* 48da8c fld dword ptr [esp + 0xc0] */
        const double t415 = (double)ldf((gp(g, esp) + 0xc0));
        /* 48da93 fadd dword ptr [esi + 0x18] */
        const double t416 = R(t415 + (double)ldf((gp(g, esi) + 0x18)));
        /* 48da96 lea edx, [esp + 0xcc] */
        edx = (uint32_t)(esp + 0xccu);
        /* 48da9d fstp dword ptr [esp + 0xc0] */
        stf((gp(g, esp) + 0xc0), (float)t416);
        /* 48daa4 fld dword ptr [esi + 0x1c] */
        const double t417 = (double)ldf((gp(g, esi) + 0x1c));
        /* 48daa7 fadd dword ptr [esp + 0xc4] */
        const double t418 = R(t417 + (double)ldf((gp(g, esp) + 0xc4)));
        /* 48daae fstp dword ptr [esp + 0xc4] */
        stf((gp(g, esp) + 0xc4), (float)t418);
        /* 48dab5 fld dword ptr [esp + 0xc8] */
        const double t419 = (double)ldf((gp(g, esp) + 0xc8));
        /* 48dabc fadd dword ptr [esi + 0x20] */
        const double t420 = R(t419 + (double)ldf((gp(g, esi) + 0x20)));
        /* 48dabf fstp dword ptr [esp + 0xc8] */
        stf((gp(g, esp) + 0xc8), (float)t420);
        /* 48dac6 fld dword ptr [esp + 0x18] */
        const double t421 = (double)ldf((gp(g, esp) + 0x18));
        /* 48daca fstp dword ptr [esp + 0x94] */
        stf((gp(g, esp) + 0x94), (float)t421);
        /* 48dad1 call 0x426d50 */
        CALL(sub_426d50, 0x426d50u, 0x48dad6u, 0, 0);
        /* 48dad6 fld dword ptr [esp + 0xcc] */
        const double t422 = (double)ldf((gp(g, esp) + 0xcc));
        /* 48dadd mov ecx, dword ptr [esp + 0x40] */
        ecx = rd32((gp(g, esp) + 0x40));
        /* 48dae1 fadd dword ptr [esi + 0x18] */
        const double t423 = R(t422 + (double)ldf((gp(g, esi) + 0x18)));
        /* 48dae4 mov edx, dword ptr [esp + 0x44] */
        edx = rd32((gp(g, esp) + 0x44));
        /* 48dae8 mov eax, dword ptr [esp + 0x48] */
        eax = rd32((gp(g, esp) + 0x48));
        /* 48daec mov dword ptr [esp + 0x6c], ecx */
        wr32((gp(g, esp) + 0x6c), ecx);
        /* 48daf0 fstp dword ptr [esp + 0xcc] */
        stf((gp(g, esp) + 0xcc), (float)t423);
        /* 48daf7 mov dword ptr [esp + 0x70], edx */
        wr32((gp(g, esp) + 0x70), edx);
        /* 48dafb fld dword ptr [esi + 0x1c] */
        const double t424 = (double)ldf((gp(g, esi) + 0x1c));
        /* 48dafe mov dword ptr [esp + 0x74], eax */
        wr32((gp(g, esp) + 0x74), eax);
        /* 48db02 fadd dword ptr [esp + 0xd0] */
        const double t425 = R(t424 + (double)ldf((gp(g, esp) + 0xd0)));
        /* 48db09 lea edx, [esp + 0xd8] */
        edx = (uint32_t)(esp + 0xd8u);
        /* 48db10 lea ecx, [esp + 0x6c] */
        ecx = (uint32_t)(esp + 0x6cu);
        /* 48db14 fstp dword ptr [esp + 0xd0] */
        stf((gp(g, esp) + 0xd0), (float)t425);
        /* 48db1b fld dword ptr [esp + 0xd4] */
        const double t426 = (double)ldf((gp(g, esp) + 0xd4));
        /* 48db22 fadd dword ptr [esi + 0x20] */
        const double t427 = R(t426 + (double)ldf((gp(g, esi) + 0x20)));
        /* 48db25 fstp dword ptr [esp + 0xd4] */
        stf((gp(g, esp) + 0xd4), (float)t427);
        /* 48db2c fld dword ptr [esp + 0x40] */
        const double t428 = (double)ldf((gp(g, esp) + 0x40));
        /* 48db30 fstp dword ptr [esp + 0x6c] */
        stf((gp(g, esp) + 0x6c), (float)t428);
        /* 48db34 fld dword ptr [0x8af004] */
        const double t429 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48db3a fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t429);
        /* 48db3e fld dword ptr [esp + 0x48] */
        const double t430 = (double)ldf((gp(g, esp) + 0x48));
        /* 48db42 fstp dword ptr [esp + 0x74] */
        stf((gp(g, esp) + 0x74), (float)t430);
        /* 48db46 call 0x426d50 */
        CALL(sub_426d50, 0x426d50u, 0x48db4bu, 0, 0);
        /* 48db4b fld dword ptr [0x8af004] */
        const double t431 = (double)ldf(g + (uint32_t)(0x8af004u));
        /* 48db51 lea edx, [esp + 0xe4] */
        edx = (uint32_t)(esp + 0xe4u);
        /* 48db58 fst dword ptr [esp + 0x6c] */
        stf((gp(g, esp) + 0x6c), (float)t431);
        /* 48db5c fld dword ptr [esp + 0x44] */
        const double t432 = (double)ldf((gp(g, esp) + 0x44));
        /* 48db60 fstp dword ptr [esp + 0x70] */
        stf((gp(g, esp) + 0x70), (float)t432);
        /* 48db64 fstp dword ptr [esp + 0x74] */
        stf((gp(g, esp) + 0x74), (float)t431);
        /* 48db68 call 0x426d50 */
        CALL(sub_426d50, 0x426d50u, 0x48db6du, 0, 0);
        /* 48db6d mov edi, dword ptr [esp + 0x30] */
        edi = rd32((gp(g, esp) + 0x30));
        /* 48db71 mov eax, dword ptr [esp + 0x30] */
        eax = rd32((gp(g, esp) + 0x30));
        /* 48db75 add edi, -0x40 */
        const uint32_t t433 = (uint32_t)(edi + 0xffffffc0u);
        edi = t433;
        /* 48db78 mov ecx, 0x10 */
        ecx = 0x10u;
        /* 48db7d rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 48db7f mov edi, eax */
        edi = eax;
        /* 48db81 add eax, 0x9c */
        const uint32_t t434 = (uint32_t)(eax + 0x9cu);
        eax = t434;
        /* 48db86 mov dword ptr [esp + 0x30], eax */
        wr32((gp(g, esp) + 0x30), eax);
        /* 48db8a mov eax, dword ptr [0x19471b0] */
        eax = rd32(g + (uint32_t)(0x19471b0u));
        /* 48db8f inc eax */
        const uint32_t t435 = (uint32_t)(eax + 1u);
        eax = t435;
        /* 48db90 mov ecx, 0x16 */
        ecx = 0x16u;
        /* 48db95 lea esi, [esp + 0xa0] */
        esi = (uint32_t)(esp + 0xa0u);
        /* 48db9c rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 48db9e mov dword ptr [0x19471b0], eax */
        wr32(g + (uint32_t)(0x19471b0u), eax);
        /* 48dba3 cmp eax, 0x80 */
        const uint32_t t436 = eax;
        const uint32_t t437 = 0x80u;
        /* 48dba8 je 0x48dbd4 */
        if (t436 == t437) {
        fl_z = (uint32_t)t436 == (uint32_t)t437; fl_s = ((int32_t)(uint32_t)(t436 - t437) < 0);
        goto L_48dbd4;
        }
        fl_z = (uint32_t)t436 == (uint32_t)t437; fl_s = ((int32_t)(uint32_t)(t436 - t437) < 0);
        goto L_48dbaa;
        L_48da12: COVX(0x48da12);
        /* 48da12 fstp st(2) */
        /* 48da14 fstp st(3) */
        /* 48da16 fstp st(1) */
        /* 48da18 fstp st(1) */
        { const double n1_ = x[5]; x[1] = n1_; }
        goto L_48da1a;
        L_48d996: COVX(0x48d996);
        /* 48d996 fxch st(1) */
        /* 48d998 fcomp st(2) */
        const unsigned t438 = cmpcc(x[1], x[2]);
        /* 48d99a fnstsw ax */
        ax_sw = swbase | t438 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d99c test ah, 0x5 */
        /* 48d99f jp 0x48d9c5 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48d9c5;
        }
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
        goto L_48d9a1;
        L_48d976: COVX(0x48d976);
        /* 48d976 fxch st(4) */
        /* 48d978 fcom st(5) */
        const unsigned t439 = cmpcc(x[4], x[5]);
        /* 48d97a fnstsw ax */
        ax_sw = swbase | t439 | (((top0 - 6u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d97c test ah, 0x41 */
        /* 48d97f je 0x48da27 */
        if (((ax_sw >> 8) & 0x41u) == 0) {
        { const double n0_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[4] = n4_; }
        goto L_48da27;
        }
        { const double n0_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[4] = n4_; }
        goto L_48d985;
        L_48dbaa: COVX(0x48dbaa);
        /* 48dbaa mov edi, dword ptr [esp + 0x5c] */
        edi = rd32((gp(g, esp) + 0x5c));
        /* 48dbae jmp 0x48dbbc */
        goto L_48dbbc;
        L_48da1a: COVX(0x48da1a);
        /* 48da1a mov dword ptr [esp + 0xa0], 0xc000 */
        wr32((gp(g, esp) + 0xa0), 0xc000u);
        /* 48da25 jmp 0x48da3a */
        goto L_48da3a;
        L_48d9c5: COVX(0x48d9c5);
        /* 48d9c5 fstp st(1) */
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48d9c7;
        L_48d9a1: COVX(0x48d9a1);
        /* 48d9a1 fld st(3) */
        /* 48d9a3 fabs  */
        const double t440 = __builtin_fabs(x[3]);
        /* 48d9a5 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)t440);
        /* 48d9a9 fld dword ptr [esp + 0x1c] */
        const double t441 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48d9ad fcomp st(2) */
        const unsigned t442 = cmpcc(t441, x[1]);
        /* 48d9af fnstsw ax */
        ax_sw = swbase | t442 | (((top0 - 5u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d9b1 fstp st(1) */
        /* 48d9b3 test ah, 0x5 */
        /* 48d9b6 jp 0x48d9c7 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48d9c7;
        }
        { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
        goto L_48d9b8;
        L_48da27: COVX(0x48da27);
        /* 48da27 fstp st(2) */
        /* 48da29 fstp st(3) */
        /* 48da2b fstp st(1) */
        /* 48da2d fstp st(1) */
        { const double n1_ = x[5]; x[1] = n1_; }
        goto L_48da2f;
        L_48d985: COVX(0x48d985);
        /* 48d985 fxch st(4) */
        { const double n0_ = x[4]; const double n4_ = x[0]; x[0] = n0_; x[4] = n4_; }
        goto L_48d987;
        L_48d9c7: COVX(0x48d9c7);
        /* 48d9c7 fstp st(0) */
        /* 48d9c9 fstp st(2) */
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48d9cb;
        L_48d9b8: COVX(0x48d9b8);
        /* 48d9b8 fcomp st(3) */
        const unsigned t443 = cmpcc(x[0], x[3]);
        /* 48d9ba fnstsw ax */
        ax_sw = swbase | t443 | (((top0 - 3u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 48d9bc fstp st(2) */
        /* 48d9be test ah, 0x5 */
        /* 48d9c1 jnp 0x48da1a */
        if (par8(((ax_sw >> 8) & 0x5u))) {
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48da1a;
        }
        { const double n0_ = x[2]; x[0] = n0_; }
        goto L_48d9c3;
        L_48d9cb: COVX(0x48d9cb);
        /* 48d9cb call 0x859b6a */
        CALL(sub_859b6a, 0x859b6au, 0x48d9d0u, 2, 1);
        /* 48d9d0 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 48d9d4 fld dword ptr [esp + 0x1c] */
        const double t444 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48d9d8 fmul qword ptr [0x905658] */
        const double t445 = R(t444 * ldd(g + (uint32_t)(0x905658u)));
        /* 48d9de call 0x8287c0 */
        { const double n0_ = t445; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x48d9e3u, 1, 0);
        /* 48d9e3 fld dword ptr [esp + 0xbc] */
        const double t446 = (double)ldf((gp(g, esp) + 0xbc));
        /* 48d9ea mov dword ptr [esp + 0xa4], eax */
        wr32((gp(g, esp) + 0xa4), eax);
        /* 48d9f1 call 0x86bc80 */
        { const double n0_ = t446; x[0] = n0_; }
        CALL(sub_86bc80, 0x86bc80u, 0x48d9f6u, 1, 1);
        /* 48d9f6 fstp dword ptr [esp + 0x1c] */
        stf((gp(g, esp) + 0x1c), (float)x[0]);
        /* 48d9fa fld dword ptr [esp + 0x1c] */
        const double t447 = (double)ldf((gp(g, esp) + 0x1c));
        /* 48d9fe fmul qword ptr [0x904db8] */
        const double t448 = R(t447 * ldd(g + (uint32_t)(0x904db8u)));
        /* 48da04 call 0x8287c0 */
        { const double n0_ = t448; x[0] = n0_; }
        CALL(sub_8287c0, 0x8287c0u, 0x48da09u, 1, 0);
        /* 48da09 mov dword ptr [esp + 0xa0], eax */
        wr32((gp(g, esp) + 0xa0), eax);
        /* 48da10 jmp 0x48da45 */
        goto L_48da45;
        L_48d9c3: COVX(0x48d9c3);
        /* 48d9c3 jmp 0x48d9cb */
        goto L_48d9cb;
    
out:
    X86C_EPILOGUE
}
#include "sa2v_r24x.h"         /* x87-twins: the r24x segment protocol for 0x48CE40 (x87w bit 8) */
static uint32_t sa2v_ce40_hint_id, sa2v_ce40_hint_obj;
#include "sa2v_x87w_48ce40.inc" /* generated by tools/x87w/gen48.py from body_48ce40 above */
#include "sa2v_collax.h"       /* coll_ax=2: the parity run (both rules on one input, compared) */
static __attribute__((noinline)) void *skip_48ce40(void *state, uint32_t pc, void *memory) {   /* land_skip bit 1: the body with the certain-miss skips (sa2v_landskip.h); apart, so the bit-off path is the original code */
    (void)pc;
    const uint32_t SELF = 0x48CE40U;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
#define CA_RUN() do { if (X87W_48ON()) X87W_48RUN(1); \
    else if (pc24(s)) { LEAN_DISPATCH(LEAN_G_LAND, body_48ce40(s, g, SELF, 2, 1), body_48ce40(s, g, SELF, 1, 1)); } else body_48ce40(s, g, SELF, 0, 1); } while (0)
    lq_ax_cur = sa2v_coll_ax == 1;
    LQ_WRAP(if (pc24(s)) body_48ce40(s, g, SELF, 1, 1); else body_48ce40(s, g, SELF, 0, 1));
    if (__builtin_expect(sa2v_coll_ax >= 2, 0)) {   /* parity (sa2v_collax.h): the axis rule first, then the land_skip=3 reference, compared */
        ca_rg r_[CA_NR]; ca_regions(s, g, r_); ca_calls++;
        memcpy(ca_s0, s, CA_SB); ca_save(g, r_, ca_g0);
        const uint32_t ax0_ = lq_ax_n; lq_ax_cur = 1; CA_RUN(); lq_ax_cur = 0; ca_axk += lq_ax_n - ax0_;
        memcpy(ca_s1, s, CA_SB); ca_save(g, r_, ca_g1);
        memcpy(s, ca_s0, CA_SB); ca_load(g, r_, ca_g0);
        CA_RUN();
        if (lq_ax_n != ax0_) {   /* only calls where the rule skipped something can differ */
            ca_cmp++; uint32_t m_ = 0, off_ = 0;
            for (uint32_t o_ = 0; o_ < CA_SB; o_++) if (!ca_state_skip(o_) && s[o_] != ca_s1[o_]) { m_ |= 1; off_ = o_; break; }
            static const uint32_t cl_[CA_NR] = {2, 4, 4, 4, 8, 16, 32, 64, 0};
            for (int i_ = 0; i_ < CA_NR; i_++) if (memcmp(g + r_[i_].a, ca_g1[i_], r_[i_].n)) {
                if (!cl_[i_]) { ca_dead++; continue; }
                if (!(m_ & ~1u)) for (uint32_t o_ = 0; o_ < r_[i_].n; o_++) if (g[r_[i_].a + o_] != ca_g1[i_][o_]) { if (!m_) off_ = r_[i_].a + o_; break; }
                m_ |= cl_[i_];
            }
            if (m_) { ca_bad++; for (int k_ = 0; k_ < 7; k_++) if (m_ & (1u << k_)) ca_cls[k_]++; if (ca_bad == 1) { ca_first_n = ca_calls; ca_first_m = m_; ca_first_off = off_; } }
#if !defined(__arm__)
            if ((ca_cmp & 511u) == 0 || (m_ && ca_bad <= 3)) { char b_[400]; sa2v_collax_line(b_, sizeof b_); printf("%s\n", b_); fflush(stdout); }
#endif
        }
    } else CA_RUN();
#undef CA_RUN
    NCOUNT(sa2v_native_ninja2_calls6[2]);
    CE40P_END();
    return memory;
}
#ifdef SA2V_WQ_CENSUS
#define sub_48ce40 wq_real_48ce40
#endif
void *sub_48ce40(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x48CE40U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    /* Wave 28/31: baf0 -> ce40 O(1) nonzero-object early-out + direct obj ptr hint */
    extern struct { uint32_t head, sc_gen, n_obj, id[64], obj[64]; } sa2v_baf0_snap __attribute__((weak));
    if (__builtin_expect(&sa2v_baf0_snap != NULL && sa2v_coll_ax < 2 && sa2v_ce40_memo < 2, 1)) {
        const uint32_t hnow = rd32(g + 0x1A5A400u);
        const uint32_t gnow = (&sa2v_sc_gen != NULL) ? sa2v_sc_gen : 0u;
        if (!hnow) {
            wr32(g + 0x19471B0u, 0u); wr32(s + N_EAX, 0u); wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
            NCOUNT(sa2v_native_ninja2_calls6[2]); CE40P_END(); return memory;
        }
        if (sa2v_baf0_snap.head == hnow && sa2v_baf0_snap.sc_gen == gnow) {
            const uint32_t qid = rd32(s + N_EAX);
            int hit = 0;
            for (uint32_t i = 0, n = sa2v_baf0_snap.n_obj; i < n; i++) {
                if (sa2v_baf0_snap.id[i] == qid) { hit = 1; sa2v_ce40_hint_id = qid; sa2v_ce40_hint_obj = sa2v_baf0_snap.obj[i]; break; }
            }
            if (!hit) {
                wr32(g + 0x19471B0u, 0u); wr32(s + N_EAX, 0u); wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
                NCOUNT(sa2v_native_ninja2_calls6[2]); CE40P_END(); return memory;
            }
        }
    }
    if (__builtin_expect(sa2v_land_skip & 1, 0)) { void *r_ = skip_48ce40(state, pc, memory); CE40P_END(); return r_; }
    LQ_WRAP(if (pc24(s)) body_48ce40(s, g, SELF, 1, 0); else body_48ce40(s, g, SELF, 0, 0));
    if (X87W_48ON()) X87W_48RUN(0);   /* x87w bit 8: fast clone + exact resume */
    else if (pc24(s)) { LEAN_DISPATCH(LEAN_G_LAND, body_48ce40(s, g, SELF, 2, 0), body_48ce40(s, g, SELF, 1, 0)); } else body_48ce40(s, g, SELF, 0, 0);
    NCOUNT(sa2v_native_ninja2_calls6[2]);
    CE40P_END();
    return memory;
}
#ifdef SA2V_WQ_CENSUS
#undef sub_48ce40
WQ_WRAPPER(48ce40, WQC_LAND_CE40)
#endif

/* guest 0x00492970, a display callback (cdecl (object); plain `ret`) with its two tail-jump targets 0x4941C0 and
 * 0x493E80 (reached only from here, so they are part of this native): saves the current matrix to 0x1DDA380 and
 * multiplies it in (0x427040); then, when the object's [+4Ch] model is set, replaces the argument with it and draws
 * (0x4941C0 when [0x1A5A3E4] != 0, else 0x493E80): the scene entries' visibility (0x4926D0), matrices (0x426E40,
 * rotations), material and draw-queue records ([0x1A5A3C4..D0]) and the draw calls 0x42A870/0x42B5A0/0x429710/
 * 0x495EB0/0x495FF0/0x496160/0x496310/0x42F770/0x420510. */
extern int sa2v_land_bake __attribute__((weak));
extern int sa2v_land_ceil __attribute__((weak));   /* sa2v_drawdist.c, run.cfg land_ceil= (TEST ONLY) */
extern int sa2v_land_hide_test __attribute__((weak)); extern int sa2v_lht_core0(uint8_t *g, uint32_t centre, uint32_t flags, int kind) __attribute__((weak)); extern void sa2v_lht_end(void) __attribute__((weak));   /* sa2v_landmt.c, run.cfg land_hide_test= (TEST ONLY) */
extern void sa2v_lbk_lt_begin(void *s, uint8_t *g, uint32_t lt_key) __attribute__((weak));
extern int sa2v_lbk_lt_defer_fast(uint8_t *g, uint32_t col, uint32_t obj, uint32_t model, uint32_t flags, uint32_t center_addr, uint32_t radius_addr, uint32_t ebp_addr) __attribute__((weak));
extern int sa2v_lbk_lt_opaque_enter(uint8_t *g, uint32_t col, uint32_t obj, uint32_t model, uint32_t flags, uint32_t center_addr, uint32_t radius_addr, uint32_t ebp_addr) __attribute__((weak));
extern void sa2v_lbk_lt_opaque_leave(uint8_t *g) __attribute__((weak));
extern void sa2v_lbk_lt_finish(void *s, uint8_t *g) __attribute__((weak)); extern int sa2v_land_mt __attribute__((weak)); extern int sa2v_lmt_entry(uint8_t *g, uint32_t addr, uint32_t flags) __attribute__((weak)); extern int sa2v_lmt_skip_kind0(uint8_t *g, uint32_t *pebx, uint32_t *pebp, uint32_t mask, uint32_t *pedi) __attribute__((weak)); extern int sa2v_lmt_skip_kind1(uint8_t *g, uint32_t *pebp, uint32_t *pebx, uint32_t mask, uint32_t *pedi) __attribute__((weak)); extern void sa2v_lbk_mt_begin(void *s, uint8_t *g, uint32_t lt_key) __attribute__((weak)); extern void sa2v_lbk_mt_leave(uint8_t *g) __attribute__((weak)); extern void sa2v_lbk_mt_finish(void *s, uint8_t *g) __attribute__((weak));   /* run.cfg land_mt= (sa2v_landmt.h): every hook below is behind sa2v_land_mt != 0 */
static inline __attribute__((always_inline)) void body_492970(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_492970: COVX(0x492970);
        /* 492970 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 492971 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 492977 push edi */
        const uint32_t t1 = edi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 492978 mov ecx, 0xc */
        ecx = 0xcu;
        /* 49297d mov edi, 0x1dda380 */
        edi = 0x1dda380u;
        /* 492982 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 492984 push 0x1dda380 */
        const uint32_t t2 = 0x1dda380u;
        esp -= 4; wr32(gp(g, esp), t2);
        /* 492989 mov ecx, 0x1dda380 */
        ecx = 0x1dda380u;
        /* 49298e call 0x427040 */
        CALL(sub_427040, 0x427040u, 0x492993u, 0, 0);
        /* 492993 mov eax, dword ptr [esp + 0x10] */
        eax = rd32((gp(g, esp) + 0x10));
        /* 492997 mov eax, dword ptr [eax + 0x4c] */
        eax = rd32((gp(g, eax) + 0x4c));
        /* 49299a add esp, 0x4 */
        const uint32_t t3 = (uint32_t)(esp + 0x4u);
        esp = t3;
        /* 49299d pop edi */
        const uint32_t t4 = rd32(gp(g, esp));
        esp += 4;
        edi = t4;
        /* 49299e pop esi */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        esi = t5;
        /* 49299f test eax, eax */
        const uint32_t t6 = (eax & eax);
        /* 4929a1 je 0x4929ba */
        if (t6 == 0) {
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_4929ba;
        }
        fl_z = t6 == 0; fl_s = ((int32_t)t6 < 0);
        goto L_4929a3;
        L_4929ba: COVX(0x4929ba);
        /* 4929ba ret  */
        esp += 4;
        goto out;
        L_4929a3: COVX(0x4929a3);
        /* 4929a3 cmp dword ptr [0x1a5a3e4], 0x0 */
        const uint32_t t7 = rd32(g + (uint32_t)(0x1a5a3e4u));
        const uint32_t t8 = 0x0u;
        /* 4929aa mov dword ptr [esp + 0x4], eax */
        wr32((gp(g, esp) + 0x4), eax);
        /* 4929ae je 0x4929b5 */
        if (t7 == t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_4929b5;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_4929b0;
        L_4929b5: COVX(0x4929b5);
        /* 4929b5 jmp 0x493e80 */
        goto L_493e80;
        L_4929b0: COVX(0x4929b0);
        /* 4929b0 jmp 0x4941c0 */
        goto L_4941c0;
        L_493e80: COVX(0x493e80);
        /* 493e80 mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        /* 493e85 mov ecx, dword ptr [0x1dd92a0] */
        ecx = rd32(g + (uint32_t)(0x1dd92a0u));
        /* 493e8b sub esp, 0x18 */
        const uint32_t t9 = (uint32_t)(esp - 0x18u);
        const uint32_t t10 = esp;
        esp = t9;
        /* 493e8e cmp al, 0x1 */
        const uint32_t t11 = ((eax >> 0) & 0xFFu);
        const uint32_t t12 = 0x1u;
        /* 493e90 jne 0x493e96 */
        if ((uint8_t)t11 != (uint8_t)t12) {
        fl_z = (uint8_t)t11 == (uint8_t)t12; fl_s = ((int8_t)(uint8_t)(t11 - t12) < 0);
        goto L_493e96;
        }
        fl_z = (uint8_t)t11 == (uint8_t)t12; fl_s = ((int8_t)(uint8_t)(t11 - t12) < 0);
        goto L_493e92;
        L_4941c0: COVX(0x4941c0);
        /* 4941c0 mov al, byte ptr [0x174affd] */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(0x174affdu)]) & 0xFFu) << 0);
        /* 4941c5 sub esp, 0x10 */
        const uint32_t t13 = (uint32_t)(esp - 0x10u);
        const uint32_t t14 = esp;
        esp = t13;
        /* 4941c8 push ebp */
        const uint32_t t15 = ebp;
        esp -= 4; wr32(gp(g, esp), t15);
        /* 4941c9 mov ebp, dword ptr [0x1a5a3e4] */
        ebp = rd32(g + (uint32_t)(0x1a5a3e4u));
        /* 4941cf cmp al, 0x1 */
        const uint32_t t16 = ((eax >> 0) & 0xFFu);
        const uint32_t t17 = 0x1u;
        /* 4941d1 jne 0x4941dc */
        if ((uint8_t)t16 != (uint8_t)t17) {
        fl_z = (uint8_t)t16 == (uint8_t)t17; fl_s = ((int8_t)(uint8_t)(t16 - t17) < 0);
        goto L_4941dc;
        }
        fl_z = (uint8_t)t16 == (uint8_t)t17; fl_s = ((int8_t)(uint8_t)(t16 - t17) < 0);
        goto L_4941d3;
        L_493e96: COVX(0x493e96);
        /* 493e96 cmp al, 0x2 */
        const uint32_t t18 = ((eax >> 0) & 0xFFu);
        const uint32_t t19 = 0x2u;
        /* 493e98 jne 0x493e9f */
        if ((uint8_t)t18 != (uint8_t)t19) {
        fl_z = (uint8_t)t18 == (uint8_t)t19; fl_s = ((int8_t)(uint8_t)(t18 - t19) < 0);
        goto L_493e9f;
        }
        fl_z = (uint8_t)t18 == (uint8_t)t19; fl_s = ((int8_t)(uint8_t)(t18 - t19) < 0);
        goto L_493e9a;
        L_493e92: COVX(0x493e92);
        /* 493e92 test ecx, ecx */
        const uint32_t t20 = (ecx & ecx);
        /* 493e94 jmp 0x493ea1 */
        fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
        goto L_493ea1;
        L_4941dc: COVX(0x4941dc);
        /* 4941dc cmp al, 0x2 */
        const uint32_t t21 = ((eax >> 0) & 0xFFu);
        const uint32_t t22 = 0x2u;
        /* 4941de jne 0x4941e9 */
        if ((uint8_t)t21 != (uint8_t)t22) {
        fl_z = (uint8_t)t21 == (uint8_t)t22; fl_s = ((int8_t)(uint8_t)(t21 - t22) < 0);
        goto L_4941e9;
        }
        fl_z = (uint8_t)t21 == (uint8_t)t22; fl_s = ((int8_t)(uint8_t)(t21 - t22) < 0);
        goto L_4941e0;
        L_4941d3: COVX(0x4941d3);
        /* 4941d3 cmp dword ptr [0x1dd92a0], 0x0 */
        const uint32_t t23 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t24 = 0x0u;
        /* 4941da jmp 0x4941eb */
        fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
        goto L_4941eb;
        L_493e9f: COVX(0x493e9f);
        /* 493e9f cmp al, 0x3 */
        const uint32_t t25 = ((eax >> 0) & 0xFFu);
        const uint32_t t26 = 0x3u;
        fl_z = (uint8_t)t25 == (uint8_t)t26; fl_s = ((int8_t)(uint8_t)(t25 - t26) < 0);
        goto L_493ea1;
        L_493e9a: COVX(0x493e9a);
        /* 493e9a cmp ecx, 0x1 */
        const uint32_t t27 = ecx;
        const uint32_t t28 = 0x1u;
        /* 493e9d jmp 0x493ea1 */
        fl_z = (uint32_t)t27 == (uint32_t)t28; fl_s = ((int32_t)(uint32_t)(t27 - t28) < 0);
        goto L_493ea1;
        L_493ea1: COVX(0x493ea1);
        /* 493ea1 je 0x4941b0 */
        if (fl_z) {
        goto L_4941b0;
        }
        goto L_493ea7;
        L_4941e9: COVX(0x4941e9);
        /* 4941e9 cmp al, 0x3 */
        const uint32_t t29 = ((eax >> 0) & 0xFFu);
        const uint32_t t30 = 0x3u;
        fl_z = (uint8_t)t29 == (uint8_t)t30; fl_s = ((int8_t)(uint8_t)(t29 - t30) < 0);
        goto L_4941eb;
        L_4941e0: COVX(0x4941e0);
        /* 4941e0 cmp dword ptr [0x1dd92a0], 0x1 */
        const uint32_t t31 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t32 = 0x1u;
        /* 4941e7 jmp 0x4941eb */
        fl_z = (uint32_t)t31 == (uint32_t)t32; fl_s = ((int32_t)(uint32_t)(t31 - t32) < 0);
        goto L_4941eb;
        L_4941eb: COVX(0x4941eb);
        /* 4941eb je 0x4944d0 */
        if (fl_z) {
        goto L_4944d0;
        }
        goto L_4941f1;
        L_4941b0: COVX(0x4941b0);
        /* 4941b0 add esp, 0x18 */
        const uint32_t t33 = (uint32_t)(esp + 0x18u);
        esp = t33;
        /* 4941b3 ret  */
        esp += 4;
        goto out;
        L_493ea7: COVX(0x493ea7);
        /* 493ea7 or dword ptr [0x25f02d8], 0x2400 */
        const uint32_t t34 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x2400u);
        wr32(g + (uint32_t)(0x25f02d8u), t34);
        /* 493eb1 mov dword ptr [0x25efee0], 0x1 */
        wr32(g + (uint32_t)(0x25efee0u), 0x1u);
        /* 493ebb test ecx, ecx */
        const uint32_t t35 = (ecx & ecx);
        /* 493ebd jne 0x493eca */
        if (t35 != 0) {
        fl_z = t35 == 0; fl_s = ((int32_t)t35 < 0);
        goto L_493eca;
        }
        fl_z = t35 == 0; fl_s = ((int32_t)t35 < 0);
        goto L_493ebf;
        L_4944d0: COVX(0x4944d0);
        /* 4944d0 pop ebp */
        const uint32_t t36 = rd32(gp(g, esp));
        esp += 4;
        ebp = t36;
        /* 4944d1 add esp, 0x10 */
        const uint32_t t37 = (uint32_t)(esp + 0x10u);
        esp = t37;
        /* 4944d4 ret  */
        esp += 4;
        goto out;
        L_4941f1: COVX(0x4941f1);
        /* 4941f1 or dword ptr [0x25f02d8], 0x2400 */
        const uint32_t t38 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) | 0x2400u);
        wr32(g + (uint32_t)(0x25f02d8u), t38);
        /* 4941fb mov byte ptr [0x25effcc], 0x1 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
        /* 494202 call 0x42a870 */
        CALL(sub_42a870, 0x42a870u, 0x494207u, 0, 0);
        /* 494207 cmp dword ptr [0x1dd92a0], 0x0 */
        const uint32_t t39 = rd32(g + (uint32_t)(0x1dd92a0u));
        const uint32_t t40 = 0x0u;
        /* 49420e mov dword ptr [0x25efee0], 0x1 */
        wr32(g + (uint32_t)(0x25efee0u), 0x1u);
        /* 494218 jne 0x494225 */
        if (t39 != t40) {
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_494225;
        }
        fl_z = (uint32_t)t39 == (uint32_t)t40; fl_s = ((int32_t)(uint32_t)(t39 - t40) < 0);
        goto L_49421a;
        L_493eca: COVX(0x493eca);
        /* 493eca mov ecx, dword ptr [0x174b06c] */
        ecx = rd32(g + (uint32_t)(0x174b06cu));
        /* 493ed0 mov dword ptr [esp + 0x8], ecx */
        wr32((gp(g, esp) + 0x8), ecx);
        goto L_493ed4;
        L_493ebf: COVX(0x493ebf);
        /* 493ebf mov eax, dword ptr [0x174b068] */
        eax = rd32(g + (uint32_t)(0x174b068u));
        /* 493ec4 mov dword ptr [esp + 0x8], eax */
        wr32((gp(g, esp) + 0x8), eax);
        /* 493ec8 jmp 0x493ed4 */
        goto L_493ed4;
        L_494225: COVX(0x494225);
        /* 494225 mov ecx, dword ptr [0x174b06c] */
        ecx = rd32(g + (uint32_t)(0x174b06cu));
        /* 49422b mov dword ptr [esp + 0x8], ecx */
        wr32((gp(g, esp) + 0x8), ecx);
        goto L_49422f;
        L_49421a: COVX(0x49421a);
        /* 49421a mov eax, dword ptr [0x174b068] */
        eax = rd32(g + (uint32_t)(0x174b068u));
        /* 49421f mov dword ptr [esp + 0x8], eax */
        wr32((gp(g, esp) + 0x8), eax);
        /* 494223 jmp 0x49422f */
        goto L_49422f;
        L_493ed4: COVX(0x493ed4);
        /* 493ed4 mov edx, dword ptr [esp + 0x1c] */
        edx = rd32((gp(g, esp) + 0x1c));
        /* 493ed8 push ebx */
        const uint32_t t41 = ebx;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 493ed9 mov ebx, dword ptr [edx + 0x10] */
        ebx = rd32((gp(g, edx) + 0x10));
        /* 493edc push ebp */
        const uint32_t t42 = ebp;
        esp -= 4; wr32(gp(g, esp), t42);
        /* 493edd movsx ebp, word ptr [edx] */
        ebp = (uint32_t)(int32_t)(int16_t)rd16z(gp(g, edx));
        /* 493ee0 push esi */
        const uint32_t t43 = esi;
        esp -= 4; wr32(gp(g, esp), t43);
        /* 493ee1 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 493ee7 lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 493eea push edi */
        const uint32_t t44 = edi;
        esp -= 4; wr32(gp(g, esp), t44);
        /* 493eeb mov dword ptr [esp + 0x10], ebx */
        wr32((gp(g, esp) + 0x10), ebx);
        /* 493eef cmp eax, dword ptr [0x2670588] */
        const uint32_t t45 = eax;
        const uint32_t t46 = rd32(g + (uint32_t)(0x2670588u));
        /* 493ef5 ja 0x493f05 */
        if (t45 > t46) {
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_493f05;
        }
        fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
        goto L_493ef7;
        L_49422f: COVX(0x49422f);
        /* 49422f mov edx, dword ptr [esp + 0x18] */
        edx = rd32((gp(g, esp) + 0x18));
        /* 494233 push ebx */
        const uint32_t t47 = ebx;
        esp -= 4; wr32(gp(g, esp), t47);
        /* 494234 movsx ebx, word ptr [edx] */
        ebx = (uint32_t)(int32_t)(int16_t)rd16z(gp(g, edx));
        /* 494237 push esi */
        const uint32_t t48 = esi;
        esp -= 4; wr32(gp(g, esp), t48);
        /* 494238 mov esi, dword ptr [0x1a557fc] */
        esi = rd32(g + (uint32_t)(0x1a557fcu));
        /* 49423e lea eax, [esi + 0x30] */
        eax = (uint32_t)(esi + 0x30u);
        /* 494241 push edi */
        const uint32_t t49 = edi;
        esp -= 4; wr32(gp(g, esp), t49);
        /* 494242 cmp eax, dword ptr [0x2670588] */
        const uint32_t t50 = eax;
        const uint32_t t51 = rd32(g + (uint32_t)(0x2670588u));
        /* 494248 ja 0x494258 */
        if (t50 > t51) {
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_494258;
        }
        fl_z = (uint32_t)t50 == (uint32_t)t51; fl_s = ((int32_t)(uint32_t)(t50 - t51) < 0);
        goto L_49424a;
        L_493f05: COVX(0x493f05);
        /* 493f05 mov edx, dword ptr [edx + 0x1c] */
        edx = rd32((gp(g, edx) + 0x1c));
        /* 493f08 mov eax, dword ptr [0x2670544] */
        eax = rd32(g + (uint32_t)(0x2670544u));
        /* 493f0d mov dword ptr [eax + 0x20], edx */
        wr32((gp(g, eax) + 0x20), edx);
        if (__builtin_expect(&sa2v_land_bake && sa2v_land_bake > 0 && sa2v_lbk_lt_begin, 0))
            sa2v_lbk_lt_begin(s, g, rd32(gp(g, esp) + 0x2cu)); if (__builtin_expect(&sa2v_land_mt && sa2v_land_mt, 0)) sa2v_lbk_mt_begin(s, g, rd32(gp(g, esp) + 0x2cu));
        /* 493f10 test ebp, ebp */
        const uint32_t t52 = (ebp & ebp);
        /* 493f12 je 0x494147 */
        if (t52 == 0) {
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_494147;
        }
        fl_z = t52 == 0; fl_s = ((int32_t)t52 < 0);
        goto L_493f18;
        L_493ef7: COVX(0x493ef7);
        /* 493ef7 mov ecx, 0xc */
        ecx = 0xcu;
        /* 493efc mov edi, eax */
        edi = eax;
        /* 493efe rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 493f00 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_493f05;
        L_494258: COVX(0x494258);
        /* 494258 mov edx, dword ptr [edx + 0x1c] */
        edx = rd32((gp(g, edx) + 0x1c));
        /* 49425b mov eax, dword ptr [0x2670544] */
        eax = rd32(g + (uint32_t)(0x2670544u));
        /* 494260 mov dword ptr [eax + 0x20], edx */
        wr32((gp(g, eax) + 0x20), edx);
        if (__builtin_expect(&sa2v_land_bake && sa2v_land_bake > 0 && sa2v_lbk_lt_begin, 0))
            sa2v_lbk_lt_begin(s, g, rd32(gp(g, esp) + 0x24u)); if (__builtin_expect(&sa2v_land_mt && sa2v_land_mt, 0)) sa2v_lbk_mt_begin(s, g, rd32(gp(g, esp) + 0x24u));
        /* 494263 test ebx, ebx */
        const uint32_t t53 = (ebx & ebx);
        /* 494265 je 0x494469 */
        if (t53 == 0) {
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_494469;
        }
        fl_z = t53 == 0; fl_s = ((int32_t)t53 < 0);
        goto L_49426b;
        L_49424a: COVX(0x49424a);
        /* 49424a mov ecx, 0xc */
        ecx = 0xcu;
        /* 49424f mov edi, eax */
        edi = eax;
        /* 494251 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 494253 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_494258;
        L_494147: COVX(0x494147); if (__builtin_expect(&sa2v_land_hide_test && sa2v_land_hide_test == 9, 0)) sa2v_lht_end();
        if (__builtin_expect(&sa2v_land_bake && sa2v_land_bake > 0 && sa2v_lbk_lt_finish, 0)) {
            wr32(s + N_ESP, esp);
            if (__builtin_expect(&sa2v_land_mt && sa2v_land_mt, 0)) sa2v_lbk_mt_finish(s, g); sa2v_lbk_lt_finish(s, g);
        }
        /* 494147 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 49414c pop edi */
        const uint32_t t54 = rd32(gp(g, esp));
        esp += 4;
        edi = t54;
        /* 49414d pop esi */
        const uint32_t t55 = rd32(gp(g, esp));
        esp += 4;
        esi = t55;
        /* 49414e add eax, -0x30 */
        const uint32_t t56 = (uint32_t)(eax + 0xffffffd0u);
        eax = t56;
        /* 494151 pop ebp */
        const uint32_t t57 = rd32(gp(g, esp));
        esp += 4;
        ebp = t57;
        /* 494152 pop ebx */
        const uint32_t t58 = rd32(gp(g, esp));
        esp += 4;
        ebx = t58;
        /* 494153 cmp eax, dword ptr [0x267053c] */
        const uint32_t t59 = eax;
        const uint32_t t60 = rd32(g + (uint32_t)(0x267053cu));
        /* 494159 jb 0x494160 */
        if (t59 < t60) {
        fl_z = (uint32_t)t59 == (uint32_t)t60; fl_s = ((int32_t)(uint32_t)(t59 - t60) < 0);
        goto L_494160;
        }
        fl_z = (uint32_t)t59 == (uint32_t)t60; fl_s = ((int32_t)(uint32_t)(t59 - t60) < 0);
        goto L_49415b;
        L_493f18: COVX(0x493f18);
        if (__builtin_expect(&sa2v_land_mt && sa2v_land_mt == 1 && &sa2v_lmt_skip_kind0 && sa2v_lmt_skip_kind0, 1)) {
            const int sr = sa2v_lmt_skip_kind0(g, &ebx, &ebp, rd32(gp(g, esp) + 0x18u), &edi);
            if (sr >= 0) {
                wr32(gp(g, esp) + 0x10u, ebx);
                wr32(gp(g, esp) + 0x24u, ebp);
                if (sr == 0) { fl_z = 1; fl_s = 0; goto L_494147; }
                goto L_493f3b_core0;
            }
        }
        /* 493f18 mov edi, dword ptr [ebx + 0x1c] */
        edi = rd32((gp(g, ebx) + 0x1c));
        /* 493f1b dec ebp */
        const uint32_t t61 = (uint32_t)(ebp - 1u);
        ebp = t61;
        /* 493f1c mov dword ptr [esp + 0x24], ebp */
        wr32((gp(g, esp) + 0x24), ebp);
        /* 493f20 test edi, edi */
        const uint32_t t62 = (edi & edi);
        /* 493f22 jns 0x494138 */
        if (!((int32_t)t62 < 0)) {
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_494138;
        }
        fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
        goto L_493f28;
        L_494469: COVX(0x494469); if (__builtin_expect(&sa2v_land_hide_test && sa2v_land_hide_test == 9, 0)) sa2v_lht_end();
        if (__builtin_expect(&sa2v_land_bake && sa2v_land_bake > 0 && sa2v_lbk_lt_finish, 0)) {
            wr32(s + N_ESP, esp);
            if (__builtin_expect(&sa2v_land_mt && sa2v_land_mt, 0)) sa2v_lbk_mt_finish(s, g); sa2v_lbk_lt_finish(s, g);
        }
        /* 494469 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 49446e pop edi */
        const uint32_t t63 = rd32(gp(g, esp));
        esp += 4;
        edi = t63;
        /* 49446f add eax, -0x30 */
        const uint32_t t64 = (uint32_t)(eax + 0xffffffd0u);
        eax = t64;
        /* 494472 pop esi */
        const uint32_t t65 = rd32(gp(g, esp));
        esp += 4;
        esi = t65;
        /* 494473 pop ebx */
        const uint32_t t66 = rd32(gp(g, esp));
        esp += 4;
        ebx = t66;
        /* 494474 cmp eax, dword ptr [0x267053c] */
        const uint32_t t67 = eax;
        const uint32_t t68 = rd32(g + (uint32_t)(0x267053cu));
        /* 49447a jb 0x494481 */
        if (t67 < t68) {
        fl_z = (uint32_t)t67 == (uint32_t)t68; fl_s = ((int32_t)(uint32_t)(t67 - t68) < 0);
        goto L_494481;
        }
        fl_z = (uint32_t)t67 == (uint32_t)t68; fl_s = ((int32_t)(uint32_t)(t67 - t68) < 0);
        goto L_49447c;
        L_49426b: COVX(0x49426b);
        /* 49426b add ebp, 0x40 */
        const uint32_t t69 = (uint32_t)(ebp + 0x40u);
        ebp = t69;
        /* 49426e mov edi, edi */
        fl_z = t69 == 0; fl_s = ((int32_t)t69 < 0);
        goto L_494270;
        L_494160: COVX(0x494160);
        /* 494160 and dword ptr [0x25f02d8], 0xffffdbff */
        const uint32_t t70 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffffdbffu);
        wr32(g + (uint32_t)(0x25f02d8u), t70);
        /* 49416a cmp dword ptr [0x1a55808], 0x0 */
        const uint32_t t71 = rd32(g + (uint32_t)(0x1a55808u));
        const uint32_t t72 = 0x0u;
        /* 494171 mov dword ptr [0x25efee0], 0x3 */
        wr32(g + (uint32_t)(0x25efee0u), 0x3u);
        /* 49417b mov byte ptr [0x25effcc], 0x1 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
        /* 494182 jne 0x4941b0 */
        if (t71 != t72) {
        fl_z = (uint32_t)t71 == (uint32_t)t72; fl_s = ((int32_t)(uint32_t)(t71 - t72) < 0);
        goto L_4941b0;
        }
        fl_z = (uint32_t)t71 == (uint32_t)t72; fl_s = ((int32_t)(uint32_t)(t71 - t72) < 0);
        goto L_494184;
        L_49415b: COVX(0x49415b);
        /* 49415b mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_494160;
        L_494138: COVX(0x494138);
        /* 494138 add ebx, 0x20 */
        const uint32_t t73 = (uint32_t)(ebx + 0x20u);
        ebx = t73;
        /* 49413b mov dword ptr [esp + 0x10], ebx */
        wr32((gp(g, esp) + 0x10), ebx);
        /* 49413f test ebp, ebp */
        const uint32_t t74 = (ebp & ebp);
        /* 494141 jne 0x493f18 */
        if (t74 != 0) {
        fl_z = t74 == 0; fl_s = ((int32_t)t74 < 0);
        goto L_493f18;
        }
        fl_z = t74 == 0; fl_s = ((int32_t)t74 < 0);
        goto L_494147;
        L_493f28: COVX(0x493f28);
        /* 493f28 mov eax, dword ptr [ebx + 0x18] */
        eax = rd32((gp(g, ebx) + 0x18));
        /* 493f2b test eax, eax */
        const uint32_t t75 = (eax & eax);
        /* 493f2d je 0x493f3b */
        if (t75 == 0) {
        fl_z = t75 == 0; fl_s = ((int32_t)t75 < 0);
        goto L_493f3b;
        }
        fl_z = t75 == 0; fl_s = ((int32_t)t75 < 0);
        goto L_493f2f;
        L_494481: COVX(0x494481);
        /* 494481 and dword ptr [0x25f02d8], 0xffffdbff */
        const uint32_t t76 = (uint32_t)(rd32(g + (uint32_t)(0x25f02d8u)) & 0xffffdbffu);
        wr32(g + (uint32_t)(0x25f02d8u), t76);
        /* 49448b cmp dword ptr [0x1a55808], 0x0 */
        const uint32_t t77 = rd32(g + (uint32_t)(0x1a55808u));
        const uint32_t t78 = 0x0u;
        /* 494492 mov dword ptr [0x25efee0], 0x3 */
        wr32(g + (uint32_t)(0x25efee0u), 0x3u);
        /* 49449c mov byte ptr [0x25effcc], 0x1 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
        /* 4944a3 jne 0x4944d0 */
        if (t77 != t78) {
        fl_z = (uint32_t)t77 == (uint32_t)t78; fl_s = ((int32_t)(uint32_t)(t77 - t78) < 0);
        goto L_4944d0;
        }
        fl_z = (uint32_t)t77 == (uint32_t)t78; fl_s = ((int32_t)(uint32_t)(t77 - t78) < 0);
        goto L_4944a5;
        L_49447c: COVX(0x49447c);
        /* 49447c mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_494481;
        L_494270: COVX(0x494270);
        if (__builtin_expect(&sa2v_land_mt && sa2v_land_mt == 1 && &sa2v_lmt_skip_kind1 && sa2v_lmt_skip_kind1, 1)) {
            const int sr = sa2v_lmt_skip_kind1(g, &ebp, &ebx, rd32(gp(g, esp) + 0x14u), &edi);
            if (sr >= 0) {
                wr32(gp(g, esp) + 0x1cu, ebx);
                if (sr == 0) { fl_z = 1; fl_s = 0; goto L_494469; }
                goto L_494293_core0;
            }
        }
        /* 494270 mov edi, dword ptr [ebp + 0x8] */
        edi = rd32((gp(g, ebp) + 0x8));
        /* 494273 dec ebx */
        const uint32_t t79 = (uint32_t)(ebx - 1u);
        ebx = t79;
        /* 494274 mov dword ptr [esp + 0x1c], ebx */
        wr32((gp(g, esp) + 0x1c), ebx);
        /* 494278 test edi, edi */
        const uint32_t t80 = (edi & edi);
        /* 49427a jns 0x49445e */
        if (!((int32_t)t80 < 0)) {
        fl_z = t80 == 0; fl_s = ((int32_t)t80 < 0);
        goto L_49445e;
        }
        fl_z = t80 == 0; fl_s = ((int32_t)t80 < 0);
        goto L_494280;
        L_494184: COVX(0x494184);
        /* 494184 mov ecx, dword ptr [0x19341c0] */
        ecx = rd32(g + (uint32_t)(0x19341c0u));
        /* 49418a fld dword ptr [0x19341c8] */
        const double t81 = (double)ldf(g + (uint32_t)(0x19341c8u));
        /* 494190 mov edx, dword ptr [0x193411c] */
        edx = rd32(g + (uint32_t)(0x193411cu));
        /* 494196 push ecx */
        const uint32_t t82 = ecx;
        esp -= 4; wr32(gp(g, esp), t82);
        /* 494197 sub esp, 0x8 */
        const uint32_t t83 = (uint32_t)(esp - 0x8u);
        const uint32_t t84 = esp;
        esp = t83;
        /* 49419a fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t81);
        /* 49419e fld dword ptr [0x19341c4] */
        const double t85 = (double)ldf(g + (uint32_t)(0x19341c4u));
        /* 4941a4 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t85);
        /* 4941a7 push edx */
        const uint32_t t86 = edx;
        esp -= 4; wr32(gp(g, esp), t86);
        /* 4941a8 call 0x420510 */
        CALL(sub_420510, 0x420510u, 0x4941adu, 0, 0);
        /* 4941ad add esp, 0x10 */
        const uint32_t t87 = (uint32_t)(esp + 0x10u);
        esp = t87;
        fl_z = t87 == 0; fl_s = ((int32_t)t87 < 0);
        goto L_4941b0;
        L_493f3b: COVX(0x493f3b); if (__builtin_expect(&sa2v_land_hide_test && sa2v_land_hide_test, 0) && sa2v_lht_core0(g, ebx, edi, 0)) goto L_494138;   /* TEST ONLY land_hide_test (sa2v_landmt.c) */
        if (__builtin_expect(&sa2v_land_mt && sa2v_land_mt, 0) && sa2v_lmt_entry(g, ebx, edi)) goto L_494138;
        L_493f3b_core0:;
        if (__builtin_expect(&sa2v_land_ceil && sa2v_land_ceil, 0) && !(edi & 0x400000u)) {   /* TEST ONLY (CE60 ceiling, 2026-12-04): treat bake-shaped entries as culled */
            const uint32_t lc_obj = rd32(gp(g, ebx) + 0x10u), lc_mdl = lc_obj ? rd32(gp(g, lc_obj) + 4u) : 0u;
            if (lc_mdl && !rd32(gp(g, lc_mdl) + 0xCu) && rd32(gp(g, lc_mdl) + 8u)) goto L_494138;
        }
        /* 493f3b fld dword ptr [ebx + 0xc] */
        const double t88 = (double)ldf((gp(g, ebx) + 0xc));
        /* 493f3e push ecx */
        const uint32_t t89 = ecx;
        esp -= 4; wr32(gp(g, esp), t89);
        /* 493f3f lea esi, [esp + 0x18] */
        esi = (uint32_t)(esp + 0x18u);
        /* 493f43 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t88);
        /* 493f46 mov ecx, ebx */
        ecx = ebx;
        /* 493f48 call 0x4926d0 */
        if (__builtin_expect(sa2v_leaf_inline, 1)) {
            const uint32_t E_ = esp - 4u;
            wr32(gp(g, E_), 0x493f4du);
            wr32(g + E_ - 0x14u, 0u);
            edx = E_ - 0x0Cu;
            wr32(g + E_ - 0x18u, 0x004926E3u);
            lfd_426cc0(g, E_ - 0x18u, p24, rd32(g + 0x01A557FCu), ecx, edx);
            uint32_t ea_;
            const uint32_t d_ = p24 ? cull_pc24(1, g, E_, esi, &ea_) : cull_4926d0(g, E_, esi, 0, &ea_);
            eax = ea_;
            esp = E_ + d_;
            NCOUNT(sa2v_native_ninja2_calls5[6]);
        } else {
            CALL(sub_4926d0, 0x4926d0u, 0x493f4du, 0, 0);
        }
        /* 493f4d add esp, 0x4 */
        const uint32_t t90 = (uint32_t)(esp + 0x4u);
        esp = t90;
        /* 493f50 test eax, eax */
        const uint32_t t91 = (eax & eax);
        /* 493f52 jne 0x494138 */
        if (t91 != 0) {
        fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
        goto L_494138;
        }
        fl_z = t91 == 0; fl_s = ((int32_t)t91 < 0);
        goto L_493f58;
        L_493f2f: COVX(0x493f2f);
        /* 493f2f mov ecx, dword ptr [esp + 0x18] */
        ecx = rd32((gp(g, esp) + 0x18));
        /* 493f33 test ecx, eax */
        const uint32_t t92 = (ecx & eax);
        /* 493f35 je 0x494138 */
        if (t92 == 0) {
        fl_z = t92 == 0; fl_s = ((int32_t)t92 < 0);
        goto L_494138;
        }
        fl_z = t92 == 0; fl_s = ((int32_t)t92 < 0);
        goto L_493f3b;
        L_4944a5: COVX(0x4944a5);
        /* 4944a5 mov edx, dword ptr [0x19341c0] */
        edx = rd32(g + (uint32_t)(0x19341c0u));
        /* 4944ab fld dword ptr [0x19341c8] */
        const double t93 = (double)ldf(g + (uint32_t)(0x19341c8u));
        /* 4944b1 mov eax, dword ptr [0x193411c] */
        eax = rd32(g + (uint32_t)(0x193411cu));
        /* 4944b6 push edx */
        const uint32_t t94 = edx;
        esp -= 4; wr32(gp(g, esp), t94);
        /* 4944b7 sub esp, 0x8 */
        const uint32_t t95 = (uint32_t)(esp - 0x8u);
        const uint32_t t96 = esp;
        esp = t95;
        /* 4944ba fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t93);
        /* 4944be fld dword ptr [0x19341c4] */
        const double t97 = (double)ldf(g + (uint32_t)(0x19341c4u));
        /* 4944c4 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t97);
        /* 4944c7 push eax */
        const uint32_t t98 = eax;
        esp -= 4; wr32(gp(g, esp), t98);
        /* 4944c8 call 0x420510 */
        CALL(sub_420510, 0x420510u, 0x4944cdu, 0, 0);
        /* 4944cd add esp, 0x10 */
        const uint32_t t99 = (uint32_t)(esp + 0x10u);
        esp = t99;
        fl_z = t99 == 0; fl_s = ((int32_t)t99 < 0);
        goto L_4944d0;
        L_49445e: COVX(0x49445e);
        /* 49445e add ebp, 0x54 */
        const uint32_t t100 = (uint32_t)(ebp + 0x54u);
        ebp = t100;
        /* 494461 test ebx, ebx */
        const uint32_t t101 = (ebx & ebx);
        /* 494463 jne 0x494270 */
        if (t101 != 0) {
        fl_z = t101 == 0; fl_s = ((int32_t)t101 < 0);
        goto L_494270;
        }
        fl_z = t101 == 0; fl_s = ((int32_t)t101 < 0);
        goto L_494469;
        L_494280: COVX(0x494280);
        /* 494280 mov eax, dword ptr [ebp + 0x4] */
        eax = rd32((gp(g, ebp) + 0x4));
        /* 494283 test eax, eax */
        const uint32_t t102 = (eax & eax);
        /* 494285 je 0x494293 */
        if (t102 == 0) {
        fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
        goto L_494293;
        }
        fl_z = t102 == 0; fl_s = ((int32_t)t102 < 0);
        goto L_494287;
        L_493f58: COVX(0x493f58);
        /* 493f58 fld dword ptr [esp + 0x14] */
        const double t103 = (double)ldf((gp(g, esp) + 0x14));
        /* 493f5c test edi, 0x800000 */
        const uint32_t t104 = (edi & 0x800000u);
        /* 493f62 jne 0x493f7f */
        if (t104 != 0) {
        { const double n0_ = t103; x[0] = n0_; }
        fl_z = t104 == 0; fl_s = ((int32_t)t104 < 0);
        goto L_493f7f;
        }
        { const double n0_ = t103; x[0] = n0_; }
        fl_z = t104 == 0; fl_s = ((int32_t)t104 < 0);
        goto L_493f64;
        L_494293: COVX(0x494293); if (__builtin_expect(&sa2v_land_hide_test && sa2v_land_hide_test, 0) && sa2v_lht_core0(g, ebp - 0xCu, edi, 1)) goto L_49445e;   /* TEST ONLY land_hide_test */
        if (__builtin_expect(&sa2v_land_mt && sa2v_land_mt, 0) && sa2v_lmt_entry(g, ebp, edi)) goto L_49445e;
        L_494293_core0:;
        /* 494293 fld dword ptr [ebp] */
        const double t105 = (double)ldf(gp(g, ebp));
        /* 494296 lea ecx, [ebp - 0xc] */
        ecx = (uint32_t)(ebp + 0xfffffff4u);
        /* 494299 push ecx */
        const uint32_t t106 = ecx;
        esp -= 4; wr32(gp(g, esp), t106);
        /* 49429a lea esi, [esp + 0x14] */
        esi = (uint32_t)(esp + 0x14u);
        /* 49429e fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t105);
        /* 4942a1 call 0x4926d0 */
        if (__builtin_expect(sa2v_leaf_inline, 1)) {
            const uint32_t E_ = esp - 4u;
            wr32(gp(g, E_), 0x4942a6u);
            wr32(g + E_ - 0x14u, 0u);
            edx = E_ - 0x0Cu;
            wr32(g + E_ - 0x18u, 0x004926E3u);
            lfd_426cc0(g, E_ - 0x18u, p24, rd32(g + 0x01A557FCu), ecx, edx);
            uint32_t ea_;
            const uint32_t d_ = p24 ? cull_pc24(1, g, E_, esi, &ea_) : cull_4926d0(g, E_, esi, 0, &ea_);
            eax = ea_;
            esp = E_ + d_;
            NCOUNT(sa2v_native_ninja2_calls5[6]);
        } else {
            CALL(sub_4926d0, 0x4926d0u, 0x4942a6u, 0, 0);
        }
        /* 4942a6 add esp, 0x4 */
        const uint32_t t107 = (uint32_t)(esp + 0x4u);
        esp = t107;
        /* 4942a9 test eax, eax */
        const uint32_t t108 = (eax & eax);
        /* 4942ab jne 0x49445e */
        if (t108 != 0) {
        fl_z = t108 == 0; fl_s = ((int32_t)t108 < 0);
        goto L_49445e;
        }
        fl_z = t108 == 0; fl_s = ((int32_t)t108 < 0);
        goto L_4942b1;
        L_494287: COVX(0x494287);
        /* 494287 mov ecx, dword ptr [esp + 0x14] */
        ecx = rd32((gp(g, esp) + 0x14));
        /* 49428b test ecx, eax */
        const uint32_t t109 = (ecx & eax);
        /* 49428d je 0x49445e */
        if (t109 == 0) {
        fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
        goto L_49445e;
        }
        fl_z = t109 == 0; fl_s = ((int32_t)t109 < 0);
        goto L_494293;
        L_493f7f: COVX(0x493f7f);
        if (__builtin_expect(&sa2v_land_bake && sa2v_land_bake == 1 && sa2v_lbk_lt_defer_fast && !(edi & 0x400000u), 0)) {
            const uint32_t lb_obj = rd32(gp(g, ebx) + 0x10u), lb_mdl = lb_obj ? rd32(gp(g, lb_obj) + 4u) : 0u;
            if (lb_mdl && !rd32(gp(g, lb_mdl) + 0xCu) && rd32(gp(g, lb_mdl) + 8u) &&
                sa2v_lbk_lt_defer_fast(g, ebx, lb_obj, lb_mdl, edi, ebx, ebx + 0xCu, 0u)) {
                ebp = rd32(gp(g, esp) + 0x24u);
                goto L_494138;
            }
        }
        /* 493f7f fsub dword ptr [ebx + 0xc] */
        const double t110 = R(x[0] - (double)ldf((gp(g, ebx) + 0xc)));
        /* 493f82 mov ecx, dword ptr [ebx + 0x10] */
        ecx = rd32((gp(g, ebx) + 0x10));
        /* 493f85 mov edx, dword ptr [0x1a557fc] */
        edx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 493f8b mov ebp, dword ptr [ecx + 0x4] */
        ebp = rd32((gp(g, ecx) + 0x4));
        /* 493f8e fstp dword ptr [esp + 0x14] */
        stf((gp(g, esp) + 0x14), (float)t110);
        /* 493f92 lea esi, [ecx + 0x8] */
        esi = (uint32_t)(ecx + 0x8u);
        /* 493f95 fld dword ptr [esi + 0x8] */
        const double t111 = (double)ldf((gp(g, esi) + 0x8));
        /* 493f98 sub esp, 0xc */
        const uint32_t t112 = (uint32_t)(esp - 0xcu);
        const uint32_t t113 = esp;
        esp = t112;
        /* 493f9b fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t111);
        /* 493f9f mov eax, edx */
        eax = edx;
        /* 493fa1 fld dword ptr [esi + 0x4] */
        const double t114 = (double)ldf((gp(g, esi) + 0x4));
        /* 493fa4 mov dword ptr [esp + 0x28], esi */
        wr32((gp(g, esp) + 0x28), esi);
        /* 493fa8 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t114);
        /* 493fac fld dword ptr [esi] */
        const double t115 = (double)ldf(gp(g, esi));
        /* 493fae fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t115);
        /* 493fb1 call 0x427470 */
        if (!(__builtin_expect(sa2v_land_fold >= 2, 0) && sa2v_lf_translate(s, g, esp, eax, ecx, ebx, p24)))   /* land-elim: top = V x E (sa2v_landfold.c) */
        CALL(sub_427470, 0x427470u, 0x493fb6u, 0, 0);
        /* 493fb6 mov eax, dword ptr [ecx + 0x1c] */
        eax = rd32((gp(g, ecx) + 0x1c));
        /* 493fb9 lea edi, [ecx + 0x14] */
        edi = (uint32_t)(ecx + 0x14u);
        /* 493fbc add esp, 0xc */
        const uint32_t t116 = (uint32_t)(esp + 0xcu);
        esp = t116;
        /* 493fbf mov dword ptr [esp + 0x20], edi */
        wr32((gp(g, esp) + 0x20), edi);
        /* 493fc3 test eax, eax */
        const uint32_t t117 = (eax & eax);
        /* 493fc5 je 0x493fd6 */
        if (t117 == 0) {
        fl_z = t117 == 0; fl_s = ((int32_t)t117 < 0);
        goto L_493fd6;
        }
        fl_z = t117 == 0; fl_s = ((int32_t)t117 < 0);
        goto L_493fc7;
        L_493f64: COVX(0x493f64);
        /* 493f64 fld dword ptr [ebx + 0xc] */
        const double t118 = (double)ldf((gp(g, ebx) + 0xc));
        /* 493f67 mov edx, dword ptr [esp + 0x2c] */
        edx = rd32((gp(g, esp) + 0x2c));
        /* 493f6b fadd st(0), st */
        const double t119 = R(t118 + t118);
        /* 493f6d fadd dword ptr [edx + 0xc] */
        const double t120 = R(t119 + (double)ldf((gp(g, edx) + 0xc)));
        /* 493f70 fchs  */
        const double t121 = -t120;
        /* 493f72 fcomp st(1) */
        const unsigned t122 = cmpcc(t121, x[0]);
        /* 493f74 fnstsw ax */
        ax_sw = swbase | t122 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 493f76 test ah, 0x5 */
        /* 493f79 jp 0x494136 */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_494136;
        }
        goto L_493f7f;
        L_4942b1: COVX(0x4942b1);
        /* 4942b1 fld dword ptr [esp + 0x10] */
        const double t123 = (double)ldf((gp(g, esp) + 0x10));
        /* 4942b5 test edi, 0x800000 */
        const uint32_t t124 = (edi & 0x800000u);
        /* 4942bb jne 0x4942d6 */
        if (t124 != 0) {
        { const double n0_ = t123; x[0] = n0_; }
        fl_z = t124 == 0; fl_s = ((int32_t)t124 < 0);
        goto L_4942d6;
        }
        { const double n0_ = t123; x[0] = n0_; }
        fl_z = t124 == 0; fl_s = ((int32_t)t124 < 0);
        goto L_4942bd;
        L_493fd6: COVX(0x493fd6);
        /* 493fd6 mov eax, dword ptr [edi + 0x4] */
        eax = rd32((gp(g, edi) + 0x4));
        /* 493fd9 test eax, eax */
        const uint32_t t125 = (eax & eax);
        /* 493fdb je 0x493ff0 */
        if (t125 == 0) {
        fl_z = t125 == 0; fl_s = ((int32_t)t125 < 0);
        goto L_493ff0;
        }
        fl_z = t125 == 0; fl_s = ((int32_t)t125 < 0);
        goto L_493fdd;
        L_493fc7: COVX(0x493fc7);
        /* 493fc7 push eax */
        const uint32_t t126 = eax;
        esp -= 4; wr32(gp(g, esp), t126);
        /* 493fc8 mov ebx, edx */
        ebx = edx;
        /* 493fca call 0x427680 */
        if (!(__builtin_expect(sa2v_land_fold >= 2, 0) && sa2v_lf_rot(ebx)))   /* land-elim: already in the folded top */
        CALL(sub_427680, 0x427680u, 0x493fcfu, 0, 0);
        /* 493fcf mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 493fd3 add esp, 0x4 */
        const uint32_t t127 = (uint32_t)(esp + 0x4u);
        esp = t127;
        fl_z = t127 == 0; fl_s = ((int32_t)t127 < 0);
        goto L_493fd6;
        L_494136: COVX(0x494136);
        /* 494136 fstp st(0) */
        goto L_494138;
        L_4942d6: COVX(0x4942d6);
        if (__builtin_expect(&sa2v_land_bake && sa2v_land_bake == 1 && sa2v_lbk_lt_defer_fast && !(edi & 0x400000u), 0)) {
            const uint32_t lb_obj = rd32(gp(g, ebp) - 0x10u), lb_mdl = lb_obj ? rd32(gp(g, lb_obj) + 4u) : 0u;
            if (lb_mdl && !rd32(gp(g, lb_mdl) + 0xCu) && rd32(gp(g, lb_mdl) + 8u) &&
                sa2v_lbk_lt_defer_fast(g, ebp, lb_obj, lb_mdl, edi, ebp - 0xCu, ebp, ebp)) {
                ebx = rd32(gp(g, esp) + 0x1Cu);
                goto L_49445e;
            }
        }
        /* 4942d6 fsub dword ptr [ebp] */
        const double t128 = R(x[0] - (double)ldf(gp(g, ebp)));
        /* 4942d9 mov esi, dword ptr [ebp - 0x10] */
        esi = rd32((gp(g, ebp) - 0x10));
        /* 4942dc mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 4942e1 mov ebx, dword ptr [esi + 0x4] */
        ebx = rd32((gp(g, esi) + 0x4));
        /* 4942e4 lea ecx, [ebp - 0x40] */
        ecx = (uint32_t)(ebp + 0xffffffc0u);
        /* 4942e7 fstp dword ptr [esp + 0x10] */
        stf((gp(g, esp) + 0x10), (float)t128);
        /* 4942eb mov edx, eax */
        edx = eax;
        /* 4942ed mov dword ptr [esp + 0x18], esi */
        wr32((gp(g, esp) + 0x18), esi);
        /* 4942f1 call 0x426e40 */
        CALL(sub_426e40, 0x426e40u, 0x4942f6u, 0, 0);
        /* 4942f6 test dword ptr [ebp + 0x8], 0x400000 */
        const uint32_t t129 = (rd32((gp(g, ebp) + 0x8)) & 0x400000u);
        /* 4942fd je 0x49430b */
        if (t129 == 0) {
        fl_z = t129 == 0; fl_s = ((int32_t)t129 < 0);
        goto L_49430b;
        }
        fl_z = t129 == 0; fl_s = ((int32_t)t129 < 0);
        goto L_4942ff;
        L_4942bd: COVX(0x4942bd);
        /* 4942bd mov edx, dword ptr [esp + 0x24] */
        edx = rd32((gp(g, esp) + 0x24));
        /* 4942c1 fld dword ptr [edx + 0xc] */
        const double t130 = (double)ldf((gp(g, edx) + 0xc));
        /* 4942c4 fadd dword ptr [ebp] */
        const double t131 = R(t130 + (double)ldf(gp(g, ebp)));
        /* 4942c7 fchs  */
        const double t132 = -t131;
        /* 4942c9 fcomp st(1) */
        const unsigned t133 = cmpcc(t132, x[0]);
        /* 4942cb fnstsw ax */
        ax_sw = swbase | t133 | (((top0 - 1u) & 7u) << 11);
        eax = (eax & 0xFFFF0000u) | ax_sw;
        /* 4942cd test ah, 0x5 */
        /* 4942d0 jp 0x49445c */
        if (!par8(((ax_sw >> 8) & 0x5u))) {
        goto L_49445c;
        }
        goto L_4942d6;
        L_493ff0: COVX(0x493ff0);
        /* 493ff0 mov eax, dword ptr [edi] */
        eax = rd32(gp(g, edi));
        /* 493ff2 test eax, eax */
        const uint32_t t134 = (eax & eax);
        /* 493ff4 je 0x494009 */
        if (t134 == 0) {
        fl_z = t134 == 0; fl_s = ((int32_t)t134 < 0);
        goto L_494009;
        }
        fl_z = t134 == 0; fl_s = ((int32_t)t134 < 0);
        goto L_493ff6;
        L_493fdd: COVX(0x493fdd);
        /* 493fdd mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 493fe3 push eax */
        const uint32_t t135 = eax;
        esp -= 4; wr32(gp(g, esp), t135);
        /* 493fe4 call 0x4275b0 */
        if (!(__builtin_expect(sa2v_land_fold >= 2, 0) && sa2v_lf_rot(ebx)))   /* land-elim: already in the folded top */
        CALL(sub_4275b0, 0x4275b0u, 0x493fe9u, 0, 0);
        /* 493fe9 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 493fed add esp, 0x4 */
        const uint32_t t136 = (uint32_t)(esp + 0x4u);
        esp = t136;
        fl_z = t136 == 0; fl_s = ((int32_t)t136 < 0);
        goto L_493ff0;
        L_49430b: COVX(0x49430b);
        /* 49430b cmp dword ptr [ebx + 0xc], 0x0 */
        const uint32_t t137 = rd32((gp(g, ebx) + 0xc));
        const uint32_t t138 = 0x0u;
        /* 49430f je 0x4943ab */
        if (t137 == t138) {
        fl_z = (uint32_t)t137 == (uint32_t)t138; fl_s = ((int32_t)(uint32_t)(t137 - t138) < 0);
        goto L_4943ab;
        }
        fl_z = (uint32_t)t137 == (uint32_t)t138; fl_s = ((int32_t)(uint32_t)(t137 - t138) < 0);
        goto L_494315;
        L_4942ff: COVX(0x4942ff);
        /* 4942ff mov byte ptr [0x25effcc], 0x0 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x0u);
        /* 494306 call 0x42a870 */
        CALL(sub_42a870, 0x42a870u, 0x49430bu, 0, 0);
        goto L_49430b;
        L_49445c: COVX(0x49445c);
        /* 49445c fstp st(0) */
        goto L_49445e;
        L_494009: COVX(0x494009);
        /* 494009 test dword ptr [ebx + 0x1c], 0x400000 */
        const uint32_t t139 = (rd32((gp(g, ebx) + 0x1c)) & 0x400000u);
        /* 494010 je 0x49401e */
        if (t139 == 0) {
        fl_z = t139 == 0; fl_s = ((int32_t)t139 < 0);
        goto L_49401e;
        }
        fl_z = t139 == 0; fl_s = ((int32_t)t139 < 0);
        goto L_494012;
        L_493ff6: COVX(0x493ff6);
        /* 493ff6 mov ebx, dword ptr [0x1a557fc] */
        ebx = rd32(g + (uint32_t)(0x1a557fcu));
        /* 493ffc push eax */
        const uint32_t t140 = eax;
        esp -= 4; wr32(gp(g, esp), t140);
        /* 493ffd call 0x4274e0 */
        if (!(__builtin_expect(sa2v_land_fold >= 2, 0) && sa2v_lf_rot(ebx)))   /* land-elim: already in the folded top */
        CALL(sub_4274e0, 0x4274e0u, 0x494002u, 0, 0);
        /* 494002 mov ebx, dword ptr [esp + 0x14] */
        ebx = rd32((gp(g, esp) + 0x14));
        /* 494006 add esp, 0x4 */
        const uint32_t t141 = (uint32_t)(esp + 0x4u);
        esp = t141;
        fl_z = t141 == 0; fl_s = ((int32_t)t141 < 0);
        goto L_494009;
        L_4943ab: COVX(0x4943ab);
        /* 4943ab cmp dword ptr [ebx + 0x8], 0x0 */
        const uint32_t t142 = rd32((gp(g, ebx) + 0x8));
        const uint32_t t143 = 0x0u;
        /* 4943af je 0x494427 */
        if (t142 == t143) {
        fl_z = (uint32_t)t142 == (uint32_t)t143; fl_s = ((int32_t)(uint32_t)(t142 - t143) < 0);
        goto L_494427;
        }
        fl_z = (uint32_t)t142 == (uint32_t)t143; fl_s = ((int32_t)(uint32_t)(t142 - t143) < 0);
        goto L_4943b1;
        L_494315: COVX(0x494315);
        /* 494315 mov eax, dword ptr [0x1a5a3cc] */
        eax = rd32(g + (uint32_t)(0x1a5a3ccu));
        /* 49431a cmp eax, dword ptr [0x1a5a3d0] */
        const uint32_t t144 = eax;
        const uint32_t t145 = rd32(g + (uint32_t)(0x1a5a3d0u));
        /* 494320 jge 0x4943ab */
        if ((int32_t)t144 >= (int32_t)t145) {
        fl_z = (uint32_t)t144 == (uint32_t)t145; fl_s = ((int32_t)(uint32_t)(t144 - t145) < 0);
        goto L_4943ab;
        }
        fl_z = (uint32_t)t144 == (uint32_t)t145; fl_s = ((int32_t)(uint32_t)(t144 - t145) < 0);
        goto L_494326;
        L_49401e: COVX(0x49401e);
        /* 49401e cmp dword ptr [ebp + 0xc], 0x0 */
        const uint32_t t146 = rd32((gp(g, ebp) + 0xc));
        const uint32_t t147 = 0x0u;
        /* 494022 je 0x4940c2 */
        if (t146 == t147) {
        fl_z = (uint32_t)t146 == (uint32_t)t147; fl_s = ((int32_t)(uint32_t)(t146 - t147) < 0);
        goto L_4940c2;
        }
        fl_z = (uint32_t)t146 == (uint32_t)t147; fl_s = ((int32_t)(uint32_t)(t146 - t147) < 0);
        goto L_494028;
        L_494012: COVX(0x494012);
        /* 494012 mov byte ptr [0x25effcc], 0x0 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x0u);
        /* 494019 call 0x42a870 */
        CALL(sub_42a870, 0x42a870u, 0x49401eu, 0, 0);
        goto L_49401e;
        L_494427: COVX(0x494427);
        if (__builtin_expect(&sa2v_land_bake && sa2v_land_bake > 0 && sa2v_lbk_lt_opaque_leave, 0))
            (__builtin_expect(&sa2v_land_mt && sa2v_land_mt, 0) ? sa2v_lbk_mt_leave : sa2v_lbk_lt_opaque_leave)(g);
        /* 494427 test dword ptr [ebp + 0x8], 0x400000 */
        const uint32_t t148 = (rd32((gp(g, ebp) + 0x8)) & 0x400000u);
        /* 49442e je 0x49443c */
        if (t148 == 0) {
        fl_z = t148 == 0; fl_s = ((int32_t)t148 < 0);
        goto L_49443c;
        }
        fl_z = t148 == 0; fl_s = ((int32_t)t148 < 0);
        goto L_494430;
        L_4943b1: COVX(0x4943b1);
        if (__builtin_expect(&sa2v_land_bake && sa2v_land_bake > 0 && sa2v_lbk_lt_opaque_enter, 0)) {
            const uint32_t lb_obj = rd32(gp(g, ebp) - 0x10u), lb_fl = rd32(gp(g, ebp) + 8u);
            if (sa2v_lbk_lt_opaque_enter(g, ebp, lb_obj, ebx, lb_fl, ebp - 0xCu, ebp, ebp)) goto L_494427;
        }
        /* 4943b1 test dword ptr [ebp + 0x8], 0x8000 */
        const uint32_t t149 = (rd32((gp(g, ebp) + 0x8)) & 0x8000u);
        /* 4943b8 je 0x4943c1 */
        if (t149 == 0) {
        fl_z = t149 == 0; fl_s = ((int32_t)t149 < 0);
        goto L_4943c1;
        }
        fl_z = t149 == 0; fl_s = ((int32_t)t149 < 0);
        goto L_4943ba;
        L_494326: COVX(0x494326);
        /* 494326 mov ecx, dword ptr [0x1a5a3c8] */
        ecx = rd32(g + (uint32_t)(0x1a5a3c8u));
        /* 49432c mov edx, eax */
        edx = eax;
        /* 49432e imul edx, edx, 0x74 */
        const uint32_t t150 = (uint32_t)(edx * 0x74u);
        edx = t150;
        /* 494331 add edx, dword ptr [0x1a5a3c4] */
        const uint32_t t151 = (uint32_t)(edx + rd32(g + (uint32_t)(0x1a5a3c4u)));
        edx = t151;
        /* 494337 mov dword ptr [ecx + 4*eax], edx */
        wr32(g + (uint32_t)(ecx + 4*eax), edx);
        /* 49433a lea eax, [edx + 0xc] */
        eax = (uint32_t)(edx + 0xcu);
        /* 49433d call 0x42f770 */
        CALL(sub_42f770, 0x42f770u, 0x494342u, 0, 0);
        /* 494342 fld dword ptr [esp + 0x10] */
        const double t152 = (double)ldf((gp(g, esp) + 0x10));
        /* 494346 mov esi, dword ptr [0x2670544] */
        esi = rd32(g + (uint32_t)(0x2670544u));
        /* 49434c fstp dword ptr [edx] */
        stf(gp(g, edx), (float)t152);
        /* 49434e lea edi, [edx + 0x3c] */
        edi = (uint32_t)(edx + 0x3cu);
        /* 494351 mov ecx, 0xb */
        ecx = 0xbu;
        /* 494356 mov dword ptr [edx + 0x4], ebx */
        wr32((gp(g, edx) + 0x4), ebx);
        /* 494359 mov dword ptr [edx + 0x8], 0x0 */
        wr32((gp(g, edx) + 0x8), 0x0u);
        /* 494360 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 494362 xor eax, eax */
        eax = 0u;
        /* 494364 xor ecx, ecx */
        ecx = 0u;
        /* 494366 test dword ptr [0x25f02d8], 0x400 */
        const uint32_t t153 = (rd32(g + (uint32_t)(0x25f02d8u)) & 0x400u);
        /* 494370 mov word ptr [edx + 0x6c], ax */
        wr16((gp(g, edx) + 0x6c), (eax & 0xFFFFu));
        /* 494374 mov word ptr [edx + 0x6e], cx */
        wr16((gp(g, edx) + 0x6e), (ecx & 0xFFFFu));
        /* 494378 mov dword ptr [edx + 0x68], 0xffffffff */
        wr32((gp(g, edx) + 0x68), 0xffffffffu);
        /* 49437f je 0x49438f */
        if (t153 == 0) {
        fl_z = t153 == 0; fl_s = ((int32_t)t153 < 0);
        goto L_49438f;
        }
        fl_z = t153 == 0; fl_s = ((int32_t)t153 < 0);
        goto L_494381;
        L_4940c2: COVX(0x4940c2);
        /* 4940c2 cmp dword ptr [ebp + 0x8], 0x0 */
        const uint32_t t154 = rd32((gp(g, ebp) + 0x8));
        const uint32_t t155 = 0x0u;
        /* 4940c6 je 0x494101 */
        if (t154 == t155) {
        fl_z = (uint32_t)t154 == (uint32_t)t155; fl_s = ((int32_t)(uint32_t)(t154 - t155) < 0);
        goto L_494101;
        }
        fl_z = (uint32_t)t154 == (uint32_t)t155; fl_s = ((int32_t)(uint32_t)(t154 - t155) < 0);
        goto L_4940c8;
        L_494028: COVX(0x494028);
        /* 494028 mov eax, dword ptr [0x1a5a3cc] */
        eax = rd32(g + (uint32_t)(0x1a5a3ccu));
        /* 49402d cmp eax, dword ptr [0x1a5a3d0] */
        const uint32_t t156 = eax;
        const uint32_t t157 = rd32(g + (uint32_t)(0x1a5a3d0u));
        /* 494033 jge 0x4940c2 */
        if ((int32_t)t156 >= (int32_t)t157) {
        fl_z = (uint32_t)t156 == (uint32_t)t157; fl_s = ((int32_t)(uint32_t)(t156 - t157) < 0);
        goto L_4940c2;
        }
        fl_z = (uint32_t)t156 == (uint32_t)t157; fl_s = ((int32_t)(uint32_t)(t156 - t157) < 0);
        goto L_494039;
        L_49443c: COVX(0x49443c);
        /* 49443c mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 494441 add eax, -0x30 */
        const uint32_t t158 = (uint32_t)(eax + 0xffffffd0u);
        eax = t158;
        /* 494444 cmp eax, dword ptr [0x267053c] */
        const uint32_t t159 = eax;
        const uint32_t t160 = rd32(g + (uint32_t)(0x267053cu));
        /* 49444a jb 0x494451 */
        if (t159 < t160) {
        fl_z = (uint32_t)t159 == (uint32_t)t160; fl_s = ((int32_t)(uint32_t)(t159 - t160) < 0);
        goto L_494451;
        }
        fl_z = (uint32_t)t159 == (uint32_t)t160; fl_s = ((int32_t)(uint32_t)(t159 - t160) < 0);
        goto L_49444c;
        L_494430: COVX(0x494430);
        /* 494430 mov byte ptr [0x25effcc], 0x1 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
        /* 494437 call 0x42a870 */
        CALL(sub_42a870, 0x42a870u, 0x49443cu, 0, 0);
        goto L_49443c;
        L_4943c1: COVX(0x4943c1);
        /* 4943c1 cmp dword ptr [0x1a5a3e8], 0x0 */
        const uint32_t t161 = rd32(g + (uint32_t)(0x1a5a3e8u));
        const uint32_t t162 = 0x0u;
        /* 4943c8 lea eax, [ebp - 0xc] */
        eax = (uint32_t)(ebp + 0xfffffff4u);
        /* 4943cb je 0x4943fd */
        if (t161 == t162) {
        fl_z = (uint32_t)t161 == (uint32_t)t162; fl_s = ((int32_t)(uint32_t)(t161 - t162) < 0);
        goto L_4943fd;
        }
        fl_z = (uint32_t)t161 == (uint32_t)t162; fl_s = ((int32_t)(uint32_t)(t161 - t162) < 0);
        goto L_4943cd;
        L_4943ba: COVX(0x4943ba);
        /* 4943ba call 0x42b5a0 */
        CALL(sub_42b5a0, 0x42b5a0u, 0x4943bfu, 0, 0);
        /* 4943bf jmp 0x494427 */
        goto L_494427;
        L_49438f: COVX(0x49438f);
        /* 49438f xor esi, esi */
        esi = 0u;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_494391;
        L_494381: COVX(0x494381);
        /* 494381 test dword ptr [ebp + 0x8], 0x8000 */
        const uint32_t t163 = (rd32((gp(g, ebp) + 0x8)) & 0x8000u);
        /* 494388 jne 0x49438f */
        if (t163 != 0) {
        fl_z = t163 == 0; fl_s = ((int32_t)t163 < 0);
        goto L_49438f;
        }
        fl_z = t163 == 0; fl_s = ((int32_t)t163 < 0);
        goto L_49438a;
        L_494101: COVX(0x494101);
        /* 494101 test dword ptr [ebx + 0x1c], 0x400000 */
        const uint32_t t164 = (rd32((gp(g, ebx) + 0x1c)) & 0x400000u);
        /* 494108 je 0x494116 */
        if (t164 == 0) {
        fl_z = t164 == 0; fl_s = ((int32_t)t164 < 0);
        goto L_494116;
        }
        fl_z = t164 == 0; fl_s = ((int32_t)t164 < 0);
        goto L_49410a;
        L_4940c8: COVX(0x4940c8);
        if (__builtin_expect(&sa2v_land_bake && sa2v_land_bake > 0 && sa2v_lbk_lt_opaque_enter, 0)) {
            const uint32_t lb_obj = rd32(gp(g, ebx) + 0x10u), lb_fl = rd32(gp(g, ebx) + 0x1Cu);
            if (sa2v_lbk_lt_opaque_enter(g, ebx, lb_obj, ebp, lb_fl, ebx, ebx + 0xCu, 0u)) goto L_4940fd;
        }
        /* 4940c8 test dword ptr [ebx + 0x1c], 0x8000 */
        const uint32_t t165 = (rd32((gp(g, ebx) + 0x1c)) & 0x8000u);
        /* 4940cf je 0x4940da */
        if (t165 == 0) {
        fl_z = t165 == 0; fl_s = ((int32_t)t165 < 0);
        goto L_4940da;
        }
        fl_z = t165 == 0; fl_s = ((int32_t)t165 < 0);
        goto L_4940d1;
        L_494039: COVX(0x494039);
        /* 494039 mov ecx, dword ptr [0x1a5a3c8] */
        ecx = rd32(g + (uint32_t)(0x1a5a3c8u));
        /* 49403f mov edx, eax */
        edx = eax;
        /* 494041 imul edx, edx, 0x74 */
        const uint32_t t166 = (uint32_t)(edx * 0x74u);
        edx = t166;
        /* 494044 add edx, dword ptr [0x1a5a3c4] */
        const uint32_t t167 = (uint32_t)(edx + rd32(g + (uint32_t)(0x1a5a3c4u)));
        edx = t167;
        /* 49404a mov dword ptr [ecx + 4*eax], edx */
        wr32(g + (uint32_t)(ecx + 4*eax), edx);
        /* 49404d lea eax, [edx + 0xc] */
        eax = (uint32_t)(edx + 0xcu);
        /* 494050 call 0x42f770 */
        CALL(sub_42f770, 0x42f770u, 0x494055u, 0, 0);
        /* 494055 fld dword ptr [esp + 0x14] */
        const double t168 = (double)ldf((gp(g, esp) + 0x14));
        /* 494059 mov esi, dword ptr [0x2670544] */
        esi = rd32(g + (uint32_t)(0x2670544u));
        /* 49405f fstp dword ptr [edx] */
        stf(gp(g, edx), (float)t168);
        /* 494061 lea edi, [edx + 0x3c] */
        edi = (uint32_t)(edx + 0x3cu);
        /* 494064 mov ecx, 0xb */
        ecx = 0xbu;
        /* 494069 mov dword ptr [edx + 0x4], ebp */
        wr32((gp(g, edx) + 0x4), ebp);
        /* 49406c mov dword ptr [edx + 0x8], 0x0 */
        wr32((gp(g, edx) + 0x8), 0x0u);
        /* 494073 rep movsd dword ptr es:[edi], dword ptr [esi] */
        while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
        /* 494075 xor eax, eax */
        eax = 0u;
        /* 494077 xor ecx, ecx */
        ecx = 0u;
        /* 494079 test dword ptr [0x25f02d8], 0x400 */
        const uint32_t t169 = (rd32(g + (uint32_t)(0x25f02d8u)) & 0x400u);
        /* 494083 mov word ptr [edx + 0x6c], ax */
        wr16((gp(g, edx) + 0x6c), (eax & 0xFFFFu));
        /* 494087 mov word ptr [edx + 0x6e], cx */
        wr16((gp(g, edx) + 0x6e), (ecx & 0xFFFFu));
        /* 49408b mov dword ptr [edx + 0x68], 0xffffffff */
        wr32((gp(g, edx) + 0x68), 0xffffffffu);
        /* 494092 je 0x4940a2 */
        if (t169 == 0) {
        fl_z = t169 == 0; fl_s = ((int32_t)t169 < 0);
        goto L_4940a2;
        }
        fl_z = t169 == 0; fl_s = ((int32_t)t169 < 0);
        goto L_494094;
        L_494451: COVX(0x494451);
        /* 494451 call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x494456u, 0, 0);
        /* 494456 mov ebx, dword ptr [esp + 0x1c] */
        ebx = rd32((gp(g, esp) + 0x1c));
        /* 49445a jmp 0x49445e */
        goto L_49445e;
        L_49444c: COVX(0x49444c);
        /* 49444c mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_494451;
        L_4943fd: COVX(0x4943fd);
        /* 4943fd fld dword ptr [ebp] */
        const double t170 = (double)ldf(gp(g, ebp));
        /* 494400 push ecx */
        const uint32_t t171 = ecx;
        esp -= 4; wr32(gp(g, esp), t171);
        /* 494401 fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t170);
        /* 494404 push eax */
        const uint32_t t172 = eax;
        esp -= 4; wr32(gp(g, esp), t172);
        /* 494405 call 0x495eb0 */
        CALL(sub_495eb0, 0x495eb0u, 0x49440au, 0, 0);
        /* 49440a add esp, 0x8 */
        const uint32_t t173 = (uint32_t)(esp + 0x8u);
        esp = t173;
        fl_z = t173 == 0; fl_s = ((int32_t)t173 < 0);
        goto L_49440d;
        L_4943cd: COVX(0x4943cd);
        /* 4943cd fld dword ptr [ebp + 0xc] */
        const double t174 = (double)ldf((gp(g, ebp) + 0xc));
        /* 4943d0 sub esp, 0xc */
        const uint32_t t175 = (uint32_t)(esp - 0xcu);
        const uint32_t t176 = esp;
        esp = t175;
        /* 4943d3 fstp dword ptr [esp + 0x8] */
        stf((gp(g, esp) + 0x8), (float)t174);
        /* 4943d7 fld dword ptr [ebp + 0x10] */
        const double t177 = (double)ldf((gp(g, ebp) + 0x10));
        /* 4943da fadd dword ptr [0x171670c] */
        const double t178 = R(t177 + (double)ldf(g + (uint32_t)(0x171670cu)));
        /* 4943e0 fstp dword ptr [esp + 0x24] */
        stf((gp(g, esp) + 0x24), (float)t178);
        /* 4943e4 fld dword ptr [esp + 0x24] */
        const double t179 = (double)ldf((gp(g, esp) + 0x24));
        /* 4943e8 fstp dword ptr [esp + 0x4] */
        stf((gp(g, esp) + 0x4), (float)t179);
        /* 4943ec fld dword ptr [ebp] */
        const double t180 = (double)ldf(gp(g, ebp));
        /* 4943ef fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t180);
        /* 4943f2 push eax */
        const uint32_t t181 = eax;
        esp -= 4; wr32(gp(g, esp), t181);
        /* 4943f3 call 0x495ff0 */
        CALL(sub_495ff0, 0x495ff0u, 0x4943f8u, 0, 0);
        /* 4943f8 add esp, 0x10 */
        const uint32_t t182 = (uint32_t)(esp + 0x10u);
        esp = t182;
        /* 4943fb jmp 0x49440d */
        fl_z = t182 == 0; fl_s = ((int32_t)t182 < 0);
        goto L_49440d;
        L_494391: COVX(0x494391);
        /* 494391 xor eax, eax */
        eax = 0u;
        /* 494393 cmp byte ptr [0x25effcc], al */
        const uint32_t t183 = (uint32_t)g[(uint32_t)(0x25effccu)];
        const uint32_t t184 = ((eax >> 0) & 0xFFu);
        /* 494399 sete al */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)((uint8_t)t183 == (uint8_t)t184)) & 0xFFu) << 0);
        /* 49439c or eax, esi */
        const uint32_t t185 = (uint32_t)(eax | esi);
        eax = t185;
        /* 49439e inc dword ptr [0x1a5a3cc] */
        const uint32_t t186 = (uint32_t)(rd32(g + (uint32_t)(0x1a5a3ccu)) + 1u);
        wr32(g + (uint32_t)(0x1a5a3ccu), t186);
        /* 4943a4 mov esi, dword ptr [esp + 0x18] */
        esi = rd32((gp(g, esp) + 0x18));
        /* 4943a8 mov dword ptr [edx + 0x70], eax */
        wr32((gp(g, edx) + 0x70), eax);
        fl_z = t186 == 0; fl_s = ((int32_t)t186 < 0);
        goto L_4943ab;
        L_49438a: COVX(0x49438a);
        /* 49438a lea esi, [eax + 0x2] */
        esi = (uint32_t)(eax + 0x2u);
        /* 49438d jmp 0x494391 */
        goto L_494391;
        L_494116: COVX(0x494116);
        /* 494116 mov eax, dword ptr [0x1a557fc] */
        eax = rd32(g + (uint32_t)(0x1a557fcu));
        /* 49411b add eax, -0x30 */
        const uint32_t t187 = (uint32_t)(eax + 0xffffffd0u);
        eax = t187;
        /* 49411e cmp eax, dword ptr [0x267053c] */
        const uint32_t t188 = eax;
        const uint32_t t189 = rd32(g + (uint32_t)(0x267053cu));
        /* 494124 jb 0x49412b */
        if (t188 < t189) {
        fl_z = (uint32_t)t188 == (uint32_t)t189; fl_s = ((int32_t)(uint32_t)(t188 - t189) < 0);
        goto L_49412b;
        }
        fl_z = (uint32_t)t188 == (uint32_t)t189; fl_s = ((int32_t)(uint32_t)(t188 - t189) < 0);
        goto L_494126;
        L_49410a: COVX(0x49410a);
        /* 49410a mov byte ptr [0x25effcc], 0x1 */
        g[(uint32_t)(0x25effccu)] = (u8)(0x1u);
        /* 494111 call 0x42a870 */
        CALL(sub_42a870, 0x42a870u, 0x494116u, 0, 0);
        goto L_494116;
        L_4940da: COVX(0x4940da);
        /* 4940da fld dword ptr [ebx + 0xc] */
        const double t190 = (double)ldf((gp(g, ebx) + 0xc));
        /* 4940dd push ecx */
        const uint32_t t191 = ecx;
        esp -= 4; wr32(gp(g, esp), t191);
        /* 4940de fstp dword ptr [esp] */
        stf(gp(g, esp), (float)t190);
        /* 4940e1 push ebx */
        const uint32_t t192 = ebx;
        esp -= 4; wr32(gp(g, esp), t192);
        /* 4940e2 call 0x495eb0 */
        CALL(sub_495eb0, 0x495eb0u, 0x4940e7u, 0, 0);
        /* 4940e7 push edi */
        const uint32_t t193 = edi;
        esp -= 4; wr32(gp(g, esp), t193);
        /* 4940e8 push esi */
        const uint32_t t194 = esi;
        esp -= 4; wr32(gp(g, esp), t194);
        /* 4940e9 call 0x496160 */
        CALL(sub_496160, 0x496160u, 0x4940eeu, 0, 0);
        /* 4940ee add esp, 0x10 */
        const uint32_t t195 = (uint32_t)(esp + 0x10u);
        esp = t195;
        /* 4940f1 mov ebx, ebp */
        ebx = ebp;
        /* 4940f3 call 0x42b5a0 */
        CALL(sub_42b5a0, 0x42b5a0u, 0x4940f8u, 0, 0);
        /* 4940f8 call 0x496310 */
        CALL(sub_496310, 0x496310u, 0x4940fdu, 0, 0);
        fl_z = t195 == 0; fl_s = ((int32_t)t195 < 0);
        goto L_4940fd;
        L_4940d1: COVX(0x4940d1);
        /* 4940d1 mov ebx, ebp */
        ebx = ebp;
        /* 4940d3 call 0x42b5a0 */
        CALL(sub_42b5a0, 0x42b5a0u, 0x4940d8u, 0, 0);
        /* 4940d8 jmp 0x4940fd */
        goto L_4940fd;
        L_4940a2: COVX(0x4940a2);
        /* 4940a2 xor esi, esi */
        esi = 0u;
        fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
        goto L_4940a4;
        L_494094: COVX(0x494094);
        /* 494094 test dword ptr [ebx + 0x1c], 0x8000 */
        const uint32_t t196 = (rd32((gp(g, ebx) + 0x1c)) & 0x8000u);
        /* 49409b jne 0x4940a2 */
        if (t196 != 0) {
        fl_z = t196 == 0; fl_s = ((int32_t)t196 < 0);
        goto L_4940a2;
        }
        fl_z = t196 == 0; fl_s = ((int32_t)t196 < 0);
        goto L_49409d;
        L_49440d: COVX(0x49440d);
        /* 49440d lea ecx, [esi + 0x14] */
        ecx = (uint32_t)(esi + 0x14u);
        /* 494410 push ecx */
        const uint32_t t197 = ecx;
        esp -= 4; wr32(gp(g, esp), t197);
        /* 494411 add esi, 0x8 */
        const uint32_t t198 = (uint32_t)(esi + 0x8u);
        esi = t198;
        /* 494414 push esi */
        const uint32_t t199 = esi;
        esp -= 4; wr32(gp(g, esp), t199);
        /* 494415 call 0x496160 */
        CALL(sub_496160, 0x496160u, 0x49441au, 0, 0);
        /* 49441a add esp, 0x8 */
        const uint32_t t200 = (uint32_t)(esp + 0x8u);
        esp = t200;
        /* 49441d call 0x42b5a0 */
        CALL(sub_42b5a0, 0x42b5a0u, 0x494422u, 0, 0);
        /* 494422 call 0x496310 */
        CALL(sub_496310, 0x496310u, 0x494427u, 0, 0);
        fl_z = t200 == 0; fl_s = ((int32_t)t200 < 0);
        goto L_494427;
        L_49412b: COVX(0x49412b);
        /* 49412b call 0x429710 */
        CALL(sub_429710, 0x429710u, 0x494130u, 0, 0);
        /* 494130 mov ebp, dword ptr [esp + 0x24] */
        ebp = rd32((gp(g, esp) + 0x24));
        /* 494134 jmp 0x494138 */
        goto L_494138;
        L_494126: COVX(0x494126);
        /* 494126 mov dword ptr [0x1a557fc], eax */
        wr32(g + (uint32_t)(0x1a557fcu), eax);
        goto L_49412b;
        L_4940fd: COVX(0x4940fd);
        if (__builtin_expect(&sa2v_land_bake && sa2v_land_bake > 0 && sa2v_lbk_lt_opaque_leave, 0))
            (__builtin_expect(&sa2v_land_mt && sa2v_land_mt, 0) ? sa2v_lbk_mt_leave : sa2v_lbk_lt_opaque_leave)(g);
        /* 4940fd mov ebx, dword ptr [esp + 0x10] */
        ebx = rd32((gp(g, esp) + 0x10));
        goto L_494101;
        L_4940a4: COVX(0x4940a4);
        /* 4940a4 mov edi, dword ptr [esp + 0x20] */
        edi = rd32((gp(g, esp) + 0x20));
        /* 4940a8 xor eax, eax */
        eax = 0u;
        /* 4940aa cmp byte ptr [0x25effcc], al */
        const uint32_t t201 = (uint32_t)g[(uint32_t)(0x25effccu)];
        const uint32_t t202 = ((eax >> 0) & 0xFFu);
        /* 4940b0 sete al */
        eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)((uint8_t)t201 == (uint8_t)t202)) & 0xFFu) << 0);
        /* 4940b3 or eax, esi */
        const uint32_t t203 = (uint32_t)(eax | esi);
        eax = t203;
        /* 4940b5 inc dword ptr [0x1a5a3cc] */
        const uint32_t t204 = (uint32_t)(rd32(g + (uint32_t)(0x1a5a3ccu)) + 1u);
        wr32(g + (uint32_t)(0x1a5a3ccu), t204);
        /* 4940bb mov esi, dword ptr [esp + 0x1c] */
        esi = rd32((gp(g, esp) + 0x1c));
        /* 4940bf mov dword ptr [edx + 0x70], eax */
        wr32((gp(g, edx) + 0x70), eax);
        fl_z = t204 == 0; fl_s = ((int32_t)t204 < 0);
        goto L_4940c2;
        L_49409d: COVX(0x49409d);
        /* 49409d lea esi, [eax + 0x2] */
        esi = (uint32_t)(eax + 0x2u);
        /* 4940a0 jmp 0x4940a4 */
        goto L_4940a4;
    
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_492970_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_492970(s, g, SELF, 0); }
void *sub_492970(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x492970U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_492970(s, g, SELF, 1); else body_492970_pc53(s, g, SELF);
    NCOUNT(sa2v_native_ninja2_calls6[3]);
    return memory;
}

/* exported for sa2v_shadownat.c (0x42E370 calls 0x41BCF0 / 0x7AB860 the same way); r is that file's identical regs struct */
void sa2v_strip_start_x(u8 *s, u8 *g, void *r, uint32_t esp, uint32_t ret, uint32_t self) { strip_start(s, g, (regs *)r, esp, ret, self); }
void sa2v_mm_call_x(u8 *s, u8 *g, void *r, uint32_t esp, uint32_t ret, uint32_t self) {
    if (sa2v_strip_inl == 1) mm_inl(g, (regs *)r, esp, ret);
    else gcall_f(s, g, (regs *)r, esp, ret, sub_7ab860, 0x007AB860u, self);
}
/* sc_gen (hunt-scgen 2026-12-10, sa2v_sensorc.c sa2v_scg_post): the generation is rolled back after 0x48BE80, so fn290 memo entries
 * of a chain found changed must go (their head may be rebuilt later in the same generation). New function at the file end: PGO. */
void sa2v_fn290_memo_drop(uint32_t gen, const uint32_t *heads, unsigned n) {
    for (unsigned i = 0; i < FN290_MEMO_N; i++) {
        fn290_memo_t *me = &fn290_memo[i];
        if (me->gen != gen || !me->head) continue;
        for (unsigned j = 0; j < n; j++) {
            if (me->head == heads[j] || me->chain_head == heads[j]) { me->gen = 0u; me->head = 0u; me->chain_head = 0u; break; }
        }
    }
    for (unsigned i = 0; i < 256u; i++) {
        if (sa2v_c290_memo[i].gen == gen) sa2v_c290_memo[i].gen = 0u;
    }
}
