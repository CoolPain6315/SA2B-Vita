/* sa2v_blankhold.c: keep the last good frame on screen while the stock loader loop 0x428470 runs (run.cfg blankhold=, default 1)
 * and say, once per transition, what was presented meanwhile (log line BLANKHOLD).
 *
 * Black flash, title -> main menu (Jast, hand test 2026-11-04; evidence/menuboot-2005/log.txt):
 *   VERIFIED (log): stock loads 12..22 run through loop 0x428470 (call site 0x428502); LOADWAIT polls (48 in total, 32 inside this
 *     transition) match the FrameCount advance (385 -> 416 over 18.1-21.3 s), i.e. the frames of the transition are the loop's own
 *     frames. "LOADING hidden display sprite caller 00428208/004282fd" is logged at 18.081: the loading display 0x428010 ran
 *     (loop 0x428470 renders it while byte [0x93BC5B] is still set; only a stage load through loop 0x428740 clears it,
 *     sa2v_loadwait.c) and the hide_loading option removed its sprites.
 *   HYPOTHESIS: such a frame is Clear + nothing visible = a clear-only Present, which be_present (gxm) runs and DISPLAYS as a black
 *     frame (a Present with no scene at all displays nothing and keeps the previous frame). This file holds exactly those frames.
 * Rules: only a clear-only Present (deferred full Clear, no back-buffer draw) is held, only while a loop-0x428470 call is running or
 * ended less than sa2v_blankhold_window_ms (500) ago (loads of one menu build follow each other within ~150 ms), only after a frame was shown, at
 * most SA2V_BH_MAX_RUN in a row. Frames with draws are never touched, so the stale-snapshot fix (sa2v_menu.c, D-010) is unaffected:
 * nothing new is drawn, the display simply keeps the frame that was already on screen. Loop 0x428740 (stage loads) is not wrapped.
 * Mode-change window (Chao World exit -> title -> main menu, Jast hand test 2026-11-04): the loop-0x428470 window alone did not cover it.
 *   HYPOTHESIS (no BLANKHOLD log of a Chao exit exists yet; the pre-fix logs under work/queue/vita1/logs/*-device show only the load loops):
 *   the clear-only frames of that GameMode change fall between loads or before the first one. So a change of GameMode ([0x174B040], read
 *   at each Present) also opens a window of sa2v_blankhold_mode_ms (1000) in which clear-only Presents are held, the same rule as above.
 *   It ends at once on a frame with real content (more than 2 draws), is not opened for the stage modes 4/5, and nothing is held while the
 *   stage loop 0x428740 runs (sa2v_blankhold_stage_enter/leave, called by its wrapper in sa2v_menu.c).
 * Direct log (the app's log, sa2v_loadwait_log), one line per transition, flushed when the next transition starts or by the tick. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_guestcall.h"
#include "sa2v_options.h"

extern sa2v_options_t sa2v_opt __attribute__((weak));   /* options object (absent in the host test: it sets sa2v_blankhold_hide_test) */

#if defined(__arm__)
#  include <psp2/kernel/processmgr.h>
static uint64_t bh_now_us(void) { return sceKernelGetProcessTimeWide(); }
#else
#  include <time.h>
static uint64_t bh_now_us(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}
#endif

#define SA2V_BH_MAX_RUN   600u
#define SA2V_BH_MAX_LINES 120u

uint32_t sa2v_blankhold_window_ms = 500;           /* loads of one menu build follow each other within ~150 ms (menuboot-2005 log); host test overrides */
uint32_t sa2v_blankhold_mode_ms = 1000;            /* length of the window a GameMode change opens */
uint32_t sa2v_blankhold_stage_ms = 1500;           /* cap of the stage-loop hold (hide_loading=1 only); after it the clear-only frames show as before */
int sa2v_blankhold_stage = 1;                      /* run.cfg blankhold_stage=: 0 = never hold during loop 0x428740 */
int sa2v_blankhold_hide_test = -1;                 /* host test: forces hide_loading (-1 = read sa2v_opt) */
int sa2v_blankhold_mode = 1;                       /* run.cfg blankhold=: 0 off (count and log only), 1 hold clear-only frames */
extern void (*sa2v_loadwait_log)(const char *line);

typedef struct {
    int open;                                      /* a transition is being counted */
    uint32_t loops, fc0, fc1, mode0, mode1;
    uint64_t t0, last_leave, end;
    uint32_t mode_windows, mode_held;
    uint32_t presents, clear_only, held, shown_black, empty, drawn, drawn_le2;
} bh_burst;
static bh_burst B;
static int bh_depth, bh_lock;
static uint32_t bh_run, bh_lines, bh_last_mode, bh_have_mode, bh_stage_depth;
static const uint8_t *bh_mem;                      /* guest memory, set by the loop wrappers (the GameMode is read from it) */
static uint64_t bh_mode_until, bh_stage_t0;
static uint32_t bh_stage_held, bh_stage_clear, bh_stage_capped, bh_stage_total_held, bh_stage_loops;
static int bh_stage_hide;

