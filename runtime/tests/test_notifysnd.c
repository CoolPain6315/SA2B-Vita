#include <stdio.h>
#include "sa2v_notifysnd.h"
static int fails;
#define CK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main(void) {
    sa2v_notifysnd s; sa2v_notifysnd_init(&s);
    CK(sa2v_notifysnd_due(&s) == 1);                       /* first ever, frame 0 */
    CK(sa2v_notifysnd_due(&s) == 0);                       /* same frame: never twice */
    for (int i = 0; i < SA2V_NOTIFYSND_DEBOUNCE - 1; i++) { sa2v_notifysnd_tick(&s); CK(sa2v_notifysnd_due(&s) == 0); }
    sa2v_notifysnd_tick(&s);
    CK(sa2v_notifysnd_due(&s) == 1);                       /* exactly DEBOUNCE frames later: next notification */
    CK(sa2v_notifysnd_due(&s) == 0);
    int n = 0;                                             /* 5 notifications stacked 30 frames apart: 5 cues */
    for (int k = 0; k < 5; k++) { for (int i = 0; i < 30; i++) sa2v_notifysnd_tick(&s); n += sa2v_notifysnd_due(&s); }
    CK(n == 5);
    n = 0;                                                 /* a burst of 4 in one frame (queue + modal + summary): one cue */
    for (int i = 0; i < 30; i++) sa2v_notifysnd_tick(&s);
    for (int k = 0; k < 4; k++) n += sa2v_notifysnd_due(&s);
    CK(n == 1);
    s.frame = 0xFFFFFFF0u; s.last = 0xFFFFFFF0u; s.have = 1; for (int i = 0; i < 40; i++) sa2v_notifysnd_tick(&s);   /* wrap */
    CK(sa2v_notifysnd_due(&s) == 1);
    /* rel58: a refused cue (rc -1: bank not ready / no free slot) is cancelled, so the retry on the next frame plays; a played one still debounces */
    sa2v_notifysnd_init(&s);
    CK(sa2v_notifysnd_due(&s) == 1); sa2v_notifysnd_cancel(&s);
    sa2v_notifysnd_tick(&s); CK(sa2v_notifysnd_due(&s) == 1);          /* retry 1 frame later: not debounced */
    sa2v_notifysnd_tick(&s); CK(sa2v_notifysnd_due(&s) == 0);          /* that one played: the next within 20 frames is */
    for (int i = 0; i < 40; i++) sa2v_notifysnd_tick(&s);
    CK(sa2v_notifysnd_due(&s) == 1); sa2v_notifysnd_cancel(&s); CK(sa2v_notifysnd_due(&s) == 1);   /* cancel restores the earlier record */
    puts(fails ? "FAILED" : "test_notifysnd: OK");
    return fails != 0;
}
