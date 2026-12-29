/* Guest-thread scheduler: one global lock (a baton), only one guest thread runs at a time (own-core mode: plus the
 * "own" threads, each on its own core; see sa2v_sched.c).
 *
 * Design from OpenSA2's runtime/sa2_threads.c/.h (GPL-3.0, (C) 2026 kittycache, decision "G1"): guest threads are
 * host threads, but exactly one of them runs lifted code; the baton is handed over only inside blocking calls
 * (waits, Sleep, yield, SuspendThread of self, thread exit). No preemption. The next thread is the next READY one
 * after the current in slot order (round-robin). Time is the runtime clock: with the default virtual clock it only
 * moves when every thread is blocked (the scheduler then jumps to the earliest deadline), so replays are
 * deterministic; with a real clock the scheduler really sleeps until the earliest deadline.
 * Rewritten here: no pthread in the core (a tiny platform layer, platform/sa2v_plat.h), per-thread host stack sizes
 * (the Vita has ~5 MiB for all host stacks), a timer thread for winmm timeSetEvent, FPSCR FZ/DN cleared per thread.
 *
 * Usage:   sa2v_sched_cfg c; sa2v_sched_cfg_default(&c); c.run = my_runner;
 *          sa2v_sched_init(&s, &rt, &c);            // installs rt->hooks.{block,wake,create_thread,...}
 *          sa2v_sched_attach_main(&s);              // the calling host thread becomes guest thread 0
 *          ...  or  sa2v_sched_run_main(&s, fn, arg)  to run thread 0 on a main_stack_bytes host stack.
 *          sa2v_sched_shutdown(&s);                 // ends every other guest thread (tests, process exit)
 */
#ifndef SA2V_SCHED_H
#define SA2V_SCHED_H
#include "sa2v_rt.h"
#include "sa2v_plat.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SA2V_STACK_MAIN_DEFAULT   (2u * 1024u * 1024u)
#define SA2V_STACK_WORKER_DEFAULT (256u * 1024u)
#define SA2V_GUEST_STACK_STRIDE   0x20000u    /* 128 KiB guest stack per worker slot (memlayout-01) */

typedef struct sa2v_sched sa2v_sched;

