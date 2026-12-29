/* sa2v_optaudio.c: music + menu sounds for the pre-boot GAME SETTINGS screen (see sa2v_optaudio.h).
 * Self-contained: touches none of the game's audio (runtime/audio, sa2v_aud2*, native snd); its only device is one
 * sceAudioOut BGM port that is released before sa2v_optscreen_run returns. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_optaudio.h"
#include "sa2v_optscreen.h"   /* SA2V_OS_SND_* */
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* ------------------------------------------------------------------------------------------------ ADX decoder */
int sa2v_adx_open(sa2v_adx *a, const uint8_t *d, uint32_t len) {
    memset(a, 0, sizeof *a);
    if (!d || len < 0x2C || d[0] != 0x80 || d[4] != 3 || d[5] != 18 || d[6] != 4) return -1;
    a->d = d; a->len = len;
    a->off = be16(d + 2) + 4u;
    a->nch = d[7]; a->rate = be32(d + 8); a->ns = be32(d + 12);
    if ((a->nch != 1 && a->nch != 2) || !a->rate || !a->ns || a->off >= len) return -2;
    const uint32_t frames = (a->ns + 31u) / 32u;
    if ((uint64_t)a->off + (uint64_t)frames * 18u * a->nch > len) return -3;          /* truncated file */
    const double cut = be16(d + 16);
    const double x = sqrt(2.0) - cos(2.0 * M_PI * cut / (double)a->rate), y = sqrt(2.0) - 1.0;
    const double c = (x - sqrt((x + y) * (x - y))) / y;
    a->k1 = (int32_t)(c * 2.0 * 4096.0); a->k2 = (int32_t)(-c * c * 4096.0);           /* truncation, as _ftol */
    a->c1 = (float)a->k1 * (1.0f / 4096.0f); a->c2 = (float)a->k2 * (1.0f / 4096.0f);   /* 0x854120 -> 0x853A30 */
    if (d[0x12] == 3 && be32(d + 0x18) == 1) {
        a->loop_start = be32(d + 0x1C); a->loop_end = be32(d + 0x24);
        a->loop = a->loop_start < a->loop_end && a->loop_end <= a->ns;
    }
    return 0;
}

/* the game decoder's float model (sa2v_aud2_src.c frame_fast, from 0x853A30): y = p1*c1 + p2*c2 + nib*scale/32768,
 * history kept unclamped in float, + the anti-denormal constant (0x89A810) after each 32-sample frame */
#define ADX_K 1.9074068404734135e-06f
static inline int32_t adx_sample(sa2v_adx *a, uint32_t ch, uint32_t s) {
    const uint8_t *p = a->d + a->off + ((s >> 5) * a->nch + ch) * 18u;
    const float sc = (float)((be16(p) & 0x1FFFu) + 1u) * (1.0f / 32768.0f);
    const uint32_t k = s & 31u, b = p[2 + (k >> 1)];
    int32_t n = (int32_t)((k & 1u) ? (b & 15u) : (b >> 4));
    if (n & 8) n -= 16;
    const float y = (a->h1[ch] * a->c1 + a->h2[ch] * a->c2) + (float)n * sc;
    a->h2[ch] = a->h1[ch]; a->h1[ch] = y;
    if (k == 31u) { a->h1[ch] += ADX_K; a->h2[ch] += ADX_K; }
    const float v = y * 32768.0f;
    return v <= -32768.0f ? -32768 : v >= 32767.0f ? 32767 : (int32_t)lrintf(v);
}

int sa2v_adx_read(sa2v_adx *a, int16_t *out, int frames) {
    int i = 0;
    for (; i < frames; i++) {
        if (a->loop && a->pos == a->loop_end) {           /* jump back with the history the first pass had there */
            a->pos = a->loop_start;
            for (uint32_t ch = 0; ch < a->nch; ch++) { a->h1[ch] = a->s1[ch]; a->h2[ch] = a->s2[ch]; }
        }
        if (a->pos >= a->ns) break;
        if (a->loop && !a->snap && a->pos == a->loop_start) {
            for (uint32_t ch = 0; ch < a->nch; ch++) { a->s1[ch] = a->h1[ch]; a->s2[ch] = a->h2[ch]; }
            a->snap = 1;
        }
        const int32_t l = adx_sample(a, 0, a->pos);
        const int32_t r = a->nch == 2 ? adx_sample(a, 1, a->pos) : l;
        out[2 * i] = (int16_t)l; out[2 * i + 1] = (int16_t)r;
        a->pos++;
    }
    return i;
}

