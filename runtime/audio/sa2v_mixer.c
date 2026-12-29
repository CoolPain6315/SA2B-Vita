/* Software mixer: see sa2v_mixer.h. Plain C99. */
#ifdef __vita__
/* GCC only auto-vectorises float loops for NEON with -funsafe-math-optimizations (NEON is not IEEE: denormals flush to 0, harmless
 * for audio). Scoped to this file so the rest of the runtime keeps strict float semantics. */
#pragma GCC optimize ("O3,unsafe-math-optimizations,no-math-errno,finite-math-only")
#endif
#include "sa2v_mixer.h"
#include <stdio.h>
#include <math.h>
#ifdef __vita__
#include "sa2v_aud_diag.h"
#endif
#include <stdlib.h>
#include <string.h>

#define BLOCK 256u
#define ONE16 65536u

static void lk(sa2v_mixer *m) { if (m->lock) m->lock(m->lctx); }
static void ul(sa2v_mixer *m) { if (m->unlock) m->unlock(m->lctx); }
static sa2v_mix_stream *slot(sa2v_mixer *m, uint32_t id) {
    if (id < SA2V_DS_MAX_BUFFERS) return &m->s[id];
    if (id >= 0x100u && id < 0x100u + SA2V_XA_MAX_VOICES) return &m->s[SA2V_DS_MAX_BUFFERS + (id - 0x100u)];
    if (id >= SA2V_MIX_NATIVE_ID && id < SA2V_MIX_NATIVE_ID + SA2V_MIX_NATIVE_VOICES) return &m->s[SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES + (id - SA2V_MIX_NATIVE_ID)];
    return NULL;
}

/* ------------------------------------------------------------------------------------------ gains */
void sa2v_mixer_default_matrix(unsigned ch, float mat[SA2V_MIX_MAX_CH][2]) {
    memset(mat, 0, sizeof(float) * 2 * SA2V_MIX_MAX_CH);
    const float k = 0.70710678f;
    if (ch == 1) { mat[0][0] = 1.0f; mat[0][1] = 1.0f; return; }
    if (ch >= 1) { mat[0][0] = 1.0f; }
    if (ch >= 2) { mat[1][1] = 1.0f; }
    if (ch == 4) { mat[2][0] = k; mat[3][1] = k; }                                    /* quad: BL BR */
    if (ch >= 5) { mat[2][0] = k; mat[2][1] = k; }                                    /* FC to both (LFE, channel 3, is dropped) */
    if (ch >= 6) { mat[4][0] = k; mat[5][1] = k; }                                    /* BL BR */
}
static void target_gains(const sa2v_mixer *m, const sa2v_mix_stream *st, float tg[SA2V_MIX_MAX_CH][2]) {
    float base[SA2V_MIX_MAX_CH][2];
    if (st->has_mat) memcpy(base, st->mat, sizeof base); else sa2v_mixer_default_matrix(st->src_ch, base);
    float pl = 1.0f, pr = 1.0f;
    if (st->pan != 0.0f) {                      /* DirectSound pan: the OPPOSITE side is attenuated by |pan| millibels */
        float att = sa2v_audio_db_to_gain_mb((int32_t)(-fabsf(st->pan) * 10000.0f));
        if (st->pan > 0) pl = att; else pr = att;
    }
    float s = st->volume * m->master * (1.0f / 32768.0f);
    for (unsigned c = 0; c < SA2V_MIX_MAX_CH; c++) { tg[c][0] = base[c][0] * s * pl; tg[c][1] = base[c][1] * s * pr; }
}
static void update_step(sa2v_mixer *m, sa2v_mix_stream *st) {
    double st_ = (double)st->rate * (double)st->ratio * 65536.0 / (double)(m->out_rate ? m->out_rate : 48000u) + 0.5;
    if (!(st_ >= 1.0)) st_ = 1.0;
    if (st_ > 16.0 * 65536.0) st_ = 16.0 * 65536.0;
    st->step = (uint32_t)st_;
    st->prefill = (uint32_t)((uint64_t)st->pre_ms * st->rate / 1000u);
}

