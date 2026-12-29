/* sa2v_musiclat.c: MUSICLAT, one line per song start, from the moment the game (or our mod) asks for a song to the first PCM of it that the mixer
 * hands to sceAudioOutOutput (REGRESSIONS_LOG RG5: "music starts late", Jast final1205j O1 intro / O2 menus / O23 picked stage songs).
 *
 *   MUSICLAT <where> src=<file> req=<abs ms> reset=+<ms> open=+<ms> (<open ms> kept <0|1>) dec=+<ms> push=+<ms> first_audio=+<ms>
 *            frames_to_dec=<n> stall_max=<ms>@+<ms> skip_ms=<n> (dec <ms> pushed <ms>) vol=<gain> kick=<passes>/<ms> end=<why>
 *
 *   req          the PlayMusic 0x442CF0 / PlaySong_Queue 0x443530 / ResetMusic 0x442D90 call (after the picker's swap), process ms
 *   reset        ResetMusic within 2 s after it (PlayMusic only stores the name: ResetMusic starts it), relative ms; -1 = none
 *   open         the VFS open of that .adx (the CRI file thread), and how long the open itself took / kept = reopened from adx_keep
 *   dec          the first ADX block decoded (0x7D0A70) after req
 *   push         the first non-zero PCM of a DirectSound stream (the music path) entering the mixer
 *   first_audio  the mixer has read past that first non-zero frame: the buffer holding it goes to sceAudioOutOutput now (<= 5.3 ms grain)
 *   frames_to_dec  game frames between req and dec. HYPOTHESIS under test: a start needs ~12 CRI server passes, so this stays ~12 whatever
 *                the frame time is (Vita final1205j MUSICT: 12-13 frames for 178 ms .. 4868 ms)
 *   stall_max    the longest gap between two game frames from req to the end of the line's window, and when it began (relative ms)
 *   skip_ms      decoded audio minus non-zero audio pushed to the mixer, 3 s after first_audio. Normal: the decode lead, a few hundred ms.
 *                Seconds = audio that was decoded but never reached the speaker ("starts a couple of seconds INTO the track")
 *   vol          the stream gain at first_audio (0 = a fade-in still at zero)
 *   kick         music_kick passes made for this start, and the ms they took
 *   end          done (3 s after first_audio) / timeout (12 s) / next (another song was asked for first)
 * Every field is -1 when the event did not happen. At most SA2V_MUSICLAT_MAX_LINES lines a run; emitted on the main thread through the
 * app's log (log_async: queued, no card write on the caller). The hooks on the decoder / mixer / VFS threads only store times (one
 * flag test when off). The decode and push counts include every ADX stream (a guide voice too): skip_ms is a coarse signal. */
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "sa2v_musiclat.h"

int sa2v_musiclat_on;
int sa2v_fmv_audio = 1;
int sa2v_music_kick_ms;
int sa2v_music_early;    /* run.cfg music_early=1 (sa2v_music_game.c music_early; default 0) */
volatile int sa2v_musiclat_armed;

static void (*ml_log)(const char *line);
void sa2v_musiclat_set_log(void (*fn)(const char *line)) { ml_log = fn; }
int sa2v_musiclat_wanted(void) { return sa2v_musiclat_on || sa2v_music_kick_ms > 0 || sa2v_fmv_audio; }

#define DONE_AFTER_US   3000000ull
#define TIMEOUT_US      12000000ull
#define PENDING_US      5000000ull
#define RESET_WIN_US    2000000ull
#define SAME_NAME_US    2000000ull   /* City Escape's changer asks for the same song every tick: a repeat within 2 s of the last is not a start */

static struct {
    char where[24], src[48], fn[12];
    uint64_t t_req, t_reset, t_open, t_dec, t_push, t_out;
    uint32_t open_us; int reused;
    uint32_t frames, frames_dec;
    uint64_t last_frame, gap_max, gap_at;
    uint64_t dec_frames, push_frames; /* decoded frames, pushed frames from each stream's first non-zero frame on (both at L.rate) */
    uint32_t rate;
    float vol;
    uint32_t kick_passes, kick_us;
    uint8_t  nz_set[SA2V_MUSICLAT_DS]; uint32_t nz_wr[SA2V_MUSICLAT_DS];
    uint8_t  fresh[SA2V_MUSICLAT_DS];   /* this stream may carry the new song: Play()ed or pushed an all-zero chunk since req (the old song is gone) */
} L;
static uint8_t ds_loop[SA2V_MUSICLAT_DS];   /* looping DirectSound buffers (music; one-shot effects are not looping), kept across starts */
static char last_name[48]; static uint64_t last_name_t;
static unsigned n_lines;

