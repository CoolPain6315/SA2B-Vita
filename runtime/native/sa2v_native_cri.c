/* Native replacement for the CRI Sound Renderer's reverb network (guest 0x00843460), the hottest code of the sound
 * thread: in the intro cutscene on the Vita the network and the comb filters and biquads it calls took ~30 % of all
 * CPU samples (PERFORMANCE.md, "Vita cutscene speed"). This file defines the symbol sub_843460 itself, so the link
 * uses it instead of the translated function (the archive member is then never pulled in); the link table maps the
 * guest address to it as usual.
 *
 * What the guest function does (read from its x86 code, 0x843460-0x84384E, and the comb 0x843400 and the biquad
 * 0x842500 it calls; offsets are from the reverb object `r`, the first stdcall argument):
 *   stage 0, a pre-delay:   ring[w] = in * r[744h] * K(0x0093290C); x = ring[w - delay + 1]
 *   stages 1-5, all-passes: d = ring[w - delay + 1]; ring[w] = g*d + x; x = h*d - g*x
 *   nine combs of x in parallel (objects at r + 1Ch + 0B4h*k): d = ring[w - delay + 1];
 *                           ring[w] = x + fb * biquad(d); c_k = d
 *   two outputs mixed from c_0..c_8 with eight double constants; out0, out1, out2 = -out1, out3 = -out0.
 * Each ring's write index advances by one per call: index = (index + 1) & mask.
 * The arithmetic follows the guest's order and rounds to float wherever the guest stores a float. Precision: see W
 * below (float by default; double for a bit-identical build). Game logic never reads these samples.
 *
 * The guest-visible effects reproduced: every ring cell and write index, the four outputs, the argument slots the
 * function reuses as temporaries ([E+4], [E+8]), EAX/ECX/EDX as the guest leaves them, ESP after `ret 18h`.
 * Not reproduced: the stack below ESP (temporaries and the comb calls' frames, dead after the return), the x87
 * registers' contents (the function leaves the stack empty, TOP unchanged), FOP/FIP and the status flags. */
#include <stdint.h>
#include <string.h>

#if defined(__arm__)
#  include "offsets_vita.h"
#  define O_EAX VITA_EAX
#  define O_ECX VITA_ECX
#  define O_EDX VITA_EDX
#  define O_ESP VITA_ESP
#else
#  include "offsets_host.h"
#  define O_EAX HOST_EAX
#  define O_ECX HOST_ECX
#  define O_EDX HOST_EDX
#  define O_ESP HOST_ESP
#endif

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

typedef uint8_t u8;
static inline uint32_t ld32(const u8 *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline void st32(u8 *p, uint32_t v) { memcpy(p, &v, 4); }
/* floats through a float-typed pointer, so they load straight into VFP registers (memcpy went through core registers:
 * a VFP-to-core move stalls the Cortex-A9). The reverb's fields, rings and outputs are 4-byte aligned guest data. */
typedef float __attribute__((may_alias, aligned(4))) f32a;
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) { *(f32a *)p = v; }
static inline double ldd(const u8 *p) { double v; memcpy(&v, p, 8); return v; }

/* Working precision. SA2V_CRI_EXACT: double, as the sound thread's x87 at 53-bit precision computes, rounded to float
 * at every guest float store: bit-identical to the translated code (the difftest builds this). Default: float, about
 * 1e-7 relative from it (inaudible), without the float<->double conversions that made the exact version ~19 % of
 * the Vita's CPU samples (evidence/sa2v-vita-03/nofinish). */
#ifdef SA2V_CRI_EXACT
typedef double W;
#else
typedef float W;
#endif

uint32_t sa2v_native_cri_calls;     /* statistics */
extern volatile uint32_t sa2v_cur_fn;   /* the profiler's "running now" marker (tools/x87sem/glue/sa2v_glue.c) */

/* a delay line: the cell `delay` samples back (the guest reads before it advances) and the next write cell */
typedef struct { u8 *rd, *wr; } cells;
static inline cells ring_step(u8 *g, u8 *o, uint32_t f_w, uint32_t f_mask, uint32_t f_ring, uint32_t f_delay) {
    const uint32_t w = ld32(o + f_w), mask = ld32(o + f_mask), ring = ld32(o + f_ring), delay = ld32(o + f_delay);
    const uint32_t wn = (w + 1u) & mask;
    cells c = { g + (uint32_t)(ring + 4u * ((w - delay + 1u) & mask)), g + (uint32_t)(ring + 4u * wn) };
    st32(o + f_w, wn);
    return c;
}

