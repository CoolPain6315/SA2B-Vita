/* sa2v_movienative.c: native movie player replacing the CRI Sofdec decode of the game's movie class (branch video-fix; cmake -DSA2V_MOVIE_NATIVE=ON,
 * run.cfg movie_native=1). The guest path (translated x86 + emulated MMX/SSE) delivers ~3.7 fps at 640x480 on the Vita; this decodes with pl_mpeg
 * (third_party/pl_mpeg, MIT) on a worker thread, converts YCbCr to the movie texture with NEON, and plays the ADX audio inside the SFD with the exact
 * game ADX decoder model on a second sceAudioOut (BGM) port.
 *
 * Hooks (called from the ld --wrap wrappers in sa2v_moviediag.c, which stay in the build; handled = 0 -> the real guest function runs):
 *   0x7E0FF0 mwPlyStartFname(handle, name): opens ux0:data/sa2v/game/resource/gd_PC/<name> (or event/<name>); on any failure not handled (guest path plays)
 *   0x7E1F80 mwPlyGetFrm(handle, info): the frame for the CRI tick (see below) or info[0] = 0; info +0x0C width, +0x10 height, as the class reads them
 *   0x7E2DF0 (handle, dst, height): remembers the locked texture pointer;  0x7E2780 (handle, info, pitch): converts the frame to dst (ARGB, B G R A bytes)
 *   0x7E1340 release: nothing;  0x7E26B0 status: 2 playing / 3 play end;  0x7E2560 time (a ms, b 1000);  0x7E0A70 pause;  0x7E25E0 volume
 *   0x7E0EB0 stop and 0x7DEF50 destroy: stop the native player, then the real function runs (the handle is a real Sofdec handle that was never started).
 * Frame selection: frame n = floor((CRI tick - tick at first frame - paused ticks) * fps / 60) with the CRI tick [0x17523AC]; late frames are dropped
 * (guest handle +0xA8), delivered ones counted in +0xA0 (FMVSYNC reads both). The clock starts when the first decoded frame exists. Nothing waits.
 * Unverified (HYPOTHESIS): units of 0x7E2560, the colour matrix (BT.601 limited range, pl_mpeg's constants) versus the game's table. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/audioout.h>
#include <psp2/videodec.h>
#include <psp2/sysmodule.h>
#include <psp2/kernel/sysmem.h>
#include <stdarg.h>
#include "sa2v_guestcall.h"
#include "sa2v_plm_arena.h"
#include <psp2/io/fcntl.h>
/* Step log (movnative.txt). It used to be crash-proof: one SD open/append/close per line, from whatever thread logged, and the game thread logs ~10 lines in the
 * first frames of every movie (start, hw_open steps, threads, the first four converts). VERIFIED (playtest-1113g/f TICK frame counts) that the game thread stalls at
 * every movie start (e0411: 5 and 7 frames in the 0.5 s of the start instead of 30, then 12 and 10-20 frames in the next two intervals; intro: 2); HYPOTHESIS: SD writes
 * on the game thread are a large part of it (the same holds for movstretch.txt, sa2v_ws_overlay.c). Now the lines are queued in memory and written by the app's tick thread
 * (sa2v_mn_flush, once a second, and with every MOVNATIVE line); run.cfg movie_native_synclog=1 restores the crash-proof direct write for debugging a crash. */
int sa2v_movie_native_synclog;
#define MNQ_BYTES 12288u
static char mnq[MNQ_BYTES]; static uint32_t mnq_n, mnq_drop; static volatile int mnq_lock;
static void mnl_write(const char *b, uint32_t n) {
    SceUID fd = sceIoOpen("ux0:data/sa2v/movnative.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
    if (fd >= 0) { sceIoWrite(fd, b, (SceSize)n); sceIoClose(fd); }
}
/* try-lock only: a spinning waiter of a higher priority (the tick thread) could starve the holder on the same core; a busy queue drops the line / retries the flush */
static int mnq_try(void) { return !__atomic_exchange_n(&mnq_lock, 1, __ATOMIC_ACQUIRE); }
static void mnq_release(void) { __atomic_store_n(&mnq_lock, 0, __ATOMIC_RELEASE); }
void sa2v_mn_flush(void) {
    static char tmp[MNQ_BYTES + 64];
    if (!mnq_try()) return;
    uint32_t n = mnq_n; const uint32_t dropped = mnq_drop; memcpy(tmp, mnq, n); mnq_n = 0; mnq_drop = 0; mnq_release();
    if (dropped) n += (uint32_t)snprintf(tmp + n, 64, "(%u log lines did not fit the queue)\n", dropped);
    if (n) mnl_write(tmp, n);
}
static void mnl(const char *fmt, ...) {
    char b[200]; va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof b - 2, fmt, ap); va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof b - 2) n = (int)sizeof b - 2;
    b[n++] = '\n';
    if (sa2v_movie_native_synclog) { mnl_write(b, (uint32_t)n); return; }
    if (!mnq_try()) { __atomic_add_fetch(&mnq_drop, 1, __ATOMIC_RELAXED); return; }
    if (mnq_n + (uint32_t)n <= MNQ_BYTES) { memcpy(mnq + mnq_n, b, (size_t)n); mnq_n += (uint32_t)n; } else mnq_drop++;
    mnq_release();
}

#include "../../third_party/pl_mpeg/pl_mpeg.h"
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define MN_NEON 1
#endif

/* Layout pad: the data segment starts on a 64 KB boundary right after .text; vita-elf-create needs ~3.5 KB behind the text for the SCE import tables, and this diag build
 * ended 2 KB short of the boundary (movstretch build: "Cannot allocate 3476 bytes for SCE data at end of segment 0"). 6 KB of zeroes push the end over the boundary. */
__attribute__((used, section(".text"))) const unsigned char sa2v_text_pad[6144] = {0};

int sa2v_movie_native_on;          /* run.cfg movie_native=1 */
int sa2v_movie_native_prio;         /* run.cfg movie_native_prio=N: absolute user priority 64..191 for the decode worker (0 = default 0x10000100, as nat4) */
int sa2v_movie_native_hw = 1;      /* run.cfg movie_native_hw=0|1: use the Vita H.264 decoder when ux0:data/sa2v/mods/movies/<name>.h264 + .idx exist (default 1) */
int sa2v_movie_native_swap = 1;    /* run.cfg movie_native_swap=0|1: swap R and B of the decoder's RGBA output (the texture is B G R A in memory) */
int sa2v_movie_native_core = 2;    /* run.cfg movie_native_core=N: decode worker user core (0 = unpinned) */
int sa2v_movie_native_async = 1;   /* run.cfg movie_native_async=0|1: hw decoder init, arena, demux and the audio/feeder threads are set up on the worker thread, so the game thread
                                    * is not blocked inside mwPlyStartFname (default 1; 0 = as before, everything on the game thread, with the guest-player fallback on failure) */
int sa2v_movie_inevent;            /* run.cfg movie_inevent=guest|native: in-event movies (a 320x240 clip drawn on a TV / monitor model inside a 3D event: the event's textureMovieExec task exists,
                                    * or the file is on the known list below) go to the game's own Sofdec player (0, default; the native player left them grey / black, playtests 2026-11-13 and 2026-11-16)
                                    * or to the native player (1, for A/B on the Vita) */
int sa2v_movie_last_native;        /* 1 = the most recent mwPlyStartFname was taken by the native player, 0 = it was left to the guest player (read weakly by the cutscene sweep harness) */
#define EV_TEXTURE_TASK 0x01AEDE0Cu   /* guest global: the textureMovieExec task (evGcMovieTexture.c 0x5FADD0), set BEFORE it starts its movie (0x5FAE73 then call 0x600540); VERIFIED in the exe */
#define EV_EFFECT_TASK  0x01AEDE10u   /* guest global: the effectMovieExec task (0x5FAFB0), set before its movie starts (0x5FB05D) */
#define CRI_TICK 0x017523ACu
#define RING 4
#define WIN_SZ (1u << 20)
#define GRAIN 1024
#define MN_ARENA (7u << 20)

