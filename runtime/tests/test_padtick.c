/* test_padtick: sample distribution of input/sa2v_padtick.c (run.cfg pad_per_tick=1, docs/FIDELITY_TICK.md).
 * A model of the game's pad update (0x77E780: pressed = (now ^ before) & now per poll) is fed by the module the way
 * native/sa2v_frameskip.c does it: per drawn frame K new hardware samples (60 Hz), one frame poll with the predicted
 * tick count, then one poll before each tick 2..N with the real N. */
#include "sa2v_padtick.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { uint16_t prev; uint32_t press[16], release[16], held_ticks[16], ticks; uint16_t log[4096]; } game;
static void game_poll(game *g, const sa2v_pad *p) {   /* one 0x77E780 + one tick reading it */
    const uint16_t now = p->buttons, pr = (uint16_t)((now ^ g->prev) & now), rl = (uint16_t)((now ^ g->prev) & g->prev);
    for (int b = 0; b < 16; b++) {
        if (pr >> b & 1) g->press[b]++;
        if (rl >> b & 1) g->release[b]++;
        if (now >> b & 1) g->held_ticks[b]++;
    }
    if (g->ticks < 4096) g->log[g->ticks] = now;
    g->ticks++; g->prev = now;
}
static sa2v_pad smp(uint16_t b) { sa2v_pad p; memset(&p, 0, sizeof p); p.connected = 1; p.buttons = b; return p; }

/* one drawn frame: push k samples (from *src), frame poll predicted pred ticks, then n ticks */
static void frame(sa2v_padtick *pt, game *g, const uint16_t **src, unsigned k, unsigned pred, unsigned n) {
    for (unsigned i = 0; i < k; i++) { sa2v_pad s = smp(*(*src)++); sa2v_padtick_push(pt, &s); }
    sa2v_pad o;
    sa2v_padtick_deliver(pt, pred - 1, &o); game_poll(g, &o);
    for (unsigned t = 1; t < n; t++) { sa2v_padtick_deliver(pt, n - 1 - t, &o); game_poll(g, &o); }
}
static unsigned hw_presses(const uint16_t *s, unsigned n, int bit) {
    unsigned c = 0, prev = 0; for (unsigned i = 0; i < n; i++) { const unsigned v = s[i] >> bit & 1; c += v && !prev; prev = v; } return c;
}