/* guest 0x842500 (thiscall, one float, result in ST0): direct form I biquad. Fields: 08h output gain, 14h/18h the
 * feedback coefficients of y[n-1]/y[n-2], 54h/58h/5Ch the feed-forward coefficients of x[n], x[n-1], x[n-2],
 * 34h/38h y[n-1]/y[n-2], 78h/7Ch x[n-1]/x[n-2]. */
static inline float biquad(u8 *o, float x) {
    float v = (float)((W)ldf(o + 0x54) * x);
    v = (float)((W)v + (W)ldf(o + 0x5C) * ldf(o + 0x7C));
    stf(o + 0x7C, ldf(o + 0x78));
    v = (float)((W)ldf(o + 0x58) * ldf(o + 0x78) + v);
    stf(o + 0x78, x);
    v = (float)((W)v - (W)ldf(o + 0x18) * ldf(o + 0x38));
    stf(o + 0x38, ldf(o + 0x34));
    v = (float)((W)v - (W)ldf(o + 0x14) * ldf(o + 0x34));
    stf(o + 0x34, v);
    return (float)((W)v * ldf(o + 0x08));
}

/* guest 0x843400 (thiscall, one float, result in ST0): a comb whose feedback goes through the biquad at +20h.
 * Fields: 04h ring, 0Ch delay, 10h write index, 14h mask, 1Ch feedback gain. Returns the delayed sample. */
static inline float comb(u8 *g, u8 *o, float x) {
    const uint32_t w = ld32(o + 0x10), mask = ld32(o + 0x14), ring = ld32(o + 0x04);
    const float d = ldf(g + (uint32_t)(ring + 4u * ((w - ld32(o + 0x0C) + 1u) & mask)));
    const float fb = (float)((W)biquad(o + 0x20, d) * ldf(o + 0x1C));
    const float y = (float)((W)fb + x);
    const uint32_t wn = (w + 1u) & mask;
    st32(o + 0x10, wn);
    stf(g + (uint32_t)(ring + 4u * wn), y);
    return d;
}

/* one all-pass stage: fields of its write index, mask, ring, delay; g and h at go/ho */
static inline float allpass(u8 *g, u8 *o, uint32_t fw, uint32_t fm, uint32_t fr, uint32_t fd, uint32_t go, uint32_t ho, float x,
                            float *dout) {
    cells c = ring_step(g, o, fw, fm, fr, fd);
    const float d = ldf(c.rd);
    *dout = d;
    const W gg = ldf(o + go);
    stf(c.wr, (float)(gg * d + x));
    return (float)((W)d * ldf(o + ho) - (W)x * gg);
}