/* ------------------------------------------------------------------------------------------ backend callbacks */
static int mb_open(void *c, uint32_t rate, uint32_t ch) {
    sa2v_mixer *m = c; (void)ch;
    lk(m); if (rate) m->out_rate = rate; ul(m);
    return 0;
}
static void free_stream(sa2v_mix_stream *st) { free(st->ring); memset(st, 0, sizeof *st); }
static void mb_close(void *c) { sa2v_mixer *m = c; lk(m); for (unsigned i = 0; i < SA2V_MIX_STREAMS; i++) free_stream(&m->s[i]); ul(m); }
static void mb_sopen(void *c, uint32_t id, const sa2v_audio_fmt *f) {
    sa2v_mixer *m = c; sa2v_mix_stream *st = slot(m, id);
    if (!st || !f || !f->channels || !f->rate) return;
    lk(m);
    uint32_t n = 256; while (n < (uint64_t)f->rate * m->ring_ms / 1000u && n < 32768u) n <<= 1;
    const uint32_t nch = f->channels < SA2V_MIX_MAX_CH ? f->channels : SA2V_MIX_MAX_CH;
    /* audit 1219: a reopen with the same ring size keeps the ring (no free + calloc of up to 128 KB per one-shot,
     * so a full or fragmented C heap can no longer mute a voice that already had its ring) */
    int16_t *keep = (st->used && st->ring && st->mask == n - 1 && st->ch == nch) ? st->ring : NULL;
    if (keep) { st->ring = NULL; memset(keep, 0, (size_t)n * nch * sizeof(int16_t)); }
    free_stream(st);
    st->ring = keep ? keep : (int16_t *)calloc((size_t)n * nch, sizeof(int16_t));
    if (st->ring) {
        st->used = 1; st->mask = n - 1; st->src_ch = (uint8_t)(f->channels > 255 ? 255 : f->channels);
        st->ch = (uint8_t)(f->channels < SA2V_MIX_MAX_CH ? f->channels : SA2V_MIX_MAX_CH);
        const int is_xa = id >= 0x100u && id < 0x100u + SA2V_XA_MAX_VOICES;
        st->rate = f->rate; st->volume = 1.0f; st->ratio = 1.0f;
        st->pre_ms = (is_xa && m->prefill_ms > 30u) ? 30u : m->prefill_ms;
        update_step(m, st);
    } else {
        fprintf(stderr, "sa2v_mixer: OOM opening stream %u (%u Hz, %u ch, %u frames)\n", id, f->rate, f->channels, n);
#ifdef __vita__
        if (__builtin_expect(sa2v_aud_diag, 0))
            sa2v_aud_diag_log("MIX_EVT", "OOM sopen id=%u rate=%u ch=%u n=%u", (unsigned)id, (unsigned)f->rate, (unsigned)f->channels, (unsigned)n);
#endif
    }
    ul(m);
}
static void mb_sclose(void *c, uint32_t id) { sa2v_mixer *m = c; sa2v_mix_stream *st = slot(m, id); if (!st) return; lk(m); free_stream(st); ul(m); }
static void mb_play(void *c, uint32_t id, int playing) { sa2v_mixer *m = c; sa2v_mix_stream *st = slot(m, id); if (!st) return; lk(m); st->playing = playing != 0; ul(m); }
static void mb_set(void *c, uint32_t id, float vol, float pan, float ratio) {
    sa2v_mixer *m = c; sa2v_mix_stream *st = slot(m, id);
    if (!st || !st->used) return;
    lk(m);
    st->volume = vol < 0 ? 0 : vol; st->pan = pan > 1 ? 1 : pan < -1 ? -1 : pan;
    if (!(ratio > 0.0f)) ratio = 1.0f;
    if (ratio != st->ratio) { st->ratio = ratio; update_step(m, st); }
    ul(m);
}
/* levels[src_ch * dst + src] as XAudio2 lays it out */
static void mb_matrix(void *c, uint32_t id, uint32_t src_ch, uint32_t dst_ch, const float *lv) {
    sa2v_mixer *m = c; sa2v_mix_stream *st = slot(m, id);
    if (!st || !st->used || !lv || src_ch != st->src_ch || !dst_ch) return;
    lk(m);
    memset(st->mat, 0, sizeof st->mat);
    for (unsigned s = 0; s < st->ch; s++) {
        st->mat[s][0] = lv[s];
        st->mat[s][1] = dst_ch >= 2 ? lv[src_ch + s] : lv[s];
    }
    st->has_mat = 1;
    ul(m);
}
/* float -> S16: scale by 32767, clamp, round half away from zero. Branch-free form of the original
 *   x *= 32767; if (x > 32767) x = 32767; if (x < -32768) x = -32768; return (int16_t)(x + (x >= 0 ? 0.5f : -0.5f));
 * (same operations in the same order, so the same result for every non-NaN input; tests/test_audio.inc checks it against
 * that reference). Written so GCC vectorises the contiguous loop below for NEON (4 samples per vcvt.s32.f32). */