/* ------------------------------------------------------------------------------------------------ core */
int sa2v_oa_clip_for_tag(uint32_t tag) {
    switch (tag) {
    case 0x8000: return SA2V_OA_CLIP_MOVE;
    case 0x8001: return SA2V_OA_CLIP_SELECT;
    case 0x8009: return SA2V_OA_CLIP_BACK;
    case 0x800A: return SA2V_OA_CLIP_REFUSED;
    default: return -1;
    }
}

int sa2v_oa_clip_for_sound(int os_snd) {
    switch (os_snd) {
    case SA2V_OS_SND_MOVE: case SA2V_OS_SND_CHANGE: return SA2V_OA_CLIP_MOVE;
    case SA2V_OS_SND_SELECT: return SA2V_OA_CLIP_SELECT;
    case SA2V_OS_SND_BACK: return SA2V_OA_CLIP_BACK;
    default: return -1;
    }
}

int sa2v_oa_init(sa2v_oa_core *c, const uint8_t *b, uint32_t len) {
    memset(c, 0, sizeof *c);
    for (int v = 0; v < SA2V_OA_VOICES; v++) c->voice[v].clip = -1;
    c->music_q8 = 166; c->sfx_q8 = 230;                     /* music a bit under the effects (~ -3.8 dB / -0.9 dB) */
    c->done = 1;
    if (!b || len < 16 || memcmp(b, "SA2A", 4) || le32(b + 4) != SA2V_OA_VERSION) return 0;
    const uint32_t rate = le32(b + 8), n = le32(b + 12);
    if (rate < 8000 || rate > 48000 || n > 64 || 16u + 16u * n > len) return 0;
    c->rate = rate;
    int parts = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *e = b + 16 + 16 * i;
        const uint32_t kind = le32(e), tag = le32(e + 4), off = le32(e + 8), size = le32(e + 12);
        if (off > len || size > len - off || (off & 3u)) continue;
        if (kind == SA2V_OA_KIND_ADX && tag == 0 && !c->have_music) {
            if (sa2v_adx_open(&c->music, b + off, size) == 0 && c->music.rate == rate) { c->have_music = 1; parts++; }
        } else if (kind == SA2V_OA_KIND_PCM) {
            const int k = sa2v_oa_clip_for_tag(tag);
            if (k >= 0 && !c->clip[k].pcm && size >= 2) {
                c->clip[k].pcm = (const int16_t *)(const void *)(b + off); c->clip[k].n = size / 2u; parts++;
            }
        }
    }
    c->done = parts == 0;
    return parts;
}

void sa2v_oa_play(sa2v_oa_core *c, int clip) {
    if (clip >= 0 && clip < SA2V_OA_NCLIP && c->clip[clip].pcm) __atomic_fetch_add(&c->pend[clip], 1, __ATOMIC_RELEASE);
}

void sa2v_oa_fade_out(sa2v_oa_core *c, int frames) {
    __atomic_store_n(&c->fade_req, frames > 0 ? frames : 1, __ATOMIC_RELEASE);
}

static void start_voice(sa2v_oa_core *c, int clip) {
    int best = 0;
    uint32_t far = 0;
    for (int v = 0; v < SA2V_OA_VOICES; v++) {
        if (c->voice[v].clip < 0) { best = v; break; }
        if (c->voice[v].pos >= far) { far = c->voice[v].pos; best = v; }   /* all busy: the one furthest along */
    }
    c->voice[best].clip = clip; c->voice[best].pos = 0;
}