typedef struct { uint8_t *y, *cb, *cr; uint32_t idx; } mn_slot;
static struct {
    int active, eof, stop, started, paused, failed;
    uint32_t handle, dst_pitch, dst_h;
    plm_t *dm_owner; plm_demux_t *dm; plm_buffer_t *vbuf; plm_video_t *video;
    uint32_t w, h, ys, cs; double fps;
    mn_slot ring[RING]; volatile uint32_t widx, ridx; int held;
    SceUID worker, athread; volatile int worker_done;
    uint32_t start_tick, base_tick, pause_tick, paused_ticks, last_idx; int have_idx;
    uint8_t *g;
    /* audio window (stream bytes, mutex = spin flag) */
    uint8_t *win; volatile int lock; uint64_t w0, wend; int adx_ok, adx_bad; uint32_t adx_off, nch, rate; float c1, c2; uint64_t pos; float h1[2], h2[2];
    int port; volatile int audio_go; int vol_q8;
    volatile int apkt;   /* SFD audio stream played: 0xC0 + mwPlySetAudioCh channel (0 Japanese, 1 English) */
    /* stats */
    uint32_t bad_dst, decoded, delivered, dropped, conv_n, under, aout; double dec_ms, dec_max, conv_ms, conv_max; uint32_t late_n;
    uint64_t start_us; int was_hw;
    int inev; uint32_t n_getfrm, n_lock, n_rel, n_cvlog;   /* in-event flag; call counters of the movie (logged at stop): GetFrm, lock (0x7E2DF0), release (0x7E1340), logged converts */
    /* start-up timeline (movie-start stutter work, 2026-11-13): the file and names handed from the game thread to the preparing worker, and what each step cost */
    FILE *fh; char bn[64], path[240]; int async;
    uint64_t call_us, prep_us, prep_hw_us, clock_us, last_get_us; uint32_t gaps, gap_max_us;
    /* hardware (sceVideodec) path */
    int hw; FILE *hfh; char *hbuf; uint32_t *hoff; uint32_t hframes; SceAvcdecCtrl dec; SceUID hmb[3]; uint8_t *hes; size_t hes_sz; uint8_t *hout; size_t hslot; SceUID feeder;
} M;

static int mn_fail; static char mn_failname[40];
/* Audio channel (playtest 2026-11-13: English mode played the Japanese voices in every pre-rendered cutscene). The SFDs carry two ADX streams, 0xC0 and 0xC1;
 * the game picks one with mwPlySetAudioCh (0x7E2660) = (voice language byte 0x174AFD2 > 0) ? 1 : 0 (VERIFIED in the PC exe at 0x60062C..0x60064B: setg, then the
 * movie class's vtable slot 0x48 = 0x860810 -> 0x7E2660). The native player always took 0xC0 (= channel 0, Japanese). Now: default from the voice language byte at
 * start, overridden by the game's own SetAudioCh call whether it comes before (pending, per handle) or after the start. */
#define VOICE_LANG 0x0174AFD2u
static uint32_t mn_ach_handle; static int mn_ach = -1;
int sa2v_movie_native_active(void) { return M.active; }   /* the movie stretch (sa2v_d3d9.c) also applies while a native movie plays */
static uint64_t now_us(void) { return sceKernelGetProcessTimeWide(); }
static inline uint32_t rd32(const void *p) { return gc_rd32(p); }
static inline void lock_(void) { while (__atomic_exchange_n(&M.lock, 1, __ATOMIC_ACQUIRE)) sceKernelDelayThread(100); }
static inline void unlock_(void) { __atomic_store_n(&M.lock, 0, __ATOMIC_RELEASE); }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* ---- ADX: window holds stream bytes [w0, wend); header parsed once from the first bytes (same coefficients and sample model as sa2v_optaudio.c / the game 0x853A30) */
static void adx_try_open(void) {
    if (M.adx_ok || M.adx_bad || M.wend < 0x20) return;
    const uint8_t *d = M.win;
    if (d[0] != 0x80 || d[4] != 3 || d[5] != 18 || d[6] != 4 || (d[7] != 1 && d[7] != 2)) { M.adx_bad = 1; mnl("adx: bad header %02x %02x %02x %02x %02x %02x %02x %02x", d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]); return; }
    M.adx_off = be16(d + 2) + 4u; M.nch = d[7]; M.rate = be32(d + 8);          /* e0428_m: 80 00 01 1c 03 12 04 02 .. 00 00 ac 44: data starts at 0x120 */
    if (M.adx_off > 4096 || !M.rate) { M.adx_bad = 1; mnl("adx: unsupported header (offset %u rate %u)", M.adx_off, M.rate); return; }
    if (M.wend < M.adx_off) return;                                              /* wait for the rest of the header */
    const double cut = be16(d + 16), x = sqrt(2.0) - cos(2.0 * 3.14159265358979323846 * cut / (double)M.rate), y = sqrt(2.0) - 1.0;
    const double c = (x - sqrt((x + y) * (x - y))) / y;
    const int32_t k1 = (int32_t)(c * 2.0 * 4096.0), k2 = (int32_t)(-c * c * 4096.0);
    M.c1 = (float)k1 * (1.0f / 4096.0f); M.c2 = (float)k2 * (1.0f / 4096.0f);
    M.pos = 0; M.h1[0] = M.h1[1] = M.h2[0] = M.h2[1] = 0; M.adx_ok = 1;
    mnl("adx: %u ch %u Hz, data at %u", M.nch, M.rate, M.adx_off);
}
#define ADX_K 1.9074068404734135e-06f
static inline int adx_sample(uint32_t ch, uint64_t s) {
    const uint8_t *p = M.win + ((M.adx_off + ((s >> 5) * M.nch + ch) * 18u) - M.w0);
    const float sc = (float)((be16(p) & 0x1FFFu) + 1u) * (1.0f / 32768.0f);
    const uint32_t k = (uint32_t)(s & 31u), b = p[2 + (k >> 1)];
    int32_t n = (int32_t)((k & 1u) ? (b & 15u) : (b >> 4)); if (n & 8) n -= 16;
    const float y = (M.h1[ch] * M.c1 + M.h2[ch] * M.c2) + (float)n * sc;
    M.h2[ch] = M.h1[ch]; M.h1[ch] = y;
    if (k == 31u) { M.h1[ch] += ADX_K; M.h2[ch] += ADX_K; }
    const float v = y * 32768.0f;
    return v <= -32768.0f ? -32768 : v >= 32767.0f ? 32767 : (int)lrintf(v);
}
/* stream byte index of the frame holding sample s (whole 32-sample block for all channels) */
static inline uint64_t adx_block_end(uint64_t s) { return M.adx_off + ((s >> 5) + 1) * M.nch * 18u; }
/* worker side: append audio payload; shifts the window down when it is full; returns 0 when there is no room yet */
static int win_push(const uint8_t *d, size_t n) {
    lock_();
    if (M.wend - M.w0 + n > WIN_SZ) {
        uint64_t keep = M.adx_ok ? (M.adx_off + (M.pos >> 5) * M.nch * 18u) : M.w0;       /* first byte still needed */
        if (M.adx_ok && keep > M.w0 + 4096) {
            const uint64_t sh = keep - M.w0;
            memmove(M.win, M.win + sh, (size_t)(M.wend - keep)); M.w0 = keep;
        }
        if (M.wend - M.w0 + n > WIN_SZ) { unlock_(); return 0; }
    }
    memcpy(M.win + (M.wend - M.w0), d, n); M.wend += n;
    adx_try_open();
    unlock_(); return 1;
}
static int audio_thread(SceSize a, void *p) {
    (void)a; (void)p;
    mnl("audio thread: entered");
    static int16_t out[GRAIN * 2];
    int tried = 0;
    while (!M.stop) {
        int n = 0;
        if (!tried && M.adx_ok) {            /* the port rate is the ADX rate (44100 or 48000) */
            tried = 1; M.port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, (int)M.rate, SCE_AUDIO_OUT_MODE_STEREO);
        }
        if (M.audio_go && !M.paused && M.adx_ok) {
            lock_();
            while (n < GRAIN) {
                if (adx_block_end(M.pos) > M.wend) break;
                const int l = adx_sample(0, M.pos), r = M.nch == 2 ? adx_sample(1, M.pos) : l;
                out[2 * n] = (int16_t)((l * M.vol_q8) >> 8); out[2 * n + 1] = (int16_t)((r * M.vol_q8) >> 8); M.pos++; n++;
            }
            unlock_();
            if (n < GRAIN && !M.eof) M.under++;
        }
        if (n < GRAIN) memset(out + 2 * n, 0, (size_t)(GRAIN - n) * 4);
        if (M.port >= 0) { sceAudioOutOutput(M.port, out); M.aout++; } else sceKernelDelayThread(21000);
    }
    if (M.port >= 0) { sceAudioOutReleasePort(M.port); M.port = -1; }
    return 0;
}