static uint32_t bh_tail_held;
static int bh_tail_on(void) {                      /* GameMode 4 (stage load / title card) or 5 (stage), outside the loops: reads one guest dword */
    if (!bh_mem) return 0;
    const uint32_t m = gc_rd32(bh_mem + 0x0174B040u);
    return m == 4u || m == 5u;
}
/* Hybrid tail (q5, Jast 2026-11-13 "hybrid loading still shows the now loading before a stage"): loop 0x428740/0x428470 set the guest flag
 * [0x1A557E4] (sites 0x428770/0x4284A0); it stays set after the loop returns and the per-frame function 0x41B2D0 (called from 0x434011)
 * keeps calling the loading display 0x428010 (Clear + Now Loading) for up to 5 frames, outside any loop, until 0x4724A8 (title card
 * creation) or the GameState machine clears it. Those frames came after the last stage-loop hide. Tail = GameMode 4/5 outside the loops
 * (also after the 0x428470 loads of mode 4). HYPOTHESIS until a Vita log shows the "(tail)" line. */
int sa2v_blankhold_in_tail(void) { return bh_stage_depth == 0 && bh_tail_on(); }
/* Hybrid Now Loading (Jast PT5 2026-11-21: "basically only the title-card loading screens are hidden"): the tail counts only right after a stage
 * load loop 0x428740 ended (<= 1.5 s, before the title card object exists), not every load in GameMode 4/5 (the loads before an intro / event). */
static uint64_t bh_stage_left_us;
int sa2v_blankhold_title_tail(void) {
    return sa2v_blankhold_in_tail() && bh_stage_left_us && bh_now_us() - bh_stage_left_us <= 1500000u;
}
int sa2v_blankhold_in_stage_loop(void) { return bh_stage_depth != 0 || bh_tail_on(); }   /* Hybrid Now Loading: the stage load loop 0x428740 is running, or just ended in a stage mode */
static int bh_hide_loading(void) {
    if (sa2v_blankhold_hide_test >= 0) return sa2v_blankhold_hide_test;
    return &sa2v_opt ? sa2v_opt.hide_loading != 0 : 0;
}

static void bh_acquire(void) { while (__atomic_exchange_n(&bh_lock, 1, __ATOMIC_ACQUIRE)) { } }
static void bh_release(void) { __atomic_store_n(&bh_lock, 0, __ATOMIC_RELEASE); }

/* the load loop is running now, or ended less than the window ago */
static int bh_active(uint64_t now) {
    return bh_depth > 0 || now < bh_mode_until || (B.last_leave && now - B.last_leave <= (uint64_t)sa2v_blankhold_window_ms * 1000u);
}

static void bh_emit(const bh_burst *b) {
    if (bh_lines >= SA2V_BH_MAX_LINES) return;
    bh_lines++;
    char line[320];
    snprintf(line, sizeof line,
             "BLANKHOLD transition: %u loop-0x428470 loads over %.0f ms (FrameCount %u->%u, game mode %u->%u); Presents %u: clear-only %u "
             "(held %u, SHOWN BLACK %u), no-scene %u, with draws %u (%u with <=2 draws); mode-change windows %u (held %u); stage-loop held %u; hold %s",
             b->loops, (double)(b->end - b->t0) / 1000.0, b->fc0, b->fc1, b->mode0, b->mode1, b->presents, b->clear_only, b->held,
             b->shown_black, b->empty, b->drawn, b->drawn_le2, b->mode_windows, b->mode_held, bh_stage_total_held, sa2v_blankhold_mode ? "on" : "off");
    if (sa2v_loadwait_log) sa2v_loadwait_log(line);
#if !defined(__arm__)
    fprintf(stderr, "%s\n", line);
#endif
}

/* log and close the transition when it is over (guest thread: from the next loop entry and from the app's tick) */
void sa2v_blankhold_flush(void) {
    bh_burst done;
    bh_acquire();
    const uint64_t now = bh_now_us();
    const int over = B.open && !bh_active(now);
    if (over) { done = B; memset(&B, 0, sizeof B); }
    bh_release();
    if (over) bh_emit(&done);
}

