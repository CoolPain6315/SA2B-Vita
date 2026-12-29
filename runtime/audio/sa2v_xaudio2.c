/* XAudio2 2.6 on the sa2v COM thunks: IXAudio2 (CoCreateInstance), mastering voice, source voices.
 * Method tables and argument counts (excluding `this`) from OpenSA2's runtime/sa2_xaudio2.c (GPL-3.0, (C) 2026 kittycache), checked
 * there against the image's call sites and Wine's xaudio2_6.dll; 2.6's GetState takes one argument. Re-written for sa2v:
 *  - consumption is clock-derived and exact: frames = floor(dt_us * rate * ratio / 1e6) with the remainder carried (uint64, no __int128:
 *    dt * rate stays below 2^64 for dt < 1e13 us, and the ratio is applied to dt first, in 16.16 fixed point);
 *  - a started voice with an empty queue consumes nothing (starvation: the lost time is not banked);
 *  - buffer start / end / loop end / stream end are queued as events and delivered through hooks.guest_call on the thread that
 *    pumps (any voice API call, GetState, or sa2v_audio_pump). Callback ABI: stdcall, `this` first (HYPOTHESIS; the image passes NULL).
 *  - the backend receives every consumed run of source bytes (stream_data). The null backend discards them.
 * Not modelled: submix voices, effects, filters, sends other than the master, OnVoiceProcessingPass* callbacks, 3D. */
#include "sa2v_audio.h"
#ifdef __vita__
#include "sa2v_aud_diag.h"
#endif
#include <string.h>
#ifndef __vita__
#include <stdio.h>
#include <stdlib.h>
static FILE *xdbg(void) { static int init; static FILE *f; if (!init) { init = 1; const char *p = getenv("SA2V_XA_LOG"); if (p) f = fopen(p, "w"); } return f; }
#define XDBG(...) do { FILE *f_ = xdbg(); if (f_) { fprintf(f_, __VA_ARGS__); } } while (0)
#else
#define XDBG(...) ((void)0)
#endif

enum { XA_OK = 0, XA_E_INVALID_CALL = 0x88960001u, E_NOINTERFACE_ = 0x80004002u, E_POINTER_ = 0x80004003u, E_OUTOFMEMORY_ = 0x8007000Eu,
       E_INVALIDARG_ = 0x80070057u, CLASS_E_NOAGG = 0x80040110u };
enum { XA_END_OF_STREAM = 0x40 };
#define VOICE_STREAM(a, v) (0x100u + (uint32_t)((v) - (a)->xv))
#define AU(rt) ((sa2v_audio *)(rt)->audio)
#define VOICE(o) (&((sa2v_audio *)(o)->host)->xv[(o)->u[0]])
static const uint8_t IID_IUnknown_[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46};

/* ------------------------------------------------------------------------------------------ events */
static void ev_push(sa2v_audio *a, unsigned v, int kind, uint32_t ctx, uint64_t at) {
    if (!a->xv[v].callback) return;
    if (a->ev_count >= SA2V_XA_MAX_EVENTS) { a->events_lost++; return; }
    sa2v_xa_event *e = &a->ev[(a->ev_head + a->ev_count++) % SA2V_XA_MAX_EVENTS];
    e->kind = (uint8_t)kind; e->voice = (uint8_t)v; e->ctx = ctx; e->at_us = at;
}
static void ev_purge(sa2v_audio *a, unsigned v) {
    unsigned n = a->ev_count, keep = 0;
    sa2v_xa_event tmp[SA2V_XA_MAX_EVENTS];
    for (unsigned i = 0; i < n; i++) { sa2v_xa_event e = a->ev[(a->ev_head + i) % SA2V_XA_MAX_EVENTS]; if (e.voice != v) tmp[keep++] = e; }
    a->ev_head = 0; a->ev_count = keep;
    for (unsigned i = 0; i < keep; i++) a->ev[i] = tmp[i];
}
unsigned sa2v_xaudio2_deliver(sa2v_audio *a) {
    unsigned n = 0;
    if (a->in_cb) return 0;                                           /* a callback is running: the outer loop will pick new events up */
    a->in_cb = 1;
    while (a->ev_count) {
        sa2v_xa_event e = a->ev[a->ev_head];
        a->ev_head = (a->ev_head + 1) % SA2V_XA_MAX_EVENTS; a->ev_count--;
        sa2v_xa_voice *v = &a->xv[e.voice];
        if (!v->used || !v->callback || !a->rt->hooks.guest_call) { a->callbacks_dropped++; continue; }
        uint32_t vt = sa2v_rd32(a->rt, v->callback);
        static const uint8_t slot_of[5] = {0, 3, 4, 5, 2};          /* indexed by SA2V_XEV_*: OnBufferStart 3, OnBufferEnd 4, OnLoopEnd 5, OnStreamEnd 2 */
        uint32_t fn = sa2v_rd32(a->rt, vt + 4u * slot_of[e.kind]);
        if (a->rt->trapped) break;
        uint32_t args[2] = { v->callback, e.ctx };
        a->cb_at_us = e.at_us;
        a->rt->hooks.guest_call(a->rt, fn, e.kind == SA2V_XEV_STREAM_END ? 1u : 2u, args);
        a->callbacks_delivered++; n++;
        if (a->rt->trapped) break;
    }
    a->in_cb = 0;
    return n;
}

