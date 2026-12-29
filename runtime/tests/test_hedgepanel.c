/* test_hedgepanel.c: decision logic of Modern Grinding + No Low Enemy Bounces (native/sa2v_hedgepanel.c), on a fake
 * guest memory image, plus frame-loop models of the game code the wrappers sit in (addresses in sa2v_hedgepanel.c).
 * make -C runtime test-hedgepanel */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_hedgepanel.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

#define DATA1 0x01D00000u
#define CO2   0x01DE0000u
#define HELD  0x01DEFBF0u
#define MCO2  0x01DE9600u
static uint8_t *g;
static uint16_t r16(uint32_t a) { return (uint16_t)(g[a] | g[a + 1] << 8); }
static void w16(uint32_t a, uint16_t v) { g[a] = (uint8_t)v; g[a + 1] = (uint8_t)(v >> 8); }
static void w32(uint32_t a, uint32_t v) { for (int i = 0; i < 4; i++) g[a + (uint32_t)i] = (uint8_t)(v >> 8 * i); }

static void grind_setup(int pnum, int action, int cur, int next, int held, uint16_t timer) {
    memset(g + DATA1, 0, 0x40); memset(g + CO2, 0, 0x400); memset(g + HELD, 0, 4);
    g[DATA1] = (uint8_t)action; g[CO2] = (uint8_t)pnum;
    w16(CO2 + 0x178, (uint16_t)cur); w16(CO2 + 0x176, (uint16_t)next); w16(CO2 + 0x360, timer);
    g[HELD + (uint32_t)pnum] = (uint8_t)held;
}

/* model of one grinding frame (action 0x47) with the lean past the balance threshold every frame (a long sharp curve):
 * RunsActions 0x71A704 (timer > 0x78 -> fall off, action 0x0A), grind physics 0x725F30 (hang entry 0x726B92/0x726BB5 /
 * hang continues 0x726C89: timer += 1), then the wrapper, then the animation system (current = requested).
 * Returns the frame it fell off, or 0; *hung = frames spent in 0x70/0x71. */
static int grind_model(int opt, int frames, int held, int *hung) {
    grind_setup(0, 0x47, 0x68, 0x68, held, 0);
    *hung = 0;
    for (int f = 1; f <= frames; f++) {
        if (g[DATA1] == 0x47 && r16(CO2 + 0x360) > 0x78) { g[DATA1] = 0x0A; return f; }
        const int cur = r16(CO2 + 0x178);
        const uint16_t next0 = r16(CO2 + 0x176);
        if (held && (cur == 0x68 || cur == 0x69 || cur == 0x6C || cur == 0x6D)) w16(CO2 + 0x176, (uint16_t)(cur + 2));
        if (cur == 0x70 || cur == 0x71) { (*hung)++; w16(CO2 + 0x360, (uint16_t)(r16(CO2 + 0x360) + 1)); }
        else { w16(CO2 + 0x176, (cur & 1) ? 0x71 : 0x70); w16(CO2 + 0x360, (uint16_t)(r16(CO2 + 0x360) + 1)); }
        sa2v_hp_grind_after(g, DATA1, CO2, CO2, next0, opt);
        w16(CO2 + 0x178, r16(CO2 + 0x176));
    }
    return 0;
}

/* model of the jump-hold boost after a bounce: 0x45AC50 (held: timer++ ; boost while the old value < jump2_timer) */
static int boost_frames(int frames, int held, int jump2) {
    int n = 0;
    for (int f = 0; f < frames; f++) {
        if (!held) continue;
        const int t = (int16_t)r16(CO2 + 0x12);
        w16(CO2 + 0x12, (uint16_t)(t + 1));
        if (t < jump2) n++;
    }
    return n;
}