int sa2v_oa_mix(sa2v_oa_core *c, int16_t *out, int frames) {
    if (__atomic_load_n(&c->done, __ATOMIC_ACQUIRE)) { memset(out, 0, (size_t)frames * 4u); return 0; }
    for (int k = 0; k < SA2V_OA_NCLIP; k++)
        if (__atomic_exchange_n(&c->pend[k], 0, __ATOMIC_ACQUIRE)) start_voice(c, k);   /* repeats in one buffer: once */
    const int fr = __atomic_load_n(&c->fade_req, __ATOMIC_ACQUIRE);
    if (fr && !c->fade_len) { c->fade_len = c->fade_left = fr; }
    int got = 0;
    if (c->have_music) got = sa2v_adx_read(&c->music, out, frames);
    if (got < frames) memset(out + 2 * got, 0, (size_t)(frames - got) * 4u);
    for (int i = 0; i < frames; i++) {
        int32_t l = out[2 * i] * c->music_q8, r = out[2 * i + 1] * c->music_q8;
        int32_t s = 0;
        for (int v = 0; v < SA2V_OA_VOICES; v++) {
            const int k = c->voice[v].clip;
            if (k < 0) continue;
            s += c->clip[k].pcm[c->voice[v].pos];
            if (++c->voice[v].pos >= c->clip[k].n) c->voice[v].clip = -1;
        }
        s *= c->sfx_q8;
        l += s; r += s;
        if (c->fade_len) {
            const int64_t g = c->fade_left > 0 ? c->fade_left : 0;
            l = (int32_t)((int64_t)l * g / c->fade_len); r = (int32_t)((int64_t)r * g / c->fade_len);
            if (c->fade_left > 0) c->fade_left--;
        }
        l >>= 8; r >>= 8;
        out[2 * i] = (int16_t)(l < -32768 ? -32768 : l > 32767 ? 32767 : l);
        out[2 * i + 1] = (int16_t)(r < -32768 ? -32768 : r > 32767 ? 32767 : r);
    }
    if (c->fade_len && c->fade_left == 0) c->done = 1;
    return !c->done;
}

/* ------------------------------------------------------------------------------------------------ Vita driver */
#ifdef __vita__
#include <psp2/audioout.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#define OA_GRAIN 512                    /* frames per output: 16 ms at 32 kHz (multiple of 64) */
#define OA_FADE_MS 300

static struct {
    int on;
    SceUID mem, thread;
    int port;
    sa2v_oa_core core;
    int16_t buf[2][OA_GRAIN * 2];
    int outs, out_err;                  /* outputs done / first error (read after the join) */
} oa = { .on = 0, .mem = -1, .thread = -1, .port = -1 };

static void oalog(void (*log)(const char *), const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static void oalog(void (*log)(const char *), const char *fmt, ...) {
    if (!log) return;
    char m[256]; va_list ap; va_start(ap, fmt); vsnprintf(m, sizeof m, fmt, ap); va_end(ap);
    log(m);
}

static int oa_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    int b = 0, more = 1;
    while (more) {
        more = sa2v_oa_mix(&oa.core, oa.buf[b], OA_GRAIN);
        const int r = sceAudioOutOutput(oa.port, oa.buf[b]);   /* blocks until the previous buffer has been taken */
        if (r < 0) { if (!oa.out_err) oa.out_err = r; break; }
        oa.outs++;
        b ^= 1;
    }
    sceAudioOutOutput(oa.port, NULL);                          /* wait until the last buffer has played */
    return 0;
}

static void oa_free(void) {
    if (oa.mem >= 0) sceKernelFreeMemBlock(oa.mem);
    oa.mem = -1;
}

