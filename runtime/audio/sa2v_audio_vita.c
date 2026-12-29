/* Vita sceAudioOut backend: the software mixer (sa2v_mixer.c) behind one 48 kHz stereo MAIN port.
 * COMPILE-CHECKED ONLY, UNVERIFIED on device.
 *
 * Port: sceAudioOutOpenPort(MAIN, 256-frame grain, 48000 Hz, STEREO). A mixer thread renders one grain (5.33 ms) and hands it to
 * sceAudioOutOutput, which blocks until the port can take it: the hardware clock paces the thread, nothing sleeps.
 * Thread: priority SA2V_AUDIO_PRIO (96, numerically below the 160 default = more urgent than game threads) and CPU core
 * SA2V_AUDIO_CPU. Core choice is a HYPOTHESIS: the translated game thread(s) should not share the mixer's core so a long block of
 * guest code cannot starve the grain; user cores are 0..2, the system also uses some of core 2 (UNVERIFIED), so the default is
 * core 1 and must be settled by a profile run. FZ/DN flags need no handling (no x87 in the mixer; float denormals only slow
 * the NEON-free scalar paths, harmless at these rates).
 * Locking: a lightweight mutex (SceKernelLwMutex: an uncontended lock/unlock is a user-space atomic, no syscall) around every
 * mixer entry (the front end calls from guest threads, the mixer from this thread). It was a kernel mutex (a syscall per
 * lock and unlock, and every voice call takes it at least once); the runtime lock (sa2v_plat_vita.c) is an LwMutex too. */
#ifdef __vita__
#include "sa2v_mixer.h"
#include <psp2/audioout.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/threadmgr/lw_mutex.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef SA2V_AUDIO_PRIO
#define SA2V_AUDIO_PRIO 96
#endif
#ifndef SA2V_AUDIO_CPU
#define SA2V_AUDIO_CPU SCE_KERNEL_CPU_MASK_USER_1
#endif
#define GRAIN 256

static struct {
    SceKernelLwMutexWork mtx;                     /* 8-byte aligned: first member of a static struct */
    sa2v_mixer m; int port; SceUID thr; volatile int run; int16_t buf[2][GRAIN * 2];
    volatile uint32_t grains, max_render_us; volatile uint64_t sum_render_us;     /* render time per 256-frame grain (the mixer cost on the A9) */
} g_vb;
/* Mixer cost on the device: average and worst render time per 5.33 ms grain, microseconds. Read from any thread. */
void sa2v_audio_vita_stats(uint32_t *grains, uint32_t *avg_us, uint32_t *max_us) {
    uint32_t g = g_vb.grains;
    if (grains) *grains = g;
    if (avg_us) *avg_us = g ? (uint32_t)(g_vb.sum_render_us / g) : 0;
    if (max_us) *max_us = g_vb.max_render_us;
}

/* Jitter diagnostics (read unlocked, approximate): total mixer underruns and dropped frames over all streams, and the largest adaptive
 * prefill in ms. Log these next to the frame counter: a rising underrun count = the guest sound thread is not keeping up. */
void sa2v_audio_vita_jitter(uint32_t *underruns, uint32_t *dropped_frames, uint32_t *max_pre_ms) {
    uint32_t u = 0, d = 0, p = 0;
    for (unsigned i = 0; i < SA2V_MIX_STREAMS; i++) { const sa2v_mix_stream *s = &g_vb.m.s[i]; if (!s->used) continue; u += s->underruns; d += (uint32_t)s->dropped; if (s->pre_ms > p) p = s->pre_ms; }
    if (underruns) *underruns = u;
    if (dropped_frames) *dropped_frames = d;
    if (max_pre_ms) *max_pre_ms = p;
}

/* per-stream detail for the AUDIO log line: "i:rate/ch u<underruns> p<pushed> c<consumed>" for each used stream */
int sa2v_audio_vita_streams(char *buf, int cap) {
    int n = 0; buf[0] = 0;
    for (unsigned i = 0; i < SA2V_MIX_STREAMS && n < cap - 48; i++) {
        const sa2v_mix_stream *s = &g_vb.m.s[i]; if (!s->used) continue;
        n += snprintf(buf + n, cap - n, " %u:%u/%u u%u p%llu c%llu", i, s->rate, s->src_ch, s->underruns,
                      (unsigned long long)s->pushed, (unsigned long long)s->consumed);
    }
    return n;
}
int sa2v_audio_vita_thread(void) { return g_vb.thr; }   /* the mixer thread's UID (hang reporter), 0 = not started */
static void v_lock(void *c) { (void)c; sceKernelLockLwMutex(&g_vb.mtx, 1, NULL); }
static void v_unlock(void *c) { (void)c; sceKernelUnlockLwMutex(&g_vb.mtx, 1); }

