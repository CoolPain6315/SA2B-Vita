/* sa2v_aud2_mix.c: native effect-voice mixer of the audio redesign (docs/AUDIO_REDESIGN.md stage audio_native=2,
 * Helper 2). Owned by the audio thread: nothing here is touched by the main thread, nothing allocates after
 * aud2m_init(), no live guest pointers are kept across blocks (the per-voice parameters are copied in by
 * aud2m_voice_sync() during the drain, the reverb state is copied in once by aud2m_reverb_import()).
 *
 * What it reproduces (work/audio-redesign/h2/RESULT.md has the map and the evidence): one CRI effect voice is the
 * pull chain (outermost first)
 *   CriSrMixer8 matrix 0x841D90 (from CriSrMasterMixerPre 0x842310: bus cleared by 0x832D40, then every voice's
 *   matrix in slot order) <- CriSrVccPause 0x849D00 <- CriSrPredelay 0x849C70 <- CriSrRateConverter 0x84ABB0 /
 *   0x8494D0 (linear interpolation, chunks of <= 128) <- CriSrFilter 0x849B60 (biquad 0x842500 per channel, only when
 *   both enables are non-zero) <- CriSrEnvelopeGenerator 0x84CBA0 (no envelope program: gain stage 0x84BDA0 with
 *   level U[1Ch] x volume U[104h], ramped over the chunk when the volume changed) <- CriSrSourceSj 0x849DF0 (float
 *   (format 0, ADX decoded) or int16 (format 1) samples from the voice's stream-joint ring: aud2m_src_fn here).
 * All arithmetic is the guest's (x87 at PC24 with RC = chop, set by the render's _controlfp(0x20300, 0x30300)):
 * single-precision operations in the guest's order with round-toward-zero, which aud2m_mix_chunk() selects for
 * its duration. Bit-identical on the host (work/audio-redesign/h2: per-stage and per-block A/B on a recorded City
 * Escape window); the NEON paths (Vita, !AUD2M_EXACT) round to nearest like the existing default natives.
 * Not handled natively (aud2m_voice.native = 0: the caller keeps that voice on the CRI path): an envelope program
 * (U[E8h] != 0), more than 8 source channels, a rate converter outside [1/128, 128] (the guest's error path). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <fenv.h>
#if !defined(__arm__)
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#endif
#if defined(SA2V_NEON_EMU)                      /* host test of the NEON paths (work/audio-redesign/h2/emu) */
#include "neon_emu.h"
#define AUD2M_NEON 1
#elif defined(__ARM_NEON) && !defined(AUD2M_EXACT)
#include <arm_neon.h>
#include "sa2v_neon_cmp.h"
#define AUD2M_NEON 1
#endif
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif
#ifndef AUD2M_PROF                              /* host profiling harness hook (work/audio-mixfast): stage k timing */
#define AUD2M_PROF(k, stmt) do { stmt; } while (0)
#endif

/* ------------------------------------------------------------------------------------------------ interface */
#define AUD2M_N       128u          /* samples per chunk (the render pulls 4 chunks per 512-frame block) */
#define AUD2M_MAXV    64u           /* voices (MasterMixerPre slots mirrored) */
#define AUD2M_BUSCH   16u           /* bus channels: 0..7 the speakers, 8..15 the sends */
#define AUD2M_SRCN    136u          /* source chunk capacity: the converter asks for <= 128 (+1 slack) */
typedef struct {                    /* a CRI channel set (the guest's layout: 16 pointers, count 40h, active 44h,
                                       n 48h, rate 4Ch, flags 50h) */
    float *ch[16];
    uint32_t cap, act, n;
    float rate;
    uint8_t fl[16];
} aud2m_set;
/* the source: fill L (cap 8, n = samples wanted, rate = the source rate) like CriSrSourceSj: set L->act, the
 * flags of the channels that have signal and their samples (L->n may be lowered when fewer are available) */
typedef void (*aud2m_src_fn)(void *ctx, aud2m_set *L);
typedef struct {                    /* CRI biquad 0x842500 (the guest's field offsets in the comments) */
    float gain, a1, a2, b0, b1, b2;  /* 08h, 14h, 18h, 54h, 58h, 5Ch */
    float y1, y2, x1, x2;            /* 34h, 38h, 78h, 7Ch */
} aud2m_bq;
typedef struct {
    uint32_t used, native, id;      /* id: the caller's (e.g. the guest matrix object M) */
    uint32_t paused;                /* VccPause [1Ch] */
    uint32_t pd_on, pd_count;       /* Predelay [24h], [20h] */
    float pd_ms;                    /* Predelay [1Ch] */
    float rate, phase;              /* RateConverter [1Ch], [20h] */
    float h0[8], h1[8];             /* [24h + 4ch], [44h + 4ch] */
    uint8_t first[8];               /* [64h + ch] */
    float f_en0, f_en1;             /* Filter [4C0h], [4C4h] */
    aud2m_bq bq[8];                 /* Filter + 1Ch + 94h ch */
    float level, vol, vol_prev;     /* Envelope [1Ch], gain stage [104h], [108h] */
    float mn[64], mo[64];           /* matrix new / old: M[4 + 4(k + 8ch)], M[124h + ...] (input ch, output k) */
    float sn[8], so[8];             /* sends to bus 8..15 from input 0: M[104h + 4k], M[224h + 4k] */
    aud2m_src_fn src; void *src_ctx;
    uint32_t env_node;              /* guest address of the voice's CriSrEnvelopeGenerator (set by the sync) */
    uint32_t env_in_src;            /* 1: the source callback delivers the envelope generator's output (stage 2: the
                                       guest's 0x84CBA0 node run by the callback, which pulls the CRI source and
                                       applies envelope programs exactly); 0: raw source, native gain stage */
} aud2m_voice;
typedef struct {                    /* CriSrReverb 0x833E00 / network 0x843460 (sa2v_cri_reverb_block's state) */
    uint32_t on;                    /* [80Ch] */
    float pre, kp;                  /* [744h], [0x93290C] */
    uint32_t sw[6], sm[6], sd[6];   /* pre-delay + 5 all-passes: write index, mask, delay */
    float sg[6], sh[6];
    float *sr[6];
    uint32_t cwi[9], cmask[9], cdel[9];
    float *cring[9];
    float gain[12], og[12], a1[12], a2[12], f0[12], f1[12], f2[12], y1[12], y2[12], x1[12], x2[12];   /* 9 + 3 pad lanes */
} aud2m_reverb;
typedef struct {
    aud2m_voice v[AUD2M_MAXV];
    uint32_t nv;                    /* slots in use, in the guest's MasterMixerPre order */
    aud2m_set bus;                  /* 16 x 128 */
    float busd[AUD2M_BUSCH][AUD2M_N];
    aud2m_reverb rev;
    float revd[4][AUD2M_N];
    /* scratch: the matrix's local set (8 x 81h, the guest's 204h stride) and the converter's input set */
    float lm[8][AUD2M_N + 4], lr[8][AUD2M_SRCN];
    uint32_t stat_chunks, stat_voice_chunks, stat_fallback;
} aud2m_mixer;

/* guest constants (sonic2app.exe .rdata, VERIFIED by reading the image) */
#define K_SILENT_LO  (-3.0518509447574615e-05f)  /* 0x899040 */
#define K_SILENT_HI  (3.0518509447574615e-05f)   /* 0x89903C */
#define K_RATE_OUT   48000.0f                    /* 0x897100 */
#define K_CLEAR0     1.1921292752958834e-07f     /* 0x8971F4: first sample of a cleared buffer (anti-denormal) */
#define K_RATE_MIN   0.0078125f                  /* 0x899BF0 */
#define K_RATE_MAX   128.0f                      /* 0x899BBC */
#define K_TWO32      4294967296.0f               /* 0x904DF8 */

/* (double)(int32)x with the guest's FILD of an unsigned count (+2^32 when the sign bit is set) */
static inline float u2fl(uint32_t x) {
    float f = (float)(int32_t)x;                 /* exact below 2^24, the guest's PC24 rounding above */
    if ((int32_t)x < 0) f = f + K_TWO32;
    return f;
}
static inline uint32_t trunc_u32(float v) {     /* FISTP qword with RC = chop, low dword */
    const double t = __builtin_trunc((double)v);
    return (t >= -9223372036854775808.0 && t < 9223372036854775808.0) ? (uint32_t)(uint64_t)(int64_t)t : 0u;
}
static void set_clear(aud2m_set *B) {           /* 0x832D40 */
    for (uint32_t i = 0; i < B->cap && i < 16; i++) {
        float *b = B->ch[i];
        b[0] = K_CLEAR0;
        if (B->n > 1) memset(b + 1, 0, 4u * (B->n - 1));
        B->fl[i] = 0;
    }
}
static inline float *set_ch(const aud2m_set *B, uint32_t c) { return (c < B->cap && c < 16) ? B->ch[c] : 0; }

/* ------------------------------------------------------------------------------------- the per-voice chain */
/* gain stage 0x84BDA0 (from the envelope generator 0x84CBA0 without a program: a2 = level), in place on B (the
 * guest's local copy L = 0x84BA80(B) has B's buffers' shape; each output depends only on its own input sample) */
