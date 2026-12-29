/* IDirectSound8 / IDirectSoundBuffer8 on the sa2v COM thunks. Silent: bytes are consumed by the runtime clock and offered to the
 * backend; nothing here makes sound. Method tables and argument counts (excluding `this`) come from OpenSA2's runtime/sa2_dsound.c
 * (GPL-3.0, (C) 2026 kittycache), checked there against the image's call sites. Cursor rules (OpenSA2, kept):
 *   advance = floor(elapsed_us * bytes_per_sec / 1e6), rounded DOWN to a whole block, carried exactly between settles;
 *   a fixed block-aligned write-cursor lead (default 15 ms) while playing, write == play when stopped;
 *   a non-looping buffer stops at its end and reports its last whole block (UNVERIFIED against real DirectSound; OpenSA2's choice);
 *   Play/Stop/SetCurrentPosition re-anchor. Arithmetic is 64-bit but never __int128 (dt * bytes_per_sec < 2^64 for dt < 5 years). */
#include "sa2v_audio.h"
#ifdef __vita__
#include "sa2v_aud_diag.h"
#endif
#include <string.h>

enum { DS_OK = 0, DSERR_ALREADYINIT = 0x88780005u, DSERR_INVALIDCALL = 0x88780032u, E_INVALIDARG_ = 0x80070057u,
       E_NOINTERFACE_ = 0x80004002u, E_POINTER_ = 0x80004003u, E_OUTOFMEMORY_ = 0x8007000Eu, E_FAIL_ = 0x80004005u,
       CLASS_E_NOAGG = 0x80040110u };
enum { DSBCAPS_PRIMARY = 1, DSBPLAY_LOOPING = 1, LOCK_FROMWRITECURSOR = 1, LOCK_ENTIREBUFFER = 2 };
#define PRIMARY_BYTES 65536u

static const uint8_t IID_IUnknown_[16]  = {0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46};
static const uint8_t IID_IDS[16]   = {0x83,0xFA,0x9A,0x27,0x81,0x49,0xCE,0x11,0xA5,0x21,0x00,0x20,0xAF,0x0B,0xE5,0x60};   /* {279AFA83-4981-11CE-A521-0020AF0BE560} */
static const uint8_t IID_IDS8[16]  = {0x93,0x7E,0x0A,0xC5,0x95,0xF3,0x34,0x48,0x9E,0xF6,0x7F,0xA9,0x9D,0xE5,0x09,0x66};   /* {C50A7E93-F395-4834-9EF6-7FA99DE50966} */
static const uint8_t IID_IDSB[16]  = {0x85,0xFA,0x9A,0x27,0x81,0x49,0xCE,0x11,0xA5,0x21,0x00,0x20,0xAF,0x0B,0xE5,0x60};   /* {279AFA85-4981-11CE-A521-0020AF0BE560} */
static const uint8_t IID_IDSB8[16] = {0x49,0xA4,0x25,0x68,0x24,0x75,0x82,0x4D,0x92,0x0F,0x50,0xE3,0x6A,0xB3,0xAB,0x1E};   /* {6825A449-7524-4D82-920F-50E36AB3AB1E} */

#define AU(rt) ((sa2v_audio *)(rt)->audio)
#define BUF(o) (&((sa2v_audio *)(o)->host)->ds[(o)->u[0]])
#define STREAM(a, b) ((uint32_t)((b) - (a)->ds))