/* DIAGNOSTIC run.cfg audio_rec=<seconds> (default 0 = off): what the mixer hands to sceAudioOutOutput, as 8 kHz mono s16, in ux0:data/sa2v/audio_rec.pcm.
 * The mixer thread only adds 6 frames to one sample into a ring (8 s); a low priority thread writes it to the card once a second. */
int sa2v_audio_rec;
#define REC_RING 65536u
static struct { int16_t *ring; volatile uint32_t w; uint32_t r; int32_t acc, n; } g_rec;
static void rec_grain(const int16_t *p) {
    uint32_t w = g_rec.w;
    for (unsigned i = 0; i < GRAIN; i++) {
        g_rec.acc += p[2 * i] + p[2 * i + 1];
        if (++g_rec.n == 6) { g_rec.ring[w++ & (REC_RING - 1)] = (int16_t)(g_rec.acc / 12); g_rec.acc = 0; g_rec.n = 0; }
    }
    __atomic_store_n(&g_rec.w, w, __ATOMIC_RELEASE);
}
static int rec_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    const SceUID fd = sceIoOpen("ux0:data/sa2v/audio_rec.pcm", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0) return 0;
    while (g_vb.run && g_rec.r < (uint32_t)sa2v_audio_rec * 8000u) {
        sceKernelDelayThread(1000000);
        const uint32_t w = __atomic_load_n(&g_rec.w, __ATOMIC_ACQUIRE);
        while (g_rec.r != w) {
            const uint32_t o = g_rec.r & (REC_RING - 1); uint32_t n = w - g_rec.r; if (n > REC_RING - o) n = REC_RING - o;
            sceIoWrite(fd, g_rec.ring + o, n * 2u); g_rec.r += n;
        }
    }
    sceIoClose(fd);
    return 0;
}

static int mixer_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    /* Two buffers: sceAudioOutOutput returns once the PREVIOUS buffer is taken and plays the one just passed from memory,
     * so rendering the next grain into the same buffer overwrote samples still playing: a buzz at the grain rate
     * (187.5 Hz) the user heard all the time (2026-10-23). */
    unsigned b = 0;
    while (g_vb.run) {
        uint64_t t0 = sceKernelGetSystemTimeWide();
        sa2v_mixer_render(&g_vb.m, g_vb.buf[b], GRAIN);
        uint32_t dt = (uint32_t)(sceKernelGetSystemTimeWide() - t0);
        g_vb.sum_render_us += dt; g_vb.grains++; if (dt > g_vb.max_render_us) g_vb.max_render_us = dt;
        if (g_rec.ring) rec_grain(g_vb.buf[b]);
        sceAudioOutOutput(g_vb.port, g_vb.buf[b]);
        b ^= 1u;
    }
    return 0;
}
static int vb_open(void *ctx, uint32_t rate, uint32_t channels) {
    (void)ctx;
    if (rate != 48000 || channels != 2) return -1;
    memset(&g_vb, 0, sizeof g_vb);
    g_vb.port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, 48000, SCE_AUDIO_OUT_MODE_STEREO);
    if (g_vb.port < 0) return -1;
    if (sceKernelCreateLwMutex(&g_vb.mtx, "sa2v_mix", 0, 0, NULL) < 0) { sceAudioOutReleasePort(g_vb.port); return -1; }
    sa2v_mixer_init(&g_vb.m, 48000);
    /* Jitter buffer: the guest sound thread is slow and irregular on the A9 (CRI queues only three 512-frame buffers = 32 ms), so data
     * reaches the mixer in bursts. A host replay of real push logs through this mixer (build/audio-debug/sim.c) gave 80-220 underruns
     * per 30 s at 20 ms prefill and ~15 with 60 ms growing to 200 ms; the ring must hold the maximum prefill plus a burst. */
    g_vb.m.prefill_ms = 60; g_vb.m.prefill_max_ms = 200; g_vb.m.ring_ms = 500;
    g_vb.m.lock = v_lock; g_vb.m.unlock = v_unlock;
    g_vb.run = 1;
    if (sa2v_audio_rec > 0 && !g_rec.ring) {
        int16_t *ring = malloc(REC_RING * 2u);
        const SceUID t = ring ? sceKernelCreateThread("sa2v_audrec", rec_thread, 190, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_1, NULL) : -1;
        if (t >= 0) { g_rec.ring = ring; sceKernelStartThread(t, 0, NULL); } else free(ring);
    }
    g_vb.thr = sceKernelCreateThread("sa2v_audio", mixer_thread, SA2V_AUDIO_PRIO, 0x4000, 0, SA2V_AUDIO_CPU, NULL);
    if (g_vb.thr < 0 || sceKernelStartThread(g_vb.thr, 0, NULL) < 0) {
        g_vb.run = 0; sceKernelDeleteLwMutex(&g_vb.mtx); sceAudioOutReleasePort(g_vb.port); return -1;
    }
    return 0;
}
static void vb_close(void *ctx) {
    (void)ctx;
    g_vb.run = 0;
    sceKernelWaitThreadEnd(g_vb.thr, NULL, NULL);
    sceKernelDeleteThread(g_vb.thr);
    sceAudioOutReleasePort(g_vb.port);
    sa2v_mixer_destroy(&g_vb.m);
    sceKernelDeleteLwMutex(&g_vb.mtx);
}
/* Process exit (poc main.c finish, work/exit-hang/RESULT.md): stop the mixer thread and release the port, waiting at most
 * timeout_us for the thread (its last sceAudioOutOutput returns within one 5.3 ms grain). The mixer state and its lock stay:
 * a guest thread that still pushes samples only fills the ring. Returns 0 = stopped and port released, 1 = the thread did
 * not end in time (port kept: never released under a pending output), -1 = never opened. */