/* ------------------------------------------------------------------------------------------ the voice clock */
static uint32_t ratio_fp(const sa2v_xa_voice *v) {                      /* 16.16 */
    float r = sa2v_audio_f32(v->ratio_bits);
    if (!(r > 0.0f)) return 0;
    if (r > 1024.0f) r = 1024.0f;
    return (uint32_t)(r * 65536.0f + 0.5f);
}
static uint64_t eff_rate_x1(const sa2v_xa_voice *v) {                    /* frames per second * ratio, rounded */
    return ((uint64_t)v->fmt.rate * ratio_fp(v) + 32768u) >> 16;
}
static void start_head(sa2v_audio *a, sa2v_xa_voice *v, uint64_t at) {
    if (!v->running || !v->qcount) return;
    sa2v_xa_entry *e = &v->q[v->qhead];
    if (e->started) return;
    e->started = 1;
    ev_push(a, (unsigned)(v - a->xv), SA2V_XEV_BUF_START, e->ctx, at);
}
static void consume(sa2v_audio *a, sa2v_xa_voice *v, uint64_t frames, uint64_t now) {
    uint64_t total = frames, done = 0;
    uint64_t rate = eff_rate_x1(v);
    while (frames && v->qcount) {
        sa2v_xa_entry *e = &v->q[v->qhead];
        uint64_t at = rate ? now - ((total - done) * 1000000ull) / rate : now;
        if (!e->started) { e->started = 1; ev_push(a, (unsigned)(v - a->xv), SA2V_XEV_BUF_START, e->ctx, at); }
        int looping = e->loops_left > 0 && e->loop_end > e->loop_begin;
        uint32_t limit = looping ? e->loop_end : e->end;
        uint64_t take = limit - e->cur;
        if (take > frames) take = frames;
        if (take && a->be.stream_data) {
            uint8_t *p = sa2v_gp(a->rt, e->data + e->cur * v->fmt.block_align, (uint32_t)take * v->fmt.block_align);
            if (p) a->be.stream_data(a->be.ctx, VOICE_STREAM(a, v), &v->fmt, p, (uint32_t)take * v->fmt.block_align);
        }
        e->cur += (uint32_t)take; frames -= take; done += take; v->played += take;
        if (e->cur < limit) break;
        at = rate ? now - ((total - done) * 1000000ull) / rate : now;
        if (looping) {
            if (e->loops_left != 255u) e->loops_left--;
            e->cur = e->loop_begin;
            ev_push(a, (unsigned)(v - a->xv), SA2V_XEV_LOOP_END, e->ctx, at);
            continue;
        }
        uint32_t ctx = e->ctx, fl = e->flags;
        v->qhead = (v->qhead + 1) % SA2V_XA_MAX_QUEUED; v->qcount--; v->completed++;
        ev_push(a, (unsigned)(v - a->xv), SA2V_XEV_BUF_END, ctx, at);
        if (fl & XA_END_OF_STREAM) ev_push(a, (unsigned)(v - a->xv), SA2V_XEV_STREAM_END, 0, at);
        start_head(a, v, at);
    }
    if (frames && !v->qcount) {
        if (!v->starved) {
            v->starvations++;
            XDBG("STARVE %llu v=%u missing_frames=%llu\n", (unsigned long long)now, (unsigned)(v - a->xv), (unsigned long long)frames);
#ifdef __vita__
            if (__builtin_expect(sa2v_aud_diag, 0))
                sa2v_aud_diag_log("XA_EVT", "STARVE v=%u miss=%llu tot=%u", (unsigned)(v - a->xv), (unsigned long long)frames, (unsigned)v->starvations);
#endif
        }
        v->starved = 1; v->frac = 0;
    }   /* the rest is silence and is not banked */
}
static void settle(sa2v_audio *a, sa2v_xa_voice *v, uint64_t now) {
    if (!v->used || v->master) return;
    if (!v->running) { v->last_us = now; return; }
    uint64_t dt = now > v->last_us ? now - v->last_us : 0;
    v->last_us = now;
    uint64_t dt_eff = (dt * ratio_fp(v)) >> 16;                          /* dt < 2^47 us keeps this below 2^64 */
    uint64_t acc = v->frac + dt_eff * v->fmt.rate;
    uint64_t frames = acc / 1000000ull;
    v->frac = acc % 1000000ull;
    if (v->qcount) v->starved = 0;
    if (frames) consume(a, v, frames, now);
}
void sa2v_xaudio2_settle_all(sa2v_audio *a, uint64_t now) {
    for (unsigned i = 0; i < SA2V_XA_MAX_VOICES; i++) settle(a, &a->xv[i], now);
}
uint64_t sa2v_xaudio2_next_event(sa2v_audio *a) {
    uint64_t best = 0;
    for (unsigned i = 0; i < SA2V_XA_MAX_VOICES; i++) {
        sa2v_xa_voice *v = &a->xv[i];
        if (!v->used || v->master || !v->running || !v->qcount) continue;
        sa2v_xa_entry *e = &v->q[v->qhead];
        int looping = e->loops_left > 0 && e->loop_end > e->loop_begin;
        uint64_t remain = (looping ? e->loop_end : e->end) - e->cur;
        uint64_t rate = eff_rate_x1(v);
        if (!rate) continue;
        uint64_t need = remain * 1000000ull;                              /* micro-frames still to produce */
        need = need > v->frac ? need - v->frac : 0;
        uint64_t at = v->last_us + (need + rate - 1) / rate;
        if (!best || at < best) best = at;
    }
    return best;
}
/* every voice API call: settle the world to now, then deliver what became due. Returns the time after that: callers use it
 * instead of reading the clock again (on the Vita each read is a sceKernelGetSystemTimeWide); the clock is read again only
 * when guest callbacks ran (they take time, and may Sleep on the virtual clock), as the callers' own reads did before. */
