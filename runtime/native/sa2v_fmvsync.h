/* sa2v_fmvsync.h: event movies (intro op360us.sfd in event e0361 and the other event .sfd movies) on the movie's clock.
 *
 * How the two sides advance (VERIFIED by disassembly of sonic2app.exe, 2026-10-31, task de26fmvsync):
 *   Overlays (flare / wash / streak effects drawn on top of the movie): event entities. The event frame 0x5FB270 runs
 *     [0x1DEB514] passes over the object lists + 0x602200 (event clock [0x1DB0EC0] += 0.5 per pass), then ONE display
 *     pass. sa2v_frameskip.c sets [0x1DEB514] from the real time (auto mode: ~60 passes per second; Jast's de26 log
 *     FSKIP lines: 59.3-60.9 passes/s over the intro).
 *   Movie: the event script starts it with 0x5FAFB0 (task 0x5FAED0, pointer [0x1AEDE10] while it lives). Its picture
 *     is whatever Sofdec hands out at the current SFD time; mwPlyGetFrm 0x7E1F80 drops frames that are late (MWPLY
 *     handle +0xA8 dropped, +0xA0 delivered). The SFD time only moves in the CRI "vsync" handlers (kind 2: MWSFSVR
 *     0x7EB990 -> 0x7EB3B0 -> 0x7E32D0 -> sftim 0x7F3940), which run in the CRI thread 0x7C58B0: loop { 0x7C5820 =
 *     Sleep to just past the NEXT 1/60 s boundary of timeGetTime; [0x17523AC]++; kind-2 handlers }. A late wake-up
 *     (thread waiting for the runtime lock, a long main-thread stretch) loses those ticks for good: the movie's
 *     clock can run slower than real time while the overlays keep real time. On the PC (separate, high-priority
 *     thread, 60 Hz logic, 1 pass per frame) both count the same 60 Hz ticks.
 * Fix A (CRI catch-up, sa2v_frameskip.c sub_7c5820): the CRI tick loop runs the ticks it missed after a late wake-up
 * (at most 15 in a row), so the CRI clock = real time, as on the PC; the movie, the CRI audio servers' vsync work and the
 * overlays then all keep real time. Host proof (2026-10-31, build/sd-host/logs): without it 1560 CRI ticks in 44 s.
 * Fix B (event passes): while an event movie is alive and frameskip is active (auto or N >= 2), the event's
 * passes per drawn frame follow the CRI tick counter [0x17523AC] instead of the wall clock: one pass per CRI tick, as
 * on the PC. A frame never runs 0 passes (as sa2v_frameskip.c: at most one tick ahead), at most `cap` passes
 * (sa2v_frameskip_max) and the rest carries to the next frames (bounded to FMV_OWED_MAX, so a long stall cannot
 * build an endless catch-up). Outside event movies nothing changes (gameplay pacing untouched).
 * fmvsync=2 (measure): the original pacing, plus the same bookkeeping and the per-second FMVSYNC line. Modes 3 / 4 = A / B
 * alone (for the A/B test). */
#ifndef SA2V_FMVSYNC_H
#define SA2V_FMVSYNC_H
#include <stdint.h>

#define FMV_MOVIE_TASK  0x01AEDE10u   /* event movie task (0x5FAFB0 sets it, its delete 0x5FAF20 clears it) */
#define FMV_CRI_VSYNC   0x017523ACu   /* CRI 60 Hz tick count (0x7C58B0 loop) */
#define FMV_MGR         0x01A557B8u   /* movie system singleton (0x423C10); +8 = the event movie player */
#define FMV_OWED_MAX    120           /* carry at most 2 s of CRI ticks */
/* run.cfg fmvsync= : 0 off; 1 = both fixes; 2 = measure only (FMVSYNC lines); 3 = CRI catch-up only; 4 = event passes only */
#define FMV_CRI_ON(m)     ((m) == 1 || (m) == 3)
#define FMV_PASSES_ON(m)  ((m) == 1 || (m) == 4)

typedef struct {
    int active;          /* the previous event frame had a movie */
    uint32_t last_cri;   /* CRI tick count at that frame */
    int32_t owed;        /* CRI ticks not yet run as passes (may be -1: one pass ahead) */
} sa2v_fmvsync_st;

/* Passes for this event frame. movie: an event movie is alive; cri: [0x17523AC] now; n_wall: what the wall-clock
 * pacing chose; cap: most passes per frame (>= 1). The first movie frame keeps n_wall and starts the count. */
static inline uint32_t sa2v_fmvsync_ticks(sa2v_fmvsync_st *s, int movie, uint32_t cri, uint32_t n_wall, uint32_t cap) {
    if (!movie) { s->active = 0; return n_wall; }
    if (!s->active) { s->active = 1; s->last_cri = cri; s->owed = 0; return n_wall; }
    const uint32_t d = cri - s->last_cri;              /* wraps like the guest counter */
    s->last_cri = cri;
    int64_t o = (int64_t)s->owed + (d > (uint32_t)FMV_OWED_MAX ? (uint32_t)FMV_OWED_MAX : d);
    if (o > FMV_OWED_MAX) o = FMV_OWED_MAX;
    int64_t n = o < 1 ? 1 : o;
    if (cap < 1) cap = 1;
    if (n > (int64_t)cap) n = cap;
    o -= n;
    if (o < -1) o = -1;
    s->owed = (int32_t)o;
    return (uint32_t)n;
}

/* Fix C, the intro's song (Jast 2026-12-07: "overlayed effects and audio not in sync"). VERIFIED on the Vita (run mlat1): btl_opng.adx is heard 685 ms after the
 * game asks for it, and lost event ticks were never repaid: the intro draws 30 frames per second and frameskip_max=2 is exactly 60 passes per second. On the
 * PC the song and the event clock start together. So the passes follow the song: until it is heard one pass per frame (the least), then passes since the request
 * = 1/60 s of song since its first audio, at most FMV_SONG_CAP per frame to catch up. The movie's resume cue (event frame 59) comes after that has settled. */
#define FMV_SONG        "btl_opng.adx"
#define FMV_SONG_CAP    4u
#define FMV_SONG_WAIT   2500000u      /* us: a song that is not heard by then no longer holds the event */
typedef struct { uint64_t t_req; uint32_t passes; } sa2v_fmvsong_st;
/* t_req / t_out: the song's request and first audio (us, 0 = none). Returns the passes, 0 = no song to follow (use the CRI choice). */
static inline uint32_t sa2v_fmvsong_ticks(sa2v_fmvsong_st *s, int movie, uint64_t now, uint64_t t_req, uint64_t t_out) {
    if (!movie || !t_req || now < t_req) { s->t_req = 0; s->passes = 0; return 0; }
    if (s->t_req != t_req) { s->t_req = t_req; s->passes = 0; }
    if (!t_out && now - t_req > FMV_SONG_WAIT) return 0;
    uint32_t n = 1;
    if (t_out && now > t_out) {
        const uint64_t due = (now - t_out) * 60u / 1000000u;
        if (due > s->passes) { const uint64_t o = due - s->passes; n = o > FMV_SONG_CAP ? FMV_SONG_CAP : (uint32_t)o; }
    }
    s->passes += n;
    return n;
}
#endif