int main(void) {
    const uint16_t A = XB_A; sa2v_padtick pt; game g;
    /* 0. boot/menu phase: before the first game pad poll (device enumeration) there is no delivered sample, so the
     * platform read must fall back to the direct read (answer 0), never "not connected" (Vita bug 2026-10-29); after
     * one delivery every read answers it, connected. Menus (prediction 1) fold everything: no latency builds up. */
    {
        sa2v_padtick_reset(&pt); sa2v_pad o;
        CHECK(sa2v_padtick_answer(&pt, &o) == 0, "boot: answer before any delivery");
        sa2v_pad s0 = smp(0); sa2v_padtick_push(&pt, &s0); sa2v_padtick_deliver(&pt, 0, &o);
        CHECK(sa2v_padtick_answer(&pt, &o) == 1 && o.connected, "boot: answer after delivery not connected");
        uint16_t in[60]; for (int i = 0; i < 60; i++) in[i] = (i % 10 == 3) ? XB_START : 0; const uint16_t *src = in;
        memset(&g, 0, sizeof g);
        for (int f = 0; f < 20; f++) frame(&pt, &g, &src, 3, 1, 1);   /* 20 menu frames at 20 fps */
        CHECK(g.press[4] == 6 && pt.n == 0 && sa2v_padtick_answer(&pt, &o) && o.connected, "menu: %u START presses (want 6) queue %u", g.press[4], pt.n);
    }
    /* 1. a one-sample tap at every position of a 5-sample frame, N = 5, 2, 1: exactly one tick, one press, one release */
    const unsigned ns[3] = {5, 2, 1};
    for (int ni = 0; ni < 3; ni++) for (unsigned pos = 0; pos < 5; pos++) {
        uint16_t in[15] = {0}; in[5 + pos] = A; const uint16_t *src = in;
        sa2v_padtick_reset(&pt); memset(&g, 0, sizeof g);
        for (int f = 0; f < 3; f++) frame(&pt, &g, &src, 5, ns[ni], ns[ni]);
        CHECK(g.held_ticks[12] == 1, "tap N=%u pos %u: held in %u ticks (want 1)", ns[ni], pos, g.held_ticks[12]);
        CHECK(g.press[12] == 1 && g.release[12] == 1, "tap N=%u pos %u: %u presses %u releases", ns[ni], pos, g.press[12], g.release[12]);
        CHECK(pt.n == 0, "tap N=%u: queue %u left over", ns[ni], pt.n);
        if (ns[ni] == 5) CHECK(g.log[5 + pos] == A, "tap N=5 pos %u: not on its own tick", pos);   /* exact tick timing */
    }
    /* 2. a held button over 4 frames of 5 ticks: held every tick from its first sample, one press, no repeats */
    {
        uint16_t in[20]; for (int i = 0; i < 20; i++) in[i] = i >= 3 ? A : 0; const uint16_t *src = in;
        sa2v_padtick_reset(&pt); memset(&g, 0, sizeof g);
        for (int f = 0; f < 4; f++) frame(&pt, &g, &src, 5, 5, 5);
        CHECK(g.press[12] == 1 && g.release[12] == 0 && g.held_ticks[12] == 17, "held: %u presses %u releases %u ticks", g.press[12], g.release[12], g.held_ticks[12]);
    }
    /* 3. fewer samples than ticks (K=1, N=5: hardware buffer gives one sample per frame): no double edges */
    {
        uint16_t in[6] = {0, A, A, 0, A, 0}; const uint16_t *src = in;
        sa2v_padtick_reset(&pt); memset(&g, 0, sizeof g);
        for (int f = 0; f < 6; f++) frame(&pt, &g, &src, 1, 1, 5);
        CHECK(g.press[12] == 2 && g.release[12] == 2, "K<N: %u presses %u releases (want 2/2)", g.press[12], g.release[12]);
        CHECK(pt.stale == 24, "K<N: %u stale polls (want 24)", pt.stale);
    }
    /* 4. two taps in one 5-sample frame: N=5 -> two presses; N=1 -> folded into one (documented limit) */
    {
        uint16_t in[6] = {A, 0, A, 0, 0, 0}; const uint16_t *src = in;
        sa2v_padtick_reset(&pt); memset(&g, 0, sizeof g); frame(&pt, &g, &src, 5, 5, 5); frame(&pt, &g, &src, 1, 1, 1);
        CHECK(g.press[12] == 2, "two taps N=5: %u presses", g.press[12]);
        src = in; sa2v_padtick_reset(&pt); memset(&g, 0, sizeof g); frame(&pt, &g, &src, 5, 1, 1); frame(&pt, &g, &src, 1, 1, 1);
        CHECK(g.press[12] == 1 && g.release[12] == 1, "two taps N=1: %u presses (folded: want 1)", g.press[12]);
    }
    /* 5. misprediction (predicted 5, ran 1): nothing lost, the surplus waits one frame, then the queue drains */
    {
        uint16_t in[11] = {0, 0, A, 0, 0, 0, 0, 0, 0, 0, 0}; const uint16_t *src = in;
        sa2v_padtick_reset(&pt); memset(&g, 0, sizeof g);
        frame(&pt, &g, &src, 5, 5, 1); const unsigned carried = pt.n;
        frame(&pt, &g, &src, 5, 1, 1); frame(&pt, &g, &src, 1, 1, 1);
        CHECK(carried == 4 && pt.n == 0 && g.press[12] == 1 && g.release[12] == 1, "mispredict: carried %u left %u presses %u", carried, pt.n, g.press[12]);
    }
    /* 6. stick: the newest sample of a folded group wins */
    {
        sa2v_padtick_reset(&pt); sa2v_pad a = smp(0), b = smp(0), o; a.lx = 100; b.lx = -200;
        sa2v_padtick_push(&pt, &a); sa2v_padtick_push(&pt, &b); sa2v_padtick_deliver(&pt, 0, &o);
        CHECK(o.lx == -200 && pt.merged == 1, "stick fold: lx %d", o.lx);
    }
    /* 7. queue overflow (no polls for 40 samples): every tap survives as a press */
    {
        uint16_t in[40]; for (int i = 0; i < 40; i++) in[i] = (i % 4 == 1) ? A : 0; const uint16_t *src = in;
        sa2v_padtick_reset(&pt); memset(&g, 0, sizeof g);
        frame(&pt, &g, &src, 40, 40, 40); frame(&pt, &g, &src, 0, 1, 1);
        CHECK(pt.overflow == 8 && g.press[12] >= 1 && g.press[12] <= 10, "overflow: %u overflows %u presses", pt.overflow, g.press[12]);
    }
    /* 8. fuzz: random streams, random K/N/prediction. Invariants: game presses <= hardware presses; a stream with a
     * press gives >= 1 press; when K == N == prediction every frame, game presses == hardware presses exactly and every
     * sample reaches its own tick; the queue never exceeds the cap */
    srand(12345);
    for (int it = 0; it < 2000; it++) {
        static uint16_t in[600]; unsigned total = 0; const int exact = it % 2;
        unsigned ks[100], nsv[100], pr[100], nf = 0;
        while (nf < 100) {
            unsigned n = 1u + (unsigned)rand() % 5u, k = exact ? n : (unsigned)rand() % 7u, p = exact ? n : 1u + (unsigned)rand() % 5u;
            if (total + k > 590) break;
            ks[nf] = k; nsv[nf] = n; pr[nf] = p; nf++; total += k;
        }
        for (unsigned i = 0; i < total; i++) in[i] = (uint16_t)((rand() % 3 == 0 ? A : 0) | (rand() % 5 == 0 ? XB_B : 0));
        in[total] = 0; const uint16_t *src = in;
        sa2v_padtick_reset(&pt); memset(&g, 0, sizeof g);
        for (unsigned f = 0; f < nf; f++) frame(&pt, &g, &src, ks[f], pr[f], nsv[f]);
        frame(&pt, &g, &src, 1, 1, 1);           /* flush (pushes the trailing neutral sample) */
        frame(&pt, &g, &src, 0, 1, 1);
        for (int bit = 12; bit <= 13; bit++) {
            const unsigned hw = hw_presses(in, total + 1, bit);
            CHECK(g.press[bit] <= hw && (hw == 0 || g.press[bit] >= 1), "fuzz %d bit %d: game %u hw %u", it, bit, g.press[bit], hw);
            if (exact) CHECK(g.press[bit] == hw, "fuzz exact %d bit %d: game %u hw %u", it, bit, g.press[bit], hw);
        }
        if (exact) CHECK(pt.merged == 0 && pt.stale == 1 && !memcmp(g.log, in, total * sizeof in[0]), "fuzz exact %d: merged %u stale %u or tick log differs", it, pt.merged, pt.stale);
        CHECK(pt.maxq <= SA2V_PADTICK_Q, "fuzz %d: maxq %u", it, pt.maxq);
    }
    /* contrast: the old path (one current-state read per drawn frame) on test 1's tap at pos 2, N = 5 */
    {
        uint16_t in[15] = {0}; in[7] = A; unsigned seen = 0;
        for (int f = 0; f < 3; f++) seen += (in[f * 5 + 4] & A) != 0;   /* Peek = the newest sample of each frame */
        printf("old path (Peek once per frame): tap seen in %u frames (lost)\n", seen);
    }
    printf(fails ? "test_padtick: %d FAILED\n" : "test_padtick: all passed\n", fails);
    return fails != 0;
}