/* the guest's loop 0x428470 entry/exit (the wrapper below; also called by the host test) */
void sa2v_blankhold_loop_enter(uint32_t frame_count, uint32_t mode) {
    sa2v_blankhold_flush();
    bh_acquire();
    if (!B.open) { memset(&B, 0, sizeof B); B.open = 1; B.t0 = bh_now_us(); B.fc0 = frame_count; B.mode0 = mode; bh_run = 0; }
    B.loops++; bh_depth++;
    bh_release();
}
/* the guest memory (for the GameMode read at Present) */
void sa2v_blankhold_set_memory(const void *memory) { bh_mem = (const uint8_t *)memory; }
/* the stage loop 0x428740 (sa2v_menu.c wrapper): nothing is held while it runs and the mode window is dropped */
void sa2v_blankhold_stage_enter(void) {
    bh_acquire();
    if (!bh_stage_depth) { bh_stage_t0 = bh_now_us(); bh_stage_held = bh_stage_clear = bh_stage_capped = 0; bh_stage_hide = bh_hide_loading(); bh_stage_loops++; }
    bh_stage_depth++; bh_mode_until = 0; bh_release();
}
/* Frontend tail (Jast 2026-11-13, M1 "Main Menu > Title > Main Menu: buttons flash invisible"; playtest-1113h log.txt 373.854-374.5):
 * VERIFIED (disassembly of the unpacked exe): [0x174B48C] picks the loader loop at every load site (0x40C8F5, 0x41D1E1 ...: 1 = 0x428470,
 * 0 = 0x428740). After a stage or Chao World it is 0, so the title -> main menu load of SOC\PauseMenu.pak runs through 0x428740, which
 * sets the tail flag [0x1A557E4] (0x428770). The per-frame 0x41B2D0 (0x434011, after the frame's drawing) then calls the loading
 * display 0x428010 on top of the menu every frame, and with [0x174B48C] == 0 it never clears the flag itself (0x41B347): the log has
 * "LOADING shown burst 23 ... game mode 14" with 70 sprites (35 frames, 2 each; the boot entry: 3 frames) and GPUSTAT 375.03 shows
 * ~34 frames with a second back-buffer scene of <= 2 draws, exactly over the first 30 ticks of the main menu's row fade-in.
 * The flags are read only by 0x41B2D0 (0x41B302 / 0x41B338). The stock frontend clears both itself after its own load at 0x667EF9.
 * Here the same two writes end that overlay when loop 0x428740 returns in the frontend (GameMode 14) with [0x174B48C] == 0.
 * run.cfg blankhold_fe_tail=: 0 stock, 1 (default) when hide_loading != 0, 2 always. */
int sa2v_blankhold_fe_tail = 1;
static uint32_t bh_fe_tail_cleared;
static int bh_fe_tail(char *line, size_t n) {       /* lock held; 1 = a line to log */
    if (!bh_mem || !sa2v_blankhold_fe_tail || (sa2v_blankhold_fe_tail == 1 && !bh_hide_loading())) return 0;
    uint8_t *g = (uint8_t *)(uintptr_t)bh_mem;
    if (gc_rd32(g + 0x0174B040u) != 14u || gc_rd32(g + 0x0174B48Cu) != 0u || !gc_rd32(g + 0x01A557E4u)) return 0;
    gc_wr32(g + 0x01A557E4u, 0); gc_wr32(g + 0x01A557F0u, 0);
    if (++bh_fe_tail_cleared > 8u || bh_lines >= SA2V_BH_MAX_LINES) return 0;
    bh_lines++;
    snprintf(line, n, "BLANKHOLD frontend tail %u: loop 0x428740 ended in game mode 14 (loader flag 0): Now Loading overlay after it skipped (menu %u sub %u)",
             bh_fe_tail_cleared, gc_rd32(g + 0x01D7BB10u), gc_rd32(g + 0x01D7BB14u));
    return 1;
}
void sa2v_blankhold_stage_leave(void) {
    bh_acquire();
    int say = 0, say_fe = 0; char line[200], fe_line[200];
    if (bh_stage_depth == 1) say_fe = bh_fe_tail(fe_line, sizeof fe_line);
    if (bh_stage_depth && !--bh_stage_depth) {
        bh_stage_left_us = bh_now_us();
        bh_stage_total_held += bh_stage_held;
        if (bh_stage_clear && bh_lines < SA2V_BH_MAX_LINES) {
            bh_lines++; say = 1;
            snprintf(line, sizeof line, "BLANKHOLD stage-loop 0x428740: %u ms, clear-only %u, stage-loop held %u (cap-passed %u), hide_loading %d, hold %s",
                     (unsigned)((bh_now_us() - bh_stage_t0) / 1000u), bh_stage_clear, bh_stage_held, bh_stage_capped, bh_stage_hide,
                     sa2v_blankhold_mode && sa2v_blankhold_stage ? "on" : "off");
        }
    }
    bh_tail_held = 0;
    bh_mode_until = 0; bh_release();
    if (say && sa2v_loadwait_log) sa2v_loadwait_log(line);
    if (say_fe && sa2v_loadwait_log) sa2v_loadwait_log(fe_line);
#if !defined(__arm__)
    if (say) fprintf(stderr, "%s\n", line);
#endif
}
void sa2v_blankhold_loop_leave(uint32_t frame_count, uint32_t mode) {
    bh_acquire();
    if (bh_depth > 0) bh_depth--;
    B.last_leave = B.end = bh_now_us(); B.fc1 = frame_count; B.mode1 = mode;
    bh_release();
}