void *sub_843460(void *state, uint32_t pc, void *memory) {
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = ld32(s + O_ESP);                       /* [E] return address, [E+4] r, [E+8] in, outputs */
    u8 *o = g + (uint32_t)(ld32(g + (uint32_t)(E + 4)));
    const float in = ldf(g + (uint32_t)(E + 8));
    const uint32_t p0 = ld32(g + (uint32_t)(E + 12)), p1 = ld32(g + (uint32_t)(E + 16)), p2 = ld32(g + (uint32_t)(E + 20)), p3 = ld32(g + (uint32_t)(E + 24));
    sa2v_native_cri_calls++;
    sa2v_cur_fn = 0x843460u;

    /* stage 0: pre-delay */
    const float a = (float)((W)ldf(o + 0x744) * in * ldf(g + 0x0093290Cu));
    cells c0 = ring_step(g, o, 0x734, 0x738, 0x728, 0x730);
    float x = ldf(c0.rd);
    stf(c0.wr, a);
    /* stages 1-5 */
    float d;
    x = allpass(g, o, 0x680, 0x684, 0x674, 0x67C, 0x68C, 0x690, x, &d);
    x = allpass(g, o, 0x6A4, 0x6A8, 0x698, 0x6A0, 0x6B0, 0x6B4, x, &d);
    x = allpass(g, o, 0x6C8, 0x6CC, 0x6BC, 0x6C4, 0x6D4, 0x6D8, x, &d);
    x = allpass(g, o, 0x6EC, 0x6F0, 0x6E0, 0x6E8, 0x6F8, 0x6FC, x, &d);
    x = allpass(g, o, 0x710, 0x714, 0x704, 0x70C, 0x71C, 0x720, x, &d);
    /* nine combs */
    W c[9];
    for (int k = 0; k < 9; k++) c[k] = comb(g, o + 0x1C + 0xB4 * k, x);
    /* the output matrix (constants are doubles in the image) */
    const W A = (W)ldd(g + 0x905240), B = (W)ldd(g + 0x905D88), C = (W)ldd(g + 0x899278), D = (W)ldd(g + 0x899270),
            F = (W)ldd(g + 0x905738), G = (W)ldd(g + 0x899268), H = (W)ldd(g + 0x905748), I = (W)ldd(g + 0x899260);
    W s0 = c[0] * A - c[1] * B;
    s0 = s0 + c[2]; s0 = s0 - c[3] * C; s0 = s0 + c[4] * D; s0 = s0 + c[5] * F; s0 = s0 + c[6] * G;
    s0 = s0 + c[7] * H; s0 = s0 + c[8] * I;
    stf(g + p0, (float)s0);
    W s1 = c[1] * C + c[0] * D;
    s1 = c[2] + s1; s1 = c[3] * B + s1; s1 = s1 + A * c[4]; s1 = s1 + c[5] * G; s1 = s1 + c[6] * F;
    s1 = s1 + I * c[7]; s1 = s1 + c[8] * H;
    const float w1 = (float)s1;
    stf(g + p1, w1);
    stf(g + p2, -w1);
    stf(g + p3, -ldf(g + p0));
    /* the argument slots the guest reused as temporaries, its registers, and the stdcall return */
    stf(g + (uint32_t)(E + 4), w1);
    stf(g + (uint32_t)(E + 8), d);                                         /* the last all-pass stage's delayed sample */
    st32(s + O_EAX, p3); st32(s + O_ECX, p1); st32(s + O_EDX, p2);
    st32(s + O_ESP, E + 4 + 0x18);
    return memory;
}

/* guest 0x00832D40 (thiscall, no arguments): clear the renderer's channel buffers before mixing. For each channel
 * i < min([this+40h], 16): buffer [this+4*i] gets the float at 0x008971F4 in its first sample and 0 in samples
 * 1..[this+48h]-1, and the channel's "has signal" byte [this+50h+i] is cleared. As translated x87 code the loop
 * swapped two x87 registers (FXCH) on every sample: 12 % of the Vita's CPU samples in the intro (evidence/
 * sa2v-vita-03/cri1). Registers as the guest leaves them: EAX = [this+40h], EDX = the last buffer, ESP after `ret`. */
uint32_t sa2v_native_clear_calls;
void *sub_832d40(void *state, uint32_t pc, void *memory) {
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp = ld32(s + O_ESP), self = ld32(s + O_ECX);
    u8 *o = g + self;
    const uint32_t nch = ld32(o + 0x40), n = ld32(o + 0x48);
    const float first = ldf(g + 0x008971F4u);
    uint32_t edx = ld32(s + O_EDX);
    sa2v_native_clear_calls++;
    sa2v_cur_fn = 0x832d40u;
    for (uint32_t i = 0; i < nch && i < 16; i++) {
        edx = ld32(o + 4 * i);
        u8 *b = g + edx;
        stf(b, first);
        if (n > 1) memset(b + 4, 0, 4u * (n - 1));
        o[0x50 + i] = 0;
    }
    st32(s + O_EAX, nch);
    st32(s + O_EDX, edx);
    st32(s + O_ESP, esp + 4);
    return memory;
}

#ifndef SA2V_CRI_EXACT
/* ---------------------------------------------------------------------------------------------------------------
 * Float default only: the reverb network run over a whole block of samples, for the native send loop 0x833E00
 * (runtime/native/sa2v_native_misc.c), which otherwise calls 0x843460 once per sample through the guest stack.
 * Within one block nothing else touches the unit, so the ring bases, masks, delays, gains and the biquad
 * coefficients are read once, the write indices and the biquad states are kept in registers and stored at the end,
 * and the nine combs (independent of each other) run as three 4-wide vectors (NEON; plain C elsewhere, same
 * lanes) in structure-of-arrays form. The guest memory at the end is what n calls of 0x843460 leave: every ring
 * cell, write index and biquad state, and the four outputs per sample. Float arithmetic like the default
 * 0x843460 (NEON flushes subnormals; inaudible). Returns the last sample's w1 / d, which 0x843460 leaves in its
 * argument slots. sound: in[i] = 0 when `silent`, else b0[i]. */