static void stage_gain(aud2m_voice *v, aud2m_set *B) {
    const float cur = v->vol, prev = v->vol_prev, a2 = v->level;
    v->src(v->src_ctx, B);                       /* the source */
    if (v->env_in_src) return;                   /* the envelope already applied by the source callback */
    if (cur == prev) {
        const float g = a2 * cur;
        if (g == 1.0f) return;
        if (g == 0.0f) { if (B->act) memset(B->fl, 0, B->act > 16 ? 16 : B->act); return; }
        for (uint32_t c = 0; c < B->act && c < 16; c++) {
            float *p = set_ch(B, c);
            if (B->fl[c] == 1 && p) {
                const uint32_t n = B->n;
                uint32_t i = 0;
#if AUD2M_NEON
                const float32x4_t gv = vdupq_n_f32(g);
                for (; i + 4 <= n; i += 4) vst1q_f32(p + i, vmulq_f32(vld1q_f32(p + i), gv));
#endif
                for (; i < n; i++) p[i] = p[i] * g;
                B->fl[c] = 1;
            } else B->fl[c] = 0;
        }
        return;
    }
    const float step = (cur - prev) / u2fl(B->n);
    for (uint32_t c = 0; c < B->act && c < 16; c++) {
        float *p = set_ch(B, c);
        if (B->fl[c] == 1 && p) {
            const uint32_t n = B->n;
            uint32_t i = 0;
#if AUD2M_NEON
            static const float idx0[4] = { 0.0f, 1.0f, 2.0f, 3.0f };
            float32x4_t iv = vld1q_f32(idx0);
            const float32x4_t four = vdupq_n_f32(4.0f), sv = vdupq_n_f32(step), pv = vdupq_n_f32(prev), av = vdupq_n_f32(a2);
            for (; i + 4 <= n; i += 4) {
                const float32x4_t gi = vmulq_f32(vaddq_f32(vmulq_f32(iv, sv), pv), av);
                vst1q_f32(p + i, vmulq_f32(gi, vld1q_f32(p + i)));
                iv = vaddq_f32(iv, four);
            }
#endif
            for (; i < n; i++) {
                const float gi = (u2fl(i) * step + prev) * a2;
                p[i] = gi * p[i];
            }
            B->fl[c] = 1;
        } else B->fl[c] = 0;
    }
    v->vol_prev = cur;
}
/* biquad 0x842500 (sa2v_native_cri.c's order) */
static inline float bq_run(aud2m_bq *q, float x) {
    float v = q->b0 * x;
    v = v + q->b2 * q->x2;
    q->x2 = q->x1;
    v = q->b1 * q->x1 + v;
    q->x1 = x;
    v = v - q->a2 * q->y2;
    q->y2 = q->y1;
    v = v - q->a1 * q->y1;
    q->y1 = v;
    return v * q->gain;
}
static void stage_filter(aud2m_voice *v, aud2m_set *B) {   /* 0x849B60 */
    stage_gain(v, B);
    if (v->f_en0 == 0.0f || v->f_en1 == 0.0f) return;     /* FCOM 0 vs each enable: equal (only) skips */
    for (uint32_t c = 0; c < B->act; c++) {
        if (!B->fl[c]) continue;
        float *p = set_ch(B, c);
        const uint32_t n = p ? B->n : 0;
        if (!n) continue;
        aud2m_bq *const q = &v->bq[c & 7];
        const float b0 = q->b0, b1 = q->b1, b2 = q->b2, a1 = q->a1, a2 = q->a2, gn = q->gain;
        float x1 = q->x1, x2 = q->x2, y1 = q->y1, y2 = q->y2;
        for (uint32_t i = 0; i < n; i++) {
            const float x = p[i];
            float r = b0 * x;
            r = r + b2 * x2;
            x2 = x1;
            r = b1 * x1 + r;
            x1 = x;
            r = r - a2 * y2;
            y2 = y1;
            r = r - a1 * y1;
            y1 = r;
            p[i] = r * gn;
        }
        q->x1 = x1; q->x2 = x2; q->y1 = y1; q->y2 = y2;
    }
}
/* the converter's process call 0x8494D0(B, srate, a3 input, a4 output, a5 start); returns EAX */
static uint32_t stage_resample(aud2m_mixer *X, aud2m_voice *v, aud2m_set *B, float srate, uint32_t a3, uint32_t a4, uint32_t a5) {
    aud2m_set L;
    memset(&L, 0, sizeof L);
    L.cap = 8; L.act = 0; L.n = a3; L.rate = srate;
    for (uint32_t i = 0; i < 8; i++) L.ch[i] = X->lr[i];
    stage_filter(v, &L);
    if (a3 < L.n) { set_clear(B); return 0; }
    const uint32_t nch = L.act;
    const float rate = v->rate;
    float ph_out = v->phase;
    for (uint32_t ch = 0; ch < nch; ch++) {
        float *out = set_ch(B, ch);
        if (L.fl[ch] == 0) {                      /* 0x84979C: silent input */
            v->h0[ch & 7] = 0.0f; v->h1[ch & 7] = 0.0f;
            v->first[ch & 7] = 0;
            if (B->fl[ch] == 1 && out) memset(out + a5, 0, 4u * a4);
            const float php = u2fl(a4 - 1u) * rate + v->phase;
            const float iv = u2fl((uint32_t)trunc_u32(php));
            const float fr = php - iv;
            ph_out = fr + rate;
            continue;
        }
        if (a5 != 0 && B->fl[ch] == 0 && out) memset(out, 0, 4u * a5);
        const float *in = set_ch(&L, ch);
        const uint32_t avail = in ? L.n : 0;
        float ph = v->phase, s0, s1;
        uint32_t k = 0;
        if (v->first[ch & 7]) { s0 = 0.0f; s1 = in[0]; k = 1; v->first[ch & 7] = 0; }
        else { s0 = v->h0[ch & 7]; s1 = v->h1[ch & 7]; }
        float *o = out + a5;
        if (rate <= 1.0f) {
            for (uint32_t j = 0; j < a4; j++) {
                if (ph >= 1.0f && k < avail) { ph = ph - 1.0f; s0 = s1; s1 = in[k++]; }
                o[j] = (1.0f - ph) * s0 + s1 * ph;
                ph = ph + rate;
            }
        } else {
            for (uint32_t j = 0; j < a4; j++) {
                while (ph >= 1.0f && k < avail) { ph = ph - 1.0f; s0 = s1; s1 = in[k++]; }
                o[j] = (1.0f - ph) * s0 + s1 * ph;
                ph = ph + rate;
            }
        }
        v->h0[ch & 7] = s0; v->h1[ch & 7] = s1;
        B->fl[ch] = 1;
        ph_out = ph;
    }
    v->phase = ph_out;
    B->act = nch;
    return nch ? a4 : 0;
}
/* the rate stage 0x84ABB0: input need, then chunks of <= 128 */
static void stage_rate(aud2m_mixer *X, aud2m_voice *v, aud2m_set *B) {
    const float rate = v->rate;
    if (rate == 1.0f) { stage_filter(v, B); return; }
    /* outside [1/128, 128]: the guest reports, clamps and leaves B as it is (voice marked non-native at sync) */
    if (!(K_RATE_MIN < rate) || K_RATE_MAX < rate) return;
    const float srate = B->rate * rate;
    const uint32_t n = B->n;
    if (B->cap) memset(B->fl, 0, B->cap > 16 ? 16 : B->cap);
    float vneed = n ? u2fl(n - 1u) * rate + v->phase : v->phase;     /* 0x849910 */
    if (v->first[0] == 1) vneed = vneed + 1.0f;
    uint32_t done = 0, k = 0;
    if (n == 0) return;
    for (;;) {
        if (k > 0x80) return;
        k++;
        const float t0 = (K_RATE_MAX < vneed) ? K_RATE_MAX : vneed;  /* FCOM: max >= v (or unordered) keeps v */
        uint32_t in, out;
        if (!(1.0f < vneed)) { out = n - done; in = 0; }
        else {
            float t = t0;
            if (v->first[0] == 1 && t != 0.0f) t = t - 1.0f;
            const float x = (t - v->phase) / rate + 1.0f;
            uint32_t c = trunc_u32(x);
            const float f1 = 1.0f - (x - u2fl(c));
            const float f2 = f1 * rate;
            if (f2 < 1.0f) c = c + 1;
            if (c > 0x80) c = 0x80;
            float y = c ? u2fl(c - 1u) * rate + v->phase : v->phase;
            if (v->first[0] == 1) y = y + 1.0f;
            in = trunc_u32(y);
            if (in > 0x80) in = 0x80;
            out = c;
        }
#ifdef AUD2M_DEBUG
        AUD2M_DEBUG(v, in, out, done, vneed);
#endif
        done += stage_resample(X, v, B, srate, in, out, done);
        vneed = vneed - u2fl(in);
        if (vneed < 0.0f) vneed = 0.0f;
        if (!(done < n)) return;
    }
}
static void stage_predelay(aud2m_mixer *X, aud2m_voice *v, aud2m_set *B) {   /* 0x849C70 */
    if (v->pd_on == 0) { stage_rate(X, v, B); return; }
    B->fl[0] = 0; B->act = 1;
    v->pd_count += B->n;
    const float el = (float)((double)u2fl(v->pd_count) / B->rate);           /* FILD, FDIV m32 */
    const float ms = (float)((double)el * 1000.0);                             /* FMUL m64 [904F40h] */
    if (!(v->pd_ms > ms) && !(v->pd_ms != v->pd_ms || ms != ms)) v->pd_on = 0;
    (void)X;
}
static void stage_pause(aud2m_mixer *X, aud2m_voice *v, aud2m_set *B) {      /* 0x849D00 */
    if (v->paused == 0) { stage_predelay(X, v, B); return; }
    if (B->cap) memset(B->fl, 0, B->cap > 16 ? 16 : B->cap);
    B->act = 0;
}
/* ramped mix 0x841970 (8 * ceil(n / 8) elements), mix with gain 0x8418B0, add 0x832DA0 */
static inline uint32_t n8(uint32_t n) { return n ? 8u * (((n - 1u) >> 3) + 1u) : 0u; }
static void mix_ramp(float *d, const float *s, uint32_t n, float step, float start) {
    const uint32_t m = n8(n);
    uint32_t i = 0;
#if AUD2M_NEON
    static const float idx0[4] = { 0.0f, 1.0f, 2.0f, 3.0f };
    float32x4_t iv = vld1q_f32(idx0);
    const float32x4_t four = vdupq_n_f32(4.0f), sv = vdupq_n_f32(step), stv = vdupq_n_f32(start);
    for (; i + 4 <= m; i += 4) {
        const float32x4_t g = vaddq_f32(vmulq_f32(iv, sv), stv);
        vst1q_f32(d + i, vaddq_f32(vmulq_f32(g, vld1q_f32(s + i)), vld1q_f32(d + i)));
        iv = vaddq_f32(iv, four);
    }
#endif
    for (; i < m; i++) d[i] = (u2fl(i) * step + start) * s[i] + d[i];
}
static void mix_gain(float *d, const float *s, uint32_t n, float g) {
    const uint32_t m = n8(n);
    uint32_t i = 0;
#if AUD2M_NEON
    const float32x4_t gv = vdupq_n_f32(g);
    for (; i + 4 <= m; i += 4) vst1q_f32(d + i, vaddq_f32(vmulq_f32(vld1q_f32(s + i), gv), vld1q_f32(d + i)));
#endif
    for (; i < m; i++) d[i] = s[i] * g + d[i];
}
static void mix_add(float *d, const float *s, uint32_t n) {
    const uint32_t m = n8(n);
    uint32_t i = 0;
#if AUD2M_NEON
    for (; i + 4 <= m; i += 4) vst1q_f32(d + i, vaddq_f32(vld1q_f32(d + i), vld1q_f32(s + i)));
#endif
    for (; i < m; i++) d[i] = d[i] + s[i];
}
static void mix_one(float *out, const float *in, uint32_t n, float *pnew, float *pold, uint32_t ln) {
    const float nw = *pnew, od = *pold;
    if (!(od == nw)) {                           /* FUCOM: unequal or unordered: ramp */
        mix_ramp(out, in, n, (nw - od) / u2fl(ln), od);
        *pold = *pnew;
    } else if (nw == 1.0f) mix_add(out, in, n);
    else mix_gain(out, in, n, nw);
}
/* the matrix mixer 0x841D90 for one voice into the bus */
static void stage_matrix(aud2m_mixer *X, aud2m_voice *v, aud2m_set *B) {
    aud2m_set L;
    memset(&L, 0, sizeof L);
    L.cap = 8; L.act = 0; L.n = 0x80; L.rate = K_RATE_OUT;
    for (uint32_t i = 0; i < 8; i++) L.ch[i] = X->lm[i];
    stage_pause(X, v, &L);
    if (L.act == 0) return;
    for (uint32_t ch = 0; ch < 8; ch++) {
        const float *in = L.ch[ch];
        if (!L.fl[ch]) continue;
        for (uint32_t k = 0; k < 8; k++) {
            float *out = set_ch(B, k);
            if (!out) continue;
            float *pn = &v->mn[k + 8 * ch], *po = &v->mo[k + 8 * ch];
            if (*po == *pn && K_SILENT_LO < *pn && K_SILENT_HI > *pn) continue;   /* silent and unchanged */
            mix_one(out, in, B->n, pn, po, L.n);
            B->fl[k] = 1;
        }
    }
    if (!L.fl[0]) return;
    for (uint32_t k = 0; k < 8; k++) {           /* sends 8..15 from input channel 0 */
        const float nw = v->sn[k], od = v->so[k];
        if (nw < K_SILENT_HI && od < K_SILENT_HI) continue;
        float *out = set_ch(B, 8 + k);
        if (!out) continue;
        mix_one(out, L.ch[0], B->n, &v->sn[k], &v->so[k], L.n);
        B->fl[8 + k] = 1;
    }
}