/* the gxm backend's Present (any thread): clear_only = a deferred full Clear and no back-buffer drawing, empty = nothing at all,
 * draws = draw calls since the previous Present, have_shown = a frame has been displayed. Returns 1 = skip the display (the frame
 * stays on screen). Frames outside a transition are not counted. */
int sa2v_blankhold_present(int clear_only, int empty, uint32_t draws, int have_shown) {
    int hold = 0;
    bh_acquire();
    const uint64_t now = bh_now_us();
    if (!bh_stage_depth && clear_only && bh_tail_on() && sa2v_blankhold_mode && sa2v_blankhold_stage && bh_hide_loading() && have_shown && bh_tail_held < 8u) {
        bh_tail_held++; bh_stage_held++; bh_release(); return 1;   /* the <=5-frame tail after a stage loop: clear-only frames keep the last frame */
    }
    if (bh_stage_depth) {                            /* stock stage load loop 0x428740: clear + (hidden) loading display + Present */
        if (clear_only) {
            bh_stage_clear++;
            if (sa2v_blankhold_mode && sa2v_blankhold_stage && bh_stage_hide && have_shown) {
                if (now - bh_stage_t0 <= (uint64_t)sa2v_blankhold_stage_ms * 1000u) { hold = 1; bh_stage_held++; }
                else bh_stage_capped++;
            }
        }
        if (bh_mem) { bh_have_mode = 1; bh_last_mode = gc_rd32(bh_mem + 0x0174B040u); }   /* no mode window opens when the loop ends */
        bh_release();
        return hold;
    }
    if (bh_mem) {                                    /* GameMode change: open (or extend) a window, unless it is a stage mode */
        const uint32_t m = gc_rd32(bh_mem + 0x0174B040u);
        if (bh_have_mode && m != bh_last_mode && !bh_stage_depth && m != 4u && m != 5u && have_shown) {
            if (!B.open) { memset(&B, 0, sizeof B); B.open = 1; B.t0 = now; B.fc0 = gc_rd32(bh_mem + 0x01A5578Cu); B.mode0 = bh_last_mode; bh_run = 0; }
            B.mode_windows++; bh_mode_until = now + (uint64_t)sa2v_blankhold_mode_ms * 1000u;
        }
        bh_have_mode = 1; bh_last_mode = m;
        if (B.open) { B.mode1 = m; B.fc1 = gc_rd32(bh_mem + 0x01A5578Cu); }
    }
    if (B.open && !bh_stage_depth && bh_active(now)) {
        const int by_mode = !bh_depth && now < bh_mode_until;
        B.presents++; B.end = now;
        if (clear_only) {
            B.clear_only++;
            if (sa2v_blankhold_mode && have_shown && bh_run < SA2V_BH_MAX_RUN) { hold = 1; B.held++; bh_run++; if (by_mode) B.mode_held++; }
            else B.shown_black++;
        } else if (empty) B.empty++;
        else { B.drawn++; if (draws <= 2) B.drawn_le2++; else bh_mode_until = 0; }   /* real content on screen: the mode window is over */
        if (!clear_only) bh_run = 0;                 /* a real frame ends the run; past the cap black frames show until one does */
    }
    bh_release();
    return hold;
}

/* link-time wrap (-Wl,--wrap=sub_428470): the game's loader loop with the loading display */
void *__real_sub_428470(void *state, uint32_t pc, void *memory);
void *__wrap_sub_428470(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    bh_mem = g;
    sa2v_blankhold_loop_enter(gc_rd32(g + 0x01A5578Cu), gc_rd32(g + 0x0174B040u));
    void *r = __real_sub_428470(state, pc, memory);
    sa2v_blankhold_loop_leave(gc_rd32(g + 0x01A5578Cu), gc_rd32(g + 0x0174B040u));
    return r;
}
