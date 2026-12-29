/* sa2v_aud2_trace.c: audio redesign validation trace (Helper 4; diagnostic builds only: Vita cmake -DSA2V_AUD2_TRACE=ON,
 * host tools/audio/build_host.sh; never in production). One log answers the milestone metrics of docs/AUDIO_REDESIGN.md:
 *   - render: wall time around the CRI render callback 0x77F260 on the audio thread (= the CriSrObjMaster A/B hold);
 *     wall time, not SceKernelThreadInfo.runClocks deltas (those only advance at context switches, PERFORMANCE.md 06:40)
 *   - voices: per-voice render calls 0x8494D0 inside the render (~18 per block on City Escape; HYPOTHESIS = active voices)
 *   - effects-stream underruns: Vita mixer stream 49 (= XAudio2 voice 1, the CRI effects stream), "u" counter of
 *     sa2v_audio_vita_streams, read once per second on the main thread (host: n/a, the harness is unpaced)
 *   - effect-onset latency: wall time from main's voice start (0x83CC00 entry, which runs the 0x83C6C0 limit/steal check;
 *     or the shim's sa2v_aud2_post of fn 0x83CC00 / 0x83C6C0) to the end of the first render that contains the voice;
 *     the block is submitted (SubmitSourceBuffer in 0x7845C0) right after that render returns. "Contains" = the voice
 *     was created (start returned, or the posted command drained: done_seq >= seq) and a server pass 0x8355B0 (which
 *     links scheduled voices into the graph: 0x839DA0, mixsnap/RESULT.md) completed before that render ended. Both A/B
 *     paths are measured by the same definition (HYPOTHESIS: voices scheduled later against the render clock count late)
 *   - main's CRI lock wait: wall time of every 0x8332A0 / 0x833280 call made off the audio thread, per frame (frame =
 *     sa2v_aud2_trace_frame() calls from main.c's Present hook; without them, per server tick)
 * Output: per-second "AUD2T sec" lines (Vita: sa2v_aud2_trace_tick from main.c's 1 s TICK block; host: stderr) and
 * "AUD2T sum" shutdown lines (sa2v_aud2_trace_dump). Host only: SA2V_AUD2_CAP=file writes the capture (tools/audio/
 * aud2cap.py compares two): per block RMS/peak of the 6 channels, voice start/stop events with block indices, onsets;
 * SA2V_AUD2_RAW=file (+ SA2V_AUD2_RAW_MB, default 64) also writes the rendered blocks as float32 interleaved 6-ch.
 * Cost (Vita): 2 clock reads per render, 2 per lock call (as LOCKPROF), 2 per voice start/stop/server, a counter per
 * voice render; a spinlock around the shared tables. Assumes snd_split=1 (one callback call per block).
 * Interception: Vita ld --wrap (A2T_W_<fn> defines which, = the CMake list); host: the lifted object copies with the
 * symbol renamed sub_ -> a2t_ (same length) and this file defining sub_<fn> (A2T_W_<fn> from build_host.sh).
 * Other code may call the sa2v_aud2_trace_* entry points directly (a shim that owns a wrap of the same function). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_plat.h"
#include "sa2v_aud2.h"
#if defined(__arm__)
#  include "offsets_vita.h"
#  define A_ESP VITA_ESP
#  define A_EAX VITA_EAX
#  define A_ECX VITA_ECX
#else
#  include "offsets_host.h"
#  define A_ESP HOST_ESP
#  define A_EAX HOST_EAX
#  define A_ECX HOST_ECX
#endif

typedef void *(*lifted_fn)(void *, uint32_t, void *);
typedef uint32_t __attribute__((may_alias, aligned(1))) a2u32;
static inline uint32_t gr32(const void *g, uint32_t a) { return *(const a2u32 *)((const uint8_t *)g + a); }
static inline uint32_t sreg(const void *s, int off) { return *(const a2u32 *)((const uint8_t *)s + off); }

/* weak: present only when the aud2 channel / the Vita backend / the native loop are linked */
uint32_t sa2v_aud2_done_seq(void) __attribute__((weak));
uint32_t sa2v_aud2_last_seq(void) __attribute__((weak));
uint32_t sa2v_aud2_pending(void) __attribute__((weak));
int sa2v_audio_vita_streams(char *buf, int cap) __attribute__((weak));
extern int sa2v_audio_native __attribute__((weak));
static int mode(void) { return &sa2v_audio_native ? sa2v_audio_native : -1; }