int sa2v_audio_vita_stop(uint32_t timeout_us) {
    if (g_vb.thr <= 0) return -1;
    g_vb.run = 0;
    SceUInt to = (SceUInt)timeout_us;
    if (sceKernelWaitThreadEnd(g_vb.thr, NULL, &to) < 0) return 1;
    sceAudioOutReleasePort(g_vb.port);
    g_vb.thr = 0;
    return 0;
}
/* One-shot PCM voice for native effects (Chaos Emerald radar chimes, Chaos Snap, Homing Reticle, UI stamp):
 * dedicated native mixer slot (SA2V_MIX_NATIVE_ID + 1 = 0x181, never collides with any game voice).
 * Ring chunk size (os_ring_safe) is sized to 3/4 of the stream's actual power-of-two ring (6144 at 16 kHz, 24576 at 44.1/48 kHz)
 * so 16 kHz chimes never overflow the 8192-frame ring and chop off their opening attack! */
#define SA2V_ONESHOT_ID (SA2V_MIX_NATIVE_ID + 1u)
#define SA2V_ONESHOT_SLOT (SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES + 1u)
static uint64_t os_end_us, os_start_us;
static const int16_t *os_pcm; static uint32_t os_total, os_pushed, os_rate, os_ring_safe;
#define OS_CHUNK 2048u
static void os_push(uint32_t n) {
    sa2v_audio_backend be; sa2v_audio_backend_vita(&be); const sa2v_audio_fmt f = { 1, 1, 2, 16, os_rate };
    be.stream_data(be.ctx, SA2V_ONESHOT_ID, &f, (const uint8_t *)(os_pcm + os_pushed), n * 2u); os_pushed += n;
}
int sa2v_audio_vita_oneshot(const int16_t *pcm, uint32_t frames, uint32_t rate, float vol) {
    if (g_vb.thr <= 0 || !pcm || !frames || !rate) return 0;
    sa2v_audio_backend be; sa2v_audio_backend_vita(&be);
    const sa2v_audio_fmt f = { 1, 1, 2, 16, rate };
    be.stream_open(be.ctx, SA2V_ONESHOT_ID, &f);
    if (!g_vb.m.s[SA2V_ONESHOT_SLOT].used) return 0;
    const uint32_t rcap = g_vb.m.s[SA2V_ONESHOT_SLOT].mask + 1u;
    os_ring_safe = (rcap * 3u) / 4u;
    if (os_ring_safe < 256u) os_ring_safe = 256u;
    be.stream_set(be.ctx, SA2V_ONESHOT_ID, vol, 0.0f, 1.0f);
    be.stream_play(be.ctx, SA2V_ONESHOT_ID, 1);
    os_pcm = pcm; os_total = frames; os_rate = rate; os_pushed = 0; os_start_us = sceKernelGetSystemTimeWide();
    os_push(frames < os_ring_safe ? frames : os_ring_safe);
    os_end_us = os_start_us + (uint64_t)frames * 1000000ull / rate + 150000ull;
    return 1;
}
void sa2v_audio_vita_oneshot_poll(void) {
    if (!os_end_us) return;
    const uint64_t now = sceKernelGetSystemTimeWide();
    if (os_pushed < os_total) {   /* top the ring up: the played frames are estimated pessimistically (the mixer's 60 ms prefill is not counted) */
        const uint64_t el = now > os_start_us + 60000ull ? now - os_start_us - 60000ull : 0;
        const uint64_t played = el * os_rate / 1000000ull;
        const uint32_t safe = os_ring_safe ? os_ring_safe : 6144u;
        while (os_pushed < os_total && os_pushed + OS_CHUNK <= played + safe) { uint32_t n = os_total - os_pushed; if (n > OS_CHUNK) n = OS_CHUNK; os_push(n); }
    }
    if (now < os_end_us) return;
    sa2v_audio_backend be; sa2v_audio_backend_vita(&be);
    be.stream_close(be.ctx, SA2V_ONESHOT_ID);
    os_end_us = 0; os_pcm = NULL;
}
/* Cuts the one-shot now (the Boss Select Super toggle, 2026-12-04: a re-toggle stops the old sound before the new one starts). No-op when idle. */
void sa2v_audio_vita_oneshot_stop(void) {
    if (!os_end_us) return;
    sa2v_audio_backend be; sa2v_audio_backend_vita(&be);
    be.stream_close(be.ctx, SA2V_ONESHOT_ID);
    os_end_us = 0; os_pcm = NULL;
}
/* PT5c: one seamless LOOPING voice for native effects (the Chaos Emerald hum near an unpicked emerald): its own mixer stream (SA2V_MIX_NATIVE_ID, never a game voice and
 * never the one-shot's, so a radar chime does not cut it). _start opens it at volume 0 (the mixer snaps to that, then ramps every later change across a 256-frame block:
 * no click), _tick sets the volume and keeps SA2V_LOOP_QUEUE_MS of the clip queued from the stream's own counters (sa2v_mixer_loop_feed, wrapping the clip with no gap),
 * _stop closes it (the caller fades to 0 first). The caller's PCM must stay valid while the voice is open. Mono 16 bit only. */