typedef struct {
    uint32_t main_stack_bytes;     /* host stack of guest thread 0 under run_main (default 2 MiB) */
    uint32_t worker_stack_bytes;   /* host stack of every other guest thread (default 256 KiB) */
    uint32_t guest_stack_base;     /* guest stacks: thread i (i>=1) has its top at base + i*stride */
    uint32_t guest_stack_stride;
    /* Run guest code on guest thread `thread`: call guest function `fn` with `nargs` stdcall arguments on the guest
     * stack ending at `guest_stack_top`, return EAX. Provided by the translator glue (tests: a C fake). */
    uint32_t (*run)(sa2v_rt *rt, unsigned thread, uint32_t guest_stack_top, uint32_t fn, unsigned nargs,
                    const uint32_t *args, void *ctx);
    void    *run_ctx;
    uint64_t max_idle_virtual_us;  /* virtual clock only: stop advancing time after this much total idle jump */
    int      native_sections;      /* 1: install hooks.leave/enter (slow file I/O runs while another guest thread runs) */
    /* Own-core mode (see "Own-core mode" in sa2v_sched.c). 1: the runtime lock is on from the start (hooks.rt_enter,
     * rt_exit, go_own installed) and threads that call go_own run on their own core. Needs the real clock. */
    int      own_threads;
    unsigned main_cores;           /* the guest main thread pins itself to these user cores at start (0 = any; run.cfg main_cores) */
    int own_prio;                  /* own threads set this priority when they leave the baton (0 = leave; run.cfg own_prio) */
    unsigned own_cores;            /* own threads pin themselves to these user cores (bit i = core i; 0 = leave) */
    unsigned baton_cores;          /* every other guest thread pins itself to these (0 = leave) */
    unsigned native_cores;         /* own-core mode: a baton thread that hands the baton on for a native section (file I/O)
                                    * runs it on these cores, then returns to baton_cores (0 = stay). Why: the baton holder
                                    * may busy-poll on the baton core for that very I/O, and equal Vita priorities are not
                                    * time-sliced (work/audio-freeze/RESULT.md, 2026-10-28 stall at frame 15314) */
    unsigned own_spin;             /* runtime lock busy: trylock this often (with a CPU pause) before sleeping (0 = sleep) */
    int native_boost;              /* own-core mode: a baton thread that hands the baton on for a native section (file I/O)
                                    * runs it this many priority steps more urgent than its own (Vita: number - N), then
                                    * returns to its priority before it takes the baton back (0 = off; run.cfg native_boost).
                                    * Why: on the baton core it then preempts a holder that busy-polls for that very read
                                    * instead of waiting behind it (work/livelock2/RESULT.md); never above cfg.own_prio */
    /* own-core mode, per-thread placement (NULL = every own thread gets own_cores / own_prio, as before). Called by the
     * thread itself when it becomes an own thread; may set *core (0..3, pinned with sa2v_plat_set_affinity, so user core
     * 3 works; -1 = use own_cores) and *prio (> 0 = this priority; 0 = use own_prio). run.cfg own_core_of= / own_prio_of= */
    void (*own_place)(unsigned thread, int *core, int *prio);
    int wait_release;              /* own-core mode: sa2v_sched_wait_release may drop the runtime lock around host waits
                                    * (run.cfg rl_wait_release=1; 0 = never) */
    unsigned rl_handoff_us;        /* own-core mode: run.cfg rl_handoff=US, 0 = off (see sa2v_sched.rl_handoff_us) */
    int own_diag;                  /* own-core mode: per own thread record the core at each wake, migrations, the longest
                                    * run between blocks and how late timed waits (Sleep) resume (run.cfg own_diag=1) */
    /* own-core mode, live kind switch (sa2v_sched_request_kind): called by the switching thread itself, under the runtime
     * lock, when it has just become an own thread (own = 1) or a baton thread again (0): the glue flips its per-thread
     * own state (lookup cache, preemption, profiler) to match. NULL = nothing to tell. */
    void (*own_switched)(unsigned thread, int own);
} sa2v_sched_cfg;

enum { SA2V_TS_FREE = 0, SA2V_TS_READY, SA2V_TS_RUNNING, SA2V_TS_BLOCKED, SA2V_TS_DONE,
       SA2V_TS_NATIVE };                   /* in a native section (hooks.leave): runs host code without the baton */