/* ------------------------------------------------------------------------------------------------ reverb */
/* sa2v_cri_reverb_block (sa2v_native_cri.c) on the mixer's own copy of the unit; in = b0 (0 when silent) */
static void reverb_block(aud2m_reverb *R, float *b0, float *b1, float *b2, float *b3, uint32_t n, int silent) {
    for (uint32_t i = 0; i < n; i++) {
        const float in = silent ? 0.0f : b0[i];
        const float a = R->pre * in * R->kp;
        uint32_t wn = (R->sw[0] + 1u) & R->sm[0];
        float x = R->sr[0][(R->sw[0] - R->sd[0] + 1u) & R->sm[0]];
        R->sr[0][wn] = a;
        R->sw[0] = wn;
        for (int k = 1; k < 6; k++) {
            wn = (R->sw[k] + 1u) & R->sm[k];
            const float d = R->sr[k][(R->sw[k] - R->sd[k] + 1u) & R->sm[k]];
            R->sr[k][wn] = R->sg[k] * d + x;
            x = d * R->sh[k] - x * R->sg[k];
            R->sw[k] = wn;
        }
        float c[12];
        for (int k = 0; k < 9; k++) c[k] = R->cring[k][(R->cwi[k] - R->cdel[k] + 1u) & R->cmask[k]];
        c[9] = c[10] = c[11] = 0.0f;
        float yy[12];
#if AUD2M_NEON
        /* the nine combs as three 4-wide vectors, the operation order of sa2v_native_cri.c's NEON path (the game
         * build's reverb on the Vita), so the Vita output matches it */
        const float32x4_t xv = vdupq_n_f32(x);
        for (int q = 0; q < 12; q += 4) {
            const float32x4_t dv = vld1q_f32(c + q), x1v = vld1q_f32(R->x1 + q), x2v = vld1q_f32(R->x2 + q);
            const float32x4_t y1v = vld1q_f32(R->y1 + q), y2v = vld1q_f32(R->y2 + q);
            float32x4_t v = vmulq_f32(vld1q_f32(R->f0 + q), dv);
            v = vaddq_f32(v, vmulq_f32(vld1q_f32(R->f2 + q), x2v));
            v = vaddq_f32(vmulq_f32(vld1q_f32(R->f1 + q), x1v), v);
            v = vsubq_f32(v, vmulq_f32(vld1q_f32(R->a2 + q), y2v));
            v = vsubq_f32(v, vmulq_f32(vld1q_f32(R->a1 + q), y1v));
            vst1q_f32(R->x2 + q, x1v); vst1q_f32(R->x1 + q, dv);
            vst1q_f32(R->y2 + q, y1v); vst1q_f32(R->y1 + q, v);
            vst1q_f32(yy + q, vaddq_f32(vmulq_f32(vmulq_f32(v, vld1q_f32(R->og + q)), vld1q_f32(R->gain + q)), xv));
        }
#else
        for (int k = 0; k < 9; k++) {
            float v = R->f0[k] * c[k];
            v = v + R->f2[k] * R->x2[k];
            v = R->f1[k] * R->x1[k] + v;
            v = v - R->a2[k] * R->y2[k];
            v = v - R->a1[k] * R->y1[k];
            R->x2[k] = R->x1[k]; R->x1[k] = c[k]; R->y2[k] = R->y1[k]; R->y1[k] = v;
            yy[k] = (v * R->og[k]) * R->gain[k] + x;
        }
#endif
        for (int k = 0; k < 9; k++) {
            R->cwi[k] = (R->cwi[k] + 1u) & R->cmask[k];
            R->cring[k][R->cwi[k]] = yy[k];
        }
        const float A = 1.600000023841858f, Bc = 1.2999999523162842f, C = 0.7692307829856873f, D = 0.625f,
                    F = 1.399999976158142f, G = 0.7142857313156128f, H = 1.7999999523162842f, I = 0.5555555820465088f;
        float s0 = c[0] * A - c[1] * Bc;
        s0 = s0 + c[2]; s0 = s0 - c[3] * C; s0 = s0 + c[4] * D; s0 = s0 + c[5] * F; s0 = s0 + c[6] * G;
        s0 = s0 + c[7] * H; s0 = s0 + c[8] * I;
        float s1 = c[1] * C + c[0] * D;
        s1 = c[2] + s1; s1 = c[3] * Bc + s1; s1 = s1 + A * c[4]; s1 = s1 + c[5] * G; s1 = s1 + c[6] * F;
        s1 = s1 + I * c[7]; s1 = s1 + c[8] * H;
        b0[i] = s0; b1[i] = s1; b2[i] = -s1; b3[i] = -b0[i];
    }
}

/* audio_mixfast (run.cfg audio_mixfast=1, host env SA2V_AUD2M_FAST; default 0 = reverb_block above): the same reverb
 * with every per-sample operation unchanged (same float operations on the same operands in the same order, the NEON
 * lanes as above), only the unit's state held in locals for the chunk: the original reads indices, gains and the comb
 * biquad states through R on every sample, and the compiler must reload them after each delay-line store (float
 * stores may alias R's float fields). The ring reads still precede the ring writes of the same stage, as above.
 * Bit-identity old vs new: work/audio-mixfast (shadow harness, both paths on the same snapshot every block). */
#ifndef AUD2M_MUT
#define AUD2M_MUT 0                              /* harness mutants only (must make the shadow check fail) */
#endif
#if AUD2M_MUT == 2
#define AUD2M_GLUE_MUT && i == 0                 /* mutant 2: only channel 0 copied (stereo sources must differ) */
#else
#define AUD2M_GLUE_MUT
#endif
static void reverb_block_fast(aud2m_reverb *R, float *b0, float *b1, float *b2, float *b3, uint32_t n, int silent) {
    const float pre = R->pre, kp = R->kp;
    uint32_t sw0 = R->sw[0]; const uint32_t sm0 = R->sm[0], sd0 = R->sd[0]; float *const sr0 = R->sr[0];
    uint32_t sw[6], sm[6], sd[6]; float sg[6], sh[6], *sr[6];
    for (int k = 1; k < 6; k++) { sw[k] = R->sw[k]; sm[k] = R->sm[k]; sd[k] = R->sd[k]; sg[k] = R->sg[k]; sh[k] = R->sh[k]; sr[k] = R->sr[k]; }
    uint32_t cwi[9], cmask[9], cdel[9]; float *cr[9];
    for (int k = 0; k < 9; k++) { cwi[k] = R->cwi[k]; cmask[k] = R->cmask[k]; cdel[k] = R->cdel[k]; cr[k] = R->cring[k]; }
    const float A = 1.600000023841858f, Bc = 1.2999999523162842f, C = 0.7692307829856873f, D = 0.625f,
                F = 1.399999976158142f, G = 0.7142857313156128f, H = 1.7999999523162842f, I = 0.5555555820465088f;
#if AUD2M_NEON
    /* rv1215a: 3-pass loop-fission of reverb_block_fast to eliminate 33-Q-register NEON spills on 16-Q Cortex-A9
     * (each 4-comb group keeps only 11 Q registers live across the 128-sample loop) + -360 dB denormal flush */
    if (__builtin_expect(n <= 256u, 1)) {
        float xbuf[256];
        float cbuf[9][256];
        for (uint32_t i = 0; i < n; i++) {
            const float in = silent ? 0.0f : b0[i];
            const float a = pre * in * kp;
            uint32_t wn = (sw0 + 1u) & sm0;
            float x = sr0[(sw0 - sd0 + 1u) & sm0];
            sr0[wn] = a;
            sw0 = wn;
            for (int k = 1; k < 6; k++) {
                wn = (sw[k] + 1u) & sm[k];
                const float d = sr[k][(sw[k] - sd[k] + 1u) & sm[k]];
                sr[k][wn] = sg[k] * d + x;
                x = d * sh[k] - x * sg[k];
                sw[k] = wn;
            }
            xbuf[i] = x;
        }
        const uint32x4_t vabs_mask = vdupq_n_u32(0x7FFFFFFFu);
        const float32x4_t vden_thr = vdupq_n_f32(1e-18f);
        for (int q = 0; q < 2; q++) {
            const int k0 = 4 * q;
            const float32x4_t f0v = vld1q_f32(R->f0 + k0), f1v = vld1q_f32(R->f1 + k0), f2v = vld1q_f32(R->f2 + k0);
            const float32x4_t a1v = vld1q_f32(R->a1 + k0), a2v = vld1q_f32(R->a2 + k0);
            const float32x4_t ogv = vld1q_f32(R->og + k0), gnv = vld1q_f32(R->gain + k0);
            float32x4_t x1v = vld1q_f32(R->x1 + k0), x2v = vld1q_f32(R->x2 + k0);
            float32x4_t y1v = vld1q_f32(R->y1 + k0), y2v = vld1q_f32(R->y2 + k0);
            uint32_t w0 = cwi[k0], w1 = cwi[k0 + 1], w2 = cwi[k0 + 2], w3 = cwi[k0 + 3];
            const uint32_t m0 = cmask[k0], m1 = cmask[k0 + 1], m2 = cmask[k0 + 2], m3 = cmask[k0 + 3];
            const uint32_t d0 = cdel[k0] - 1u, d1 = cdel[k0 + 1] - 1u, d2 = cdel[k0 + 2] - 1u, d3 = cdel[k0 + 3] - 1u;
            float *const r0 = cr[k0], *const r1 = cr[k0 + 1], *const r2 = cr[k0 + 2], *const r3 = cr[k0 + 3];
            float *const o0 = cbuf[k0], *const o1 = cbuf[k0 + 1], *const o2 = cbuf[k0 + 2], *const o3 = cbuf[k0 + 3];
            for (uint32_t i = 0; i < n; i++) {
                const float *p0 = r0 + ((w0 - d0) & m0), *p1 = r1 + ((w1 - d1) & m1);
                const float *p2 = r2 + ((w2 - d2) & m2), *p3 = r3 + ((w3 - d3) & m3);
                o0[i] = *p0; o1[i] = *p1; o2[i] = *p2; o3[i] = *p3;
                float32x4_t dv = vld1q_lane_f32(p0, vdupq_n_f32(0.0f), 0);
                dv = vld1q_lane_f32(p1, dv, 1); dv = vld1q_lane_f32(p2, dv, 2); dv = vld1q_lane_f32(p3, dv, 3);
                float32x4_t v = vmulq_f32(f0v, dv);
                v = vaddq_f32(v, vmulq_f32(f2v, x2v));
                v = vaddq_f32(vmulq_f32(f1v, x1v), v);
                v = vsubq_f32(v, vmulq_f32(a2v, y2v));
                v = vsubq_f32(v, vmulq_f32(a1v, y1v));
                /* flush inaudible subnormals (<-360 dB) so aud2m_rvskip engages cleanly */
                const uint32x4_t keep = sa2v_vcge_f32(vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(v), vabs_mask)), vden_thr);
                v = vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(v), keep));
                x2v = x1v; x1v = dv; y2v = y1v; y1v = v;
                float32x4_t yv = vaddq_f32(vmulq_f32(vmulq_f32(v, ogv), gnv), vdupq_n_f32(xbuf[i]));
                w0 = (w0 + 1u) & m0; w1 = (w1 + 1u) & m1; w2 = (w2 + 1u) & m2; w3 = (w3 + 1u) & m3;
                vst1q_lane_f32(r0 + w0, yv, 0); vst1q_lane_f32(r1 + w1, yv, 1);
                vst1q_lane_f32(r2 + w2, yv, 2); vst1q_lane_f32(r3 + w3, yv, 3);
            }
            cwi[k0] = w0; cwi[k0 + 1] = w1; cwi[k0 + 2] = w2; cwi[k0 + 3] = w3;
            vst1q_f32(R->x1 + k0, x1v); vst1q_f32(R->x2 + k0, x2v);
            vst1q_f32(R->y1 + k0, y1v); vst1q_f32(R->y2 + k0, y2v);
        }
        /* Comb 8 (single scalar lane) */
        {
            const float f0 = R->f0[8], f1 = R->f1[8], f2 = R->f2[8], a1 = R->a1[8], a2 = R->a2[8], og = R->og[8], gn = R->gain[8];
            float x1 = R->x1[8], x2 = R->x2[8], y1 = R->y1[8], y2 = R->y2[8];
            uint32_t w8 = cwi[8]; const uint32_t m8 = cmask[8], d8 = cdel[8] - 1u;
            float *const r8 = cr[8], *const o8 = cbuf[8];
            for (uint32_t i = 0; i < n; i++) {
                const float c8 = r8[(w8 - d8) & m8];
                o8[i] = c8;
                float v = f0 * c8;
                v = v + f2 * x2;
                v = f1 * x1 + v;
                v = v - a2 * y2;
                v = v - a1 * y1;
                if (v < 1e-18f && v > -1e-18f) v = 0.0f;
                x2 = x1; x1 = c8; y2 = y1; y1 = v;
                w8 = (w8 + 1u) & m8;
                r8[w8] = (v * og) * gn + xbuf[i];
            }
            cwi[8] = w8; R->x1[8] = x1; R->x2[8] = x2; R->y1[8] = y1; R->y2[8] = y2;
        }
        for (uint32_t i = 0; i < n; i++) {
            float s0 = cbuf[0][i] * A - cbuf[1][i] * Bc;
            s0 = s0 + cbuf[2][i]; s0 = s0 - cbuf[3][i] * C; s0 = s0 + cbuf[4][i] * D; s0 = s0 + cbuf[5][i] * F; s0 = s0 + cbuf[6][i] * G;
            s0 = s0 + cbuf[7][i] * H; s0 = s0 + cbuf[8][i] * I;
            float s1 = cbuf[1][i] * C + cbuf[0][i] * D;
            s1 = cbuf[2][i] + s1; s1 = cbuf[3][i] * Bc + s1; s1 = s1 + A * cbuf[4][i]; s1 = s1 + cbuf[5][i] * G; s1 = s1 + cbuf[6][i] * F;
            s1 = s1 + I * cbuf[7][i]; s1 = s1 + cbuf[8][i] * H;
            b0[i] = s0; b1[i] = s1; b2[i] = -s1; b3[i] = -s0;
        }
        R->sw[0] = sw0;
        for (int k = 1; k < 6; k++) R->sw[k] = sw[k];
        for (int k = 0; k < 9; k++) R->cwi[k] = cwi[k];
        return;
    }
    float32x4_t f0v[3], f1v[3], f2v[3], a1v[3], a2v[3], ogv[3], gnv[3], x1v[3], x2v[3], y1v[3], y2v[3];
    for (int q = 0; q < 3; q++) {
        f0v[q] = vld1q_f32(R->f0 + 4 * q); f1v[q] = vld1q_f32(R->f1 + 4 * q); f2v[q] = vld1q_f32(R->f2 + 4 * q);
        a1v[q] = vld1q_f32(R->a1 + 4 * q); a2v[q] = vld1q_f32(R->a2 + 4 * q);
        ogv[q] = vld1q_f32(R->og + 4 * q); gnv[q] = vld1q_f32(R->gain + 4 * q);
        x1v[q] = vld1q_f32(R->x1 + 4 * q); x2v[q] = vld1q_f32(R->x2 + 4 * q);
        y1v[q] = vld1q_f32(R->y1 + 4 * q); y2v[q] = vld1q_f32(R->y2 + 4 * q);
    }
