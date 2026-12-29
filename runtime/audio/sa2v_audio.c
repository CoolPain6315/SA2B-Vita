/* Audio front end core: attach, backend plumbing, the null backend, the pump, the dsound import binding.
 * See sa2v_audio.h. Ported in part from OpenSA2 (GPL-3.0, (C) 2026 kittycache). */
#include "sa2v_audio.h"
#include <math.h>
#include <string.h>
#include <unistd.h>

const uint8_t SA2V_CLSID_XAUDIO2_26[16] = {   /* {3EDA9B49-2085-498B-9BB2-39A6778493DE} */
    0x49,0x9B,0xDA,0x3E,0x85,0x20,0x8B,0x49,0x9B,0xB2,0x39,0xA6,0x77,0x84,0x93,0xDE};
const uint8_t SA2V_IID_IXAUDIO2[16] = {       /* {8BCF1F58-9FE7-4583-8AC6-E2ADC465C8BB}: IXAudio2 of 2.7 and earlier */
    0x58,0x1F,0xCF,0x8B,0xE7,0x9F,0x83,0x45,0x8A,0xC6,0xE2,0xAD,0xC4,0x65,0xC8,0xBB};

sa2v_audio *sa2v_audio_of(sa2v_rt *rt) {
    if (!rt->audio) sa2v_trap(rt, "audio: not attached (sa2v_audio_attach)");
    return (sa2v_audio *)rt->audio;
}
float sa2v_audio_f32(uint32_t bits) { float f; memcpy(&f, &bits, 4); return f; }
uint32_t sa2v_audio_f32bits(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }
/* DirectSound volume in hundredths of a dB (-10000..0) to linear gain */
float sa2v_audio_db_to_gain_mb(int32_t mb) {
    if (mb <= -10000) return 0.0f;
    if (mb >= 0) return 1.0f;
    return (float)pow(10.0, (double)mb / 2000.0);
}

/* ------------------------------------------------------------------------------------------ null backend */
static int nb_open(void *c, uint32_t rate, uint32_t ch) { sa2v_null_backend *n = c; n->opened++; n->master_rate = rate; n->master_channels = ch; return 0; }
static void nb_close(void *c) { ((sa2v_null_backend *)c)->closed++; }
static void nb_sopen(void *c, uint32_t s, const sa2v_audio_fmt *f) { (void)s; (void)f; ((sa2v_null_backend *)c)->streams_opened++; }
static void nb_sclose(void *c, uint32_t s) { (void)s; ((sa2v_null_backend *)c)->streams_closed++; }
static void nb_data(void *c, uint32_t s, const sa2v_audio_fmt *f, const uint8_t *d, uint32_t n) {
    sa2v_null_backend *nb = c; (void)s; (void)d;
    nb->data_calls++; nb->bytes += n; if (f && f->block_align) nb->frames += n / f->block_align;
}
void sa2v_audio_backend_null(sa2v_audio_backend *be, sa2v_null_backend *nb) {
    memset(be, 0, sizeof *be);
    if (nb) memset(nb, 0, sizeof *nb);
    be->name = "null"; be->ctx = nb;
    if (!nb) return;                       /* no counters: every callback stays NULL */
    be->open = nb_open; be->close = nb_close; be->stream_open = nb_sopen; be->stream_close = nb_sclose; be->stream_data = nb_data;
}

void sa2v_audio_set_backend(sa2v_audio *a, const sa2v_audio_backend *be) {
    if (a->be_open && a->be.close) a->be.close(a->be.ctx);
    a->be_open = 0;
    a->be = *be;
}
int sa2v_audio_ensure_open(sa2v_audio *a) {
    if (a->be_open) return 0;
    if (a->be.open && a->be.open(a->be.ctx, a->master_rate, a->master_channels) != 0) {
        /* a real backend that cannot start (no device) falls back to silence rather than failing the game's audio init */
        sa2v_audio_backend_null(&a->be, NULL);
    }
    a->be_open = 1;
    return 0;
}