#define SA2V_LOOP_ID SA2V_MIX_NATIVE_ID
#define SA2V_LOOP_QUEUE_MS 300u    /* covers a 300 ms game-thread stall; the ring is 500 ms (32768 frames at 44.1 kHz) */
static const int16_t *lp_pcm; static uint32_t lp_frames, lp_pos, lp_rate; static int lp_on;
static void lp_feed(void) { sa2v_mixer_loop_feed(&g_vb.m, SA2V_LOOP_ID, lp_pcm, lp_frames, &lp_pos, lp_rate * SA2V_LOOP_QUEUE_MS / 1000u); }
int sa2v_audio_vita_loop_start(const int16_t *pcm, uint32_t frames, uint32_t rate) {
    if (g_vb.thr <= 0 || !pcm || frames < 2u || !rate) return 0;
    if (lp_on) return 1;
    sa2v_audio_backend be; sa2v_audio_backend_vita(&be);
    const sa2v_audio_fmt f = { 1, 1, 2, 16, rate };
    be.stream_open(be.ctx, SA2V_LOOP_ID, &f);
    if (!g_vb.m.s[SA2V_DS_MAX_BUFFERS + SA2V_XA_MAX_VOICES].used) return 0;
    be.stream_set(be.ctx, SA2V_LOOP_ID, 0.0f, 0.0f, 1.0f);
    be.stream_play(be.ctx, SA2V_LOOP_ID, 1);
    lp_pcm = pcm; lp_frames = frames; lp_rate = rate; lp_pos = 0; lp_on = 1;
    lp_feed();
    return 1;
}
void sa2v_audio_vita_loop_tick(float vol) {
    if (!lp_on) return;
    sa2v_audio_backend be; sa2v_audio_backend_vita(&be);
    be.stream_set(be.ctx, SA2V_LOOP_ID, vol, 0.0f, 1.0f);
    lp_feed();
}
void sa2v_audio_vita_loop_stop(void) {
    if (!lp_on) return;
    sa2v_audio_backend be; sa2v_audio_backend_vita(&be);
    be.stream_close(be.ctx, SA2V_LOOP_ID);
    lp_on = 0; lp_pcm = NULL;
}
void sa2v_audio_backend_vita(sa2v_audio_backend *be) {
    sa2v_audio_backend mb;
    sa2v_mixer_backend(&g_vb.m, &mb);             /* callbacks bound to the static mixer; open/close are ours */
    *be = mb;
    be->name = "sceAudioOut + mixer"; be->ctx = &g_vb.m;
    be->open = vb_open; be->close = vb_close;
}
#endif
