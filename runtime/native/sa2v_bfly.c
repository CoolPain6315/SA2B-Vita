/* sa2v_bfly.c: native Dry Lagoon butterflies display (run.cfg bfly_nat=, branch ov26-bfly, 2026-11-26; docs/PACKET_WAVE2.md 2a).
 *
 * What it replaces (VERIFIED by disassembly of the unpacked exe, tools/nce/x86dis.py): the task display 0x647B30 (DC butterflies_draw)
 * walks the butterfly list [task+40h] (next at +34h) and calls 0x647CA0 (DC butterfly_draw) per butterfly:
 *     frame = ((u32)[174B03Ch] >> 1) + [b+4]) % 3            (unsigned DIV; the remainder is stored over the argument slot)
 *     push the Ninja matrix (copy the 12 words to top+30h, [1A557FCh] = top+30h; only when top+30h <= [2670588h])
 *     njTranslate(b+8..+10h) 0x427470; njRotateY([b+18h]) 0x4275B0 if nonzero; njRotateX([b+14h]) 0x4274E0 if nonzero
 *     [[2670544h]+20h] = [0DDACDCh + 4 kind] (texlist); byte [1A55832h] = 1; stack argument = scale [b+20h]
 *     built [1AEE1F4h] != 0: 0x693860(ESI = [0DDB694h + 48 kind + 16 frame])   (lagoon_direct_draw_scaled; on PC it only scales a dead matrix)
 *     else 0x716520(ESI = [[0DDB670h + 4 kind] + 4 frame])                      (lagoon_model_draw_scaled: the real draw, 256 a frame on DL)
 *     pop ([1A557FCh] - 30h, stored when >= [267053Ch]); byte [1A55832h] = 0
 * The native has two parts:
 *   (a) bf_collect: one pass over the list into a small array of entries (node, kind, frame, pos, ang_y, ang_x, scale, model, texlist,
 *       path). Reads only the butterfly records, the step counter and constant stage tables (written by nobody during the display:
 *       the step 0x4E69B0 / dl_job writes the records before the display, joined at J_DISP).
 *   (b) bf_draw: from that array only (plus the base matrix and the registers in a context), per entry: the matrix (the fused chain
 *       of sa2v_stagenat.c's mtx_fuse: the three leaves' expressions on registers, PC24 per step, a stored NaN quiet), texlist, flag,
 *       the SAME guest draw function with the registers / stack argument / matrix stack / return address the translated code gives it,
 *       the pop. Self-contained so it can move to the render-packet thread (sa2v_packet.h, ov26-packet) later.
 * Exactness: every memory write the stock makes is reproduced except the matrix leaves' dead stack frames below the callback's ESP
 * (as mtx_fuse=1, the int7 default) ; the draw gets identical inputs. Draw order = list order.
 * Fallback (the translated 0x647B30 runs, counted): FPU CW not PC24 + nearest, more than BF_MAX butterflies, matrix stack at its limit.
 * Keys: run.cfg bfly_nat= (host SA2V_BFLY_NAT), 0 off (default), 1 native on main, 2 RESERVED (packet thread, sa2v_rpk.h; refused until a drawer exists), 3 verify: the native computes every draw's inputs DRY,
 * then the translated display runs (authoritative) and each 0x716520 entry is compared (registers EAX..ESP, the stack argument, the
 * matrix stack pointer, the 12 matrix words, the texlist slot, the flag byte) in order; counts in the BFLY line. ab_live bfly_nat=0/1/3.
 * Host: SA2V_BFLY_MUT=1 (one matrix bit), 2 (rotations swapped), 3 (scale word +1 ulp): the difftest / verify must flag each.
 * Entry: the display walk (sa2v_ne.c run_sub, display slot), as sa2v_objd.c. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "sa2v_vtxjob.h"
#include <stdlib.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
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
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
typedef float __attribute__((may_alias, aligned(1))) f32a;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static inline __attribute__((always_inline)) double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return r24_wide(v);
}
#define LFD_COUNT(i) ((void)0)
#include "sa2v_native_trig.h"
#include "sa2v_leafdirect.h"   /* LR, lfd_st */

#define A_MSP     0x01A557FCu   /* Ninja matrix stack pointer */
#define A_MSLIM   0x02670588u   /* push limit */
#define A_MSBASE  0x0267053Cu   /* pop floor */
#define A_TEXH    0x02670544u   /* [[A_TEXH] + 20h] = current texlist */
#define A_STEPS   0x0174B03Cu   /* frame / step counter */
#define A_BUILT   0x01AEE1F4u   /* butterflies_built */
#define A_DFLAG   0x01A55832u   /* draw flag byte */
#define T_TEX     0x00DDACDCu   /* texlist per kind */
#define T_MDL     0x00DDB670u   /* chunk model table per kind -> [frame] */
#define T_BLD     0x00DDB694u   /* builds: 48 kind + 16 frame */
#define BF_MAX    512u

int sa2v_bfly_nat;              /* run.cfg bfly_nat= / host SA2V_BFLY_NAT: 0 off, 1 native, 2 verify */
int sa2v_bfly_prof;
/* rpk (mode 2) is not wired: part (b) calls the guest draw 0x716520, which reads the matrix stack / render-state scratch and writes guest memory and the
 * main front end, so it breaks sa2v_rpk.h R1 / R2. A drawer needs 0x716520 -> 0x42E6C0 -> 0x42D340 / 0x42D500 natively against the front-end seam. */             /* host / diag: time the two parts (BFLY line) */
#ifndef __arm__
static int bf_mut;
#define MUT(n) (bf_mut == (n))
#else
#define MUT(n) 0
#endif
void *__remill_function_call(void *, uint32_t, void *);
void *sub_716520(void *, uint32_t, void *);
extern void (*sa2v_objd_dwhook_p)(uint32_t, void *, void *);   /* sa2v_objd.c / sa2v_drawwrap.c DW_ENTRY: called at 0x716520's entry */
uint64_t sa2v_ne_prof_now(void);   /* sa2v_ne.c: ns (Vita: us * 1000) */

/* ---- (a) the entries ---- */
typedef struct {
    uint32_t node, kind, frame;       /* frame = ((steps >> 1) + phase) % 3 */
    uint32_t pos[3];                  /* raw float words (the translate arguments go through fld / fstp: lfd_st quiets a NaN) */
    uint32_t ang_y, ang_x;            /* BAMS, each applied only when nonzero */
    uint32_t scale;                   /* raw float word */
    uint32_t model;                   /* ESI of the draw: the chunk model (path 0) or the build (path 1) */
    uint32_t tex;                     /* texlist */
    uint32_t built;                   /* 1 = 0x693860 path */
} bf_ent;                             /* 48 bytes */
static bf_ent ents[BF_MAX];

/* returns the count; *more = 1 when the list is longer than BF_MAX (then the caller falls back) */
static unsigned bf_collect(const u8 *g, uint32_t task, bf_ent *e, int *more) {
    const uint32_t steps_h = rd32(g + A_STEPS) >> 1, built = rd32(g + A_BUILT) != 0;
    unsigned n = 0; *more = 0;
    for (uint32_t b = rd32(g + task + 0x40); b; b = rd32(g + b + 0x34)) {
        if (n == BF_MAX) { *more = 1; return n; }
        bf_ent *p = &e[n++];
        const uint32_t kind = rd32(g + b), frame = (steps_h + rd32(g + b + 4)) % 3u;
        p->node = b; p->kind = kind; p->frame = frame;
        p->pos[0] = rd32(g + b + 8); p->pos[1] = rd32(g + b + 0x0C); p->pos[2] = rd32(g + b + 0x10);
        p->ang_y = rd32(g + b + 0x18); p->ang_x = rd32(g + b + 0x14);
        p->scale = rd32(g + b + 0x20);
        p->tex = rd32(g + T_TEX + 4u * kind);
        p->built = built;
        p->model = built ? rd32(g + T_BLD + 48u * kind + 16u * frame) : rd32(g + rd32(g + T_MDL + 4u * kind) + 4u * frame);
    }
    return n;
}

/* ---- (b) the matrix: sa2v_stagenat.c mtx_fuse's expressions (mf_trig / mf_rot / mf_calc), proven there against the direct leaves
 * (host difftest + Vita verify 332k calls 0 mismatches); here they start from a base matrix copy instead of the guest cells ---- */
static inline float bf_q(double v) { return trig_quiet((float)v); }
extern int sa2v_r24x __attribute__((weak));
static inline __attribute__((always_inline)) float bf_trig(const u8 *g, uint32_t ang, int p24, int cosine) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b = 0;
    if (!cosine) {
        if (fr == 0) {
            switch (q) {
            case 0x000: a = ldf(g + 0x008ACF88u + 4 * idx); break;
            case 0x400: a = ldf(g + (0x008AEF88u - 4 * idx)); break;
            case 0x800: a = -ldf(g + 0x008AAF88u + 4 * idx); break;
            default: a = -ldf(g + (0x008B0F88u - 4 * idx)); break;
            }
            return (&sa2v_r24x && sa2v_r24x == 3 && p24) ? a : trig_quiet(a);
        }
        switch (q) {
        case 0x000: a = ldf(g + 0x008ACF88u + 4 * idx); b = ldf(g + 0x008ACF8Cu + 4 * idx); break;
        case 0x400: a = ldf(g + (0x008AEF88u - 4 * idx)); b = ldf(g + (0x008AEF88u - (4 * idx + 4))); break;
        case 0x800: a = -ldf(g + 0x008AAF88u + 4 * idx); b = -ldf(g + 0x008AAF8Cu + 4 * idx); break;
        default: a = -ldf(g + (0x008B0F88u - 4 * idx)); b = -ldf(g + (0x008B0F88u - (4 * idx + 4))); break;
        }
    } else {
        if (fr == 0) {
            switch (q) {
            case 0x000: a = ldf(g + (0x008ADF88u - 4 * idx)); break;
            case 0x400: a = -ldf(g + 0x008ABF88u + 4 * idx); break;
            case 0x800: a = -ldf(g + (0x008AFF88u - 4 * idx)); break;
            default: a = ldf(g + 0x008A9F88u + 4 * idx); break;
            }
            return (&sa2v_r24x && sa2v_r24x == 3 && p24) ? a : trig_quiet(a);
        }
        switch (q) {
        case 0x000: a = ldf(g + (0x008ADF88u - 4 * idx)); b = ldf(g + (0x008ADF88u - (4 * idx + 4))); break;
        case 0x400: a = -ldf(g + 0x008ABF88u + 4 * idx); b = -ldf(g + 0x008ABF8Cu + 4 * idx); break;
        case 0x800: a = -ldf(g + (0x008AFF88u - 4 * idx)); b = -ldf(g + (0x008AFF88u - (4 * idx + 4))); break;
        default: a = ldf(g + 0x008A9F88u + 4 * idx); b = ldf(g + 0x008A9F8Cu + 4 * idx); break;
        }
    }
    if (__builtin_expect(&sa2v_r24x && sa2v_r24x >= 1 && p24, 1)) return (b - a) * ((float)fr * 0.0625f) + a;
    return trig_quiet(trig_lerp(a, b - a, fr, p24));
}
/* kind 0 = 0x4274E0 (X), 1 = 0x4275B0 (Y); ang != 0 */
static inline __attribute__((always_inline)) void bf_rot(const u8 *g, int p24, float m[12], int kind, uint32_t ang) {
    if (__builtin_expect(&sa2v_r24x && sa2v_r24x >= 1 && p24, 1)) {
        const float sn = bf_trig(g, ang, 1, 0), cn = bf_trig(g, ang, 1, 1), ns = -sn;
        const float c0 = m[0], c1 = m[1], c2 = m[2], c4 = m[4], c5 = m[5], c6 = m[6], c8 = m[8], c9 = m[9], c10 = m[10];
        if (kind == 0) {
            m[1] = c2 * sn + c1 * cn; m[2] = c2 * cn + c1 * ns;
            m[5] = c5 * cn + c6 * sn; m[6] = c5 * ns + c6 * cn;
            m[9] = sn * c10 + c9 * cn; m[10] = ns * c9 + c10 * cn;
        } else {
            m[0] = c0 * cn + ns * c2; m[2] = c2 * cn + c0 * sn;
            m[4] = ns * c6 + c4 * cn; m[6] = c4 * sn + c6 * cn;
            m[8] = ns * c10 + c8 * cn; m[10] = sn * c8 + cn * c10;
        }
        return;
    }
    const double sn = bf_trig(g, ang, p24, 0), cn = bf_trig(g, ang, p24, 1), ns = bf_q(-sn);
    const double c0 = m[0], c1 = m[1], c2 = m[2], c4 = m[4], c5 = m[5], c6 = m[6], c8 = m[8], c9 = m[9], c10 = m[10];
    if (kind == 0) {
        m[1] = bf_q(LR(LR(c2 * sn) + LR(c1 * cn)));
        m[2] = bf_q(LR(LR(c2 * cn) + LR(c1 * ns)));
        m[5] = bf_q(LR(LR(c5 * cn) + LR(c6 * sn)));
        m[6] = bf_q(LR(LR(c5 * ns) + LR(c6 * cn)));
        m[9] = bf_q(LR(LR(sn * c10) + LR(c9 * cn)));
        m[10] = bf_q(LR(LR(ns * c9) + LR(c10 * cn)));
    } else {
        m[0] = bf_q(LR(LR(c0 * cn) + LR(ns * c2)));
        m[2] = bf_q(LR(LR(c2 * cn) + LR(c0 * sn)));
        m[4] = bf_q(LR(LR(ns * c6) + LR(c4 * cn)));
        m[6] = bf_q(LR(LR(c4 * sn) + LR(c6 * cn)));
        m[8] = bf_q(LR(LR(ns * c10) + LR(c8 * cn)));
        m[10] = bf_q(LR(LR(sn * c8) + LR(cn * c10)));
    }
}
/* the instance matrix of entry e from the base matrix base[12] (the stack top at the push) */
static inline __attribute__((always_inline)) void bf_matrix(const u8 *g, int p24, const uint32_t base[12], const bf_ent *e, uint32_t out[12]) {
    float m[12]; memcpy(m, base, 48);
    float fx, fy, fz;   /* the translate arguments as stored by fld / fstp dword (a NaN quiet) */
    { uint32_t u; u = e->pos[0]; memcpy(&fx, &u, 4); u = e->pos[1]; memcpy(&fy, &u, 4); u = e->pos[2]; memcpy(&fz, &u, 4); }
    if (__builtin_expect(&sa2v_r24x && sa2v_r24x >= 1 && p24, 1)) {
        m[3] = ((m[2] * fz) + ((m[0] * fx) + (m[1] * fy))) + m[3];
        m[7] = (((m[4] * fx) + (m[5] * fy)) + (m[6] * fz)) + m[7];
        m[11] = ((m[10] * fz) + ((fy * m[9]) + (fx * m[8]))) + m[11];
    } else {
        const double x = trig_quiet(fx), y = trig_quiet(fy), z = trig_quiet(fz);
        m[3] = bf_q(LR(LR(LR((double)m[2] * z) + LR(LR((double)m[0] * x) + LR((double)m[1] * y))) + (double)m[3]));
        m[7] = bf_q(LR(LR(LR(LR((double)m[4] * x) + LR((double)m[5] * y)) + LR((double)m[6] * z)) + (double)m[7]));
        m[11] = bf_q(LR(LR(LR((double)m[10] * z) + LR(LR(y * (double)m[9]) + LR(x * (double)m[8]))) + (double)m[11]));
    }
    if (MUT(2)) { if (e->ang_x) bf_rot(g, p24, m, 0, e->ang_x); if (e->ang_y) bf_rot(g, p24, m, 1, e->ang_y); }
    else { if (e->ang_y) bf_rot(g, p24, m, 1, e->ang_y); if (e->ang_x) bf_rot(g, p24, m, 0, e->ang_x); }
    memcpy(out, m, 48);
    if (MUT(1)) out[5] ^= 0x10u;
}

/* the context part (b) needs besides the entries: the callback's entry ESP and the registers of its caller */
typedef struct { uint32_t E0, ebx0, ebp0, esi0, edi0; int p24; } bf_ctx;
/* the inputs of one draw call as the translated code gives them (verify) */
typedef struct { uint32_t eax, ebx, ecx, edx, esi, edi, ebp, esp, arg, msp, tex, m[12]; uint8_t flag; } bf_cap;

/* the registers and stack argument at the draw of entry e (M = the pushed matrix address); writes nothing */
static inline void bf_draw_regs(const bf_ctx *c, const bf_ent *e, uint32_t M, uint32_t texh, bf_cap *r) {
    if (e->built) { r->eax = (e->frame + 3u * e->kind) << 4; r->ecx = texh; r->edx = e->frame; r->ebp = e->kind; }
    else { r->eax = e->frame; r->ecx = e->kind; r->edx = 0; /* set by the caller (the table word) */ r->ebp = e->node; }
    r->ebx = M; r->esi = e->model; r->edi = c->edi0; r->esp = c->E0 - 0x20u;
    uint32_t a = e->scale; if ((a & 0x7F800000u) == 0x7F800000u && (a & 0x007FFFFFu)) a |= 0x00400000u;   /* fld / fstp dword */
    if (MUT(3)) a += 1u;
    r->arg = a;
}

static uint32_t n_calls, n_native, n_bf, n_built, fb_cw, fb_more, fb_full, v_calls, v_draws, v_bad, v_miss, v_extra, v_first;
static uint64_t us_a, us_b;

/* ---- bfly_cull (run.cfg bfly_cull=0|1|2, host SA2V_BFLY_CULL): the cull decision of the stock chain, taken BEFORE the chain ------------------------------------
 * Vita m112: 256 butterflies a frame, ~190 of them culled by 0x42F640, each after the whole chain 0x716520 (radius * scale, njMultiMatrix by the scale matrix)
 * -> 0x42E6C0 (flag 0x100 of [0x25F02D8], radius > 0) -> 0x42F640 (njCalcPoint of the centre, six plane tests). bf_cull computes exactly that decision from the
 * instance matrix part (b) already has: the same single-precision operations in the same order (PC24: every x87 result is a float; the formulas are
 * sa2v_leafdirect.h's lfd_426e40 / lfd_426cc0 and the disassembly of 0x716520 / 0x42E6C0 / 0x42F640). 1 = the stock chain would cull; 0 = it would draw, or
 * not decided here (a non-finite or denormal value, the flag off, the 0x421320 map without its key 0 yet, a model without the usual shape): the chain runs.
 * A culled butterfly's chain leaves, besides dead stack frames: the scaled matrix in the pushed slot, [0x1A55844] = 0, the texlist word and the draw flag byte
 * (written here), the model radius unchanged, the matrix stack pointer unchanged. 0x42E6C0 also looks up key 0 in the map at [0x1AF10FC] (0x421320, an insert
 * the first time): the skip is taken only while that key is already there, so the lookup is a pure read.
 * 2 = verify: the decision is taken, the chain runs all the same, and whether it reached the polygon list is compared (BFLYCULL line: bad must be 0). */