/* ---- video worker */
static void read_packets(plm_buffer_t *b, void *user) {
    (void)b; (void)user;
    plm_packet_t *pk;
    while ((pk = plm_demux_decode(M.dm))) {
        if (pk->type == PLM_DEMUX_PACKET_VIDEO_1) { plm_buffer_write(M.vbuf, pk->data, pk->length); return; }
        if (pk->type == M.apkt && M.win) {
            size_t off = 0;
            while (off < pk->length && !M.stop) { size_t n = pk->length - off; if (win_push((const uint8_t *)pk->data + off, n)) break; sceKernelDelayThread(1000); }
        }
    }
    if (plm_demux_has_ended(M.dm)) plm_buffer_signal_end(M.vbuf);
}

/* ---- hardware path: Annex-B H.264 (work/movies-h264, tools/video/make_h264.py) decoded by sceAvcdec into RGBA8888 buffers (phys. contiguous, non-cached) */
#define HW_TYPE SCE_VIDEODEC_TYPE_HW_AVCDEC
#define MB_PHYCONT_NC 0x0D808060
static SceUID hw_block(const char *nm, size_t bytes, void **base) {
    /* the menus' pak read cache and PNG cache use the same pool: movies come first. Dropped by native_start on the game thread (the cache owners' thread), not here:
     * hw_open may run on the preparing worker. */
    SceUID u = sceKernelAllocMemBlock(nm, MB_PHYCONT_NC, (int)((bytes + 0xFFFFFu) & ~(size_t)0xFFFFFu), NULL);
    if (u < 0) { mnl("hw: alloc %s %u bytes failed %#x", nm, (unsigned)bytes, (unsigned)u); return u; }
    if (sceKernelGetMemBlockBase(u, base) < 0) { sceKernelFreeMemBlock(u); return -1; }
    return u;
}
static void hw_close(void) {
    if (M.dec.handle || M.dec.frameBuf.pBuf) { sceAvcdecDeleteDecoder(&M.dec); sceVideodecTermLibrary(HW_TYPE); }
    for (int k = 0; k < 3; k++) if (M.hmb[k] > 0) sceKernelFreeMemBlock(M.hmb[k]);
    if (M.hfh) fclose(M.hfh);
    free(M.hbuf);
    free(M.hoff);
    M.hfh = NULL; M.hbuf = NULL; M.hoff = NULL; M.hw = 0; M.hmb[0] = M.hmb[1] = M.hmb[2] = 0; memset(&M.dec, 0, sizeof M.dec);
}
static int hw_open(const char *base) {
    char ip[200], hp[200];
    snprintf(ip, sizeof ip, "ux0:data/sa2v/mods/movies/%s.idx", base); snprintf(hp, sizeof hp, "ux0:data/sa2v/mods/movies/%s.h264", base);
    FILE *fi = fopen(ip, "rb"); if (!fi) return 0;
    uint32_t hd[6];
    if (fread(hd, 4, 6, fi) != 6 || hd[0] != 0x31564D53u || !hd[1] || !hd[2] || !hd[3] || !hd[4] || !hd[5] || hd[5] > 400000u || hd[1] > 1280 || hd[2] > 720) { fclose(fi); mnl("hw: bad idx %s", ip); return 0; }
    M.hoff = (uint32_t *)malloc((size_t)(hd[5] + 1) * 4);
    if (!M.hoff || fread(M.hoff, 4, hd[5] + 1, fi) != hd[5] + 1) { fclose(fi); free(M.hoff); M.hoff = NULL; mnl("hw: idx read failed"); return 0; }
    fclose(fi);
    M.hfh = fopen(hp, "rb"); if (!M.hfh) { free(M.hoff); M.hoff = NULL; mnl("hw: %s missing", hp); return 0; }
    /* 256 KB read-ahead stdio buffer: turns ~1400 tiny per-AU SD reads into ~15 big sequential reads so FAT32 stalls don't starve hw_worker */
    M.hbuf = (char *)malloc(262144u);
    if (M.hbuf) setvbuf(M.hfh, M.hbuf, _IOFBF, 262144u);
    M.w = hd[1]; M.h = hd[2]; M.fps = (double)hd[3] / (double)hd[4]; M.hframes = hd[5];
    uint32_t maxau = 0; for (uint32_t k = 0; k < hd[5]; k++) { const uint32_t z = M.hoff[k + 1] - M.hoff[k]; if (z > maxau) maxau = z; }
    int rc = sceSysmoduleLoadModule(SCE_SYSMODULE_AVCDEC); mnl("hw: sysmodule AVCDEC load %#x", (unsigned)rc);
    SceVideodecQueryInitInfoHwAvcdec init; memset(&init, 0, sizeof init); init.size = sizeof init; init.horizontal = M.w; init.vertical = M.h; init.numOfRefFrames = 3; init.numOfStreams = 1;
    rc = sceVideodecInitLibrary(HW_TYPE, &init); mnl("hw: sceVideodecInitLibrary %ux%u -> %#x", M.w, M.h, (unsigned)rc);
    if (rc < 0) { hw_close(); return 0; }
    SceAvcdecQueryDecoderInfo qi; qi.horizontal = M.w; qi.vertical = M.h; qi.numOfRefFrames = 3;
    SceAvcdecDecoderInfo di; memset(&di, 0, sizeof di);
    rc = sceAvcdecQueryDecoderMemSize(HW_TYPE, &qi, &di); mnl("hw: QueryDecoderMemSize -> %#x frameMemSize %u", (unsigned)rc, di.frameMemSize);
    if (rc < 0) { sceVideodecTermLibrary(HW_TYPE); hw_close(); return 0; }
    void *b0 = NULL, *b1 = NULL, *b2 = NULL;
    M.hes_sz = ((size_t)maxau + 0xFFFFFu) & ~(size_t)0xFFFFFu; if (M.hes_sz < 0x100000u) M.hes_sz = 0x100000u;
    M.hslot = ((size_t)M.w * M.h * 4 + 255u) & ~(size_t)255u;
    M.hmb[0] = hw_block("mn_avc_frm", di.frameMemSize, &b0); M.hmb[1] = M.hmb[0] > 0 ? hw_block("mn_avc_es", M.hes_sz, &b1) : -1; M.hmb[2] = M.hmb[1] > 0 ? hw_block("mn_avc_out", M.hslot * RING, &b2) : -1;
    if (M.hmb[0] <= 0 || M.hmb[1] <= 0 || M.hmb[2] <= 0) { for (int k = 0; k < 3; k++) if (M.hmb[k] < 0) M.hmb[k] = 0; sceVideodecTermLibrary(HW_TYPE); hw_close(); return 0; }
    memset(&M.dec, 0, sizeof M.dec); M.dec.frameBuf.pBuf = b0; M.dec.frameBuf.size = (uint32_t)((di.frameMemSize + 0xFFFFFu) & ~0xFFFFFu);
    rc = sceAvcdecCreateDecoder(HW_TYPE, &M.dec, &qi); mnl("hw: CreateDecoder -> %#x handle %#x", (unsigned)rc, M.dec.handle);
    if (rc < 0) { M.dec.frameBuf.pBuf = NULL; M.dec.handle = 0; sceVideodecTermLibrary(HW_TYPE); hw_close(); return 0; }
    M.hes = (uint8_t *)b1; M.hout = (uint8_t *)b2;
    for (int k = 0; k < RING; k++) M.ring[k].y = M.hout + (size_t)k * M.hslot;
    M.hw = 1;
    mnl("hw: ready %ux%u %.3f fps %u frames, max AU %u bytes; phycont: decoder %u KB, ES %u KB, out %u KB", M.w, M.h, M.fps, M.hframes, maxau, (unsigned)(M.dec.frameBuf.size >> 10), (unsigned)(M.hes_sz >> 10), (unsigned)((M.hslot * RING) >> 10));
    return 1;
}
static int hw_worker(SceSize a, void *p) {
    (void)a; (void)p;
    mnl("hw worker: entered (%llu us after start)", (unsigned long long)(now_us() - M.start_us));
    SceAvcdecPicture pic, *ppic = &pic; SceAvcdecArrayPicture arr; SceAvcdecAu au;
    uint32_t i = 0;
    while (!M.stop && i < M.hframes) {
        if (M.widx - M.ridx >= RING) { sceKernelDelayThread(1000); continue; }
        const uint32_t sz = M.hoff[i + 1] - M.hoff[i];
        if (sz > M.hes_sz) { mnl("hw: AU %u too big (%u)", i, sz); break; }
        if (fread(M.hes, 1, sz, M.hfh) != sz) { mnl("hw: short read at AU %u", i); break; }
        memset(&pic, 0, sizeof pic); pic.size = sizeof pic;
        pic.frame.pixelType = SCE_AVCDEC_PIXELFORMAT_RGBA8888; pic.frame.framePitch = M.w; pic.frame.frameWidth = M.w; pic.frame.frameHeight = M.h;
        pic.frame.pPicture[0] = M.ring[M.widx % RING].y; pic.frame.opt.rgba.alpha = 255; pic.frame.opt.rgba.cscCoefficient = 0;
        memset(&au, 0, sizeof au); au.pts.upper = au.pts.lower = au.dts.upper = au.dts.lower = 0xFFFFFFFFu; au.es.pBuf = M.hes; au.es.size = sz;
        arr.numOfOutput = 0; arr.numOfElm = 1; arr.pPicture = &ppic;
        const uint64_t t0 = now_us();
        const int rc = sceAvcdecDecode(&M.dec, &au, &arr);
        const double ms = (double)(now_us() - t0) / 1000.0;
        if (i < 3 || i % 60 == 0 || rc < 0) mnl("hw decode AU %u (%u bytes): rc %#x outputs %u %.2f ms", i, sz, (unsigned)rc, arr.numOfOutput, ms);
        if (rc < 0) break;
        i++;
        if (arr.numOfOutput >= 1) {
            M.ring[M.widx % RING].idx = M.decoded++;
            __atomic_store_n(&M.widx, M.widx + 1, __ATOMIC_RELEASE);
            M.dec_ms += ms; if (ms > M.dec_max) M.dec_max = ms;
        }
    }
    M.eof = 1; M.worker_done = 1;
    return 0;
}
/* hardware mode: the SFD is still demuxed, for the ADX audio only (video packets are skipped) */
static int feeder_main(SceSize a, void *p) {
    (void)a; (void)p;
    plm_packet_t *pk;
    while (!M.stop && (pk = plm_demux_decode(M.dm))) {
        if (pk->type != M.apkt) continue;
        size_t off = 0;
        while (off < pk->length && !M.stop) { if (win_push((const uint8_t *)pk->data + off, pk->length - off)) break; sceKernelDelayThread(1000); }
    }
    return 0;
}
static int worker_main(SceSize a, void *p) {
    (void)a; (void)p;
    mnl("worker: entered (%llu us after start)", (unsigned long long)(now_us() - M.start_us));
    while (!M.stop) {
        if (M.widx - M.ridx >= RING) { sceKernelDelayThread(1000); continue; }
        if (!M.decoded) mnl("worker: first decode call");
        const uint64_t t0 = now_us();
        plm_frame_t *f = plm_video_decode(M.video);
        const double ms = (double)(now_us() - t0) / 1000.0;
        if (!f) { mnl("worker: decode returned NULL after %u frames, %.1f ms", M.decoded, ms); M.eof = 1; break; }
        if (!M.w) {
            M.w = f->width; M.h = f->height; M.ys = f->y.width; M.cs = f->cb.width; M.fps = plm_video_get_framerate(M.video); if (M.fps < 1.0) M.fps = 30.0;
        }
        mn_slot *s = &M.ring[M.widx % RING];
        memcpy(s->y, f->y.data, (size_t)M.ys * f->y.height);
        memcpy(s->cb, f->cb.data, (size_t)M.cs * f->cb.height); memcpy(s->cr, f->cr.data, (size_t)M.cs * f->cr.height);
        if (M.decoded < 3 || M.decoded % 60 == 0) mnl("decoded %u in %.2f ms", M.decoded, ms);
        s->idx = M.decoded++;
        __atomic_store_n(&M.widx, M.widx + 1, __ATOMIC_RELEASE);
        M.dec_ms += ms; if (ms > M.dec_max) M.dec_max = ms;
    }
    M.eof = 1; M.worker_done = 1;
    return 0;
}

