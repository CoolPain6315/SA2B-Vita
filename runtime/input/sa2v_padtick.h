/* sa2v_padtick: one pad sample per game logic tick (run.cfg pad_per_tick=1, docs/FIDELITY_TICK.md section 4).
 *
 * The PC game polls the pad (0x77E780) once per logic tick. With frameskip the port runs N = 1..5 ticks per drawn
 * frame; without this module the pad is read once per drawn frame (sceCtrlPeekBufferPositive, current state only), so
 * a tap shorter than one drawn frame is lost and presses are quantised to the frame's first tick.
 *
 * This module is the pure (host-tested) part: a FIFO of the Vita's buffered 60 Hz samples (platform/sa2v_pad_vita.c
 * pushes them, deduplicated by timestamp) and the rule that hands one sample to each game pad poll:
 *   deliver(left): `left` = game polls still expected in this drawn frame after this one (0 = the last one).
 *     queue empty            -> repeat the last delivered sample (no new edges: a "stale" delivery)
 *     queue n <= left + 1    -> the oldest sample alone
 *     queue n >  left + 1    -> the oldest n - left samples folded into one: buttons OR-ed, triggers max, sticks and
 *                               `connected` from the newest of them, so a press+release inside the group reaches the
 *                               game as one pressed tick (never lost) and the queue never holds more than `left`.
 *   The game itself computes edges (now ^ before) per poll, so a held button gives exactly one press edge and a tap
 *   exactly one press + one release. Known limit: release-and-re-press of the same button inside ONE folded group (both
 *   within the surplus of one tick) folds to "held"; only happens when samples outnumber ticks.
 * Not thread-safe: push and deliver run on the game thread (inside the 0x77E780 wrapper). Counters are cumulative;
 * readers on other threads (log lines) may see them one poll stale. */
#ifndef SA2V_PADTICK_H
#define SA2V_PADTICK_H
#include <stdint.h>
#include "sa2v_input.h"

#define SA2V_PADTICK_Q 32u

typedef struct {
    sa2v_pad q[SA2V_PADTICK_Q]; unsigned head, n;
    sa2v_pad cur; int have_cur;
    /* cumulative counters */
    uint32_t pushed;      /* hardware samples queued */
    uint32_t overflow;    /* pushes into a full queue (the two oldest folded: no tap lost, only timing) */
    uint32_t deliveries;  /* game polls answered */
    uint32_t fresh;       /* polls that got at least one new sample */
    uint32_t stale;       /* polls with no new sample (last one repeated) */
    uint32_t merged;      /* samples folded into another one (surplus over ticks) */
    uint32_t maxq;        /* largest queue seen at a delivery */
} sa2v_padtick;

void sa2v_padtick_reset(sa2v_padtick *pt);
void sa2v_padtick_push(sa2v_padtick *pt, const sa2v_pad *s);
/* answer one game poll (see above); returns 1 when the sample is fresh. *out = the delivered sample (all zero with
 * connected = 0 before the first sample ever). */
int  sa2v_padtick_deliver(sa2v_padtick *pt, unsigned left, sa2v_pad *out);
/* the sample delivered for the current poll: 0 before the first delivery (caller reads the pad directly then) */
int  sa2v_padtick_answer(const sa2v_padtick *pt, sa2v_pad *out);
/* fold b (newer) into a */
void sa2v_padtick_fold(sa2v_pad *a, const sa2v_pad *b);

/* Vita glue (platform/sa2v_pad_vita.c; frameskip wrapper of 0x77E780 in native/sa2v_frameskip.c) */
extern sa2v_padtick sa2v_padtick_g;        /* the instance the game uses */
extern const int sa2v_padtick_available;   /* 1 when native/sa2v_frameskip.c wraps 0x77E780 (SA2V_HAVE_FSK_77E780) */
extern int sa2v_pad_per_tick;              /* run.cfg pad_per_tick=0|1 (set by the app before the game starts) */
extern uint32_t sa2v_padtick_hw_reads;     /* platform buffer reads (one per game poll) */
extern uint32_t sa2v_padtick_hw_gaps;      /* reads whose whole window was new (older samples may have been missed) */
void sa2v_pad_platform_drain(sa2v_padtick *pt);   /* queue the buffered samples newer than the last one seen */

#endif
