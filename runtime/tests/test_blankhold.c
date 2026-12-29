/* Host test of native/sa2v_blankhold.c: which Presents are held, when the window opens/closes, the BLANKHOLD log line. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../native/sa2v_guestcall.h"
#include "../native/sa2v_options.h"
sa2v_options_t sa2v_opt;
extern int sa2v_blankhold_mode; extern uint32_t sa2v_blankhold_window_ms, sa2v_blankhold_mode_ms;
void sa2v_blankhold_stage_enter(void); void sa2v_blankhold_stage_leave(void);
extern void (*sa2v_loadwait_log)(const char *line);
void sa2v_blankhold_flush(void);
void sa2v_blankhold_loop_enter(uint32_t, uint32_t); void sa2v_blankhold_loop_leave(uint32_t, uint32_t);
int sa2v_blankhold_present(int clear_only, int empty, uint32_t draws, int have_shown);
void *__wrap_sub_428470(void *, uint32_t, void *);
static unsigned checks, failed, real_calls, lines; static char last[400];
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); } } while (0)
void (*sa2v_loadwait_log)(const char *line);
static void cap(const char *l) { ++lines; snprintf(last, sizeof last, "%s", l); }
static uint8_t *mem;
static int in_present_during_real;
void *__real_sub_428470(void *s, uint32_t pc, void *m) {
    ++real_calls; (void)s; (void)pc;
    in_present_during_real = sa2v_blankhold_present(1, 0, 0, 1);   /* a loading-display frame inside the loop */
    gc_wr32((uint8_t *)m + 0x01A5578Cu, 400u);
    return m;
}
int main(void) {
    sa2v_loadwait_log = cap;
    mem = calloc(1, 0x03000000u); if (!mem) return 1;
    gc_wr32(mem + 0x01A5578Cu, 385u); gc_wr32(mem + 0x0174B040u, 13u);
    /* outside a transition nothing is held or counted */
    CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0);
    sa2v_blankhold_flush(); CHECK(lines == 0);
    /* the wrapper: loop entry opens the transition, the real function runs, a clear-only frame inside it is held */
    uint8_t st[64] = {0};
    CHECK(__wrap_sub_428470(st, 0x428470u, mem) == mem);
    CHECK(real_calls == 1 && in_present_during_real == 1);
    CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 1);          /* between two loads: inside the window */
    CHECK(sa2v_blankhold_present(1, 0, 0, 0) == 0);          /* nothing shown yet: never hold the very first frame */
    CHECK(sa2v_blankhold_present(0, 0, 1, 1) == 0);          /* a frame with draws is never held */
    CHECK(sa2v_blankhold_present(0, 1, 0, 1) == 0);          /* no scene: counted, nothing to hold (the display keeps its frame anyway) */
    CHECK(__wrap_sub_428470(st, 0x428470u, mem) == mem);      /* a second load of the same transition */
    sa2v_blankhold_flush(); CHECK(lines == 0);               /* still inside the window: not logged yet */
    /* mode 0: counted, not held */
    sa2v_blankhold_mode = 0; CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0); sa2v_blankhold_mode = 1;
    /* window over: the line is written once, with the counts */
    sa2v_blankhold_window_ms = 20; usleep(60000);
    CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0);           /* outside the window nothing is held */
    sa2v_blankhold_flush(); CHECK(lines == 1);
    CHECK(strstr(last, "BLANKHOLD transition: 2 loop-0x428470 loads") != NULL);
    CHECK(strstr(last, "Presents 7: clear-only 5 (held 3, SHOWN BLACK 2), no-scene 1, with draws 1 (1 with <=2 draws)") != NULL);
    CHECK(strstr(last, "FrameCount 385->400") != NULL && strstr(last, "game mode 13->13") != NULL);
    sa2v_blankhold_flush(); CHECK(lines == 1);               /* once per transition */
    /* the next transition starts clean; the run cap lets a stuck loop show black again */
    sa2v_blankhold_window_ms = 500; real_calls = 0;
    CHECK(__wrap_sub_428470(st, 0x428470u, mem) == mem);
    unsigned held = 0; for (unsigned i = 0; i < 700; ++i) held += (unsigned)sa2v_blankhold_present(1, 0, 0, 1);
    CHECK(held + 1 == 600);                  /* the cap holds for the rest of the transition */
    CHECK(sa2v_blankhold_present(0, 0, 5, 1) == 0 && sa2v_blankhold_present(1, 0, 0, 1) == 1);   /* a drawn frame restarts the run */   /* 1 held inside the real call; the run cap is 600 in a row */
    /* GameMode-change window (Chao World exit -> title -> menu): no loop involved */
    sa2v_blankhold_window_ms = 20; usleep(60000); sa2v_blankhold_flush(); lines = 0; sa2v_blankhold_mode_ms = 300;
    gc_wr32(mem + 0x0174B040u, 13u);
    CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0);           /* first sighting of a mode: no change yet */
    gc_wr32(mem + 0x0174B040u, 21u);
    CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 1);           /* mode change: clear-only frame held */
    CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 1);
    CHECK(sa2v_blankhold_present(0, 0, 40, 1) == 0);          /* real content ends the window */
    CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0);
    usleep(60000); sa2v_blankhold_flush(); CHECK(lines == 1);
    CHECK(strstr(last, "0 loop-0x428470 loads") != NULL && strstr(last, "game mode 13->21") != NULL);
    CHECK(strstr(last, "clear-only 2 (held 2, SHOWN BLACK 0)") != NULL && strstr(last, "mode-change windows 1 (held 2)") != NULL);
    /* the window times out */
    gc_wr32(mem + 0x0174B040u, 22u); CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 1);
    usleep(350000); CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0);
    sa2v_blankhold_flush(); CHECK(lines == 2);
    /* stage modes 4/5 open nothing; a running stage loop holds nothing and drops the window */
    gc_wr32(mem + 0x0174B040u, 5u); CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0);
    gc_wr32(mem + 0x0174B040u, 14u); CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 1);
    sa2v_blankhold_stage_enter(); CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0);
    gc_wr32(mem + 0x0174B040u, 21u); CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0);
    sa2v_blankhold_stage_leave(); CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0);
    /* stage loop with hide_loading: clear-only held up to the cap, then shown; hide_loading=0 or the switch off: nothing held */
    extern int sa2v_blankhold_stage, sa2v_blankhold_hide_test; extern uint32_t sa2v_blankhold_stage_ms;
    sa2v_blankhold_hide_test = 0; sa2v_blankhold_stage_enter();
    CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0); sa2v_blankhold_stage_leave();
    sa2v_blankhold_hide_test = 1; sa2v_blankhold_stage_ms = 80; lines = 0; sa2v_blankhold_stage_enter();
    CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 1 && sa2v_blankhold_present(1, 0, 0, 1) == 1);
    CHECK(sa2v_blankhold_present(1, 0, 0, 0) == 0);          /* nothing shown yet */
    CHECK(sa2v_blankhold_present(0, 0, 9, 1) == 0);          /* a drawn frame (e.g. a snapshot) is never held */
    usleep(120000); CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0);   /* past the cap */
    sa2v_blankhold_stage_leave(); CHECK(lines == 1);
    CHECK(strstr(last, "stage-loop held 2 (cap-passed 1), hide_loading 1") != NULL);
    sa2v_blankhold_stage = 0; sa2v_blankhold_stage_enter(); CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0); sa2v_blankhold_stage_leave(); sa2v_blankhold_stage = 1;
    sa2v_blankhold_window_ms = 20; usleep(60000); sa2v_blankhold_flush();
    sa2v_opt.hide_loading = 1; sa2v_blankhold_hide_test = -1; sa2v_blankhold_stage_enter(); CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 1); sa2v_blankhold_stage_leave();   /* reads sa2v_opt */
    sa2v_opt.hide_loading = 0; sa2v_blankhold_stage_enter(); CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0); sa2v_blankhold_stage_leave();
    /* Hybrid tail (q5): GameMode 4/5 outside the loops counts as "in the stage loop" for the display hide, and holds <= 8 clear-only frames */
    extern int sa2v_blankhold_in_stage_loop(void), sa2v_blankhold_in_tail(void);
    sa2v_blankhold_hide_test = 1; gc_wr32(mem + 0x0174B040u, 4u);
    CHECK(sa2v_blankhold_in_tail() == 1 && sa2v_blankhold_in_stage_loop() == 1);
    for (int i = 0; i < 8; i++) CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 1);
    CHECK(sa2v_blankhold_present(1, 0, 0, 1) == 0);            /* tail hold cap */
    gc_wr32(mem + 0x0174B040u, 14u); CHECK(sa2v_blankhold_in_tail() == 0 && sa2v_blankhold_in_stage_loop() == 0);
    /* Hybrid PT5 ("only the title-card loading screens"): the title tail is the GameMode 4/5 tail within 1.5 s of a stage load loop's end only;
     * a later load in GameMode 4/5 (before an intro / event) is not hidden */
    {   extern int sa2v_blankhold_title_tail(void);
        gc_wr32(mem + 0x0174B040u, 4u); sa2v_blankhold_stage_enter(); CHECK(sa2v_blankhold_title_tail() == 0);   /* inside the loop: not the tail */
        sa2v_blankhold_stage_leave(); CHECK(sa2v_blankhold_title_tail() == 1);
        gc_wr32(mem + 0x0174B040u, 14u); CHECK(sa2v_blankhold_title_tail() == 0);   /* not a stage mode */
        gc_wr32(mem + 0x0174B040u, 5u); usleep(1600000); CHECK(sa2v_blankhold_title_tail() == 0 && sa2v_blankhold_in_tail() == 1);   /* 1.6 s later */
        gc_wr32(mem + 0x0174B040u, 14u); }
    /* Frontend tail (M1): loop 0x428740 ending in GameMode 14 with the loader flag [0x174B48C] = 0 clears the stock tail flags
     * [0x1A557E4]/[0x1A557F0] (as the stock does at 0x667EF9), so 0x41B2D0 does not draw Now Loading over the main menu */
    extern int sa2v_blankhold_fe_tail;
    #define FE_RUN(mode, ldr) do { gc_wr32(mem + 0x0174B040u, mode); gc_wr32(mem + 0x0174B48Cu, ldr); sa2v_blankhold_stage_enter(); \
        gc_wr32(mem + 0x01A557E4u, 1u); gc_wr32(mem + 0x01A557F0u, 3u); sa2v_blankhold_stage_leave(); } while (0)
    sa2v_blankhold_hide_test = 1; lines = 0;
    FE_RUN(14u, 0u); CHECK(gc_rd32(mem + 0x01A557E4u) == 0u && gc_rd32(mem + 0x01A557F0u) == 0u);
    CHECK(lines == 1 && strstr(last, "BLANKHOLD frontend tail 1: loop 0x428740 ended in game mode 14") != NULL);
    FE_RUN(5u, 0u); CHECK(gc_rd32(mem + 0x01A557E4u) == 1u && gc_rd32(mem + 0x01A557F0u) == 3u);    /* stage: the title-card tail stays stock */
    FE_RUN(4u, 0u); CHECK(gc_rd32(mem + 0x01A557E4u) == 1u);
    FE_RUN(14u, 1u); CHECK(gc_rd32(mem + 0x01A557E4u) == 1u);                                       /* loader flag 1: stock 5-frame black tail */
    sa2v_blankhold_hide_test = 0; FE_RUN(14u, 0u); CHECK(gc_rd32(mem + 0x01A557E4u) == 1u);          /* hide_loading 0: stock */
    sa2v_blankhold_fe_tail = 2; FE_RUN(14u, 0u); CHECK(gc_rd32(mem + 0x01A557E4u) == 0u);            /* 2: always */
    sa2v_blankhold_fe_tail = 0; sa2v_blankhold_hide_test = 1; FE_RUN(14u, 0u); CHECK(gc_rd32(mem + 0x01A557E4u) == 1u);   /* 0: off */
    sa2v_blankhold_fe_tail = 1;
    /* nested: only the outermost leave clears (the inner one returns into the still-running outer loop) */
    gc_wr32(mem + 0x0174B040u, 14u); gc_wr32(mem + 0x0174B48Cu, 0u); sa2v_blankhold_stage_enter(); sa2v_blankhold_stage_enter();
    gc_wr32(mem + 0x01A557E4u, 1u); sa2v_blankhold_stage_leave(); CHECK(gc_rd32(mem + 0x01A557E4u) == 1u);
    sa2v_blankhold_stage_leave(); CHECK(gc_rd32(mem + 0x01A557E4u) == 0u);
    printf("test_blankhold: %u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