#else
    float f0[9], f1[9], f2[9], a1[9], a2[9], og[9], gn[9], x1[9], x2[9], y1[9], y2[9];
    for (int k = 0; k < 9; k++) {
        f0[k] = R->f0[k]; f1[k] = R->f1[k]; f2[k] = R->f2[k]; a1[k] = R->a1[k]; a2[k] = R->a2[k];
        og[k] = R->og[k]; gn[k] = R->gain[k]; x1[k] = R->x1[k]; x2[k] = R->x2[k]; y1[k] = R->y1[k]; y2[k] = R->y2[k];
    }
#endif
    for (uint32_t i = 0; i < n; i++) {
        const float in = silent ? 0.0f : b0[i];
        const float a = pre * in * kp;
        uint32_t wn = (sw0 + 1u) & sm0;
        float x = sr0[(sw0 - sd0 + 1u) & sm0];
        sr0[wn] = a;
        sw0 = wn;
        for (int k = 1; k < 6; k++) {
            wn = (sw[k] + 1u) & sm[k];
            const float d = sr[k][(sw[k] - sd[k] + 1u) & sm[k]];
            sr[k][wn] = sg[k] * d + x;
            x = d * sh[k] - x * sg[k];
            sw[k] = wn;
        }
        float c[12];
        const float *rp[9]; float *wp[9];
        for (int k = 0; k < 9; k++) { rp[k] = cr[k] + ((cwi[k] - cdel[k] + 1u) & cmask[k]); c[k] = *rp[k]; }
        for (int k = 0; k < 9; k++) { cwi[k] = (cwi[k] + 1u) & cmask[k]; wp[k] = cr[k] + cwi[k]; }
#if AUD2M_NEON
        /* the comb inputs loaded into the lanes and the comb outputs stored from the lanes straight from / to the delay
         * lines (no float array between the VFP and the NEON side; the same values, the same lane operations) */
        float32x4_t dv[3];
        dv[0] = vld1q_lane_f32(rp[0], vdupq_n_f32(0.0f), 0); dv[0] = vld1q_lane_f32(rp[1], dv[0], 1);
        dv[0] = vld1q_lane_f32(rp[2], dv[0], 2); dv[0] = vld1q_lane_f32(rp[3], dv[0], 3);
        dv[1] = vld1q_lane_f32(rp[4], vdupq_n_f32(0.0f), 0); dv[1] = vld1q_lane_f32(rp[5], dv[1], 1);
        dv[1] = vld1q_lane_f32(rp[6], dv[1], 2); dv[1] = vld1q_lane_f32(rp[7], dv[1], 3);
        dv[2] = vld1q_lane_f32(rp[8], vdupq_n_f32(0.0f), 0);
        const float32x4_t xv = vdupq_n_f32(x);
        float32x4_t yv[3];
        for (int q = 0; q < 3; q++) {
            float32x4_t v = vmulq_f32(f0v[q], dv[q]);
            v = vaddq_f32(v, vmulq_f32(f2v[q], x2v[q]));
            v = vaddq_f32(vmulq_f32(f1v[q], x1v[q]), v);
            v = vsubq_f32(v, vmulq_f32(a2v[q], y2v[q]));
            v = vsubq_f32(v, vmulq_f32(a1v[q], y1v[q]));
            x2v[q] = x1v[q]; x1v[q] = dv[q]; y2v[q] = y1v[q]; y1v[q] = v;
            yv[q] = vaddq_f32(vmulq_f32(vmulq_f32(v, ogv[q]), gnv[q]), xv);
        }
        vst1q_lane_f32(wp[0], yv[0], 0); vst1q_lane_f32(wp[1], yv[0], 1); vst1q_lane_f32(wp[2], yv[0], 2);
        vst1q_lane_f32(wp[3], yv[0], 3); vst1q_lane_f32(wp[4], yv[1], 0); vst1q_lane_f32(wp[5], yv[1], 1);
        vst1q_lane_f32(wp[6], yv[1], 2); vst1q_lane_f32(wp[7], yv[1], 3); vst1q_lane_f32(wp[8], yv[2], 0);
#else
        float yy[9];
        for (int k = 0; k < 9; k++) {
            float v = f0[k] * c[k];
            v = v + f2[k] * x2[k];
            v = f1[k] * x1[k] + v;
            v = v - a2[k] * y2[k];
            v = v - a1[k] * y1[k];
            x2[k] = x1[k]; x1[k] = c[k]; y2[k] = y1[k]; y1[k] = v;
            yy[k] = (v * og[k]) * gn[k] + x;
        }
        for (int k = 0; k < 9; k++) *wp[k] = yy[k];
#endif
        float s0 = c[0] * A - c[1] * Bc;
        s0 = s0 + c[2]; s0 = s0 - c[3] * C; s0 = s0 + c[4] * D; s0 = s0 + c[5] * F; s0 = s0 + c[6] * G;
        s0 = s0 + c[7] * H; s0 = s0 + c[8] * I;
        float s1 = c[1] * C + c[0] * D;
        s1 = c[2] + s1; s1 = c[3] * Bc + s1; s1 = s1 + A * c[4]; s1 = s1 + c[5] * G; s1 = s1 + c[6] * F;
        s1 = s1 + I * c[7]; s1 = s1 + c[8] * H;
#if AUD2M_MUT == 1
        if (i == 77) s1 = s1 + s1 * 1.1920929e-7f;   /* mutant 1: one ulp-scale error in one output sample per chunk */
#endif
        b0[i] = s0; b1[i] = s1; b2[i] = -s1; b3[i] = -s0;
    }
    R->sw[0] = sw0;
    for (int k = 1; k < 6; k++) R->sw[k] = sw[k];
    for (int k = 0; k < 9; k++) R->cwi[k] = cwi[k];
#if AUD2M_NEON
    for (int q = 0; q < 3; q++) {
        vst1q_f32(R->x1 + 4 * q, x1v[q]); vst1q_f32(R->x2 + 4 * q, x2v[q]);
        vst1q_f32(R->y1 + 4 * q, y1v[q]); vst1q_f32(R->y2 + 4 * q, y2v[q]);
    }
#else
    for (int k = 0; k < 9; k++) { R->x1[k] = x1[k]; R->x2[k] = x2[k]; R->y1[k] = y1[k]; R->y2[k] = y2[k]; }
#endif
}
int aud2m_fast;                                  /* run.cfg audio_mixfast (main.c), host env SA2V_AUD2M_FAST; 0 = original */
/* audio_mixfast: the source channels the chain reads after a pull (stage_resample and stage_filter read a channel only
 * when it is below act and flagged; stage_gain with env_in_src reads none) */
static inline int aud2m_src_reads(const aud2m_set *L, uint32_t i) { return i < L->act && L->fl[i] AUD2M_GLUE_MUT; }

/* ------------------------------------------------------------------------------------------------ public */
void aud2m_reverb_run(aud2m_mixer *X, float *b0, float *b1, float *b2, float *b3, uint32_t n, int silent);
aud2m_set *aud2m_mix_chunk(aud2m_mixer *X);
void aud2m_init(aud2m_mixer *X) {
    memset(X, 0, sizeof *X);
    X->bus.cap = AUD2M_BUSCH; X->bus.act = AUD2M_BUSCH; X->bus.n = AUD2M_N; X->bus.rate = K_RATE_OUT;
    for (uint32_t i = 0; i < AUD2M_BUSCH; i++) X->bus.ch[i] = X->busd[i];
}
#define RD32(a) ({ uint32_t v_; memcpy(&v_, g + (uint32_t)(a), 4); v_; })
#define RDF(a)  ({ float v_; memcpy(&v_, g + (uint32_t)(a), 4); v_; })
#if !defined(__arm__)                           /* host tests: a copy of the unit (the game uses aud2m_reverb_bind) */
static float aud2m_ring_pool[1u << 16];          /* reverb delay lines (the game's: ~61 K floats) */
/* the reverb unit at guest address r (read on the audio thread, once): parameters and delay-line contents copied
 * into the mixer's own state; returns 0, or -1 when the rings do not fit the pool */
int aud2m_reverb_import(aud2m_mixer *X, const uint8_t *g, uint32_t r) {
    aud2m_reverb *R = &X->rev;
    memset(R, 0, sizeof *R);
    static const uint32_t F[6][6] = {{0x734, 0x738, 0x728, 0x730, 0, 0},
        {0x680, 0x684, 0x674, 0x67C, 0x68C, 0x690}, {0x6A4, 0x6A8, 0x698, 0x6A0, 0x6B0, 0x6B4},
        {0x6C8, 0x6CC, 0x6BC, 0x6C4, 0x6D4, 0x6D8}, {0x6EC, 0x6F0, 0x6E0, 0x6E8, 0x6F8, 0x6FC},
        {0x710, 0x714, 0x704, 0x70C, 0x71C, 0x720}};
    uint32_t used = 0;
    R->on = RD32(r + 0x80C); R->pre = RDF(r + 0x744); R->kp = 0.1111111119389534f;   /* [0x93290C] */
    for (int k = 0; k < 6; k++) {
        R->sw[k] = RD32(r + F[k][0]); R->sm[k] = RD32(r + F[k][1]); R->sd[k] = RD32(r + F[k][3]);
        R->sg[k] = k ? RDF(r + F[k][4]) : 0; R->sh[k] = k ? RDF(r + F[k][5]) : 0;
        const uint32_t len = R->sm[k] + 1u;
        if (used + len > sizeof aud2m_ring_pool / 4) return -1;
        R->sr[k] = aud2m_ring_pool + used; memcpy(R->sr[k], g + RD32(r + F[k][2]), 4u * len); used += len;
    }
    for (int k = 0; k < 9; k++) {
        const uint32_t c = r + 0x1C + 0xB4 * k, b = c + 0x20;
        R->cwi[k] = RD32(c + 0x10); R->cmask[k] = RD32(c + 0x14); R->cdel[k] = RD32(c + 0x0C);
        R->gain[k] = RDF(c + 0x1C);
        R->og[k] = RDF(b + 0x08); R->a1[k] = RDF(b + 0x14); R->a2[k] = RDF(b + 0x18);
        R->f0[k] = RDF(b + 0x54); R->f1[k] = RDF(b + 0x58); R->f2[k] = RDF(b + 0x5C);
        R->y1[k] = RDF(b + 0x34); R->y2[k] = RDF(b + 0x38); R->x1[k] = RDF(b + 0x78); R->x2[k] = RDF(b + 0x7C);
        const uint32_t len = R->cmask[k] + 1u;
        if (used + len > sizeof aud2m_ring_pool / 4) return -1;
        R->cring[k] = aud2m_ring_pool + used; memcpy(R->cring[k], g + RD32(c + 0x04), 4u * len); used += len;
    }
    return 0;
}
#endif
/* one voice's parameters from the guest objects (audio thread, during the drain, under the renderer's locks):
 * M = the voice's matrix (CriSrMixer8 input), the chain under it walked by vtable. Returns 1 when the voice can
 * run natively. The source callback is the caller's. */