static void native_stop(void) {
    if (!M.active) return;
    mnl("stop: decoded %u delivered %u dropped %u | getfrm %u lock %u convert %u bad_dst %u release %u | in-event %d", M.decoded, M.delivered, M.dropped, M.n_getfrm, M.n_lock, M.conv_n, M.bad_dst, M.n_rel, M.inev);
    M.stop = 1;
    if (M.worker >= 0) { sceKernelWaitThreadEnd(M.worker, NULL, NULL); sceKernelDeleteThread(M.worker); }   /* the worker also owns the athread / feeder fields until it ends */
    if (M.athread >= 0) { sceKernelWaitThreadEnd(M.athread, NULL, NULL); sceKernelDeleteThread(M.athread); }
    if (M.feeder > 0) { sceKernelWaitThreadEnd(M.feeder, NULL, NULL); sceKernelDeleteThread(M.feeder); }
    if (M.hw) hw_close();
    sa2v_plm_arena_reset(); sa2v_plm_arena_close();
    if (M.fh) { fclose(M.fh); M.fh = NULL; }   /* the SFD (the demuxer never closes it: the arena is reset, not destroyed); it leaked one FILE per movie before */
    M.active = 0; M.handle = 0;
}

/* Everything between "the file is open" and "the threads run": hardware decoder + its physically-contiguous buffers (or the pl_mpeg arena), the SFD demuxer, the audio
 * window. Runs on the preparing worker (movie_native_async=1, the default) or inline on the game thread (=0). Returns 0 ok, else the mn_fail code (1 file, 2 arena, 3 buffers,
 * 4 demuxer buffer, 5 stopped). Measured before: the game thread did all of this inside mwPlyStartFname (playtest-1113g/f TICK frame counts: 5 / 7 frames in the 0.5 s of the
 * start of e0411, 2 for the intro). */