int sa2v_bfly_cull;
extern int (*sa2v_rpk_cap)(const uint8_t *g, uint32_t model);   /* sa2v_rpk.c / sa2v_native_ninja2.c: the hook where 0x42D500 would walk the polygon list */
static uint32_t cu_n, cu_cull, cu_draw, cu_undec, cu_nokey, cu_skip, cu_v, cu_v_bad, cu_v_miss, cu_v_first, cu_seen;
static inline int cu_ok(float v) { uint32_t u; memcpy(&u, &v, 4); const uint32_t ex = u & 0x7F800000u; return ex != 0x7F800000u && (ex != 0 || !(u & 0x007FFFFFu)); }   /* finite, not denormal */
#pragma STDC FP_CONTRACT OFF
static inline __attribute__((always_inline)) int bf_cull(const u8 *g, const bf_ent *e, const uint32_t mm[12], uint32_t out[12]) {
    float a[12], o[12]; memcpy(a, mm, 48);
    const uint32_t model = e->model;
    const float r0 = ldf(g + model + 0x14), zero = ldf(g + 0x008AF004u);
    float sc; { uint32_t u = e->scale; if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u; memcpy(&sc, &u, 4); }
    const float r = r0 * sc;                                               /* 0x716520: [esi+14h] = r * scale */
    if (__builtin_expect(zero == 0.0f && cu_ok(sc), 1)) {
#if defined(__ARM_NEON)
        if (__builtin_expect(&sa2v_r24x && sa2v_r24x >= 1 && sa2v_bfly_cull == 1, 1)) {
            const float sv[4] = { sc, sc, sc, 1.0f };
            const float32x4_t vs = vld1q_f32(sv);
            vst1q_f32(o + 0, vmulq_f32(vld1q_f32(a + 0), vs));
            vst1q_f32(o + 4, vmulq_f32(vld1q_f32(a + 4), vs));
            vst1q_f32(o + 8, vmulq_f32(vld1q_f32(a + 8), vs));
        } else
#endif
        {
            /* neon2: M * diag(sc, sc, sc, 1) in 9 multiplies instead of 36 multiplies + 27 adds (+ 0.0f normalizes -0.0f as stock +0) */
            o[0] = a[0] * sc + 0.0f; o[1] = a[1] * sc + 0.0f; o[2]  = a[2]  * sc + 0.0f; o[3]  = a[3]  + 0.0f;
            o[4] = a[4] * sc + 0.0f; o[5] = a[5] * sc + 0.0f; o[6]  = a[6]  * sc + 0.0f; o[7]  = a[7]  + 0.0f;
            o[8] = a[8] * sc + 0.0f; o[9] = a[9] * sc + 0.0f; o[10] = a[10] * sc + 0.0f; o[11] = a[11] + 0.0f;
        }
    } else {
        float b[12]; for (int k = 0; k < 12; k++) b[k] = zero; b[0] = sc; b[5] = sc; b[10] = sc;
        for (int i = 0; i < 3; i++) {
            const float *pa = a + 4 * i;
            for (int j = 0; j < 4; j++) { float x = pa[1] * b[4 + j]; const float y = pa[0] * b[j]; x = x + y; const float z = b[8 + j] * pa[2]; o[4 * i + j] = x + z; }
            o[4 * i + 3] = o[4 * i + 3] + pa[3];
        }
    }
    memcpy(out, o, 48);
    if (!(rd32(g + 0x025F02D8u) & 0x100u)) return 0;                       /* 0x42E6C0: no cull without the flag */
    if (__builtin_expect(sa2v_bfly_cull == 1 && &sa2v_r24x && sa2v_r24x >= 1, 1)) {
        if (!cu_ok(r)) return -1;
        if (!(zero < r)) return 0;
        const float c0 = ldf(g + model + 8), c1 = ldf(g + model + 0x0C), c2 = ldf(g + model + 0x10);
        const float z = o[11] + ((o[8] * c0 + o[9] * c1) + o[10] * c2);
        if (!cu_ok(z)) return -1;
        const float A560 = ldf(g + 0x02670560u), A564 = ldf(g + 0x02670564u);
        const float d = r - z, t2 = (-z) - r;
        if (A564 >= d) return 1;
        if (A560 < t2) return 1;
        const float x = o[3] + ((o[1] * c1 + o[0] * c0) + o[2] * c2);
        const float K0 = ldf(g + 0x02670300u), A568 = ldf(g + 0x02670568u), A56C = ldf(g + 0x0267056Cu);
        if ((x - r) * K0 > A568 * d) return 1;
        if (A56C * d > K0 * (x + r)) return 1;
        const float y = o[7] + ((o[4] * c0 + o[5] * c1) + o[6] * c2);
        const float K4 = ldf(g + 0x02670304u), A570 = ldf(g + 0x02670570u), A574 = ldf(g + 0x02670574u);
        if (A570 * d < (y + r) * K4) return 1;
        if ((y - r) * K4 < d * A574) return 1;
        return 0;
    }
    if (!cu_ok(r) || !cu_ok(zero)) return -1;
    if (!(zero < r)) return 0;                                             /* ... or unless 0 < radius */
    for (int k = 0; k < 12; k++) if (!cu_ok(o[k])) return -1;
    const float c0 = ldf(g + model + 8), c1 = ldf(g + model + 0x0C), c2 = ldf(g + model + 0x10);
    /* neon2: evaluate Z planes first — early-out behind-camera / far-culled butterflies before computing X/Y frustum */
    float z = o[8] * c0 + o[9] * c1; z = z + o[10] * c2; z = o[11] + z;
    const float A560 = ldf(g + 0x02670560u), A564 = ldf(g + 0x02670564u);
    const float d = r - z, t2 = (-z) - r;
    if (!cu_ok(z) || !cu_ok(d) || !cu_ok(t2) || !cu_ok(A560) || !cu_ok(A564)) return -1;
    if (A564 >= d) return 1;        /* 42f673: near plane */
    if (A560 < t2) return 1;        /* 42f686: far plane */
    float x = o[1] * c1 + o[0] * c0; x = x + o[2] * c2; x = o[3] + x;
    const float K0 = ldf(g + 0x02670300u), A568 = ldf(g + 0x02670568u), A56C = ldf(g + 0x0267056Cu);
    const float p = (x - r) * K0, a8 = A568 * d, q = K0 * (x + r), bc = A56C * d;
    if (!cu_ok(x) || !cu_ok(p) || !cu_ok(a8) || !cu_ok(q) || !cu_ok(bc) || !cu_ok(K0) || !cu_ok(A568) || !cu_ok(A56C)) return -1;
    if (p > a8) return 1;           /* 42f6ca */
    if (bc > q) return 1;           /* 42f6fc */
    float y = o[4] * c0 + o[5] * c1; y = y + o[6] * c2; y = o[7] + y;
    const float K4 = ldf(g + 0x02670304u), A570 = ldf(g + 0x02670570u), A574 = ldf(g + 0x02670574u);
    const float u = (y + r) * K4, c7 = A570 * d, w = (y - r) * K4, e4 = d * A574;
    if (!cu_ok(y) || !cu_ok(u) || !cu_ok(c7) || !cu_ok(w) || !cu_ok(e4) || !cu_ok(K4) || !cu_ok(A570) || !cu_ok(A574)) return -1;
    if (c7 < u) return 1;           /* 42f729 */
    if (w < e4) return 1;           /* 42f75b */
    return 0;
}
/* ---- bfly_pre (run.cfg bfly_pre=0|1|2, host SA2V_BFLY_PRE; hunt-disp 2026-12-10, docs/HUNT_DISP_OFFLOAD_20261210.md s.7): a CONSERVATIVE pre-reject in
 * front of bf_matrix / bf_cull. Vita fix1207-hnpdl (ne_prof=2): 238 of 253 butterflies a frame are culled, each still paying ~4 us (stack window, the fused
 * instance matrix with its trig, the scale, the plane tests). The centre in view space is t_i + v_i, where t_i = base row i . pos + base[4i+3] (the translate
 * column: the rotations and the scale leave it alone) and |v_i| <= |scale| * |base row i| * |centre| (the rotations are orthonormal up to the trig tables'
 * rounding: x 1.001). bf_pre bounds x, y, z in double with a margin of 1e-5 x the magnitudes (each float step rounds by 6e-8 relative) and returns 1 only
 * when one of 0x42F640's six plane tests fires for EVERY value in those bounds, with a further 1e-5 margin: then the stock chain culls it (the six tests
 * are an OR). Preconditions as bf_cull's skip (flag 0x100, 0 < radius, [0x8AF004] = 0, cu_key0, the matrix stack above its floor) and all inputs finite.
 * A pre-rejected butterfly runs NOTHING (not even bf_cull's lasting writes): every write a culled or drawn butterfly leaves (the stack window, the pushed
 * slot top+30h, the texlist word, [1A55844], the draw flag byte, EAX) is written again by the next butterfly of the same call, so the LAST entry of a
 * call never takes the pre-reject and the memory after the call is the bfly_cull=1 memory (dead stack below ESP excepted, as bfly_cull=1).
 * 2 = verify: the pre decision is taken, nothing is skipped, and it is compared with bf_cull's (BFLYPRE line: bad = pre said culled, bf_cull said draws: must be 0). */
int sa2v_bfly_pre;
static const bf_ent *bf_last;            /* bf_draw: the last entry of the call (never pre-rejected); NULL outside bf_draw = no pre-reject */
static uint32_t pr_n, pr_hit, pr_skip, pr_v, pr_v_bad, pr_v_undec, pr_v_cull_missed, pr_v_first;
static inline int pr_finf(float v) { uint32_t u; memcpy(&u, &v, 4); return (u & 0x7FFFFFFFu) < 0x58635FA9u; }
static inline void pr_mulf(float a, float lo, float hi, float *o_lo, float *o_hi) { const float x = a * lo, y = a * hi; *o_lo = x < y ? x : y; *o_hi = x < y ? y : x; }
static inline int cu_key0(const u8 *g);
static struct {
    int valid, key0, m_valid;
    const u8 *basep;
    uint32_t raw_b[12], raw_flags;
    float b[3][4], bn[3];
    float A560, A564, A568, A56C, A570, A574, K0, K4;
} s_prc;
static struct { uint32_t model; float c0, c1, c2, cn; } s_cn_tab[16];
static void bf_pre_init(const u8 *g, const u8 *basep) {
    s_prc.valid = 0;
    const uint32_t fl = rd32(g + 0x025F02D8u);
    if (!(fl & 0x100u)) return;
    if (__builtin_expect(s_prc.m_valid && s_prc.basep == basep && s_prc.raw_flags == fl && memcmp(s_prc.raw_b, basep, 48) == 0, 1)) {
        s_prc.key0 = cu_key0(g);
        s_prc.valid = 1;
        return;
    }
    s_prc.m_valid = 0;
    s_prc.basep = basep;
    if (ldf(g + 0x008AF004u) != 0.0f) return;
    for (int i = 0; i < 3; i++) {
        const float b0 = ldf(basep + 16 * i), b1 = ldf(basep + 16 * i + 4), b2 = ldf(basep + 16 * i + 8), b3 = ldf(basep + 16 * i + 12);
        if (!pr_finf(b0) || !pr_finf(b1) || !pr_finf(b2) || !pr_finf(b3)) return;
        s_prc.b[i][0] = b0; s_prc.b[i][1] = b1; s_prc.b[i][2] = b2; s_prc.b[i][3] = b3;
        s_prc.bn[i] = (float)(__builtin_sqrt((double)b0 * b0 + (double)b1 * b1 + (double)b2 * b2) * 1.0015);
    }
    s_prc.A560 = ldf(g + 0x02670560u); s_prc.A564 = ldf(g + 0x02670564u); s_prc.A568 = ldf(g + 0x02670568u); s_prc.A56C = ldf(g + 0x0267056Cu);
    s_prc.A570 = ldf(g + 0x02670570u); s_prc.A574 = ldf(g + 0x02670574u); s_prc.K0 = ldf(g + 0x02670300u); s_prc.K4 = ldf(g + 0x02670304u);
    if (!pr_finf(s_prc.A560) || !pr_finf(s_prc.A564) || !pr_finf(s_prc.A568) || !pr_finf(s_prc.A56C) ||
        !pr_finf(s_prc.A570) || !pr_finf(s_prc.A574) || !pr_finf(s_prc.K0) || !pr_finf(s_prc.K4)) return;
    memcpy(s_prc.raw_b, basep, 48);
    s_prc.raw_flags = fl;
    s_prc.m_valid = 1;
    s_prc.key0 = cu_key0(g);
    s_prc.valid = 1;
}
/* Z-first conservative float32 pre-reject (1e-4f margin >> 6e-8f float rounding): early-outs behind-camera & far-culled butterflies in 3 muls + 3 adds */
static inline __attribute__((always_inline)) int bf_pre(const u8 *g, const bf_ent *e, const u8 *basep) {
    if (__builtin_expect(!s_prc.valid || s_prc.basep != basep, 0)) {
        bf_pre_init(g, basep);
        if (!s_prc.valid) return 0;
    } else if (__builtin_expect(!(rd32(g + 0x025F02D8u) & 0x100u), 0)) return 0;
    float sc; { uint32_t u = e->scale; if ((u & 0x7F800000u) == 0x7F800000u) return 0; memcpy(&sc, &u, 4); }
    const uint32_t model = e->model;
    const float R = ldf(g + model + 0x14) * sc;
    if (!(R > 0.0f) || !pr_finf(R)) return 0;
    float P0, P1, P2;
    memcpy(&P0, &e->pos[0], 4); memcpy(&P1, &e->pos[1], 4); memcpy(&P2, &e->pos[2], 4);
    if (!pr_finf(P0) || !pr_finf(P1) || !pr_finf(P2)) return 0;
    const float fc0 = ldf(g + model + 8), fc1 = ldf(g + model + 0x0C), fc2 = ldf(g + model + 0x10);
    float cn;
    const unsigned cs = (model >> 4) & 15u;
    if (__builtin_expect(s_cn_tab[cs].model == model && s_cn_tab[cs].c0 == fc0 && s_cn_tab[cs].c1 == fc1 && s_cn_tab[cs].c2 == fc2, 1)) {
        cn = s_cn_tab[cs].cn;
    } else {
        if (!pr_finf(fc0) || !pr_finf(fc1) || !pr_finf(fc2)) return 0;
        cn = (float)(__builtin_sqrt((double)fc0 * fc0 + (double)fc1 * fc1 + (double)fc2 * fc2) * 1.0002);
        s_cn_tab[cs].model = model; s_cn_tab[cs].c0 = fc0; s_cn_tab[cs].c1 = fc1; s_cn_tab[cs].c2 = fc2; s_cn_tab[cs].cn = cn;
    }
    const float asc_cn = (sc < 0.0f ? -sc : sc) * cn;
#define PR_GTF(a_lo, b_hi, ma, mb) ((a_lo) - (b_hi) > 1e-4f * ((ma) + (mb)) + 1e-20f)
    /* Z planes FIRST */
    const float zp0 = s_prc.b[2][0] * P0, zp1 = s_prc.b[2][1] * P1, zp2 = s_prc.b[2][2] * P2, zb3 = s_prc.b[2][3];
    const float zt = zp0 + zp1 + zp2 + zb3;
    const float zS = __builtin_fabsf(zp0) + __builtin_fabsf(zp1) + __builtin_fabsf(zp2) + __builtin_fabsf(zb3);
    const float zB = asc_cn * s_prc.bn[2];
    const float zm = 1e-4f * (zS + zB) + 1e-20f;
    const float zlo = zt - zB - zm, zhi = zt + zB + zm;
    const float md = 1e-4f * (R + __builtin_fabsf(zlo) + __builtin_fabsf(zhi));
    const float dl = R - zhi - md, dh = R - zlo + md;
    const float tl = -zhi - R - md;
    if (PR_GTF(s_prc.A564, dh, __builtin_fabsf(s_prc.A564), __builtin_fabsf(dh))) return 1;
    if (PR_GTF(tl, s_prc.A560, __builtin_fabsf(tl), __builtin_fabsf(s_prc.A560))) return 1;
    /* X planes SECOND */
    const float xp0 = s_prc.b[0][0] * P0, xp1 = s_prc.b[0][1] * P1, xp2 = s_prc.b[0][2] * P2, xb3 = s_prc.b[0][3];
    const float xt = xp0 + xp1 + xp2 + xb3;
    const float xS = __builtin_fabsf(xp0) + __builtin_fabsf(xp1) + __builtin_fabsf(xp2) + __builtin_fabsf(xb3);
    const float xB = asc_cn * s_prc.bn[0];
    const float xm = 1e-4f * (xS + xB) + 1e-20f;
    const float xlo = xt - xB - xm, xhi = xt + xB + xm;
    float pl, ph, al, ah, ql, qh, bl, bh;
    pr_mulf(s_prc.K0, xlo - R, xhi - R, &pl, &ph); pr_mulf(s_prc.A568, dl, dh, &al, &ah);
    if (PR_GTF(pl, ah, __builtin_fabsf(pl), __builtin_fabsf(ah))) return 1;
    pr_mulf(s_prc.K0, xlo + R, xhi + R, &ql, &qh); pr_mulf(s_prc.A56C, dl, dh, &bl, &bh);
    if (PR_GTF(bl, qh, __builtin_fabsf(bl), __builtin_fabsf(qh))) return 1;
    /* Y planes THIRD */
    const float yp0 = s_prc.b[1][0] * P0, yp1 = s_prc.b[1][1] * P1, yp2 = s_prc.b[1][2] * P2, yb3 = s_prc.b[1][3];
    const float yt = yp0 + yp1 + yp2 + yb3;
    const float yS = __builtin_fabsf(yp0) + __builtin_fabsf(yp1) + __builtin_fabsf(yp2) + __builtin_fabsf(yb3);
    const float yB = asc_cn * s_prc.bn[1];
    const float ym = 1e-4f * (yS + yB) + 1e-20f;
    const float ylo = yt - yB - ym, yhi = yt + yB + ym;
    float ul, uh, cl, ch, wl, wh, el, eh;
    pr_mulf(s_prc.K4, ylo + R, yhi + R, &ul, &uh); pr_mulf(s_prc.A570, dl, dh, &cl, &ch);
    if (PR_GTF(ul, ch, __builtin_fabsf(ul), __builtin_fabsf(ch))) return 1;
    pr_mulf(s_prc.K4, ylo - R, yhi - R, &wl, &wh); pr_mulf(s_prc.A574, dl, dh, &el, &eh);
    if (PR_GTF(el, wh, __builtin_fabsf(el), __builtin_fabsf(wh))) return 1;
#undef PR_GTF
    return 0;
}
static int cu_seen_fn(const uint8_t *g, uint32_t model) { (void)g; (void)model; cu_seen = 1; return 0; }   /* verify: the chain reached the polygon list */
static inline int cu_key0(const u8 *g) { const uint32_t head = rd32(g + 0x01AF10FCu); if (!head) return 0; const uint32_t lm = rd32(g + head); return lm && lm != head && !g[lm + 0x11u] && rd32(g + lm + 0x0Cu) == 0u; }
/* ---- bfly_prof=2: where one DRAWN butterfly's chain spends its time (the lead's question after Vita m115: ~55 us each) --------------------------------------
 * One chain in 16 is sampled with clock reads (sa2v_ne_prof_now: Vita ~0.7 us a read, calibrated in the line) at: start, after the instance matrix, 0x42D500 entry
 * (so far = 0x716520's radius / scale matrix, 0x42E6C0, the cull, 0x42D340), polygon list begin (so far = the engine's begin: NCE / vertex pass, the M' matrix),
 * polygon list end (state leaves, strip emission, front end), 0x42D500 exit, chain end; and around every backend draw call inside it (the record into the GXM
 * ring; the merge batch is flushed inside the sample so the call is seen). Only chains that reach the polygon list count. Line BFLYPROF. */
#include "sa2v_d3d9.h"
void (*sa2v_chain_prof)(int stage);
static uint64_t bp_t[8], bp_sum[8], bp_be, bp_be_sum, bp_cal; static uint32_t bp_n, bp_ctr, bp_be_n, bp_reads; static int bp_on;
static void (*bp_o_draw)(void *, const sa2v_gfx_state *, const sa2v_gfx_draw *); static void (*bp_o_up)(void *, const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, const void *, uint32_t);
static void bp_mark(int stage) { if (stage >= 2 && stage <= 5 && !bp_t[stage]) { bp_t[stage] = sa2v_ne_prof_now(); bp_reads++; } }
static void bp_draw(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) { const uint64_t t = sa2v_ne_prof_now(); if (bp_o_draw) bp_o_draw(c, st, d); bp_be += sa2v_ne_prof_now() - t; bp_be_n++; bp_reads += 2; }
static void bp_up(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) { const uint64_t t = sa2v_ne_prof_now(); if (bp_o_up) bp_o_up(c, st, d, v, vb, ix, ib); bp_be += sa2v_ne_prof_now() - t; bp_be_n++; bp_reads += 2; }
static void bf_one_(u8 *s, u8 *g, const bf_ctx *c, const bf_ent *e);
/* ---- bfly_setup (run.cfg bfly_setup=0|1|2, host SA2V_BFLY_SETUP): a butterfly that DRAWS goes straight to 0x42D340 / 0x42D500 -------------------------------
 * Vita m118 (BFLYPROF): 11.5 us of a drawn chain are 0x716520 (radius * scale, njMultiMatrix by the scale matrix), 0x42E6C0 (flag / radius tests), the cull 0x42F640
 * and their call glue, all of which bf_cull has just computed. With bf_cull's "draws" the chain is entered at 0x42D340 instead: the scaled radius and the scaled
 * matrix are written as 0x716520 leaves them, [0x1A55844] = 1, then 0x42D340 and 0x42D500 run with the stack pointer and the argument 0x42E6C0 gives them
 * (their frames are aligned from it), then [0x1A55844] = 0 and the radius is put back. Skipped besides dead frames: the 0x421320 lookup of key 0 (a pure read while
 * the key is in the map: required). 2 = verify: the stock chain runs and at its 0x42D500 entry the matrix, the radius, the flag, the stack pointer and the argument
 * are compared with what the fast path would have set (BFLYSETUP line: bad must be 0). */
int sa2v_bfly_setup;
int sa2v_bfly_capfast = 1;   /* run.cfg bfly_capfast (host SA2V_BFLY_CAPFAST): 1 = a butterfly captured for a packet (bfly_nat=2 + rpk) also takes the bfly_setup entry (rpk2 ran the whole stock chain up to the hook on main: Vita m112 main 285 vs 293 us a callback); 0 = as rpk2 */
static uint32_t su_capfast;
void *sub_42d340(void *, uint32_t, void *); void *sub_42d500(void *, uint32_t, void *);
static uint32_t su_fast, su_v, su_v_bad, su_v_first, su_nokey;
static struct { const u8 *s, *g; uint32_t M, model, E, rbits; const uint32_t *sm; int hit, bad; } su_x;
static void su_verify_cb(int stage) {
    if (stage != 6 || su_x.hit) return;
    su_x.hit = 1;
    const u8 *s = su_x.s, *g = su_x.g; const uint32_t esp = rd32(s + N_ESP);
    if (memcmp(g + su_x.M, su_x.sm, 48)) su_x.bad |= 1;
    if (rd32(g + su_x.model + 0x14) != su_x.rbits) su_x.bad |= 2;
    if (rd32(g + 0x01A55844u) != 1u) su_x.bad |= 4;
    if (esp != su_x.E - 0x60u) su_x.bad |= 8;
    if (rd32(g + esp + 4u) != su_x.model || rd32(s + N_ESI) != su_x.model) su_x.bad |= 16;
    if (rd32(g + A_MSP) != su_x.M) su_x.bad |= 32;
}
static uint32_t su_rbits(const u8 *g, const bf_ent *e) {   /* 0x716520: the radius * scale as stored (bf_cull's r) */
    const float r0 = ldf(g + e->model + 0x14); float sc; { uint32_t u = e->scale; if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu)) u |= 0x00400000u; memcpy(&sc, &u, 4); }
    const float r = r0 * sc; uint32_t b; memcpy(&b, &r, 4); return b;
}
static void bf_setup_fast(u8 *s, u8 *g, const bf_ent *e, uint32_t M, const uint32_t sm[12]) {
    const uint32_t E = rd32(s + N_ESP), model = e->model, r0 = rd32(g + model + 0x14), rb = su_rbits(g, e);
    wr32(g + model + 0x14, rb);
    memcpy(g + M, sm, 48);
    wr32(g + 0x01A55844u, 1);
    { float rf, zero = ldf(g + 0x008AF004u); memcpy(&rf, &rb, 4);   /* the scratch registers as the stock path has them at the 0x42D340 call (not read by it) */
      if ((rd32(g + 0x025F02D8u) & 0x100u) && zero < rf) { wr32(s + N_EAX, 0); wr32(s + N_ECX, model + 8u); wr32(s + N_EDX, E - 0x68u); }
      else { wr32(s + N_EAX, model); wr32(s + N_ECX, E - 0x30u); wr32(s + N_EDX, M + 0x30u); } }
    wr32(s + N_ESI, model);
    wr32(g + E - 0x5Cu, 0x0042E6FBu); wr32(s + N_ESP, E - 0x5Cu);
    sub_42d340(s, 0x42D340u, g);
    wr32(g + E - 0x5Cu, model); wr32(g + E - 0x60u, 0x0042E701u); wr32(s + N_ESP, E - 0x60u);
    sub_42d500(s, 0x42D500u, g);
    wr32(g + 0x01A55844u, 0);
    wr32(g + model + 0x14, r0);
    wr32(s + N_EAX, 0); wr32(s + N_ESI, model); wr32(s + N_ESP, E + 4u);
    su_fast++;
}
/* ---- mdl_fast (run.cfg mdl_fast=0|1|2, host SA2V_MDL_FAST): bfly_setup's pattern for EVERY caller of 0x716520 ----------------------------------------------
 * (Vita m120: bfly_setup DL +3.38 %.) 0x716520 = the scaled model draw (ESI = model, [esp+4] = scale, the matrix at [0x1A557FC]); host census on DL: LEAF 0x6475A0
 * 80 a frame, FLOWER 0x6458A0 20, 0x63FD00 6, the butterflies. sa2v_drawwrap.c's entry of 0x716520 asks here first (draw_wrap=1 only). bf_cull decides from the
 * entry state: culled = the scaled matrix written, [0x1A55844] = 0; draws = bf_setup_fast (0x42D340 / 0x42D500 entered directly). Registers at the return as the
 * stock chain leaves them: EAX 0, ECX = E - 4Ch (0x42E6C0's key local), EDX = the map node of key 0 (0x421320's result when the key is there: required, cu_key0;
 * the leftmost node), ESI / EDI / EBX / EBP unchanged, ESP = E + 4. Not reproduced: dead stack below ESP, x87 slot contents and the status word's condition codes.
 * Not decided (non-finite values, the map without key 0, x87 not PC24, a capture / profile hook armed): the stock chain.
 * 2 = verify: the stock chain runs; compared: whether it reached 0x42D500, the state there (matrix, radius, flag, stack, argument), and after it the matrix,
 * the radius, [0x1A55844] and EAX / ECX / EDX / ESP (MDLFAST line: BAD must be 0). */
