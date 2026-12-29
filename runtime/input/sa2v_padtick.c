/* sa2v_padtick.c: see sa2v_padtick.h (pure logic, host-tested by runtime/tests/test_padtick.c) */
#include "sa2v_padtick.h"
#include <string.h>

sa2v_padtick sa2v_padtick_g;
int sa2v_pad_per_tick;   /* run.cfg pad_per_tick=1 (poc/sa2v-vita main.c, only when native/sa2v_frameskip.c wraps 0x77E780) */

void sa2v_padtick_reset(sa2v_padtick *pt) { memset(pt, 0, sizeof *pt); }

void sa2v_padtick_fold(sa2v_pad *a, const sa2v_pad *b) {
    a->buttons |= b->buttons;
    if (b->lt > a->lt) a->lt = b->lt;
    if (b->rt > a->rt) a->rt = b->rt;
    a->lx = b->lx; a->ly = b->ly; a->rx = b->rx; a->ry = b->ry;
    a->connected = b->connected;
    a->quit |= b->quit;
}

void sa2v_padtick_push(sa2v_padtick *pt, const sa2v_pad *s) {
    pt->pushed++;
    if (pt->n == SA2V_PADTICK_Q) {               /* full: fold the two oldest (keeps every press) */
        sa2v_pad t = pt->q[pt->head];
        pt->head = (pt->head + 1u) % SA2V_PADTICK_Q; pt->n--;
        sa2v_padtick_fold(&t, &pt->q[pt->head]);   /* oldest + next: buttons OR-ed, sticks from the next */
        pt->q[pt->head] = t;
        pt->overflow++; pt->merged++;
    }
    pt->q[(pt->head + pt->n) % SA2V_PADTICK_Q] = *s; pt->n++;
}

int sa2v_padtick_deliver(sa2v_padtick *pt, unsigned left, sa2v_pad *out) {
    pt->deliveries++;
    if (pt->n > pt->maxq) pt->maxq = pt->n;
    if (!pt->n) {
        pt->stale++;
        if (pt->have_cur) *out = pt->cur; else memset(out, 0, sizeof *out);
        return 0;
    }
    unsigned take = pt->n > left + 1u ? pt->n - left : 1u;
    sa2v_pad s = pt->q[pt->head];
    pt->head = (pt->head + 1u) % SA2V_PADTICK_Q; pt->n--;
    for (unsigned i = 1; i < take; i++) {
        sa2v_padtick_fold(&s, &pt->q[pt->head]);
        pt->head = (pt->head + 1u) % SA2V_PADTICK_Q; pt->n--;
        pt->merged++;
    }
    pt->cur = s; pt->have_cur = 1; pt->fresh++;
    *out = s;
    return 1;
}

int sa2v_padtick_answer(const sa2v_padtick *pt, sa2v_pad *out) {
    if (!pt->have_cur) return 0;
    *out = pt->cur;
    return 1;
}