/* ------------------------------------------------------------------------------------------ pump */
unsigned sa2v_audio_pump(sa2v_audio *a) {
    uint64_t now = sa2v_now_us(a->rt);
    a->pumps++;
    sa2v_dsound_settle_all(a, now);
    sa2v_xaudio2_settle_all(a, now);
    return sa2v_xaudio2_deliver(a);
}
uint64_t sa2v_audio_next_event_us(sa2v_audio *a) { return sa2v_xaudio2_next_event(a); }

/* ------------------------------------------------------------------------------------------ dsound import */
/* dsound.dll!Ordinal#11 = DirectSoundCreate8(pcGuidDevice, ppDS8, pUnkOuter), stdcall */
static uint32_t h_DirectSoundCreate8(sa2v_rt *rt, const uint32_t *a) {
    sa2v_audio *au = sa2v_audio_of(rt);
    if (!au) return 0x80004005u;
    return sa2v_dsound_create(rt, a);
}
const sa2v_binding sa2v_bind_audio[] = {
    {"dsound.dll", "Ordinal#11", h_DirectSoundCreate8, SA2V_B_HOOK},
    {NULL, NULL, NULL, 0}
};

#ifndef __vita__
/* HOST DEBUG ONLY: SA2V_AUDIO_WAV=path routes the mixer to a wav file, rendered by a thread against the wall clock (like sceAudioOut
 * would pull it). SA2V_AUDIO_LOG=path logs every stream_data push (time us, stream, frames) and mixer stats at exit. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "sa2v_mixer.h"
static sa2v_wav_backend g_hw; static pthread_mutex_t g_hw_mtx = PTHREAD_MUTEX_INITIALIZER; static FILE *g_hw_log; static sa2v_audio_backend g_hw_inner;
static uint64_t g_hw_t0;
static uint64_t hw_now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000ull + ts.tv_nsec / 1000u; }
static void hw_lock(void *c) { (void)c; pthread_mutex_lock(&g_hw_mtx); }
static void hw_unlock(void *c) { (void)c; pthread_mutex_unlock(&g_hw_mtx); }
/* SA2V_AUDIO_BATCH_MS=N simulates a slow guest sound thread: pushes are held back and delivered in a burst when N ms have passed. */
typedef struct { uint32_t id; sa2v_audio_fmt f; uint32_t n; uint8_t *d; } hw_q;
static hw_q g_q[4096]; static unsigned g_nq; static uint64_t g_last_flush; static unsigned g_batch_ms;
static void hw_data(void *c, uint32_t id, const sa2v_audio_fmt *f, const uint8_t *d, uint32_t n) {
    if (g_hw_log) fprintf(g_hw_log, "P %llu %u %u %u\n", (unsigned long long)(hw_now() - g_hw_t0), id, f->rate, n / (f->block_align ? f->block_align : 1));
    if (!g_batch_ms) { g_hw_inner.stream_data(c, id, f, d, n); return; }
    if (g_nq < 4096) { hw_q *q = &g_q[g_nq++]; q->id = id; q->f = *f; q->n = n; q->d = malloc(n); memcpy(q->d, d, n); }
    if (hw_now() - g_last_flush >= g_batch_ms * 1000ull || g_nq >= 4096) {
        for (unsigned i = 0; i < g_nq; i++) { g_hw_inner.stream_data(c, g_q[i].id, &g_q[i].f, g_q[i].d, g_q[i].n); free(g_q[i].d); }
        g_nq = 0; g_last_flush = hw_now();
        if (g_hw_log) fprintf(g_hw_log, "F %llu\n", (unsigned long long)(hw_now() - g_hw_t0));
    }
}
static void *hw_thread(void *arg) {
    (void)arg; uint64_t done = 0;
    for (;;) {
        uint64_t due = (hw_now() - g_hw_t0) * 48000ull / 1000000ull;
        if (due >= done + 256) {
            sa2v_wav_render(&g_hw, 256); done += 256;
            if (g_hw_log && done % 24000 < 256) {
                pthread_mutex_lock(&g_hw_mtx);
                unsigned u0 = 0, u1 = 0, u2 = 0;
                for (unsigned i = 0; i < SA2V_MIX_STREAMS; i++) { sa2v_mix_stream *st = &g_hw.m.s[i]; if (i == 6) u0 = st->underruns; else if (i == SA2V_DS_MAX_BUFFERS + 1) u1 = st->underruns; else u2 += st->underruns; }
                fprintf(g_hw_log, "U %llu ds6=%u xa1=%u other=%u clipped=%llu\n", (unsigned long long)(hw_now() - g_hw_t0), u0, u1, u2, (unsigned long long)g_hw.m.clipped);
                fflush(g_hw_log); pthread_mutex_unlock(&g_hw_mtx);
            }
        } else usleep(1000);
    }
    return NULL;
}
static void hw_exit(void) {
    pthread_mutex_lock(&g_hw_mtx);
    if (g_hw_log) {
        fprintf(g_hw_log, "STATS blocks=%llu voice_blocks=%llu clipped=%llu\n", (unsigned long long)g_hw.m.blocks, (unsigned long long)g_hw.m.voice_blocks, (unsigned long long)g_hw.m.clipped);
        for (unsigned i = 0; i < SA2V_MIX_STREAMS; i++) { sa2v_mix_stream *s = &g_hw.m.s[i];
            if (s->pushed) fprintf(g_hw_log, "S %u rate=%u ch=%u pushed=%llu consumed=%llu dropped=%llu underruns=%u\n", i, s->rate, s->src_ch, (unsigned long long)s->pushed, (unsigned long long)s->consumed, (unsigned long long)s->dropped, s->underruns); }
        fclose(g_hw_log);
    }
    sa2v_wav_backend_finish(&g_hw);
}
static void host_wav_setup(sa2v_audio *a) {
    const char *path = getenv("SA2V_AUDIO_WAV"); if (!path) return;
    sa2v_audio_backend be;
    if (sa2v_wav_backend_init(&g_hw, &be, path, 0) != 0) return;
    g_hw.m.lock = hw_lock; g_hw.m.unlock = hw_unlock;
    if (getenv("SA2V_AUDIO_BATCH_MS")) g_batch_ms = (unsigned)atoi(getenv("SA2V_AUDIO_BATCH_MS"));
    if (getenv("SA2V_AUDIO_RING_MS")) g_hw.m.ring_ms = (uint32_t)atoi(getenv("SA2V_AUDIO_RING_MS"));
    if (getenv("SA2V_AUDIO_PREFILL_MS")) g_hw.m.prefill_ms = (uint32_t)atoi(getenv("SA2V_AUDIO_PREFILL_MS"));
    if (getenv("SA2V_AUDIO_LOG")) g_hw_log = fopen(getenv("SA2V_AUDIO_LOG"), "w");
    g_hw_inner = be; be.stream_data = hw_data;
    g_hw_t0 = hw_now(); sa2v_audio_set_backend(a, &be);
    pthread_t t; pthread_create(&t, NULL, hw_thread, NULL); pthread_detach(t);
    atexit(hw_exit);
}
#endif

int sa2v_audio_attach(sa2v_audio *a, sa2v_rt *rt, sa2v_com *com) {
    memset(a, 0, sizeof *a);
    a->rt = rt; a->com = com;
    a->master_rate = 48000; a->master_channels = 2; a->write_lead_us = 15000;
    a->heap = sa2v_handle_new(rt, SA2V_H_HEAP, "audio-heap");
    if (!a->heap) return -1;
    sa2v_audio_backend_null(&a->be, NULL);
    rt->audio = a;
    if (sa2v_dsound_attach(a) != 0 || sa2v_xaudio2_attach(a) != 0) { rt->audio = NULL; return -1; }
#ifndef __vita__
    host_wav_setup(a);
#endif
    return 0;
}