/* ---- rv2f (run.cfg rv2f=0|1|2, host SA2V_RV2F; needs rv2=6, mdl_fast=1, dl_obj=1; docs/RV2_STAGE1.md "rv2f") -------------------------------------------------
 * Renderer v2 Stage 3: a DRAWN 0x716520 instance (every caller: the Dry Lagoon LEAF / FLOWER emitters 0x6475A0 / 0x6458A0 through objd, the swarm child 0x647CA0, ...)
 * whose stock chain would end in a Stage 2 serve is served WHOLE, decided before the chain: no 0x42D340, no 0x42D500, no 0x41B1F0 / 0x424050 / 0x41C740 / 0x421450 /
 * 0x426BF0 guest calls, no x86c frames. Every guest word the stock chain leaves (bf_setup_fast's chain with rv2=6) is written with its stock value:
 *   0x716520 / 0x42E6C0: the scaled matrix in the pushed slot M (bf_cull), the radius [model+14h] (scaled then restored: unchanged), [1A55844] = 1 then 0;
 *   0x42D340 (short path: [25F02D8] bit 100000h set): 174F604..174F63C (eleven dwords, three bytes), [1A55838] = 0, [19346DC] = 0, [1A5583C] = -1,
 *     0x1AF1160 = P = 0x426BF0(0x25F02A0) (twice), 0x424350(P) = dl_obj pending P + rs+328h = P; 0x41B1F0(1): [1A5579C] = 1 when byte [1A55709] = 0, then 0x424050 is a
 *     no-op (rs+644h clear and the slot's shader pair already the wrapper's cached pair: sa2v_landfold.c lf_shader_noop, checked before);
 *   0x42D500: 0x41C740 (model NOT in the map 0x1AF10FC: checked in C, the flag stays), the matrix push copy at M+30h (stack residue), NCE begin (SERVE), [19346DC] |= fbits,
 *     the pop, M' = 0x426BF0(stack top) pending, the rv2 serve (the same rv2_serve as rv2=6: front end puts, light rows, D2 items, its guest stores), M'' pending + rs+328h,
 *     NCE end; registers EAX 0 / ECX E-4Ch / EDX = the key-0 node (mdl_fast's), ESI model, ESP E+4. Dead stack frames are not written.
 * Anything not decided (not drawn, any gate) = the stock chain exactly as before (mdl_fast's bf_setup_fast or the stock chain). 2 = verify: the plan is made, the stock
 * chain runs, and every planned word + the dl_obj pending matrix + "the stock chain served the same entry and light way" are compared (RV2F line). Host census
 * (SA2V_RV2F_CEN=n, verify only, every n-th instance): the whole guest window before / after the stock chain; a changed word outside the plan, the serve's store set,
 * the stack window [E-1000h, E+8) and the runtime arena is "unexplained" (must be 0). Host mutants SA2V_RV2F_MUT: 1 0x1AF1160 not written, 2 the push residue not
 * written, 3 [19346DC] without fbits, 4 [1A5583C] not written, 5 one bit of M', 6 the matrix-stack pointer left at the push. */
int sa2v_rv2f;
extern uint32_t sa2v_rv2f_st[32];
int sa2v_rv2f_peek(const u8 *g, uint32_t model, uint32_t *fbits);
int sa2v_rv2f_commit(u8 *g, uint32_t model);
uint32_t sa2v_rv2f_served(void); int sa2v_rv2f_same(void); int sa2v_rv2f_serve_addr(uint32_t a);
int sa2v_rv2_draw_pending(u8 *g); void sa2v_nce_end(int tok); extern const void *sa2v_nce_cur_state; extern uint32_t sa2v_rv2_mx[4];
int sa2v_dlo_can(u8 *g, uint32_t rs); int sa2v_dlo_set(u8 *s, u8 *g, uint32_t rs, const uint32_t m[16]); int sa2v_dlo_pendm(uint32_t m[16]);
void sa2v_dlo_bf0(const uint32_t src12[12], uint32_t f004, uint32_t d16[16]); void sa2v_dlo_calc2(const uint32_t st[12], const uint32_t r0[16], uint32_t f004, uint32_t mp[16], uint32_t mpp[16]);
int sa2v_n2_rv2f_ok(void);
#ifndef __arm__
static int rv2f_mut, rv2f_cen;
#define RMUT(n) (rv2f_mut == (n))
#else
#define RMUT(n) 0
#endif
static inline int rv2f_in(uint32_t a) { return a >= 0x00400000u && a < 0x09FFFFC0u; }
/* 0x41C740's answer: 1 = the model is NOT in the map (the call stays flagged), 0 = in it or not decidable here (0x421CC0 lower_bound, 0x421450 find) */
static struct { uint32_t fc, head, root, sz, lm, rm, key; uint8_t ans; } s_ma_tab[16];
static int rv2f_map_absent(const u8 *g, uint32_t key) {
    const uint32_t head = rd32(g + 0x01AF10FCu);
    if (!rv2f_in(head) || !rd32(g + 0x01AF10E4u)) return 0;
    const uint32_t root = rd32(g + head + 4u), sz = rd32(g + 0x01AF1100u);
    const uint32_t lm = rd32(g + head), rm = rd32(g + head + 8u), fc = rd32(g + 0x0174B03Cu);
    const unsigned sl = ((key >> 4) ^ (key >> 12)) & 15u;
    if (__builtin_expect(s_ma_tab[sl].key == key && s_ma_tab[sl].fc == fc && s_ma_tab[sl].head == head &&
                         s_ma_tab[sl].root == root && s_ma_tab[sl].sz == sz && s_ma_tab[sl].lm == lm && s_ma_tab[sl].rm == rm, 1))
        return s_ma_tab[sl].ans;
    uint32_t lb = head, n = root;
    for (int i = 0; ; i++) {
        if (i > 64 || !rv2f_in(n)) return 0;
        if (g[n + 0x11u]) break;
        if (rd32(g + n + 0x0Cu) >= key) { lb = n; n = rd32(g + n); } else n = rd32(g + n + 8u);
    }
    const int ans = (lb == head || key < rd32(g + lb + 0x0Cu)) ? 1 : 0;
    s_ma_tab[sl].fc = fc; s_ma_tab[sl].head = head; s_ma_tab[sl].root = root; s_ma_tab[sl].sz = sz;
    s_ma_tab[sl].lm = lm; s_ma_tab[sl].rm = rm; s_ma_tab[sl].key = key; s_ma_tab[sl].ans = (uint8_t)ans;
    return ans;
}
/* 0x41B1F0(1) is a no-op apart from [1A5579C] (sa2v_landfold.c lf_shader_noop for eax 1) */
static int rv2f_shader_noop(const u8 *g) {
    if (g[0x01A55709u] && rd32(g + 0x01A5579Cu) != 1u) return 0;
    const uint32_t mm = rd32(g + 0x01AF1960u); if (mm > 7u) return 1;
    const uint32_t slot = 1u + mm, rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    if (!rv2f_in(rs) || !rv2f_in(dev) || g[rs + 0x644u] || !rv2f_in(rd32(g + dev))) return 0;
    if (rd32(g + rd32(g + dev) + 0xCCu) != 0x00867040u) return 0;
    const uint32_t rec = rd32(g + rs + 0x648u + 4u * slot), c = rd32(g + dev + 0x5Cu);
    if (!rv2f_in(rec) || !rv2f_in(c)) return 0;
    return rd32(g + rec + 0xECu) == rd32(g + c) && rd32(g + rec + 0xF4u) == rd32(g + c + 4u);
}
typedef struct { uint32_t model, E, M, rs, fbits, b709, P[16], m1[16], m2[16], sm[12], direct, esi0, lm, lp, L14[16]; } rv2f_plan;   /* direct: rv2d (rv2f_gap bit 4), entered at 0x42E6C0: ESI is the caller's (kept), ECX / EDX as 0x42E6C0 leaves them */
static const uint32_t rv2f_cw[][2] = { {0x0174F604u, 0}, {0x0174F610u, 4}, {0x0174F618u, 0}, {0x0174F620u, 0}, {0x0174F624u, 4}, {0x0174F62Cu, 0}, {0x01A55838u, 0},
    {0x0174F608u, 9}, {0x0174F60Cu, 1}, {0x0174F61Cu, 0xA}, {0x0174F630u, 0xB}, {0x0174F634u, 1}, {0x0174F638u, 5}, {0x01A5583Cu, 0xFFFFFFFFu} };   /* 0x42D340's constants (dwords) */
static const uint32_t rv2f_cb[3] = { 0x0174F614u, 0x0174F628u, 0x0174F63Cu };                                                              /* (bytes = 0) */
/* rv2f_gap bit 8: 0x42D340's long path ([25F02D8] bit 100000h clear; 0x42D42B..0x42D4E9), PC24 (mf_716520 / rd_42e6c0 gate the control word):
 *   L1 = {a,c,c,c, c,a,c,c, c,c,c,c}, L2 = {1,c,c,b, c,1,c,b, c,c,1,1} (a = [E9923C], c = [8AF004], b = [165DFD4], stored by fst: quiet),
 *   P' = 0x426E40(L1, [25F02A0]) ; L1' = 0x426E40(L2, P') ; 0x1AF14E0 = 0x426BF0(L1') ; [25F02D8] |= 100000h (the stack locals are dead).
 * Same arithmetic as sa2v_landfold.c lf_chain's A1 / B1 tail (sa2v_ninja2_mul34, float under PC24). Exact only while no product leaves the float normal range
 * (the x87's wider exponent): every input 0 or 2^-30 <= |x| <= 2^30 (then every product is in [2^-113, 2^92]; sums of normal floats round alike). Else refused. */
void sa2v_ninja2_mul34(const u8 *a12, const u8 *b12, u8 *o12, int p24);
extern uint32_t sa2v_rv2f_kor; extern int sa2v_rv2f_gap; extern uint32_t sa2v_rv2fg_st[24];
static inline int rv2f_lp_in(uint32_t u) { const uint32_t e = (u >> 23) & 0xFFu; return (u & 0x7FFFFFFFu) == 0u || (e >= 127u - 30u && e <= 127u + 29u); }
static int rv2f_lp_calc(const u8 *g, uint32_t o16[16]) {
    const uint32_t a = rd32(g + 0x00E9923Cu), c = rd32(g + 0x008AF004u), b = rd32(g + 0x0165DFD4u), one = 0x3F800000u;
    uint32_t v[12];
    if (!rv2f_lp_in(a) || !rv2f_lp_in(b) || !rv2f_lp_in(c)) return 0;
    for (int k = 0; k < 12; k++) { v[k] = rd32(g + 0x025F02A0u + 4u * k); if (!rv2f_lp_in(v[k])) return 0; }
    const uint32_t L1[12] = {a, c, c, c, c, a, c, c, c, c, c, c}, L2[12] = {one, c, c, b, c, one, c, b, c, c, one, one};
    uint32_t P1[12], L1b[12];
    sa2v_ninja2_mul34((const u8 *)L1, (const u8 *)v, (u8 *)P1, 1);
    sa2v_ninja2_mul34((const u8 *)L2, (const u8 *)P1, (u8 *)L1b, 1);
    sa2v_dlo_bf0(L1b, c, o16);
    return 1;
}
/* read-only: 1 = the stock chain of this drawn instance would end in a Stage 2 serve; fills the plan */
static int rv2f_decide(const u8 *s, const u8 *g, const bf_ent *e, uint32_t M, const uint32_t sm[12], rv2f_plan *p) {
    const uint32_t model = e->model;
    sa2v_rv2f_st[0]++;
    p->lp = 0;
    if (!(rd32(g + 0x025F02D8u) & 0x100000u)) { if (!(sa2v_rv2f_gap & 8) || !rv2f_lp_calc(g, p->L14)) { sa2v_rv2f_st[2]++; return 0; } p->lp = 1; if (RMUT(9)) p->L14[6] ^= 1u; }
    if (rd32(g + 0x01A55798u)) { sa2v_rv2f_st[3]++; return 0; }
    if (!rv2f_shader_noop(g)) { sa2v_rv2f_st[4]++; return 0; }
    if (!rv2f_map_absent(g, model)) { sa2v_rv2f_st[5]++; return 0; }
    if (M + 0x30u > rd32(g + 0x02670588u) || M < rd32(g + 0x0267053Cu) || !rv2f_in(M)) { sa2v_rv2f_st[6]++; return 0; }
    const uint32_t rs = rd32(g + 0x01A557BCu);
    if (!sa2v_dlo_can((u8 *)g, rs)) { sa2v_rv2f_st[7]++; return 0; }
    if (!sa2v_n2_rv2f_ok()) { sa2v_rv2f_st[20]++; return 0; }
    sa2v_rv2f_kor = p->lp ? 0x100000u : 0u;
    const int pk_ = sa2v_rv2f_peek(g, model, &p->fbits);
    sa2v_rv2f_kor = 0;
    if (!pk_) return 0;
    p->model = model; p->E = rd32(s + N_ESP); p->M = M; p->rs = rs; p->b709 = g[0x01A55709u]; p->direct = 0; p->esi0 = rd32(s + N_ESI); p->lm = 0;
    memcpy(p->sm, sm, 48);
    const uint32_t f004 = rd32(g + 0x008AF004u);
    static uint32_t s_p_src[12], s_p_f004, s_p_out[16]; static int s_p_ok;
    if (__builtin_expect(s_p_ok && s_p_f004 == f004 && memcmp(g + 0x025F02A0u, s_p_src, 48) == 0, 1)) {
        memcpy(p->P, s_p_out, 64);
    } else {
        memcpy(s_p_src, g + 0x025F02A0u, 48); s_p_f004 = f004;
        sa2v_dlo_bf0(s_p_src, f004, s_p_out);
        s_p_ok = 1;
        memcpy(p->P, s_p_out, 64);
    }
    sa2v_dlo_calc2(sm, p->P, f004, p->m1, p->m2);
    if (RMUT(5)) p->m1[5] ^= 1u;
    if (p->lp) sa2v_rv2fg_st[18]++;
    return 1;
}
/* rv2f=1: the chain as planned. 1 = done (registers as bf_setup_fast leaves them; mf_716520 sets ECX / EDX), 0 = not taken, nothing written */
static int rv2f_run(u8 *s, u8 *g, const rv2f_plan *p) {
    /* (the long path's words first: the stock order, before 0x42D500's nce_begin. If the commit is then refused, the stock chain runs and takes the short path:
       the same words result) */
    if (p->lp) { memcpy(g + 0x01AF14E0u, p->L14, 64); if (!RMUT(10)) wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) | 0x100000u); }
    const int tok = sa2v_rv2f_commit(g, p->model);
    if (!tok) return 0;
    sa2v_nce_cur_state = s;
    memcpy(g + p->M, p->sm, 48);
    wr32(g + 0x0174F604u, 0u); wr32(g + 0x0174F608u, 9u); wr32(g + 0x0174F60Cu, 1u);
    wr32(g + 0x0174F610u, 4u); g[0x0174F614u] = 0u;
    wr32(g + 0x0174F618u, 0u); wr32(g + 0x0174F61Cu, 0xAu);
    wr32(g + 0x0174F620u, 0u); wr32(g + 0x0174F624u, 4u); g[0x0174F628u] = 0u;
    wr32(g + 0x0174F62Cu, 0u); wr32(g + 0x0174F630u, 0xBu); wr32(g + 0x0174F634u, 1u);
    wr32(g + 0x0174F638u, 5u); g[0x0174F63Cu] = 0u;
    wr32(g + 0x01A55838u, 0u);
    if (!RMUT(4)) wr32(g + 0x01A5583Cu, 0xFFFFFFFFu);
    if (!RMUT(1)) memcpy(g + 0x01AF1160u, p->P, 64);
    /* (0x42D340: 0x424350(P) = pending P + rs+328h = P; both are replaced by the M-prime set below before anything can flush or read them: not written) */
    if (!p->b709) wr32(g + 0x01A5579Cu, 1u);
    if (!RMUT(2)) memcpy(g + p->M + 0x30u, p->sm, 48);
    wr32(g + 0x019346DCu, RMUT(3) ? 0u : p->fbits);
    wr32(g + A_MSP, RMUT(6) ? p->M + 0x30u : p->M);
    if (sa2v_dlo_set(s, g, p->rs, p->m1)) sa2v_rv2_mx[0]++;
    sa2v_rv2_draw_pending(g);
    sa2v_dlo_set(s, g, p->rs, p->m2);
    sa2v_nce_end(tok);
    wr32(g + 0x01A55844u, 0);
    wr32(s + N_EAX, 0); wr32(s + N_ESP, p->E + 4u);
    if (p->direct) { wr32(s + N_ECX, RMUT(8) ? p->E - 0x4Cu : p->E - 0x10u); wr32(s + N_EDX, p->lm); }   /* 0x42E6C0's key local [E-10h] (0x421320's ECX), the key-0 node */
    else wr32(s + N_ESI, p->model);
    sa2v_rv2f_st[1]++;
    if (p->lp) sa2v_rv2fg_st[19]++;
    return 1;
}
#ifndef __arm__
#include "sa2v_rt.h"
#include "sa2v_vtxjob.h"
static u8 *rv2f_snap; static uint32_t rv2f_cn;
/* host write trap (SA2V_RV2F_TRAP=1, census samples): who writes the words the census cannot explain. The candidate ranges are read-only during the stock chain; a store
   faults, is logged (thread, the guest function marker sa2v_cur_fn, address), its page is opened and the store retried. */
#include <signal.h>
#include <sys/mman.h>
#include <pthread.h>
static u8 *tr_g, *tr_pg; static pthread_t tr_main; static struct sigaction tr_old; static volatile int tr_on; static unsigned tr_shown;
extern volatile uint32_t sa2v_cur_fn;
static void tr_segv(int sig, siginfo_t *si, void *uc) {
    const uintptr_t a = (uintptr_t)si->si_addr;
    if (tr_on && tr_g && a >= (uintptr_t)tr_g + 0x00400000u && a < (uintptr_t)tr_g + SA2V_WINDOW_HI) {
        const uint32_t ga = (uint32_t)(a - (uintptr_t)tr_g);
        const int mn = pthread_equal(pthread_self(), tr_main);
        if (mn && tr_pg) tr_pg[(ga - 0x00400000u) >> 12] = 1;
        if (tr_shown < 4000u && getenv("SA2V_RV2F_TRAPLOG")) { tr_shown++; fprintf(stderr, "RV2FTRAP %08x %s fn %06x\n", ga, mn ? "main" : "other", sa2v_cur_fn); }
        mprotect((void *)(a & ~(uintptr_t)0xFFF), 4096, PROT_READ | PROT_WRITE);
        return;
    }
    if (tr_old.sa_flags & SA_SIGINFO) tr_old.sa_sigaction(sig, si, uc); else { signal(sig, SIG_DFL); raise(sig); }
}
static const uint32_t tr_rng[][2] = { {SA2V_WINDOW_LO, SA2V_ARENA_BASE}, {SA2V_ARENA_END, SA2V_WINDOW_HI} };   /* (the runtime arena stays writable: host-side runtime data) */
static void tr_arm(u8 *g, int on) {
    static int inst; if (!inst) { inst = 1; tr_main = pthread_self(); struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = tr_segv; sa.sa_flags = SA_SIGINFO | SA_NODEFER; sigaction(SIGBUS, &sa, &tr_old); sigaction(SIGSEGV, &sa, NULL); }
    tr_g = g; tr_on = on; if (!tr_pg) tr_pg = (u8 *)calloc((SA2V_WINDOW_HI - 0x00400000u) >> 12, 1); if (on && tr_pg) memset(tr_pg, 0, (SA2V_WINDOW_HI - 0x00400000u) >> 12);
    for (unsigned i = 0; i < sizeof tr_rng / sizeof tr_rng[0]; i++) mprotect(g + tr_rng[i][0], tr_rng[i][1] - tr_rng[i][0], on ? PROT_READ : (PROT_READ | PROT_WRITE));
}
static int rv2f_planned(const rv2f_plan *p, uint32_t a) {
    if (RMUT(7) && a - (p->M + 0x30u) < 0x30u) return 0;   /* (mutant 7: the census must then report the push residue) */
    if (a - p->M < 0x60u || a - 0x01AF1160u < 0x40u || a - (p->rs + 0x328u) < 0x40u) return 1;
    for (unsigned i = 0; i < sizeof rv2f_cw / sizeof rv2f_cw[0]; i++) if (a == rv2f_cw[i][0]) return 1;
    for (unsigned i = 0; i < 3; i++) if (a == (rv2f_cb[i] & ~3u)) return 1;
    return a == 0x019346DCu || a == 0x01A5579Cu || a == 0x01A55844u || a == A_MSP || a == p->model + 0x14u || sa2v_rv2f_serve_addr(a);
}
#endif
static void bf_setup_fast(u8 *s, u8 *g, const bf_ent *e, uint32_t M, const uint32_t sm[12]);
/* rv2f=2: the stock chain runs; the plan is compared with what it left */
typedef void *mf_gfn_(void *, uint32_t, void *); static mf_gfn_ *rd_stock;   /* rv2d verify: the stock 0x42E6C0 (nh_42e6c0) */
static uint32_t rv2f_verify(u8 *s, u8 *g, const bf_ent *e, uint32_t M, const uint32_t sm[12], const rv2f_plan *p) {
    const uint32_t r0 = rd32(g + p->model + 0x14u), n0 = sa2v_rv2f_served(), ret = rd32(g + p->E), a579c = rd32(g + 0x01A5579Cu);
    /* host mutants 1-4 / 6 in verify: the expected words become what the mutated run would leave (the value before the chain / 0 / the push pointer) */
    const uint32_t fl0 = rd32(g + 0x025F02D8u);
    uint32_t pre1160[16], prepush[12], pre583c = rd32(g + 0x01A5583Cu); memcpy(pre1160, g + 0x01AF1160u, 64); memcpy(prepush, g + p->M + 0x30u, 48);
#ifndef __arm__
    const int cen = rv2f_cen > 0 && (++rv2f_cn % (uint32_t)rv2f_cen) == 0u;
    const uint32_t LO = SA2V_WINDOW_LO, HI = SA2V_WINDOW_HI;
    /* (the vertex-job queue is drained first: ops posted by EARLIER draws would otherwise finish inside the window; ops the chain posts itself are drained before the compare) */
    if (cen) { if (sa2v_vj_hooks_p && sa2v_vj_hooks_p->sync) sa2v_vj_hooks_p->sync(); if (!rv2f_snap) rv2f_snap = (u8 *)malloc(HI - LO); if (rv2f_snap) memcpy(rv2f_snap, g + LO, HI - LO); }
#endif
#ifndef __arm__
    const int trap = cen && getenv("SA2V_RV2F_TRAP");
    if (trap) tr_arm(g, 1);
#endif
    if (p->direct) rd_stock(s, 0x42E6C0u, g); else bf_setup_fast(s, g, e, M, sm);
#ifndef __arm__
    if (trap) tr_arm(g, 0);
#endif
    uint32_t bad = 0, pm[16];
    if (memcmp(g + p->M, p->sm, 48)) bad |= 1u;
    if (memcmp(g + p->M + 0x30u, RMUT(2) ? prepush : p->sm, 48)) bad |= 2u;
    if (rd32(g + A_MSP) != (RMUT(6) ? p->M + 0x30u : p->M)) bad |= 4u;
    if (rd32(g + p->model + 0x14u) != r0 || rd32(g + 0x01A55844u) != 0u) bad |= 8u;
    /* (the serve's guest stores come after 0x42D340's constants in both paths: a constant word the serve also stores is the serve's value; checked by the serve's own verify, rv2=4) */
    for (unsigned i = 0; i < sizeof rv2f_cw / sizeof rv2f_cw[0]; i++) if (!sa2v_rv2f_serve_addr(rv2f_cw[i][0]) && rd32(g + rv2f_cw[i][0]) != ((RMUT(4) && rv2f_cw[i][0] == 0x01A5583Cu) ? pre583c : rv2f_cw[i][1])) bad |= 0x10u;
    for (unsigned i = 0; i < 3; i++) if (!sa2v_rv2f_serve_addr(rv2f_cb[i] & ~3u) && g[rv2f_cb[i]]) bad |= 0x10u;
    if (memcmp(g + 0x01AF1160u, RMUT(1) ? pre1160 : p->P, 64)) bad |= 0x20u;
    if (rd32(g + 0x019346DCu) != (RMUT(3) ? 0u : p->fbits)) bad |= 0x40u;
    if (rd32(g + 0x01A5579Cu) != (p->b709 ? a579c : 1u)) bad |= 0x80u;
    if (memcmp(g + p->rs + 0x328u, p->m2, 64)) bad |= 0x100u;
    if (!sa2v_dlo_pendm(pm) || memcmp(pm, p->m2, 64)) bad |= 0x200u;
    if (sa2v_rv2f_served() != n0 + 1u || !sa2v_rv2f_same()) { bad |= 0x400u; sa2v_rv2f_st[21]++; }
    if (rd32(s + N_EAX) != 0u || rd32(s + N_ESI) != (p->direct ? p->esi0 : p->model) || rd32(s + N_ESP) != p->E + 4u) bad |= 0x800u;
    if (p->lp && (memcmp(g + 0x01AF14E0u, p->L14, 64) || rd32(g + 0x025F02D8u) != (RMUT(10) ? fl0 : (fl0 | 0x100000u)))) bad |= 0x4000u;
    if (p->direct && (rd32(s + N_ECX) != (RMUT(8) ? p->E - 0x4Cu : p->E - 0x10u) || rd32(s + N_EDX) != p->lm)) bad |= 0x2000u;
    /* M' is not left anywhere by the stock chain (dropped after the draws): compared through the served draws' matrices by the host draw diff, and here by
       recomputing it from the stack residue (the stock chain's own stack top) */
    { uint32_t a1[16], a2[16], st[12]; for (int k = 0; k < 12; k++) st[k] = rd32(g + p->M + 0x30u + 4u * k); sa2v_dlo_calc2(st, p->P, rd32(g + 0x008AF004u), a1, a2); if (memcmp(a1, p->m1, 64)) bad |= 0x1000u; }
    if (bad) { if (!sa2v_rv2f_st[9]) sa2v_rv2f_st[19] = ret; sa2v_rv2f_st[9]++; sa2v_rv2f_st[16] |= bad; } else sa2v_rv2f_st[8]++;
    if (p->lp) { if (bad) { sa2v_rv2fg_st[21]++; sa2v_rv2fg_st[22] |= bad; } else sa2v_rv2fg_st[20]++; }
#ifndef __arm__
    if (cen && rv2f_snap) {
        if (sa2v_vj_hooks_p && sa2v_vj_hooks_p->sync) sa2v_vj_hooks_p->sync();
        sa2v_rv2f_st[17]++;
        const uint32_t E = p->E; static unsigned shown;
        for (uint32_t a = LO; a < HI; a += 4u) {
            if (trap && tr_pg && !tr_pg[(a - LO) >> 12]) { a |= 0xFFCu; continue; }   /* (trap census: only pages the main thread stored to) */
            if (*(const uint32_t *)(const void *)(rv2f_snap + (a - LO)) == rd32(g + a)) continue;
            if ((a >= E - 0x1000u && a < E + 8u) || (a >= SA2V_ARENA_BASE && a < SA2V_ARENA_END) || rv2f_planned(p, a)) continue;
            sa2v_rv2f_st[18]++;
            if (getenv("SA2V_RV2F_CENLOG") && shown < (unsigned)atoi(getenv("SA2V_RV2F_CENLOG"))) { shown++; fprintf(stderr, "RV2FCEN unexplained %08x: %08x -> %08x (caller %x model %x)\n", a, *(const uint32_t *)(const void *)(rv2f_snap + (a - LO)), rd32(g + a), ret, p->model); }
        }
        /* noise control: the same snapshot + compare with NO chain in between: words other threads (audio mix, job workers) write meanwhile. A page seen here is
           printed once (RV2FNOISE); tools/rv2/rv2f_cen.py removes those pages from the RV2FCEN words */
        static uint8_t *noise; if (!noise) noise = (uint8_t *)calloc((HI - LO) >> 12, 1);
        memcpy(rv2f_snap, g + LO, HI - LO);
        for (uint32_t a = LO; a < HI; a += 4u) if (*(const uint32_t *)(const void *)(rv2f_snap + (a - LO)) != rd32(g + a)) {
            const uint32_t pg = (a - LO) >> 12; if (noise && !noise[pg]) { noise[pg] = 1; fprintf(stderr, "RV2FNOISE page %08x\n", a & ~0xFFFu); } }
    }
#endif
    return bad;
}
/* ---- rv2f_gap (run.cfg rv2f_gap=0..15, host SA2V_RV2F_GAP; docs/RV2F_GAP.md): instances rv2f refused, served exactly. Bits: 1 no rv2ok gate, 2 first use of a model
 * in a display pass (the peek runs nce_begin's probe + hash), 4 rv2d = the rv2f plan entered at 0x42E6C0 (direct callers: the Sand Ocean vases 0x6576E0 ...),
 * 8 [25F02D8] bit 100000h clear: 0x42D340's long path planned natively (rv2f_lp_calc; host mutants SA2V_RV2F_MUT 9 one bit of 0x1AF14E0, 10 the bit not set).
 * RV2FG line: what the gap admitted, served, verify (rv2f=2) ok / BAD among those; rv2d calls / culled or undecided / decided / served / verify. */