void sa2v_musiclat_reset_all(void) { memset(&L, 0, sizeof L); memset(ds_loop, 0, sizeof ds_loop); sa2v_musiclat_armed = 0; last_name[0] = 0; last_name_t = 0; n_lines = 0; }
unsigned sa2v_musiclat_lines(void) { return n_lines; }

static void set_once(uint64_t *f, uint64_t t) { uint64_t z = 0; if (!t) t = 1; __atomic_compare_exchange_n(f, &z, t, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED); }
static long rel(uint64_t t) { return t && L.t_req && t >= L.t_req ? (long)((t - L.t_req) / 1000u) : -1; }
static const char *base(const char *p) { const char *s = strrchr(p, '/'); if (!s) s = strrchr(p, '\\'); return s ? s + 1 : p; }

static void emit(const char *why) {
    if (!sa2v_musiclat_armed) return;
    sa2v_musiclat_armed = 0;
    if (!sa2v_musiclat_on || !ml_log || n_lines >= SA2V_MUSICLAT_MAX_LINES) return;
    n_lines++;
    const uint32_t rate = L.rate ? L.rate : 44100u;
    const long dec_ms = (long)(L.dec_frames * 1000u / rate), push_ms = (long)(L.push_frames * 1000u / rate);
    const long skip = L.t_out ? dec_ms - push_ms : -1;
    char b[480];
    snprintf(b, sizeof b, "MUSICLAT %s src=%s req=%llu reset=%+ld open=%+ld (%.1f ms kept %d) dec=%+ld push=%+ld first_audio=%+ld frames_to_dec=%ld"
             " stall_max=%ld@%+ld skip_ms=%ld (dec %ld pushed %ld) vol=%.2f kick=%u/%u end=%s via=%s",
             L.where, L.src[0] ? L.src : "?", (unsigned long long)(L.t_req / 1000u), rel(L.t_reset), rel(L.t_open), (double)L.open_us / 1000.0, L.reused,
             rel(L.t_dec), rel(L.t_push), rel(L.t_out), L.t_dec ? (long)L.frames_dec : -1L,
             (long)(L.gap_max / 1000u), L.gap_max ? rel(L.gap_at) : -1L, skip, dec_ms, push_ms, (double)L.vol, L.kick_passes, L.kick_us / 1000u, why, L.fn);
    ml_log(b);
}

static void arm(uint64_t t, const char *fn, const char *where, const char *name) {
    if (sa2v_musiclat_armed) emit("next");
    sa2v_musiclat_armed = 0;
    memset(&L, 0, sizeof L);
    snprintf(L.where, sizeof L.where, "%s", where ? where : "?");
    snprintf(L.src, sizeof L.src, "%s", name ? name : "");
    snprintf(L.fn, sizeof L.fn, "%s", fn ? fn : "?");
    L.t_req = t ? t : 1; L.last_frame = t;
    __atomic_store_n(&sa2v_musiclat_armed, 1, __ATOMIC_RELEASE);
}

/* Wave 39: sticky record for intro song (btl_opng.adx) so emit("done") + any subsequent .adx open cannot wipe t_out mid-intro. */
static struct { char src[64]; uint64_t t_req, t_out; } L_sticky;
static void sticky_req(const char *name, uint64_t t) {
    if (!name || strcasecmp(name, "btl_opng.adx")) return;
    snprintf(L_sticky.src, sizeof L_sticky.src, "%s", name);
    L_sticky.t_req = t ? t : 1;
    __atomic_store_n(&L_sticky.t_out, 0, __ATOMIC_RELEASE);
}

void sa2v_musiclat_req(uint64_t t, const char *fn, const char *where, const char *name) {
    if (!sa2v_musiclat_wanted()) return;
    const int is_reset = fn && !strcmp(fn, "Reset");
    if (is_reset) {
        if (sa2v_musiclat_armed && L.t_req && t - L.t_req < RESET_WIN_US) { set_once(&L.t_reset, t); return; }
        arm(t, fn, where, last_name);   /* a Reset alone restarts the stored song */
        set_once(&L.t_reset, t);
        return;
    }
    if (!name || !*name) return;
    if (!strcasecmp(name, last_name) && t - last_name_t < SAME_NAME_US) { last_name_t = t; return; }
    snprintf(last_name, sizeof last_name, "%s", name); last_name_t = t;
    sticky_req(name, t);
    arm(t, fn, where, name);
}