static volatile int a2_lk;
static inline void lk(void) { while (__atomic_exchange_n(&a2_lk, 1, __ATOMIC_ACQUIRE)) { } }
static inline void ul(void) { __atomic_store_n(&a2_lk, 0, __ATOMIC_RELEASE); }
static inline uint64_t now(void) { return sa2v_plat_mono_us(); }

/* ---------------------------------------------------------------------------------------------- histograms */
#define HB 1000u                                       /* bins */
typedef struct { uint32_t bin_us, n, max; uint64_t sum; uint32_t b[HB]; } hist;
static void h_add(hist *h, uint32_t v) {
    uint32_t i = v / h->bin_us; if (i >= HB) i = HB - 1;
    h->b[i]++; h->n++; h->sum += v; if (v > h->max) h->max = v;
}
static double h_pct(const hist *h, double q) {        /* upper edge of the bin holding the q quantile, ms */
    if (!h->n) return 0.0;
    uint32_t want = (uint32_t)(q * h->n + 0.999999), c = 0;
    if (want < 1) want = 1;
    for (uint32_t i = 0; i < HB; i++) { c += h->b[i]; if (c >= want) return (i + 1) * h->bin_us / 1000.0; }
    return h->max / 1000.0;
}
static double h_avg(const hist *h) { return h->n ? h->sum / 1000.0 / h->n : 0.0; }
static hist H_render = { .bin_us = 50 }, H_onset = { .bin_us = 250 }, H_fwait = { .bin_us = 100 }, H_voices = { .bin_us = 1 }, H_chk = { .bin_us = 100 };

/* ---------------------------------------------------------------------------------------------- state */
static const void *audio_state;                       /* register file of the audio thread (first 0x77F260 caller) */
static volatile int in_render;
static uint32_t blk;                                  /* blocks rendered (index of the next block) */
static uint32_t blk_voices;
static uint64_t t_first, t_last_end;
/* per-second accumulators (reset by the per-second line) */
static struct { uint32_t blocks, rmax, vmax, onsets, omax, frames, fmax, f2, f5, lock_calls; uint64_t rsum, vsum, osum, lockw; } S;
/* totals */
static struct { uint64_t lockw, lockw_audio, rsum; uint32_t lock_calls, lock_calls_audio, starts, starts_post, replays,
                stops, stops_post, servers, servers_post, lost, onsets, frames, frames_waited, ur49, chk_calls, posts, post_waits;
                uint32_t fn_calls[2]; uint64_t fn_us[2], post_us, post_wait_us; uint32_t post_wait_max; } T;
static uint64_t frame_acc;                            /* lock wait in the current frame (main) */
static int have_frame_calls;
static uint32_t ur49_base = 0xFFFFFFFFu, ur49_last;

#define NPEND 128
enum { P_FREE, P_POSTED, P_CREATED, P_LIVE };
static struct pend { uint8_t st, post; uint32_t fn, a0, a1, seq, srv_seq, sl, sd; uint64_t t0, tl; } P[NPEND];
/* sound identity, stable across runs (the a0 pointer is not): the start parameter block's waveform length [a0+10h]
 * and data pointer [a0+14h] (host probe 2026-10-28: +1Ch = 22050.0f rate; HYPOTHESIS that +10h/+14h name the wave) */
static const void *g_mem;
static void snd_id(uint32_t a0, uint32_t *len, uint32_t *dat) {
    *len = *dat = 0;
    if (g_mem && a0 >= 0x10000u && a0 < 0x0FFFFF00u) { *len = gr32(g_mem, a0 + 0x10); *dat = gr32(g_mem, a0 + 0x14); }
}