int sa2v_optaudio_start(const char *path, void (*log)(const char *line)) {
    if (oa.on) return 1;
    oa.mem = oa.thread = -1; oa.port = -1; oa.outs = oa.out_err = 0;
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) { oalog(log, "OPTAUDIO %s: not found (%#x): screen is silent", path, (unsigned)fd); return 0; }
    const SceOff sz = sceIoLseek(fd, 0, SCE_SEEK_END);
    sceIoLseek(fd, 0, SCE_SEEK_SET);
    if (sz < 16 || sz > (16 << 20)) { sceIoClose(fd); oalog(log, "OPTAUDIO %s: bad size %lld: silent", path, (long long)sz); return 0; }
    oa.mem = sceKernelAllocMemBlock("sa2v_opt_audio", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, ((uint32_t)sz + 0xFFFu) & ~0xFFFu, NULL);
    void *base = NULL;
    if (oa.mem < 0 || sceKernelGetMemBlockBase(oa.mem, &base) < 0) {
        sceIoClose(fd); oalog(log, "OPTAUDIO memory block (%u bytes) failed %#x: silent", (unsigned)sz, (unsigned)oa.mem);
        oa_free(); return 0;
    }
    const int rd = sceIoRead(fd, base, (SceSize)sz);
    sceIoClose(fd);
    const int parts = rd == (int)sz ? sa2v_oa_init(&oa.core, base, (uint32_t)sz) : 0;
    if (!parts) { oalog(log, "OPTAUDIO %s: read %d of %lld bytes, no usable parts: silent", path, rd, (long long)sz); oa_free(); return 0; }
    oalog(log, "OPTAUDIO loaded %s: %lld bytes, %d parts, %u Hz, music %s (%u samples, loop %u..%u)", path, (long long)sz,
          parts, (unsigned)oa.core.rate, oa.core.have_music ? "yes" : "no", (unsigned)oa.core.music.ns,
          (unsigned)oa.core.music.loop_start, (unsigned)oa.core.music.loop_end);
    oa.port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, OA_GRAIN, (int)oa.core.rate, SCE_AUDIO_OUT_MODE_STEREO);
    if (oa.port < 0) { oalog(log, "OPTAUDIO open BGM port (%u Hz) failed %#x: silent", (unsigned)oa.core.rate, (unsigned)oa.port); oa_free(); return 0; }
    int vol[2] = { SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB };
    sceAudioOutSetVolume(oa.port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);
    oa.thread = sceKernelCreateThread("sa2v_opt_audio", oa_thread, 64, 0x4000, 0, 0x60000, NULL);   /* cores 1-2 (core-0 audit Q1) */
    const int st = oa.thread >= 0 ? sceKernelStartThread(oa.thread, 0, NULL) : -1;
    if (oa.thread < 0 || st < 0) {
        oalog(log, "OPTAUDIO thread create %#x start %#x failed: silent", (unsigned)oa.thread, (unsigned)st);
        if (oa.thread >= 0) sceKernelDeleteThread(oa.thread);
        oa.thread = -1;
        sceAudioOutReleasePort(oa.port); oa.port = -1;
        oa_free(); return 0;
    }
    oa.on = 1;
    oalog(log, "OPTAUDIO playing: BGM port %d, thread %#x", oa.port, (unsigned)oa.thread);
    return 1;
}

void sa2v_optaudio_sound(int os_snd) {
    if (oa.on) sa2v_oa_play(&oa.core, sa2v_oa_clip_for_sound(os_snd));
}

void sa2v_optaudio_stop(void (*log)(const char *line)) {
    if (!oa.on) return;
    sa2v_oa_fade_out(&oa.core, (int)(oa.core.rate * OA_FADE_MS / 1000u));
    SceUInt tmo = 2000000;              /* fade 0.3 s + two buffers; 2 s is a hang, not a slow fade */
    int ex = 0;
    const int w = sceKernelWaitThreadEnd(oa.thread, &ex, &tmo);
    if (w < 0) {                        /* should not happen: stop the mixer hard, then wait once more */
        oalog(log, "OPTAUDIO thread did not end in 2 s (%#x): forcing silence", (unsigned)w);
        __atomic_store_n(&oa.core.done, 1, __ATOMIC_RELEASE);
        SceUInt t2 = 1000000;
        const int w2 = sceKernelWaitThreadEnd(oa.thread, &ex, &t2);
        oalog(log, "OPTAUDIO second wait %#x", (unsigned)w2);
    }
    const int dt = sceKernelDeleteThread(oa.thread);
    const int rp = sceAudioOutReleasePort(oa.port);
    oalog(log, "OPTAUDIO stopped: %d buffers, output error %#x, thread joined %#x deleted %#x, BGM port %d released %#x",
          oa.outs, (unsigned)oa.out_err, (unsigned)w, (unsigned)dt, oa.port, (unsigned)rp);
    oa.thread = -1; oa.port = -1;
    oa_free();
    oa.on = 0;
    oalog(log, "OPTAUDIO memory freed: no audio device left open");
}
#endif
