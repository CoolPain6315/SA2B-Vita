/* Software mixer behind `sa2v_audio_backend`: mixes every playing stream into 48 kHz stereo S16.
 *
 * Model. The front end (sa2v_dsound.c / sa2v_xaudio2.c) calls `stream_data` with the source bytes its clock says were consumed,
 * in play order, on the guest thread. Those bytes are converted to S16 and pushed into a per-stream ring (frames, source rate,
 * up to 6 channels). `sa2v_mixer_render` (any thread: the sceAudioOut thread on the Vita, the test on the host) pulls from the
 * rings: linear resampling with a 16.16 fixed-point position (step = rate * ratio / out_rate, computed once per update, no
 * division in the sample loop), per-stream volume / pan / output matrix as a source-channel x {L,R} gain table, accumulation in
 * float, clipping to S16. Because the front end delivers at rate * ratio, the ring drains at the same speed: ratio is honoured here
 * only through `step`.
 *
 * Jitter. Data arrives in bursts (whenever the guest or the pump settles the clock; on the Vita the guest sound thread is slow and
 * irregular, so a burst gap of tens of ms is normal). A stream waits until its `pre_ms` of source audio is queued (or until it has
 * waited that long in output time, so short one-shots still play), then plays; after an underrun it re-primes with a LONGER pre_ms
 * (x1.5, up to prefill_max_ms) and shrinks back by 10 ms per 2 s without underrun. Cost: up to pre_ms of added latency. A full
 * ring drops its OLDEST frames (counted); the ring must hold prefill_max_ms plus the longest burst.
 *
 * Gain changes (volume / pan / matrix) are ramped across the block in 4 steps, so they do not click.
 *
 * Threading: `lock`/`unlock` (optional) are taken by every entry point; render holds the lock for one block (well below 1 ms
 * for 16 voices on the A9, estimate). Plain C99, host-testable, Vita-compilable (-O2 -mfpu=neon auto-vectorises the unity-rate loops). */
#ifndef SA2V_MIXER_H
#define SA2V_MIXER_H
#include "sa2v_audio.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SA2V_MIX_NATIVE_ID     0x180u   /* PT5c: native voices of the port itself (not the game's): ids 0x180..0x181 (the Chaos Emerald hum loop is 0x180) */
#define SA2V_MIX_NATIVE_VOICES 2u
#define SA2V_MIX_STREAMS   (SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES + SA2V_MIX_NATIVE_VOICES)   /* ids 0..47 = DirectSound buffers, 0x100..0x10F = XAudio2 voices, 0x180.. native (66) */
#define SA2V_MIX_MAX_CH    6u
#define SA2V_MIX_MAX_BLOCK 512u
#define SA2V_MIX_RAMP_STEPS 4u

typedef struct {
    uint8_t  used, playing, primed, dirty, ch, src_ch, has_mat;
    uint32_t rate;
    float    volume, pan, ratio;
    float    mat[SA2V_MIX_MAX_CH][2];     /* game matrix, [src ch][L,R] */
    int16_t *ring; uint32_t mask;         /* frames - 1 (power of two) */
    uint32_t wr, rd, frac;                /* frames written / read (monotonic), 16-bit fraction of rd */
    uint32_t step, prefill, wait;
    uint32_t pre_ms, clean;               /* this stream's adaptive prefill (ms) and output frames played since its last underrun */
    float    cg[SA2V_MIX_MAX_CH][2];      /* current gains (include 1/32768) */
    uint64_t pushed, dropped, consumed;   /* source frames */
    uint32_t underruns;
} sa2v_mix_stream;

typedef struct sa2v_mixer {
    uint32_t out_rate, prefill_ms, ring_ms, prefill_max_ms;
    float    master;
    void   (*lock)(void *); void (*unlock)(void *); void *lctx;
    sa2v_mix_stream s[SA2V_MIX_STREAMS];
    float    L[SA2V_MIX_MAX_BLOCK], R[SA2V_MIX_MAX_BLOCK];
    uint64_t blocks, voice_blocks, frames_out, clipped;
} sa2v_mixer;

void sa2v_mixer_init(sa2v_mixer *m, uint32_t out_rate);          /* defaults: prefill 20 ms, no adaptation (prefill_max_ms == prefill_ms), ring 170 ms. The Vita backend sets 60 / 200 / 500 (sa2v_audio_vita.c) */
void sa2v_mixer_destroy(sa2v_mixer *m);
/* fills `be` with callbacks bound to `m` (name "mixer") */
void sa2v_mixer_backend(sa2v_mixer *m, sa2v_audio_backend *be);
/* renders `frames` (<= any, processed in blocks of 256) interleaved S16 stereo */
void sa2v_mixer_render(sa2v_mixer *m, int16_t *out, uint32_t frames);
/* PT5c: a seamless looping voice. Keeps `target` source frames queued in stream `id` (an open MONO 16-bit stream) by pushing `pcm` (`frames` long) from *pos on, wrapping
 * to frame 0 at the end with no gap (the clip's last frame runs straight into its first: the asset must be one exact period). Call it every game frame; returns frames
 * pushed. The queue is read from the stream's own counters (wr - rd), never estimated from time, so an adaptive re-prime of the mixer cannot overflow the ring. */
uint32_t sa2v_mixer_loop_feed(sa2v_mixer *m, uint32_t id, const int16_t *pcm, uint32_t frames, uint32_t *pos, uint32_t target);
/* default source->stereo matrix the mixer uses when the game sets none (mono 1/1, stereo identity, 5.1 ITU: LFE dropped) */
void sa2v_mixer_default_matrix(unsigned channels, float mat[SA2V_MIX_MAX_CH][2]);

/* host WAV backend (sa2v_audio_wav.c): a mixer whose output is written to a .wav file and/or captured in memory */
typedef struct {
    sa2v_mixer m;
    void *fp; uint32_t frames_written;
    int16_t *cap; uint32_t cap_frames, cap_used;       /* optional capture (interleaved S16 stereo) */
    uint32_t block;                                    /* render granularity used by sa2v_wav_render (256) */
} sa2v_wav_backend;
/* path may be NULL (capture only); capture_frames may be 0 (file only). Returns 0 on success. */
int  sa2v_wav_backend_init(sa2v_wav_backend *w, sa2v_audio_backend *be, const char *path, uint32_t capture_frames);
void sa2v_wav_render(sa2v_wav_backend *w, uint32_t frames);
void sa2v_wav_backend_finish(sa2v_wav_backend *w);     /* patches the header, closes the file, frees the capture */

#ifdef __cplusplus
}
#endif
#endif