/* ---------------------------------------------------------------------------------------------- host capture */
#if !defined(__arm__)
#include <pthread.h>
static FILE *cap, *raw; static long raw_left; static int cap_init;
static pthread_mutex_t cap_mx = PTHREAD_MUTEX_INITIALIZER;
static uint64_t t_sec_host;
static void cap_open(void) {
    if (cap_init) return; cap_init = 1;
    const char *e = getenv("SA2V_AUD2_CAP");
    if (e && (cap = fopen(e, "w"))) {
        setvbuf(cap, NULL, _IOFBF, 1 << 16);
        fprintf(cap, "H a2cap 1 audio_native=%d\n# B blk t_us frames render_us voices rms0..rms5 peak | S blk t_us thr fn ecx a0 a1 wavelen/wavedata path | X blk t_us thr fn ecx a0 path | L blk lat_us fn a0 a1 wavelen/wavedata path | V blk t_us server thr\n", mode());
    }
    if ((e = getenv("SA2V_AUD2_RAW")) && (raw = fopen(e, "wb"))) raw_left = (getenv("SA2V_AUD2_RAW_MB") ? atol(getenv("SA2V_AUD2_RAW_MB")) : 64) << 20;
}
/* host A/B: SA2V_AUDIO_NATIVE=N sets run.cfg's audio_native for the harness (no run.cfg on the host) */
__attribute__((constructor)) static void a2t_host_init(void) {
    const char *e = getenv("SA2V_AUDIO_NATIVE");
    if (e && &sa2v_audio_native) sa2v_audio_native = atoi(e);
}
#define CAP(...) do { cap_open(); if (cap) { pthread_mutex_lock(&cap_mx); fprintf(cap, __VA_ARGS__); pthread_mutex_unlock(&cap_mx); } } while (0)
static const char *thr(const void *s) { return s == audio_state ? "a" : "m"; }
#else
#define CAP(...) ((void)0)
#endif

/* ---------------------------------------------------------------------------------------------- events (any thread) */
static void p_drop_old_locked(uint64_t t) {
    for (int i = 0; i < NPEND; i++) if (P[i].st != P_FREE && t - P[i].t0 > 2000000u) { P[i].st = P_FREE; T.lost++; }
}
static int p_add_locked(uint32_t fn, uint32_t a0, uint32_t a1, uint32_t seq, int post, uint64_t t) {
    for (int i = 0; i < NPEND; i++) if (P[i].st == P_FREE) {
        P[i].st = P_POSTED; P[i].post = (uint8_t)post;    /* direct: POSTED until the call returns */
        P[i].fn = fn; P[i].a0 = a0; P[i].a1 = a1; P[i].seq = seq; P[i].srv_seq = 0; P[i].t0 = t; P[i].tl = 0;
        snd_id(a0, &P[i].sl, &P[i].sd);
        return i;
    }
    p_drop_old_locked(t); T.lost++;
    return -1;
}
/* voice start requested by main: direct call (post = 0; returns a slot for sa2v_aud2_trace_start_done) or a posted
 * command (post = 1, seq = its sequence number; created once the drain has executed it) */