static inline int16_t f2s(float x) {
    x *= 32767.0f;
    x = x > 32767.0f ? 32767.0f : x;
    x = x < -32768.0f ? -32768.0f : x;
    return (int16_t)(int32_t)(x + (x >= 0.0f ? 0.5f : -0.5f));
}
/* n contiguous samples (frames x channels, same layout in source and ring) */
static void cvt_f32(int16_t *restrict o, const uint8_t *restrict p, uint32_t n) {
    if (((uintptr_t)p & 3u) == 0) {
        const float *restrict s = (const float *)(const void *)p;
        for (uint32_t i = 0; i < n; i++) o[i] = f2s(s[i]);
    } else {
        for (uint32_t i = 0; i < n; i++) { float x; memcpy(&x, p + 4u * i, 4); o[i] = f2s(x); }
    }
}
/* one run of `frames` source frames into ring frames [o, o + frames) (no wrap inside) */
static void cvt_run(int16_t *restrict o, const uint8_t *restrict p, uint32_t frames, uint32_t ch, const sa2v_audio_fmt *f) {
    const uint32_t ba = f->block_align, in_ch = f->channels;
    const unsigned bps = f->bits / 8u;
    const int isfloat = f->tag == 3 && f->bits == 32;
    if (isfloat && in_ch == ch && ba == 4u * ch) { cvt_f32(o, p, frames * ch); return; }          /* XAudio2 float voices (CRI 6ch) */
    if (!isfloat && f->bits == 16 && in_ch == ch && ba == 2u * ch) {                               /* PCM16, packed: little-endian copy */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        memcpy(o, p, (size_t)frames * ch * 2u);
#else
        for (uint32_t i = 0; i < frames * ch; i++) o[i] = (int16_t)(p[2 * i] | p[2 * i + 1] << 8);
#endif
        return;
    }
    for (uint32_t i = 0; i < frames; i++, o += ch, p += ba) {                                     /* everything else, frame by frame */
        if (f->bits == 16 && !isfloat) { for (uint32_t k = 0; k < ch; k++) o[k] = (int16_t)(p[2 * k] | p[2 * k + 1] << 8); }
        else if (isfloat) { for (uint32_t k = 0; k < ch; k++) { float x; memcpy(&x, p + 4 * k, 4); o[k] = f2s(x); } }
        else if (f->bits == 8) { for (uint32_t k = 0; k < ch; k++) o[k] = (int16_t)(((int)p[k] - 128) * 256); }   /* (was << 8: same value, but UB for negatives) */
        else if (bps >= 2 && bps <= 4) { for (uint32_t k = 0; k < ch; k++) o[k] = (int16_t)(p[bps * k + bps - 2] | p[bps * k + bps - 1] << 8); }
        else for (uint32_t k = 0; k < ch; k++) o[k] = 0;
    }
}
/* Converts in at most two contiguous runs (ring wrap). The conversion runs OUTSIDE the mixer lock: the frames it writes
 * lie in [wr, wr + frames), which render never reads (it reads [rd, wr)), and only this thread (the guest front end, one
 * guest thread at a time) writes. The lock is taken for the bookkeeping only: drop-oldest first (so render cannot be
 * reading the slots about to be overwritten), then publish wr. The guest thread therefore never waits for a whole render
 * block (the mixer thread holds the lock for one 256-frame block). Ring contents and counters are as before. */