void sa2v_musiclat_open(uint64_t t, const char *path, int reused, uint32_t open_us) {
    if (!sa2v_musiclat_wanted() || !path) return;
    const char *b = base(path);
    if (!sa2v_musiclat_armed) { sticky_req(b, t); arm(t, "open", "open", b); }               /* a start that came through no hooked call (event music, ...) */
    else if (L.t_open || (L.src[0] && strcasecmp(b, L.src))) return;      /* another .adx (a jingle, a voice file) */
    L.open_us = open_us; L.reused = reused;
    set_once(&L.t_open, t);
}

void sa2v_musiclat_decode(uint64_t t, uint32_t frames) {
    if (!sa2v_musiclat_armed) return;
    __atomic_fetch_add(&L.dec_frames, (uint64_t)frames, __ATOMIC_RELAXED);
    if (!L.t_dec) { L.frames_dec = L.frames; set_once(&L.t_dec, t); }
}

void sa2v_musiclat_play(uint64_t t, uint32_t id, int looping) {
    (void)t;
    if (id >= SA2V_MUSICLAT_DS) return;
    ds_loop[id] = looping != 0;
    if (sa2v_musiclat_armed) L.fresh[id] = 1;
}

void sa2v_musiclat_push(uint64_t t, uint32_t id, uint32_t rate, uint32_t block_align, const uint8_t *data, uint32_t frames, uint32_t wr_before) {
    if (!sa2v_musiclat_armed || id >= SA2V_MUSICLAT_DS || !ds_loop[id] || !block_align || !data || !rate) return;
    if (L.nz_set[id]) { L.push_frames += frames; return; }
    const uint32_t bytes = frames * block_align;
    uint32_t i = 0; while (i < bytes && !data[i]) i++;
    if (i >= bytes) { L.fresh[id] = 1; return; }    /* silence: whatever played here before has ended */
    if (!L.fresh[id]) return;                        /* the previous song still sounding on this buffer */
    const uint32_t k = i / block_align;
    L.nz_wr[id] = wr_before + k; L.nz_set[id] = 1;
    if (!L.rate) L.rate = rate;
    L.push_frames += frames - k;
    set_once(&L.t_push, t);
}

void sa2v_musiclat_out(uint64_t t, uint32_t id, uint32_t rd, float vol) {
    if (!sa2v_musiclat_armed || L.t_out || id >= SA2V_MUSICLAT_DS || !L.nz_set[id]) return;
    if ((int32_t)(rd - L.nz_wr[id]) <= 0) return;
    L.vol = vol;
    set_once(&L.t_out, t);
    if (L_sticky.t_req && !strcasecmp(L.src, L_sticky.src)) set_once(&L_sticky.t_out, t);
}

void sa2v_musiclat_frame(uint64_t t) {
    if (!sa2v_musiclat_armed) return;
    L.frames++;
    if (L.last_frame && t > L.last_frame && t - L.last_frame > L.gap_max) { L.gap_max = t - L.last_frame; L.gap_at = L.last_frame; }
    L.last_frame = t;
    if (L.t_out && t - L.t_out >= DONE_AFTER_US) emit("done");
    else if (t - L.t_req >= TIMEOUT_US) emit("timeout");
}

int sa2v_musiclat_start_pending(uint64_t t) { return sa2v_musiclat_armed && L.t_req && !L.t_dec && t - L.t_req < PENDING_US; }
void sa2v_musiclat_kick_note(uint32_t passes, uint32_t us) { if (sa2v_musiclat_armed) { L.kick_passes += passes; L.kick_us += us; } }

int sa2v_musiclat_audio(const char *src, uint64_t *t_req, uint64_t *t_out) {
    if (L.t_req && !strcasecmp(L.src, src)) {
        *t_req = L.t_req; *t_out = __atomic_load_n(&L.t_out, __ATOMIC_RELAXED);
        return 1;
    }
    if (L_sticky.t_req && !strcasecmp(L_sticky.src, src)) {
        *t_req = L_sticky.t_req; *t_out = __atomic_load_n(&L_sticky.t_out, __ATOMIC_RELAXED);
        return 1;
    }
    return 0;
}

