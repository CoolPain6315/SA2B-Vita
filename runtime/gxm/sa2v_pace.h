/* sa2v_pace.h: vblank-locked frame pacing for the stage tick loop (City Escape car / world judder; docs/CAR_STUTTER.md).
 *
 * Problem (VERIFIED on the host with the real frameskip code, hand-test logs on the Vita): frameskip=auto gives each drawn frame
 * floor(real time since the previous frame x 60) ticks. Between 30 and 60 fps that is a mix of 1, 2 and 3 ticks (hand test
 * 2026-11-04: 31.3 fps -> 1.92 ticks/frame, 37.5 fps -> 1.60) while the display shows every frame for a whole number of
 * vblanks. A car that moves 2 units per tick therefore moves 4, 4, 6, 2, 4 ... units between consecutive flips (pulldown judder).
 *
 * Fix (exact: no interpolation, no changed tick, no changed game speed beyond the display's own 59.94 Hz): present every frame a
 * whole number n of vblanks after the previous one AND run exactly n ticks for it. The display shows each frame for n vblanks
 * while the game advanced n ticks: constant on-screen speed. n follows the load slowly (hysteresis), so the cadence stays
 * constant for seconds (30 fps = 2:2:2, 20 fps = 3:3:3, 60 fps = 1:1:1) instead of changing every frame.
 *
 * Policy (pure C, no platform calls: the Vita feeds it from the display-queue callback, the host test from a simulated pipeline):
 *   - the frame's ticks and its minimum flip spacing are both pace.n (set at the frame's first tick);
 *   - after the flip: late = spacing > n. 8 late frames among the last 16 -> n + 1 (the machine cannot keep n).
 *   - ease: a frame "fits n-1" when its latency from first tick to GPU done, minus one tick's cost, is <= (n-1) vblanks - guard.
 *     75 % of a 120-frame window fitting (once, or twice after a step up, ...) -> n - 1.
 *   - a spacing > 6 n (loading, pause) resets the counters and never raises n.
 * Stats are kept in vblank units: judder j = ticks - spacing per frame (0 = perfect). */
#ifndef SA2V_PACE_H
#define SA2V_PACE_H
#include <stdint.h>

#define PACE_N_MAX 6
#define PACE_EASE_FRAMES 120   /* frames per ease window */
#define PACE_EASE_PCT 75       /* % of a window's frames that must fit n - 1 */
#define PACE_LATE_WINDOW 16u
#define PACE_LATE_NEED 8
#define PACE_GUARD_US 1500.0

typedef struct {
    volatile int n;              /* ticks per frame AND vblanks per frame, read by the game thread at each frame start */
    int nmax;                    /* highest n (run.cfg frame_pace=N) */
    int nmin;                    /* lowest n the ease step may reach (0 or 1 = 60 fps allowed; 2 = the Auto 30 lock never eases below 2) */
    double vb_us;                /* vblank period in us (16683.3 on the Vita) */
    float tick_us;               /* EMA of one logic tick's cost (fed by the game thread; float: single-copy atomic on ARM) */
    uint32_t late_bits;          /* last frames: 1 = late */
    uint32_t win, fit;           /* ease window: frames seen / frames that would fit n-1 */
    uint32_t easy;               /* consecutive windows that passed */
    uint32_t ease_need;          /* windows needed to step down; doubles after each step up (anti-flap), max 8 */
    uint32_t frames, late, ups, downs, resets;
    uint32_t jhist[7];           /* |ticks - spacing| = 0, 1, 2, 3, 4, 5, 6+ */
    uint32_t n_hist[PACE_N_MAX + 1];
    volatile int32_t jsum;       /* sum of (ticks - spacing) over normal frames: game time minus display time, vblanks (drift) */
} sa2v_pace;

static inline void pace_init(sa2v_pace *p, double vb_us, int n0) {
    *p = (sa2v_pace){0}; p->vb_us = vb_us > 1000.0 ? vb_us : 16683.3; p->n = n0 < 1 ? 1 : n0 > PACE_N_MAX ? PACE_N_MAX : n0; p->tick_us = 8000.0f; p->ease_need = 1; p->nmax = PACE_N_MAX;
}
static inline int pace_popcnt(uint32_t v) { int c = 0; while (v) { c += (int)(v & 1u); v >>= 1; } return c; }

