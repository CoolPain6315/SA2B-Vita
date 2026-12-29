/* One shared emblem cue (SA2V_SHOP_GAME_SND_EMBLEM 0x8006) for EVERY notification (Jast 2026-11-13): main-menu toasts, the summary
 * toast, the Super modal, the in-stage / Chao World pop-ups (message window), the Chao results popup and the mission reward popup.
 * Pure part (debounce): once per notification as it APPEARS, never two within SA2V_NOTIFYSND_DEBOUNCE frames. */
#ifndef SA2V_NOTIFYSND_H
#define SA2V_NOTIFYSND_H
#include <stdint.h>

#define SA2V_NOTIFYSND_DEBOUNCE 20

typedef struct { unsigned frame; unsigned last; int have; unsigned prev_last; int prev_have; } sa2v_notifysnd;
void sa2v_notifysnd_init(sa2v_notifysnd *s);
void sa2v_notifysnd_tick(sa2v_notifysnd *s);           /* once per frame */
int  sa2v_notifysnd_due(sa2v_notifysnd *s);            /* 1 = play now (and records it), 0 = debounced */
void sa2v_notifysnd_cancel(sa2v_notifysnd *s);        /* the last due() was not played (refused): forget it, so a retry is not debounced */

/* game side */
void sa2v_notify_sound_tick(void);                     /* once per frame (sa2v_shopnotify_frame) */
/* Plays the emblem cue. Returns the queue slot (>= 0), -1 refused, -3 debounced (not played). Works in the frontend and in a
 * (paused) stage; logs every call ("NOTIFY sound 0x8006 (...) -> slot N") through the direct MODS logger. A refusal does not count for the debounce. */
int sa2v_notify_sound(void *state, uint8_t *g);
#endif