#ifndef SA2V_MUSICLAT_NO_GLUE
/* ---- glue: the hook pointers of the VFS / ADX decoder / DirectSound / mixer files (NULL = off: one test there), the game-side calls */
#include "sa2v_plat.h"
extern void (*sa2v_vfs_lat_open)(const char *host, int reused, uint32_t open_us);
extern uint64_t (*sa2v_vfs_lat_clock)(void);
extern void (*sa2v_adx_lat_decode)(uint32_t frames);
extern void (*sa2v_dsound_lat_play)(uint32_t id, int looping);
extern void (*sa2v_mixer_lat_push)(uint32_t id, uint32_t rate, uint32_t block_align, const uint8_t *d, uint32_t frames, uint32_t wr_before);
extern void (*sa2v_mixer_lat_out)(uint32_t id, uint32_t rd, float vol);
extern volatile const int *sa2v_mixer_lat_gate;
static uint64_t g_clock(void) { return sa2v_plat_mono_us(); }
static void g_open(const char *host, int reused, uint32_t us) { sa2v_musiclat_open(sa2v_plat_mono_us(), host, reused, us); }
static void g_decode(uint32_t frames) { if (sa2v_musiclat_armed) sa2v_musiclat_decode(sa2v_plat_mono_us(), frames); }
static void g_play(uint32_t id, int looping) { sa2v_musiclat_play(sa2v_plat_mono_us(), id, looping); }
static void g_push(uint32_t id, uint32_t rate, uint32_t ba, const uint8_t *d, uint32_t frames, uint32_t wr) { if (sa2v_musiclat_armed) sa2v_musiclat_push(sa2v_plat_mono_us(), id, rate, ba, d, frames, wr); }
static void g_out(uint32_t id, uint32_t rd, float vol) { sa2v_musiclat_out(sa2v_plat_mono_us(), id, rd, vol); }
/* app start, after run.cfg: installs the hooks when music_lat or music_kick is on */
void sa2v_musiclat_install(void) {
    if (!sa2v_musiclat_wanted()) return;
    sa2v_vfs_lat_clock = g_clock; sa2v_vfs_lat_open = g_open;
    sa2v_adx_lat_decode = g_decode; sa2v_dsound_lat_play = g_play;
    sa2v_mixer_lat_push = g_push; sa2v_mixer_lat_out = g_out; sa2v_mixer_lat_gate = &sa2v_musiclat_armed;
}
static uint32_t rd32_(const uint8_t *g, uint32_t va) { uint32_t v; memcpy(&v, g + va, 4); return v; }
static int16_t rd16_(const uint8_t *g, uint32_t va) { int16_t v; memcpy(&v, g + va, 2); return v; }
/* sa2v_super.c wrappers of PlayMusic / PlaySong_Queue / ResetMusic (main thread): name_va = the guest string (0 for Reset) */
void sa2v_musiclat_game_req(const uint8_t *g, const char *fn, uint32_t name_va) {
    if (!sa2v_musiclat_wanted() || !g) return;
    const uint32_t mode = rd32_(g, 0x0174B040u);   /* GameMode: 4/5 stage, 7/8 event (the intro), 13/14 frontend */
    char where[24];
    if (mode == 13u || mode == 14u) snprintf(where, sizeof where, "menu%u.%u.%u", (unsigned)mode, (unsigned)rd32_(g, 0x01D7BB10u), (unsigned)rd32_(g, 0x01D7BB14u));
    else if (mode == 4u || mode == 5u) snprintf(where, sizeof where, "stage%d.s%d", (int)rd16_(g, 0x01934B70u), (int)rd16_(g, 0x01934BE0u));
    else if (mode == 7u || mode == 8u) snprintf(where, sizeof where, "event%u", (unsigned)mode);
    else snprintf(where, sizeof where, "mode%u", (unsigned)mode);
    char nm[48] = "";
    if (name_va > 0x00010000u && name_va < 0x1FFFFF00u) { unsigned k = 0; for (; k < sizeof nm - 1 && g[name_va + k]; k++) nm[k] = (char)g[name_va + k]; nm[k] = 0; }
    sa2v_musiclat_req(sa2v_plat_mono_us(), fn, where, nm);
}
void sa2v_musiclat_game_frame(void) { if (sa2v_musiclat_armed) sa2v_musiclat_frame(sa2v_plat_mono_us()); }
#endif