static uint64_t tick(sa2v_audio *a) {
    uint64_t now = sa2v_now_us(a->rt);
    sa2v_xaudio2_settle_all(a, now);
    if (sa2v_xaudio2_deliver(a)) now = sa2v_now_us(a->rt);
    return now;
}

/* ------------------------------------------------------------------------------------------ helpers */
static void be_set(sa2v_audio *a, sa2v_xa_voice *v) {
    if (a->be.stream_set) a->be.stream_set(a->be.ctx, VOICE_STREAM(a, v), sa2v_audio_f32(v->volume_bits), 0.0f, sa2v_audio_f32(v->ratio_bits));
}
static int read_wfx(sa2v_rt *rt, uint32_t p, sa2v_audio_fmt *f) {
    uint8_t *w = sa2v_gp(rt, p, 16);
    if (!w) return 0;
    uint16_t tag = (uint16_t)(w[0] | w[1] << 8);
    f->channels = (uint16_t)(w[2] | w[3] << 8);
    f->rate = (uint32_t)w[4] | (uint32_t)w[5] << 8 | (uint32_t)w[6] << 16 | (uint32_t)w[7] << 24;
    f->block_align = (uint16_t)(w[12] | w[13] << 8);
    f->bits = (uint16_t)(w[14] | w[15] << 8);
    if (tag == 0xFFFE) { uint8_t *x = sa2v_gp(rt, p + 24, 4); if (!x) return 0; tag = (uint16_t)(x[0] | x[1] << 8); }
    f->tag = tag;
    return f->channels >= 1 && f->channels <= 8 && f->block_align >= 1 && f->rate >= 1000u && f->rate <= 200000u;   /* XAUDIO2_MIN/MAX_SAMPLE_RATE 1000..200000 */
}
static sa2v_xa_voice *voice_new(sa2v_audio *a, int master) {
    for (unsigned i = 0; i < SA2V_XA_MAX_VOICES; i++) if (!a->xv[i].used) {
        sa2v_xa_voice *v = &a->xv[i]; memset(v, 0, sizeof *v);
        v->used = 1; v->master = (uint8_t)master; v->volume_bits = sa2v_audio_f32bits(1.0f); v->ratio_bits = sa2v_audio_f32bits(1.0f);
        return v;
    }
    return NULL;
}
static int master_exists(sa2v_audio *a) { for (unsigned i = 0; i < SA2V_XA_MAX_VOICES; i++) if (a->xv[i].used && a->xv[i].master) return 1; return 0; }
static sa2v_com_obj *wrap_voice(sa2v_audio *a, sa2v_xa_voice *v, int type, uint32_t pp) {
    sa2v_com_obj *o = sa2v_com_new(a->com, type, a);
    if (!o) { v->used = 0; return NULL; }
    o->u[0] = (uint32_t)(v - a->xv);
    sa2v_wr32(a->rt, pp, o->addr);
    return o;
}

