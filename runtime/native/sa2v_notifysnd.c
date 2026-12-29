#include <stdio.h>
#include <string.h>
#include "sa2v_notifysnd.h"

void sa2v_notifysnd_init(sa2v_notifysnd *s) { memset(s, 0, sizeof *s); }
void sa2v_notifysnd_tick(sa2v_notifysnd *s) { s->frame++; }
int sa2v_notifysnd_due(sa2v_notifysnd *s) {
    if (s->have && s->frame - s->last < SA2V_NOTIFYSND_DEBOUNCE) return 0;
    s->prev_have = s->have; s->prev_last = s->last;
    s->have = 1; s->last = s->frame;
    return 1;
}
void sa2v_notifysnd_cancel(sa2v_notifysnd *s) { s->have = s->prev_have; s->last = s->prev_last; }

#ifndef SA2V_NOTIFYSND_PURE_ONLY
#include "sa2v_guestcall.h"
#include "sa2v_menu.h"
static sa2v_notifysnd ns;
void sa2v_notify_sound_tick(void) { sa2v_notifysnd_tick(&ns); }
extern void (*sa2v_chaoprize_log)(const char *line) __attribute__((weak));
int sa2v_notify_sound(void *state, uint8_t *g) {
    if (!sa2v_notifysnd_due(&ns)) return -3;
    const int stage = gc_rd32(g + 0x0174B040u) != 14u;      /* GameMode 14 = the frontend bank; anything else = a stage / Chao World */
    const int rc = sa2v_menu_sound_rc(state, 0x8006);
    if (rc < 0) sa2v_notifysnd_cancel(&ns);                 /* not played: a retry on the next frames must not be debounced */
    char m[120];
    snprintf(m, sizeof m, "NOTIFY sound 0x8006 (%s, frame %u) -> slot %d%s", stage ? "stage" : "frontend", ns.frame, rc,
             rc < 0 ? " (refused: cue not in the loaded bank or no free slot)" : "");
    if (&sa2v_chaoprize_log && sa2v_chaoprize_log) sa2v_chaoprize_log(m);
    return rc;
}
#endif