int sa2v_aud2_trace_start(uint32_t fn, uint32_t ecx, uint32_t a0, uint32_t a1, int post, uint32_t seq) {
    const uint64_t t = now();
    lk(); const int i = p_add_locked(fn, a0, a1, seq, post, t); if (post) T.starts_post++; else T.starts++; ul();
#if !defined(__arm__)
    { uint32_t l, d; snd_id(a0, &l, &d); CAP("S %u %llu m %x %x %x %x %x/%x %c\n", blk, (unsigned long long)t, fn, ecx, a0, a1, l, d, post ? 'p' : 'c'); }
#endif
    (void)ecx;
    return i;
}
void sa2v_aud2_trace_start_done(int slot) {           /* the direct start returned: the voice exists (not yet linked) */
    if (slot < 0 || slot >= NPEND) return;
    lk(); if (P[slot].st == P_POSTED && !P[slot].post) P[slot].st = P_CREATED; ul();
}
void sa2v_aud2_trace_server_done(int posted, uint32_t seq) {   /* a server pass completed (posted = 1: was posted as seq) */
    lk();
    if (posted) { T.servers_post++; for (int i = 0; i < NPEND; i++) if ((P[i].st == P_POSTED || P[i].st == P_CREATED) && !P[i].srv_seq) P[i].srv_seq = seq; }
    else { const uint64_t t = now(); T.servers++; for (int i = 0; i < NPEND; i++) if (P[i].st == P_CREATED) { P[i].st = P_LIVE; P[i].tl = t; } }
    ul();
}
void sa2v_aud2_trace_stop(uint32_t fn, uint32_t ecx, uint32_t a0, int post, const void *state) {
    lk(); if (post) T.stops_post++; else T.stops++; ul();
#if !defined(__arm__)
    CAP("X %u %llu %s %x %x %x %c\n", blk, (unsigned long long)now(), post ? "m" : thr(state), fn, ecx, a0, post ? 'p' : 'c');
#endif
    (void)fn; (void)ecx; (void)a0; (void)state;
}
/* main thread, once per drawn frame (Vita main.c Present hook) */
void sa2v_aud2_trace_frame(void) {
    have_frame_calls = 1;
    lk();
    const uint32_t w = (uint32_t)frame_acc; frame_acc = 0;
    h_add(&H_fwait, w); T.frames++; if (w) T.frames_waited++;
    S.frames++; if (w > S.fmax) S.fmax = w; if (w > 2000) S.f2++; if (w > 5000) S.f5++;
    ul();
}
/* the render (audio thread): begin / end with the 6 channel pointers (guest) and the frames rendered */
void sa2v_aud2_trace_render_begin(const void *state) {
    if (!audio_state) audio_state = state;
    blk_voices = 0; in_render = 1;
}
void sa2v_aud2_trace_voice(void) { if (in_render) blk_voices++; }
static void sec_line(char *b, int cap, uint64_t t);
void sa2v_aud2_trace_dump(void (*sink)(const char *));
#if !defined(__arm__)
static void host_sink(const char *l) { fprintf(stderr, "%s\n", l); }
#endif
void sa2v_aud2_trace_render_end(const void *memory, uint32_t ptrtab, uint32_t frames, uint64_t t_b) {
    const uint64_t t = now();
    in_render = 0;
    const uint32_t dt = (uint32_t)(t - t_b);
    const uint32_t ds = sa2v_aud2_done_seq ? sa2v_aud2_done_seq() : 0;
    uint32_t lat[16]; int nl = 0; struct pend hit[16];
    lk();
    if (!t_first) t_first = t_b;
    t_last_end = t;
    h_add(&H_render, dt); h_add(&H_voices, blk_voices); T.rsum += dt;
    S.blocks++; S.rsum += dt; if (dt > S.rmax) S.rmax = dt; S.vsum += blk_voices; if (blk_voices > S.vmax) S.vmax = blk_voices;
    for (int i = 0; i < NPEND; i++) {
        struct pend *p = &P[i];
        if (p->st == P_FREE) continue;
        if (p->st == P_POSTED && p->post && ds && ds >= p->seq) p->st = P_CREATED;
        if (p->st == P_CREATED && p->srv_seq && ds >= p->srv_seq) { p->st = P_LIVE; p->tl = t; }
        if (p->st == P_LIVE) {
            const uint32_t l = (uint32_t)(t - p->t0);
            h_add(&H_onset, l); T.onsets++; S.onsets++; S.osum += l; if (l > S.omax) S.omax = l;
            if (nl < 16) { lat[nl] = l; hit[nl] = *p; nl++; }
            p->st = P_FREE;
        } else if (t - p->t0 > 2000000u) { p->st = P_FREE; T.lost++; }
    }
    ul();
#if !defined(__arm__)
    cap_open();
    if (cap || raw) {
        float rms[6] = {0}; float peak = 0.0f;
        const uint32_t n = frames <= 0x200u ? frames : 0x200u;
        float buf[6 * 0x200];
        for (int k = 0; k < 6; k++) {
            const uint32_t p = gr32(memory, ptrtab + 4u * k);
            double acc = 0.0;
            for (uint32_t j = 0; j < n; j++) {
                float v; memcpy(&v, (const uint8_t *)memory + p + 4u * j, 4);
                if (v != v) v = 0.0f;
                buf[6 * j + k] = v; acc += (double)v * v; const float a = v < 0 ? -v : v; if (a > peak) peak = a;
            }
            rms[k] = n ? (float)__builtin_sqrt(acc / n) : 0.0f;
        }
        CAP("B %u %llu %u %u %u %.6g %.6g %.6g %.6g %.6g %.6g %.6g\n", blk, (unsigned long long)t, n, dt, blk_voices,
            rms[0], rms[1], rms[2], rms[3], rms[4], rms[5], peak);
        for (int i = 0; i < nl; i++) CAP("L %u %u %x %x %x %x/%x %c\n", blk, lat[i], hit[i].fn, hit[i].a0, hit[i].a1, hit[i].sl, hit[i].sd, hit[i].post ? 'p' : 'c');
        if (raw && raw_left > 0) { const size_t by = 24u * n; fwrite(buf, 1, by, raw); raw_left -= (long)by; }
    }
    if (!t_sec_host) t_sec_host = t;
    if (t - t_sec_host >= 1000000u) {
        static unsigned nsec;
        char b[400]; sec_line(b, sizeof b, t); fprintf(stderr, "%s\n", b); t_sec_host = t;
        if (++nsec % 10u == 0) sa2v_aud2_trace_dump(host_sink);   /* the harness ends with _exit: cumulative sums every 10 s */
        if (cap) { pthread_mutex_lock(&cap_mx); fflush(cap); pthread_mutex_unlock(&cap_mx); }
        if (raw) fflush(raw);
    }
#else
    (void)memory; (void)ptrtab; (void)frames; (void)lat; (void)hit;
#endif
    blk++;
}
/* a CRI lock call (0x8332A0 B / 0x833280 A) took dt us; which = 0 for B, 1 for A */
void sa2v_aud2_trace_lock(const void *state, const void *memory, int which, uint32_t dt) {
    if (state == audio_state) { lk(); T.lockw_audio += dt; T.lock_calls_audio++; ul(); return; }
    lk();
    T.lockw += dt; T.lock_calls++; T.fn_calls[which]++; T.fn_us[which] += dt; S.lockw += dt; S.lock_calls++;
    frame_acc += dt;
    ul();
    (void)memory;
}