int sa2v_rv2f_gap;
#ifndef __arm__
int sa2v_rv2fg_mut;   /* host SA2V_RV2FG_MUT: 1 the peek admits models on probation (verify: stock-serve-differs), RV2F mutant 8 = rv2d ECX */
#endif
uint32_t sa2v_rv2fg_st[24];   /* 0 gap-admitted (716520) 1 of those rv2ok-less 2 of those new-pass 3 served 4 verify ok 5 verify BAD 6 bad bits | 8 rv2d calls 9 culled / flag / undecided 10 not taken (decide) 11 decided 12 served 13 verify ok 14 verify BAD 15 bad bits 16 first bad caller 17 commit refused | bit 8 long path: 18 decided 19 served 20 verify ok 21 verify BAD 22 bad bits */
uint32_t sa2v_rv2f_gapk(void);
#ifndef __arm__
static void rg_first(const u8 *g, const char *what) { static unsigned n; if (n < 6) { n++; fprintf(stderr, "RV2FGFIRST %s at fc %u\n", what, rd32(g + 0x0174B03Cu)); } }
#define RG_FIRST(g, w) rg_first(g, w)
#else
#define RG_FIRST(g, w) ((void)0)
#endif
static void rg_note_verify(uint32_t bad, unsigned ok_i, uint32_t ret) { if (bad) { if (!sa2v_rv2fg_st[ok_i + 1]) sa2v_rv2fg_st[16] = ret; sa2v_rv2fg_st[ok_i + 1]++; sa2v_rv2fg_st[ok_i + 2] |= bad; } else sa2v_rv2fg_st[ok_i]++; }
void sa2v_rv2fg_line(char *b, size_t n) {
    const uint32_t *x = sa2v_rv2fg_st;
    snprintf(b, n, "RV2FG rv2f_gap %d rv2f %d: 716520 admitted %u (rv2ok-less %u new-pass %u) served %u verify ok %u BAD %u (bits %x) | rv2d 0x42E6C0: calls %u culled/undecided %u not taken %u decided %u served %u commit-refused %u verify ok %u BAD %u (bits %x, first caller %x) | 42D340 long path: decided %u served %u verify ok %u BAD %u (bits %x)",
             sa2v_rv2f_gap, sa2v_rv2f, x[0], x[1], x[2], x[3], x[4], x[5], x[6], x[8], x[9], x[10], x[11], x[12], x[17], x[13], x[14], x[15], x[16], x[18], x[19], x[20], x[21], x[22]);
}
#ifndef __arm__
/* host census SA2V_RV2F_CS=1: per (caller, model) drawn instances / served / reason (RV2FCS lines at exit); the nce-entry reason split by sa2v_rv2f_why */
static int rv2f_cs; static uint32_t rv2f_cs0[32]; extern int sa2v_rv2f_why;
typedef struct { uint32_t ret, model, n, why[32]; } rv2f_cse; static rv2f_cse rv2f_cst[4096]; static unsigned rv2f_csn;
static void rv2f_census_pre(void) { memcpy(rv2f_cs0, sa2v_rv2f_st, sizeof rv2f_cs0); sa2v_rv2f_why = 0; }
static void rv2f_census_dump(void) {
    uint32_t sub[16] = {0}; for (unsigned i = 0; i < rv2f_csn; i++) for (unsigned k = 0; k < 10; k++) sub[k] += rv2f_cst[i].why[16 + k];
    fprintf(stderr, "RV2FCS nce-entry split: scene %u no-entry %u BAD %u building %u lists %u probation %u newpass %u newpass-norv2ok %u samepass-norv2ok %u\n", sub[1], sub[2], sub[3], sub[4], sub[5], sub[6], sub[7], sub[8], sub[9]);
    for (unsigned i = 0; i < rv2f_csn; i++) { const rv2f_cse *c = &rv2f_cst[i];
        fprintf(stderr, "RV2FCS caller %06x model %08x drawn %u served %u flag100000 %u nce-entry %u [bad %u bld %u prob %u newpass %u np-norv2 %u sp-norv2 %u] key %u lw %u culled %u other %u\n", c->ret, c->model, c->n, c->why[1], c->why[2], c->why[11],
            c->why[16 + 3], c->why[16 + 4], c->why[16 + 6], c->why[16 + 7], c->why[16 + 8], c->why[16 + 9], c->why[13], c->why[14], c->why[30], c->n - c->why[1] - c->why[2] - c->why[11] - c->why[13] - c->why[14] - c->why[30]); }
}
static rv2f_cse *rv2f_census_post(const u8 *g, uint32_t ret, uint32_t model) {
    (void)g; rv2f_cse *c = NULL; for (unsigned i = 0; i < rv2f_csn; i++) if (rv2f_cst[i].ret == ret && rv2f_cst[i].model == model) { c = &rv2f_cst[i]; break; }
    if (!c) { if (rv2f_csn >= 4096) return NULL; c = &rv2f_cst[rv2f_csn++]; c->ret = ret; c->model = model; }
    c->n++; { static uint32_t tot; if (!(++tot % 4000u)) { fprintf(stderr, "RV2FCS dump at %u\n", tot); rv2f_census_dump(); } }
    for (unsigned k = 1; k < 16; k++) if (sa2v_rv2f_st[k] != rv2f_cs0[k]) c->why[k]++;
    if (sa2v_rv2f_st[11] != rv2f_cs0[11] && sa2v_rv2f_why < 16) c->why[16 + sa2v_rv2f_why]++;
    return c;
}
#endif
int sa2v_mdl_fast;
static uint32_t mf_n, mf_cull, mf_draw, mf_undec, mf_nokey, mf_v, mf_v_bad, mf_v_first, mf_v_bits;
typedef void *mf_gfn(void *, uint32_t, void *);
static int mf_716520(u8 *s, u8 *g, mf_gfn *stock) {
    { uint16_t cw; memcpy(&cw, s + N_CW, 2); if ((cw & 0xF00u) != 0) return 0; }
    if (sa2v_rpk_cap != NULL || sa2v_chain_prof != NULL) return 0;
    mf_n++;
    if (!cu_key0(g)) { mf_nokey++; return 0; }
    const uint32_t E = rd32(s + N_ESP), model = rd32(s + N_ESI), M = rd32(g + A_MSP), lm = rd32(g + rd32(g + 0x01AF10FCu));
    bf_ent e; memset(&e, 0, sizeof e); e.model = model; e.scale = rd32(g + E + 4u);
    uint32_t mm[12], sm[12]; memcpy(mm, g + M, 48);
    const int d = bf_cull(g, &e, mm, sm);
    if (d < 0) { mf_undec++; return 0; }
    if (sa2v_mdl_fast == 1) {
        if (d == 1) { memcpy(g + M, sm, 48); wr32(g + 0x01A55844u, 0); wr32(s + N_EAX, 0); wr32(s + N_ESP, E + 4u); mf_cull++; }
        else {
            rv2f_plan pl;
            /* (sums in 10 ns units) */
            /* rv2f=3 (sizing): decided, then the stock chain anyway, timed apart. Timed 1 in 64 (ns clock): [26]/[27] the decision of a decided instance, [22]/[23] its rv2f
             * run, [28]/[29] its stock chain (rv2f=3), [24]/[25] an instance not decided (or rv2f=0) whole */
            extern int sa2v_rv2_prof; const int tm = sa2v_rv2_prof && (mf_draw & 63u) == 0u; const uint64_t t0 = tm ? sa2v_ne_prof_now() : 0; uint64_t t1 = 0; int kind = 0;
#ifndef __arm__
            if (rv2f_cs) rv2f_census_pre();
#endif
            if (__builtin_expect(sa2v_rv2f != 0, 0) && rv2f_decide(s, g, &e, M, sm, &pl)) {
                if (tm) t1 = sa2v_ne_prof_now();
                const uint32_t gk = sa2v_rv2f_gap ? sa2v_rv2f_gapk() : 0u;
                if (gk) { sa2v_rv2fg_st[0]++; sa2v_rv2fg_st[1] += gk & 1u; sa2v_rv2fg_st[2] += (gk >> 1) & 1u; }
                if (sa2v_rv2f == 2) { const uint32_t vb = rv2f_verify(s, g, &e, M, sm, &pl); su_fast--; if (gk) rg_note_verify(vb, 4, rd32(g + E)); }
                else if (sa2v_rv2f == 3) { bf_setup_fast(s, g, &e, M, sm); su_fast--; kind = 2; }
                else if (!rv2f_run(s, g, &pl)) { bf_setup_fast(s, g, &e, M, sm); su_fast--; }
                else { kind = 1; if (gk) { sa2v_rv2fg_st[3]++; RG_FIRST(g, gk & 2u ? "716520 new-pass" : "716520 rv2ok-less"); } }
            } else { bf_setup_fast(s, g, &e, M, sm); su_fast--; }
#ifndef __arm__
            if (rv2f_cs) rv2f_census_post(g, rd32(g + E), model);
#endif
            if (tm) { const uint64_t t2 = sa2v_ne_prof_now();
                if (kind) { sa2v_rv2f_st[26] += (uint32_t)((t1 - t0) / 10u); sa2v_rv2f_st[27]++; sa2v_rv2f_st[kind == 1 ? 22 : 28] += (uint32_t)((t2 - t1) / 10u); sa2v_rv2f_st[kind == 1 ? 23 : 29]++; }
                else { sa2v_rv2f_st[24] += (uint32_t)((t2 - t0) / 10u); sa2v_rv2f_st[25]++; } }
            mf_draw++;
        }
        wr32(s + N_ECX, E - 0x4Cu); wr32(s + N_EDX, lm);
        return 1;
    }
    const uint32_t r0 = rd32(g + model + 0x14);
    su_x.s = s; su_x.g = g; su_x.M = M; su_x.model = model; su_x.E = E; su_x.rbits = su_rbits(g, &e); su_x.sm = sm; su_x.hit = 0; su_x.bad = 0;
    sa2v_chain_prof = su_verify_cb;
    stock(s, 0x716520u, g);
    sa2v_chain_prof = NULL;
    uint32_t bad = (uint32_t)su_x.bad;
    if (su_x.hit != (d == 0)) bad |= 0x100u;
    if (memcmp(g + M, sm, 48)) bad |= 0x200u;
    if (rd32(g + model + 0x14) != r0) bad |= 0x400u;
    if (rd32(g + 0x01A55844u) != 0u) bad |= 0x800u;
    if (rd32(s + N_EAX) != 0u) bad |= 0x1000u;
    if (rd32(s + N_ECX) != E - 0x4Cu) bad |= 0x2000u;
    if (rd32(s + N_EDX) != lm) bad |= 0x4000u;
    if (rd32(s + N_ESP) != E + 4u || rd32(s + N_ESI) != model) bad |= 0x8000u;
    mf_v++; if (d == 1) mf_cull++; else mf_draw++;
    if (bad) { if (!mf_v_bad) mf_v_first = rd32(g + E); mf_v_bad++; mf_v_bits |= bad; }
    return 1;
}
int (*sa2v_mdl_fast_hook)(u8 *, u8 *, mf_gfn *) = mf_716520;
/* rv2d (rv2f_gap bit 4): a guest call of 0x42E6C0 (EAX = the chunk model; the stack top matrix as is, no 0x716520 scale) whose stock run would draw and end in a
 * Stage 2 serve: the rv2f plan with sm = the current top matrix (bit-exact: the slot write is the same value), the same decision / commit / writes; 0x42E6C0's own
 * words: [1A55844] = 1 then 0 (rv2f_run), the key-0 lookup 0x421320 (a pure read while key 0 is in the map: cu_key0), ECX = its key local E-10h, EDX = the node,
 * EAX 0, ESI / EDI / EBX / EBP the caller's, ESP E+4. A culled (0x42F640) or undecided call, or anything not decided = the stock 0x42E6C0 exactly as before. */