typedef struct {
    uint8_t  state, internal, has_deadline;
    int      reason;                       /* SA2V_WAKE_* the last block ended with */
    int      wkind; uint32_t wkey;         /* what it waits for */
    uint64_t deadline_us;
    uint32_t susp;                         /* SuspendThread count */
    volatile int want_back;                /* NATIVE thread finished its host work and waits for the baton (atomic) */
    int      kept;                         /* leave() found nobody to run: the thread kept the baton */
    uint32_t start, param, exit_code, handle, host_stack;
    uint64_t run_us; uint32_t runs;        /* time holding the baton (profiling) and how often it got it; own threads:
                                            * time not blocked, and how often it woke up */
    uint8_t  own;
    uint8_t  native_moved;                 /* own-core mode: in a native section on cfg.native_cores (restore at enter) */
    int      native_prio;                  /* own-core mode: in a native section with cfg.native_boost: the priority to restore (0 = none) */                          /* own-core thread: runs without the baton, blocks on its own semaphore */
    int      rl_depth, rl_saved;           /* own-core mode: runtime lock nesting of this thread (only it touches them) */
    uintptr_t rl_tp;                       /* rl_wait_release: sa2v_self_tp() of the host thread while it holds the runtime lock as this slot, else 0 */
    uint64_t own_since;                    /* own thread: running since (wall clock) */
    uint64_t cpu_us;                       /* own-core mode: the host thread's CPU time, sampled when it blocks or ends */
    uint64_t rl_wait_us;                   /* own-core mode: time spent waiting for the runtime lock */
    /* cfg.own_diag only (own threads): wakes per user core, core changes between wakes, longest run between two blocks,
     * timed waits that resumed > 5 / > 20 ms after their deadline and the worst lateness (starved on its core) */
    uint32_t cpu_hist[4], migr, late5, late20, run_max_us, late_max_us; int8_t last_cpu;
    uint32_t rlw_n10, rlw_n40, rlw_max_us; /* runtime-lock waits (rl_slow) >= 10 ms / >= 40 ms and the longest (2026-11-27 dips: audio underruns during loads) */
    int      place_core, place_prio;       /* own thread: where cfg.own_place / own_cores put it (-1 / 0 = default) */
    /* wait accounting (profiling; wall time from the block until the thread runs again, incl. waiting for the baton):
     * index SA2V_SW_* below */
    uint64_t wait_us[8]; uint32_t waits[8];
    /* live kind switch (sa2v_sched_request_kind): 0 none, else bits 0-1 = 1 become own / 2 become a baton thread, bits
     * 4-7 = core + 1 (0 = cfg.own_cores), bits 8-19 = priority (0 = cfg.own_prio); one atomic word, taken over (exchanged
     * with 0) by the thread itself at its next switch point (end of a block, under the runtime lock) */
    int      kind_req;
    int      baton_prio;                   /* priority it had as a baton thread before a live switch to own (restored) */
    uint32_t kind_switches;                /* live switches done */
    uint64_t brun_us;                      /* time holding the BATON only (run_us also counts own time): BENCH other_baton_threads */
    uint32_t wseq;                         /* order of the current block (CS handoff picks the oldest waiter) */
    sa2v_plat_sem sem;
    int      sem_live;
} sa2v_sthread;

typedef struct { sa2v_sched *s; unsigned idx; } sa2v_targ;
/* wait kinds of sa2v_sthread.wait_us: 0 yield (Sleep(0)/Present), 1 event, 2 critical section, 3 thread handle, 4 Sleep(n),
 * 5 timer, 6 WaitForMultipleObjects, 7 native section (file I/O without the baton) */
enum { SA2V_SW_YIELD = 0, SA2V_SW_NATIVE = 7 };
/* thread 0's waits by (kind, key, guest caller): where the main thread blocks and on what (sa2v_sched_wait_keys) */
#define SA2V_SCHED_WKEYS 24u
typedef struct { uint32_t key, caller, owner, n; uint8_t kind; uint64_t us;
                 uint32_t owner_blocked;   /* CS waits that began while the owner was itself blocked (it holds the CS while it waits) */
                 uint8_t owner_slot, owner_wkind; } sa2v_sched_wkey;

struct sa2v_sched {
    sa2v_rt *rt;
    sa2v_sched_cfg cfg;
    sa2v_sthread t[SA2V_MAX_THREADS];
    sa2v_targ targ[SA2V_MAX_THREADS];      /* start argument of each slot's host thread */
    uint32_t next_tid;
    uint32_t next_stack_bytes;             /* one-shot override of worker_stack_bytes for the next CreateThread */
    int      timer_thread;                 /* slot of the timer thread, 0 = none yet */
    int      killing;
    sa2v_plat_sem kill_ack, main_done;
    uint64_t idle_total_us;
    /* statistics */
    uint32_t switches, idle_jumps, created, reused, native_sections, native_kept, native_moves, native_boosts;
    uint64_t run_since;                    /* when the current baton holder got it */
    uint64_t idle_real_us, idle_native_us; /* every guest thread blocked (real clock) / waiting for a native section */
    /* own-core mode */
    int      rl_on;                        /* the runtime lock is in use */
    sa2v_plat_mutex rl;
    int      holder;                       /* the baton holder, -1 = none (every baton thread blocked); rt->cur is the
                                            * thread inside the runtime instead */
    uint32_t own_count, rl_contended, rl_slept, parks, own_wakes;
    uint32_t kind_switches;                /* live kind switches done (sa2v_sched_request_kind), all threads */
    int      wait_release; uint32_t wait_releases;   /* cfg.wait_release copy; host waits run without the runtime lock */
    sa2v_sched_wkey wkeys[SA2V_SCHED_WKEYS]; uint32_t wkeys_lost;   /* thread 0 only (see above) */
    uint64_t native_t0[SA2V_MAX_THREADS];  /* native section start per thread (wait accounting) */
    uint32_t wseq_next;
    unsigned rl_spin;
    /* rl_handoff (run.cfg rl_handoff=US, default 0 = off): a baton thread that releases the runtime lock while an own thread sleeps in the kernel on it
     * waits (<= US microseconds) until that thread has taken it, instead of re-taking it first (LwMutex barging). Counters: handoffs, timeouts, spin us. */
    volatile int rl_sleepers; unsigned rl_handoff_us; uint32_t rlh_n, rlh_to; uint64_t rlh_us;
    int      main_result;
    int      (*main_fn)(void *); void *main_arg;
};