/* ---------------------------------------------------------------------------------------------- reports */
static uint32_t ur49_now(void) {                     /* Vita: mixer stream 49's underrun counter; else 0 */
    if (!sa2v_audio_vita_streams) return 0;
    char b[400]; sa2v_audio_vita_streams(b, sizeof b);
    const char *p = strstr(b, " 49:");
    if (!p) return 0;
    p = strstr(p, " u"); return p ? (uint32_t)strtoul(p + 2, NULL, 10) : 0;
}
static uint64_t t_sec_last;
static void sec_line(char *b, int cap, uint64_t t) {
    const uint32_t u = ur49_now();
    if (ur49_base == 0xFFFFFFFFu) ur49_base = ur49_last = u;
    const uint32_t du = u - ur49_last; ur49_last = u; T.ur49 = u - ur49_base;
    lk();
    const double span = t_sec_last ? (t - t_sec_last) / 1e6 : 1.0; t_sec_last = t;
    snprintf(b, cap, "AUD2T sec mode=%d blocks %u render avg %.2f max %.2f ms duty %.1f %% voices avg %.1f max %u | main audio wait %.1f ms/s lock calls %u %s %u worst %.2f ms >2ms %u >5ms %u | onset n %u avg %.1f max %.1f ms | fx49 underruns +%u (%u) | aud2 pending %u lost %u",
             mode(), S.blocks, S.blocks ? S.rsum / 1000.0 / S.blocks : 0.0, S.rmax / 1000.0, span > 0 ? S.rsum / 1e4 / span : 0.0,
             S.blocks ? (double)S.vsum / S.blocks : 0.0, S.vmax, span > 0 ? S.lockw / 1000.0 / span : 0.0, S.lock_calls,
             have_frame_calls ? "frames" : "ticks", S.frames, S.fmax / 1000.0, S.f2, S.f5,
             S.onsets, S.onsets ? S.osum / 1000.0 / S.onsets : 0.0, S.omax / 1000.0, du, T.ur49,
             sa2v_aud2_pending ? sa2v_aud2_pending() : 0u, T.lost);
    memset(&S, 0, sizeof S);
    ul();
}
/* main: start of the steady window (main.c, where BENCH's steady phase starts): the AUD2T sum lines then cover the same
 * window as BENCH steady (boot / loading onsets of ~1 s excluded). Pending starts are kept. */