static int mn_prepare(void) {
    const uint64_t t0 = now_us();
    const int hw = sa2v_movie_native_hw && hw_open(M.bn);
    M.prep_hw_us = now_us() - t0;
    if (!hw) { M.w = M.h = 0; M.fps = 0; }   /* a failed hw_open can leave the idx header's size behind; the CPU path takes the size from the first decoded picture */
    if (M.stop) { if (hw) hw_close(); return 5; }
    if (sa2v_plm_arena_open(hw ? (3u << 20) : MN_ARENA) < 0) {
        mnl("prepare: arena %u KB failed in every pool (USER_RW %#x, PHYCONT %#x, CDRAM %#x)", (unsigned)((hw ? (3u << 20) : MN_ARENA) >> 10),
            (unsigned)sa2v_plm_arena_err(0), (unsigned)sa2v_plm_arena_err(1), (unsigned)sa2v_plm_arena_err(2));
        if (hw) hw_close(); return 2; }
    if (sa2v_plm_arena_type() != 0x0C20D060u) mnl("prepare: arena in pool %#x (USER_RW full: %#x)", sa2v_plm_arena_type(), (unsigned)sa2v_plm_arena_err(0));
    plm_buffer_t *fb = plm_buffer_create_with_file(M.fh, 1);
    if (!fb) { if (hw) hw_close(); sa2v_plm_arena_close(); return 4; }
    M.dm = plm_demux_create(fb, 1);
    M.win = (uint8_t *)sa2v_plm_alloc(WIN_SZ);
    int ok = M.dm && M.win;
    if (!hw) {
        M.vbuf = plm_buffer_create_with_capacity(PLM_BUFFER_DEFAULT_SIZE);
        plm_buffer_set_load_callback(M.vbuf, read_packets, NULL);
        M.video = plm_video_create_with_buffer(M.vbuf, 0);
        /* frame size unknown until the first decode: allocate the ring for up to 640x480 (the class's texture is 640x480) */
        const size_t ysz = 640u * 480u, csz = 320u * 240u;
        ok = ok && M.vbuf && M.video;
        for (int k = 0; k < RING && ok; k++) {
            M.ring[k].y = (uint8_t *)sa2v_plm_alloc(ysz); M.ring[k].cb = (uint8_t *)sa2v_plm_alloc(csz); M.ring[k].cr = (uint8_t *)sa2v_plm_alloc(csz);
            ok = M.ring[k].y && M.ring[k].cb && M.ring[k].cr;
        }
    }
    if (!ok) { if (hw) hw_close(); sa2v_plm_arena_close(); return 3; }
    M.hw = hw; M.was_hw = hw;
    M.prep_us = now_us() - t0;
    mnl("prepare: %s, %.1f ms (decoder + buffers %.1f ms), audio stream %#x, voice language %u, %s", hw ? "hardware H.264" : "pl_mpeg on the CPU", (double)M.prep_us / 1000.0,
        (double)M.prep_hw_us / 1000.0, (unsigned)M.apkt, (unsigned)M.g[VOICE_LANG], M.async ? "on the worker thread" : "on the game thread");
    return 0;
}
static void mn_thread_params(int *prio, int *mask) {
    *prio = sa2v_movie_native_prio >= 64 && sa2v_movie_native_prio <= 191 ? 0x10000000 + sa2v_movie_native_prio : 0x10000100;
    *mask = sa2v_movie_native_core > 0 ? (1 << (16 + sa2v_movie_native_core)) : 0;
}
/* the feeder (hardware mode: the SFD is demuxed for its audio only) and the audio thread; started before the video loop */
static void mn_spawn_aux(int prio, int *rc_audio) {
    /* feeder + audio: cores 1-2 (core-0 audit Q1, 2026-12-11; were any core) */
    if (M.hw) M.feeder = sceKernelCreateThread("mn_feed", feeder_main, 0x10000100, 0x10000, 0, 0x60000, NULL);
    M.athread = sceKernelCreateThread("mn_audio", audio_thread, prio - 10 > 0x10000040 ? prio - 10 : prio, 0x8000, 0, 0x60000, NULL);
    if (M.feeder > 0) sceKernelStartThread(M.feeder, 0, NULL);
    *rc_audio = M.athread >= 0 ? sceKernelStartThread(M.athread, 0, NULL) : -1;
}
/* async start: the worker prepares (decoder, buffers, demuxer, aux threads), then becomes the video loop. A failure ends the movie (status 3) instead of falling back to
 * the guest player, which the game thread could only do while it was still inside the start call. */
static int start_main(SceSize a, void *p) {
    mnl("worker: entered (%llu us after start)", (unsigned long long)(now_us() - M.start_us));
    const int rc = mn_prepare();
    if (rc) {
        mn_fail = rc; snprintf(mn_failname, sizeof mn_failname, "%s", M.bn);
        if (M.fh) { fclose(M.fh); M.fh = NULL; }
        M.eof = 1; M.worker_done = 1;
        return 0;
    }
    int prio, mask, rc2; mn_thread_params(&prio, &mask); mn_spawn_aux(prio, &rc2);
    mnl("prepared +%.1f ms after the start call; audio uid %#x start %d", (double)(now_us() - M.start_us) / 1000.0, (unsigned)M.athread, rc2);
    return M.hw ? hw_worker(a, p) : worker_main(a, p);
}

/* The 320x240 SFDs of the game (listed by the lead from the PC files; op360* is the boot intro, full screen, and stays native). A fallback only: the event's own task global decides first. */
static const char *const mn_inevent_names[] = { "e0025baku", "e0100cbakuha", "e0100ekemuri", "e0105tv", "e015bmv", "e015mva", "e124moniter2", "e131moniter", "e200moniter", "e206fsp",
    "e2egreen", "gerald", "gerald35", "maria90sec", "smog0101", "sunday", "bbyenow", "coromap", NULL };
static int mn_name_inevent(const char *base) {   /* base = file name with extension; case-insensitive */
    for (int i = 0; mn_inevent_names[i]; i++) {
        const char *a = mn_inevent_names[i], *b = base;
        while (*a && ((*b | 0x20) == (*a | 0x20) || *b == *a)) { a++; b++; }
        if (!*a && (*b == '.' || *b == 0)) return 1;
    }
    return 0;
}
/* MPEG sequence header (00 00 01 B3) in the first 64 KB: width, height (0,0 when not found); leaves the file position at the start */
static void mn_peek_size(FILE *fh, unsigned *vw, unsigned *vh) {
    static uint8_t pk[65536]; const size_t n = fread(pk, 1, sizeof pk, fh); *vw = *vh = 0;
    for (size_t k = 0; k + 7 <= n; k++) if (pk[k] == 0 && pk[k + 1] == 0 && pk[k + 2] == 1 && pk[k + 3] == 0xB3) { *vw = (unsigned)pk[k + 4] << 4 | pk[k + 5] >> 4; *vh = (unsigned)(pk[k + 5] & 15) << 8 | pk[k + 6]; break; }
    fseek(fh, 0, SEEK_SET);
}