/* ------------------------------------------------------------------------------------------ IXAudio2 */
static uint32_t e_QI(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    if (!a[1]) return E_POINTER_;
    sa2v_wr32(rt, a[1], 0);
    uint8_t *p = sa2v_gp(rt, a[0], 16);
    if (!p) return E_POINTER_;
    if (memcmp(p, IID_IUnknown_, 16) && memcmp(p, SA2V_IID_IXAUDIO2, 16)) return E_NOINTERFACE_;
    sa2v_wr32(rt, a[1], o->addr); o->refs++;
    return XA_OK;
}
static uint32_t e_AddRef(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)a; return ++o->refs; }
static uint32_t e_Release(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    (void)a;
    if (!o->refs) return 0;
    if (--o->refs == 0) {
        sa2v_audio *au = AU(rt);
        if (au->xa_engine_refs) au->xa_engine_refs--;
        sa2v_com_free(o->com, o);
        return 0;
    }
    return o->refs;
}
static uint32_t e_GetDeviceCount(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; if (!a[0]) return E_INVALIDARG_; sa2v_wr32(rt, a[0], 1); return XA_OK; }
static uint32_t e_GetDeviceDetails(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {   /* index, XAUDIO2_DEVICE_DETAILS (1068 bytes) */
    (void)o;
    sa2v_audio *au = AU(rt);
    if (a[0] != 0 || !a[1]) return XA_E_INVALID_CALL;
    sa2v_fill(rt, a[1], 0, 1068);
    sa2v_wr16(rt, a[1], '0');                                                       /* DeviceID "0" */
    static const char name[] = "Vita speakers";
    for (unsigned i = 0; name[i]; i++) sa2v_wr16(rt, a[1] + 512 + 2 * i, (uint16_t)name[i]);
    sa2v_wr32(rt, a[1] + 1024, 0xF);                                                // all roles
    uint32_t ch = au->master_channels, rate = au->master_rate;
    sa2v_wr16(rt, a[1] + 1028, 1); sa2v_wr16(rt, a[1] + 1030, (uint16_t)ch); sa2v_wr32(rt, a[1] + 1032, rate);
    sa2v_wr32(rt, a[1] + 1036, rate * ch * 2); sa2v_wr16(rt, a[1] + 1040, (uint16_t)(ch * 2)); sa2v_wr16(rt, a[1] + 1042, 16);
    return XA_OK;
}
static uint32_t e_Initialize(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {       /* flags, processor */
    (void)a;
    AU(rt)->xa_initialized = 1; o->u[1] = 1;
    return XA_OK;
}
static uint32_t e_Register(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; AU(rt)->xa_engine_cb = a[0]; return XA_OK; }
static uint32_t e_Unregister(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; (void)a; AU(rt)->xa_engine_cb = 0; return XA_OK; }
static uint32_t e_ok(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; (void)a; return XA_OK; }
static uint32_t e_Start(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; (void)a; AU(rt)->xa_started = 1; return XA_OK; }
static uint32_t e_Stop(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; (void)a; AU(rt)->xa_started = 0; return XA_OK; }

static uint32_t e_CreateMasteringVoice(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {   /* ppV, channels, rate, flags, device, effects */
    sa2v_audio *au = AU(rt);
    if (!o->u[1] || !a[0]) return XA_E_INVALID_CALL;
    sa2v_wr32(rt, a[0], 0);
    if (master_exists(au)) return XA_E_INVALID_CALL;
    sa2v_xa_voice *v = voice_new(au, 1);
    if (!v) return E_OUTOFMEMORY_;
    v->in_channels = a[1] ? a[1] : au->master_channels;
    v->in_rate = a[2] ? a[2] : au->master_rate;
    v->flags = a[3];
    if (v->in_channels > 8 || v->in_rate < 1000u || v->in_rate > 200000u) { v->used = 0; return XA_E_INVALID_CALL; }
    if (!wrap_voice(au, v, au->t_xmaster, a[0])) return E_OUTOFMEMORY_;
    sa2v_audio_ensure_open(au);
    return XA_OK;
}
static uint32_t e_CreateSourceVoice(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {      /* ppSrc, fmt, flags, maxRatio, cb, sends, effects */
    sa2v_audio *au = AU(rt);
    if (!o->u[1] || !a[0] || !a[1]) return XA_E_INVALID_CALL;
    sa2v_wr32(rt, a[0], 0);
    if (!master_exists(au)) return XA_E_INVALID_CALL;
    sa2v_audio_fmt f; memset(&f, 0, sizeof f);
    if (!read_wfx(rt, a[1], &f) || (f.tag != 1 && f.tag != 3)) return XA_E_INVALID_CALL;     /* PCM and float only: no ADPCM/xWMA decoder */
    float mr = sa2v_audio_f32(a[3]);
    if (!(mr >= 1.0f / 1024.0f && mr <= 1024.0f)) return XA_E_INVALID_CALL;
    sa2v_xa_voice *v = voice_new(au, 0);
    if (!v) return E_OUTOFMEMORY_;
    v->fmt = f; v->flags = a[2]; v->max_ratio_bits = a[3]; v->callback = a[4]; v->last_us = sa2v_now_us(rt);
    if (!wrap_voice(au, v, au->t_xsrc, a[0])) return E_OUTOFMEMORY_;
    if (au->be.stream_open) au->be.stream_open(au->be.ctx, VOICE_STREAM(au, v), &v->fmt);
    be_set(au, v);
    return XA_OK;
}

/* ------------------------------------------------------------------------------------------ voices */
static uint32_t v_GetVoiceDetails(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {    /* XAUDIO2_VOICE_DETAILS: flags, channels, rate (12 bytes in 2.6) */
    sa2v_xa_voice *v = VOICE(o);
    if (!a[0]) return 0;
    sa2v_wr32(rt, a[0], v->flags); sa2v_wr32(rt, a[0] + 4, v->master ? v->in_channels : v->fmt.channels);
    sa2v_wr32(rt, a[0] + 8, v->master ? v->in_rate : v->fmt.rate);
    return 0;
}
static uint32_t v_void(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; (void)a; return XA_OK; }
static uint32_t v_GetEffectState(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; if (a[1]) sa2v_wr32(rt, a[1], 0); return 0; }
static uint32_t v_GetEffectParameters(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)o; if (a[1] && a[2]) sa2v_fill(rt, a[1], 0, a[2]); return XA_OK; }
static uint32_t v_GetFilter(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {            /* LowPassFilter, 1.0, 1.0 (= pass everything) */
    (void)o;
    uint32_t p = a[0] ? a[0] : 0;
    if (p) { sa2v_wr32(rt, p, 0); sa2v_wr32(rt, p + 4, sa2v_audio_f32bits(1.0f)); sa2v_wr32(rt, p + 8, sa2v_audio_f32bits(1.0f)); }
    return 0;
}
static uint32_t v_GetOutputFilter(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { uint32_t b[1] = { a[1] }; return v_GetFilter(rt, o, b); }
static uint32_t v_SetVolume(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    sa2v_audio *au = AU(rt); sa2v_xa_voice *v = VOICE(o);
    v->volume_bits = a[0];
    if (!v->master) be_set(au, v);
    return XA_OK;
}
static uint32_t v_GetVolume(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { if (a[0]) sa2v_wr32(rt, a[0], VOICE(o)->volume_bits); return 0; }
static uint32_t v_SetChannelVolumes(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; return a[0] ? XA_OK : XA_E_INVALID_CALL; }
static uint32_t v_GetChannelVolumes(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    (void)o;
    if (a[1]) for (uint32_t i = 0; i < a[0] && i < 8; i++) sa2v_wr32(rt, a[1] + 4 * i, sa2v_audio_f32bits(1.0f));
    return 0;
}
static uint32_t s_SetOutputMatrix(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {     /* dest, srcCh, dstCh, levels, opset */
    sa2v_xa_voice *v = VOICE(o);
    if (!a[3] || a[1] != v->fmt.channels || !a[2] || a[1] * a[2] > 12u) return XA_E_INVALID_CALL;
    for (uint32_t k = 0; k < a[1] * a[2]; k++) v->matrix[k] = sa2v_rd32(rt, a[3] + 4u * k);
    v->out_voice = a[0]; v->matrix_src = a[1]; v->matrix_dst = a[2]; v->matrix_calls++;
    { sa2v_audio *au = sa2v_audio_of(rt);
      if (au->be.stream_matrix) {
          float lv[12]; for (uint32_t k = 0; k < a[1] * a[2]; k++) lv[k] = sa2v_audio_f32(v->matrix[k]);
          au->be.stream_matrix(au->be.ctx, VOICE_STREAM(au, v), a[1], a[2], lv);
      } }
    return XA_OK;
}
static uint32_t s_GetOutputMatrix(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {     /* dest, srcCh, dstCh, levels */
    sa2v_xa_voice *v = VOICE(o);
    if (!a[3] || a[1] * a[2] > 12u) return 0;
    for (uint32_t k = 0; k < a[1] * a[2]; k++) {
        uint32_t bits = (v->matrix_calls && a[1] == v->matrix_src && a[2] == v->matrix_dst) ? v->matrix[k] : sa2v_audio_f32bits(k % (a[1] + 1u) == 0 ? 1.0f : 0.0f);
        sa2v_wr32(rt, a[3] + 4u * k, bits);
    }
    return 0;
}
static uint32_t v_Destroy(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    (void)a;
    sa2v_audio *au = AU(rt); sa2v_xa_voice *v = VOICE(o);
    if (!v->master) {
        settle(au, v, sa2v_now_us(rt));
        if (au->be.stream_close) au->be.stream_close(au->be.ctx, VOICE_STREAM(au, v));
        ev_purge(au, (unsigned)(v - au->xv));
    }
    v->used = 0; v->destroyed = 1;
    sa2v_com_free(o->com, o);
    return 0;
}
static uint32_t s_Start(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {                 /* flags, opset */
    sa2v_audio *au = AU(rt); sa2v_xa_voice *v = VOICE(o);
    if (a[0] != 0) return XA_E_INVALID_CALL;
    uint64_t now = tick(au);
    if (!v->running) {
        v->running = 1; v->last_us = now; v->frac = 0; v->starved = 0;
        if (au->be.stream_play) au->be.stream_play(au->be.ctx, VOICE_STREAM(au, v), 1);
        start_head(au, v, v->last_us);
    }
    v->start_calls++;
    sa2v_xaudio2_deliver(au);
    return XA_OK;
}
static uint32_t s_Stop(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    sa2v_audio *au = AU(rt); sa2v_xa_voice *v = VOICE(o);
    (void)a;                                                              /* XAUDIO2_PLAY_TAILS (no effects here) changes nothing */
    tick(au);
    if (v->running) { v->running = 0; if (au->be.stream_play) au->be.stream_play(au->be.ctx, VOICE_STREAM(au, v), 0); }
    v->stop_calls++;
    return XA_OK;
}
static uint32_t s_Submit(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {                /* pBuffer, pBufferWMA */
    sa2v_audio *au = AU(rt); sa2v_xa_voice *v = VOICE(o);
    if (!a[0] || a[1]) return XA_E_INVALID_CALL;
    uint32_t b[9];
    for (unsigned k = 0; k < 9; k++) b[k] = sa2v_rd32(rt, a[0] + 4u * k);   /* Flags, AudioBytes, pAudioData, PlayBegin, PlayLength, LoopBegin, LoopLength, LoopCount, pContext */
    if (rt->trapped) return XA_E_INVALID_CALL;
    uint32_t bs = v->fmt.block_align;
    if (!b[1] || b[1] % bs || !b[2] || !sa2v_gp(rt, b[2], b[1])) return XA_E_INVALID_CALL;
    uint32_t frames = b[1] / bs;
    uint32_t begin = b[3], end = b[4] ? b[3] + b[4] : frames;
    if (begin >= frames || end > frames || begin >= end) return XA_E_INVALID_CALL;
    uint32_t lb = 0, le = 0, lc = b[7];
    if (lc) {
        lb = b[5]; le = b[6] ? b[5] + b[6] : end;
        if (lc > 255u || lb < begin || le > end || lb >= le) return XA_E_INVALID_CALL;
    }
    if (v->qcount >= SA2V_XA_MAX_QUEUED) {
#ifdef __vita__
        if (__builtin_expect(sa2v_aud_diag, 0))
            sa2v_aud_diag_log("XA_EVT", "SUBMIT_QFULL v=%u q=%u", (unsigned)(v - au->xv), (unsigned)v->qcount);
#endif
        return XA_E_INVALID_CALL;
    }
    const uint64_t now = tick(au);                                        /* settle first: the queue shrank if buffers finished */
    if (v->qcount >= SA2V_XA_MAX_QUEUED) {
#ifdef __vita__
        if (__builtin_expect(sa2v_aud_diag, 0))
            sa2v_aud_diag_log("XA_EVT", "SUBMIT_QFULL v=%u q=%u", (unsigned)(v - au->xv), (unsigned)v->qcount);
#endif
        return XA_E_INVALID_CALL;
    }
    sa2v_xa_entry *e = &v->q[(v->qhead + v->qcount) % SA2V_XA_MAX_QUEUED];
    memset(e, 0, sizeof *e);
    e->data = b[2]; e->bytes = b[1]; e->frames = frames; e->begin = begin; e->end = end; e->cur = begin;
    e->loop_begin = lb; e->loop_end = le; e->loops_left = lc; e->ctx = b[8]; e->flags = b[0];
    XDBG("SUB %llu v=%u frames=%u play=%u..%u loops=%u flags=%x q=%u starved=%d\n", (unsigned long long)now, (unsigned)(v - au->xv), frames, begin, end, lc, b[0], v->qcount, v->starved);
    v->qcount++; v->submits++; v->submitted_bytes += b[1];
    if (v->running && v->qcount == 1) { v->last_us = now; v->frac = 0; v->starved = 0; }   /* a dry voice restarts on this buffer now */
    start_head(au, v, now);
    sa2v_xaudio2_deliver(au);
    return XA_OK;
}
static uint32_t s_Flush(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    sa2v_audio *au = AU(rt); sa2v_xa_voice *v = VOICE(o);
    (void)a;
    tick(au);
    /* FAudio (OpenSA2's decode of Wine): the head buffer survives only on a running voice that has started it */
    uint32_t keep = (v->running && v->qcount && v->q[v->qhead].started && v->q[v->qhead].cur > v->q[v->qhead].begin) ? 1u : 0u;
    while (v->qcount > keep) {
        unsigned last = (v->qhead + v->qcount - 1) % SA2V_XA_MAX_QUEUED;
        ev_push(au, (unsigned)(v - au->xv), SA2V_XEV_BUF_END, v->q[last].ctx, sa2v_now_us(rt));   /* flushed buffers get OnBufferEnd */
        v->qcount--; v->flushed++;
    }
    sa2v_xaudio2_deliver(au);
    return XA_OK;
}
static uint32_t s_ExitLoop(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    sa2v_xa_voice *v = VOICE(o); (void)rt; (void)a;
    if (v->qcount) v->q[v->qhead].loops_left = 0;
    return XA_OK;
}
static uint32_t s_GetState(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    sa2v_audio *au = AU(rt); sa2v_xa_voice *v = VOICE(o);
    if (!a[0]) return 0;
    tick(au);
    sa2v_wr32(rt, a[0], v->qcount ? v->q[v->qhead].ctx : 0u);
    sa2v_wr32(rt, a[0] + 4, v->qcount);
    sa2v_wr32(rt, a[0] + 8, (uint32_t)v->played); sa2v_wr32(rt, a[0] + 12, (uint32_t)(v->played >> 32));
    v->getstate_calls++;
    return 0;
}
static uint32_t s_SetFrequencyRatio(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {    /* ratio, opset */
    sa2v_audio *au = AU(rt); sa2v_xa_voice *v = VOICE(o);
    float r = sa2v_audio_f32(a[0]), hi = sa2v_audio_f32(v->max_ratio_bits), lo = 1.0f / 1024.0f;
    if (r != r) return XA_E_INVALID_CALL;
    tick(au);                                                             /* the old rate applies up to now */
    r = r > hi ? hi : (r > lo ? r : lo);
    v->ratio_bits = sa2v_audio_f32bits(r);
    be_set(au, v);
    return XA_OK;
}
static uint32_t s_GetFrequencyRatio(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { if (a[0]) sa2v_wr32(rt, a[0], VOICE(o)->ratio_bits); return 0; }
static uint32_t s_SetSourceSampleRate(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    sa2v_audio *au = AU(rt); sa2v_xa_voice *v = VOICE(o);
    if (a[0] < 1000u || a[0] > 200000u || v->qcount) return XA_E_INVALID_CALL;     /* only while no buffer is queued */
    (void)au;
    v->fmt.rate = a[0];
    return XA_OK;
}

#define M(s, n, nm, fn) {s, n, 0, nm, fn}
static const sa2v_com_method ROWS_XA[] = {
    M(0, 2, "QueryInterface", e_QI), M(1, 0, "AddRef", e_AddRef), M(2, 0, "Release", e_Release),
    M(3, 1, "GetDeviceCount", e_GetDeviceCount), M(4, 2, "GetDeviceDetails", e_GetDeviceDetails), M(5, 2, "Initialize", e_Initialize),
    M(6, 1, "RegisterForCallbacks", e_Register), M(7, 1, "UnregisterForCallbacks", e_Unregister),
    M(8, 7, "CreateSourceVoice", e_CreateSourceVoice), M(9, 7, "CreateSubmixVoice", NULL), M(10, 6, "CreateMasteringVoice", e_CreateMasteringVoice),
    M(11, 0, "StartEngine", e_Start), M(12, 0, "StopEngine", e_Stop), M(13, 1, "CommitChanges", e_ok),
    M(14, 1, "GetPerformanceData", NULL), M(15, 2, "SetDebugConfiguration", e_ok), {0, 0, 0, NULL, NULL}
};
#define COMMON(setm, getm) \
    M(0, 1, "GetVoiceDetails", v_GetVoiceDetails), M(1, 1, "SetOutputVoices", v_void), M(2, 1, "SetEffectChain", v_void), \
    M(3, 2, "EnableEffect", v_void), M(4, 2, "DisableEffect", v_void), M(5, 2, "GetEffectState", v_GetEffectState), \
    M(6, 4, "SetEffectParameters", v_void), M(7, 3, "GetEffectParameters", v_GetEffectParameters), M(8, 2, "SetFilterParameters", v_void), \
    M(9, 1, "GetFilterParameters", v_GetFilter), M(10, 3, "SetOutputFilterParameters", v_void), M(11, 2, "GetOutputFilterParameters", v_GetOutputFilter), \
    M(12, 2, "SetVolume", v_SetVolume), M(13, 1, "GetVolume", v_GetVolume), M(14, 3, "SetChannelVolumes", v_SetChannelVolumes), \
    M(15, 2, "GetChannelVolumes", v_GetChannelVolumes), M(16, 5, "SetOutputMatrix", setm), M(17, 4, "GetOutputMatrix", getm), \
    M(18, 0, "DestroyVoice", v_Destroy)
static const sa2v_com_method ROWS_MASTER[] = { COMMON(NULL, NULL), {0, 0, 0, NULL, NULL} };
static const sa2v_com_method ROWS_SRC[] = {
    COMMON(s_SetOutputMatrix, s_GetOutputMatrix),
    M(19, 2, "Start", s_Start), M(20, 2, "Stop", s_Stop), M(21, 2, "SubmitSourceBuffer", s_Submit), M(22, 0, "FlushSourceBuffers", s_Flush),
    M(23, 0, "Discontinuity", v_void), M(24, 1, "ExitLoop", s_ExitLoop), M(25, 1, "GetState", s_GetState),
    M(26, 2, "SetFrequencyRatio", s_SetFrequencyRatio), M(27, 1, "GetFrequencyRatio", s_GetFrequencyRatio), M(28, 1, "SetSourceSampleRate", s_SetSourceSampleRate),
    {0, 0, 0, NULL, NULL}
};

/* CoCreateInstance(CLSID_XAudio2 2.6, ..., iid, ppv) */
static uint32_t xa_create(sa2v_rt *rt, const uint8_t *iid, uint32_t ppv, void *ctx) {
    sa2v_audio *au = ctx;
    au->xa_cocreates++;
    if (!ppv) return E_POINTER_;
    if (memcmp(iid, SA2V_IID_IXAUDIO2, 16) && memcmp(iid, IID_IUnknown_, 16)) return E_NOINTERFACE_;
    sa2v_com_obj *o = sa2v_com_new(au->com, au->t_xa, au);
    if (!o) return E_OUTOFMEMORY_;
    au->xa_engine_refs++;
    sa2v_wr32(rt, ppv, o->addr);
    return XA_OK;
}

int sa2v_xaudio2_attach(sa2v_audio *a) {
    const sa2v_com_type t1 = {.name = "IXAudio2", .methods = ROWS_XA, .conv = SA2V_COM_STDCALL, .iunknown = 0, .iid = SA2V_IID_IXAUDIO2};
    const sa2v_com_type t2 = {.name = "IXAudio2MasteringVoice", .methods = ROWS_MASTER, .conv = SA2V_COM_STDCALL, .iunknown = 0, .iid = NULL};
    const sa2v_com_type t3 = {.name = "IXAudio2SourceVoice", .methods = ROWS_SRC, .conv = SA2V_COM_STDCALL, .iunknown = 0, .iid = NULL};
    a->t_xa = sa2v_com_register(a->com, &t1);
    a->t_xmaster = sa2v_com_register(a->com, &t2);
    a->t_xsrc = sa2v_com_register(a->com, &t3);
    if (a->t_xa < 0 || a->t_xmaster < 0 || a->t_xsrc < 0) return -1;
    return sa2v_com_register_class(a->com, SA2V_CLSID_XAUDIO2_26, xa_create, a);
}