void sa2v_aud2_trace_reset(void) {
    const uint32_t u = ur49_now();
    lk();
    hist *h[5] = { &H_render, &H_onset, &H_fwait, &H_voices, &H_chk };
    for (int i = 0; i < 5; i++) { const uint32_t bw = h[i]->bin_us; memset(h[i], 0, sizeof *h[i]); h[i]->bin_us = bw; }
    memset(&T, 0, sizeof T); t_first = 0; ur49_base = ur49_last = u;
    ul();
}
/* Vita: main.c's 1 s TICK block */
void sa2v_aud2_trace_tick(void (*sink)(const char *)) { char b[400]; sec_line(b, sizeof b, now()); sink(b); }
void sa2v_aud2_trace_dump(void (*sink)(const char *)) {
    char b[400];
    lk();
    const double wall = t_last_end > t_first ? (t_last_end - t_first) / 1e6 : 0.0;
    snprintf(b, sizeof b, "AUD2T sum mode=%d blocks %u in %.1f s (%.1f /s) render avg %.3f p50 %.2f p99 %.2f max %.2f ms duty %.1f %% voices avg %.1f p99 %.0f max %u",
             mode(), H_render.n, wall, wall > 0 ? H_render.n / wall : 0.0, h_avg(&H_render), h_pct(&H_render, .5), h_pct(&H_render, .99),
             H_render.max / 1000.0, wall > 0 ? T.rsum / 1e4 / wall : 0.0, H_voices.n ? (double)H_voices.sum / H_voices.n : 0.0,
             h_pct(&H_voices, .99) * 1000.0, H_voices.max);
    ul(); sink(b); lk();
    snprintf(b, sizeof b, "AUD2T sum main lock wait %.1f ms in %u calls (B 0x8332A0 %u / %.1f ms, A 0x833280 %u / %.1f ms; audio thread %u calls %.1f ms); aud2 post %u / %.1f ms, post_wait %u / %.1f ms max %.2f | main audio wait per %s: n %u waited %u mean %.3f p99 %.2f max %.2f ms",
             T.lockw / 1000.0, T.lock_calls, T.fn_calls[0], T.fn_us[0] / 1000.0, T.fn_calls[1], T.fn_us[1] / 1000.0,
             T.lock_calls_audio, T.lockw_audio / 1000.0, T.posts, T.post_us / 1000.0, T.post_waits, T.post_wait_us / 1000.0,
             T.post_wait_max / 1000.0, have_frame_calls ? "frame" : "tick", H_fwait.n, T.frames_waited,
             h_avg(&H_fwait), h_pct(&H_fwait, .99), H_fwait.max / 1000.0);
    ul(); sink(b); lk();
    snprintf(b, sizeof b, "AUD2T sum onset (start -> end of first render containing the voice) n %u avg %.2f p50 %.2f p95 %.2f p99 %.2f max %.2f ms; lost %u | starts direct %u posted %u replays %u | stops direct %u posted %u | servers direct %u posted %u | limit check 0x83C6C0 n %u avg %.3f max %.2f ms | fx49 underruns %u",
             H_onset.n, h_avg(&H_onset), h_pct(&H_onset, .5), h_pct(&H_onset, .95), h_pct(&H_onset, .99), H_onset.max / 1000.0, T.lost,
             T.starts, T.starts_post, T.replays, T.stops, T.stops_post, T.servers, T.servers_post,
             H_chk.n, h_avg(&H_chk), H_chk.max / 1000.0, T.ur49);
    ul(); sink(b);
}
#if !defined(__arm__)
void sa2v_aud2_trace_host_exit(void) { sa2v_aud2_trace_dump(host_sink); if (cap) fflush(cap); if (raw) fflush(raw); }
#endif

/* ---------------------------------------------------------------------------------------------- interception */
#if defined(__arm__)
#  define A2T_DEF(va) void *__real_sub_##va(void *, uint32_t, void *); void *__wrap_sub_##va(void *s, uint32_t pc, void *g)
#  define A2T_REAL(va) __real_sub_##va
#else
#  define A2T_DEF(va) void *a2t_##va(void *, uint32_t, void *); void *sub_##va(void *s, uint32_t pc, void *g)
#  define A2T_REAL(va) a2t_##va
#endif
#define A2T_MEM(g) do { if (!g_mem) g_mem = (g); } while (0)
static inline uint32_t sarg(const void *s, const void *g, int k) { return gr32(g, sreg(s, A_ESP) + 4u * (uint32_t)k); }  /* k = 0: return address */