/* MUSICLAT probe (runtime/native/sa2v_musiclat.c, run.cfg music_lat=1): NULL unless installed; render tests the gate first */
void (*sa2v_mixer_lat_push)(uint32_t id, uint32_t rate, uint32_t block_align, const uint8_t *d, uint32_t frames, uint32_t wr_before);
void (*sa2v_mixer_lat_out)(uint32_t id, uint32_t rd, float vol);
volatile const int *sa2v_mixer_lat_gate;
static void mb_data(void *c, uint32_t id, const sa2v_audio_fmt *f, const uint8_t *d, uint32_t bytes) {
    sa2v_mixer *m = c; sa2v_mix_stream *st = slot(m, id);
    if (!st || !st->used || !f || !f->block_align || !d) return;
    uint32_t frames = bytes / f->block_align;
    if (!frames) return;
    lk(m);
    if (!st->used || !st->ring) { ul(m); return; }
    uint32_t size = st->mask + 1u, ch = st->ch;
    const int is_xa = id >= 0x100u && id < 0x100u + SA2V_XA_MAX_VOICES;
    const int is_ds = id < SA2V_DS_MAX_BUFFERS;
    uint32_t cap_q = size, trim_q = size;
    if (m->ring_ms > 200u && st->rate) {
        if (is_xa) {
            /* Jast 2026-12-22: XAudio2 SFX stream (slot 49, 48 kHz, 32768-frame = 683 ms ring) had 153,668 dropped
             * frames after a card/boot stall, leaving avail permanently pinned at 32768 frames (~0.7-1.0 s SFX delay
             * forever because producer and consumer both run at 48 kHz). Cap XAudio2 queue at prefill+50 ms (~80-90 ms)
             * and trim oldest down to prefill+20 ms (~50-60 ms) so SFX can never accumulate a 1-second backlog. */
            uint32_t mq = st->prefill + st->rate / 20u;
            uint32_t tq = st->prefill + st->rate / 50u;
            if (tq < 1024u) tq = 1024u;
            if (mq < tq + 512u) mq = tq + 512u;
            if (mq < size) cap_q = mq;
            if (tq < cap_q) trim_q = tq; else trim_q = cap_q;
        } else if (is_ds) {
            /* DirectSound music/voice: tolerate normal bursts up to `size`, but on overflow don't leave the ring 100%
             * full (683-1486 ms); trim back to prefill+100 ms (~160 ms) so voices/music recover immediately. */
            uint32_t tq = st->prefill + st->rate / 10u;
            if (tq < 1024u) tq = 1024u;
            if (tq < size) trim_q = tq;
        }
    }
    if (frames > cap_q) {
        const uint32_t keep = trim_q < frames ? trim_q : cap_q;
        const uint32_t skip = frames - keep;
        d += (size_t)skip * f->block_align; st->dropped += skip; frames = keep;
    }
    uint32_t avail = st->wr - st->rd;
    if (avail + frames > cap_q) {                       /* full / over latency cap: drop oldest down to trim_q */
        const uint32_t goal = trim_q >= frames ? trim_q - frames : 0u;
        const uint32_t ex = avail > goal ? avail - goal : 0u;
        st->rd += ex; st->frac = 0; st->dropped += ex;
#ifdef __vita__
        if (__builtin_expect(sa2v_aud_diag, 0))
            sa2v_aud_diag_log("MIX_EVT", "DROP id=%u ex=%u avail=%u tot=%u", (unsigned)id, (unsigned)ex, (unsigned)(avail - ex + frames), (unsigned)st->dropped);
#endif
    }
    int16_t *ring = st->ring; uint32_t wr = st->wr, mask = st->mask;
    ul(m);
    uint32_t idx = wr & mask, first = size - idx; if (first > frames) first = frames;
    cvt_run(ring + (size_t)idx * ch, d, first, ch, f);
    if (frames > first) cvt_run(ring, d + (size_t)first * f->block_align, frames - first, ch, f);
    lk(m);
    if (st->ring == ring && st->wr == wr) { st->wr = wr + frames; st->pushed += frames; }   /* the stream was not closed/reopened meanwhile */
#ifdef __vita__
    else if (__builtin_expect(sa2v_aud_diag, 0)) {
        sa2v_aud_diag_log("MIX_EVT", "REOPEN_DISCARD id=%u frames=%u", (unsigned)id, (unsigned)frames);
    }
#endif
    ul(m);
    if (sa2v_mixer_lat_push) sa2v_mixer_lat_push(id, f->rate, f->block_align, d, frames, wr);   /* MUSICLAT (run.cfg music_lat): first non-zero PCM */
}

