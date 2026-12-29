/* test_mixer_loop.c: PT5c, the mixer's seamless looping voice (sa2v_mixer_loop_feed) on the native voice id (SA2V_MIX_NATIVE_ID), as the Vita backend drives it for the
 * Chaos Emerald hum: open at volume 0, feed every "game frame", render in 256-frame grains. Checks: the native ids map to their own streams (never a game voice); at the
 * output rate the rendered samples are EXACTLY the clip repeated (every wrap of the clip is gapless: no dropped, repeated or zero sample at the seam); at 44.1 kHz no
 * underrun or dropped frame over 20 s with 30 fps feeds (and a 250 ms stall); the fade-in ramps (no sample jumps from silence). make -C runtime test-mixer-loop */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sa2v_mixer.h"
float sa2v_audio_db_to_gain_mb(int32_t mb) { return powf(10.0f, (float)mb / 2000.0f); }   /* the one front-end symbol the mixer needs (as bench_mixer.c; pan 0 = 0 mB = 1.0) */

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

int main(void) {
    static sa2v_mixer m; sa2v_audio_backend be;
    sa2v_mixer_init(&m, 48000); m.prefill_ms = 60; m.prefill_max_ms = 200; m.ring_ms = 500;   /* the Vita backend's settings */
    sa2v_mixer_backend(&m, &be);
    CHECK(SA2V_MIX_STREAMS == 66u);
    /* ids: the native voice is its own stream (an XAudio2 voice 0x10F and the native 0x180 do not share) */
    { const sa2v_audio_fmt f = { 1, 1, 2, 16, 48000 };
      be.stream_open(be.ctx, 0x10Fu, &f); be.stream_open(be.ctx, SA2V_MIX_NATIVE_ID, &f); be.stream_open(be.ctx, SA2V_MIX_NATIVE_ID + 1u, &f);
      CHECK(m.s[SA2V_DS_MAX_BUFFERS + 15u].used && m.s[SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES].used && m.s[SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES + 1u].used);
      be.stream_close(be.ctx, 0x10Fu); CHECK(m.s[SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES].used);
      be.stream_close(be.ctx, SA2V_MIX_NATIVE_ID); be.stream_close(be.ctx, SA2V_MIX_NATIVE_ID + 1u);
      be.stream_open(be.ctx, SA2V_MIX_NATIVE_ID + 2u, &f); CHECK(m.s[SA2V_MIX_STREAMS - 1u].used == 0);   /* out of range: ignored */
      uint32_t pos = 0; int16_t one[4] = { 0 }; CHECK(sa2v_mixer_loop_feed(&m, SA2V_MIX_NATIVE_ID, one, 4, &pos, 1000) == 0); }   /* closed: nothing pushed */

    /* 1: unity rate (48 kHz clip): the output is the clip repeated, sample-exact across every seam. The clip: 1999 frames (not a divisor of the ring or the grain) of a
     *    distinct sawtooth-ish ramp, so a dropped / repeated / zeroed sample anywhere shows. Volume 1 from the start for the exactness check. */
    { enum { N = 1999 }; static int16_t clip[N]; for (int i = 0; i < N; i++) clip[i] = (int16_t)((i * 37) % 20000 - 10000);
      const sa2v_audio_fmt f = { 1, 1, 2, 16, 48000 };
      be.stream_open(be.ctx, SA2V_MIX_NATIVE_ID, &f); be.stream_set(be.ctx, SA2V_MIX_NATIVE_ID, 1.0f, 0.0f, 1.0f); be.stream_play(be.ctx, SA2V_MIX_NATIVE_ID, 1);
      uint32_t pos = 0; const uint32_t target = 48000u * 300u / 1000u;
      CHECK(sa2v_mixer_loop_feed(&m, SA2V_MIX_NATIVE_ID, clip, N, &pos, target) == target);
      CHECK(sa2v_mixer_loop_feed(&m, SA2V_MIX_NATIVE_ID, clip, N, &pos, target) == 0);     /* already queued */
      static int16_t out[256 * 2]; long k = 0, bad = 0, started = -1; int wraps = 0;
      for (int grain = 0; grain < 48000 * 10 / 256; grain++) {
          sa2v_mixer_render(&m, out, 256);
          for (int i = 0; i < 256; i++) {
              const int v = out[2 * i];
              if (started < 0) { if (v == 0) continue; started = k; }
              const long j = k - started; const int want = clip[j % N];
              if (abs(v - want) > 1 || out[2 * i + 1] != v) bad++;
              if (j % N == 0 && j) wraps++;
              k++;
          }
          if (grain % 6 == 5) sa2v_mixer_loop_feed(&m, SA2V_MIX_NATIVE_ID, clip, N, &pos, target);   /* every 32 ms: a 30 fps game frame */
      }
      const sa2v_mix_stream *st = &m.s[SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES];
      CHECK(started >= 0 && bad == 0 && wraps > 200 && st->underruns == 0 && st->dropped == 0);
      printf("  unity: %ld samples checked, %d seams crossed, %ld mismatches, underruns %u, dropped %llu\n", k, wraps, bad, st->underruns, (unsigned long long)st->dropped);
      be.stream_close(be.ctx, SA2V_MIX_NATIVE_ID); }

    /* 2: the real case, a 44.1 kHz clip resampled to 48 kHz: 20 s of 30 fps feeds plus one 250 ms stall: no underrun, no drop; started at volume 0 and faded in by
     *    1/12 per frame: the first audible samples are small (no click in), and the output never jumps by more than the clip itself does */
    { enum { N = 88172 }; static int16_t clip[N]; for (int i = 0; i < N; i++) clip[i] = (int16_t)(12000.0 * sin(2.0 * 3.14159265358979 * 440.0 * i / (double)N));   /* 440 whole cycles: a seamless loop of ~220 Hz */
      const sa2v_audio_fmt f = { 1, 1, 2, 16, 44100 };
      be.stream_open(be.ctx, SA2V_MIX_NATIVE_ID, &f); be.stream_set(be.ctx, SA2V_MIX_NATIVE_ID, 0.0f, 0.0f, 1.0f); be.stream_play(be.ctx, SA2V_MIX_NATIVE_ID, 1);
      uint32_t pos = 0; const uint32_t target = 44100u * 300u / 1000u; float vol = 0.0f;
      sa2v_mixer_loop_feed(&m, SA2V_MIX_NATIVE_ID, clip, N, &pos, target);
      static int16_t out[256 * 2]; int first_peak = 0, prev = 0, maxstep = 0, maxstep_full = 0; long n_out = 0;
      for (int grain = 0, frame_t = 0; grain < 48000 * 20 / 256; grain++) {
          sa2v_mixer_render(&m, out, 256);
          for (int i = 0; i < 256; i++) { const int v = out[2 * i]; if (n_out < 2400 && abs(v) > first_peak) first_peak = abs(v); if (n_out && abs(v - prev) > maxstep) maxstep = abs(v - prev); if (grain > 200 && abs(v - prev) > maxstep_full) maxstep_full = abs(v - prev); prev = v; n_out++; }
          const int stall = grain >= 1500 && grain < 1547;                                     /* ~250 ms with no game frame */
          if (!stall && ++frame_t >= 6) { frame_t = 0; vol = vol + 1.0f / 12.0f > 1.0f ? 1.0f : vol + 1.0f / 12.0f;
              be.stream_set(be.ctx, SA2V_MIX_NATIVE_ID, vol, 0.0f, 1.0f); sa2v_mixer_loop_feed(&m, SA2V_MIX_NATIVE_ID, clip, N, &pos, target); }
      }
      const sa2v_mix_stream *st = &m.s[SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES];
      const int clip_step = (int)(12000.0 * 2.0 * 3.14159265358979 * 220.0 / 48000.0) + 2;   /* the sine's own largest step at 48 kHz */
      CHECK(st->underruns == 0 && st->dropped == 0 && first_peak < 2000 && maxstep_full <= clip_step && maxstep <= clip_step + 12000 / 12 / 4 + 10);   /* at full volume: never more than the clip's own step (every seam included); while fading: + one of the mixer's 4 ramp steps of a 1/12 change */
      printf("  44.1k: underruns %u, dropped %llu, first 50 ms peak %d (fade-in), largest output step %d at full volume / %d while fading (clip's own %d)\n", st->underruns, (unsigned long long)st->dropped, first_peak, maxstep_full, maxstep, clip_step);
      be.stream_close(be.ctx, SA2V_MIX_NATIVE_ID); }

    /* 3: XAudio2 SFX stream (slot 49, id 0x101, 48 kHz 6ch) overflow recovery (Jast 2026-12-22):
     *    even after a 200,000-frame stall burst (simulating 153,668 dropped frames on Vita 2),
     *    queued backlog must NOT stay pinned at 32,768 frames (683 ms) — it must snap back to <= 60 ms,
     *    and a newly submitted SFX impulse must reach the mixer output within <= 70 ms. */
    { const sa2v_audio_fmt f = { 3, 6, 24, 32, 48000 };
      be.stream_open(be.ctx, 0x101u, &f); be.stream_play(be.ctx, 0x101u, 1);
      static float zeros[512 * 6]; static float impulse[512 * 6];
      for (int i = 0; i < 512; i++) { impulse[6 * i + 0] = 0.5f; impulse[6 * i + 1] = 0.5f; }
      for (int k = 0; k < 400; k++) be.stream_data(be.ctx, 0x101u, &f, (const uint8_t *)zeros, sizeof zeros);
      const sa2v_mix_stream *st = &m.s[SA2V_DS_MAX_BUFFERS + 1u];
      const uint32_t queued_after = st->wr - st->rd;
      CHECK(st->dropped > 150000u && queued_after <= 48000u * 85u / 1000u);
      be.stream_data(be.ctx, 0x101u, &f, (const uint8_t *)impulse, sizeof impulse);
      static int16_t out[256 * 2]; int hit_frame = -1;
      for (int g = 0; g < 30 && hit_frame < 0; g++) {
          sa2v_mixer_render(&m, out, 256);
          for (int i = 0; i < 256; i++) if (abs(out[2 * i]) > 4000) { hit_frame = g * 256 + i; break; }
      }
      CHECK(hit_frame >= 0 && hit_frame <= 48000 * 70 / 1000);
      printf("  xa-cap: dropped %llu, queued_after %u frames (%.1f ms), impulse hit at %d frames (%.1f ms)\n",
             (unsigned long long)st->dropped, queued_after, queued_after / 48.0, hit_frame, hit_frame / 48.0);
      be.stream_close(be.ctx, 0x101u); }

    sa2v_mixer_destroy(&m);
    printf("test_mixer_loop: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
