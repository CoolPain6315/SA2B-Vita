/* Audio front end: dsound.dll!Ordinal#11 (DirectSoundCreate8) and XAudio2 2.6 (CoCreateInstance), silent first.
 *
 * What this is: the COM-visible objects the image talks to (IDirectSound8 / IDirectSoundBuffer8, IXAudio2, mastering voice,
 * source voices) with their state machines and clocks, and ONE interface to a mixer (`sa2v_audio_backend`). The front end
 * never mixes. It decides WHAT has been played and WHEN, from the runtime clock, and tells the backend which guest bytes were
 * consumed. The null backend ignores them (silent) but the clock-driven consumption is real: cursors move, XAudio2 buffers
 * complete and buffer-end callbacks fire at the right (virtual or real) time. A future sceAudioOut backend mixes the same
 * `consume` stream into a ring and hands it to the hardware (sa2v_audio_vita.c is a compile-only stub).
 *
 * Driving: consumption is settled lazily (every API call settles the object it touches) and by `sa2v_audio_pump`, which the
 * translator glue / scheduler timer / a mixer thread calls (it is also what delivers callbacks, through hooks.guest_call on the
 * calling guest thread). `sa2v_audio_next_event_us` says when the next buffer-end / callback is due so a caller can sleep exactly
 * that long. Nothing here blocks or creates threads.
 *
 * Ported in part from OpenSA2 (GPL-3.0, (C) 2026 kittycache): the method tables and argument counts of runtime/sa2_dsound.c
 * and runtime/sa2_xaudio2.c (checked there against the image's call sites), and the cursor rules of its dsound device.
 * Re-written: object model (sa2v_com), 32-bit-safe arithmetic (no __int128: every product stays below 2^64), callbacks, backend.
 *
 * Plain C99, host-testable, Vita-compilable. Facts about the image come from OpenSA2 / evidence/runtime-plan-01/REPORT.md. */
#ifndef SA2V_AUDIO_H
#define SA2V_AUDIO_H
#include "sa2v_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SA2V_DS_MAX_BUFFERS   48u        /* live + released-but-held DirectSound buffers */
#define SA2V_XA_MAX_VOICES    16u
#define SA2V_XA_MAX_QUEUED    64u        /* XAUDIO2_MAX_QUEUED_BUFFERS */
#define SA2V_XA_MAX_EVENTS    128u
#define SA2V_AUDIO_HEAP_TAG   0xA0D10001u

/* PCM description a backend needs. tag 1 = PCM, 3 = IEEE float (WAVE_FORMAT_EXTENSIBLE is resolved to its sub format). */
typedef struct { uint16_t tag, channels, block_align, bits; uint32_t rate; } sa2v_audio_fmt;

/* The mixer interface. Every callback is optional. `stream` ids are small integers owned by the front end:
 * DirectSound buffer i = i; XAudio2 source voice j = 0x100 + j. `data` points into the guest window (host pointer). */
typedef struct sa2v_audio_backend {
    const char *name;
    void *ctx;
    int  (*open)(void *ctx, uint32_t master_rate, uint32_t master_channels);      /* once, at the first device/engine */
    void (*close)(void *ctx);
    void (*stream_open)(void *ctx, uint32_t stream, const sa2v_audio_fmt *fmt);
    void (*stream_close)(void *ctx, uint32_t stream);
    void (*stream_play)(void *ctx, uint32_t stream, int playing);
    /* volume: linear gain 0..1 (dsound millibels / XAudio2 volume already converted), pan -1..1 (dsound only), rate_ratio 1.0 = native */
    void (*stream_set)(void *ctx, uint32_t stream, float volume, float pan, float rate_ratio);
    /* `bytes` of source audio (whole frames) that the clock says were consumed now, in play order. A looping dsound buffer
     * delivers the wrap as two consecutive calls. */
    void (*stream_data)(void *ctx, uint32_t stream, const sa2v_audio_fmt *fmt, const uint8_t *data, uint32_t bytes);
    /* XAudio2 SetOutputMatrix toward the mastering voice: levels[src_channels * dst + src], dst_channels = 2 normally */
    void (*stream_matrix)(void *ctx, uint32_t stream, uint32_t src_channels, uint32_t dst_channels, const float *levels);
} sa2v_audio_backend;

/* The silent backend: counts what it is given. */
typedef struct { uint32_t opened, closed, streams_opened, streams_closed, data_calls; uint64_t bytes, frames; uint32_t master_rate, master_channels; } sa2v_null_backend;
void sa2v_audio_backend_null(sa2v_audio_backend *be, sa2v_null_backend *nb);
/* Vita sceAudioOut backend: STUB, compile-checked only (sa2v_audio_vita.c). Its open() reports failure, so attach falls back to null. */
void sa2v_audio_backend_vita(sa2v_audio_backend *be);

/* ---- DirectSound records */
typedef struct {
    uint8_t  used, primary, playing, looping, released, store;   /* store: index of the backing store (shared by DuplicateSoundBuffer) */
    uint32_t flags, bytes, mem;                 /* DSBUFFERDESC.dwFlags, size, guest address of the backing store (0 = none yet) */
    sa2v_audio_fmt fmt; uint32_t avg_bytes;
    uint32_t write_lead;                        /* bytes, block aligned, fixed per format */
    uint32_t pos;                               /* play cursor at last settle (bytes) */
    uint64_t last_us;                           /* clock at last settle */
    uint32_t frac;                              /* leftover micro-bytes /1e6 carried between settles */
    int32_t  volume_mb, pan_mb; uint32_t freq;  /* freq 0 = native */
    uint32_t lock_off, lock_len, locked;
    uint32_t play_calls, stop_calls, lock_calls, unlock_calls, getpos_calls, setpos_calls;
    uint32_t halted;                            /* non-looping buffer that ran to its end */
    uint64_t bytes_played;
    uint32_t stream_unplayed;                   /* looping streaming buffers (CRI ADX): fresh bytes unlocked since last play/consume */
    uint8_t  is_stream;                         /* 1 once b_Unlock() is called while playing+looping (distinguishes streaming BGM from static looping SFX) */
} sa2v_ds_buf;