/* ------------------------------------------------------------------------------------------ cursor model */
static void be_set(sa2v_audio *a, sa2v_ds_buf *b) {
    if (!a->be.stream_set) return;
    float ratio = b->freq ? (float)b->freq / (float)(b->fmt.rate ? b->fmt.rate : 1u) : 1.0f;
    a->be.stream_set(a->be.ctx, STREAM(a, b), sa2v_audio_db_to_gain_mb(b->volume_mb), (float)b->pan_mb / 10000.0f, ratio);
}
static void deliver(sa2v_audio *a, sa2v_ds_buf *b, uint32_t off, uint32_t n) {
    if (!n || !b->mem) return;
    b->bytes_played += n;
    if (a->be.stream_data) {
        uint8_t *p = sa2v_gp(a->rt, b->mem + off, n);
        if (p) a->be.stream_data(a->be.ctx, STREAM(a, b), &b->fmt, p, n);
    }
}
static uint32_t bytes_per_sec(const sa2v_ds_buf *b) {
    uint32_t rate = b->freq ? b->freq : b->fmt.rate;
    return rate * b->fmt.block_align;
}
/* bring the play cursor to `now`, delivering the consumed bytes */
static void settle(sa2v_audio *a, sa2v_ds_buf *b, uint64_t now) {
    if (!b->used) return;
    if (!b->playing || !b->bytes || !b->fmt.block_align) { b->last_us = now; return; }
    uint64_t dt = now > b->last_us ? now - b->last_us : 0;
    b->last_us = now;
#ifdef __vita__
    if (__builtin_expect(sa2v_aud_diag && dt > 30000ull, 0))
        sa2v_aud_diag_log("DS_EVT", "SETTLE_GAP id=%u dt_ms=%.1f loop=%u vol=%d", (unsigned)(b - a->ds), (double)dt / 1000.0, (unsigned)b->looping, (int)b->volume_mb);
#endif
    const uint64_t unit = 1000000ull * b->fmt.block_align;                  /* micro-bytes per block */
    uint64_t acc = (uint64_t)b->frac + dt * (uint64_t)bytes_per_sec(b);
    uint64_t blocks = acc / unit;
    b->frac = (uint32_t)(acc % unit);
    uint64_t adv = blocks * b->fmt.block_align;
    if (!adv) return;
    if (b->looping) {
        uint64_t left = adv, pos = b->pos;
        uint64_t cap = 2ull * b->bytes;                                    /* never hand the backend more than two laps */
        b->bytes_played += adv > cap ? adv - cap : 0;
        if (left > cap) { left = cap; }
        while (left) {
            uint32_t n = (uint32_t)(left < b->bytes - pos ? left : b->bytes - pos);
            deliver(a, b, (uint32_t)pos, n);
            pos += n; left -= n;
            if (pos >= b->bytes) pos = 0;
        }
        b->pos = (uint32_t)((b->pos + adv) % b->bytes);
    } else {
        if (b->pos + adv >= b->bytes) {
            deliver(a, b, b->pos, b->bytes - b->pos);
            b->pos = b->bytes - b->fmt.block_align;                         /* last whole block, then stop */
            b->playing = 0; b->halted++; b->frac = 0;
            if (a->be.stream_play) a->be.stream_play(a->be.ctx, STREAM(a, b), 0);
        } else {
            deliver(a, b, b->pos, (uint32_t)adv);
            b->pos += (uint32_t)adv;
        }
    }
}
void sa2v_dsound_settle_all(sa2v_audio *a, uint64_t now) {
    for (unsigned i = 0; i < SA2V_DS_MAX_BUFFERS; i++) if (a->ds[i].used) settle(a, &a->ds[i], now);
}
static uint32_t write_cursor(const sa2v_ds_buf *b) {
    return b->playing && b->bytes ? (b->pos + b->write_lead) % b->bytes : b->pos;
}

/* ------------------------------------------------------------------------------------------ formats */
static int read_wfx(sa2v_rt *rt, uint32_t p, sa2v_audio_fmt *f, uint32_t *avg) {
    uint8_t *w = sa2v_gp(rt, p, 16);
    if (!w) return 0;
    uint16_t tag = (uint16_t)(w[0] | w[1] << 8);
    f->channels = (uint16_t)(w[2] | w[3] << 8);
    f->rate = (uint32_t)w[4] | (uint32_t)w[5] << 8 | (uint32_t)w[6] << 16 | (uint32_t)w[7] << 24;
    *avg = (uint32_t)w[8] | (uint32_t)w[9] << 8 | (uint32_t)w[10] << 16 | (uint32_t)w[11] << 24;
    f->block_align = (uint16_t)(w[12] | w[13] << 8);
    f->bits = (uint16_t)(w[14] | w[15] << 8);
    if (tag == 0xFFFE) {                                                    /* WAVEFORMATEXTENSIBLE: tag = SubFormat.Data1 */
        uint8_t *x = sa2v_gp(rt, p + 24, 4);
        if (!x) return 0;
        tag = (uint16_t)(x[0] | x[1] << 8);
    }
    f->tag = tag;
    return f->channels >= 1 && f->channels <= 8 && f->block_align >= 1 && f->rate >= 1;
}

