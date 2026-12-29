/* sa2v_loadwait.c: make the game's loading-screen poll yield the CPU (run.cfg loadwait=, default on; host env
 * SA2V_LOADWAIT=). Fix for the menu freezes M1 (file OK -> main menu ~15 s, Stage Select ~10 s, Hero/Dark -> recap).
 *
 * What the game does (VERIFIED by disassembly, tools/binan/dis.py, 2026-10-27):
 *   The two loading loops 0x428470 and 0x428740 ("Now Loading" screens; the only callers of 0x427EE0, E8 scan of
 *   .text: call sites 0x4284FD, 0x4286FB, 0x4287E9, 0x4289EE) create a loader object (new(0xC), ctor 0x427DD0:
 *   +4 = task {vtbl, fn, arg, +0xC done byte}, +8 = thread wrapper 0x865870 whose thread start is 0x8653D0, the
 *   "loading thread", scheduler slot 9 on the Vita) and then loop until 0x427EE0 says the task is done:
 *       0x427EE0 (EAX = loader):  task = [EAX+4]; if (!task) AL = 1 else AL = [task+0xC];   return AL
 *   Loop 0x428740 renders the loading screen every iteration (Clear, 0x428010, Present through the render wrapper
 *   [0x1A557C0]) and calls Sleep(20) only when [0x1933EAC] != 0 && [loader+8] != 0. Loop 0x428470 renders only when
 *   the byte [0x93BC5B] is set; loop 0x428740 clears that byte (0x428810) and nothing sets it again, so after the first
 *   use of loop 2 every later use of loop 1 is a pure busy-spin: `cmp [0x93BC5B],0; je; call 0x427EE0; test al; je`
 *   with no Present and no Sleep. On Windows that spin is harmless (the loader thread runs on another core).
 *
 * Why it froze on the Vita (VERIFIED, evidence/user-run-20261027-1230/menu-prof-log2.txt, 1 ms sampler): the guest
 *   threads share one baton (runtime/sched, no preemption except the 4 ms ticker, poc/sa2v-vita/src/main.c
 *   preempt_ticker). ReadFile (runtime/files/sa2v_files.c) is a native section: the loader thread hands the baton to
 *   the next READY thread, i.e. the spinning main thread, for the duration of the read and then waits for the main
 *   thread's NEXT scheduling decision = its next preemption, up to 4 ms later. Every read of the loader therefore
 *   costs up to 4 ms of main-thread spinning: PROF seconds 37-48, 53-60, 64-69 and 124-132 show 0 frames, main
 *   "ran 920 ms (baton), sleep 0" and 0x427EE0 at ~440 of 840 samples. (The t8/t3/t6:0x427ee0 rows are sampler
 *   artefacts: sa2v_cur_fn is one global written by the main thread and the sample tag is rt->cur, the thread inside
 *   the runtime lock; the sound threads never run this code.)
 *
 * The fix: this file replaces 0x427EE0 natively (same result in EAX) and, when the task is NOT done, blocks the
 *   calling thread for `sa2v_loadwait_mode` ms through the scheduler (sa2v_glue_sleep_ms = what the Sleep import does).
 *   A thread blocked with a deadline is not READY, so the loader's native sections keep the baton (sched_leave
 *   `kept`) and the loader runs back to back; the main thread polls again at the loader's next scheduling point
 *   (>= 1 ms later). Loop semantics are unchanged: the loading screen is still rendered between polls where the game
 *   rendered it, the flag is read the same way, and the loop still exits on the same condition.
 *   Modes: 0 = off (the game's spin), N > 0 = block N ms per unfinished poll (default 1), -1 = yield only
 *   (Sleep(0): the main thread stays READY and takes the baton back during every read; weaker, kept for A/B).
 *   One log line per load that was not done at its first poll (Vita: LOADWAIT in log.txt through sa2v_loadwait_log; host:
 *   stderr); loads done at the first poll are only counted (sa2v_loadwait_instant, in the watchdog's LOADWAIT total line). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "sa2v_guestcall.h"

#if defined(__arm__)
#  include <psp2/kernel/processmgr.h>
static uint64_t lw_now_us(void) { return sceKernelGetProcessTimeWide(); }
#else
#  include <time.h>
static uint64_t lw_now_us(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}
#endif

static uint32_t lw_fn, lw_arg;
int sa2v_loadwait_mode = 1;                       /* run.cfg loadwait= / SA2V_LOADWAIT=: 0 off, N ms, -1 yield */
void (*sa2v_loadwait_log)(const char *line);      /* the app's log (Vita); NULL = none */
/* totals since start (the app's end-of-run report) */
uint32_t sa2v_loadwait_loads, sa2v_loadwait_polls, sa2v_loadwait_sleeps;
uint32_t sa2v_loadwait_instant;                   /* loads already done at their first poll (no per-load line: no wait to time) */
uint64_t sa2v_loadwait_us;

