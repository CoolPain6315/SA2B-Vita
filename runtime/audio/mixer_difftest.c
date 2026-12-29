/* Mixer input conversion difftest + benchmark (host only, not part of `make test`; same build line as bench_mixer.c):
 *   clang -std=c99 -O2 -I. -I../com -I../imports -I../crt -I../sched -I../files -I../window -I../input -I../platform \
 *         -I../../build/x87sem mixer_difftest.c sa2v_mixer.c -o <scratch>/mixer_difftest && <scratch>/mixer_difftest
 * Reference = the stream_data conversion as it was before 2026-10-23 (per-frame loop, branchy f2s), kept verbatim below
 * and applied to a twin mixer. Random formats (float 1/2/6/8 ch, unaligned source, PCM16, PCM8, PCM24), random chunk sizes
 * (including ring wrap, overrun, longer than the ring), random renders, volumes, ratios and matrices; after every step the
 * two mixers' rings, counters and rendered S16 output must be bit-identical. Then times both conversions for the CRI case
 * (512 frames, 6 ch float: one SubmitSourceBuffer's worth). Exit status 0 = identical. */
#include "sa2v_mixer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

float sa2v_audio_db_to_gain_mb(int32_t mb) { (void)mb; return 0.5f; }   /* the only front-end symbol the mixer needs */

/* ---- the reference: mb_data before the change (lock/unlock and slot lookup removed, body unchanged) */
static inline int16_t ref_f2s(float x) { x *= 32767.0f; if (x > 32767.0f) x = 32767.0f; if (x < -32768.0f) x = -32768.0f; return (int16_t)(x + (x >= 0 ? 0.5f : -0.5f)); }
static void ref_data(sa2v_mix_stream *st, const sa2v_audio_fmt *f, const uint8_t *d, uint32_t bytes) {
    if (!st || !st->used || !f || !f->block_align || !d) return;
    uint32_t frames = bytes / f->block_align, size = st->mask + 1u, ch = st->ch, in_ch = f->channels;
    if (!frames) return;
    if (frames > size) { d += (size_t)(frames - size) * f->block_align; st->dropped += frames - size; frames = size; }
    uint32_t avail = st->wr - st->rd;
    if (avail + frames > size) {
        uint32_t ex = avail + frames - size;
        st->rd += ex; st->frac = 0; st->dropped += ex;
    }
    unsigned bps = f->bits / 8u;
    int isfloat = f->tag == 3 && f->bits == 32;
    for (uint32_t i = 0; i < frames; i++) {
        int16_t *o = st->ring + (size_t)((st->wr + i) & st->mask) * ch;
        const uint8_t *p = d + (size_t)i * f->block_align;
        if (f->bits == 16 && !isfloat) { for (uint32_t k = 0; k < ch; k++) o[k] = (int16_t)(p[2 * k] | p[2 * k + 1] << 8); }
        else if (isfloat) { for (uint32_t k = 0; k < ch; k++) { float x; memcpy(&x, p + 4 * k, 4); o[k] = ref_f2s(x); } }
        else if (f->bits == 8) { for (uint32_t k = 0; k < ch; k++) o[k] = (int16_t)(((int)p[k] - 128) * 256); }   /* (was << 8: same value, but UB for negatives) */
        else if (bps >= 2 && bps <= 4) { for (uint32_t k = 0; k < ch; k++) o[k] = (int16_t)(p[bps * k + bps - 2] | p[bps * k + bps - 1] << 8); }
        else for (uint32_t k = 0; k < ch; k++) o[k] = 0;
        (void)in_ch;
    }
    st->wr += frames; st->pushed += frames;
}