#if defined(SA2V_NEON_EMU)
#include "neon_emu.h"
#define CRI_NEON 1
#elif defined(__ARM_NEON) && !defined(SA2V_MISC_NO_NEON)
#include <arm_neon.h>
#define CRI_NEON 1
#endif
uint32_t sa2v_native_cri_block_calls;
void sa2v_cri_reverb_block(u8 *g, uint32_t r, uint32_t b0, uint32_t b1, uint32_t b2, uint32_t b3, uint32_t n, int silent,
                           float *last_w1, float *last_d) {
    u8 *o = g + r;
    sa2v_native_cri_block_calls++;
    /* stage 0 and the five all-passes: (write index, mask, ring, delay) and the all-pass gains */
    static const uint32_t F[6][6] = {{0x734, 0x738, 0x728, 0x730, 0, 0},
        {0x680, 0x684, 0x674, 0x67C, 0x68C, 0x690}, {0x6A4, 0x6A8, 0x698, 0x6A0, 0x6B0, 0x6B4},
        {0x6C8, 0x6CC, 0x6BC, 0x6C4, 0x6D4, 0x6D8}, {0x6EC, 0x6F0, 0x6E0, 0x6E8, 0x6F8, 0x6FC},
        {0x710, 0x714, 0x704, 0x70C, 0x71C, 0x720}};
    uint32_t sw[6], sm[6], sr[6], sd[6];
    float sg[6], sh[6];
    for (int k = 0; k < 6; k++) {
        sw[k] = ld32(o + F[k][0]); sm[k] = ld32(o + F[k][1]); sr[k] = ld32(o + F[k][2]); sd[k] = ld32(o + F[k][3]);
        sg[k] = k ? ldf(o + F[k][4]) : 0; sh[k] = k ? ldf(o + F[k][5]) : 0;
    }
    const float pre = ldf(o + 0x744), Kp = ldf(g + 0x0093290Cu);
    /* the combs in structure-of-arrays form, padded to 12 lanes (lanes 9-11 are computed and discarded) */
    float cw_[12], cm_[12], gain[12], og[12], a1[12], a2[12], f0[12], f1[12], f2[12], y1[12], y2[12], x1[12], x2[12];
    uint32_t cwi[12], cmask[12], cring[12], cdel[12];
    for (int k = 0; k < 12; k++) {
        if (k < 9) {
            u8 *c = o + 0x1C + 0xB4 * k, *b = c + 0x20;
            cwi[k] = ld32(c + 0x10); cmask[k] = ld32(c + 0x14); cring[k] = ld32(c + 0x04); cdel[k] = ld32(c + 0x0C);
            gain[k] = ldf(c + 0x1C);
            og[k] = ldf(b + 0x08); a1[k] = ldf(b + 0x14); a2[k] = ldf(b + 0x18);
            f0[k] = ldf(b + 0x54); f1[k] = ldf(b + 0x58); f2[k] = ldf(b + 0x5C);
            y1[k] = ldf(b + 0x34); y2[k] = ldf(b + 0x38); x1[k] = ldf(b + 0x78); x2[k] = ldf(b + 0x7C);
        } else {
            cwi[k] = cmask[k] = cring[k] = cdel[k] = 0;
            gain[k] = og[k] = a1[k] = a2[k] = f0[k] = f1[k] = f2[k] = y1[k] = y2[k] = x1[k] = x2[k] = 0;
        }
        cw_[k] = cm_[k] = 0;
    }
    (void)cw_; (void)cm_;
    const float A = (float)ldd(g + 0x905240), B = (float)ldd(g + 0x905D88), C = (float)ldd(g + 0x899278),
                D = (float)ldd(g + 0x899270), Fq = (float)ldd(g + 0x905738), G = (float)ldd(g + 0x899268),
                H = (float)ldd(g + 0x905748), I = (float)ldd(g + 0x899260);
    float w1 = 0, dlast = 0;
    for (uint32_t i = 0; i < n; i++) {
        const float in = silent ? 0.0f : ldf(g + (uint32_t)(b0 + 4 * i));
        /* stage 0 */
        const float a = pre * in * Kp;
        uint32_t wn = (sw[0] + 1u) & sm[0];
        float x = ldf(g + (uint32_t)(sr[0] + 4u * ((sw[0] - sd[0] + 1u) & sm[0])));
        stf(g + (uint32_t)(sr[0] + 4u * wn), a);
        sw[0] = wn;
        /* all-passes */
        float d = 0;
        for (int k = 1; k < 6; k++) {
            wn = (sw[k] + 1u) & sm[k];
            d = ldf(g + (uint32_t)(sr[k] + 4u * ((sw[k] - sd[k] + 1u) & sm[k])));
            stf(g + (uint32_t)(sr[k] + 4u * wn), sg[k] * d + x);
            x = d * sh[k] - x * sg[k];
            sw[k] = wn;
        }
        dlast = d;
        /* the nine combs */
        float dd[12], yy[12];
        for (int k = 0; k < 9; k++) dd[k] = ldf(g + (uint32_t)(cring[k] + 4u * ((cwi[k] - cdel[k] + 1u) & cmask[k])));
        dd[9] = dd[10] = dd[11] = 0;
#if defined(CRI_NEON)
        const float32x4_t xv = vdupq_n_f32(x);
        for (int q = 0; q < 12; q += 4) {
            const float32x4_t dv = vld1q_f32(dd + q), x1v = vld1q_f32(x1 + q), x2v = vld1q_f32(x2 + q);
            const float32x4_t y1v = vld1q_f32(y1 + q), y2v = vld1q_f32(y2 + q);
            float32x4_t v = vmulq_f32(vld1q_f32(f0 + q), dv);
            v = vaddq_f32(v, vmulq_f32(vld1q_f32(f2 + q), x2v));
            v = vaddq_f32(vmulq_f32(vld1q_f32(f1 + q), x1v), v);
            v = vsubq_f32(v, vmulq_f32(vld1q_f32(a2 + q), y2v));
            v = vsubq_f32(v, vmulq_f32(vld1q_f32(a1 + q), y1v));
            vst1q_f32(x2 + q, x1v); vst1q_f32(x1 + q, dv);
            vst1q_f32(y2 + q, y1v); vst1q_f32(y1 + q, v);
            const float32x4_t fb = vmulq_f32(vmulq_f32(v, vld1q_f32(og + q)), vld1q_f32(gain + q));
            vst1q_f32(yy + q, vaddq_f32(fb, xv));
        }
#else
        for (int k = 0; k < 12; k++) {
            float v = f0[k] * dd[k];
            v = v + f2[k] * x2[k];
            v = f1[k] * x1[k] + v;
            v = v - a2[k] * y2[k];
            v = v - a1[k] * y1[k];
            x2[k] = x1[k]; x1[k] = dd[k]; y2[k] = y1[k]; y1[k] = v;
            yy[k] = (v * og[k]) * gain[k] + x;
        }
#endif
        for (int k = 0; k < 9; k++) {
            cwi[k] = (cwi[k] + 1u) & cmask[k];
            stf(g + (uint32_t)(cring[k] + 4u * cwi[k]), yy[k]);
        }
        /* the outputs */
        const float *c = dd;
        float s0 = c[0] * A - c[1] * B;
        s0 = s0 + c[2]; s0 = s0 - c[3] * C; s0 = s0 + c[4] * D; s0 = s0 + c[5] * Fq; s0 = s0 + c[6] * G;
        s0 = s0 + c[7] * H; s0 = s0 + c[8] * I;
        float s1 = c[1] * C + c[0] * D;
        s1 = c[2] + s1; s1 = c[3] * B + s1; s1 = s1 + A * c[4]; s1 = s1 + c[5] * G; s1 = s1 + c[6] * Fq;
        s1 = s1 + I * c[7]; s1 = s1 + c[8] * H;
        stf(g + (uint32_t)(b0 + 4 * i), s0);
        stf(g + (uint32_t)(b1 + 4 * i), s1);
        stf(g + (uint32_t)(b2 + 4 * i), -s1);
        stf(g + (uint32_t)(b3 + 4 * i), -ldf(g + (uint32_t)(b0 + 4 * i)));
        w1 = s1;
    }
    for (int k = 0; k < 6; k++) st32(o + F[k][0], sw[k]);
    for (int k = 0; k < 9; k++) {
        u8 *cc = o + 0x1C + 0xB4 * k, *b = cc + 0x20;
        st32(cc + 0x10, cwi[k]);
        stf(b + 0x34, y1[k]); stf(b + 0x38, y2[k]); stf(b + 0x78, x1[k]); stf(b + 0x7C, x2[k]);
    }
    *last_w1 = w1; *last_d = dlast;
}
#endif