#define VT_VCC   0x00899C10u
#define VT_PRED  0x00899C04u
#define VT_RATE  0x00899B88u
#define VT_FILT  0x00899BF8u
#define VT_ENV   0x00899B7Cu
#define VT_SRC   0x00899C1Cu
int aud2m_voice_sync(aud2m_voice *v, const uint8_t *g, uint32_t M, uint32_t env_in_src) {
    v->id = M; v->used = 1; v->native = 0; v->env_in_src = env_in_src;
    memcpy(v->mn, g + M + 4, 256); memcpy(v->sn, g + M + 0x104, 32);
    memcpy(v->mo, g + M + 0x124, 256); memcpy(v->so, g + M + 0x224, 32);
    static const uint32_t want[6] = {VT_VCC, VT_PRED, VT_RATE, VT_FILT, VT_ENV, VT_SRC};
    uint32_t N = RD32(M);
    for (int i = 0; i < 6; i++) {
        if (!N || RD32(N) != want[i]) return 0;          /* another topology: stays on the CRI path */
        switch (i) {
        case 0: v->paused = RD32(N + 0x1C); break;
        case 1: v->pd_on = RD32(N + 0x24); v->pd_count = RD32(N + 0x20); v->pd_ms = RDF(N + 0x1C); break;
        case 2: v->rate = RDF(N + 0x1C); v->phase = RDF(N + 0x20);
                for (int c = 0; c < 8; c++) { v->h0[c] = RDF(N + 0x24 + 4 * c); v->h1[c] = RDF(N + 0x44 + 4 * c); v->first[c] = g[N + 0x64 + c]; }
                if (!(K_RATE_MIN < v->rate) || K_RATE_MAX < v->rate) return 0;
                break;
        case 3: v->f_en0 = RDF(N + 0x4C0); v->f_en1 = RDF(N + 0x4C4);
                for (int c = 0; c < 8; c++) {
                    const uint32_t q = N + 0x1C + 0x94 * c;
                    aud2m_bq *b = &v->bq[c];
                    b->gain = RDF(q + 0x08); b->a1 = RDF(q + 0x14); b->a2 = RDF(q + 0x18);
                    b->b0 = RDF(q + 0x54); b->b1 = RDF(q + 0x58); b->b2 = RDF(q + 0x5C);
                    b->y1 = RDF(q + 0x34); b->y2 = RDF(q + 0x38); b->x1 = RDF(q + 0x78); b->x2 = RDF(q + 0x7C);
                }
                break;
        case 4: v->env_node = N;
                if (!env_in_src && RD32(N + 0xE8) != 0) return 0;   /* an envelope program (0x84C2B0): not native */
                v->level = RDF(N + 0x1C); v->vol = RDF(N + 0x104); v->vol_prev = RDF(N + 0x108); break;
        default: break;
        }
        const uint32_t c = RD32(N + 8);
        N = c ? RD32(c) : 0;
    }
    v->native = 1;
    return 1;
#undef RD32
#undef RDF
}
/* one 128-sample chunk: the bus cleared, every used voice's chain + matrix in slot order (as 0x842310), then the
 * reverb on `rin` (4 x 128, in/out; in = rin[0] unless rin_silent) when the unit is on. Returns the bus. The FPU
 * rounding mode is chop for the duration (the render's _controlfp), restored afterwards. */
static aud2m_set *aud2m_mix_chunk_inner(aud2m_mixer *X) {
    set_clear(&X->bus);
    for (uint32_t i = 0; i < X->nv; i++) {
        aud2m_voice *v = &X->v[i];
        if (!v->used || !v->native) { if (v->used) X->stat_fallback++; continue; }
        stage_matrix(X, v, &X->bus);
        X->stat_voice_chunks++;
    }
    X->bus.act = X->bus.cap;
    X->stat_chunks++;
    return &X->bus;
}
aud2m_set *aud2m_mix_chunk(aud2m_mixer *X) {
    const int rm = fegetround();
    if (rm != FE_TOWARDZERO) fesetround(FE_TOWARDZERO);
    aud2m_set *B = aud2m_mix_chunk_inner(X);
    if (rm != FE_TOWARDZERO) fesetround(rm);
    return B;
}
/* the native state written back into the guest objects after each block, so that (a) main's status reads and
 * commands see the state the CRI path would have produced, and (b) the next drain's aud2m_voice_sync() copies
 * back exactly what main's commands changed (a sound start resets phase 0 / first 1 / matrix old: VERIFIED in the
 * h2 capture, 13 restarts in window B) and nothing else. Same chain walk as the sync. */
void aud2m_voice_writeback(const aud2m_voice *v, uint8_t *g, uint32_t M) {
#define WR32(a, x) do { uint32_t v_ = (x); memcpy(g + (uint32_t)(a), &v_, 4); } while (0)
#define WRF(a, x)  do { float v_ = (x); memcpy(g + (uint32_t)(a), &v_, 4); } while (0)
#define RD32w(a) ({ uint32_t v_; memcpy(&v_, g + (uint32_t)(a), 4); v_; })
    if (!v->native) return;
    memcpy(g + M + 0x124, v->mo, 256); memcpy(g + M + 0x224, v->so, 32);
    uint32_t N = RD32w(M);
    for (int i = 0; i < 5 && N; i++) {
        switch (i) {
        case 1: WR32(N + 0x24, v->pd_on); WR32(N + 0x20, v->pd_count); break;
        case 2: WRF(N + 0x20, v->phase);
                for (int c = 0; c < 8; c++) { WRF(N + 0x24 + 4 * c, v->h0[c]); WRF(N + 0x44 + 4 * c, v->h1[c]); g[N + 0x64 + c] = v->first[c]; }
                break;
        case 3: for (int c = 0; c < 8; c++) {
                    const uint32_t q = N + 0x1C + 0x94 * c;
                    WRF(q + 0x34, v->bq[c].y1); WRF(q + 0x38, v->bq[c].y2); WRF(q + 0x78, v->bq[c].x1); WRF(q + 0x7C, v->bq[c].x2);
                }
                break;
        case 4: if (!v->env_in_src) WRF(N + 0x108, v->vol_prev); break;   /* else the guest node ran itself */
        default: break;
        }
        const uint32_t c = RD32w(N + 8);
        N = c ? RD32w(c) : 0;
    }
#undef WR32
#undef WRF
#undef RD32w
}
/* the reverb unit bound in place: parameters, indices and biquad states copied in, the delay lines used where they
 * are in guest memory (no copy; the audio thread owns them); aud2m_reverb_unbind() stores indices and states back */
void aud2m_reverb_bind(aud2m_mixer *X, uint8_t *g, uint32_t r) {
    aud2m_reverb *R = &X->rev;
    static const uint32_t F[6][6] = {{0x734, 0x738, 0x728, 0x730, 0, 0},
        {0x680, 0x684, 0x674, 0x67C, 0x68C, 0x690}, {0x6A4, 0x6A8, 0x698, 0x6A0, 0x6B0, 0x6B4},
        {0x6C8, 0x6CC, 0x6BC, 0x6C4, 0x6D4, 0x6D8}, {0x6EC, 0x6F0, 0x6E0, 0x6E8, 0x6F8, 0x6FC},
        {0x710, 0x714, 0x704, 0x70C, 0x71C, 0x720}};
#define BR32(a) ({ uint32_t v_; memcpy(&v_, g + (uint32_t)(a), 4); v_; })
#define BRF(a)  ({ float v_; memcpy(&v_, g + (uint32_t)(a), 4); v_; })
    memset(R, 0, sizeof *R);
    R->on = BR32(r + 0x80C); R->pre = BRF(r + 0x744); R->kp = BRF(0x0093290Cu);
    for (int k = 0; k < 6; k++) {
        R->sw[k] = BR32(r + F[k][0]); R->sm[k] = BR32(r + F[k][1]); R->sd[k] = BR32(r + F[k][3]);
        R->sg[k] = k ? BRF(r + F[k][4]) : 0; R->sh[k] = k ? BRF(r + F[k][5]) : 0;
        R->sr[k] = (float *)(void *)(g + BR32(r + F[k][2]));
    }
    for (int k = 0; k < 9; k++) {
        const uint32_t c = r + 0x1C + 0xB4 * k, b = c + 0x20;
        R->cwi[k] = BR32(c + 0x10); R->cmask[k] = BR32(c + 0x14); R->cdel[k] = BR32(c + 0x0C);
        R->gain[k] = BRF(c + 0x1C);
        R->og[k] = BRF(b + 0x08); R->a1[k] = BRF(b + 0x14); R->a2[k] = BRF(b + 0x18);
        R->f0[k] = BRF(b + 0x54); R->f1[k] = BRF(b + 0x58); R->f2[k] = BRF(b + 0x5C);
        R->y1[k] = BRF(b + 0x34); R->y2[k] = BRF(b + 0x38); R->x1[k] = BRF(b + 0x78); R->x2[k] = BRF(b + 0x7C);
        R->cring[k] = (float *)(void *)(g + BR32(c + 0x04));
    }
#undef BR32
#undef BRF
}
void aud2m_reverb_unbind(const aud2m_mixer *X, uint8_t *g, uint32_t r) {
    const aud2m_reverb *R = &X->rev;
    static const uint32_t W[6] = {0x734, 0x680, 0x6A4, 0x6C8, 0x6EC, 0x710};
    for (int k = 0; k < 6; k++) memcpy(g + r + W[k], &R->sw[k], 4);
    for (int k = 0; k < 9; k++) {
        const uint32_t c = r + 0x1C + 0xB4 * k, b = c + 0x20;
        memcpy(g + c + 0x10, &R->cwi[k], 4);
        memcpy(g + b + 0x34, &R->y1[k], 4); memcpy(g + b + 0x38, &R->y2[k], 4);
        memcpy(g + b + 0x78, &R->x1[k], 4); memcpy(g + b + 0x7C, &R->x2[k], 4);
    }
}
void aud2m_reverb_writeback(const aud2m_mixer *X, uint8_t *g, uint32_t r) {   /* indices, biquad states, rings */
    const aud2m_reverb *R = &X->rev;
    static const uint32_t F[6][3] = {{0x734, 0x738, 0x728}, {0x680, 0x684, 0x674}, {0x6A4, 0x6A8, 0x698},
                                     {0x6C8, 0x6CC, 0x6BC}, {0x6EC, 0x6F0, 0x6E0}, {0x710, 0x714, 0x704}};
    for (int k = 0; k < 6; k++) {
        uint32_t rp; memcpy(&rp, g + r + F[k][2], 4);
        memcpy(g + r + F[k][0], &R->sw[k], 4); memcpy(g + rp, R->sr[k], 4u * (R->sm[k] + 1u));
    }
    for (int k = 0; k < 9; k++) {
        const uint32_t c = r + 0x1C + 0xB4 * k, b = c + 0x20;
        uint32_t rp; memcpy(&rp, g + c + 4, 4);
        memcpy(g + c + 0x10, &R->cwi[k], 4); memcpy(g + rp, R->cring[k], 4u * (R->cmask[k] + 1u));
        memcpy(g + b + 0x34, &R->y1[k], 4); memcpy(g + b + 0x38, &R->y2[k], 4);
        memcpy(g + b + 0x78, &R->x1[k], 4); memcpy(g + b + 0x7C, &R->x2[k], 4);
    }
}
/* one 512-frame block as the render 0x833580 produces it: 4 chunks of (bus, reverb on bus channel 8 (never silent:
 * VERIFIED by the network's recorded input), speakers 0..3 = bus + reverb return (SendLevelController gain 1 in the
 * captured mix), 4..7 copied when flagged); unflagged channels zero. out[c] for c < nch (6). The MasterMixerPost
 * second input (0x8404B0 / 0x83FC30) and the downmixer were inactive / identity in both captured windows (the
 * output matched without them): HYPOTHESIS that they stay so (check their enables at sync time). */