uint32_t sa2v_mixer_loop_feed(sa2v_mixer *m, uint32_t id, const int16_t *pcm, uint32_t frames, uint32_t *pos, uint32_t target) {
    sa2v_mix_stream *st = slot(m, id);
    if (!st || !pcm || frames < 2u || !pos) return 0;
    lk(m);
    const int ok = st->used && st->ring && st->ch == 1u;
    const uint32_t queued = st->wr - st->rd, size = st->mask + 1u, rate = st->rate;
    ul(m);
    if (!ok) return 0;
    if (target > size - 256u) target = size - 256u;     /* never enough to make mb_data drop the oldest frames */
    if (queued >= target) return 0;
    if (*pos >= frames) *pos = 0;
    const sa2v_audio_fmt f = { 1, 1, 2, 16, rate };
    uint32_t need = target - queued, pushed = 0;
    while (need) {
        uint32_t n = frames - *pos; if (n > need) n = need;
        mb_data(m, id, &f, (const uint8_t *)(pcm + *pos), n * 2u);
        *pos += n; if (*pos >= frames) *pos = 0;
        need -= n; pushed += n;
    }
    return pushed;
}

void sa2v_mixer_init(sa2v_mixer *m, uint32_t out_rate) {
    memset(m, 0, sizeof *m);
    m->out_rate = out_rate ? out_rate : 48000u; m->prefill_ms = 20; m->prefill_max_ms = 20; m->ring_ms = 170; m->master = 1.0f;
}
void sa2v_mixer_destroy(sa2v_mixer *m) { for (unsigned i = 0; i < SA2V_MIX_STREAMS; i++) free_stream(&m->s[i]); }
void sa2v_mixer_backend(sa2v_mixer *m, sa2v_audio_backend *be) {
    memset(be, 0, sizeof *be);
    be->name = "mixer"; be->ctx = m;
    be->open = mb_open; be->close = mb_close; be->stream_open = mb_sopen; be->stream_close = mb_sclose;
    be->stream_play = mb_play; be->stream_set = mb_set; be->stream_data = mb_data; be->stream_matrix = mb_matrix;
}

/* ------------------------------------------------------------------------------------------ the mix loops */
typedef float gains_t[SA2V_MIX_MAX_CH][2];