static int rd_cull(const u8 *g, uint32_t model, const uint32_t mm[12]) {   /* bf_cull's 0x42E6C0 / 0x42F640 part with the matrix as is and the radius unscaled */
    float o[12]; memcpy(o, mm, 48);
    const float r = ldf(g + model + 0x14), zero = ldf(g + 0x008AF004u);
    if (!(rd32(g + 0x025F02D8u) & 0x100u)) return 0;
    if (!cu_ok(r) || !cu_ok(zero)) return -1;
    if (!(zero < r)) return 0;
    for (int k = 0; k < 12; k++) if (!cu_ok(o[k])) return -1;
    const float c0 = ldf(g + model + 8), c1 = ldf(g + model + 0x0C), c2 = ldf(g + model + 0x10);
    float z = o[8] * c0 + o[9] * c1; z = z + o[10] * c2; z = o[11] + z;
    const float A560 = ldf(g + 0x02670560u), A564 = ldf(g + 0x02670564u);
    const float d = r - z, t2 = (-z) - r;
    if (!cu_ok(z) || !cu_ok(d) || !cu_ok(t2) || !cu_ok(A560) || !cu_ok(A564)) return -1;
    if (A564 >= d) return 1;
    if (A560 < t2) return 1;
    float x = o[1] * c1 + o[0] * c0; x = x + o[2] * c2; x = o[3] + x;
    const float K0 = ldf(g + 0x02670300u), A568 = ldf(g + 0x02670568u), A56C = ldf(g + 0x0267056Cu);
    const float p = (x - r) * K0, a8 = A568 * d, q = K0 * (x + r), bc = A56C * d;
    if (!cu_ok(x) || !cu_ok(p) || !cu_ok(a8) || !cu_ok(q) || !cu_ok(bc) || !cu_ok(K0) || !cu_ok(A568) || !cu_ok(A56C)) return -1;
    if (p > a8) return 1;
    if (bc > q) return 1;
    float y = o[4] * c0 + o[5] * c1; y = y + o[6] * c2; y = o[7] + y;
    const float K4 = ldf(g + 0x02670304u), A570 = ldf(g + 0x02670570u), A574 = ldf(g + 0x02670574u);
    const float u = (y + r) * K4, c7 = A570 * d, w = (y - r) * K4, e4 = d * A574;
    if (!cu_ok(y) || !cu_ok(u) || !cu_ok(c7) || !cu_ok(w) || !cu_ok(e4) || !cu_ok(K4) || !cu_ok(A570) || !cu_ok(A574)) return -1;
    if (c7 < u) return 1;
    if (w < e4) return 1;
    return 0;
}
static int rd_42e6c0(u8 *s, u8 *g, mf_gfn *stock) {
    { uint16_t cw; memcpy(&cw, s + N_CW, 2); if ((cw & 0xF00u) != 0) return 0; }
    if (sa2v_rv2f != 1 && sa2v_rv2f != 2) return 0;
    if (sa2v_rpk_cap != NULL || sa2v_chain_prof != NULL || sa2v_mdl_fast != 1) return 0;
    sa2v_rv2fg_st[8]++;
    const uint32_t E = rd32(s + N_ESP), model = rd32(s + N_EAX), M = rd32(g + A_MSP);
    if (!rv2f_in(model)) { sa2v_rv2fg_st[9]++; return 0; }
    /* Wave 64B: NCE/rv2d ONLY serves vertex chunk type 0x23. Early-exit BEFORE cu_key0/rd_cull so type-0x29
     * models (45,583 debris/prop calls in MH!) never pay a wasted duplicate frustum cull + rv2f_decide. */
    const uint32_t vl0 = rd32(g + model);
    if (!rv2f_in(vl0) || (rd32(g + vl0) & 0xFFu) != 0x23u) { sa2v_rv2fg_st[10]++; return 0; }
    if (!cu_key0(g) || !rv2f_in(M)) { sa2v_rv2fg_st[9]++; return 0; }
    uint32_t mm[12]; memcpy(mm, g + M, 48);
#ifndef __arm__
    const uint32_t cs_ret = 0x80000000u | rd32(g + E);   /* (census: rv2d callers carry bit 31) */
#endif
    const int rc = rd_cull(g, model, mm);
    if (rc != 0) {
        sa2v_rv2fg_st[9]++;
#ifndef __arm__
        if (rv2f_cs) { rv2f_census_pre(); rv2f_cse *c = rv2f_census_post(g, cs_ret, model); if (c) c->why[30]++; }
#endif
        if (rc == 1 && sa2v_rv2f == 1) {
            /* Culled cleanly (exact same cull as nh_42e6c0): short-circuit without falling through to a second cull */
            wr32(g + 0x01A55844u, 0u);
            wr32(s + N_EAX, 0u);
            wr32(s + N_ESP, E + 4u);
            return 1;
        }
        return 0; }
    bf_ent e; memset(&e, 0, sizeof e); e.model = model;
    uint32_t snap[32]; memcpy(snap, sa2v_rv2f_st, sizeof snap);   /* (rv2d's decisions stay out of the RV2F line) */
    rv2f_plan pl;
#ifndef __arm__
    if (rv2f_cs) rv2f_census_pre();
#endif
    const int ok = rv2f_decide(s, g, &e, M, mm, &pl);
#ifndef __arm__
    uint32_t csd[32]; if (rv2f_cs) memcpy(csd, sa2v_rv2f_st, sizeof csd);
#define RD_CS(served_) do { if (rv2f_cs) { uint32_t k_[32]; memcpy(k_, sa2v_rv2f_st, sizeof k_); memcpy(sa2v_rv2f_st, csd, sizeof csd); sa2v_rv2f_st[1] = rv2f_cs0[1] + (served_); rv2f_census_post(g, cs_ret, model); memcpy(sa2v_rv2f_st, k_, sizeof k_); } } while (0)
#else
#define RD_CS(served_) ((void)0)
#endif
    memcpy(sa2v_rv2f_st, snap, sizeof snap);
    if (!ok) { sa2v_rv2fg_st[10]++; RD_CS(0); return 0; }
    pl.direct = 1; pl.lm = rd32(g + rd32(g + 0x01AF10FCu));
    sa2v_rv2fg_st[11]++;
    if (sa2v_rv2f == 2) { rd_stock = (mf_gfn_ *)stock; const uint32_t vb = rv2f_verify(s, g, &e, M, mm, &pl); memcpy(sa2v_rv2f_st, snap, sizeof snap); rg_note_verify(vb, 13, rd32(g + E)); RD_CS(1); return 1; }
    const int r = rv2f_run(s, g, &pl);
    memcpy(sa2v_rv2f_st, snap, sizeof snap);
    if (!r) { sa2v_rv2fg_st[17]++; RD_CS(0); return 0; }
    sa2v_rv2fg_st[12]++; RG_FIRST(g, "rv2d"); RD_CS(1);
    return 1;
}
int (*sa2v_rv2d_hook)(u8 *, u8 *, mf_gfn *) = rd_42e6c0;
/* (b): one entry through the stock draw chain */
static void bf_one(u8 *s, u8 *g, const bf_ctx *c, const bf_ent *e) {
    if (__builtin_expect(sa2v_bfly_prof != 2, 1) || (++bp_ctr & 15u) || sa2v_chain_prof || e->built) { bf_one_(s, g, c, e); return; }
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d) { bf_one_(s, g, c, e); return; }
    if (!bp_cal) { uint64_t a0 = sa2v_ne_prof_now(), a1 = a0; for (int k = 0; k < 64; k++) a1 = sa2v_ne_prof_now(); bp_cal = (a1 - a0) / 64u + 1u; }
    sa2v_d3d9_pm_flush(d);
    memset(bp_t, 0, sizeof bp_t); bp_be = 0; bp_on = 1;
    bp_o_draw = d->be.draw; bp_o_up = d->be.draw_up; d->be.draw = bp_draw; d->be.draw_up = bp_up; sa2v_chain_prof = bp_mark;
    bp_t[0] = sa2v_ne_prof_now();
    bf_one_(s, g, c, e);
    sa2v_d3d9_pm_flush(d);
    bp_t[6] = sa2v_ne_prof_now();
    sa2v_chain_prof = NULL; d->be.draw = bp_o_draw; d->be.draw_up = bp_o_up; bp_on = 0;
    if (bp_t[2] && bp_t[3] && bp_t[4] && bp_t[5] && bp_t[1]) {
        bp_sum[0] += bp_t[1] - bp_t[0]; bp_sum[1] += bp_t[2] - bp_t[1]; bp_sum[2] += bp_t[3] - bp_t[2]; bp_sum[3] += bp_t[4] - bp_t[3]; bp_sum[4] += bp_t[5] - bp_t[4]; bp_sum[5] += bp_t[6] - bp_t[5];
        bp_sum[6] += bp_t[6] - bp_t[0]; bp_be_sum += bp_be; bp_n++;
    }
}
static void bf_one_(u8 *s, u8 *g, const bf_ctx *c, const bf_ent *e) {
    const uint32_t E0 = c->E0;
    {
        const uint32_t ms = rd32(g + A_MSP), M = ms + 0x30u;
        uint32_t mm[12];
        if (__builtin_expect(M > rd32(g + A_MSLIM), 0)) {   /* stack full: this butterfly through the translated 0x647CA0 (frame E0 - 0Ch) */
            fb_full++;
            wr32(g + E0 - 4u, c->esi0); wr32(g + E0 - 8u, e->node); wr32(g + E0 - 0x0Cu, 0x647B46u);
            wr32(s + N_ESP, E0 - 0x0Cu); wr32(s + N_ESI, e->node); wr32(s + N_EBX, c->ebx0); wr32(s + N_EBP, c->ebp0); wr32(s + N_EDI, c->edi0);
            __remill_function_call(s, 0x647CA0u, g);
            MARK(0x647B30u);
            return;
        }
        int pr_d = 0, pr_t = 0;
        if (__builtin_expect(sa2v_bfly_pre != 0 && bf_last && e != bf_last && !e->built && sa2v_bfly_cull == 1 && ms >= rd32(g + A_MSBASE), 1)) {
            pr_n++; pr_t = 1; pr_d = bf_pre(g, e, g + ms);
            if (__builtin_expect(pr_d, 1)) { pr_hit++; if (sa2v_bfly_pre == 1 && s_prc.key0) { pr_skip++; cu_n++; cu_cull++; cu_skip++; return; } }   /* nothing written: the next entry rewrites it all */
        }
        /* the stack window as 0x647B30 / 0x647CA0 leave it at the draw: [E0-4] ESI push, [E0-8] the argument slot (= frame), [E0-0Ch]
         * return to 0x647B46, [E0-10h..-18h] EBX EBP ESI pushes, [E0-1Ch] the scale argument (over z), [E0-20h] the draw's return
         * address (over y), [E0-24h] x, [E0-28h] njTranslate's return address */
        wr32(g + E0 - 4u, c->esi0); wr32(g + E0 - 8u, e->frame); wr32(g + E0 - 0x0Cu, 0x647B46u);
        wr32(g + E0 - 0x10u, c->ebx0); wr32(g + E0 - 0x14u, c->ebp0); wr32(g + E0 - 0x18u, e->node);
        lfd_st(g, E0 - 0x24u, ldf((const u8 *)&e->pos[0])); wr32(g + E0 - 0x28u, 0x647D02u);
        { uint32_t base[12]; memcpy(base, g + ms, 48); bf_matrix(g, c->p24, base, e, mm); }
        if (__builtin_expect(bp_on, 0)) { bp_t[1] = sa2v_ne_prof_now(); bp_reads++; }
        int cu_pred = -2;
        uint32_t sm[12];
        if (__builtin_expect((sa2v_bfly_cull | sa2v_bfly_setup) != 0, 0) && !e->built) {
            cu_n++; cu_pred = bf_cull(g, e, mm, sm);
            if (cu_pred == 1) cu_cull++; else if (cu_pred == 0) cu_draw++; else cu_undec++;
            if (__builtin_expect(sa2v_bfly_pre == 2, 0) && pr_t) {
                if (pr_d) { pr_v++; if (cu_pred == 0) { pr_v_bad++; if (!pr_v_first) pr_v_first = e->node; } else if (cu_pred < 0) pr_v_undec++; }
                else if (cu_pred == 1) pr_v_cull_missed++;
            }
            if (cu_pred == 1 && sa2v_bfly_cull == 1 && ms >= rd32(g + A_MSBASE)) {
                if (cu_key0(g)) {   /* the chain would only cull: its lasting writes, no chain */
                    memcpy(g + M, sm, 48);
                    wr32(g + rd32(g + A_TEXH) + 0x20u, e->tex);
                    g[A_DFLAG] = 0; wr32(g + 0x01A55844u, 0);
                    wr32(s + N_EAX, ms);
                    cu_skip++;
                    return;
                }
                cu_nokey++;
            }
        }
        memcpy(g + M, mm, 48); wr32(g + A_MSP, M);
        const uint32_t texh = rd32(g + A_TEXH);
        wr32(g + texh + 0x20u, e->tex);
        bf_cap r; bf_draw_regs(c, e, M, texh, &r);
        wr32(g + E0 - 0x1Cu, r.arg);
        g[A_DFLAG] = 1;
        wr32(s + N_EAX, r.eax); wr32(s + N_EBX, r.ebx); wr32(s + N_ECX, r.ecx); wr32(s + N_ESI, r.esi); wr32(s + N_EDI, r.edi);
        wr32(s + N_EBP, r.ebp); wr32(s + N_ESP, r.esp);
        uint32_t ebx_after;
        if (e->built) {
            wr32(s + N_EDX, r.edx); wr32(g + E0 - 0x20u, 0x647D69u);
            __remill_function_call(s, 0x693860u, g);
            ebx_after = M;
            n_built++;
        } else {
            wr32(s + N_EDX, rd32(g + T_MDL + 4u * e->kind)); wr32(g + E0 - 0x20u, 0x647D81u);
            if (__builtin_expect(sa2v_bfly_setup != 0, 0) && cu_pred == 0 && (sa2v_rpk_cap == NULL || (sa2v_bfly_setup == 1 && sa2v_bfly_capfast)) && sa2v_chain_prof == NULL && ms >= rd32(g + A_MSBASE)) {   /* rpk4: under the packet capture hook too (the hook sits in 0x42D500, which the fast path enters the same way) */
                if (!cu_key0(g)) { su_nokey++; sub_716520(s, 0x716520u, g); }
                else if (sa2v_bfly_setup == 1) {
                    rv2f_plan pl_;
                    if (sa2v_rpk_cap != NULL) { su_capfast++; bf_setup_fast(s, g, e, M, sm); }
                    else if (!(__builtin_expect(sa2v_rv2f == 1, 1) && rv2f_decide(s, g, e, M, sm, &pl_) && rv2f_run(s, g, &pl_)))
                        bf_setup_fast(s, g, e, M, sm);
                }
                else {   /* verify */
                    su_x.s = s; su_x.g = g; su_x.M = M; su_x.model = e->model; su_x.E = rd32(s + N_ESP); su_x.rbits = su_rbits(g, e); su_x.sm = sm; su_x.hit = 0; su_x.bad = 0;
                    sa2v_chain_prof = su_verify_cb; sub_716520(s, 0x716520u, g); sa2v_chain_prof = NULL;
                    if (su_x.hit) { su_v++; if (su_x.bad) { su_v_bad++; if (!su_v_first) su_v_first = (uint32_t)su_x.bad << 24 | (e->node & 0xFFFFFFu); } }
                }
            } else
            if (__builtin_expect(sa2v_bfly_cull == 2 && cu_pred >= 0 && sa2v_rpk_cap == NULL, 0)) {
                cu_seen = 0; sa2v_rpk_cap = cu_seen_fn; sub_716520(s, 0x716520u, g); sa2v_rpk_cap = NULL;
                cu_v++;
                if (cu_pred == 1 && cu_seen) { cu_v_bad++; if (!cu_v_first) cu_v_first = e->node; }   /* decided "culled", the chain drew: the dangerous direction */
                else if (cu_pred == 0 && !cu_seen) cu_v_miss++;                                      /* decided "draws", the chain culled */
            } else
            sub_716520(s, 0x716520u, g);
            ebx_after = rd32(g + A_MSP);
        }
        MARK(0x647B30u);
        const uint32_t p = ebx_after - 0x30u;
        g[A_DFLAG] = 0;
        if (p >= rd32(g + A_MSBASE)) wr32(g + A_MSP, p);
        wr32(s + N_EAX, p);
    }
}
int sa2v_bfly_batch = 1;   /* rv1214ae: contiguous same-kind flock UP batching in view space (100% draw-order-exact) */
extern int sa2v_nce_tiny_get(uint32_t model, const uint8_t **tv_out, const uint16_t **ti_out, uint32_t *nvtx_out, uint32_t *nexp_out) __attribute__((weak));
extern int sa2v_rv2_draw_pending_up(u8 *g, const uint8_t *vtx, uint32_t nverts, uint32_t n_inst) __attribute__((weak));
static uint64_t bf_batch_runs, bf_batch_flies, bf_batch_tiny_miss, bf_batch_singles;

/* rv1215c + Wave 14: cross-callback butterfly coalescing + Core 2 R_BFLY_UP offload + nce_tiny cache */
typedef struct { const uint8_t *tv; const uint16_t *ti; uint32_t nexp; float sm[12]; } bf_gpu_inst_t;
extern int sa2v_rv2_draw_pending_bfly(u8 *g, const void *insts, uint32_t nverts, uint32_t n_inst) __attribute__((weak));
typedef struct { bf_ent ent; uint32_t sm[12]; const uint8_t *tv; const uint16_t *ti; uint16_t nvtx, nexp; } bf_acc_vis_t;
#define BF_ACC_MAX 192u
static struct {
    bf_acc_vis_t vis[BF_ACC_MAX];
    unsigned nv;
    bf_ctx c;
    uint32_t ms;
    uint32_t base[12];
} bf_acc;
static struct { uint32_t scene, model; const uint8_t *tv; const uint16_t *ti; uint16_t nvtx, nexp; } bf_tiny_c[16];
unsigned sa2v_bfly_acc_nv = 0;
int sa2v_bfly_defer_ok = 0;

#if defined(__ARM_NEON)
static inline void bf_xform_vtx_c(float32x4_t c0, float32x4_t c1, float32x4_t c2, float32x4_t c3, const u8 *src24, u8 *dst24) {
    float x, y, z;
    memcpy(&x, src24, 4); memcpy(&y, src24 + 4, 4); memcpy(&z, src24 + 8, 4);
    float32x4_t v = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(c3, c0, x), c1, y), c2, z);
    float out[4];
    vst1q_f32(out, v);
    memcpy(dst24, out, 12);
    memcpy(dst24 + 12, src24 + 12, 12);
}
#else
static inline void bf_xform_vtx(const float m[12], const u8 *src24, u8 *dst24) {
    float x, y, z;
    memcpy(&x, src24, 4); memcpy(&y, src24 + 4, 4); memcpy(&z, src24 + 8, 4);
    const float vx = m[0] * x + m[1] * y + m[2] * z + m[3];
    const float vy = m[4] * x + m[5] * y + m[6] * z + m[7];
    const float vz = m[8] * x + m[9] * y + m[10] * z + m[11];
    memcpy(dst24, &vx, 4); memcpy(dst24 + 4, &vy, 4); memcpy(dst24 + 8, &vz, 4);
    memcpy(dst24 + 12, src24 + 12, 12);
}
#endif

void sa2v_bfly_flush(void *state, void *memory) {
    if (!bf_acc.nv) return;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const unsigned nv = bf_acc.nv;
    bf_acc.nv = 0;
    sa2v_bfly_acc_nv = 0;
    const bf_ctx c = bf_acc.c;
    const uint32_t ms = bf_acc.ms, M = ms + 0x30u;
    static const int rr[8] = { N_EAX, N_EBX, N_ECX, N_EDX, N_ESI, N_EDI, N_EBP, N_ESP };
    uint32_t sv[8];
    for (int i = 0; i < 8; i++) sv[i] = rd32(s + rr[i]);
    uint8_t ord[BF_ACC_MAX];
    if (nv >= 3u) {
        /* Wave 34A: O(nv) 4-bucket scatter instead of O(nv^2) nested scan */
        uint8_t bk[4][BF_ACC_MAX]; uint16_t bkn[4] = {0, 0, 0, 0};
        const uint32_t last_kind = bf_acc.vis[nv - 1u].ent.kind & 3u;
        for (unsigned i = 0; i < nv; i++) {
            const uint32_t k = bf_acc.vis[i].ent.kind & 3u;
            bk[k][bkn[k]++] = (uint8_t)i;
        }
        unsigned gn = 0;
        for (unsigned k = 0; k < 4u; k++) if (k != last_kind && bkn[k]) { memcpy(ord + gn, bk[k], bkn[k]); gn += bkn[k]; }
        if (bkn[last_kind]) { memcpy(ord + gn, bk[last_kind], bkn[last_kind]); gn += bkn[last_kind]; }
    } else {
        for (unsigned i = 0; i < nv; i++) ord[i] = (uint8_t)i;
    }
    static u8 bf_up[2048u * 24u] __attribute__((aligned(16)));
    static bf_gpu_inst_t bf_insts[BF_ACC_MAX];
    static const uint32_t bf_id16[16] = {
        0x3F800000u, 0u, 0u, 0u,  0u, 0x3F800000u, 0u, 0u,
        0u, 0u, 0x3F800000u, 0u,  0u, 0u, 0u, 0x3F800000u
    };
    const uint32_t E0 = c.E0, texh = rd32(g + A_TEXH);
    unsigned a = 0;
    while (a < nv) {
        const uint32_t kind = bf_acc.vis[ord[a]].ent.kind;
        unsigned b = a;
        uint32_t exact_nv = 0;
        while (b < nv) {
            const bf_acc_vis_t *vb = &bf_acc.vis[ord[b]];
            if (vb->ent.kind != kind || !vb->tv || vb->nexp < 3u) break;
            uint32_t nxt = exact_nv;
            if (nxt > 0u) { nxt += 2u; if (nxt & 1u) nxt++; }
            nxt += vb->nexp;
            if (nxt > 2048u) break;
            exact_nv = nxt;
            b++;
        }
        if (b == a) {
            bf_batch_singles++;
            bf_one(s, g, &c, &bf_acc.vis[ord[a]].ent);
            a++;
            continue;
        }
        const bf_acc_vis_t *va = &bf_acc.vis[ord[a]];
        const bf_acc_vis_t *vl = &bf_acc.vis[ord[b - 1u]];
        const bf_ent *e0 = &va->ent;
        const bf_ent *el = &vl->ent;
        wr32(g + E0 - 4u, c.esi0); wr32(g + E0 - 8u, e0->frame); wr32(g + E0 - 0x0Cu, 0x647B46u);
        wr32(g + E0 - 0x10u, c.ebx0); wr32(g + E0 - 0x14u, c.ebp0); wr32(g + E0 - 0x18u, e0->node);
        lfd_st(g, E0 - 0x24u, ldf((const u8 *)&e0->pos[0])); wr32(g + E0 - 0x28u, 0x647D02u);
        wr32(g + A_MSP, M);
        wr32(g + texh + 0x20u, e0->tex);
        bf_cap r; bf_draw_regs(&c, e0, M, texh, &r);
        wr32(g + E0 - 0x1Cu, r.arg); g[A_DFLAG] = 1;
        wr32(s + N_EAX, r.eax); wr32(s + N_EBX, r.ebx); wr32(s + N_ECX, r.ecx); wr32(s + N_ESI, r.esi); wr32(s + N_EDI, r.edi);
        wr32(s + N_EBP, r.ebp); wr32(s + N_ESP, r.esp);
        wr32(s + N_EDX, rd32(g + T_MDL + 4u * kind)); wr32(g + E0 - 0x20u, 0x647D81u);
        rv2f_plan pl;
        if (!rv2f_decide(s, g, e0, M, va->sm, &pl)) {
            wr32(g + A_MSP, ms); g[A_DFLAG] = 0;
            for (unsigned k = a; k < b; k++) bf_one(s, g, &c, &bf_acc.vis[ord[k]].ent);
            a = b;
            continue;
        }
        if (pl.lp) { memcpy(g + 0x01AF14E0u, pl.L14, 64); wr32(g + 0x025F02D8u, rd32(g + 0x025F02D8u) | 0x100000u); }
        const int tok = sa2v_rv2f_commit(g, pl.model);
        if (!tok) {
            wr32(g + A_MSP, ms); g[A_DFLAG] = 0;
            for (unsigned k = a; k < b; k++) bf_one(s, g, &c, &bf_acc.vis[ord[k]].ent);
            a = b;
            continue;
        }
        sa2v_nce_cur_state = s;
        memcpy(g + pl.M, vl->sm, 48);
        wr32(g + 0x0174F604u, 0u); wr32(g + 0x0174F608u, 9u); wr32(g + 0x0174F60Cu, 1u);
        wr32(g + 0x0174F610u, 4u); g[0x0174F614u] = 0u;
        wr32(g + 0x0174F618u, 0u); wr32(g + 0x0174F61Cu, 0xAu);
        wr32(g + 0x0174F620u, 0u); wr32(g + 0x0174F624u, 4u); g[0x0174F628u] = 0u;
        wr32(g + 0x0174F62Cu, 0u); wr32(g + 0x0174F630u, 0xBu); wr32(g + 0x0174F634u, 1u);
        wr32(g + 0x0174F638u, 5u); g[0x0174F63Cu] = 0u;
        wr32(g + 0x01A55838u, 0u); wr32(g + 0x01A5583Cu, 0xFFFFFFFFu);
        memcpy(g + 0x01AF1160u, pl.P, 64);
        if (!pl.b709) wr32(g + 0x01A5579Cu, 1u);
        memcpy(g + pl.M + 0x30u, vl->sm, 48);
        wr32(g + 0x019346DCu, pl.fbits);
        wr32(g + A_MSP, pl.M);
        if (sa2v_dlo_set(s, g, pl.rs, bf_id16)) sa2v_rv2_mx[0]++;
        if (&sa2v_rv2_draw_pending_bfly) {
            const uint32_t cnt = b - a;
            for (uint32_t i = 0; i < cnt; i++) {
                const bf_acc_vis_t *vk = &bf_acc.vis[ord[a + i]];
                bf_insts[i].tv = vk->tv; bf_insts[i].ti = vk->ti; bf_insts[i].nexp = vk->nexp;
                memcpy(bf_insts[i].sm, vk->sm, 48);
            }
            sa2v_rv2_draw_pending_bfly(g, bf_insts, exact_nv, cnt);
        } else {
            uint32_t out_nv = 0;
            for (unsigned k = a; k < b; k++) {
                const bf_acc_vis_t *vk = &bf_acc.vis[ord[k]];
                float fm[12]; memcpy(fm, vk->sm, 48);
                u8 v0_tmp[24];
#if defined(__ARM_NEON)
                const float32x4_t c0 = { fm[0], fm[4], fm[8], 0.0f };
                const float32x4_t c1 = { fm[1], fm[5], fm[9], 0.0f };
                const float32x4_t c2 = { fm[2], fm[6], fm[10], 0.0f };
                const float32x4_t c3 = { fm[3], fm[7], fm[11], 0.0f };
                bf_xform_vtx_c(c0, c1, c2, c3, vk->tv + (uint32_t)vk->ti[0] * 24u, v0_tmp);
#else
                bf_xform_vtx(fm, vk->tv + (uint32_t)vk->ti[0] * 24u, v0_tmp);
#endif
                if (out_nv > 0u) {
                    memcpy(bf_up + out_nv * 24u, bf_up + (out_nv - 1u) * 24u, 24); out_nv++;
                    memcpy(bf_up + out_nv * 24u, v0_tmp, 24); out_nv++;
                    if (out_nv & 1u) { memcpy(bf_up + out_nv * 24u, v0_tmp, 24); out_nv++; }
                }
                memcpy(bf_up + out_nv * 24u, v0_tmp, 24); out_nv++;
                for (uint32_t j = 1u; j < vk->nexp; j++) {
#if defined(__ARM_NEON)
                    bf_xform_vtx_c(c0, c1, c2, c3, vk->tv + (uint32_t)vk->ti[j] * 24u, bf_up + out_nv * 24u);
#else
                    bf_xform_vtx(fm, vk->tv + (uint32_t)vk->ti[j] * 24u, bf_up + out_nv * 24u);
#endif
                    out_nv++;
                }
            }
            sa2v_rv2_draw_pending_up(g, bf_up, out_nv, b - a);
        }
        sa2v_dlo_set(s, g, pl.rs, pl.m2);
        sa2v_nce_end(tok);
        wr32(g + 0x01A55844u, 0);
        wr32(s + N_EAX, ms); wr32(s + N_ESP, pl.E + 4u); wr32(s + N_ESI, el->model);
        wr32(g + A_MSP, ms); g[A_DFLAG] = 0;
        bf_batch_runs++; bf_batch_flies += (b - a);
        sa2v_rv2f_st[1] += (b - a);
        a = b;
    }
    for (int i = 0; i < 8; i++) wr32(s + rr[i], sv[i]);
}