void aud2m_render_block(aud2m_mixer *X, float *const *out, uint32_t nch, uint32_t n) {
    const int rm = fegetround();
    if (rm != FE_TOWARDZERO) fesetround(FE_TOWARDZERO);
    for (uint32_t off = 0; off < n; off += AUD2M_N) {
        aud2m_set *B = aud2m_mix_chunk_inner(X);
        memcpy(X->revd[0], B->ch[8], 4 * AUD2M_N);
        if (X->rev.on) AUD2M_PROF(0, aud2m_reverb_run(X, X->revd[0], X->revd[1], X->revd[2], X->revd[3], AUD2M_N, 0));
        for (uint32_t c = 0; c < nch && c < 8; c++) {
            float *o = out[c] + off;
            const int wet = X->rev.on && c < 4;
            if (B->fl[c] && wet) {
                uint32_t i = 0;
#if AUD2M_NEON
                for (; i + 4 <= AUD2M_N; i += 4) vst1q_f32(o + i, vaddq_f32(vld1q_f32(B->ch[c] + i), vld1q_f32(X->revd[c] + i)));
#endif
                for (; i < AUD2M_N; i++) o[i] = B->ch[c][i] + X->revd[c][i];
            }
            else if (B->fl[c]) memcpy(o, B->ch[c], 4 * AUD2M_N);
            else if (wet) memcpy(o, X->revd[c], 4 * AUD2M_N);
            else memset(o, 0, 4 * AUD2M_N);
        }
#if !defined(__arm__)
        if (aud2m_fast == 2) { extern uint64_t aud2m_shadow[8]; int nf = 0;
            for (uint32_t c = 0; c < nch && c < 8; c++) for (uint32_t i = 0; i < AUD2M_N; i++) if (!isfinite(out[c][off + i])) nf = 1;
            aud2m_shadow[3]++; aud2m_shadow[4] += nf; }
#endif
    }
    if (rm != FE_TOWARDZERO) fesetround(rm);
}
#if !defined(__arm__)
/* HOST ONLY, SA2V_AUD2M_FAST=2 (docs/MIXFAST_CHECK.md): shadow check of audio_mixfast. Every reverb block runs the original
 * reverb_block on a deep copy of the unit (struct + all delay-line rings) and the fast one on the real unit, both from the
 * same state and the same inputs; outputs b0..b3 (n floats each), the unit's scalars and all rings are compared bit for bit
 * (the real unit keeps the FAST result, so the game is the fast path). Also the source glue poisons the channels it does not
 * copy with NaN and aud2m_render_block counts non-finite output samples. Stats: aud2m_shadow[] printed at exit. */
uint64_t aud2m_shadow[8];   /* 0 reverb blocks, 1 reverb mismatching blocks, 2 max |diff| bits (as ulp-ish), 3 out blocks, 4 out blocks with non-finite, 5 mismatch samples */
static void aud2m_shadow_report(void) {
    fprintf(stderr, "AUD2M_SHADOW reverb_blocks=%llu reverb_mismatch_blocks=%llu mismatch_samples=%llu max_ulp=%llu out_blocks=%llu out_blocks_nonfinite=%llu\n",
            (unsigned long long)aud2m_shadow[0], (unsigned long long)aud2m_shadow[1], (unsigned long long)aud2m_shadow[5],
            (unsigned long long)aud2m_shadow[2], (unsigned long long)aud2m_shadow[3], (unsigned long long)aud2m_shadow[4]);
}
static void aud2m_reverb_shadow(aud2m_reverb *R, float *b0, float *b1, float *b2, float *b3, uint32_t n, int silent) {
    static int reg; if (!reg) { reg = 1; atexit(aud2m_shadow_report); }
    aud2m_reverb S = *R;
    float *keep[15];
    for (int k = 0; k < 6; k++) { size_t m = R->sm[k] + 1u; keep[k] = malloc(4 * m); memcpy(keep[k], R->sr[k], 4 * m); S.sr[k] = keep[k]; }
    for (int k = 0; k < 9; k++) { size_t m = R->cmask[k] + 1u; keep[6 + k] = malloc(4 * m); memcpy(keep[6 + k], R->cring[k], 4 * m); S.cring[k] = keep[6 + k]; }
    float tb[4][AUD2M_N];
    memcpy(tb[0], b0, 4 * n); memcpy(tb[1], b1, 4 * n); memcpy(tb[2], b2, 4 * n); memcpy(tb[3], b3, 4 * n);
    reverb_block(&S, tb[0], tb[1], tb[2], tb[3], n, silent);                 /* original, on the copy */
    reverb_block_fast(R, b0, b1, b2, b3, n, silent);                         /* fast, on the real unit */
    float *o[4] = {b0, b1, b2, b3}; uint64_t bad = 0;
    for (int c = 0; c < 4; c++) for (uint32_t i = 0; i < n; i++) {
        uint32_t x, y; memcpy(&x, &tb[c][i], 4); memcpy(&y, &o[c][i], 4);
        if (x != y) { bad++; uint32_t d = x > y ? x - y : y - x; if (d > aud2m_shadow[2]) aud2m_shadow[2] = d;
            if (aud2m_shadow[5] == 0) fprintf(stderr, "AUD2M_SHADOW first output mismatch: block %llu ch %d sample %u orig %08x fast %08x\n", (unsigned long long)aud2m_shadow[0], c, i, x, y); }
    }
    aud2m_reverb a = S, b = *R; for (int k = 0; k < 6; k++) a.sr[k] = b.sr[k] = 0; for (int k = 0; k < 9; k++) a.cring[k] = b.cring[k] = 0;
    if (memcmp(&a, &b, sizeof a)) { bad++; fprintf(stderr, "AUD2M_SHADOW unit scalar state differs at block %llu\n", (unsigned long long)aud2m_shadow[0]); }
    for (int k = 0; k < 6; k++) if (memcmp(S.sr[k], R->sr[k], 4u * (R->sm[k] + 1u))) { bad++; fprintf(stderr, "AUD2M_SHADOW ring sr[%d] differs at block %llu\n", k, (unsigned long long)aud2m_shadow[0]); }
    for (int k = 0; k < 9; k++) if (memcmp(S.cring[k], R->cring[k], 4u * (R->cmask[k] + 1u))) { bad++; fprintf(stderr, "AUD2M_SHADOW ring cring[%d] differs at block %llu\n", k, (unsigned long long)aud2m_shadow[0]); }
    aud2m_shadow[0]++; if (bad) { aud2m_shadow[1]++; aud2m_shadow[5] += bad; }
    for (int k = 0; k < 15; k++) free(keep[k]);
    if ((aud2m_shadow[0] & 1023u) == 0) aud2m_shadow_report();   /* the harness may _exit(): report as it goes */
}
#endif
/* audio_rvskip (run.cfg audio_rvskip=N, default 0 = off; Jast 12-13 Track 3c): the reverb network on silent input.
 * With zero input and every delay-line cell and filter state zero (+-0), a block writes only zeros and outputs zeros, so it
 * can be skipped exactly by advancing the write indices (sign of zero aside: the PCM is identical). Zero rings are proven
 * without scanning them: after each block run on zero input, the n cells each ring was just written are checked; a ring
 * is zero once a run of zero writes covers its whole length. 1 = skip, 2 = count only (prove how often it would skip).
 * Stats: aud2m_rvs[0] chunks, [1] chunks with zero input, [2] chunks quiet (skipped, or would be with 2). */
int aud2m_rvskip;
uint32_t aud2m_rvs[3];
static uint32_t rvs_zrun[15]; static const float *rvs_ptr[15]; static int rvs_quiet;
static inline int rvs_zero(const float *p, uint32_t n) { uint32_t o = 0; for (uint32_t i = 0; i < n; i++) { uint32_t w; memcpy(&w, p + i, 4); o |= w; } return !(o & 0x7FFFFFFFu); }
static int rvs_ring(int j, const aud2m_reverb *R, float **base, uint32_t *mask, uint32_t *w) {
    if (j < 6) { *base = R->sr[j]; *mask = R->sm[j]; *w = R->sw[j]; } else { *base = R->cring[j - 6]; *mask = R->cmask[j - 6]; *w = R->cwi[j - 6]; }
    return *base != NULL;
}
static int rvs_cells_zero(const float *p, uint32_t mask, uint32_t w_old, uint32_t n) {   /* the n cells written after w_old */
    const uint32_t first = (w_old + 1u) & mask, len = mask + 1u;
    if (n >= len) return rvs_zero(p, len);
    if (first + n <= len) return rvs_zero(p + first, n);
    return rvs_zero(p + first, len - first) && rvs_zero(p, n - (len - first));
}
static int rvs_states_zero(const aud2m_reverb *R) {
    return rvs_zero(R->x1, 12) && rvs_zero(R->x2, 12) && rvs_zero(R->y1, 12) && rvs_zero(R->y2, 12);
}
void aud2m_reverb_run(aud2m_mixer *X, float *b0, float *b1, float *b2, float *b3, uint32_t n, int silent) {
    if (!X->rev.on) return;
    uint32_t w_old[15] = { 0 }; int zin = 0;
    if (!(aud2m_rvskip && aud2m_fast) && (rvs_quiet | rvs_zrun[0])) { rvs_quiet = 0; memset(rvs_zrun, 0, sizeof rvs_zrun); }   /* switched off (ab_live): proof restarts */
    if (aud2m_rvskip && aud2m_fast && !silent) {
        aud2m_reverb *R = &X->rev;
        aud2m_rvs[0]++;
        zin = rvs_zero(b0, n);
        for (int j = 0; j < 15; j++) { float *b; uint32_t m, w; if (!rvs_ring(j, R, &b, &m, &w)) { rvs_quiet = 0; zin = 0; break; }
            if (b != rvs_ptr[j]) { rvs_ptr[j] = b; rvs_zrun[j] = 0; rvs_quiet = 0; } w_old[j] = w; }
        if (!zin) { rvs_quiet = 0; for (int j = 0; j < 15; j++) rvs_zrun[j] = 0; }
        else {
            aud2m_rvs[1]++;
            if (rvs_quiet) {
                aud2m_rvs[2]++;
                if (aud2m_rvskip == 1) {   /* exact skip: indices advance as the block would move them, outputs as it computes them from zero cells */
                    R->sw[0] = (R->sw[0] + n) & R->sm[0];
                    for (int k = 1; k < 6; k++) R->sw[k] = (R->sw[k] + n) & R->sm[k];
                    for (int k = 0; k < 9; k++) R->cwi[k] = (R->cwi[k] + n) & R->cmask[k];
                    for (uint32_t i = 0; i < n; i++) { b0[i] = 0.0f; b1[i] = 0.0f; b2[i] = -0.0f; b3[i] = -0.0f; }
                    return;
                }
            }
        }
    }
    const int rm = fegetround();
    if (rm != FE_TOWARDZERO) fesetround(FE_TOWARDZERO);
#if !defined(__arm__)
    if (aud2m_fast == 2) { aud2m_reverb_shadow(&X->rev, b0, b1, b2, b3, n, silent); if (rm != FE_TOWARDZERO) fesetround(rm); return; }
#endif
    if (aud2m_fast) reverb_block_fast(&X->rev, b0, b1, b2, b3, n, silent);
    else reverb_block(&X->rev, b0, b1, b2, b3, n, silent);
    if (rm != FE_TOWARDZERO) fesetround(rm);
    if (zin && !rvs_quiet) {   /* a block run on zero input: were the cells it wrote all zero? */
        const aud2m_reverb *R = &X->rev; int all = 1;
        for (int j = 0; j < 15; j++) { float *b; uint32_t m, w; rvs_ring(j, R, &b, &m, &w);
            if (rvs_cells_zero(b, m, w_old[j], n)) { if (rvs_zrun[j] <= m) rvs_zrun[j] += n; } else rvs_zrun[j] = 0;
            if (rvs_zrun[j] <= m) all = 0; }
        if (all && rvs_states_zero(R)) rvs_quiet = 1;
    }
}
/* test hook (the harness drives single stages with recorded state) */
uint32_t aud2m_test_resample(aud2m_mixer *X, aud2m_voice *v, aud2m_set *B, float srate, uint32_t a3, uint32_t a4, uint32_t a5) {
    return stage_resample(X, v, B, srate, a3, a4, a5);
}
void aud2m_test_rate(aud2m_mixer *X, aud2m_voice *v, aud2m_set *B) { stage_rate(X, v, B); }
void aud2m_test_matrix(aud2m_mixer *X, aud2m_voice *v, aud2m_set *B) { stage_matrix(X, v, B); }
void aud2m_test_gain(aud2m_voice *v, aud2m_set *B) { stage_gain(v, B); }
/* test hook: the rate stage's first chunk counts (input, output) for n outputs */
void aud2m_test_need(const aud2m_voice *v, uint32_t n, uint32_t *pin, uint32_t *pout, float *pv, float *py) {
    const float rate = v->rate;
    float vneed = n ? u2fl(n - 1u) * rate + v->phase : v->phase;
    if (v->first[0] == 1) vneed = vneed + 1.0f;
    *pv = vneed;
    float t = (K_RATE_MAX < vneed) ? K_RATE_MAX : vneed;
    if (v->first[0] == 1 && t != 0.0f) t = t - 1.0f;
    const float x = (t - v->phase) / rate + 1.0f;
    uint32_t c = trunc_u32(x);
    const float f1 = 1.0f - (x - u2fl(c));
    const float f2 = f1 * rate;
    if (f2 < 1.0f) c = c + 1;
    if (c > 0x80) c = 0x80;
    float y = c ? u2fl(c - 1u) * rate + v->phase : v->phase;
    if (v->first[0] == 1) y = y + 1.0f;
    *py = y;
    *pin = trunc_u32(y); if (*pin > 0x80) *pin = 0x80;
    *pout = c;
}