/* source runs at the output rate (frac == 0, step == 1.0): straight multiply-add, no interpolation. Linear in memory => NEON-friendly. */
static void mix_unity_seg(const int16_t *restrict p, unsigned ch, const gains_t g, float *restrict l, float *restrict r, uint32_t n) {
    if (ch == 1) {
        const float gl = g[0][0], gr = g[0][1];
        for (uint32_t i = 0; i < n; i++) { float s = (float)p[i]; l[i] += s * gl; r[i] += s * gr; }
    } else if (ch == 2) {
        const float a = g[0][0], b = g[0][1], c = g[1][0], d = g[1][1];
        for (uint32_t i = 0; i < n; i++) { float s0 = (float)p[2 * i], s1 = (float)p[2 * i + 1]; l[i] += s0 * a + s1 * c; r[i] += s0 * b + s1 * d; }
    } else {
        for (unsigned k = 0; k < ch; k++) {
            const float gl = g[k][0], gr = g[k][1];
            if (gl == 0.0f && gr == 0.0f) continue;
            for (uint32_t i = 0; i < n; i++) { float s = (float)p[(size_t)i * ch + k]; l[i] += s * gl; r[i] += s * gr; }
        }
    }
}
static uint32_t mix_unity(sa2v_mix_stream *st, const gains_t g, float *l, float *r, uint32_t n) {
    uint32_t avail = st->wr - st->rd;
    if (n > avail) n = avail;
    uint32_t size = st->mask + 1u, idx = st->rd & st->mask, left = n, off = 0;
    while (left) {
        uint32_t seg = size - idx; if (seg > left) seg = left;
        mix_unity_seg(st->ring + (size_t)idx * st->ch, st->ch, g, l + off, r + off, seg);
        idx = (idx + seg) & st->mask; off += seg; left -= seg;
    }
    st->rd += n; st->consumed += n;
    return n;
}
/* resampling: 16.16 position, linear interpolation between neighbouring source frames */
static uint32_t mix_interp(sa2v_mix_stream *st, const gains_t g, float *l, float *r, uint32_t n) {
    uint32_t avail = st->wr - st->rd;
    if (avail < 2 || !n) return 0;
    uint32_t step = st->step, D = ((avail - 1u) << 16) - st->frac;           /* distance to the last readable position */
    uint32_t lim = (D + step - 1u) / step;                                   /* one division per stream and block */
    if (n > lim) n = lim;
    const int16_t *ring = st->ring; const uint32_t mask = st->mask, ch = st->ch;
    uint32_t idx = st->rd, frac = st->frac;
    const float inv = 1.0f / 65536.0f;
    if (ch == 1) {
        const float gl = g[0][0], gr = g[0][1];
        for (uint32_t i = 0; i < n; i++) {
            float a = (float)ring[idx & mask], b = (float)ring[(idx + 1u) & mask], v = a + (b - a) * ((float)frac * inv);
            l[i] += v * gl; r[i] += v * gr;
            frac += step; idx += frac >> 16; frac &= 0xFFFFu;
        }
    } else if (ch == 2) {
        const float a0 = g[0][0], b0 = g[0][1], c0 = g[1][0], d0 = g[1][1];
        for (uint32_t i = 0; i < n; i++) {
            const int16_t *p0 = ring + (size_t)(idx & mask) * 2, *p1 = ring + (size_t)((idx + 1u) & mask) * 2;
            float f = (float)frac * inv;
            float s0 = (float)p0[0] + ((float)p1[0] - (float)p0[0]) * f, s1 = (float)p0[1] + ((float)p1[1] - (float)p0[1]) * f;
            l[i] += s0 * a0 + s1 * c0; r[i] += s0 * b0 + s1 * d0;
            frac += step; idx += frac >> 16; frac &= 0xFFFFu;
        }
    } else {
        unsigned act[SA2V_MIX_MAX_CH], na = 0;
        for (unsigned k = 0; k < ch; k++) if (g[k][0] != 0.0f || g[k][1] != 0.0f) act[na++] = k;
        for (uint32_t i = 0; i < n; i++) {
            const int16_t *p0 = ring + (size_t)(idx & mask) * ch, *p1 = ring + (size_t)((idx + 1u) & mask) * ch;
            float f = (float)frac * inv, sl = 0, sr = 0;
            for (unsigned j = 0; j < na; j++) {
                unsigned k = act[j]; float v = (float)p0[k] + ((float)p1[k] - (float)p0[k]) * f;
                sl += v * g[k][0]; sr += v * g[k][1];
            }
            l[i] += sl; r[i] += sr;
            frac += step; idx += frac >> 16; frac &= 0xFFFFu;
        }
    }
    st->consumed += idx - st->rd; st->rd = idx; st->frac = frac;
    return n;
}
static uint32_t mix_run(sa2v_mix_stream *st, const gains_t g, float *l, float *r, uint32_t n) {
    if (st->step == ONE16) { st->frac = 0; return mix_unity(st, g, l, r, n); }
    return mix_interp(st, g, l, r, n);
}
/* one stream, one block; gain changes ramp in RAMP_STEPS pieces. Returns frames produced (< n: underrun). */
static uint32_t mix_stream(sa2v_mix_stream *st, const gains_t tg, float *l, float *r, uint32_t n) {
    int ramp = 0;
    for (unsigned c = 0; c < st->ch && !ramp; c++)
        if (fabsf(tg[c][0] - st->cg[c][0]) > 1e-9f || fabsf(tg[c][1] - st->cg[c][1]) > 1e-9f) ramp = 1;
    if (!ramp) return mix_run(st, st->cg, l, r, n);
    uint32_t done = 0; gains_t g0, g;
    memcpy(g0, st->cg, sizeof g0);
    for (unsigned k = 0; k < SA2V_MIX_RAMP_STEPS; k++) {
        uint32_t a = n * k / SA2V_MIX_RAMP_STEPS, b = n * (k + 1) / SA2V_MIX_RAMP_STEPS;
        float t = (float)(k + 1) / (float)SA2V_MIX_RAMP_STEPS;
        for (unsigned c = 0; c < SA2V_MIX_MAX_CH; c++) { g[c][0] = g0[c][0] + (tg[c][0] - g0[c][0]) * t; g[c][1] = g0[c][1] + (tg[c][1] - g0[c][1]) * t; }
        memcpy(st->cg, g, sizeof g);
        uint32_t got = mix_run(st, g, l + a, r + a, b - a);
        done += got;
        if (got < b - a) return done;
    }
    return done;
}