/* (b): draw entries [0, n) */
static void bf_draw(u8 *s, u8 *g, const bf_ctx *c, const bf_ent *e, unsigned n) {
    s_prc.valid = 0;
    const uint32_t ms = rd32(g + A_MSP), M = ms + 0x30u;
    if (n >= 1 && sa2v_bfly_pre != 0 && sa2v_bfly_cull == 1) {
        if (ms >= rd32(g + A_MSBASE)) bf_pre_init(g, g + ms);
    }
    /* rv1214ae + rv1215c: cross-callback flock-batched path for Dry Lagoon butterflies */
    if (__builtin_expect(sa2v_bfly_batch == 1 && n >= 1 && sa2v_bfly_setup == 1 && sa2v_bfly_cull == 1 && sa2v_rv2f == 1 &&
        sa2v_rpk_cap == NULL && sa2v_chain_prof == NULL && &sa2v_nce_tiny_get != NULL && &sa2v_rv2_draw_pending_up != NULL &&
        ms >= rd32(g + A_MSBASE) && M <= rd32(g + A_MSLIM) && cu_key0(g), 1)) {
        uint32_t base[12]; memcpy(base, g + ms, 48);
        if (bf_acc.nv && (bf_acc.ms != ms || memcmp(bf_acc.base, base, 48) != 0)) sa2v_bfly_flush(s, g);
        const uint32_t sc = rd32(g + 0x0174B040u);
        bf_acc_vis_t vis[96]; unsigned nv = 0; int ok_all = 1;
        for (unsigned i = 0; i < n; i++) {
            if (i + 2u < n) __builtin_prefetch(&e[i + 2u], 0, 0);
            const bf_ent *ei = &e[i];
            if (ei->built) { ok_all = 0; break; }
            if (sa2v_bfly_pre == 1 && s_prc.valid && s_prc.key0 && bf_pre(g, ei, g + ms)) {
                pr_n++; pr_hit++; pr_skip++; cu_n++; cu_cull++; cu_skip++;
                continue;
            }
            uint32_t mm[12], sm[12];
            bf_matrix(g, c->p24, base, ei, mm);
            cu_n++;
            const int cp = bf_cull(g, ei, mm, sm);
            if (cp == 1) { cu_cull++; cu_skip++; continue; }
            if (cp < 0 || nv >= 96u) { ok_all = 0; break; }
            cu_draw++;
            bf_acc_vis_t *v = &vis[nv++];
            v->ent = *ei;
            memcpy(v->sm, sm, 48);
            const unsigned tc = (ei->model >> 4) & 15u;
            if (__builtin_expect(bf_tiny_c[tc].tv && bf_tiny_c[tc].model == ei->model && bf_tiny_c[tc].scene == sc, 1)) {
                v->tv = bf_tiny_c[tc].tv; v->ti = bf_tiny_c[tc].ti;
                v->nvtx = bf_tiny_c[tc].nvtx; v->nexp = bf_tiny_c[tc].nexp;
            } else {
                uint32_t nvtx = 0, nexp = 0;
                if (!sa2v_nce_tiny_get(ei->model, &v->tv, &v->ti, &nvtx, &nexp) || !v->tv || nexp < 3u) {
                    v->tv = NULL; v->ti = NULL; v->nvtx = 0; v->nexp = 0; bf_batch_tiny_miss++;
                    ok_all = 0; break;
                }
                v->nvtx = (uint16_t)nvtx; v->nexp = (uint16_t)nexp;
                bf_tiny_c[tc].scene = sc; bf_tiny_c[tc].model = ei->model;
                bf_tiny_c[tc].tv = v->tv; bf_tiny_c[tc].ti = v->ti;
                bf_tiny_c[tc].nvtx = v->nvtx; bf_tiny_c[tc].nexp = v->nexp;
            }
        }
        if (ok_all) {
            if (nv == 0) {
                if (!bf_acc.nv) {
                    const bf_ent *el = &e[n - 1u];
                    uint32_t mm[12], sm[12];
                    bf_matrix(g, c->p24, base, el, mm);
                    bf_cull(g, el, mm, sm);
                    memcpy(g + M, sm, 48);
                    wr32(g + rd32(g + A_TEXH) + 0x20u, el->tex);
                    g[A_DFLAG] = 0; wr32(g + 0x01A55844u, 0);
                    wr32(s + N_EAX, ms);
                }
                s_prc.valid = 0;
                return;
            }
            if (bf_acc.nv + nv > BF_ACC_MAX) sa2v_bfly_flush(s, g);
            if (!bf_acc.nv) { bf_acc.c = *c; bf_acc.ms = ms; memcpy(bf_acc.base, base, 48); }
            memcpy(&bf_acc.vis[bf_acc.nv], vis, nv * sizeof vis[0]);
            bf_acc.nv += nv;
            sa2v_bfly_acc_nv = bf_acc.nv;
            s_prc.valid = 0;
            if (!sa2v_bfly_defer_ok) sa2v_bfly_flush(s, g);
            return;
        }
        if (bf_acc.nv) sa2v_bfly_flush(s, g);
    } else if (bf_acc.nv) {
        sa2v_bfly_flush(s, g);
    }
    bf_last = n ? e + n - 1 : NULL;
    for (unsigned i = 0; i < n; i++, e++) bf_one(s, g, c, e);
    bf_last = NULL;
    s_prc.valid = 0;
}

/* ---- (c) bfly_nat=2: the draws on the packet thread (sa2v_rpk.h, chunk replay) --------------------------------------------------------------------------------
 * In list order: the first butterflies are drawn inline through the stock chain and RECORDED until every model the rest of the list uses has a representative;
 * from there every butterfly runs the stock chain only up to the polygon list (matrix, cull, 0x42D340, the 0x42D500 prologue): the capture hook takes its matrix
 * into a packet entry and the list (state leaves, strips, draws) is not walked. The packet is spliced after the last capture; the LAST captured butterfly is then
 * drawn inline (rule R3: it leaves the stock exit state), by running its chain again without the hook. When the packet is refused (or rpk=2 verify) every
 * captured butterfly is drawn inline that way, in order. rpk off / busy: bf_draw (= mode 1). */
#include "sa2v_rpk.h"
int  sa2v_dlo_peek(uint32_t m[16], uint32_t fbm[16], int *p24);
void sa2v_dlo_regs(const uint32_t m[16], int p24, const uint32_t fbm[16], uint32_t t1[16], uint32_t t2[16]);
typedef struct { const sa2v_rpk_rep *rep; uint32_t p24, m[16], fb[16]; } bf_pk;
#define BF_SLOTS 12            /* packets that can be in flight (a packet's slot is busy until the GXM thread has played its splice) */
#define BF_MODELS 16
static int bf_gids[BF_SLOTS], bf_ngid = -1, bf_gid = -1, bf_cap_hit, bf_cap_closed; static const sa2v_rpk_rep *bf_cap_rep;
/* the frame's representatives: one per (model, texlist), recorded from the first instance of it that draws in this frame + pass; two tables, alternating by
 * frame, so a drawer still reading the last frame's keeps valid entries; a table is reused only when every slot is idle */
static struct { uint32_t model, tex; int state; } bf_mod[BF_MODELS]; static unsigned bf_nmod; static sa2v_rpk_rep *bf_tab[2]; static int bf_cur; static uint32_t bf_fr = ~0u, bf_pass = ~0u; static int bf_tab_ok;
static uint32_t pk_calls, pk_inline_n, pk_cap_n, pk_culled, pk_tail, pk_redraw, pk_nomodel, pk_closed, pk_multi, pk_noslot, pk_packets, pk_tabbusy, pk_recs; static uint64_t pk_us, pk_frames, pk_us_off; static uint32_t pk_calls_off;
static int bf_drawer(struct sa2v_d3d9 *dev, const uint8_t *g, const sa2v_rpk_hdr *h, const void *entries) {
    (void)dev; (void)g;
    const bf_pk *k = (const bf_pk *)entries;
    for (uint32_t i = 0; i < h->n; i++, k++) {
        uint32_t t1[16], t2[16];
        sa2v_dlo_regs(k->m, (int)k->p24, k->fb, t1, t2);
        (void)sa2v_rpk_replay(k->rep, k->rep->st.tex[0], (const float *)(const void *)t1, (const float *)(const void *)t2, (const float *)(const void *)t1);
    }
    return 0;
}
/* two recorded draws of the same model have the same state apart from the instance registers (VS c0-3 / c12-15, PS c100-103) and the dead lanes (PS c0.yzw,
 * VS c155.yzw): the test that the frame's representatives still hold at the start of a later callback */
static int bf_same_state(const sa2v_rpk_rep *a, const sa2v_rpk_rep *b) {
    const sa2v_gfx_state *x = &a->st, *y = &b->st;
    if (memcmp(&a->g, &b->g, sizeof a->g) || a->vb != b->vb || a->ib != b->ib || memcmp(a->v, b->v, a->vb) || memcmp(a->ix, b->ix, a->ib)) return 0;
    if (memcmp(x->rs, y->rs, sizeof x->rs) || memcmp(x->ss, y->ss, sizeof x->ss) || memcmp(x->tex, y->tex, sizeof x->tex)) return 0;
    if (x->decl != y->decl || x->vs != y->vs || x->ps != y->ps || x->fvf != y->fvf || memcmp(x->rt, y->rt, sizeof x->rt) || x->ds != y->ds || memcmp(&x->vp, &y->vp, sizeof x->vp) || memcmp(&x->scissor, &y->scissor, sizeof x->scissor)) return 0;
    if (!a->g.up && (memcmp(x->stream, y->stream, sizeof x->stream) || x->indices != y->indices)) return 0;
    if (memcmp(x->vsf[4], y->vsf[4], 8u * 16u) || memcmp(x->vsf[16], y->vsf[16], (155u - 16u) * 16u + 4u) || memcmp(x->vsf[156], y->vsf[156], sizeof x->vsf - 156u * 16u)) return 0;
    if (memcmp(x->psf[0], y->psf[0], 4u) || memcmp(x->psf[1], y->psf[1], 99u * 16u) || memcmp(x->psf[104], y->psf[104], sizeof x->psf - 104u * 16u)) return 0;
    if (memcmp(x->vsi, y->vsi, sizeof x->vsi) || memcmp(x->psi, y->psi, sizeof x->psi) || memcmp(x->vsb, y->vsb, sizeof x->vsb) || memcmp(x->psb, y->psb, sizeof x->psb)) return 0;
    return 1;
}
int sa2v_bfly_xframe = 1;   /* run.cfg bfly_xframe= / host SA2V_BFLY_XFRAME: 1 = the representatives outlive the frame while each callback's probe still equals its model's (a still camera: almost nothing is recorded again) */
static sa2v_rpk_rep bf_probe; static uint32_t pk_probe_ok, pk_probe_reset, pk_probe_new, pk_first;
/* the open packet's captured butterflies (indices into the callback's entries), for the tail / the inline redraw */
static uint16_t bf_capi[BF_MAX]; static unsigned bf_ncap; static struct { u8 *s, *g; const bf_ctx *c; const bf_ent *e; } bf_x;
/* close the open packet at this position of the stream. tail = 1: the last captured butterfly is drawn inline instead (the callback's end, rule R3).
 * Not spliced (rpk=2 verify, refused, nothing left): every captured butterfly is drawn inline here, in order. */
static void bf_close(int tail) {
    if (bf_gid < 0) return;
    const int gid = bf_gid; bf_gid = -1;
    if (!bf_ncap) { sa2v_rpk_abandon(gid); sa2v_rpk_end(gid); return; }
    if (tail) sa2v_rpk_pop(gid);
    const int sp = sa2v_rpk_submit(gid, bf_x.g, 0u);
    sa2v_rpk_cap = NULL;
    if (sp) { pk_packets++; if (tail) { bf_one(bf_x.s, bf_x.g, bf_x.c, &bf_x.e[bf_capi[bf_ncap - 1]]); pk_tail++; } }
    else for (unsigned k = 0; k < bf_ncap; k++) { bf_one(bf_x.s, bf_x.g, bf_x.c, &bf_x.e[bf_capi[k]]); pk_redraw++; }
    bf_ncap = 0;
    sa2v_rpk_end(gid);
}
static int bf_open(u8 *g) {
    for (int k = 0; k < bf_ngid; k++) if (sa2v_rpk_idle(bf_gids[k])) { if (sa2v_rpk_begin(bf_gids[k], g)) { bf_gid = bf_gids[k]; bf_ncap = 0; return 1; } sa2v_rpk_end(bf_gids[k]); return 0; }
    pk_noslot++;
    return 0;
}
static int bf_cap_fn(const uint8_t *g, uint32_t model) {
    (void)model; (void)g;
    uint32_t m[16], fb[16]; int p24; bf_pk *k;
    if (bf_gid < 0 || !sa2v_dlo_peek(m, fb, &p24) || !(k = (bf_pk *)sa2v_rpk_add(bf_gid))) {
        /* cannot capture this one. Nothing may be drawn or closed from inside its call chain: the list is skipped all the same, and the caller closes the
         * packet and runs this butterfly again inline once the chain has returned (order kept). */
        bf_cap_closed = 1; pk_closed++;
        return 1;
    }
    k->rep = bf_cap_rep; k->p24 = (uint32_t)p24; memcpy(k->m, m, 64); memcpy(k->fb, fb, 64);
    bf_cap_hit = 1;
    return 1;
}
static void bf_draw_rpk(u8 *s, u8 *g, const bf_ctx *c, const bf_ent *e, unsigned n) {
    if (bf_ngid < 0) {
        static const sa2v_rpk_desc d = { "butterflies", bf_drawer, sizeof(bf_pk), 256u, 131072u, 0u, "VS c40.z / c52.y on a group-first draw (1 in 1011 groups)", 0u };
        bf_ngid = 0; for (int k = 0; k < BF_SLOTS; k++) { const int id = sa2v_rpk_register(&d); if (id < 0) break; bf_gids[bf_ngid++] = id; }
        bf_tab[0] = malloc(BF_MODELS * sizeof(sa2v_rpk_rep)); bf_tab[1] = malloc(BF_MODELS * sizeof(sa2v_rpk_rep));
        if (!bf_tab[0] || !bf_tab[1]) bf_ngid = 0;
    }
    pk_calls++;
    extern int sa2v_rpk;
    const uint64_t t0 = sa2v_ne_prof_now();
    if (!bf_ngid || !sa2v_rpk || n < 2u) { bf_draw(s, g, c, e, n); pk_us_off += sa2v_ne_prof_now() - t0; pk_calls_off++; return; }
    { const uint32_t fr = rd32(g + 0x01A5578Cu), pass = g[0x025EFEE0u];
      if (fr != bf_fr || pass != bf_pass) {   /* a new frame / pass: the representatives start again, in the other table if nobody can still be reading it */
          if (fr != bf_fr) pk_frames++;
          bf_fr = fr; bf_pass = pass;
          if (sa2v_bfly_xframe) bf_tab_ok = 1;   /* the table is kept across frames and passes: every callback's probe decides whether it still holds */
          else {
          bf_nmod = 0; bf_tab_ok = 1;
          for (int k = 0; k < bf_ngid; k++) if (!sa2v_rpk_idle(bf_gids[k])) bf_tab_ok = 0;   /* (conservative: any packet still in flight keeps both tables) */
          if (bf_tab_ok) bf_cur ^= 1; else pk_tabbusy++;
          }
      } }
    if (!bf_tab_ok) { bf_draw(s, g, c, e, n); pk_inline_n += n; pk_us += sa2v_ne_prof_now() - t0; return; }
    bf_x.s = s; bf_x.g = g; bf_x.c = c; bf_x.e = e; bf_gid = -1; bf_ncap = 0; bf_cap_closed = 0;
    int can_open = 1, first_done = 0;
    for (unsigned i = 0; i < n; i++) {
        unsigned k; for (k = 0; k < bf_nmod; k++) if (bf_mod[k].model == e[i].model && bf_mod[k].tex == e[i].tex) break;
        if (!first_done) {
            /* the callback's FIRST drawn butterfly is always inline and never a representative (the first draw after another kind of draw can differ: VS c40.z /
             * c52.y). It is recorded all the same, as the PROBE: equal to its model's representative = the frame's table still holds for this callback; not equal,
             * or no representative of its model yet = the table starts again (measured: VS c49.w moved between two callbacks of one frame in 6 of 466 passes). */
            const int recd = !e[i].built && sa2v_rpk_rec_begin_to(&bf_probe, 1u);
            bf_one(s, g, c, &e[i]);
            pk_inline_n++;
            if (!recd) { if (e[i].built) continue; first_done = 1; bf_nmod = 0; continue; }
            const uint32_t nd = sa2v_rpk_rec_end_to();
            if (!nd) continue;                                   /* culled: the next one is the probe */
            first_done = 1; pk_first++;
            if (nd == 1u && k < bf_nmod && bf_mod[k].state == 1 && bf_same_state(&bf_tab[bf_cur][k], &bf_probe)) { pk_probe_ok++; continue; }
            if (bf_nmod) {   /* start again: only when no packet of this frame can still be reading the table */
                int idle = 1; for (int q = 0; q < bf_ngid; q++) if (!sa2v_rpk_idle(bf_gids[q])) idle = 0;
                if (!idle) { pk_tabbusy++; for (unsigned r = i + 1; r < n; r++) { bf_one(s, g, c, &e[r]); pk_inline_n++; } bf_tab_ok = 0; pk_us += sa2v_ne_prof_now() - t0; return; }
                if (k < bf_nmod) pk_probe_reset++; else pk_probe_new++;
                bf_nmod = 0;
            }
            continue;
        }
        const int known = k < bf_nmod && bf_mod[k].state == 1;
        if (!known || e[i].built) {
            /* no representative yet (or never capturable): inline, recorded. Whatever is captured so far goes into the stream first. */
            if (bf_gid >= 0) bf_close(1);   /* (with its tail inline: if nothing else of this callback draws, the last draw must still be a main-thread one) */
            int recd = 0;
            if (!e[i].built && (k < bf_nmod ? bf_mod[k].state == 0 : bf_nmod < BF_MODELS)) {
                if (k == bf_nmod) { bf_mod[k].model = e[i].model; bf_mod[k].tex = e[i].tex; bf_mod[k].state = 0; bf_nmod++; }
                recd = sa2v_rpk_rec_begin_to(&bf_tab[bf_cur][k], 1u);
            } else if (k == bf_nmod && !e[i].built) pk_nomodel++;
            bf_one(s, g, c, &e[i]);
            if (recd) { const uint32_t nd = sa2v_rpk_rec_end_to(); if (nd == 1u) { bf_mod[k].state = 1; pk_recs++; } else if (nd > 1u) { bf_mod[k].state = 2; pk_multi++; } }   /* 0 draws = culled: tried again at its next instance */
            pk_inline_n++;
            continue;
        }
        if (bf_gid < 0 && can_open && !bf_open(g)) can_open = 0;
        if (bf_gid < 0) { bf_one(s, g, c, &e[i]); pk_inline_n++; continue; }
        bf_cap_rep = &bf_tab[bf_cur][k]; bf_cap_hit = 0; bf_cap_closed = 0;
        sa2v_rpk_cap = bf_cap_fn; bf_one(s, g, c, &e[i]); sa2v_rpk_cap = NULL;
        if (bf_cap_hit) { bf_capi[bf_ncap++] = (uint16_t)i; pk_cap_n++; }
        else if (bf_cap_closed) { bf_close(1); bf_one(s, g, c, &e[i]); pk_inline_n++; }
        else pk_culled++;
    }
    bf_close(1);
    pk_us += sa2v_ne_prof_now() - t0;
}

/* ---- verify (bfly_nat=3): the expected inputs of every 0x716520 call, compared at its entry while the translated display runs ---- */
static bf_cap *v_exp; static unsigned v_n, v_k; static int v_on;
static void bf_hook(uint32_t va, void *state, void *memory) {
    if (!v_on || va != 0x716520u) return;
    const u8 *s = (const u8 *)state, *g = (const u8 *)memory;
    if (v_k >= v_n) { v_extra++; return; }
    const bf_cap *x = &v_exp[v_k++];
    const uint32_t esp = rd32(s + N_ESP), msp = rd32(g + A_MSP);
    uint32_t bad = 0;
    if (rd32(s + N_EAX) != x->eax) bad |= 1; if (rd32(s + N_EBX) != x->ebx) bad |= 2; if (rd32(s + N_ECX) != x->ecx) bad |= 4;
    if (rd32(s + N_EDX) != x->edx) bad |= 8; if (rd32(s + N_ESI) != x->esi) bad |= 0x10; if (rd32(s + N_EDI) != x->edi) bad |= 0x20;
    if (rd32(s + N_EBP) != x->ebp) bad |= 0x40; if (esp != x->esp) bad |= 0x80; if (rd32(g + esp + 4) != x->arg) bad |= 0x100;
    if (msp != x->msp) bad |= 0x200; if (rd32(g + rd32(g + A_TEXH) + 0x20u) != x->tex) bad |= 0x400;
    if (memcmp(g + msp, x->m, 48)) bad |= 0x800; if (g[A_DFLAG] != x->flag) bad |= 0x1000;
    if (rd32(g + esp) != 0x647D81u) bad |= 0x2000;
    if (bad) { v_bad++; if (!v_first) v_first = bad;
#ifndef __arm__
        static int shown; if (shown < 8 && getenv("SA2V_BFLY_BADLOG")) { shown++; fprintf(stderr, "BFLYBAD draw %u mask %x m5 %08x/%08x arg %08x/%08x\n", v_k - 1, bad, rd32(g + msp + 20), x->m[5], rd32(g + esp + 4), x->arg); }
#endif
    }
}
static bf_cap v_buf[BF_MAX];
static void bf_verify(u8 *s, u8 *g, uint32_t E0, const bf_ctx *c, const bf_ent *e, unsigned n) {
    /* the native's view, dry: each butterfly starts from the same stack top (the stock pops back after every draw) */
    const uint32_t ms = rd32(g + A_MSP), texh = rd32(g + A_TEXH);
    uint32_t base[12]; memcpy(base, g + ms, 48);
    unsigned k = 0;
    for (unsigned i = 0; i < n; i++) {
        if (e[i].built) continue;   /* 0x693860 has no entry hook: not compared */
        bf_cap *x = &v_buf[k++];
        bf_draw_regs(c, &e[i], ms + 0x30u, texh, x);
        x->edx = rd32(g + T_MDL + 4u * e[i].kind); x->msp = ms + 0x30u; x->tex = e[i].tex; x->flag = 1;
        bf_matrix(g, c->p24, base, &e[i], x->m);
    }
    v_exp = v_buf; v_n = k; v_k = 0; v_on = 1;
    void (*prev)(uint32_t, void *, void *) = sa2v_objd_dwhook_p;
    sa2v_objd_dwhook_p = bf_hook;
    __remill_function_call(s, 0x647B30u, g);   /* authoritative */
    sa2v_objd_dwhook_p = prev; v_on = 0;
    v_calls++; v_draws += v_k;
    if (v_k < v_n) v_miss += v_n - v_k;
}