#if defined(SA2V_AUD2M_GUEST)
/* ---------------------------------------------------------------------------------------------------------------
 * Stage 2's source callback: the voice's guest CriSrEnvelopeGenerator node (0x84CBA0: envelope program 0x84C2B0 or
 * gain stage 0x84BDA0, pulling CriSrSourceSj 0x849DF0 -> stream joint -> ADX decoder) run on the audio thread
 * (which owns the CRI objects at audio_native >= 1) into a guest channel set carved from the audio thread's own
 * guest stack ABOVE the call's stack pointer (the callees' frames go below it, as the natives' local sets), then
 * copied into the native chain. This keeps the decode and the envelope programs exactly the game's (the h2
 * capture: 100 % identical blocks with this boundary). ctx = aud2m_guest_src; v->env_in_src must be 1. */
#if defined(__arm__)
#  include "offsets_vita.h"
#  define AG_ESP VITA_ESP
#  define AG_ECX VITA_ECX
#else
#  include "offsets_host.h"
#  define AG_ESP HOST_ESP
#  define AG_ECX HOST_ECX
#endif
void *__remill_function_call(void *, uint32_t, void *);
typedef struct { void *state; uint8_t *mem; uint32_t node; int is_src; } aud2m_guest_src;
extern int sa2v_sj_pull_849df0(void *state, uint8_t *g, uint32_t src, float *const out[8], uint8_t fl[16],
                               uint32_t *out_act, uint32_t n_want, float rate) __attribute__((weak));
extern uint32_t sa2v_sj_849df0_stats[4] __attribute__((weak));
static void aud2m_src_guest_env_(void *ctx, aud2m_set *L);
void aud2m_src_guest_env(void *ctx, aud2m_set *L) { AUD2M_PROF(7, aud2m_src_guest_env_(ctx, L)); }
static void aud2m_src_guest_env_(void *ctx, aud2m_set *L) {
    aud2m_guest_src *c = ctx;
    if (c->is_src && &sa2v_sj_pull_849df0) {
        memset(L->fl, 0, 16);
        if (sa2v_sj_pull_849df0(c->state, c->mem, c->node, L->ch, L->fl, &L->act, L->n, L->rate)) {
            { extern uint32_t aud2m_render_stats2[4]; if (L->act > 1) aud2m_render_stats2[3]++; }
            return;
        }
    }
    uint8_t *s = c->state, *g = c->mem;
    uint32_t esp0; memcpy(&esp0, s + AG_ESP, 4);
    const uint32_t B = (esp0 - 0x1100u) & ~15u, buf = B + 0x60;
    const uint32_t ecx0 = ({ uint32_t v_; memcpy(&v_, s + AG_ECX, 4); v_; });
    uint32_t w;
    for (uint32_t i = 0; i < 16; i++) { w = i < 8 ? buf + 0x204u * i : 0; memcpy(g + B + 4 * i, &w, 4); }
    w = 8; memcpy(g + B + 0x40, &w, 4); w = 0; memcpy(g + B + 0x44, &w, 4);
    memcpy(g + B + 0x48, &L->n, 4); memcpy(g + B + 0x4C, &L->rate, 4); memset(g + B + 0x50, 0, 16);
    /* thiscall node->vtbl[0](B), `ret 4`: the argument and a return address inside the converter (its hook call) */
    w = B; memcpy(g + B - 4, &w, 4); w = 0x00849567u; memcpy(g + B - 8, &w, 4);
    w = B - 8; memcpy(s + AG_ESP, &w, 4); memcpy(s + AG_ECX, &c->node, 4);
    uint32_t vt, fn; memcpy(&vt, g + c->node, 4); memcpy(&fn, g + vt, 4);
    __remill_function_call(s, fn, g);
    memcpy(s + AG_ESP, &esp0, 4); memcpy(s + AG_ECX, &ecx0, 4);
    memcpy(&L->act, g + B + 0x44, 4); memcpy(&L->n, g + B + 0x48, 4); memcpy(L->fl, g + B + 0x50, 16);
    { extern uint32_t aud2m_render_stats2[4]; if (L->act > 1) aud2m_render_stats2[3]++; }   /* H6: multi-channel sources */
    const uint32_t n = L->n < AUD2M_SRCN ? L->n : AUD2M_SRCN;
    if (aud2m_fast) {   /* audio_mixfast: only the channels the chain reads (stage_resample / stage_filter read a channel
                           only when it is below act and flagged), not all 8 */
        for (uint32_t i = 0; i < 8 && i < L->cap; i++)
            if (L->ch[i] && aud2m_src_reads(L, i)) memcpy(L->ch[i], g + buf + 0x204u * i, 4u * n);
            else if (L->ch[i] && aud2m_fast == 2) for (uint32_t j = 0; j < n; j++) L->ch[i][j] = __builtin_nanf("");   /* shadow: poison what is not copied */
        return;
    }
    for (uint32_t i = 0; i < 8 && i < L->cap; i++) if (L->ch[i]) memcpy(L->ch[i], g + buf + 0x204u * i, 4u * n);
}
#endif

#if defined(SA2V_AUD2M_GUEST)
/* ---------------------------------------------------------------------------------------------------------------
 * aud2m_render_833580: the CRI render 0x833580 (thiscall T; args nch, n, outs, flag-out; `ret 10h`) with the mix
 * loop native. Kept from the guest, in its order: flag-out = 0, lock A ([T+8] vtbl+4), pre-callback [T+3Ch](0, 0),
 * lock B (vtbl+0Ch), the low-level mixer 0x8417E0 (main's commands, channel list), _controlfp(0x20300, 0x30300); then
 * per block: every MasterMixerPre slot synced from its guest objects, the native block, the state written back;
 * then the render clock 0x8431D0(n), _controlfp(old, 0xFFFF), unlock B (vtbl+10h), post-callback [T+3Ch](1, n),
 * unlock A (vtbl+8). Any graph it does not know (another topology, downmixer mode != 0 (mode 0 = 0x8428E0 passes
 * through)) makes it return 0 BEFORE taking the locks: the caller then runs the
 * original 0x833580 for that block (the guest objects hold the current state thanks to the write-back). */
#define AG_R32(a) ({ uint32_t v_; memcpy(&v_, g + (uint32_t)(a), 4); v_; })
#if defined(__arm__)
#  define AG_EAX VITA_EAX
#else
#  define AG_EAX HOST_EAX
#endif
/* a guest call: arguments and a return address below the current guest ESP (the callee's frame below them),
 * ECX = `ecx`; ESP restored afterwards (cdecl and stdcall alike); returns EAX */
static uint32_t ag_call(uint8_t *s, uint8_t *g, uint32_t fn, uint32_t ecx, const uint32_t *args, int nargs) {
    uint32_t esp0; memcpy(&esp0, s + AG_ESP, 4);
    uint32_t sp = esp0 - 0x40;
    for (int i = nargs - 1; i >= 0; i--) { sp -= 4; memcpy(g + sp, &args[i], 4); }
    sp -= 4; { const uint32_t ra = 0x00833669u; memcpy(g + sp, &ra, 4); }
    memcpy(s + AG_ESP, &sp, 4); memcpy(s + AG_ECX, &ecx, 4);
    __remill_function_call(s, fn, g);
    uint32_t eax; memcpy(&eax, s + AG_EAX, 4);
    memcpy(s + AG_ESP, &esp0, 4);
    return eax;
}
static aud2m_guest_src ag_src[AUD2M_MAXV];
static aud2m_mixer ag_X;
static int ag_inited;
uint32_t aud2m_render_stats[5];                 /* native blocks, graph fallbacks, voices not native, voices, - */
/* H6 (2026-10-28): per-block coverage gate (work/audio-redesign/h6/RESULT.md). Shadow check (every block of a run: the
 * native block from the drain-point snapshot vs the CRI render, bit for bit): 7 stages, 31,000 blocks, up to 24 voices,
 * envelope programs, stereo sources (Final Rush, 992 blocks): 0 differing blocks. No stage used non-zero sends, an
 * enabled filter, an active predelay, a pause or a rate of exactly 1; with those forced on real voices (both paths see
 * the forced state): filter 3,393 / predelay 54 / pause 159 / rate 1 132 blocks identical, each check shown sensitive by
 * a native-side mutation. Forced sends changed neither path's output (the test cannot tell), so sends stay UNVERIFIED.
 * aud2m_gate (bit mask, default 1 | 2; host env SA2V_AUD2M_GATE): a block with a voice of a gated kind runs the guest's
 * own chunk loop (the root node pulled per 128-chunk into a guest set, flagged channels copied, the rest zeroed:
 * 0x8336A0-0x83374C) inside the same locks, after the same 0x8417E0, i.e. the original render (host block hashes equal
 * the CRI run's up to the run-to-run noise floor, ~195 blocks). Bits: 1 a voice the sync does not know (or > 64
 * voices), 2 sends, 4 filter, 8 predelay, 16 pause, 32 rate 1.
 * aud2m_render_stats2: [0] blocks on the guest chunk loop, [1] gated voices, [2] reason bits seen, [3] source chunks
 * with more than one channel (native; VERIFIED identical in the Final Rush shadow run). */