static int native_start(uint8_t *g, uint32_t handle, uint32_t nameptr) {
    const uint64_t t_call = now_us();
    char name[96]; int i = 0;
    for (; i < 95; i++) { name[i] = (char)g[nameptr + (uint32_t)i]; if (!name[i]) break; }
    name[95] = 0;
    if (M.active) native_stop();
    /* the guest passes ".\\resource\\gd_pc\\e0428_m.sfd" (Windows relative, lower-case folder) or just "e0428_m.sfd": normalise like the VFS (strip ".\\",
     * backslash -> slash), then try <game root>/<rel> with gd_pc -> gd_PC, then the base name under gd_PC/ and gd_PC/event/ */
    char rel[96]; { const char *q = name; while (q[0] == '.' && (q[1] == '\\' || q[1] == '/')) q += 2; size_t k = 0; for (; q[k] && k < sizeof rel - 1; k++) rel[k] = q[k] == '\\' ? '/' : q[k]; rel[k] = 0; }
    { char *gp = strstr(rel, "gd_pc/"); if (gp) memcpy(gp, "gd_PC/", 6); }
    const char *base = strrchr(rel, '/'); base = base ? base + 1 : rel;
    char path[240]; FILE *fh = NULL; const char *groot = "ux0:data/sa2v/game/";
    snprintf(path, sizeof path, "%s%s", groot, rel); fh = fopen(path, "rb");
    if (!fh) { snprintf(path, sizeof path, "%sresource/gd_PC/%s", groot, base); fh = fopen(path, "rb"); }
    if (!fh) { snprintf(path, sizeof path, "%sresource/gd_PC/event/%s", groot, base); fh = fopen(path, "rb"); }
    if (!fh) { mn_fail = 1; snprintf(mn_failname, sizeof mn_failname, "%s", name); return 0; }
    /* In-event movie? The event's textureMovieExec task exists while its movie starts (the picture goes to a texture of a model in the 3D event: the TV / monitor); else the known
     * 320x240 clip names. VERIFIED (exe): both event movie classes call the same start (0x600540 -> 0x7E0FF0), so the class cannot tell them apart; the task globals can.
     * HYPOTHESIS: why the native player's picture stayed grey / black there is not found yet (see sa2v_movie_inevent). The 64 KB header peek runs only for in-event movies. */
    const uint32_t tex_task = rd32(g + EV_TEXTURE_TASK), eff_task = rd32(g + EV_EFFECT_TASK);
    const int cand = tex_task != 0 || eff_task != 0 || mn_name_inevent(base);
    unsigned vw = 0, vh = 0; char sz[16] = "-";
    if (cand) { mn_peek_size(fh, &vw, &vh); snprintf(sz, sizeof sz, "%ux%u", vw, vh); }
    /* Jast 2026-12-21 (intro at ~10 fps from w84_rel on): the boot intro op360* runs with the effect task set (its 3D overlays, eff 0x41f0d44 on the card log), so the
     * effect-task rule of b8274134 sent it to the guest Sofdec (~3.7 fps decode). VERIFIED in movnative.txt. The intro always stays native. */
    const int boot_intro = !strncasecmp(base, "op360", 5);
    const int inev = !boot_intro && (eff_task != 0 || (cand && !(vw == 640 && vh == 480)));   /* EV_EFFECT_TASK overlays use guest Sofdec; 640x480 full-screen FMVs and the intro stay native */
    mnl("movie start %.60s size %s in-event %s (texture task %#x effect task %#x) player %s", name, sz, inev ? "yes" : "no", (unsigned)tex_task, (unsigned)eff_task,
        inev && !sa2v_movie_inevent ? "guest (movie_inevent=guest)" : "native");
    if (inev && !sa2v_movie_inevent) { fclose(fh); return 0; }
    memset(&M, 0, sizeof M); M.worker = M.athread = M.port = -1; M.feeder = -1; M.g = g; M.vol_q8 = 256;
    M.inev = inev;
    { const int ch = (mn_ach >= 0 && mn_ach_handle == handle) ? mn_ach : (g[VOICE_LANG] != 0 ? 1 : 0);   /* the game's call if it came first, else what it will ask for */
      M.apkt = PLM_DEMUX_PACKET_AUDIO_1 + ch; mn_ach = -1; }
    M.fh = fh; snprintf(M.path, sizeof M.path, "%s", path);
    snprintf(M.bn, sizeof M.bn, "%s", base); { char *dot = strrchr(M.bn, '.'); if (dot) *dot = 0; }
    M.async = sa2v_movie_native_async;
    if (sa2v_movie_native_hw) {   /* the menus' pak read cache and PNG cache share the physically-contiguous pool the hardware decoder needs: movies come first (on the cache owners' thread) */
        extern void sa2v_readcache_drop(void) __attribute__((weak)); if (sa2v_readcache_drop) sa2v_readcache_drop();
        extern void sa2v_d3dx_pngcache_drop(void) __attribute__((weak)); if (sa2v_d3dx_pngcache_drop) sa2v_d3dx_pngcache_drop();
    }
    M.handle = handle; M.start_us = now_us(); M.start_tick = rd32(g + CRI_TICK);
    int prio, mask; mn_thread_params(&prio, &mask);
    if (!M.async) {   /* as before: all set-up on this thread; a failure falls back to the guest player */
        const int rc = mn_prepare();
        if (rc) { mn_fail = rc; snprintf(mn_failname, sizeof mn_failname, "%s", name); fclose(fh); M.fh = NULL; M.handle = 0; return 0; }
    }
    M.active = 1;
    mnl("start %s -> %s (%s)", name, path, M.async ? "async" : "sync");
    { extern void sa2v_movie_stretch_new_movie(const char *name); sa2v_movie_stretch_new_movie(name); }   /* sa2v_ws_overlay.c: a fresh movstretch.txt budget per movie */
    M.worker = sceKernelCreateThread("mn_video", M.async ? start_main : (M.hw ? hw_worker : worker_main), prio, 0x20000, 0, mask, NULL);
    int rc2 = -1;
    if (!M.async) mn_spawn_aux(prio, &rc2);   /* feeder first, audio started before the video thread as before: the order does not matter, both wait on the window */
    const int rc1 = M.worker >= 0 ? sceKernelStartThread(M.worker, 0, NULL) : -1;
    M.call_us = now_us() - t_call;
    mnl("threads: video uid %#x start %d (prio %#x mask %#x) audio start %d; the start call took %.2f ms on the game thread", (unsigned)M.worker, rc1, (unsigned)prio, (unsigned)mask, rc2, (double)M.call_us / 1000.0);
    return 1;
}

/* RGBA8888 from the hardware decoder -> texture bytes B G R A */
static void convert_rgba(const uint8_t *src, uint8_t *dst, uint32_t pitch, uint32_t w, uint32_t h) {
    const int sw = sa2v_movie_native_swap;
    for (uint32_t row = 0; row < h; row++) {
        const uint8_t *sp = src + (size_t)row * w * 4u; uint8_t *o = dst + (size_t)row * pitch; uint32_t x = 0;
#ifdef MN_NEON
        for (; x + 16 <= w; x += 16) {
            uint8x16x4_t p = vld4q_u8(sp + 4u * x);
            if (sw) { const uint8x16_t t = p.val[0]; p.val[0] = p.val[2]; p.val[2] = t; }
            vst4q_u8(o + 4u * x, p);
        }
#endif
        for (; x < w; x++) { const uint8_t r = sp[4 * x], g2 = sp[4 * x + 1], b = sp[4 * x + 2], a = sp[4 * x + 3]; o[4 * x] = sw ? b : r; o[4 * x + 1] = g2; o[4 * x + 2] = sw ? r : b; o[4 * x + 3] = a; }
    }
}