void sa2v_glue_sleep_ms(void *state, unsigned ms, uint32_t caller);   /* tools/x87sem/glue/sa2v_glue.c */
/* the preemption point every translated function has at its entry (tools/x87sem/preempt.py): in the busy-spin this
 * function was the loop's only function entry, so the native must keep it or mode 0 never yields at all (host: the
 * first flag-less load hung for the whole 120 s run without it) */
extern volatile uint8_t sa2v_preempt_flag;
void sa2v_preempt(void *state);

static int lw_inited, lw_active, lw_trace;
static uint64_t lw_t0;
static uint32_t lw_polls, lw_sleeps, lw_site;

static void lw_init(void) {
    lw_inited = 1;
#if !defined(__arm__)
    if (getenv("SA2V_LOADWAIT")) sa2v_loadwait_mode = atoi(getenv("SA2V_LOADWAIT"));
    lw_trace = getenv("SA2V_LOADWAIT_TRACE") != NULL;   /* host: also a line when a load begins */
#endif
}

static void lw_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void lw_say(const char *fmt, ...) {
    char b[200];
    va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (sa2v_loadwait_log) sa2v_loadwait_log(b);
#if !defined(__arm__)
    fprintf(stderr, "LOADWAIT %s\n", b);
#endif
}

/* guest 0x427EE0 (usercall, EAX = loader object): AL = the load task's done byte (1 when there is no task) */
void *sub_427ee0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    if (!lw_inited) lw_init();
    if (sa2v_preempt_flag) sa2v_preempt(state);
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t site = GM32(g, gc_rd32(s + GC_ESP));   /* the loop's call site (guest return address) */
    const uint32_t loader = gc_rd32(s + GC_EAX);
    const uint32_t task = GM32(g, loader + 4u);
    /* mov eax,[eax+4]; test eax,eax; je -> mov al,1 (EAX = 1) ; else mov al,[eax+0Ch] (upper bytes keep the pointer) */
    const uint32_t eax = task ? ((task & 0xFFFFFF00u) | GM8(g, task + 0xCu)) : 1u;
    if ((eax & 0xFFu) == 0) {                              /* not done yet */
        if (!lw_active) {
            lw_active = 1; lw_t0 = lw_now_us(); lw_polls = 0; lw_sleeps = 0; lw_site = site;
            lw_fn = GM32(g, task + 4u); lw_arg = GM32(g, task + 8u);   /* the loader task {vtbl, fn, arg, done}: what is being loaded (menu stutter evidence, 2026-11-12) */
            if (lw_trace) lw_say("load %u begins (call site %#x)", sa2v_loadwait_loads + 1u, site);
        }
        lw_polls++;
        if (sa2v_loadwait_mode) {
            lw_sleeps++;
            sa2v_glue_sleep_ms(state, sa2v_loadwait_mode < 0 ? 0u : (unsigned)sa2v_loadwait_mode, site);
        }
    } else if (!lw_active) {
        sa2v_loadwait_instant++;                           /* done at the first poll (the loops poll once right after the start) */
    } else {
        const uint64_t dt = lw_now_us() - lw_t0;
        lw_active = 0;
        sa2v_loadwait_loads++; sa2v_loadwait_polls += lw_polls; sa2v_loadwait_sleeps += lw_sleeps; sa2v_loadwait_us += dt;
        char what[48] = "";
        /* task 0x428B60 (VERIFIED by disassembly): arg = { object*, param, result* }; it calls object->vtbl[2](param) and prints param
         * with the format at 0x8B7560, so param is the file name. Other tasks: the argument itself when it is a short printable string. */
        uint32_t str = lw_arg;
        if (lw_fn == 0x00428B60u && lw_arg > 0x00010000u && lw_arg < 0x1FFFFF00u) str = GM32(g, lw_arg + 4u);
        if (str > 0x00010000u && str < 0x1FFFFF00u) {
            const uint8_t *q = g + str; unsigned n = 0;
            while (n < sizeof what - 1 && q[n] >= 0x20 && q[n] < 0x7F) { what[n] = (char)q[n]; n++; }
            what[(n >= 3 && q[n] == 0) ? n : 0] = 0;
        }
        lw_say("load %u (loop %s, call site %#x): %.1f ms from the first unfinished poll, %u polls, %u %s (mode %d) task fn %08x arg %08x %s",
               sa2v_loadwait_loads, lw_site < 0x428740u ? "0x428470" : "0x428740", lw_site, (double)dt / 1000.0,
               lw_polls, lw_sleeps, sa2v_loadwait_mode < 0 ? "yields" : "sleeps", sa2v_loadwait_mode, (unsigned)lw_fn, (unsigned)lw_arg, what);
    }
    return gc_return(state, memory, eax);
}