void sa2v_sched_cfg_default(sa2v_sched_cfg *c);
void sa2v_sched_init(sa2v_sched *s, sa2v_rt *rt, const sa2v_sched_cfg *c);
void sa2v_sched_attach_main(sa2v_sched *s);                 /* calling host thread = guest thread 0 */
int  sa2v_sched_run_main(sa2v_sched *s, int (*fn)(void *), void *arg);   /* thread 0 on a main_stack_bytes stack */
void sa2v_sched_shutdown(sa2v_sched *s);
uint32_t sa2v_sched_guest_stack_top(const sa2v_sched *s, unsigned thread);
int  sa2v_sched_live_threads(const sa2v_sched *s);          /* threads not FREE/DONE */
/* own-core mode: account the calling thread's CPU time now (the app's end-of-run report; own threads also do it
 * whenever they block) */
void sa2v_sched_sample_cpu(sa2v_sched *s, unsigned thread);
typedef struct { int depth; unsigned slot; void *state; uint32_t cur_slot, cur_caller; uint8_t *mem; } sa2v_sched_saved;
/* own-core mode: guest thread `caller` (the calling host thread's slot, or SA2V_SCHED_FOREIGN for a host thread that is no
 * guest thread; it takes the runtime lock, recursively) asks guest
 * thread `thread` (not 0, not the caller) to become an own thread (own = 1; on user core `core` 0..3 or -1 =
 * cfg.own_cores, priority `prio` > 0 or 0 = cfg.own_prio) or a baton thread again (own = 0). Any thread may call it at any
 * time; the thread switches itself at its next switch point (when one of its blocks ends: Sleep, wait, critical section,
 * SuspendThread of itself), so it never changes kind inside guest code. Returns 0 requested, 1 already of that kind
 * (nothing to do), -1 refused (not own-core mode, thread 0, the timer thread, or not a live guest thread). */
#define SA2V_SCHED_FOREIGN 0xFFFFFFFFu   /* request_kind caller that is not a guest thread (host tools, tests) */
/* The ADX filesystem server (start 0x7C5910, cri_own bit 0) can deadlock stage loading when it owns a
 * separate core on Vita. Hardware A/B: masks 1 and 3 freeze before the first stage frame; masks 0 and 2 run.
 * Keep the Sofdec bit available, but force ADX FS to the main/core-0 baton path. */
extern int sa2v_cri_own_force;   /* run.cfg cri_own_force=1 (DIAGNOSTIC ONLY, default 0): lift the clamp below to reproduce the ADX FS freeze */
static inline int sa2v_sched_cri_own_effective_mask(int requested) {
    return requested < 0 ? requested : sa2v_cri_own_force ? requested : requested & ~1;
}
int  sa2v_sched_request_kind(sa2v_sched *s, unsigned caller, unsigned thread, int own, int core, int prio);
int  sa2v_sched_holds_lock(const sa2v_sched *s);                        /* this host thread holds the runtime lock (wait_release mode) */
int  sa2v_sched_wait_release(sa2v_sched *s, sa2v_sched_saved *sv);       /* see sa2v_sched.c; 1 = released */
void sa2v_sched_wait_reacquire(sa2v_sched *s, const sa2v_sched_saved *sv);

#ifdef __cplusplus
}
#endif
#endif
