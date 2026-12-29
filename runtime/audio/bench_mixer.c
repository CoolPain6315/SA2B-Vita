/* Mixer cost benchmark (host only, not part of `make test`: the test build is -O1 + sanitizers).
 *   clang -std=c99 -O2 -I. -I../com -I../imports -I../crt -I../sched -I../files -I../window -I../input -I../platform -I../../build/x87sem \
 *         bench_mixer.c sa2v_mixer.c -o /tmp/bench_mixer   (see evidence/runtime-06/REPORT.md for the exact line used)
 * Measures render time per output frame per voice for typical stream kinds. */
#include "sa2v_mixer.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

float sa2v_audio_db_to_gain_mb(int32_t mb) { (void)mb; return 1.0f; }   /* the only front-end symbol the mixer needs */
static double now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }
typedef struct { const char *name; unsigned rate, ch, n; float ratio; } Kind;

static double run(const Kind *k, int ramp) {
    sa2v_mixer m; sa2v_mixer_init(&m, 48000); sa2v_audio_backend be; sa2v_mixer_backend(&m, &be);
    sa2v_audio_fmt f = {1, (uint16_t)k->ch, (uint16_t)(k->ch * 2), 16, k->rate};
    enum { N = 4096 }; int16_t *pcm = malloc(N * k->ch * 2);
    for (unsigned i = 0; i < N * k->ch; i++) pcm[i] = (int16_t)((i * 7919u) & 0x3fff) - 0x2000;
    for (unsigned s = 0; s < k->n; s++) { be.stream_open(&m, s, &f); be.stream_set(&m, s, 0.8f, 0, k->ratio); }
    int16_t out[256 * 2]; double total = 0; unsigned blocks = 0;
    for (unsigned round = 0; round < 60; round++) {
        for (unsigned s = 0; s < k->n; s++) be.stream_data(&m, s, &f, (const uint8_t *)pcm, N * k->ch * 2);   /* refill: not timed */
        double t0 = now_ns();
        for (unsigned b = 0; b < 16; b++) { if (ramp) be.stream_set(&m, 0, 0.5f + 0.01f * (b & 7), 0, k->ratio); sa2v_mixer_render(&m, out, 256); }
        total += now_ns() - t0; blocks += 16;
    }
    free(pcm); sa2v_mixer_destroy(&m);
    return total / ((double)blocks * 256.0 * k->n);          /* ns per output frame per voice */
}
int main(void) {
    static const Kind kinds[] = {
        {"stereo 48k  (unity, no resample)", 48000, 2, 1, 1.0f}, {"mono   48k  (unity)", 48000, 1, 1, 1.0f},
        {"stereo 44.1k (resample)", 44100, 2, 1, 1.0f}, {"mono   22.05k (resample)", 22050, 1, 1, 1.0f},
        {"6ch    48k  (unity, 2 active ch)", 48000, 6, 1, 1.0f}, {"6ch    32k  (resample, 6 active ch)", 32000, 6, 1, 1.0f},
        {"16 x stereo 44.1k (resample)", 44100, 2, 16, 1.0f}, {"16 x mono 48k (unity)", 48000, 1, 16, 1.0f},
        {"1 x stereo 44.1k + gain ramp every block", 44100, 2, 1, 1.0f},
        {"16 x stereo 48k (unity)", 48000, 2, 16, 1.0f}, {"16 x 6ch 48k (unity, 2 active ch)", 48000, 6, 16, 1.0f},
        {"16 x mono 22.05k (resample)", 22050, 1, 16, 1.0f},
    };
    { sa2v_mixer m; sa2v_mixer_init(&m, 48000); int16_t out[512]; double best = 1e30;
      for (int rep = 0; rep < 5; rep++) { double t0 = now_ns(); for (int b = 0; b < 2000; b++) sa2v_mixer_render(&m, out, 256); double v = (now_ns() - t0) / (2000.0 * 256.0); if (v < best) best = v; }
      printf("%-44s %7.2f ns/frame (fixed cost: clear + float->S16 + clip, no voices)\n", "base (0 voices)", best); }
    for (unsigned i = 0; i < sizeof kinds / sizeof kinds[0]; i++) {
        double best = 1e30; for (int rep = 0; rep < 5; rep++) { double v = run(&kinds[i], i == 8); if (v < best) best = v; }
        printf("%-44s %7.2f ns/frame/voice   (%5.1f us per 256-frame block per run)\n", kinds[i].name, best, best * 256 * kinds[i].n / 1000.0);
    }
    return 0;
}