/* ---- colour conversion: pl_mpeg's BT.601 limited-range constants (r = y + 1.596 cr, g = y - 0.391 cb - 0.813 cr, b = y + 2.018 cb), ARGB bytes B G R A */
static inline uint8_t clip8(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
static void convert(const mn_slot *s, uint8_t *dst, uint32_t pitch, uint32_t w, uint32_t h) {
    for (uint32_t row = 0; row < h; row++) {
        const uint8_t *y = s->y + (size_t)row * M.ys, *cb = s->cb + (size_t)(row >> 1) * M.cs, *cr = s->cr + (size_t)(row >> 1) * M.cs;
        uint8_t *o = dst + (size_t)row * pitch; uint32_t x = 0;
#ifdef MN_NEON
        for (; x + 16 <= w; x += 16) {
            const uint8x16_t Y = vld1q_u8(y + x);
            const uint8x8_t C1 = vld1_u8(cb + (x >> 1)), C2 = vld1_u8(cr + (x >> 1));
            const uint8x8x2_t cbz = vzip_u8(C1, C1), crz = vzip_u8(C2, C2);
            const uint8x16_t CB = vcombine_u8(cbz.val[0], cbz.val[1]), CR = vcombine_u8(crz.val[0], crz.val[1]);
            uint8x16x4_t px;
            for (int hh = 0; hh < 2; hh++) {
                const uint8x8_t y8 = hh ? vget_high_u8(Y) : vget_low_u8(Y), b8 = hh ? vget_high_u8(CB) : vget_low_u8(CB), r8 = hh ? vget_high_u8(CR) : vget_low_u8(CR);
                const int16x8_t yy = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(y8)), vdupq_n_s16(16));
                const int16x8_t cbv = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(b8)), vdupq_n_s16(128)), crv = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(r8)), vdupq_n_s16(128));
                const int16x4_t yl = vget_low_s16(yy), yh = vget_high_s16(yy), bl = vget_low_s16(cbv), bh = vget_high_s16(cbv), rl = vget_low_s16(crv), rh = vget_high_s16(crv);
                /* (v * K) >> 14 with K = pl_mpeg constant / 4 (76309 -> 19077, 104597 -> 26149, 25674 -> 6419, 53278 -> 13320); blue 132201 / 8 >> 13 */
                const int32x4_t y32l = vmull_n_s16(yl, 19077), y32h = vmull_n_s16(yh, 19077);
                int16x8_t Yv = vcombine_s16(vshrn_n_s32(y32l, 14), vshrn_n_s32(y32h, 14));
                const int16x8_t Rd = vcombine_s16(vshrn_n_s32(vmull_n_s16(rl, 26149), 14), vshrn_n_s32(vmull_n_s16(rh, 26149), 14));
                const int16x8_t Gd1 = vcombine_s16(vshrn_n_s32(vmull_n_s16(bl, 6419), 14), vshrn_n_s32(vmull_n_s16(bh, 6419), 14));
                const int16x8_t Gd2 = vcombine_s16(vshrn_n_s32(vmull_n_s16(rl, 13320), 14), vshrn_n_s32(vmull_n_s16(rh, 13320), 14));
                const int16x8_t Bd = vcombine_s16(vshrn_n_s32(vmull_n_s16(bl, 16525), 13), vshrn_n_s32(vmull_n_s16(bh, 16525), 13));
                const uint8x8_t R = vqmovun_s16(vaddq_s16(Yv, Rd)), G = vqmovun_s16(vsubq_s16(vsubq_s16(Yv, Gd1), Gd2)), B = vqmovun_s16(vaddq_s16(Yv, Bd));
                if (hh) { px.val[0] = vcombine_u8(vget_low_u8(px.val[0]), B); px.val[1] = vcombine_u8(vget_low_u8(px.val[1]), G); px.val[2] = vcombine_u8(vget_low_u8(px.val[2]), R); }
                else { px.val[0] = vcombine_u8(B, B); px.val[1] = vcombine_u8(G, G); px.val[2] = vcombine_u8(R, R); }
            }
            px.val[3] = vdupq_n_u8(255);
            vst4q_u8(o + 4u * x, px);
        }
#endif
        for (; x < w; x++) {
            const int yy = ((int)y[x] - 16) * 76309 >> 16, c1 = (int)cb[x >> 1] - 128, c2 = (int)cr[x >> 1] - 128;
            o[4 * x] = clip8(yy + ((c1 * 132201) >> 16)); o[4 * x + 1] = clip8(yy - ((c1 * 25674) >> 16) - ((c2 * 53278) >> 16)); o[4 * x + 2] = clip8(yy + ((c2 * 104597) >> 16)); o[4 * x + 3] = 255;
        }
    }
}

/* ---- the hooks */
#define ARG(k) rd32(gb + esp + 4u + 4u * (uint32_t)(k))
/* Movie time in CRI ticks. Signed and clamped at 0: the intro pauses the movie handle right after the start call, BEFORE the first frame is ready,
 * so base_tick used to be taken AFTER pause_tick; the unsigned difference wrapped to ~4e9 ticks, every ring frame counted as late and the movie
 * fast-forwarded at decoder speed (playtest 2026-11-13: 46 frames consumed in 30 CRI ticks, 230 in 2.1 s) while the overlays kept the CRI clock. */
static inline uint32_t cur_eff_ticks(uint32_t tick) {
    const int32_t e = (int32_t)((M.paused ? M.pause_tick : tick) - M.base_tick - M.paused_ticks);
    return e < 0 ? 0u : (uint32_t)e;
}