/* entry from the display walk: [E0] return address, [E0 + 4] task, ESP = E0 (the guest frame built). 1 = done (ESP = E0 + 4,
 * EBX ESI EBP as on entry), 0 = make the translated call. */
static int depth;
static uint32_t bfr_end, bfr_consec, bfr_gap; static int bfr_seen;
extern int sa2v_relax_bfly;   /* sa2v_relax.c */
static uint64_t rb_seen, rb_skip;
/* Wave 18: single-pass fused NEON butterfly walker (zero bf_collect/ents/vis[96] copies, Z-first pre-reject before %3/trig/matrix, direct 4x3 model+tiny cache) */
static inline void bf_sincos_lean(const u8 *g, uint32_t ang, float *sn_o, float *cn_o) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float sa, sb, ca, cb;
    switch (q) {
    case 0x000:
        sa = ldf(g + 0x008ACF88u + 4 * idx); sb = ldf(g + 0x008ACF8Cu + 4 * idx);
        ca = ldf(g + 0x008ADF88u - 4 * idx); cb = ldf(g + 0x008ADF84u - 4 * idx); break;
    case 0x400:
        sa = ldf(g + 0x008AEF88u - 4 * idx); sb = ldf(g + 0x008AEF84u - 4 * idx);
        ca = -ldf(g + 0x008ABF88u + 4 * idx); cb = -ldf(g + 0x008ABF8Cu + 4 * idx); break;
    case 0x800:
        sa = -ldf(g + 0x008AAF88u + 4 * idx); sb = -ldf(g + 0x008AAF8Cu + 4 * idx);
        ca = -ldf(g + 0x008AFF88u - 4 * idx); cb = -ldf(g + 0x008AFF84u - 4 * idx); break;
    default:
        sa = -ldf(g + 0x008B0F88u - 4 * idx); sb = -ldf(g + 0x008B0F84u - 4 * idx);
        ca = ldf(g + 0x008A9F88u + 4 * idx); cb = ldf(g + 0x008A9F8Cu + 4 * idx); break;
    }
    if (fr) { const float f = (float)fr * 0.0625f; *sn_o = (sb - sa) * f + sa; *cn_o = (cb - ca) * f + ca; }
    else    { *sn_o = sa; *cn_o = ca; }
}
static struct {
    uint32_t scene, lvl;
    uint32_t model[4][3], tex[4];
    float c0[4][3], c1[4][3], c2[4][3], r0[4][3], cn[4][3];
    const uint8_t *tv[4][3]; const uint16_t *ti[4][3]; uint16_t nvtx[4][3], nexp[4][3];
    uint8_t valid[4][3];
} bf_mc;
static void bf_mc_refresh(const u8 *g, uint32_t sc, uint32_t cur_lvl) {
    if (bf_mc.scene != sc || bf_mc.lvl != cur_lvl) { memset(&bf_mc, 0, sizeof bf_mc); bf_mc.scene = sc; bf_mc.lvl = cur_lvl; }
}
static int bf_mc_fill_one(const u8 *g, uint32_t kind, uint32_t frame) {
    if (bf_mc.valid[kind][frame]) return 1;
    const uint32_t tbl = rd32(g + T_MDL + 4u * kind);
    if (tbl < 0x10000u || tbl >= 0x0C000000u) return 0;
    const uint32_t mdl = rd32(g + tbl + 4u * frame);
    if (mdl < 0x10000u || mdl >= 0x0C000000u) return 0;
    const float fc0 = ldf(g + mdl + 8u), fc1 = ldf(g + mdl + 0x0Cu), fc2 = ldf(g + mdl + 0x10u), fr0 = ldf(g + mdl + 0x14u);
    if (!pr_finf(fc0) || !pr_finf(fc1) || !pr_finf(fc2) || !pr_finf(fr0)) return 0;
    bf_mc.model[kind][frame] = mdl; bf_mc.tex[kind] = rd32(g + T_TEX + 4u * kind);
    bf_mc.c0[kind][frame] = fc0; bf_mc.c1[kind][frame] = fc1; bf_mc.c2[kind][frame] = fc2; bf_mc.r0[kind][frame] = fr0;
    bf_mc.cn[kind][frame] = (float)(__builtin_sqrt((double)fc0 * fc0 + (double)fc1 * fc1 + (double)fc2 * fc2) * 1.0002);
    const uint8_t *tv = NULL; const uint16_t *ti = NULL; uint32_t nvtx = 0, nexp = 0;
    if (&sa2v_nce_tiny_get != NULL && sa2v_nce_tiny_get(mdl, &tv, &ti, &nvtx, &nexp) && tv && ti && nexp >= 3u) {
        bf_mc.tv[kind][frame] = tv; bf_mc.ti[kind][frame] = ti; bf_mc.nvtx[kind][frame] = (uint16_t)nvtx; bf_mc.nexp[kind][frame] = (uint16_t)nexp;
    } else {
        bf_mc.tv[kind][frame] = NULL; bf_mc.ti[kind][frame] = NULL; bf_mc.nvtx[kind][frame] = 0; bf_mc.nexp[kind][frame] = 0;
    }
    bf_mc.valid[kind][frame] = 1u;
    return 1;
}

/* Wave 33C: Core 1 butterfly frustum-cull + NEON matrix precomputation (overlapped with Pass 0, 0 Core 0 wait!) */
#define BFP_MAX_SWARMS 32u
#define BFP_MAX_VIS    256u
typedef struct { uint16_t off, cnt, n_tot; uint8_t ok, pad; } bfp_sw_t;
static struct {
    const u8 *g;
    uint32_t steps_h, base_u[12], ntasks, tasks[BFP_MAX_SWARMS];
    float b[3][4], bn[3], A560, A564, A568, A56C, A570, A574, K0, K4;
    bfp_sw_t sw[BFP_MAX_SWARMS];
    bf_acc_vis_t vis[BFP_MAX_VIS];
    uint32_t nvis;
    int done;
} bfp;
volatile uint32_t sa2v_bfp_ticket;
extern uint32_t sa2v_dj_get_tasks(const uint8_t *g, uint32_t *out, uint32_t max_n) __attribute__((weak));

static void bf_precomp_worker(void *arg) {
    (void)arg;
    const u8 *const g = bfp.g;
    const uint32_t steps_h = bfp.steps_h;
    const float b00 = bfp.b[0][0], b01 = bfp.b[0][1], b02 = bfp.b[0][2], b03 = bfp.b[0][3];
    const float b20 = bfp.b[2][0], b21 = bfp.b[2][1], b22 = bfp.b[2][2], b23 = bfp.b[2][3];
    const float bn0 = bfp.bn[0], bn2 = bfp.bn[2];
    const float A560 = bfp.A560, A564 = bfp.A564, A568 = bfp.A568, A56C = bfp.A56C;
    const float A570 = bfp.A570, A574 = bfp.A574, K0 = bfp.K0, K4 = bfp.K4;
    const int x_pre_ok = (K0 > 0.0f && A568 > 0.0f && A56C < 0.0f);
#if defined(__ARM_NEON)
    const float32x4_t r0v = vld1q_f32(bfp.b[0]);
    const float32x4_t r1v = vld1q_f32(bfp.b[1]);
    const float32x4_t r2v = vld1q_f32(bfp.b[2]);
    const float32x4_t r3v = vdupq_n_f32(0.0f);
    const float32x4x2_t bt0 = vtrnq_f32(r0v, r1v);
    const float32x4x2_t bt1 = vtrnq_f32(r2v, r3v);
    const float32x4_t bc0 = vcombine_f32(vget_low_f32(bt0.val[0]), vget_low_f32(bt1.val[0]));
    const float32x4_t bc1 = vcombine_f32(vget_low_f32(bt0.val[1]), vget_low_f32(bt1.val[1]));
    const float32x4_t bc2 = vcombine_f32(vget_high_f32(bt0.val[0]), vget_high_f32(bt1.val[0]));
    const float32x4_t bc3 = vcombine_f32(vget_high_f32(bt0.val[1]), vget_high_f32(bt1.val[1]));
#endif
    uint32_t nv = 0u;
    for (uint32_t ti = 0; ti < bfp.ntasks; ti++) {
        const uint32_t task = bfp.tasks[ti];
        const uint32_t off0 = nv;
        unsigned n = 0;
        int ok = 1;
        for (uint32_t b = rd32(g + task + 0x40u); b; ) {
            const uint32_t nxt = rd32(g + b + 0x34u);
            if (nxt) __builtin_prefetch(g + nxt, 0, 0);
            if (++n > BF_MAX) { ok = 0; break; }
            const uint32_t kind = rd32(g + b);
            if (kind >= 4u) { ok = 0; break; }
            const float P0 = ldf(g + b + 8u), P1 = ldf(g + b + 0x0Cu), P2 = ldf(g + b + 0x10u);
            const uint32_t sc_u = rd32(g + b + 0x20u);
            if ((sc_u & 0x7F800000u) == 0x7F800000u || !pr_finf(P0) || !pr_finf(P1) || !pr_finf(P2)) { ok = 0; break; }
            float scl; memcpy(&scl, &sc_u, 4);
            const uint32_t frame = (steps_h + rd32(g + b + 4u)) % 3u;
            if (!bf_mc.valid[kind][frame]) { ok = 0; break; }
            const float r = bf_mc.r0[kind][frame] * scl;
            if (!(r > 0.0f)) { b = nxt; continue; }
            const float zt = b20 * P0 + b21 * P1 + b22 * P2 + b23;
            const float ascl = scl < 0.0f ? -scl : scl;
            const float zB = ascl * bf_mc.cn[kind][frame] * bn2 + 1e-3f * (r + __builtin_fabsf(zt) + 1.0f);
            const float zlo = zt - zB, zhi = zt + zB;
            if (A564 >= r - zlo || (-zhi) - r > A560) { b = nxt; continue; }
            const float dh = r - zlo, dl = r - zhi;
            if (dl > 0.0f && x_pre_ok) {
                const float xt = b00 * P0 + b01 * P1 + b02 * P2 + b03;
                const float xB = ascl * bf_mc.cn[kind][frame] * bn0 + 1e-3f * (r + __builtin_fabsf(xt) + 1.0f);
                if ((xt - xB - r) * K0 > A568 * dh || A56C * dh > K0 * (xt + xB + r)) { b = nxt; continue; }
            }
            const uint32_t ang_y = rd32(g + b + 0x18u), ang_x = rd32(g + b + 0x14u);
            float sm[12];
#if defined(__ARM_NEON)
            float32x4_t c0 = bc0, c1 = bc1, c2 = bc2;
            const float32x4_t c3 = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(bc3, bc0, P0), bc1, P1), bc2, P2);
            if (ang_y) { float sy, cy; bf_sincos_lean(g, ang_y, &sy, &cy); const float32x4_t n0 = vmlsq_n_f32(vmulq_n_f32(c0, cy), c2, sy); c2 = vmlaq_n_f32(vmulq_n_f32(c2, cy), c0, sy); c0 = n0; }
            if (ang_x) { float sx, cx; bf_sincos_lean(g, ang_x, &sx, &cx); const float32x4_t n1 = vmlaq_n_f32(vmulq_n_f32(c1, cx), c2, sx); c2 = vmlsq_n_f32(vmulq_n_f32(c2, cx), c1, sx); c1 = n1; }
            c0 = vmulq_n_f32(c0, scl); c1 = vmulq_n_f32(c1, scl); c2 = vmulq_n_f32(c2, scl);
            const float32x4x2_t u0 = vtrnq_f32(c0, c1);
            const float32x4x2_t u1 = vtrnq_f32(c2, c3);
            vst1q_f32(sm + 0, vcombine_f32(vget_low_f32(u0.val[0]), vget_low_f32(u1.val[0])));
            vst1q_f32(sm + 4, vcombine_f32(vget_low_f32(u0.val[1]), vget_low_f32(u1.val[1])));
            vst1q_f32(sm + 8, vcombine_f32(vget_high_f32(u0.val[0]), vget_high_f32(u1.val[0])));
#else
            bf_ent et; et.pos[0] = rd32(g + b + 8u); et.pos[1] = rd32(g + b + 0x0Cu); et.pos[2] = rd32(g + b + 0x10u);
            et.ang_y = ang_y; et.ang_x = ang_x; et.scale = sc_u; et.model = bf_mc.model[kind][frame];
            uint32_t mm_u[12], sm_u[12];
            bf_matrix(g, 1, bfp.base_u, &et, mm_u);
            bf_cull(g, &et, mm_u, sm_u);
            memcpy(sm, sm_u, 48);
#endif
            const float fc0 = bf_mc.c0[kind][frame], fc1 = bf_mc.c1[kind][frame], fc2 = bf_mc.c2[kind][frame];
            const float z = sm[11] + ((sm[8] * fc0 + sm[9] * fc1) + sm[10] * fc2);
            const float d = r - z, t2 = (-z) - r;
            if (A564 >= d || A560 < t2) { b = nxt; continue; }
            const float x = sm[3] + ((sm[1] * fc1 + sm[0] * fc0) + sm[2] * fc2);
            if ((x - r) * K0 > A568 * d || A56C * d > K0 * (x + r)) { b = nxt; continue; }
            const float y = sm[7] + ((sm[4] * fc0 + sm[5] * fc1) + sm[6] * fc2);
            if (A570 * d < (y + r) * K4 || (y - r) * K4 < d * A574) { b = nxt; continue; }
            if (nv >= BFP_MAX_VIS) { ok = 0; break; }
            bf_acc_vis_t *v = &bfp.vis[nv++];
            v->ent.node = b; v->ent.kind = kind; v->ent.frame = frame;
            v->ent.pos[0] = rd32(g + b + 8u); v->ent.pos[1] = rd32(g + b + 0x0Cu); v->ent.pos[2] = rd32(g + b + 0x10u);
            v->ent.ang_y = ang_y; v->ent.ang_x = ang_x; v->ent.scale = sc_u;
            v->ent.model = bf_mc.model[kind][frame]; v->ent.tex = bf_mc.tex[kind]; v->ent.built = 0;
            memcpy(v->sm, sm, 48);
            v->tv = bf_mc.tv[kind][frame]; v->ti = bf_mc.ti[kind][frame];
            v->nvtx = bf_mc.nvtx[kind][frame]; v->nexp = bf_mc.nexp[kind][frame];
            b = nxt;
        }
        bfp.sw[ti].off = (uint16_t)off0;
        bfp.sw[ti].cnt = (uint16_t)(ok ? (nv - off0) : 0u);
        bfp.sw[ti].n_tot = (uint16_t)n;
        bfp.sw[ti].ok = (uint8_t)ok;
        if (!ok) nv = off0;
    }
    bfp.nvis = nv;
    bfp.done = 1;
}

void sa2v_bfly_precomp_join(void) {
    const uint32_t t = sa2v_bfp_ticket;
    if (!t) return;
    sa2v_vj_aux_wait(t);
    __atomic_store_n(&sa2v_bfp_ticket, 0u, __ATOMIC_RELEASE);
}
void sa2v_bfly_precomp_invalidate(void) {
    if (sa2v_bfp_ticket) sa2v_bfly_precomp_join();
    bfp.done = 0;
    bfp.ntasks = 0;
}
void sa2v_bfly_precomp_post(const u8 *g) {
    if (sa2v_bfp_ticket) sa2v_bfly_precomp_join();
    bfp.done = 0; bfp.ntasks = 0;
    if (!&sa2v_dj_get_tasks || sa2v_bfly_nat != 1 || sa2v_bfly_batch != 1 || sa2v_bfly_setup != 1 ||
        sa2v_bfly_cull != 1 || sa2v_rv2f != 1 || sa2v_relax_bfly > 1 || sa2v_rpk_cap != NULL ||
        sa2v_chain_prof != NULL || &sa2v_nce_tiny_get == NULL || &sa2v_rv2_draw_pending_up == NULL ||
        !&sa2v_r24x || sa2v_r24x < 1 || rd32(g + A_BUILT) || !sa2v_vj_worker_alive()) return;
    const uint32_t nt = sa2v_dj_get_tasks(g, bfp.tasks, BFP_MAX_SWARMS);
    if (!nt) return;
    const uint32_t ms = rd32(g + A_MSP), M = ms + 0x30u;
    if (ms < rd32(g + A_MSBASE) || M > rd32(g + A_MSLIM) || !cu_key0(g) || ldf(g + 0x008AF004u) != 0.0f) return;
    s_prc.valid = 0;
    bf_pre_init(g, g + ms);
    if (!s_prc.valid || !s_prc.key0) return;
    const uint32_t sc = rd32(g + 0x0174B040u), cur_lvl = rd32(g + 0x01934B70u) & 0xFFFFu;
    bf_mc_refresh(g, sc, cur_lvl);
    /* Warm all 4x3 butterfly models + NCE tiny pointers on Core 0 (only runs once per stage load!) */
    for (uint32_t k = 0; k < 4u; k++)
        for (uint32_t fr = 0; fr < 3u; fr++)
            if (!bf_mc.valid[k][fr]) bf_mc_fill_one(g, k, fr);
    bfp.g = g;
    bfp.steps_h = rd32(g + A_STEPS) >> 1;
    memcpy(bfp.base_u, g + ms, 48);
    memcpy(bfp.b, s_prc.b, sizeof bfp.b);
    memcpy(bfp.bn, s_prc.bn, sizeof bfp.bn);
    bfp.A560 = s_prc.A560; bfp.A564 = s_prc.A564; bfp.A568 = s_prc.A568; bfp.A56C = s_prc.A56C;
    bfp.A570 = s_prc.A570; bfp.A574 = s_prc.A574; bfp.K0 = s_prc.K0; bfp.K4 = s_prc.K4;
    bfp.ntasks = nt;
    bfp.nvis = 0u;
    const uint32_t t = sa2v_vj_aux_post(bf_precomp_worker, NULL);
    if (t) __atomic_store_n(&sa2v_bfp_ticket, t, __ATOMIC_RELEASE);
    else bfp.ntasks = 0u;
}

static int bf_run_fast(u8 *s, u8 *g, uint32_t task, uint32_t E0, const bf_ctx *c, unsigned *n_out) {
    const uint32_t ms = rd32(g + A_MSP), M = ms + 0x30u;
    if (ms < rd32(g + A_MSBASE) || M > rd32(g + A_MSLIM) || !cu_key0(g) || ldf(g + 0x008AF004u) != 0.0f) return 0;
    uint32_t base_u[12]; memcpy(base_u, g + ms, 48);
    const uint32_t steps_h = rd32(g + A_STEPS) >> 1;
    if (__builtin_expect(bfp.done && bfp.steps_h == steps_h && memcmp(bfp.base_u, base_u, 48) == 0, 1)) {
        for (uint32_t ti = 0; ti < bfp.ntasks; ti++) {
            if (bfp.tasks[ti] == task && bfp.sw[ti].ok) {
                const uint32_t cnt = bfp.sw[ti].cnt;
                if (cnt) {
                    if (bf_acc.nv && (bf_acc.ms != ms || memcmp(bf_acc.base, base_u, 48) != 0)) sa2v_bfly_flush(s, g);
                    if (bf_acc.nv + cnt > BF_ACC_MAX) sa2v_bfly_flush(s, g);
                    if (!bf_acc.nv) { bf_acc.c = *c; bf_acc.ms = ms; memcpy(bf_acc.base, base_u, 48); }
                    bf_acc_vis_t *dst = &bf_acc.vis[bf_acc.nv];
                    const bf_acc_vis_t *src = &bfp.vis[bfp.sw[ti].off];
                    memcpy(dst, src, cnt * sizeof(bf_acc_vis_t));
                    for (uint32_t i = 0; i < cnt; i++) {
                        if (__builtin_expect(!dst[i].tv, 0)) {
                            const uint8_t *tv = NULL; const uint16_t *ti_ = NULL; uint32_t nvtx = 0, nexp = 0;
                            if (sa2v_nce_tiny_get(dst[i].ent.model, &tv, &ti_, &nvtx, &nexp) && tv && ti_ && nexp >= 3u) {
                                bf_mc.tv[dst[i].ent.kind][dst[i].ent.frame] = tv;
                                bf_mc.ti[dst[i].ent.kind][dst[i].ent.frame] = ti_;
                                bf_mc.nvtx[dst[i].ent.kind][dst[i].ent.frame] = (uint16_t)nvtx;
                                bf_mc.nexp[dst[i].ent.kind][dst[i].ent.frame] = (uint16_t)nexp;
                                dst[i].tv = tv; dst[i].ti = ti_; dst[i].nvtx = (uint16_t)nvtx; dst[i].nexp = (uint16_t)nexp;
                            } else {
                                bf_batch_tiny_miss++;
                            }
                        }
                    }
                    bf_acc.nv += cnt;
                    sa2v_bfly_acc_nv = bf_acc.nv;
                    if (bf_acc.nv && !sa2v_bfly_defer_ok) sa2v_bfly_flush(s, g);
                }
                if (!bfp.sw[ti].n_tot) wr32(s + N_EAX, task);
                *n_out = bfp.sw[ti].n_tot;
                return 1;
            }
        }
    }
    s_prc.valid = 0;
    bf_pre_init(g, g + ms);
    if (!s_prc.valid || !s_prc.key0) return 0;
    if (bf_acc.nv && (bf_acc.ms != ms || memcmp(bf_acc.base, base_u, 48) != 0)) sa2v_bfly_flush(s, g);
    if (!bf_acc.nv) { bf_acc.c = *c; bf_acc.ms = ms; memcpy(bf_acc.base, base_u, 48); }
    const uint32_t sc = rd32(g + 0x0174B040u);
    const uint32_t cur_lvl = rd32(g + 0x01934B70u) & 0xFFFFu;
    bf_mc_refresh(g, sc, cur_lvl);
    const float b00 = s_prc.b[0][0], b01 = s_prc.b[0][1], b02 = s_prc.b[0][2], b03 = s_prc.b[0][3];
    const float b20 = s_prc.b[2][0], b21 = s_prc.b[2][1], b22 = s_prc.b[2][2], b23 = s_prc.b[2][3];
    const float bn0 = s_prc.bn[0], bn2 = s_prc.bn[2];
    const float A560 = s_prc.A560, A564 = s_prc.A564, A568 = s_prc.A568, A56C = s_prc.A56C;
    const float A570 = s_prc.A570, A574 = s_prc.A574, K0 = s_prc.K0, K4 = s_prc.K4;
    const int x_pre_ok = (K0 > 0.0f && A568 > 0.0f && A56C < 0.0f);
#if defined(__ARM_NEON)
    const float32x4_t r0v = vld1q_f32(s_prc.b[0]);
    const float32x4_t r1v = vld1q_f32(s_prc.b[1]);
    const float32x4_t r2v = vld1q_f32(s_prc.b[2]);
    const float32x4_t r3v = vdupq_n_f32(0.0f);
    const float32x4x2_t bt0 = vtrnq_f32(r0v, r1v);
    const float32x4x2_t bt1 = vtrnq_f32(r2v, r3v);
    const float32x4_t bc0 = vcombine_f32(vget_low_f32(bt0.val[0]), vget_low_f32(bt1.val[0]));
    const float32x4_t bc1 = vcombine_f32(vget_low_f32(bt0.val[1]), vget_low_f32(bt1.val[1]));
    const float32x4_t bc2 = vcombine_f32(vget_high_f32(bt0.val[0]), vget_high_f32(bt1.val[0]));
    const float32x4_t bc3 = vcombine_f32(vget_high_f32(bt0.val[1]), vget_high_f32(bt1.val[1]));
#endif
    unsigned n = 0;
    const unsigned nv_start = bf_acc.nv;
    for (uint32_t b = rd32(g + task + 0x40u); b; ) {
        const uint32_t nxt = rd32(g + b + 0x34u);
        if (nxt) __builtin_prefetch(g + nxt, 0, 0);
        if (++n > BF_MAX) { bf_acc.nv = nv_start; sa2v_bfly_acc_nv = nv_start; return 0; }
        const uint32_t kind = rd32(g + b);
        if (kind >= 4u) { bf_acc.nv = nv_start; sa2v_bfly_acc_nv = nv_start; return 0; }
        const float P0 = ldf(g + b + 8u), P1 = ldf(g + b + 0x0Cu), P2 = ldf(g + b + 0x10u);
        const uint32_t sc_u = rd32(g + b + 0x20u);
        if ((sc_u & 0x7F800000u) == 0x7F800000u || !pr_finf(P0) || !pr_finf(P1) || !pr_finf(P2)) { bf_acc.nv = nv_start; sa2v_bfly_acc_nv = nv_start; return 0; }
        float scl; memcpy(&scl, &sc_u, 4);
        /* Z-first ultra-fast pre-reject BEFORE % 3 / trig / matrix (covers ~65-75% of Dry Lagoon butterflies in 10 FP ops!) */
        const float zt = b20 * P0 + b21 * P1 + b22 * P2 + b23;
        const float ascl = scl < 0.0f ? -scl : scl;
        /* Conservative bounding radius max(r0+cn) <= 12.0f * ascl for Z fast-reject check after we fetch exact model below if near */
        const uint32_t frame = (steps_h + rd32(g + b + 4u)) % 3u;
        if (!bf_mc.valid[kind][frame]) {
            if (!bf_mc_fill_one(g, kind, frame)) { bf_acc.nv = nv_start; sa2v_bfly_acc_nv = nv_start; return 0; }
        }
        const float r = bf_mc.r0[kind][frame] * scl;
        if (!(r > 0.0f)) { b = nxt; continue; }
        const float zB = ascl * bf_mc.cn[kind][frame] * bn2 + 1e-3f * (r + __builtin_fabsf(zt) + 1.0f);
        const float zlo = zt - zB, zhi = zt + zB;
        if (A564 >= r - zlo || (-zhi) - r > A560) { pr_n++; pr_hit++; pr_skip++; cu_n++; cu_cull++; cu_skip++; b = nxt; continue; }
        const float dh = r - zlo, dl = r - zhi;
        if (dl > 0.0f && x_pre_ok) {
            const float xt = b00 * P0 + b01 * P1 + b02 * P2 + b03;
            const float xB = ascl * bf_mc.cn[kind][frame] * bn0 + 1e-3f * (r + __builtin_fabsf(xt) + 1.0f);
            if ((xt - xB - r) * K0 > A568 * dh || A56C * dh > K0 * (xt + xB + r)) { pr_n++; pr_hit++; pr_skip++; cu_n++; cu_cull++; cu_skip++; b = nxt; continue; }
        }
        /* Compute scaled matrix SM = Base * T(P) * Ry(ay) * Rx(ax) * diag(scl,scl,scl,1) */
        const uint32_t ang_y = rd32(g + b + 0x18u), ang_x = rd32(g + b + 0x14u);
        float sm[12];
#if defined(__ARM_NEON)
        float32x4_t c0 = bc0, c1 = bc1, c2 = bc2;
        const float32x4_t c3 = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(bc3, bc0, P0), bc1, P1), bc2, P2);
        if (ang_y) { float sy, cy; bf_sincos_lean(g, ang_y, &sy, &cy); const float32x4_t n0 = vmlsq_n_f32(vmulq_n_f32(c0, cy), c2, sy); c2 = vmlaq_n_f32(vmulq_n_f32(c2, cy), c0, sy); c0 = n0; }
        if (ang_x) { float sx, cx; bf_sincos_lean(g, ang_x, &sx, &cx); const float32x4_t n1 = vmlaq_n_f32(vmulq_n_f32(c1, cx), c2, sx); c2 = vmlsq_n_f32(vmulq_n_f32(c2, cx), c1, sx); c1 = n1; }
        c0 = vmulq_n_f32(c0, scl); c1 = vmulq_n_f32(c1, scl); c2 = vmulq_n_f32(c2, scl);
        const float32x4x2_t u0 = vtrnq_f32(c0, c1);
        const float32x4x2_t u1 = vtrnq_f32(c2, c3);
        vst1q_f32(sm + 0, vcombine_f32(vget_low_f32(u0.val[0]), vget_low_f32(u1.val[0])));
        vst1q_f32(sm + 4, vcombine_f32(vget_low_f32(u0.val[1]), vget_low_f32(u1.val[1])));
        vst1q_f32(sm + 8, vcombine_f32(vget_high_f32(u0.val[0]), vget_high_f32(u1.val[0])));