static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static float rndf(void) {                       /* mostly in [-1, 1], some out of range, exact halves, tiny values, zeros */
    switch (rnd() % 16) {
    case 0: return ((float)(int32_t)rnd() / 2147483648.0f) * 3.0f;              /* clipping */
    case 1: return (float)((int32_t)(rnd() % 65536) - 32768) / 32767.0f;        /* lands on/near integer steps */
    case 2: return ((float)(int)(rnd() % 2001) - 1000.0f) / 65534.0f;           /* x * 32767 near k + 0.5 */
    case 3: return (rnd() & 1 ? 1e-30f : -1e-30f);
    case 4: return (rnd() & 1) ? 0.0f : -0.0f;
    case 5: return (rnd() & 1) ? 1.0f : -1.0f;
    default: return (float)(int32_t)rnd() / 2147483648.0f;
    }
}
static int fail;
static void cmp_stream(const sa2v_mix_stream *a, const sa2v_mix_stream *b, const char *where, unsigned step) {
    if (a->used != b->used || a->wr != b->wr || a->rd != b->rd || a->frac != b->frac || a->pushed != b->pushed || a->dropped != b->dropped ||
        a->consumed != b->consumed || a->underruns != b->underruns || a->primed != b->primed) {
        printf("FAIL %s step %u: counters differ (wr %u/%u rd %u/%u dropped %llu/%llu)\n", where, step, a->wr, b->wr, a->rd, b->rd,
               (unsigned long long)a->dropped, (unsigned long long)b->dropped); fail = 1; return;
    }
    if (a->used && memcmp(a->ring, b->ring, (size_t)(a->mask + 1u) * a->ch * 2u)) { printf("FAIL %s step %u: ring contents differ\n", where, step); fail = 1; }
}