static void render_block(sa2v_mixer *m, int16_t *out, uint32_t n) {
    memset(m->L, 0, n * sizeof(float)); memset(m->R, 0, n * sizeof(float));
    for (unsigned i = 0; i < SA2V_MIX_STREAMS; i++) {
        sa2v_mix_stream *st = &m->s[i];
        if (!st->used) continue;
        uint32_t avail = st->wr - st->rd;
        if (m->ring_ms > 200u && st->rate && i >= SA2V_DS_MAX_BUFFERS && i < SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES) {
            const uint32_t lim = st->prefill + st->rate / 10u;
            if (avail > lim) {
                uint32_t tq = st->prefill + st->rate / 50u;
                if (tq < 1024u) tq = 1024u;
                if (tq < avail) {
                    const uint32_t ex = avail - tq;
                    st->rd += ex; st->frac = 0; st->dropped += ex; avail = tq;
#ifdef __vita__
                    if (__builtin_expect(sa2v_aud_diag, 0))
                        sa2v_aud_diag_log("MIX_EVT", "LAT_TRIM slot=%u ex=%u avail=%u", i, (unsigned)ex, (unsigned)avail);
#endif
                }
            }
        }
        gains_t tg; target_gains(m, st, tg);
        if (!st->primed) {
            if (avail >= 2 && (avail >= st->prefill || st->wait >= (uint32_t)((uint64_t)st->pre_ms * m->out_rate / 1000u))) {
                st->primed = 1; memcpy(st->cg, tg, sizeof tg);
#ifdef __vita__
                if (__builtin_expect(sa2v_aud_diag, 0))
                    sa2v_aud_diag_log("MIX_EVT", "PRIMED slot=%u avail=%u pre_ms=%u", i, (unsigned)avail, (unsigned)st->pre_ms);
#endif
            }   /* snap: no ramp from 0 */
            else { if (avail >= 2) st->wait += n; continue; }
        }
        uint32_t got = mix_stream(st, tg, m->L, m->R, n);
        m->voice_blocks++;
        if (got < n) {
            st->primed = 0; st->wait = 0; st->clean = 0;
            if (st->playing) {
                st->underruns++;                                   /* adaptive jitter buffer: wait longer next time, up to the maximum */
                /* XAudio2 SFX streams (slots 48..63): never escalate pre_ms to 200 ms on an underrun (which muted all SFX
                 * for >200 ms and swallowed whole enemy explosions in Metal Harbor). Cap XAudio2 re-prime at 40 ms max;
                 * DirectSound music/voice streams keep full prefill_max_ms. */
                const int is_xa = i >= SA2V_DS_MAX_BUFFERS && i < SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES;
                const uint32_t cap_ms = (is_xa && m->prefill_max_ms > 40u) ? 40u : m->prefill_max_ms;
                uint32_t up = st->pre_ms + st->pre_ms / 2u; if (up > cap_ms) up = cap_ms;
                if (is_xa && st->pre_ms > cap_ms) { st->pre_ms = cap_ms; update_step(m, st); }
                else if (up > st->pre_ms) { st->pre_ms = up; update_step(m, st); }
#ifdef __vita__
                if (__builtin_expect(sa2v_aud_diag, 0))
                    sa2v_aud_diag_log("MIX_EVT", "UNDERRUN slot=%u ur=%u pre_ms=%u vol=%.2f avail=%u", i, (unsigned)st->underruns, (unsigned)st->pre_ms, (double)st->volume, (unsigned)avail);
#endif
            }
        }
        if (got == n) {
            memcpy(st->cg, tg, sizeof tg);
            st->clean += n;
            const int is_xa = i >= SA2V_DS_MAX_BUFFERS && i < SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES;
            const uint32_t base_ms = (is_xa && m->prefill_ms > 30u) ? 30u : m->prefill_ms;
            if (st->clean >= 2u * m->out_rate) { st->clean = 0; if (st->pre_ms > base_ms) { st->pre_ms = st->pre_ms >= base_ms + 10u ? st->pre_ms - 10u : base_ms; update_step(m, st); } }
        }
    }
    for (uint32_t i = 0; i < n; i++) {
        float a = m->L[i] * 32767.0f, b = m->R[i] * 32767.0f;
        if (a > 32767.0f) { a = 32767.0f; m->clipped++; } else if (a < -32768.0f) { a = -32768.0f; m->clipped++; }
        if (b > 32767.0f) { b = 32767.0f; m->clipped++; } else if (b < -32768.0f) { b = -32768.0f; m->clipped++; }
        out[2 * i] = (int16_t)(a + (a >= 0 ? 0.5f : -0.5f)); out[2 * i + 1] = (int16_t)(b + (b >= 0 ? 0.5f : -0.5f));
    }
    m->blocks++; m->frames_out += n;
}
void sa2v_mixer_render(sa2v_mixer *m, int16_t *out, uint32_t frames) {
    while (frames) {
        uint32_t n = frames < BLOCK ? frames : BLOCK;
        lk(m); render_block(m, out, n);
        if (sa2v_mixer_lat_gate && *sa2v_mixer_lat_gate && sa2v_mixer_lat_out)   /* MUSICLAT: which DirectSound stream has read past its first non-zero frame */
            for (uint32_t i = 0; i < SA2V_DS_MAX_BUFFERS; i++) { const sa2v_mix_stream *q = &m->s[i]; if (q->used && q->playing && q->primed) sa2v_mixer_lat_out(i, q->rd, q->volume * m->master); }
        ul(m);
        out += 2u * n; frames -= n;
    }
}