/* The game thread, at each frame's first tick: n = this frame's minimum flip spacing in vblanks (pace_frame_n) and its tick
 * count (pace_frame_ticks): n, plus one catch-up tick while the game is a whole vblank behind the display (jsum <= -1, left by
 * a late frame: it ran n ticks but was shown for n + 1 vblanks), so the game keeps pace with the display and loses no time. */
static inline int pace_frame_n(sa2v_pace *p) { return p->n; }
static inline int pace_frame_ticks(sa2v_pace *p) { return p->n + (p->jsum <= -1 ? 1 : 0); }

/* One tick's measured cost (us), smoothed. */
static inline void pace_tick_cost(sa2v_pace *p, double us) { if (us > 500.0 && us < 60000.0) p->tick_us += (float)((us - p->tick_us) * 0.05); }

/* After a frame flipped (display-queue thread). n_used = ticks and requested spacing of that frame, spacing = vblanks since the
 * previous flip, latency_us = first tick of the frame -> GPU done; ticks = the ticks it ran, n_used = the spacing it asked for. */
static inline void pace_flipped(sa2v_pace *p, int ticks, int n_used, uint32_t spacing, double latency_us) {
    p->frames++; p->n_hist[n_used < 0 ? 0 : n_used > PACE_N_MAX ? PACE_N_MAX : n_used]++;
    const int j = ticks - (int)spacing; const uint32_t aj = (uint32_t)(j < 0 ? -j : j);
    p->jhist[aj > 6 ? 6 : aj]++;
    if (spacing > 6u * (uint32_t)n_used) { p->late_bits = 0; p->win = p->fit = p->easy = 0; p->resets++; return; }   /* loading / pause: not a load signal */
    p->jsum += j;                                 /* (loading / pause frames above are not part of the drift) */
    const int late = spacing > (uint32_t)n_used;
    if (late) p->late++;
    p->late_bits = ((p->late_bits << 1) | (uint32_t)late) & ((1u << PACE_LATE_WINDOW) - 1u);
    const int n = p->n;
    if (pace_popcnt(p->late_bits) >= PACE_LATE_NEED && n < p->nmax) {   /* the machine cannot keep n */
        p->n = n + 1; p->late_bits = 0; p->win = p->fit = p->easy = 0; p->ups++;
        if ((p->ease_need *= 2u) > 8u) p->ease_need = 8u; return;
    }
    if (n > (p->nmin > 1 ? p->nmin : 1)) {        /* would this frame have fit n - 1 (one tick fewer, one vblank earlier)? */
        p->win++; if (latency_us - p->tick_us <= (double)(n - 1) * p->vb_us - PACE_GUARD_US) p->fit++;
        if (p->win >= PACE_EASE_FRAMES) {
            if (p->fit * 100u >= p->win * PACE_EASE_PCT) { if (++p->easy >= p->ease_need) { p->n = n - 1; p->easy = 0; p->late_bits = 0; p->downs++; } }
            else p->easy = 0;
            p->win = p->fit = 0;
        }
    }
}

/* Mailboxes between the threads (weak definitions: every user includes this header, the strong/first one wins at link time).
 * game thread (sa2v_frameskip.c, frame start) -> game thread (w_present queues the frame) -> GXM worker (before be_present)
 * -> display-queue callback (hold + flip accounting). n = 0: not a paced frame (menus, loading, cutscenes). */
#define PACE_WEAK __attribute__((weak))
PACE_WEAK volatile uint32_t sa2v_pace_mail_n, sa2v_pace_mail_ticks, sa2v_pace_mail_start;   /* hold vblanks (0 = no hold), ticks, first-tick time (us, low 32 bits) */
PACE_WEAK volatile uint32_t sa2v_pace_cur_n, sa2v_pace_cur_ticks, sa2v_pace_cur_start;       /* the Present the worker is executing */
PACE_WEAK sa2v_pace sa2v_pace_st;                                                           /* policy state + judder statistics */
PACE_WEAK volatile int sa2v_pace_on;                                                        /* 0 = statistics only, 1 = the tick/hold policy is live */
#endif