/* ------------------------------------------------------------------------------------------ IUnknown */
static int match(const uint8_t *iid, const uint8_t *id) { return !memcmp(iid, id, 16); }
static uint32_t qi_common(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a, int is_dev) {
    uint8_t iid[16];
    if (!a[1]) return E_POINTER_;
    sa2v_wr32(rt, a[1], 0);
    uint8_t *p = sa2v_gp(rt, a[0], 16);
    if (!p) return E_POINTER_;
    memcpy(iid, p, 16);
    int ok = match(iid, IID_IUnknown_) || (is_dev ? (match(iid, IID_IDS) || match(iid, IID_IDS8)) : (match(iid, IID_IDSB) || match(iid, IID_IDSB8)));
    if (!ok) return E_NOINTERFACE_;
    sa2v_wr32(rt, a[1], o->addr); o->refs++;
    return DS_OK;
}
static uint32_t dev_QI(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { return qi_common(rt, o, a, 1); }
static uint32_t buf_QI(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { return qi_common(rt, o, a, 0); }
static uint32_t u_AddRef(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)a; return ++o->refs; }
static int store_new(sa2v_audio *au, uint32_t bytes, int fill) {
    for (unsigned i = 0; i < SA2V_DS_MAX_BUFFERS; i++) if (!au->ds_store[i].refs) {
        uint32_t m = sa2v_heap_alloc(au->rt, SA2V_AUDIO_HEAP_TAG, bytes, 0);
        if (!m) return -1;
        sa2v_fill(au->rt, m, fill, bytes);
        au->ds_store[i].mem = m; au->ds_store[i].refs = 1; au->ds_alloc_bytes += bytes;
        return (int)i;
    }
    return -1;
}
static void store_unref(sa2v_audio *au, unsigned i) {
    if (au->ds_store[i].refs && --au->ds_store[i].refs == 0) { sa2v_heap_free(au->rt, SA2V_AUDIO_HEAP_TAG, au->ds_store[i].mem); au->ds_store[i].mem = 0; }
}
static uint32_t dev_Release(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    (void)rt; (void)a;
    if (!o->refs) return 0;
    if (--o->refs == 0) { sa2v_com_free(o->com, o); return 0; }
    return o->refs;
}
static uint32_t buf_Release(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    (void)a;
    sa2v_audio *au = AU(rt);
    if (!o->refs) return 0;
    if (--o->refs == 0) {
        sa2v_ds_buf *b = BUF(o);
        settle(au, b, sa2v_now_us(rt));
        b->released = 1; b->playing = 0;
        if (!b->primary && au->be.stream_close) au->be.stream_close(au->be.ctx, STREAM(au, b));
        store_unref(au, b->store);
        b->mem = 0; b->used = 0;
        if (au->ds_primary_obj == o->addr) au->ds_primary_obj = 0;
        sa2v_com_free(o->com, o);
        return 0;
    }
    return o->refs;
}

/* ------------------------------------------------------------------------------------------ IDirectSound8 */
static sa2v_ds_buf *slot_new(sa2v_audio *au, unsigned *idx) {
    for (unsigned i = 0; i < SA2V_DS_MAX_BUFFERS; i++) if (!au->ds[i].used) { memset(&au->ds[i], 0, sizeof au->ds[i]); au->ds[i].used = 1; *idx = i; return &au->ds[i]; }
    return NULL;
}
static uint32_t buf_wrap(sa2v_audio *au, sa2v_ds_buf *b, unsigned idx, uint32_t ppv) {
    sa2v_com_obj *o = sa2v_com_new(au->com, au->t_dsb, au);
    if (!o) { store_unref(au, b->store); b->used = 0; return E_OUTOFMEMORY_; }
    o->u[0] = idx;
    sa2v_wr32(au->rt, ppv, o->addr);
    au->ds_buffers_created++;
    return DS_OK;
}
static uint32_t dev_CreateSoundBuffer(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {   /* desc, ppBuf, pUnkOuter */
    sa2v_audio *au = AU(rt); (void)o;
    if (!a[1]) return E_INVALIDARG_;
    sa2v_wr32(rt, a[1], 0);
    if (a[2]) return CLASS_E_NOAGG;
    uint8_t *d = sa2v_gp(rt, a[0], 20);
    if (!d) return E_INVALIDARG_;
    uint32_t size = sa2v_rd32(rt, a[0]), flags = sa2v_rd32(rt, a[0] + 4), bytes = sa2v_rd32(rt, a[0] + 8), wfx = sa2v_rd32(rt, a[0] + 16);
    if (rt->trapped) return E_INVALIDARG_;
    if (size != 20 && size != 36) return E_INVALIDARG_;
    unsigned idx;
    if (flags & DSBCAPS_PRIMARY) {
        if (wfx || bytes) return E_INVALIDARG_;
        sa2v_com_obj *po = au->ds_primary_obj ? sa2v_com_lookup(au->com, au->ds_primary_obj) : NULL;
        if (po) { po->refs++; sa2v_wr32(rt, a[1], po->addr); return DS_OK; }          /* there is one primary buffer: hand it out again */
        sa2v_ds_buf *b = slot_new(au, &idx);
        if (!b) return E_OUTOFMEMORY_;
        b->primary = 1; b->flags = flags;
        b->fmt.tag = 1; b->fmt.channels = 2; b->fmt.rate = 22050; b->fmt.bits = 16; b->fmt.block_align = 4; b->avg_bytes = 22050u * 4u;
        b->bytes = PRIMARY_BYTES;
        int st = store_new(au, b->bytes, 0);
        if (st < 0) { b->used = 0; return E_OUTOFMEMORY_; }
        b->store = (uint8_t)st; b->mem = au->ds_store[st].mem;
        b->write_lead = (uint32_t)(((uint64_t)b->avg_bytes * au->write_lead_us / 1000000ull) / b->fmt.block_align) * b->fmt.block_align;
        uint32_t hr = buf_wrap(au, b, idx, a[1]);
        if (hr == DS_OK) au->ds_primary_obj = sa2v_rd32(rt, a[1]);
        return hr;
    }
    sa2v_audio_fmt f; uint32_t avg;
    memset(&f, 0, sizeof f);
    if (!wfx || !read_wfx(rt, wfx, &f, &avg)) return E_INVALIDARG_;
    if (bytes < 4u || bytes > 0x0FFFFFFFu || f.rate < 100u || f.rate > 200000u) return E_INVALIDARG_;
    bytes -= bytes % f.block_align;                                          /* real DirectSound rounds the size to a whole block */
    if (!bytes) return E_INVALIDARG_;
    sa2v_ds_buf *b = slot_new(au, &idx);
    if (!b) return E_OUTOFMEMORY_;
    b->flags = flags; b->fmt = f; b->avg_bytes = avg ? avg : f.rate * f.block_align; b->bytes = bytes;
    int st = store_new(au, bytes, f.bits == 8 ? 0x80 : 0);                  /* silence */
    if (st < 0) { b->used = 0; return E_OUTOFMEMORY_; }
    b->store = (uint8_t)st; b->mem = au->ds_store[st].mem;
    b->write_lead = (uint32_t)(((uint64_t)f.rate * f.block_align * au->write_lead_us / 1000000ull) / f.block_align) * f.block_align;
    if (b->write_lead >= bytes) b->write_lead = 0;
    b->last_us = sa2v_now_us(rt);
    sa2v_audio_ensure_open(au);
    if (au->be.stream_open) au->be.stream_open(au->be.ctx, STREAM(au, b), &b->fmt);
    uint32_t hr = buf_wrap(au, b, idx, a[1]);
    if (hr == DS_OK) be_set(au, b);
    return hr;
}
static uint32_t dev_GetCaps(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {      /* DSCAPS (96 bytes) of a software-only device */
    (void)o;
    if (!a[0] || sa2v_rd32(rt, a[0]) != 96) return E_INVALIDARG_;
    sa2v_fill(rt, a[0] + 4, 0, 92);
    sa2v_wr32(rt, a[0] + 4, 0xF1Fu);          /* DSCAPS_PRIMARYMONO|STEREO|8BIT|16BIT|CONTINUOUSRATE|SECONDARYMONO|STEREO|8BIT|16BIT. Invented, labelled HYPOTHESIS */
    sa2v_wr32(rt, a[0] + 8, 100); sa2v_wr32(rt, a[0] + 12, 200000); sa2v_wr32(rt, a[0] + 16, 1);
    return DS_OK;
}
static uint32_t dev_Duplicate(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {    /* pSrc, ppDup */
    sa2v_audio *au = AU(rt); (void)o;
    if (!a[1]) return E_INVALIDARG_;
    sa2v_wr32(rt, a[1], 0);
    sa2v_com_obj *so = sa2v_com_lookup(au->com, a[0]);
    if (!so || so->type != au->t_dsb) return E_INVALIDARG_;
    sa2v_ds_buf *src = BUF(so);
    if (src->primary) return E_INVALIDARG_;
    unsigned idx;
    sa2v_ds_buf *b = slot_new(au, &idx);
    if (!b) return E_OUTOFMEMORY_;
    *b = *src; b->playing = 0; b->looping = 0; b->pos = 0; b->frac = 0; b->released = 0; b->used = 1;
    b->play_calls = b->stop_calls = b->lock_calls = b->unlock_calls = b->getpos_calls = b->setpos_calls = 0; b->halted = 0; b->bytes_played = 0;
    au->ds_store[b->store].refs++;
    b->last_us = sa2v_now_us(rt);
    if (au->be.stream_open) au->be.stream_open(au->be.ctx, STREAM(au, b), &b->fmt);
    uint32_t hr = buf_wrap(au, b, idx, a[1]);
    if (hr == DS_OK) be_set(au, b);
    return hr;
}
static uint32_t dev_SetCooperativeLevel(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {   /* hwnd, level */
    (void)o;
    if (a[1] < 1 || a[1] > 4) return E_INVALIDARG_;
    AU(rt)->ds_coop_level = a[1];
    return DS_OK;
}
static uint32_t dev_ok(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; (void)a; return DS_OK; }        /* Compact, SetSpeakerConfig */
static uint32_t dev_GetSpeakerConfig(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    (void)o;
    if (!a[0]) return E_INVALIDARG_;
    sa2v_wr32(rt, a[0], 0x00140004u);         /* DSSPEAKER_STEREO with wide geometry. Invented, HYPOTHESIS */
    return DS_OK;
}
static uint32_t dev_Initialize(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; (void)a; return DSERR_ALREADYINIT; }
static uint32_t dev_VerifyCertification(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    (void)o;
    if (!a[0]) return E_INVALIDARG_;
    sa2v_wr32(rt, a[0], 0);                   /* DS_CERTIFIED */
    return DS_OK;
}

/* ------------------------------------------------------------------------------------------ IDirectSoundBuffer8 */
#define LIVE(rt, o) sa2v_audio *au = AU(rt); sa2v_ds_buf *b = BUF(o); (void)au; (void)b

static uint32_t b_GetCaps(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    LIVE(rt, o);
    if (!a[0] || sa2v_rd32(rt, a[0]) != 20) return E_INVALIDARG_;
    sa2v_wr32(rt, a[0] + 4, b->flags); sa2v_wr32(rt, a[0] + 8, b->bytes); sa2v_wr32(rt, a[0] + 12, 0); sa2v_wr32(rt, a[0] + 16, 0);
    return DS_OK;
}
static uint32_t b_GetCurrentPosition(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {   /* pPlay, pWrite (either may be NULL) */
    LIVE(rt, o);
    settle(au, b, sa2v_now_us(rt));
    b->getpos_calls++;
    if (a[0]) sa2v_wr32(rt, a[0], b->pos);
    if (a[1]) sa2v_wr32(rt, a[1], write_cursor(b));
    return DS_OK;
}
static uint32_t b_GetFormat(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {            /* pwfx, size, pWritten */
    LIVE(rt, o);
    if (!a[0] && !a[2]) return E_INVALIDARG_;
    uint8_t w[18];
    w[0] = (uint8_t)b->fmt.tag; w[1] = (uint8_t)(b->fmt.tag >> 8); w[2] = (uint8_t)b->fmt.channels; w[3] = (uint8_t)(b->fmt.channels >> 8);
    for (int i = 0; i < 4; i++) w[4 + i] = (uint8_t)(b->fmt.rate >> (8 * i));
    for (int i = 0; i < 4; i++) w[8 + i] = (uint8_t)(b->avg_bytes >> (8 * i));
    w[12] = (uint8_t)b->fmt.block_align; w[13] = (uint8_t)(b->fmt.block_align >> 8); w[14] = (uint8_t)b->fmt.bits; w[15] = (uint8_t)(b->fmt.bits >> 8); w[16] = w[17] = 0;
    uint32_t n = 0;
    if (a[0]) { n = a[1] < 18u ? a[1] : 18u; if (n) sa2v_wr(rt, a[0], w, n); }
    else n = 18;
    if (a[2]) sa2v_wr32(rt, a[2], n);
    return DS_OK;
}
static uint32_t b_GetVolume(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { LIVE(rt, o); if (!a[0]) return E_INVALIDARG_; sa2v_wr32(rt, a[0], (uint32_t)b->volume_mb); return DS_OK; }
static uint32_t b_GetPan(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { LIVE(rt, o); if (!a[0]) return E_INVALIDARG_; sa2v_wr32(rt, a[0], (uint32_t)b->pan_mb); return DS_OK; }
static uint32_t b_GetFrequency(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { LIVE(rt, o); if (!a[0]) return E_INVALIDARG_; sa2v_wr32(rt, a[0], b->freq ? b->freq : b->fmt.rate); return DS_OK; }
static uint32_t b_GetStatus(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    LIVE(rt, o);
    if (!a[0]) return E_INVALIDARG_;
    settle(au, b, sa2v_now_us(rt));
    sa2v_wr32(rt, a[0], (b->playing ? 1u : 0u) | (b->playing && b->looping ? 4u : 0u));
    return DS_OK;
}
static uint32_t b_Initialize(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; (void)a; return DSERR_ALREADYINIT; }
static uint32_t b_Lock(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {                 /* off, bytes, pp1, pcb1, pp2, pcb2, flags */
    LIVE(rt, o);
    uint32_t off = a[0], n = a[1], fl = a[6];
    if (!a[2] || !a[3]) return E_INVALIDARG_;
    sa2v_wr32(rt, a[2], 0); sa2v_wr32(rt, a[3], 0);
    if (a[4]) sa2v_wr32(rt, a[4], 0);
    if (a[5]) sa2v_wr32(rt, a[5], 0);
    if (fl & LOCK_ENTIREBUFFER) { off = 0; n = b->bytes; }
    else if (fl & LOCK_FROMWRITECURSOR) { settle(au, b, sa2v_now_us(rt)); off = write_cursor(b); }
    if (off >= b->bytes || n > b->bytes) return E_INVALIDARG_;
    uint32_t n1 = n < b->bytes - off ? n : b->bytes - off, n2 = n - n1;
    sa2v_wr32(rt, a[2], b->mem + off); sa2v_wr32(rt, a[3], n1);
    if (n2 && a[4] && a[5]) { sa2v_wr32(rt, a[4], b->mem); sa2v_wr32(rt, a[5], n2); }
    else if (n2) { n2 = 0; sa2v_wr32(rt, a[3], n1); }                      /* caller did not ask for the wrapped part: hand back the first only */
    b->lock_off = off; b->lock_len = n1 + n2; b->locked = 1; b->lock_calls++;
    return DS_OK;
}
static uint32_t b_Unlock(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {               /* p1, cb1, p2, cb2 */
    LIVE(rt, o);
    if (a[0] && (a[0] < b->mem || a[0] + a[1] > b->mem + b->bytes)) return E_INVALIDARG_;
    if (a[2] && (a[2] < b->mem || a[2] + a[3] > b->mem + b->bytes)) return E_INVALIDARG_;
    if (!a[0] && !a[2]) return E_INVALIDARG_;
    b->locked = 0; b->unlock_calls++;
    return DS_OK;
}
void (*sa2v_dsound_lat_play)(uint32_t id, int looping);   /* runtime/native/sa2v_musiclat.c; NULL = off */
static uint32_t b_Play(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {                 /* reserved, priority, flags */
    LIVE(rt, o);
    if (a[0] != 0) return E_INVALIDARG_;
    uint64_t now = sa2v_now_us(rt);
    settle(au, b, now);
    b->looping = (a[2] & DSBPLAY_LOOPING) ? 1 : 0;
    if (sa2v_dsound_lat_play) sa2v_dsound_lat_play(STREAM(au, b), b->looping);   /* MUSICLAT (run.cfg music_lat): which buffers loop (music) */
    if (!b->playing) {
        b->playing = 1; b->last_us = now; b->frac = 0;
        if (b->halted && !b->looping) { /* replay after a natural stop continues from the held position */ }
        if (au->be.stream_play) au->be.stream_play(au->be.ctx, STREAM(au, b), 1);
#ifdef __vita__
        if (__builtin_expect(sa2v_aud_diag, 0)) {
            const uint64_t t0 = sa2v_aud_diag_vox_t0_us;
            const uint64_t cur = sa2v_aud_diag_now_us();
            const double dt_ms = (t0 && cur >= t0) ? (double)(cur - t0) / 1000.0 : -1.0;
            sa2v_aud_diag_log("DS_EVT", "PLAY id=%u loop=%u vol=%d bytes=%u dt_req=%.1fms",
                              (unsigned)(b - au->ds), (unsigned)b->looping, (int)b->volume_mb, (unsigned)b->bytes, dt_ms);
        }
#endif
    }
    b->play_calls++;
    return DS_OK;
}
static uint32_t b_Stop(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    LIVE(rt, o); (void)a;
    settle(au, b, sa2v_now_us(rt));
    if (b->playing) {
        b->playing = 0;
        if (au->be.stream_play) au->be.stream_play(au->be.ctx, STREAM(au, b), 0);
#ifdef __vita__
        if (__builtin_expect(sa2v_aud_diag, 0))
            sa2v_aud_diag_log("DS_EVT", "STOP id=%u loop=%u", (unsigned)(b - au->ds), (unsigned)b->looping);
#endif
    }
    b->stop_calls++;
    return DS_OK;
}
static uint32_t b_SetCurrentPosition(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    LIVE(rt, o);
    if (a[0] >= b->bytes) return E_INVALIDARG_;
    settle(au, b, sa2v_now_us(rt));
    b->pos = a[0] - a[0] % b->fmt.block_align; b->frac = 0; b->setpos_calls++;
    return DS_OK;
}
static uint32_t b_SetFormat(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    LIVE(rt, o);
    if (!b->primary) return DSERR_INVALIDCALL;
    sa2v_audio_fmt f; uint32_t avg;
    memset(&f, 0, sizeof f);
    if (!a[0] || !read_wfx(rt, a[0], &f, &avg)) return E_INVALIDARG_;
    b->fmt = f; b->avg_bytes = avg ? avg : f.rate * f.block_align;
    b->write_lead = (uint32_t)(((uint64_t)b->avg_bytes * au->write_lead_us / 1000000ull) / f.block_align) * f.block_align;
    b->bytes = PRIMARY_BYTES - PRIMARY_BYTES % f.block_align;
    return DS_OK;
}
static uint32_t b_SetVolume(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    LIVE(rt, o);
    int32_t v = (int32_t)a[0];
    if (v < -10000 || v > 0) return E_INVALIDARG_;
    b->volume_mb = v; be_set(au, b);
    return DS_OK;
}
static uint32_t b_SetPan(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    LIVE(rt, o);
    int32_t v = (int32_t)a[0];
    if (v < -10000 || v > 10000) return E_INVALIDARG_;
    b->pan_mb = v; be_set(au, b);
    return DS_OK;
}
static uint32_t b_SetFrequency(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    LIVE(rt, o);
    if (a[0] != 0 && (a[0] < 100u || a[0] > 200000u)) return E_INVALIDARG_;
    settle(au, b, sa2v_now_us(rt));
    b->freq = a[0] == b->fmt.rate ? 0 : a[0]; b->frac = 0; be_set(au, b);
    return DS_OK;
}
static uint32_t b_ok(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; (void)a; return DS_OK; }   /* Restore */

#define M(s, n, nm, fn) {s, n, 0, nm, fn}
static const sa2v_com_method ROWS_DS[] = {
    M(0, 2, "QueryInterface", dev_QI), M(1, 0, "AddRef", u_AddRef), M(2, 0, "Release", dev_Release),
    M(3, 3, "CreateSoundBuffer", dev_CreateSoundBuffer), M(4, 1, "GetCaps", dev_GetCaps), M(5, 2, "DuplicateSoundBuffer", dev_Duplicate),
    M(6, 2, "SetCooperativeLevel", dev_SetCooperativeLevel), M(7, 0, "Compact", dev_ok), M(8, 1, "GetSpeakerConfig", dev_GetSpeakerConfig),
    M(9, 1, "SetSpeakerConfig", dev_ok), M(10, 1, "Initialize", dev_Initialize), M(11, 1, "VerifyCertification", dev_VerifyCertification),
    {0, 0, 0, NULL, NULL}
};
static const sa2v_com_method ROWS_DSB[] = {
    M(0, 2, "QueryInterface", buf_QI), M(1, 0, "AddRef", u_AddRef), M(2, 0, "Release", buf_Release),
    M(3, 1, "GetCaps", b_GetCaps), M(4, 2, "GetCurrentPosition", b_GetCurrentPosition), M(5, 3, "GetFormat", b_GetFormat),
    M(6, 1, "GetVolume", b_GetVolume), M(7, 1, "GetPan", b_GetPan), M(8, 1, "GetFrequency", b_GetFrequency), M(9, 1, "GetStatus", b_GetStatus),
    M(10, 2, "Initialize", b_Initialize), M(11, 7, "Lock", b_Lock), M(12, 3, "Play", b_Play), M(13, 1, "SetCurrentPosition", b_SetCurrentPosition),
    M(14, 1, "SetFormat", b_SetFormat), M(15, 1, "SetVolume", b_SetVolume), M(16, 1, "SetPan", b_SetPan), M(17, 1, "SetFrequency", b_SetFrequency),
    M(18, 0, "Stop", b_Stop), M(19, 4, "Unlock", b_Unlock), M(20, 0, "Restore", b_ok),
    M(21, 3, "SetFX", NULL), M(22, 3, "AcquireResources", NULL), M(23, 4, "GetObjectInPath", NULL),
    {0, 0, 0, NULL, NULL}
};

/* dsound.dll!Ordinal#11 */
uint32_t sa2v_dsound_create(sa2v_rt *rt, const uint32_t *a) {            /* pcGuidDevice, ppDS8, pUnkOuter */
    sa2v_audio *au = AU(rt);
    au->ds_create_calls++;
    if (!a[1]) return E_INVALIDARG_;
    sa2v_wr32(rt, a[1], 0);
    if (a[2]) return CLASS_E_NOAGG;
    sa2v_com_obj *o = sa2v_com_new(au->com, au->t_ds, au);
    if (!o) return E_OUTOFMEMORY_;
    sa2v_audio_ensure_open(au);
    sa2v_wr32(rt, a[1], o->addr);
    au->ds_devices++;
    return DS_OK;
}

int sa2v_dsound_attach(sa2v_audio *a) {
    const sa2v_com_type t1 = {.name = "IDirectSound8", .methods = ROWS_DS, .conv = SA2V_COM_STDCALL, .iunknown = 0, .iid = IID_IDS8};
    const sa2v_com_type t2 = {.name = "IDirectSoundBuffer8", .methods = ROWS_DSB, .conv = SA2V_COM_STDCALL, .iunknown = 0, .iid = IID_IDSB8};
    a->t_ds = sa2v_com_register(a->com, &t1);
    a->t_dsb = sa2v_com_register(a->com, &t2);
    return a->t_ds < 0 || a->t_dsb < 0 ? -1 : 0;
}