void *sa2v_mn_hook(uint32_t va, void *s, void *g, int *handled) {
    *handled = 0;
    if (!sa2v_movie_native_on) return NULL;
    uint8_t *sb = (uint8_t *)s, *gb = (uint8_t *)g;
    const uint32_t esp = gc_rd32(sb + GC_ESP);
    const uint32_t h = ARG(0);
    const uint32_t tick = rd32(gb + CRI_TICK);
#define DONE(v) do { *handled = 1; return gc_return(s, g, (v)); } while (0)
    if (va == 0x7e0ff0) {
        if (M.active && h != M.handle) {                           /* a second movie (effect / monitor textures) plays on the guest path */
            char nm[48]; uint32_t k = 0; for (; k < sizeof nm - 1; k++) { nm[k] = (char)gb[ARG(1) + k]; if (!nm[k]) break; } nm[k] = 0;
            sa2v_movie_last_native = 0; mnl("movie start %.40s: a native movie is playing, second movie player guest", nm);
            { extern void sa2v_cutsweep_movie(const char *, int, uint32_t) __attribute__((weak)); if (sa2v_cutsweep_movie) sa2v_cutsweep_movie(nm, 0, gc_rd32(gb + esp)); } return NULL;
        }
        const int ok = native_start(gb, h, ARG(1)); sa2v_movie_last_native = ok;
        { extern void sa2v_cutsweep_movie(const char *, int, uint32_t) __attribute__((weak));   /* test-only cutscene sweep log */
          if (sa2v_cutsweep_movie) { char nm[48]; uint32_t k = 0; for (; k < sizeof nm - 1; k++) { nm[k] = (char)gb[ARG(1) + k]; if (!nm[k]) break; } nm[k] = 0;
            sa2v_cutsweep_movie(nm, ok, gc_rd32(gb + esp)); } }
        if (ok) DONE(0);
        return NULL;
    }
    if (va == 0x7e0eb0 || va == 0x7def50) {
        if (M.active && h == M.handle) {
            /* Jast 2026-11-17: skipping the opening movie (op360us) kept its song playing for a few seconds (through the title's loads).
             * Stop the music the moment the intro movie is stopped in the intro (GameMode 8); the title starts its own music afterwards. */
            const int intro = !strncmp(M.bn, "op360", 5);   /* the game has already switched GameMode (8 -> 12) when it stops the movie */
            native_stop();
            if (intro) { gc_call(s, 0x00442F50u, NULL, 0, NULL); mnl("MOVNATIVE intro skipped: music stopped (StopMusic 0x442F50)"); }
        }
        return NULL;
    }
    if (va == 0x7e2660) {                                         /* mwPlySetAudioCh(handle, ch): follow it; the guest call still runs (harmless on its handle) */
        const uint32_t ch = ARG(1);
        if (ch <= 1u) {
            if (M.active && h == M.handle) {
                const int t = PLM_DEMUX_PACKET_AUDIO_1 + (int)ch;
                if (t != M.apkt) { mnl("audio channel %u -> stream %#x (switched while playing)", ch, (unsigned)t); M.apkt = t; }   /* both streams are the same ADX format and length */
            } else { mn_ach_handle = h; mn_ach = (int)ch; }
        }
        return NULL;
    }
    if (!M.active || h != M.handle) return NULL;
    switch (va) {
    case 0x7e1f80: {                                              /* mwPlyGetFrm(handle, info) */
        const uint32_t info = ARG(1); M.n_getfrm++;
        {   /* gaps between two polls of the game thread in the first seconds of a movie: names the stalls that make the clock drop frames (HYPOTHESIS: SD log writes, set-up) */
            const uint64_t nu = now_us();
            if (M.last_get_us) {
                const uint32_t gap = (uint32_t)(nu - M.last_get_us);
                if (gap > M.gap_max_us && nu - M.start_us < 6000000u) M.gap_max_us = gap;
                if (gap > 45000u && nu - M.start_us < 6000000u && M.gaps < 16u) {
                    M.gaps++; mnl("GetFrm gap %.1f ms at +%.2f s (clock %s, ring %u, delivered %u dropped %u)", (double)gap / 1000.0, (double)(nu - M.start_us) / 1e6,
                                  M.started ? "running" : "not started", (unsigned)(__atomic_load_n(&M.widx, __ATOMIC_ACQUIRE) - M.ridx), M.delivered, M.dropped);
                }
            }
            M.last_get_us = nu;
        }
        if (M.held) { M.held = 0; __atomic_store_n(&M.ridx, M.ridx + 1, __ATOMIC_RELEASE); }
        memset(gb + info, 0, 0xA8);
        const uint32_t avail = __atomic_load_n(&M.widx, __ATOMIC_ACQUIRE) - M.ridx;
        if (!M.started) {
            if (avail < RING - 1 && !M.eof) DONE(info);     /* start the clock with the ring (almost) full: the first IDR needs ~37 ms and the following frames were dropped (movhw2: 37 of 994) */
            if (!avail) DONE(info);
            M.started = 1;
            /* Jast 12-06: intro video (op360*) runs alongside external BGM (btl_opng.adx) & 3D overlays; anchor to start_tick so async prepare doesn't lag the video behind audio/effects */
            M.base_tick = (strncmp(M.bn, "op360", 5) == 0 && !M.paused) ? M.start_tick : (M.paused ? M.pause_tick : tick);
            M.audio_go = 1;
            M.clock_us = now_us() - M.start_us; mnl("clock started +%.1f ms after the start call, ring %u", (double)M.clock_us / 1000.0, (unsigned)avail);
        }
        const uint64_t tgt = (uint64_t)((double)cur_eff_ticks(tick) * M.fps / 60.0);
        for (;;) {
            const uint32_t n = __atomic_load_n(&M.widx, __ATOMIC_ACQUIRE) - M.ridx;
            if (!n) break;
            mn_slot *sl = &M.ring[M.ridx % RING];
            if (sl->idx > tgt) break;
            if (n >= 2 && M.ring[(M.ridx + 1) % RING].idx <= tgt) { M.dropped++; gc_wr32(gb + h + 0xA8, rd32(gb + h + 0xA8) + 1); __atomic_store_n(&M.ridx, M.ridx + 1, __ATOMIC_RELEASE); continue; }
            if (M.have_idx && sl->idx == M.last_idx) break;
            M.held = 1; M.last_idx = sl->idx; M.have_idx = 1; M.delivered++;
            gc_wr32(gb + h + 0xA0, rd32(gb + h + 0xA0) + 1);
            gc_wr32(gb + info, sl->idx + 1); gc_wr32(gb + info + 0x0C, M.w); gc_wr32(gb + info + 0x10, M.h);
            break;
        }
        DONE(info);
    }
    case 0x7e2df0: M.dst_pitch = ARG(1); M.dst_h = ARG(2); M.n_lock++; DONE(0);       /* (handle, pitch, height): movnat6 log showed arg1 = 0xa00 = 640 * 4 */
    case 0x7e2780: {                                              /* convert (handle, info, bits): bits = the guest address of the locked texture (movnat6) */
        const uint32_t bits = ARG(2), pitch = M.dst_pitch;
        if (M.n_cvlog < 3) { M.n_cvlog++; mnl("convert: held %d bits %#x pitch %u w %u h %u dst_h %u info %#x", M.held, bits, pitch, M.w, M.h, M.dst_h, ARG(1)); }
        /* guard: the destination must lie inside the guest window ([0x400000, 0x0A000000)) for the whole w x h picture */
        const uint64_t last = (uint64_t)bits + (uint64_t)pitch * (M.h ? M.h - 1 : 0) + 4u * M.w;
        if (M.held && M.w && M.h && bits >= 0x00400000u && pitch >= 4u * M.w && last <= 0x0A000000u) {
            const uint64_t t0 = now_us();
            if (M.hw) convert_rgba(M.ring[M.ridx % RING].y, gb + bits, pitch, M.w, M.h); else convert(&M.ring[M.ridx % RING], gb + bits, pitch, M.w, M.h);
            const double ms = (double)(now_us() - t0) / 1000.0; M.conv_ms += ms; if (ms > M.conv_max) M.conv_max = ms; M.conv_n++;
        } else if (M.held) { M.bad_dst++; if (M.bad_dst <= 3) mnl("convert skipped: bits %#x pitch %u w %u h %u", bits, pitch, M.w, M.h); }
        DONE(0);
    }
    case 0x7e1340: M.n_rel++; DONE(0);
    case 0x7e26b0: {
        const int end = M.eof && M.widx == M.ridx && !M.held && M.worker_done;
        DONE(end ? 3u : 2u);       /* CRI MWPLY status: 2 PLAYING, 3 PLAYEND (the class maps 3 to its own end handling), 4 ERROR (found by movnat3: 3 while playing ended the movie at once) */
    }
    case 0x7e2560: { const uint32_t a = ARG(1), b = ARG(2); gc_wr32(gb + a, M.started ? (uint32_t)((double)cur_eff_ticks(tick) * 1000.0 / 60.0) : 0u); gc_wr32(gb + b, 1000u); DONE(1); }
    case 0x7e0a70: {
        const int p = ARG(1) != 0;
        if (p && !M.paused) { M.paused = 1; M.pause_tick = tick; }
        else if (!p && M.paused) { M.paused = 0; M.paused_ticks += tick - M.pause_tick; }
        DONE(0);
    }
    case 0x7e25e0: {
        const int32_t v = (int32_t)ARG(1);                        /* 0.1 dB steps, -960 = silent */
        M.vol_q8 = v <= -960 ? 0 : v >= 0 ? 256 : (int)(256.0 * pow(10.0, v / 200.0));
        DONE(0);
    }
    default: break;
    }
    return NULL;
}

int sa2v_mn_line(char *b, int size) {
    static uint32_t pd, pdr, pdec, pconv; static double pdms, pcms;
    sa2v_mn_flush();   /* the queued movnative.txt lines (called by the app's tick thread; nothing here runs on the game thread) */
    { extern void sa2v_movstretch_flush(void); sa2v_movstretch_flush(); }
    if (mn_fail) {
        static const char *const why[] = { "?", "file not found", "arena memblock", "arena too small", "demuxer buffer", "stopped during set-up" };
        const int r = snprintf(b, (size_t)size, "MOVNATIVE start failed (%s) for %s: %s", mn_fail >= 1 && mn_fail <= 5 ? why[mn_fail] : why[0], mn_failname,
                               M.async && M.active ? "async start, the movie ends" : "falling back to the guest player");
        mn_fail = 0; return r;
    }
    if (!M.active && !M.decoded) return 0;
    if (M.decoded < pdec) { pdec = 0; pdms = 0; }   /* a new movie: the counters restarted (the first line of e0411 showed +4294966028) */
    if (M.conv_n < pconv) { pconv = 0; pcms = 0; }
    const uint32_t dd = M.decoded - pdec, cc = M.conv_n - pconv;
    int o = snprintf(b, (size_t)size, "MOVNATIVE %s %s %ux%u %.2f fps | decoded %u (+%u, %.2f ms avg, max %.2f) delivered %u dropped %u ring %u | convert %u (+%u, %.2f ms avg, max %.2f) | audio %s rate %u under %u out %u | bad_dst %u | eof %d"
        " | start: %s, game thread %.2f ms in the start call, prepare %.1f ms (decoder %.1f), clock +%.0f ms, GetFrm gaps >45 ms %u (max %.1f ms in the first 6 s)",
        M.active ? "active" : "stopped", M.was_hw ? "hw" : "cpu", M.w, M.h, M.fps, M.decoded, dd, dd ? (M.dec_ms - pdms) / dd : 0.0, M.dec_max, M.delivered, M.dropped, (unsigned)(M.widx - M.ridx),
        M.conv_n, cc, cc ? (M.conv_ms - pcms) / cc : 0.0, M.conv_max, M.adx_ok ? "adx" : (M.adx_bad ? "bad" : "none"), M.rate, M.under, M.aout, M.bad_dst, M.eof,
        M.async ? "async" : "sync", (double)M.call_us / 1000.0, (double)M.prep_us / 1000.0, (double)M.prep_hw_us / 1000.0, (double)M.clock_us / 1000.0, M.gaps, (double)M.gap_max_us / 1000.0);
    pdec = M.decoded; pconv = M.conv_n; pdms = M.dec_ms; pcms = M.conv_ms; (void)pd; (void)pdr;
    if (!M.active) { M.decoded = 0; }
    return o;
}
