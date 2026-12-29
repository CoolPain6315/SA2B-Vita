/* test_sselwarm.c: host test of native/sa2v_sselwarm.h (Stage Select first-entry slowdown fix, branch ssel-warm) */
#include <stdio.h>
#include <string.h>
#define SA2V_SSELWARM_OWNER 1
#include "sa2v_sselwarm.h"

int sa2v_ssel_warm = 1;
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* the costume check as sa2v_skinmenu.c front_worn uses the cache: count the "card I/O" calls */
static int io_calls;
static int fake_check(const char *name) { io_calls++; return strcmp(name, "bad") != 0; }
static int worn_ok(ssw_name_slot *nc, int ch, const char *nm) {
    int ok;
    if (!ssw_on() || !ssw_name_lookup(&nc[ch], nm, &ok)) { ok = fake_check(nm); ssw_name_store(&nc[ch], nm, ok); }
    return ok;
}

int main(void) {
    /* name cache: one check per (character, name), a new name is checked again, ssel_warm=0 checks every call */
    ssw_name_slot nc[4]; ssw_name_reset(nc, 4);
    io_calls = 0;
    for (int f = 0; f < 120; f++) for (int ch = 0; ch < 4; ch++) CHECK(worn_ok(nc, ch, ch == 2 ? "bad" : "cream") == (ch != 2));
    CHECK(io_calls == 4);                               /* 120 frames x 4 characters: 4 checks, not 480 */
    CHECK(worn_ok(nc, 0, "gum-amy") == 1); CHECK(io_calls == 5);   /* the worn costume changed: checked again */
    CHECK(worn_ok(nc, 0, "gum-amy") == 1); CHECK(io_calls == 5);
    CHECK(worn_ok(nc, 0, "cream") == 1); CHECK(io_calls == 6);     /* back to the old one: one slot per character, checked again (cheap, rare) */
    CHECK(worn_ok(nc, 2, "bad") == 0); CHECK(io_calls == 6);       /* a refused name is cached too */
    sa2v_ssel_warm = 0;
    for (int f = 0; f < 10; f++) worn_ok(nc, 1, "cream");
    CHECK(io_calls == 16);                              /* old behaviour: every call */
    sa2v_ssel_warm = 1;
    {   char longn[200]; memset(longn, 'x', sizeof longn - 1); longn[sizeof longn - 1] = 0;
        ssw_name_slot s; ssw_name_reset(&s, 1); ssw_name_store(&s, longn, 1);
        int ok = -5; CHECK(!ssw_name_lookup(&s, longn, &ok));   /* too long to cache: never a false hit */
    }

    /* throttle: first call runs, then at most once per period */
    uint64_t last = 0; int runs = 0;
    for (uint64_t t = 1000; t < 1000 + 5000000u; t += 16667u) runs += ssw_throttle(t, &last, SSW_TEST_HOOK_MS);
    CHECK(runs == 3);                                   /* 5 s of 60 fps frames, 2 s period: t=0, 2 s, 4 s */
    last = 0; CHECK(ssw_throttle(0, &last, 1) == 1); CHECK(last != 0);   /* a zero clock still arms the throttle */

    /* budget: at least one piece per frame; more while under the budget */
    CHECK(ssw_budget_left(100, 100 + 999999, 3000, 0) == 1);
    CHECK(ssw_budget_left(100, 100 + 2999, 3000, 5) == 1);
    CHECK(ssw_budget_left(100, 100 + 3000, 3000, 5) == 0);

    /* SSWARM: sub 1 (30 frames at 45 ms), sub 2 (60 frames at 16.7 ms) -> one line at the 60th stage-list frame */
    ssw_stats s; memset(&s, 0, sizeof s);
    uint64_t t = 1000000; int ready = 0, lines = 0;
    CHECK(ssw_frame(&s, 0, t, 10, 10, 0, 0) == 0);     /* init frame: nothing open yet */
    ssw_note_em(&s, 1);                                 /* a note made in the first sub-1 call, before ssw_frame opens the visit, is kept */
    for (int f = 0; f < 30; f++) { t += 45000; lines += ssw_frame(&s, 1, t, 30000, 2000, 25000, 100); }
    ssw_note_warm(&s, 1, 22); ssw_note_em(&s, 2);
    for (int f = 0; f < 80; f++) { t += 16667; ready = ssw_frame(&s, 2, t, 500, 3000, 50, 20); if (ready) lines++; }
    CHECK(lines == 1);
    CHECK(s.w[0].frames == 30 && s.w[0].slow == 29 && s.w[0].max_gap_us == 45000);
    CHECK(s.w[1].frames == SSW_SUB2_FRAMES && s.w[1].slow == 0);
    CHECK(s.em_warm_sub == 1);                          /* the first warm pass seen is kept */
    char line[640]; const int n = ssw_format(&s, 1, line, sizeof line);
    CHECK(n > 0 && n < (int)sizeof line);
    CHECK(strstr(line, "SSWARM visit 1 ssel_warm=1 | sub1 30 fr gap avg 45.0 max 45.0 ms >20ms 29") != NULL);
    CHECK(strstr(line, "costume 25.00") != NULL);
    CHECK(strstr(line, "cselui 22 pages warmed in sub 1, emerald counter warm in sub 1") != NULL);
    printf("%s\n", line);
    /* leaving (sub 4) after the line: no second line; the next visit (sub 0) starts visit 2 */
    CHECK(ssw_frame(&s, 4, t, 0, 0, 0, 0) == 0);
    CHECK(ssw_frame(&s, 0, t, 0, 0, 0, 0) == 0);
    CHECK(s.warm_pages == 0 && s.em_warm_sub == 0);    /* sub 0 clears the last visit's notes */
    CHECK(ssw_frame(&s, 1, t + 1, 0, 0, 0, 0) == 0 && s.visit == 2 && s.open && !s.done);
    /* a visit that leaves before 60 list frames still reports once */
    for (int f = 0; f < 5; f++) ssw_frame(&s, 2, t + 2 + (uint64_t)f * 16667u, 0, 0, 0, 0);
    CHECK(ssw_frame(&s, 4, t + 999999, 0, 0, 0, 0) == 1);
    CHECK(ssw_frame(&s, 4, t + 999999, 0, 0, 0, 0) == 0);
    /* the mission list opened before 60 list frames: the line comes at the first sub-3 frame */
    ssw_frame(&s, 0, t, 0, 0, 0, 0); ssw_frame(&s, 1, t, 0, 0, 0, 0); ssw_frame(&s, 2, t + 10, 0, 0, 0, 0);
    CHECK(ssw_frame(&s, 3, t + 20, 0, 0, 0, 0) == 1);
    CHECK(ssw_frame(&s, 3, t + 30, 0, 0, 0, 0) == 0);

    printf("test_sselwarm: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