#else
        bf_ent et; et.pos[0] = rd32(g + b + 8u); et.pos[1] = rd32(g + b + 0x0Cu); et.pos[2] = rd32(g + b + 0x10u);
        et.ang_y = ang_y; et.ang_x = ang_x; et.scale = sc_u; et.model = bf_mc.model[kind][frame];
        uint32_t mm_u[12], sm_u[12];
        bf_matrix(g, 1, base_u, &et, mm_u);
        bf_cull(g, &et, mm_u, sm_u);
        memcpy(sm, sm_u, 48);
#endif
        /* Exact 6-plane frustum cull on sm */
        cu_n++;
        const float fc0 = bf_mc.c0[kind][frame], fc1 = bf_mc.c1[kind][frame], fc2 = bf_mc.c2[kind][frame];
        const float z = sm[11] + ((sm[8] * fc0 + sm[9] * fc1) + sm[10] * fc2);
        const float d = r - z, t2 = (-z) - r;
        if (A564 >= d || A560 < t2) { cu_cull++; cu_skip++; b = nxt; continue; }
        const float x = sm[3] + ((sm[1] * fc1 + sm[0] * fc0) + sm[2] * fc2);
        if ((x - r) * K0 > A568 * d || A56C * d > K0 * (x + r)) { cu_cull++; cu_skip++; b = nxt; continue; }
        const float y = sm[7] + ((sm[4] * fc0 + sm[5] * fc1) + sm[6] * fc2);
        if (A570 * d < (y + r) * K4 || (y - r) * K4 < d * A574) { cu_cull++; cu_skip++; b = nxt; continue; }
        cu_draw++;
        if (bf_acc.nv >= BF_ACC_MAX) { sa2v_bfly_flush(s, g); bf_acc.c = *c; bf_acc.ms = ms; memcpy(bf_acc.base, base_u, 48); }
        bf_acc_vis_t *v = &bf_acc.vis[bf_acc.nv++];
        v->ent.node = b; v->ent.kind = kind; v->ent.frame = frame;
        v->ent.pos[0] = rd32(g + b + 8u); v->ent.pos[1] = rd32(g + b + 0x0Cu); v->ent.pos[2] = rd32(g + b + 0x10u);
        v->ent.ang_y = ang_y; v->ent.ang_x = ang_x; v->ent.scale = sc_u;
        v->ent.model = bf_mc.model[kind][frame]; v->ent.tex = bf_mc.tex[kind]; v->ent.built = 0;
        memcpy(v->sm, sm, 48);
        if (bf_mc.tv[kind][frame]) {
            v->tv = bf_mc.tv[kind][frame]; v->ti = bf_mc.ti[kind][frame]; v->nvtx = bf_mc.nvtx[kind][frame]; v->nexp = bf_mc.nexp[kind][frame];
        } else {
            const uint8_t *tv = NULL; const uint16_t *ti = NULL; uint32_t nvtx = 0, nexp = 0;
            if (sa2v_nce_tiny_get(v->ent.model, &tv, &ti, &nvtx, &nexp) && tv && ti && nexp >= 3u) {
                bf_mc.tv[kind][frame] = tv; bf_mc.ti[kind][frame] = ti; bf_mc.nvtx[kind][frame] = (uint16_t)nvtx; bf_mc.nexp[kind][frame] = (uint16_t)nexp;
                v->tv = tv; v->ti = ti; v->nvtx = (uint16_t)nvtx; v->nexp = (uint16_t)nexp;
            } else {
                v->tv = NULL; v->ti = NULL; v->nvtx = 0; v->nexp = 0; bf_batch_tiny_miss++;
            }
        }
        b = nxt;
    }
    sa2v_bfly_acc_nv = bf_acc.nv;
    if (bf_acc.nv && !sa2v_bfly_defer_ok) sa2v_bfly_flush(s, g);
    if (!n) wr32(s + N_EAX, task);
    *n_out = n;
    (void)E0;
    return 1;
}
int sa2v_bfly_run(void *state, void *memory, uint32_t E0) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (depth) return 0;
    { extern volatile uint32_t sa2v_dj_ticket __attribute__((weak)); extern void sa2v_dj_join(void *, void *, int) __attribute__((weak));
      if (&sa2v_dj_ticket && __builtin_expect(sa2v_dj_ticket != 0, 0)) sa2v_dj_join(s, g, 1); }
    if (__builtin_expect(sa2v_bfp_ticket != 0u, 0)) sa2v_bfly_precomp_join();
    n_calls++;
    { uint16_t cw; memcpy(&cw, s + N_CW, 2); if ((cw & 0xF00u) != 0) { if (bf_acc.nv) sa2v_bfly_flush(s, g); fb_cw++; return 0; } }   /* PC24 + round to nearest */
    const uint32_t task = rd32(g + E0 + 4);
    const uint64_t t0 = sa2v_bfly_prof ? sa2v_ne_prof_now() : 0;
    if (__builtin_expect(sa2v_bfly_prof, 0)) { extern uint32_t sa2v_d3d9_nce_draw_count(void); const uint32_t dc_ = sa2v_d3d9_nce_draw_count(); if (bfr_seen && dc_ == bfr_end) bfr_consec++; else bfr_gap++; bfr_seen = 1; }   /* census: does this callback follow the previous butterfly callback with no draw in between? */
    if (__builtin_expect(sa2v_bfly_nat == 1 && sa2v_bfly_batch == 1 && sa2v_bfly_setup == 1 && sa2v_bfly_cull == 1 && sa2v_rv2f == 1 &&
        sa2v_relax_bfly <= 1 && sa2v_rpk_cap == NULL && sa2v_chain_prof == NULL && &sa2v_nce_tiny_get != NULL && &sa2v_rv2_draw_pending_up != NULL &&
        &sa2v_r24x && sa2v_r24x >= 1 && !rd32(g + A_BUILT), 1)) {
        bf_ctx c = { E0, rd32(s + N_EBX), rd32(s + N_EBP), rd32(s + N_ESI), rd32(s + N_EDI), 1 };
        depth++;
        MARK(0x647B30u);
        unsigned nf = 0;
        const int ok = bf_run_fast(s, g, task, E0, &c, &nf);
        depth--;
        if (__builtin_expect(ok, 1)) {
            wr32(s + N_EBX, c.ebx0); wr32(s + N_EBP, c.ebp0); wr32(s + N_ESI, c.esi0); wr32(s + N_ESP, E0 + 4u);
            n_native++; n_bf += nf;
            if (__builtin_expect(sa2v_bfly_prof, 0)) { extern uint32_t sa2v_d3d9_nce_draw_count(void); bfr_end = sa2v_d3d9_nce_draw_count(); us_b += sa2v_ne_prof_now() - t0; }
            return 1;
        }
    }
    int more; const unsigned n = bf_collect(g, task, ents, &more);
    if (more) { if (bf_acc.nv) sa2v_bfly_flush(s, g); fb_more++; return 0; }
    const uint64_t t1 = sa2v_bfly_prof ? sa2v_ne_prof_now() : 0;
    bf_ctx c = { E0, rd32(s + N_EBX), rd32(s + N_EBP), rd32(s + N_ESI), rd32(s + N_EDI), 1 };
    depth++;
    if (sa2v_bfly_nat == 3) { bf_verify(s, g, E0, &c, ents, n); depth--; return 1; }
    MARK(0x647B30u);
    unsigned nd = n;
    if (__builtin_expect(sa2v_relax_bfly > 1, 0) && n) {   /* relax_bfly=N (fps-relax, render-only, default off): 1 in N drawn, by list index (the swarm list keeps its order: no flicker) */
        const unsigned k = (unsigned)sa2v_relax_bfly; nd = 0;
        for (unsigned i = 0; i < n; i += k) ents[nd++] = ents[i];
        rb_seen += n; rb_skip += n - nd;
    }
    if (!nd) wr32(s + N_EAX, task);
    if (sa2v_bfly_nat == 2) bf_draw_rpk(s, g, &c, ents, nd); else bf_draw(s, g, &c, ents, nd);
    depth--;
    wr32(s + N_EBX, c.ebx0); wr32(s + N_EBP, c.ebp0); wr32(s + N_ESI, c.esi0); wr32(s + N_ESP, E0 + 4u);
    n_native++; n_bf += n;
    if (__builtin_expect(sa2v_bfly_prof, 0)) { extern uint32_t sa2v_d3d9_nce_draw_count(void); bfr_end = sa2v_d3d9_nce_draw_count(); }
    if (sa2v_bfly_prof) { const uint64_t t2 = sa2v_ne_prof_now(); us_a += t1 - t0; us_b += t2 - t1; }
    return 1;
}
int sa2v_bfly_set(int v) { if (v < 0 || v > 3) return -1; sa2v_bfly_nat = v; return 0; }   /* 2 = reserved: part (b) on the rpk packet thread (not built: it needs a front-end-seam drawer for 0x716520) */
#ifndef __arm__
__attribute__((constructor)) static void bfly_env(void) {
    const char *e;
    if ((e = getenv("SA2V_BFLY_NAT"))) sa2v_bfly_set(atoi(e));
    if ((e = getenv("SA2V_BFLY_MUT"))) bf_mut = atoi(e);
    if ((e = getenv("SA2V_BFLY_PROF"))) sa2v_bfly_prof = atoi(e);
    if ((e = getenv("SA2V_BFLY_CULL"))) sa2v_bfly_cull = atoi(e);
    if ((e = getenv("SA2V_BFLY_PRE"))) sa2v_bfly_pre = atoi(e);
    if ((e = getenv("SA2V_BFLY_SETUP"))) sa2v_bfly_setup = atoi(e);
    if ((e = getenv("SA2V_BFLY_CAPFAST"))) sa2v_bfly_capfast = atoi(e);
    if ((e = getenv("SA2V_MDL_FAST"))) sa2v_mdl_fast = atoi(e);
    if ((e = getenv("SA2V_RV2F"))) sa2v_rv2f = atoi(e);
    if ((e = getenv("SA2V_RV2F_GAP"))) sa2v_rv2f_gap = atoi(e);
    if ((e = getenv("SA2V_RV2FG_MUT"))) sa2v_rv2fg_mut = atoi(e);
    if ((e = getenv("SA2V_RV2I"))) { extern int sa2v_rv2i, sa2v_rv2i_prof2; sa2v_rv2i = atoi(e); sa2v_rv2i_prof2 = 1; }   /* rv2i (host: no gfx profile; the key implies Performance) */
    if ((e = getenv("SA2V_RV2I_NOCARRY"))) { extern int sa2v_rv2i_nocarry __attribute__((weak)); if (&sa2v_rv2i_nocarry) sa2v_rv2i_nocarry = atoi(e); }
    if ((e = getenv("SA2V_GRP_MUT"))) { extern int sa2v_gfx_grp_mut __attribute__((weak)); if (&sa2v_gfx_grp_mut) sa2v_gfx_grp_mut = atoi(e); }
    if ((e = getenv("SA2V_RV2F_MUT"))) rv2f_mut = atoi(e);
    if ((e = getenv("SA2V_RV2F_CEN"))) rv2f_cen = atoi(e);
    if ((e = getenv("SA2V_RV2F_CS"))) { rv2f_cs = atoi(e); atexit(rv2f_census_dump); }
    if ((e = getenv("SA2V_BFLY_XFRAME"))) sa2v_bfly_xframe = atoi(e);
    if ((e = getenv("SA2V_RELAX_BFLY"))) sa2v_relax_bfly = atoi(e);
}
#endif
void sa2v_bfly_report(void (*sink)(const char *), double frames) {
    char b[900];
    if (frames < 1) frames = 1;
    if (mf_n) { snprintf(b, sizeof b, "MDLFAST mdl_fast %d | 0x716520 entries %u (%.1f/frame): culled %u, draws %u, not decided %u, kept for the map key %u | verify compared %u, BAD %u (bits %x: 1 matrix 2 radius 4 flag 8 stack 10 argument 20 matrix stack at the 0x42D500 entry; 100 reached / decision, 200 matrix 400 radius 800 flag 1000 EAX 2000 ECX 4000 EDX 8000 ESP/ESI after; first caller %x)",
                        sa2v_mdl_fast, mf_n, mf_n / frames, mf_cull, mf_draw, mf_undec, mf_nokey, mf_v, mf_v_bad, mf_v_bits, mf_v_first); sink(b); }
    if (!n_calls) return;
    { snprintf(b, sizeof b, "BFLYRUN callbacks that follow another butterfly callback with no draw in between %u, after other draws %u", bfr_consec, bfr_gap); sink(b); }
    if (sa2v_relax_bfly > 1 || rb_seen) { snprintf(b, sizeof b, "RELAX bfly=%d: butterflies %llu, not drawn %llu (%.1f/frame of %.1f)", sa2v_relax_bfly, (unsigned long long)rb_seen, (unsigned long long)rb_skip, rb_skip / frames, rb_seen / frames); sink(b); }
    snprintf(b, sizeof b, "BFLY mode %d: calls %u native %u butterflies %u (%.1f/frame) built %u | fallback cw %u more %u stackfull %u | verify calls %u draws %u bad %u missed %u extra %u first %x | ms collect %.3f draw %.3f (per frame %.4f / %.4f)",
             sa2v_bfly_nat, n_calls, n_native, n_bf, n_bf / frames, n_built, fb_cw, fb_more, fb_full, v_calls, v_draws, v_bad, v_miss, v_extra, v_first,
             us_a / 1e6, us_b / 1e6, us_a / 1e6 / frames, us_b / 1e6 / frames);
    sink(b);
    if (bp_n) { const double n = (double)bp_n, k = 1000.0;
        snprintf(b, sizeof b, "BFLYPROF drawn chains sampled %u (1 in 16) | us each: total %.1f = stack + instance matrix %.1f | 0x716520 / 0x42E6C0 / cull / 0x42D340 to the 0x42D500 entry %.1f | "
                 "engine begin (NCE, vertex pass, M') %.1f | polygon list (state leaves, strips, front end) %.1f, of it backend draw record %.1f (%.1f calls) | after the list %.1f | to the chain end %.1f | "
                 "clock: %.2f us a read, 7 reads + 2 a backend call are inside the total", bp_n, bp_sum[6] / n / k, bp_sum[0] / n / k, bp_sum[1] / n / k, bp_sum[2] / n / k, bp_sum[3] / n / k, bp_be_sum / n / k,
                 bp_be_n / n, bp_sum[4] / n / k, bp_sum[5] / n / k, (double)bp_cal / k); sink(b); }
    if (su_fast | su_v | su_nokey) { snprintf(b, sizeof b, "BFLYSETUP bfly_setup %d capfast %d (%u under the packet hook) | drawn butterflies entered at 0x42D340 %u | kept on the stock chain for the map key %u | verify compared %u, BAD %u (first %08x: bits 24+ = 1 matrix 2 radius 4 flag 8 stack 16 argument 32 matrix stack)",
                                          sa2v_bfly_setup, sa2v_bfly_capfast, su_capfast, su_fast, su_nokey, su_v, su_v_bad, su_v_first); sink(b); }
    if (pr_n) { snprintf(b, sizeof b, "BFLYPRE bfly_pre %d | tested %u (all but the last of each call), pre-rejected %u (%.1f %%), skipped %u | verify: pre-rejects compared %u, BAD (bf_cull said draws) %u first node %x, bf_cull undecided %u; bf_cull culls the pre test missed %u",
                         sa2v_bfly_pre, pr_n, pr_hit, 100.0 * pr_hit / (double)pr_n, pr_skip, pr_v, pr_v_bad, pr_v_first, pr_v_undec, pr_v_cull_missed); sink(b); }
    if (cu_n) { snprintf(b, sizeof b, "BFLYCULL bfly_cull %d | decisions %u: culled %u (%.1f %%), draws %u, not decided %u | chains skipped %u, kept for the map key %u | "
                         "verify compared %u, BAD (decided culled, the chain drew) %u first node %x, decided draws but the chain culled %u", sa2v_bfly_cull, cu_n, cu_cull, 100.0 * cu_cull / (double)cu_n,
                         cu_draw, cu_undec, cu_skip, cu_nokey, cu_v, cu_v_bad, cu_v_first, cu_v_miss); sink(b); }
    if (bf_batch_runs || bf_batch_tiny_miss || bf_batch_singles) {
        snprintf(b, sizeof b, "BFLYBATCH bfly_batch %d: runs %llu flies %llu (%.1f/run) singles %llu tiny_miss %llu",
                 sa2v_bfly_batch, (unsigned long long)bf_batch_runs, (unsigned long long)bf_batch_flies,
                 bf_batch_runs ? (double)bf_batch_flies / (double)bf_batch_runs : 0.0,
                 (unsigned long long)bf_batch_singles, (unsigned long long)bf_batch_tiny_miss);
        sink(b);
    }
    if (pk_calls) { const unsigned tot = pk_inline_n + pk_cap_n + pk_culled; const double fr = pk_frames ? (double)pk_frames : 1.0;
        snprintf(b, sizeof b, "BFLYPK callbacks %u frames %llu | butterflies %u: on the packet thread %u (%.1f %%), inline %u (of them tails %u), culled in capture %u, redrawn inline (not spliced / verify) %u | "
                 "packets %u, representatives recorded %u (%.1f/frame), probes %u: table kept %u, restarted (state moved) %u, (model new) %u | closed early %u, no slot %u, table busy %u, model table full %u, multi-draw %u | main thread: packet-mode callbacks %.1f us/frame (%.1f us each), rpk-off callbacks %.1f us each (%u)",
                 pk_calls, (unsigned long long)pk_frames, tot, pk_cap_n - pk_tail - pk_redraw, tot ? 100.0 * (double)(pk_cap_n - pk_tail - pk_redraw) / (double)tot : 0.0, pk_inline_n + pk_tail, pk_tail, pk_culled, pk_redraw,
                 pk_packets, pk_recs, pk_recs / fr, pk_first, pk_probe_ok, pk_probe_reset, pk_probe_new, pk_closed, pk_noslot, pk_tabbusy, pk_nomodel, pk_multi, (double)pk_us / 1000.0 / fr, pk_calls > pk_calls_off ? (double)pk_us / 1000.0 / (double)(pk_calls - pk_calls_off) : 0.0, pk_calls_off ? (double)pk_us_off / 1000.0 / (double)pk_calls_off : 0.0, pk_calls_off); sink(b); }
}