#ifdef A2T_W_77f260                                   /* render callback (cdecl ctx, nch, ptrtab, frames): EAX = frames */
A2T_DEF(77f260) {
    const uint32_t ptrtab = sarg(s, g, 3);
    A2T_MEM(g);
    sa2v_aud2_trace_render_begin(s);
    const uint64_t t0 = now();
    void *r = A2T_REAL(77f260)(s, pc, g);
    sa2v_aud2_trace_render_end(g, ptrtab, sreg(s, A_EAX), t0);
    return r;
}
#endif
#ifdef A2T_W_8494d0                                   /* per-voice render step (counted inside the render only) */
A2T_DEF(8494d0) { sa2v_aud2_trace_voice(); return A2T_REAL(8494d0)(s, pc, g); }
#endif
#ifdef A2T_W_8332a0
A2T_DEF(8332a0) { const uint64_t t0 = now(); void *r = A2T_REAL(8332a0)(s, pc, g); sa2v_aud2_trace_lock(s, g, 0, (uint32_t)(now() - t0)); return r; }
#endif
#ifdef A2T_W_833280
A2T_DEF(833280) { const uint64_t t0 = now(); void *r = A2T_REAL(833280)(s, pc, g); sa2v_aud2_trace_lock(s, g, 1, (uint32_t)(now() - t0)); return r; }
#endif
#ifdef A2T_W_83cc00                                   /* voice create (thiscall mgr, a0 = cue/param block, a1; ret 8) */
A2T_DEF(83cc00) {
    A2T_MEM(g);
    if (audio_state && s == audio_state && mode() >= 1) { lk(); T.replays++; ul(); return A2T_REAL(83cc00)(s, pc, g); }  /* a drained replay */
    const int slot = sa2v_aud2_trace_start(0x83cc00u, sreg(s, A_ECX), sarg(s, g, 1), sarg(s, g, 2), 0, 0);
    void *r = A2T_REAL(83cc00)(s, pc, g);
    sa2v_aud2_trace_start_done(slot);
    return r;
}
#endif
#ifdef A2T_W_83c6c0                                   /* voice limit / steal check inside 0x83CC00 (polls the render with Sleep(1)) */
A2T_DEF(83c6c0) {
    const uint64_t t0 = now(); void *r = A2T_REAL(83c6c0)(s, pc, g);
    const uint32_t dt = (uint32_t)(now() - t0); lk(); h_add(&H_chk, dt); ul();
    return r;
}
#endif
#ifdef A2T_W_8355b0                                   /* per-tick server (links scheduled voices) */
A2T_DEF(8355b0) {
    void *r = A2T_REAL(8355b0)(s, pc, g);
    sa2v_aud2_trace_server_done(0, 0);
    if (!have_frame_calls && s != audio_state) {      /* no Present hook: one bucket per server tick */
        lk(); const uint32_t w = (uint32_t)frame_acc; frame_acc = 0; h_add(&H_fwait, w); T.frames++; if (w) T.frames_waited++;
        S.frames++; if (w > S.fmax) S.fmax = w; if (w > 2000) S.f2++; if (w > 5000) S.f5++; ul();
    }
#if !defined(__arm__)
    CAP("V %u %llu server %s\n", blk, (unsigned long long)now(), thr(s));
#endif
    return r;
}
#endif
#ifdef A2T_W_83ca30                                   /* stop-and-wait (thiscall voice, a0; ret 4) */
A2T_DEF(83ca30) { sa2v_aud2_trace_stop(0x83ca30u, sreg(s, A_ECX), sarg(s, g, 1), 0, s); return A2T_REAL(83ca30)(s, pc, g); }
#endif
#ifdef A2T_W_839590                                   /* stop (thiscall voice) */
A2T_DEF(839590) { sa2v_aud2_trace_stop(0x839590u, sreg(s, A_ECX), 0, 0, s); return A2T_REAL(839590)(s, pc, g); }
#endif

/* the aud2 channel's main-side entries (Vita --wrap=sa2v_aud2_post / _post_wait / _post_wait_r; host: renamed a2tw_aud2_post*).
 * Only calls from other objects (the shim) are seen: post_wait's own internal calls inside sa2v_aud2.c are not wrapped. */