/* ---- XAudio2 records */
typedef struct {
    uint32_t data, bytes, frames, begin, end, loop_begin, loop_end, loops_left, cur, ctx, flags; uint8_t started;
} sa2v_xa_entry;
enum { SA2V_XEV_BUF_START = 1, SA2V_XEV_BUF_END, SA2V_XEV_LOOP_END, SA2V_XEV_STREAM_END };
typedef struct { uint8_t kind; uint8_t voice; uint32_t ctx; uint64_t at_us; } sa2v_xa_event;
typedef struct {
    uint8_t used, master, running, destroyed;
    sa2v_audio_fmt fmt;
    uint32_t flags, callback, max_ratio_bits, ratio_bits;   /* callback = guest IXAudio2VoiceCallback*; ratio: float32 bits */
    uint32_t in_channels, in_rate;                          /* master: GetVoiceDetails */
    uint32_t out_voice, matrix_src, matrix_dst, matrix_calls; uint32_t matrix[12];
    uint32_t volume_bits;                                   /* float32 bits of SetVolume */
    sa2v_xa_entry q[SA2V_XA_MAX_QUEUED]; uint32_t qhead, qcount;
    uint64_t last_us, frac; uint64_t played;                /* frames */
    uint32_t submits, completed, flushed, start_calls, stop_calls, getstate_calls, starvations;
    uint64_t submitted_bytes;
    uint8_t  starved;
} sa2v_xa_voice;

typedef struct sa2v_audio {
    sa2v_rt *rt; sa2v_com *com;
    sa2v_audio_backend be; int be_open;
    uint32_t master_rate, master_channels;      /* what the (future) mixer outputs; the mastering voice reports these. 48000 / 2 */
    uint32_t write_lead_us;                     /* DirectSound write cursor lead (default 15000) */
    int t_ds, t_dsb, t_xa, t_xmaster, t_xsrc;
    uint32_t heap;                              /* handle used as the heap tag */
    /* DirectSound */
    sa2v_ds_buf ds[SA2V_DS_MAX_BUFFERS];
    struct { uint32_t mem, refs; } ds_store[SA2V_DS_MAX_BUFFERS]; uint32_t ds_primary_obj;
    uint32_t ds_devices, ds_create_calls, ds_coop_level, ds_buffers_created, ds_alloc_bytes;
    /* XAudio2 */
    sa2v_xa_voice xv[SA2V_XA_MAX_VOICES];
    sa2v_xa_event ev[SA2V_XA_MAX_EVENTS]; unsigned ev_head, ev_count;
    uint32_t xa_engine_obj, xa_engine_refs, xa_initialized, xa_engine_cb, xa_cocreates, xa_started;
    uint32_t callbacks_delivered, callbacks_dropped, events_lost; int in_cb;
    uint64_t cb_at_us;                          /* derived completion time of the event whose callback is running (diagnostic) */
    uint32_t pumps;
} sa2v_audio;

/* Registers the dsound/XAudio2 COM types and the XAudio2 class, sets rt->audio and installs the null backend (override with
 * sa2v_audio_set_backend before the guest runs). Needs sa2v_com_attach first. 0 = ok. */
int  sa2v_audio_attach(sa2v_audio *a, sa2v_rt *rt, sa2v_com *com);
void sa2v_audio_set_backend(sa2v_audio *a, const sa2v_audio_backend *be);
/* Settle every playing stream to the clock and deliver callbacks. Safe to call at any time on a guest thread; reentrant calls
 * (from inside a callback) settle but do not deliver. Returns the number of callbacks delivered. */
unsigned sa2v_audio_pump(sa2v_audio *a);
/* Earliest clock time (us) at which a queued XAudio2 buffer completes (start/end/loop callbacks) or 0 when nothing is playing. */
uint64_t sa2v_audio_next_event_us(sa2v_audio *a);

/* CLSID_XAudio2 (2.6) and IID_IXAudio2 (2.7 and earlier), as the image pushes them */
extern const uint8_t SA2V_CLSID_XAUDIO2_26[16], SA2V_IID_IXAUDIO2[16];

/* internal, shared by the three .c files */
sa2v_audio *sa2v_audio_of(sa2v_rt *rt);
float sa2v_audio_f32(uint32_t bits);
uint32_t sa2v_audio_f32bits(float f);
float sa2v_audio_db_to_gain_mb(int32_t millibels);
int  sa2v_audio_ensure_open(sa2v_audio *a);
int  sa2v_dsound_attach(sa2v_audio *a);
int  sa2v_xaudio2_attach(sa2v_audio *a);
void sa2v_dsound_settle_all(sa2v_audio *a, uint64_t now);
void sa2v_xaudio2_settle_all(sa2v_audio *a, uint64_t now);
unsigned sa2v_xaudio2_deliver(sa2v_audio *a);
uint64_t sa2v_xaudio2_next_event(sa2v_audio *a);
extern const sa2v_binding sa2v_bind_audio[];
uint32_t sa2v_dsound_create(sa2v_rt *rt, const uint32_t *a);

#ifdef __cplusplus
}
#endif
#endif