uint32_t aud2m_gate = 1u | 2u;
int aud2m_force_guest;                          /* tests: every block on the guest chunk loop (SA2V_AUD2M_FORCE_GUEST) */
uint32_t aud2m_render_stats2[4];
static uint32_t aud2m_env_bypass;
#if !defined(__arm__)
#include <stdlib.h>
__attribute__((constructor)) static void aud2m_env(void) {
    const char *e = getenv("SA2V_AUD2M_GATE"); if (e) aud2m_gate = (uint32_t)strtoul(e, 0, 0);
    if ((e = getenv("SA2V_AUD2M_FAST"))) aud2m_fast = atoi(e);
    { extern int sa2v_audio_native; if ((e = getenv("SA2V_AUDIO_NATIVE"))) sa2v_audio_native = atoi(e); }   /* host harness without the CRI shim (tools/audio/build_mixfast_host.sh) */
    if ((e = getenv("SA2V_AUD2M_FORCE_GUEST"))) aud2m_force_guest = atoi(e);
}
#endif
static uint32_t aud2m_unverified(const aud2m_voice *v) {
    uint32_t r = 0;
    for (int k = 0; k < 8; k++) if (v->sn[k] != 0.0f || v->so[k] != 0.0f) r |= 2;
    if (v->f_en0 != 0.0f && v->f_en1 != 0.0f) r |= 4;
    if (v->pd_on) r |= 8;
    if (v->paused) r |= 16;
    if (v->rate == 1.0f) r |= 32;
    return r;
}
/* the guest's chunk loop (render 0x8336A0..0x83374C) on a guest set carved below the audio thread's ESP (8 channels
 * of 0x204 bytes, n 80h, rate 48000, as the render's local set at [esp+28h]); the callees' frames go below it */
static uint32_t ag_call(uint8_t *s, uint8_t *g, uint32_t fn, uint32_t ecx, const uint32_t *args, int nargs);
static void ag_guest_chunks(uint8_t *s, uint8_t *g, uint32_t T, uint32_t nch, uint32_t n, uint32_t outs) {
    uint32_t esp0; memcpy(&esp0, s + AG_ESP, 4);
    const uint32_t B = (esp0 - 0x1100u) & ~15u, buf = B + 0x60;
    for (uint32_t off = 0; off < n; off += AUD2M_N) {
        uint32_t w;
        for (uint32_t i = 0; i < 16; i++) { w = i < 8 ? buf + 0x204u * i : 0; memcpy(g + B + 4 * i, &w, 4); }
        w = 8; memcpy(g + B + 0x40, &w, 4); w = 0; memcpy(g + B + 0x44, &w, 4);
        w = AUD2M_N; memcpy(g + B + 0x48, &w, 4); { const float r48 = K_RATE_OUT; memcpy(g + B + 0x4C, &r48, 4); }
        memset(g + B + 0x50, 0, 16);
        const uint32_t root = AG_R32(AG_R32(T + 0x20));
        if (root) { memcpy(s + AG_ESP, &B, 4); const uint32_t a[1] = {B}; ag_call(s, g, AG_R32(AG_R32(root)), root, a, 1); memcpy(s + AG_ESP, &esp0, 4); }
        for (uint32_t c = 0; c < nch; c++) {
            const uint32_t o = AG_R32(outs + 4 * c) + 4u * off;
            const uint32_t src = c < AG_R32(B + 0x40) && c < 16 ? AG_R32(B + 4 * c) : 0;
            if (g[B + 0x50 + c] == 1) { if (src) memcpy(g + o, g + src, 4 * AUD2M_N); else memset(g + o, 0, 4 * AUD2M_N); }
            else memset(g + o, 0, 4 * AUD2M_N);
        }
    }
}
int aud2m_render_833580(void *state, void *memory) {
    uint8_t *s = state, *g = memory;
    if (!ag_inited) { aud2m_init(&ag_X); ag_inited = 1; }
    uint32_t E; memcpy(&E, s + AG_ESP, 4);
    uint32_t T; memcpy(&T, s + AG_ECX, 4);
    const uint32_t nch = AG_R32(E + 4), n = AG_R32(E + 8), outs = AG_R32(E + 12), flagout = AG_R32(E + 16);
    /* the static topology (built at init, not changed by main): BlockConnector -> BlockConnector -> Downmixer ->
     * MasterMixerPost -> MasterMixerPre, the FX return [P+5248h] -> SendLevelController -> Reverb */
    uint32_t c = AG_R32(T + 0x20), N = c ? AG_R32(c) : 0, P = 0, D = 0, Q = 0;
    static const uint32_t want[5] = {0x0089915Cu, 0x0089915Cu, 0x008990F4u, 0x00898DECu, 0x00899034u};
    for (int i = 0; i < 5; i++) {
        if (!N || AG_R32(N) != want[i]) { aud2m_render_stats[1]++; aud2m_render_stats[4] = 1; return 0; }
        if (i == 2) D = N;
        if (i == 3) P = N;
        if (i == 4) Q = N;
        if (i < 4) { c = AG_R32(N + 8); N = c ? AG_R32(c) : 0; }
    }
    if (AG_R32(D + 0x1C) != 0 || n % AUD2M_N || nch > 8)   /* downmixer mode 0: 0x8428E0 passes through */
        { aud2m_render_stats[1]++; aud2m_render_stats[4] = 2; return 0; }
    if (!AG_R32(P + 0x5254) || !AG_R32(P + 0x5250)) { aud2m_render_stats[1]++; aud2m_render_stats[4] = 3; return 0; }
    c = AG_R32(P + 0x5248); const uint32_t U = c ? AG_R32(c) : 0;
    if (!U || AG_R32(U) != 0x00897128u) { aud2m_render_stats[1]++; aud2m_render_stats[4] = 4; return 0; }
    c = AG_R32(U + 8); const uint32_t r = c ? AG_R32(c) : 0;
    if (!r || AG_R32(r) != 0x0089733Cu) { aud2m_render_stats[1]++; aud2m_render_stats[4] = 5; return 0; }
    for (int k = 0; k < 8; k++) {               /* the captured send-return levels: sources 0..3 at 1, the rest off */
        const uint32_t idx = AG_R32(U + 0x44 + 4 * k); float gk; memcpy(&gk, g + U + 0x64 + 4 * k, 4);
        if (k < 4 ? (idx != (uint32_t)k || gk != 1.0f) : gk > 0.0f) { aud2m_render_stats[1]++; aud2m_render_stats[4] = 6; return 0; }
    }
    /* the guest prologue, in the render's order */
    const uint32_t z0[2] = {0, 0};
    { const uint32_t zero = 0; memcpy(g + flagout, &zero, 4); }
    const uint32_t L8 = AG_R32(T + 8);
    ag_call(s, g, AG_R32(AG_R32(L8) + 4), L8, 0, 0);                       /* lock A */
    if (AG_R32(T + 0x3C)) ag_call(s, g, AG_R32(T + 0x3C), 0, z0, 2);       /* pre-callback (0, 0) */
    ag_call(s, g, AG_R32(AG_R32(L8) + 0x0C), L8, 0, 0);                    /* lock B */
    ag_call(s, g, 0x008417E0u, AG_R32(AG_R32(T + 0x0C) + 0x5C), 0, 0);     /* low-level mixer: commands, channels */
    const uint32_t cw_old = ag_call(s, g, 0x007BFF13u, 0, z0, 2);          /* _controlfp(0, 0) */
    { const uint32_t a[2] = {0x20300, 0x30300}; ag_call(s, g, 0x007BFF13u, 0, a, 2); }   /* PC24, chop */
    /* the voices, in MasterMixerPre slot order, synced under the locks */
    const uint32_t ns = AG_R32(Q + 0x20), arr = AG_R32(Q + 0x28);
    uint32_t nv = 0, guest = 0;
    AUD2M_PROF(17, for (uint32_t j = 0; j < ns; j++) {
        const uint32_t M = AG_R32(arr + 4 * j);
        if (!M) continue;
        if (nv >= AUD2M_MAXV) { guest |= 1; aud2m_render_stats2[2] |= 1; break; }   /* more voices than the table: the guest loop mixes them all */
        aud2m_voice *v = &ag_X.v[nv];
        uint32_t why = 0;
        if (!aud2m_voice_sync(v, g, M, 1)) { aud2m_render_stats[2]++; why = 1; }
        else why = aud2m_unverified(v);
        why &= aud2m_gate & 0x3Fu;
        if (why) { guest |= why; aud2m_render_stats2[1]++; aud2m_render_stats2[2] |= why; }
        ag_src[nv].state = s; ag_src[nv].mem = g; ag_src[nv].node = v->env_node; ag_src[nv].is_src = 0;
        if ((aud2m_gate & 0x40u) && v->native && v->env_node && AG_R32(v->env_node + 0xE8) == 0u) {
            const uint32_t sc_ = AG_R32(v->env_node + 8);
            const uint32_t sn_ = sc_ ? AG_R32(sc_) : 0u;
            if (sn_ && AG_R32(sn_) == VT_SRC) {
                ag_src[nv].node = sn_; v->env_in_src = 0; aud2m_env_bypass++;
                if (aud2m_gate & 0x80u) ag_src[nv].is_src = 1;
            }
        }
        v->src = aud2m_src_guest_env; v->src_ctx = &ag_src[nv];
        nv++;
    });
    ag_X.nv = nv; aud2m_render_stats[3] += nv;
    if (guest || aud2m_force_guest) {             /* the original's chunk loop: nothing native ran, nothing to write back */
        ag_guest_chunks(s, g, T, nch, n, outs);
        aud2m_render_stats2[0]++;
    } else {
        aud2m_reverb_bind(&ag_X, g, r);
        float *op[8];
        for (uint32_t k = 0; k < nch; k++) op[k] = (float *)(void *)(g + AG_R32(outs + 4 * k));
        AUD2M_PROF(18, aud2m_render_block(&ag_X, op, nch, n));
        aud2m_reverb_unbind(&ag_X, g, r);
        AUD2M_PROF(19, for (uint32_t k = 0; k < nv; k++) aud2m_voice_writeback(&ag_X.v[k], g, ag_X.v[k].id));
    }
    { const uint32_t a[1] = {n}; ag_call(s, g, 0x008431D0u, AG_R32(T + 0x38), a, 1); }   /* render clock */
    { const uint32_t a[2] = {cw_old, 0xFFFF}; ag_call(s, g, 0x007BFF13u, 0, a, 2); }
    ag_call(s, g, AG_R32(AG_R32(L8) + 0x10), L8, 0, 0);                    /* unlock B */
    { const uint32_t a[2] = {1, n}; if (AG_R32(T + 0x3C)) ag_call(s, g, AG_R32(T + 0x3C), 0, a, 2); }
    ag_call(s, g, AG_R32(AG_R32(L8) + 8), L8, 0, 0);                       /* unlock A */
    { const uint32_t esp = E + 0x14, zero = 0; memcpy(s + AG_ESP, &esp, 4); memcpy(s + AG_EAX, &zero, 4); }   /* ret 10h */
    aud2m_render_stats[0]++;
    return 1;
}
void sa2v_aud2m_report(void (*sink)(const char *)) {
    char l[440];
    snprintf(l, sizeof l,
        "AUD2M gate 0x%x | blocks total %u (native %u guest_chunks %u graph_fb %u last_fb %u) | voices %u (non_native %u gated %u why 0x%x multi_ch %u env_bypass %u) | sj849df0 ok %u fb %u pre %06x post %06x",
        aud2m_gate, aud2m_render_stats[0], aud2m_render_stats[0] - aud2m_render_stats2[0],
        aud2m_render_stats2[0], aud2m_render_stats[1], aud2m_render_stats[4],
        aud2m_render_stats[3], aud2m_render_stats[2], aud2m_render_stats2[1], aud2m_render_stats2[2], aud2m_render_stats2[3], aud2m_env_bypass,
        &sa2v_sj_849df0_stats ? sa2v_sj_849df0_stats[0] : 0u, &sa2v_sj_849df0_stats ? sa2v_sj_849df0_stats[1] : 0u,
        &sa2v_sj_849df0_stats ? sa2v_sj_849df0_stats[2] : 0u, &sa2v_sj_849df0_stats ? sa2v_sj_849df0_stats[3] : 0u);
    sink(l);
}
#endif