#if defined(A2T_W_POST)
#  if defined(__arm__)
int __real_sa2v_aud2_post(const sa2v_aud2_cmd *c); uint32_t __real_sa2v_aud2_post_wait(const sa2v_aud2_cmd *c);
int __real_sa2v_aud2_post_wait_r(const sa2v_aud2_cmd *c, uint32_t *eax);
#    define POSTWR_REAL __real_sa2v_aud2_post_wait_r
#    define POSTWR_DEF int __wrap_sa2v_aud2_post_wait_r(const sa2v_aud2_cmd *c, uint32_t *eax)
#    define POST_REAL __real_sa2v_aud2_post
#    define POSTW_REAL __real_sa2v_aud2_post_wait
#    define POST_DEF int __wrap_sa2v_aud2_post(const sa2v_aud2_cmd *c)
#    define POSTW_DEF uint32_t __wrap_sa2v_aud2_post_wait(const sa2v_aud2_cmd *c)
#  else
int a2tw_aud2_post(const sa2v_aud2_cmd *c); uint32_t a2tw_aud2_post_wait(const sa2v_aud2_cmd *c);
int a2tw_aud2_post_wait_r(const sa2v_aud2_cmd *c, uint32_t *eax);
#    define POSTWR_REAL a2tw_aud2_post_wait_r
#    define POSTWR_DEF int sa2v_aud2_post_wait_r(const sa2v_aud2_cmd *c, uint32_t *eax)
#    define POST_REAL a2tw_aud2_post
#    define POSTW_REAL a2tw_aud2_post_wait
#    define POST_DEF int sa2v_aud2_post(const sa2v_aud2_cmd *c)
#    define POSTW_DEF uint32_t sa2v_aud2_post_wait(const sa2v_aud2_cmd *c)
#  endif
static void post_seen(const sa2v_aud2_cmd *c, uint32_t seq, uint64_t t0) {
    const uint32_t fn = c->fn;
    if (fn == 0x83cc00u || fn == 0x83c6c0u) {
        /* 0x83CC00 (a0, a1) as on the direct path; a 0x83C6C0 command carries a0 = the parameter block too */
        lk(); const int i = p_add_locked(fn, c->args[0], c->args[1], seq, 1, t0); T.starts_post++; ul(); (void)i;
#if !defined(__arm__)
        { uint32_t l, d; snd_id(c->args[0], &l, &d); CAP("S %u %llu m %x %x %x %x %x/%x p\n", blk, (unsigned long long)t0, fn, c->ecx, c->args[0], c->args[1], l, d); }
#endif
    } else if (fn == 0x8355b0u) {
        sa2v_aud2_trace_server_done(1, seq);
        if (!have_frame_calls) { lk(); const uint32_t w = (uint32_t)frame_acc; frame_acc = 0; h_add(&H_fwait, w); T.frames++; if (w) T.frames_waited++;
                                 S.frames++; if (w > S.fmax) S.fmax = w; if (w > 2000) S.f2++; if (w > 5000) S.f5++; ul(); }
    } else if (fn == 0x83ca30u || fn == 0x839590u) sa2v_aud2_trace_stop(fn, c->ecx, c->args[0], 1, NULL);
}
/* main's time inside post (a full ring waits) and post_wait counts as main's audio wait, like the lock calls */
static void post_time(int wait, uint32_t dt) {
    lk();
    if (wait) { T.post_waits++; T.post_wait_us += dt; if (dt > T.post_wait_max) T.post_wait_max = dt; } else { T.posts++; T.post_us += dt; }
    S.lockw += dt; frame_acc += dt;
    ul();
}
POST_DEF {
    const uint64_t t0 = now();
    const int r = POST_REAL(c);
    post_time(0, (uint32_t)(now() - t0));
    if (r == 0) post_seen(c, sa2v_aud2_last_seq ? sa2v_aud2_last_seq() : 0, t0);
    return r;
}
POSTW_DEF {
    const uint64_t t0 = now();
    /* the command runs before this returns; record it as posted with the seq it will get (last + 1) */
    const uint32_t seq = (sa2v_aud2_last_seq ? sa2v_aud2_last_seq() : 0) + 1;
    post_seen(c, seq, t0);
    const uint32_t r = POSTW_REAL(c);
    post_time(1, (uint32_t)(now() - t0));
    return r;
}
POSTWR_DEF {
    const uint64_t t0 = now();
    const uint32_t seq = (sa2v_aud2_last_seq ? sa2v_aud2_last_seq() : 0) + 1;
    post_seen(c, seq, t0);
    const int r = POSTWR_REAL(c, eax);
    post_time(1, (uint32_t)(now() - t0));
    return r;
}
#endif