int main(int argc, char **argv) {
    unsigned steps = argc > 1 ? (unsigned)atoi(argv[1]) : 20000;
    static const sa2v_audio_fmt fmts[] = {
        {3, 6, 24, 32, 48000}, {3, 2, 8, 32, 48000}, {3, 1, 4, 32, 44100}, {3, 8, 32, 32, 48000}, {3, 6, 24, 32, 32000},
        {1, 2, 4, 16, 44100}, {1, 1, 2, 16, 22050}, {1, 6, 12, 16, 48000}, {1, 2, 2, 8, 22050}, {1, 2, 6, 24, 48000},
    };
    enum { NF = sizeof fmts / sizeof fmts[0] };
    sa2v_mixer *A = calloc(1, sizeof *A), *B = calloc(1, sizeof *B);   /* A: new code; B: reference stream_data, same render */
    sa2v_mixer_init(A, 48000); sa2v_mixer_init(B, 48000);
    A->ring_ms = B->ring_ms = 60;                  /* small rings: many wraps and overruns */
    sa2v_audio_backend ba, bb; sa2v_mixer_backend(A, &ba); sa2v_mixer_backend(B, &bb);
    for (unsigned s = 0; s < NF; s++) { ba.stream_open(A, s, &fmts[s]); bb.stream_open(B, s, &fmts[s]); ba.stream_play(A, s, 1); bb.stream_play(B, s, 1); }
    uint8_t *buf = malloc(8192 * 32 + 8);
    int16_t oa[2 * 700], ob[2 * 700];
    unsigned pushes = 0, renders = 0, samples = 0;
    for (unsigned step = 0; step < steps && !fail; step++) {
        unsigned op = rnd() % 10, s = rnd() % NF;
        const sa2v_audio_fmt *f = &fmts[s];
        if (op < 6) {
            uint32_t frames = rnd() % 4 == 0 ? rnd() % 8192 : rnd() % 700;
            unsigned off = rnd() % 4 == 0 ? 1u + rnd() % 3 : 0;                 /* unaligned source pointer */
            uint8_t *p = buf + off;
            if (f->tag == 3) for (uint32_t i = 0; i < frames * f->channels; i++) { float x = rndf(); memcpy(p + 4 * i, &x, 4); samples++; }
            else for (uint32_t i = 0; i < frames * f->block_align; i++) p[i] = (uint8_t)rnd();
            uint32_t bytes = frames * f->block_align + (rnd() % 3 == 0 ? rnd() % f->block_align : 0);   /* trailing partial frame */
            ba.stream_data(A, s, f, p, bytes);
            ref_data(&B->s[s], f, p, bytes);
            pushes++;
        } else if (op < 8) {
            uint32_t n = 1 + rnd() % 700;
            ba.stream_set(A, s, (float)(rnd() % 100) / 80.0f, 0.0f, rnd() % 4 ? 1.0f : 0.5f + (float)(rnd() % 100) / 100.0f);
            bb.stream_set(B, s, A->s[s].volume, 0.0f, A->s[s].ratio);
            sa2v_mixer_render(A, oa, n); sa2v_mixer_render(B, ob, n);
            if (memcmp(oa, ob, n * 4u)) { printf("FAIL render step %u\n", step); fail = 1; }
            renders++;
        } else if (op == 8 && f->channels <= 6) {
            float lv[12]; for (unsigned k = 0; k < 12; k++) lv[k] = (float)(rnd() % 100) / 100.0f;
            ba.stream_matrix(A, s, f->channels, 2, lv); bb.stream_matrix(B, s, f->channels, 2, lv);
        } else {
            ba.stream_play(A, s, (int)(rnd() & 1)); bb.stream_play(B, s, A->s[s].playing);
        }
        for (unsigned k = 0; k < NF; k++) cmp_stream(&A->s[k], &B->s[k], "state", step);
    }
    printf("difftest: %u steps, %u pushes (%u float samples), %u renders: %s\n", steps, pushes, samples, renders, fail ? "DIFFERENT" : "bit-identical");

    /* every float input class through f2s alone, exhaustively over a dense sweep of [-1.1, 1.1] plus specials */
    { sa2v_mixer *C = calloc(1, sizeof *C), *D = calloc(1, sizeof *D); sa2v_mixer_init(C, 48000); sa2v_mixer_init(D, 48000);
      C->ring_ms = D->ring_ms = 4000; sa2v_audio_fmt f1 = {3, 1, 4, 32, 48000};
      sa2v_audio_backend bc; sa2v_mixer_backend(C, &bc); bc.stream_open(C, 0, &f1); sa2v_audio_backend bd; sa2v_mixer_backend(D, &bd); bd.stream_open(D, 0, &f1);
      uint32_t bad = 0, total = 0; float *xs = malloc(4096 * 4);
      for (uint32_t base = 0; base < 4400000u; base += 4096) {
          for (uint32_t i = 0; i < 4096; i++) xs[i] = -1.1f + (float)(base + i) * (2.2f / 4400000.0f);
          C->s[0].rd = C->s[0].wr; D->s[0].rd = D->s[0].wr;
          bc.stream_data(C, 0, &f1, (const uint8_t *)xs, 4096 * 4); ref_data(&D->s[0], &f1, (const uint8_t *)xs, 4096 * 4);
          if (memcmp(C->s[0].ring, D->s[0].ring, (size_t)(C->s[0].mask + 1u) * 2u)) bad++;
          total += 4096;
      }
      printf("f2s sweep: %u values in [-1.1, 1.1]: %s\n", total, bad ? "DIFFERENT" : "bit-identical");
      if (bad) fail = 1;
      free(xs); sa2v_mixer_destroy(C); sa2v_mixer_destroy(D); free(C); free(D); }

    /* benchmark: one CRI SubmitSourceBuffer = 512 frames x 6 ch float into a 6-ch stream (ring as on the Vita: 500 ms) */
    { sa2v_mixer *C = calloc(1, sizeof *C); sa2v_mixer_init(C, 48000); C->ring_ms = 500;
      sa2v_audio_fmt f6 = {3, 6, 24, 32, 48000}; sa2v_audio_backend bc; sa2v_mixer_backend(C, &bc); bc.stream_open(C, 0, &f6);
      float *src = malloc(512 * 6 * 4); for (unsigned i = 0; i < 512 * 6; i++) src[i] = rndf() * 0.9f;
      double best_new = 1e30, best_ref = 1e30;
      for (int rep = 0; rep < 7; rep++) {
          struct timespec t0, t1;
          clock_gettime(CLOCK_MONOTONIC, &t0);
          for (int k = 0; k < 2000; k++) { C->s[0].rd = C->s[0].wr; bc.stream_data(C, 0, &f6, (const uint8_t *)src, 512 * 24); }
          clock_gettime(CLOCK_MONOTONIC, &t1);
          double v = ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / 2000.0; if (v < best_new) best_new = v;
          clock_gettime(CLOCK_MONOTONIC, &t0);
          for (int k = 0; k < 2000; k++) { C->s[0].rd = C->s[0].wr; ref_data(&C->s[0], &f6, (const uint8_t *)src, 512 * 24); }
          clock_gettime(CLOCK_MONOTONIC, &t1);
          v = ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / 2000.0; if (v < best_ref) best_ref = v;
      }
      printf("512 x 6ch float push: reference %.2f us, new %.2f us (x%.1f)\n", best_ref / 1000.0, best_new / 1000.0, best_ref / best_new);
      free(src); sa2v_mixer_destroy(C); free(C); }

    for (unsigned s = 0; s < NF; s++) { ba.stream_close(A, s); bb.stream_close(B, s); }
    sa2v_mixer_destroy(A); sa2v_mixer_destroy(B); free(A); free(B); free(buf);
    return fail;
}