int main(void) {
    g = calloc(1, 0x01E00000u);
    if (!g) return 2;

    /* ---- Modern Grinding: pure decision ---- */
    CHECK(sa2v_hp_grind_next(0, 0x47, 0x68, 0x68, 0x70, 0) == -1);          /* option off */
    CHECK(sa2v_hp_grind_next(1, 0x0A, 0x68, 0x68, 0x70, 0) == -1);          /* not grinding (events use 0x70 too) */
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x68, 0x68, 0x69, 0) == -1);          /* no balance loss: untouched */
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x68, 0x68, 0x70, 0) == 0x68);        /* balance loss blocked, stance kept */
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x69, 0x69, 0x71, 0) == 0x69);
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x6D, 0x6D, 0x71, 0) == 0x6D);
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x68, 0x68, 0x70, 1) == 0x6A);        /* crouch request of the same frame kept */
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x6C, 0x6C, 0x70, 1) == 0x6E);
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x6B, 0x6B, 0x71, 0) == 0x69);        /* stand-up request kept */
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x6F, 0x6F, 0x71, 1) == 0x6F);        /* crouched, still held */
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x6C, 0x70, 0x70, 0) == 0x6C);        /* stale hang request -> current stance */
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x70, 0x70, 0x70, 0) == 0x68);        /* already hanging: recover like 0x726C13 */
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x71, 0x71, 0x71, 1) == 0x6B);
    CHECK(sa2v_hp_grind_next(1, 0x47, 0x70, 0x70, 0x68, 0) == -1);          /* the game recovered by itself */

    /* ---- Modern Grinding: guest memory ---- */
    grind_setup(1, 0x47, 0x69, 0x71, 0, 37);                                /* next_after 0x71, timer 37 */
    CHECK(sa2v_hp_grind_after(g, DATA1, CO2, CO2, 0x69, 1) == 1 && r16(CO2 + 0x176) == 0x69 && r16(CO2 + 0x360) == 0);
    grind_setup(1, 0x47, 0x69, 0x71, 0, 37);
    CHECK(sa2v_hp_grind_after(g, DATA1, CO2, CO2, 0x69, 0) == 0 && r16(CO2 + 0x176) == 0x71 && r16(CO2 + 0x360) == 37);
    grind_setup(2, 0x47, 0x68, 0x70, 1, 5);                                 /* player 2 holding B: crouch */
    CHECK(sa2v_hp_grind_after(g, DATA1, CO2, CO2, 0x68, 1) == 1 && r16(CO2 + 0x176) == 0x6A);
    grind_setup(0, 0x47, 0x68, 0x69, 0, 0);
    CHECK(sa2v_hp_grind_after(g, DATA1, CO2, CO2, 0x68, 1) == 0 && r16(CO2 + 0x176) == 0x69);
    grind_setup(7, 0x47, 0x68, 0x70, 0, 5);                                 /* bad player number: nothing touched */
    CHECK(sa2v_hp_grind_after(g, DATA1, CO2, CO2, 0x68, 1) == 0 && r16(CO2 + 0x176) == 0x70);
    CHECK(sa2v_hp_grind_after(g, 0, CO2, CO2, 0x68, 1) == 0);

    /* ---- Modern Grinding: frame model of a long curve ---- */
    int hung;
    const int fell_vanilla = grind_model(0, 600, 0, &hung);
    CHECK(fell_vanilla == 0x78 + 2 && hung == 0x78);                          /* vanilla: hangs, then falls off */
    CHECK(grind_model(1, 600, 0, &hung) == 0 && hung == 0);                  /* option: never hangs or falls */
    CHECK(r16(CO2 + 0x178) == 0x68 && r16(CO2 + 0x360) == 0);
    CHECK(grind_model(1, 600, 1, &hung) == 0 && hung == 0 && r16(CO2 + 0x178) == 0x6A);   /* crouching still works */

    /* ---- No Low Enemy Bounces ---- */
    const uint32_t RET = 0x0071C569u;
    CHECK(sa2v_hp_bounce_decide(1, RET, 0, CO2, CO2) == 1);
    CHECK(sa2v_hp_bounce_decide(0, RET, 0, CO2, CO2) == 0);                  /* option off */
    CHECK(sa2v_hp_bounce_decide(1, 0x005E01E7u, 0, CO2, CO2) == 0);          /* any other caller of 0x46C020 */
    CHECK(sa2v_hp_bounce_decide(1, RET, 4, CO2, CO2) == 0);
    CHECK(sa2v_hp_bounce_decide(1, RET, 0, CO2, CO2 + 0x10) == 0);           /* EBP is not that player's co2 */
    CHECK(sa2v_hp_bounce_decide(1, RET, 0, 0, 0) == 0);

    memset(g + CO2, 0, 0x400); memset(g + MCO2, 0, 16);
    g[CO2] = 1; w32(MCO2 + 4, CO2); w16(CO2 + 0x12, 40);
    CHECK(sa2v_hp_bounce_apply(g, 0x005E01E7u, 1, CO2, 1) == 0 && r16(CO2 + 0x12) == 40);
    CHECK(sa2v_hp_bounce_apply(g, RET, 1, CO2, 0) == 0 && r16(CO2 + 0x12) == 40);
    CHECK(sa2v_hp_bounce_apply(g, RET, 0, CO2, 1) == 0 && r16(CO2 + 0x12) == 40);        /* MainCharObj2[0] empty */
    CHECK(sa2v_hp_bounce_apply(g, RET, 1, CO2, 1) == 1 && r16(CO2 + 0x12) == 0);

    /* homing chain model: jump (timer 0) held 30 frames with jump2_timer 20 -> timer run out; hit 1 -> bounce; jump
     * pressed again -> homing (action 0x0D, timer not involved) -> hit 2 -> bounce. Boost frames after each bounce: */
    const int J2 = 20;
    w16(CO2 + 0x12, 0); boost_frames(30, 1, J2);
    int vanilla1 = boost_frames(12, 1, J2);                                   /* no reset: low bounce */
    w16(CO2 + 0x12, 0); boost_frames(30, 1, J2);
    CHECK(sa2v_hp_bounce_apply(g, RET, 1, CO2, 1) == 1);
    int fixed1 = boost_frames(12, 1, J2);                                     /* reset: boosted (high) bounce */
    CHECK(sa2v_hp_bounce_apply(g, RET, 1, CO2, 1) == 1);                      /* chain: second hit resets again */
    int fixed2 = boost_frames(J2 + 10, 1, J2);
    CHECK(vanilla1 == 0 && fixed1 == 12 && fixed2 == J2);
    CHECK(sa2v_hp_bounce_apply(g, RET, 1, CO2, 1) == 1 && boost_frames(30, 0, J2) == 0);    /* jump not held: no boost */

    printf("%s: %d failure(s)\n", fails ? "FAIL" : "ok test_hedgepanel", fails);
    free(g);
    return fails != 0;
}
