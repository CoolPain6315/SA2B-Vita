/* Guest-thread scheduler, see sa2v_sched.h. Design after OpenSA2 sa2_threads.c (GPL-3.0, (C) 2026 kittycache). */
#include "sa2v_sched.h"
#include "sa2v_tp.h"
#include <string.h>
/* r24x3 (runtime/native/sa2v_r24x.h): before this thread lets another run guest code, the x87 flag bits the fast PC24 rounding
 * moved out of the FPSCR go back into it (the view FPSCR | shadow stays per thread). Weak: absent when r24x is not linked. */
extern void sa2v_r24x_fold(void) __attribute__((weak));
#define R24X_FOLD() do { if (sa2v_r24x_fold) sa2v_r24x_fold(); } while (0)
extern void sa2v_r24x_own_set(int) __attribute__((weak));   /* own-core threads never run the r24x fast clone (its state is per baton) */
#define R24X_OWN(v) do { if (sa2v_r24x_own_set) sa2v_r24x_own_set(v); } while (0)

#define INF 0xFFFFFFFFu
#define NONE (-1)

static sa2v_sched *S(sa2v_rt *rt) { return (sa2v_sched *)rt->hooks.ctx; }

/* ------------------------------------------------------------------------------------ own-core mode
 * cfg.own_threads = 1. Two kinds of guest threads:
 *   - baton threads (all by default): exactly as above, one of them (s->holder) runs guest code at a time;
 *   - own threads (a thread that called hooks.go_own at its start, e.g. the CRI sound server): run guest code at any
 *     time on their own core, like on a multi-core PC. They block on their own semaphore and are never scheduled.
 * Shared runtime state (handles, critical sections, heap, COM/D3D9/audio objects, the thread table) is guarded by ONE
 * runtime lock (s->rl): every entry into the runtime from guest code takes it (hooks.rt_enter/rt_exit, recursive per
 * thread); rt->cur is the thread holding it. Every wait releases it completely and retakes it afterwards. So the
 * kernel32 sync shims (critical sections, events, Interlocked*, waits) become real cross-core primitives without any
 * change: their check-and-modify runs under the lock and a wait parks on a semaphore.
 * Baton handover is unchanged except for idleness: when no baton thread is READY the baton has no holder (holder =
 * NONE) and each blocked baton thread waits on its semaphore until its own deadline (it is its own timekeeper, instead
 * of the holder sleeping in idle_wait). Whoever makes a baton thread READY while there is no holder (a wake from an
 * own thread, a deadline, a new thread, a native section ending) hands it the baton at once (made_ready).
 * Needs the real clock (deadlines are compared with sa2v_now_us; timed semaphore waits are real time). */
/* contended: the holder is usually in a short import on another core, so spin on trylock for a few microseconds
 * before sleeping in the kernel (a sleeping waiter costs two kernel transitions and a wake-up latency) */
/* gxm_plock=1 (ce60-offload 2026-12-05): called on the blocking paths (contended runtime lock, every sched_block wait) BEFORE the
 * thread can sleep, so a thread that keeps a lock across calls (the GXM producer lock's owner fast path: main.c sets this to
 * sa2v_gfx_thread_owner_release, a no-op for other threads) gives it back first. The Vita freeze it fixes (neon25b-plock1-ng):
 * the main thread kept the producer lock while it waited for the loader thread, which waited for that lock in a D3DX call. */
void (*volatile sa2v_sched_block_hook)(void);
uint32_t sa2v_sched_block_hook_n;
#define BLOCK_HOOK() do { void (*h_)(void) = sa2v_sched_block_hook; if (h_) { h_(); __atomic_fetch_add(&sa2v_sched_block_hook_n, 1u, __ATOMIC_RELAXED); } } while (0)
static void rl_slow(sa2v_sched *s, unsigned me) {
    BLOCK_HOOK();
    const uint64_t t0 = sa2v_plat_mono_us();
    int got = 0;
    for (unsigned i = 0; i < s->rl_spin && !got; i++) {
#if defined(__arm__)
        __asm__ volatile("yield");
#elif defined(__x86_64__) || defined(__i386__)
        __asm__ volatile("pause");
#endif
        got = sa2v_plat_mutex_trylock(&s->rl);
    }
    if (!got) {
        __atomic_add_fetch(&s->rl_sleepers, 1, __ATOMIC_RELAXED);
        sa2v_plat_mutex_lock(&s->rl); s->rl_slept++;
        __atomic_sub_fetch(&s->rl_sleepers, 1, __ATOMIC_RELAXED);
    }
    s->rl_contended++;
    const uint64_t dt = sa2v_plat_mono_us() - t0;
    sa2v_sthread *const th = &s->t[me];
    th->rl_wait_us += dt;
    if (dt >= 10000u) { th->rlw_n10++; if (dt >= 40000u) th->rlw_n40++; }
    if (dt > th->rlw_max_us) th->rlw_max_us = (uint32_t)dt;
}
/* sa2v_sched_wait_release (run.cfg rl_wait_release=1): which slot THIS host thread holds the runtime lock as (-1 = none);
 * maintained only when that mode is on, so the default path is unchanged */
/* (was a __thread int: with arm-vita-eabi-gcc every access is a __emutls_get_address call, ~100 instructions + a dmb, twice per
 * runtime-lock take/release at depth 0. Now one plain store of sa2v_self_tp() into the slot's own record; the lookup of "my
 * slot" scans the thread table and only runs in the GXM producer's blocking waits.) */
static int rl_my_slot(const sa2v_sched *s) {
    const uintptr_t me = sa2v_self_tp();
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) if (s->t[i].rl_tp == me) return (int)i;
    return -1;
}
int sa2v_rl_holder_tag;                                   /* rl_diag: (slot << 24) of the last taker; the glue adds the thunk */
static int rl_lock(sa2v_sched *s, unsigned me) {   /* 1 = the lock was busy */
    sa2v_sthread *t = &s->t[me];
    int c = 0;
    if (t->rl_depth++ == 0) {
        if (!sa2v_plat_mutex_trylock(&s->rl)) { rl_slow(s, me); c = 1; }
        if (s->wait_release) t->rl_tp = sa2v_self_tp();
        __atomic_store_n(&sa2v_rl_holder_tag, (int)(me << 24), __ATOMIC_RELAXED);
    }
    s->rt->cur = me;
    return c;
}
/* rl_handoff: see sa2v_sched.h. Only a baton thread waits (the starved ones are the own sound / CRI threads); bounded, so it can never deadlock. */
static __attribute__((noinline)) void rl_handoff(sa2v_sched *s, unsigned me) {
    if (s->t[me].own) return;
    const int w = __atomic_load_n(&s->rl_sleepers, __ATOMIC_RELAXED);
    if (w <= 0) return;
    const uint64_t t0 = sa2v_plat_mono_us(); uint64_t now = t0;
    while (__atomic_load_n(&s->rl_sleepers, __ATOMIC_RELAXED) >= w && now - t0 < s->rl_handoff_us) {
#if defined(__arm__)
        __asm__ volatile("yield");
#endif
        now = sa2v_plat_mono_us();
    }
    __atomic_add_fetch(&s->rlh_n, 1, __ATOMIC_RELAXED);
    if (__atomic_load_n(&s->rl_sleepers, __ATOMIC_RELAXED) >= w) __atomic_add_fetch(&s->rlh_to, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&s->rlh_us, now - t0, __ATOMIC_RELAXED);
}
static void rl_unlock(sa2v_sched *s, unsigned me) {
    if (--s->t[me].rl_depth == 0) {
        R24X_FOLD(); if (s->wait_release) s->t[me].rl_tp = 0; sa2v_plat_mutex_unlock(&s->rl);
        if (__builtin_expect(s->rl_handoff_us != 0, 0) && __atomic_load_n(&s->rl_sleepers, __ATOMIC_RELAXED) > 0) rl_handoff(s, me);
    }
}
/* rl_hold_diag (tools/x87sem/glue sa2v_glue_hold_diag): the time each slot spent with the lock DROPPED inside a runtime call (Sleep, waits, native file
 * sections), so a call's lock hold = its wall time minus this. Only maintained while sa2v_rl_hold_diag != 0 (set by the glue). */
int sa2v_rl_hold_diag; uint64_t sa2v_rl_dropped_us[SA2V_MAX_THREADS]; static uint64_t rl_drop_t0[SA2V_MAX_THREADS];
static int rl_drop(sa2v_sched *s, unsigned me) {         /* release completely; returns the depth to restore */
    const int d = s->t[me].rl_depth;
    if (d) { R24X_FOLD(); s->t[me].rl_depth = 0; if (s->wait_release) s->t[me].rl_tp = 0;
             if (__builtin_expect(sa2v_rl_hold_diag, 0)) rl_drop_t0[me] = sa2v_plat_mono_us();
             sa2v_plat_mutex_unlock(&s->rl); }
    return d;
}
static void rl_take(sa2v_sched *s, unsigned me, int d) {
    if (!d) return;
    if (!sa2v_plat_mutex_trylock(&s->rl)) rl_slow(s, me);
    if (__builtin_expect(sa2v_rl_hold_diag, 0) && rl_drop_t0[me]) { sa2v_rl_dropped_us[me] += sa2v_plat_mono_us() - rl_drop_t0[me]; rl_drop_t0[me] = 0; }
    s->t[me].rl_depth = d; s->rt->cur = me;
    if (s->wait_release) s->t[me].rl_tp = sa2v_self_tp();
    __atomic_store_n(&sa2v_rl_holder_tag, (int)(me << 24), __ATOMIC_RELAXED);
}
/* GIL-style release around a host wait that needs no runtime state (run.cfg rl_wait_release=1; the GXM producer's waits
 * for ring space / a fence / the previous frame inside locked D3D9 calls). If this host thread holds the runtime lock,
 * drop it completely and save what other threads' runtime entries overwrite (rt->cur via rl_take, rt->state, cur_slot,
 * cur_caller, mem); the baton is NOT handed on (no baton thread runs guest code meanwhile: the guest-visible schedule is
 * unchanged), so only own threads (which never call D3D9) can enter the runtime in the window. Returns 1 if released. */
int sa2v_sched_holds_lock(const sa2v_sched *s) { return s->wait_release && rl_my_slot(s) >= 0; }
int sa2v_sched_wait_release(sa2v_sched *s, sa2v_sched_saved *sv) {
    sv->depth = 0;
    const int my = s->wait_release ? rl_my_slot(s) : -1;
    if (my < 0) return 0;
    const unsigned me = (unsigned)my;
    sa2v_rt *rt = s->rt;
    sv->slot = me; sv->state = rt->state; sv->cur_slot = rt->cur_slot; sv->cur_caller = rt->cur_caller; sv->mem = rt->mem;
    sv->depth = rl_drop(s, me);
    s->wait_releases++;
    return sv->depth != 0;
}
void sa2v_sched_wait_reacquire(sa2v_sched *s, const sa2v_sched_saved *sv) {
    if (!sv->depth) return;
    sa2v_rt *rt = s->rt;
    rl_take(s, sv->slot, sv->depth);
    rt->state = sv->state; rt->cur_slot = sv->cur_slot; rt->cur_caller = sv->cur_caller; rt->mem = sv->mem;
}
static void hk_rt_enter(sa2v_rt *rt, unsigned slot) { if (slot < SA2V_MAX_THREADS) rl_lock(S(rt), slot); }
static int hk_rt_enter_c(sa2v_rt *rt, unsigned slot) { return slot < SA2V_MAX_THREADS ? rl_lock(S(rt), slot) : 0; }
static void hk_rt_exit(sa2v_rt *rt, unsigned slot) { if (slot < SA2V_MAX_THREADS) rl_unlock(S(rt), slot); }
static void own_account(sa2v_sched *s, sa2v_sthread *t) {   /* an own thread stops running (blocks or ends) */
    const uint64_t now = sa2v_plat_mono_us();
    if (t->own_since) { t->run_us += now - t->own_since;
        if (s->cfg.own_diag && now - t->own_since > t->run_max_us) t->run_max_us = (uint32_t)(now - t->own_since); }
    t->own_since = 0;
    t->cpu_us = sa2v_plat_thread_cpu_us();
    (void)s;
}
void sa2v_sched_sample_cpu(sa2v_sched *s, unsigned thread) { if (thread < SA2V_MAX_THREADS) s->t[thread].cpu_us = sa2v_plat_thread_cpu_us(); }

void sa2v_sched_cfg_default(sa2v_sched_cfg *c) {
    memset(c, 0, sizeof *c);
    c->main_stack_bytes = SA2V_STACK_MAIN_DEFAULT;
    c->worker_stack_bytes = SA2V_STACK_WORKER_DEFAULT;
    c->guest_stack_base = SA2V_TSTACK_BASE - SA2V_GUEST_STACK_STRIDE;   /* thread 1's slot starts at TSTACK_BASE */
    c->guest_stack_stride = SA2V_GUEST_STACK_STRIDE;
    c->max_idle_virtual_us = 3600ull * 1000000ull;
}

uint32_t sa2v_sched_guest_stack_top(const sa2v_sched *s, unsigned thread) {
    return s->cfg.guest_stack_base + (thread + 1u) * s->cfg.guest_stack_stride;   /* top of slot `thread` */
}
int sa2v_sched_live_threads(const sa2v_sched *s) {
    int n = 0;
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) if (s->t[i].state != SA2V_TS_FREE && s->t[i].state != SA2V_TS_DONE) n++;
    return n;
}

/* ------------------------------------------------------------------------------------ choosing the next thread */
static int idle_wait(sa2v_sched *s, uint64_t delta_us) {
    sa2v_rt *rt = s->rt;
    if (!rt->clock.now_us) {                       /* virtual clock: jump */
        if (s->idle_total_us + delta_us > s->cfg.max_idle_virtual_us) return -1;
        s->idle_total_us += delta_us;
        sa2v_clock_advance_us(rt, delta_us);
    } else {
        const uint64_t t0 = sa2v_plat_mono_us();
        sa2v_plat_sleep_us(delta_us);
        s->idle_real_us += sa2v_plat_mono_us() - t0;
    }
    s->idle_jumps++;
    return 0;
}

/* The next thread to run, starting the search after `me` (me last). Handles timeouts and idle time.
 * Returns the slot, or -1 when nothing can ever run (deadlock). */
static int choose(sa2v_sched *s, unsigned me) {
    sa2v_rt *rt = s->rt;
    for (;;) {
        const uint64_t now = sa2v_now_us(rt);
        int native = 0;                            /* threads in a native section: they come back by themselves */
        for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) {
            sa2v_sthread *t = &s->t[i];
            if (t->state != SA2V_TS_NATIVE || t->own) continue;
            if (__atomic_load_n(&t->want_back, __ATOMIC_ACQUIRE)) { t->want_back = 0; t->state = SA2V_TS_READY; }
            else native++;
        }
        for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) {
            sa2v_sthread *t = &s->t[i];
            if (t->own) continue;                  /* own threads keep their own time */
            if (t->state == SA2V_TS_BLOCKED && t->has_deadline && t->deadline_us <= now) {
                t->state = SA2V_TS_READY; t->has_deadline = 0; t->reason = SA2V_WAKE_TIMEOUT;
            }
        }
        for (unsigned k = 1; k <= SA2V_MAX_THREADS; k++) {
            unsigned i = (me + k) % SA2V_MAX_THREADS;
            if (s->t[i].state == SA2V_TS_READY && s->t[i].susp == 0 && !s->t[i].own) return (int)i;
        }
        if (s->rl_on) return NONE;                 /* own-core mode: the caller parks; nobody holds the baton */
        int found = 0; uint64_t best = 0;
        for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) {
            const sa2v_sthread *t = &s->t[i];
            if (t->state == SA2V_TS_BLOCKED && t->has_deadline && (!found || t->deadline_us < best)) { best = t->deadline_us; found = 1; }
        }
        if (native) {                              /* wait for a native section to end (or the next deadline) */
            uint64_t d = found && best > now ? best - now : 1;
            const uint64_t t0 = sa2v_plat_mono_us();
            sa2v_plat_sleep_us(d < 200 ? d : 200);
            s->idle_native_us += sa2v_plat_mono_us() - t0;
            continue;
        }
        if (!found) return -1;
        if (idle_wait(s, best > now ? best - now : 1) < 0) return -1;
    }
}

/* the baton goes from rt->cur to `next`: account the holder's time, then hand over (called on the leaving thread) */
static void baton_to(sa2v_sched *s, unsigned next) {
    sa2v_rt *rt = s->rt;
    R24X_FOLD();
    const uint64_t now = sa2v_plat_mono_us();
    const int h = s->rl_on ? s->holder : (int)rt->cur;
    if (s->run_since && h >= 0) { s->t[h].run_us += now - s->run_since; s->t[h].brun_us += now - s->run_since; }
    s->run_since = now; s->t[next].runs++;
    s->switches++;
    s->t[next].state = SA2V_TS_RUNNING;
    s->holder = (int)next;
    if (!s->rl_on) rt->cur = next;                 /* own-core mode: rt->cur follows the runtime lock instead */
}
/* own-core mode: no baton thread can run now */
static void baton_none(sa2v_sched *s) {
    R24X_FOLD();
    const uint64_t now = sa2v_plat_mono_us();
    if (s->run_since && s->holder >= 0) { s->t[s->holder].run_us += now - s->run_since; s->t[s->holder].brun_us += now - s->run_since; }
    s->run_since = 0; s->holder = NONE;
}
/* own-core mode: thread i just became READY (wake, new thread, resume). An own thread is told through its semaphore;
 * a baton thread gets the baton at once when nobody holds it (else the holder's next choose() finds it). */
static void made_ready(sa2v_sched *s, unsigned i) {
    sa2v_sthread *t = &s->t[i];
    if (t->own) { sa2v_plat_sem_post(&t->sem); return; }
    if (s->holder == NONE && t->state == SA2V_TS_READY && t->susp == 0) { baton_to(s, i); sa2v_plat_sem_post(&t->sem); }
}
static void killed(sa2v_sched *s) { sa2v_plat_sem_post(&s->kill_ack); sa2v_plat_thread_exit(); }
/* own-core mode: a baton thread that is not the holder waits (runtime lock released) until it is handed the baton.
 * Called and returns with the runtime lock held. Semaphore posts are only hints: the holder field decides. */
static void park(sa2v_sched *s, unsigned me) {
    sa2v_sthread *t = &s->t[me];
    s->parks++;
    while (s->holder != (int)me) {
        if (s->holder == NONE) {                   /* nobody runs: look for work (deadlines that passed) ourselves */
            int i = choose(s, me);
            if (i >= 0) { baton_to(s, (unsigned)i); if ((unsigned)i == me) break; sa2v_plat_sem_post(&s->t[i].sem); }
        }
        const uint64_t now = sa2v_now_us(s->rt);
        const int timed = t->state == SA2V_TS_BLOCKED && t->has_deadline && t->deadline_us > now;
        const uint64_t wait = timed ? t->deadline_us - now : 0;
        const int d = rl_drop(s, me);
        if (timed) sa2v_plat_sem_wait_us(&t->sem, wait); else sa2v_plat_sem_wait(&t->sem);
        if (s->killing) killed(s);
        rl_take(s, me, d);
    }
}
/* cfg.own_diag: which core the own thread resumed on, and how late a timed wait resumed (the thread was READY but its
 * core ran something else: starvation by an equal or more urgent thread). Own thread data: only it writes these. */
static void own_diag_wake(sa2v_sched *s, sa2v_sthread *t) {
    const int c = sa2v_plat_cpu_id();
    if (c >= 0 && c < 4) { t->cpu_hist[c]++; if (t->last_cpu >= 0 && t->last_cpu != c) t->migr++; t->last_cpu = (int8_t)c; }
    if (t->reason == SA2V_WAKE_TIMEOUT && t->deadline_us) {
        const uint64_t now = sa2v_now_us(s->rt);
        if (now > t->deadline_us) {
            const uint64_t late = now - t->deadline_us;
            if (late > 5000u) t->late5++;
            if (late > 20000u) t->late20++;
            if (late > t->late_max_us) t->late_max_us = (uint32_t)late;
        }
    }
}
/* own-core mode: an own thread waits (kind/key/ms as hooks.block) until a wake or its deadline */
static int own_block(sa2v_sched *s, unsigned me, int kind, uint32_t key, uint32_t ms) {
    sa2v_sthread *t = &s->t[me];
    if (kind == SA2V_WAIT_SLEEP && ms == 0) {      /* yield: other threads may take the runtime lock */
        const int d = rl_drop(s, me); sa2v_plat_sleep_us(0); rl_take(s, me, d);
        return SA2V_WAKE_TIMEOUT;
    }
    own_account(s, t);
    t->state = SA2V_TS_BLOCKED; t->wkind = kind; t->wkey = key; t->reason = SA2V_WAKE_SIGNAL; t->wseq = ++s->wseq_next;
    t->has_deadline = ms != INF;
    if (t->has_deadline) t->deadline_us = sa2v_now_us(s->rt) + (uint64_t)ms * 1000u;
    while (t->state != SA2V_TS_READY) {
        const uint64_t now = sa2v_now_us(s->rt);
        if (t->has_deadline && t->deadline_us <= now) { t->has_deadline = 0; t->reason = SA2V_WAKE_TIMEOUT; break; }
        const int timed = t->has_deadline; const uint64_t wait = timed ? t->deadline_us - now : 0;   /* read under the lock */
        const int d = rl_drop(s, me);
        if (timed) sa2v_plat_sem_wait_us(&t->sem, wait); else sa2v_plat_sem_wait(&t->sem);
        if (s->killing) killed(s);
        rl_take(s, me, d);
    }
    t->state = SA2V_TS_RUNNING; t->runs++; s->own_wakes++;
    t->own_since = sa2v_plat_mono_us();
    if (s->cfg.own_diag) own_diag_wake(s, t);
    return t->reason;
}

/* ------------------------------------------------------------------------------------ live kind switch
 * sa2v_sched_request_kind (run.cfg cri_own / ab_live): a baton thread becomes an own thread or back, by itself, at a switch
 * point = the end of one of its blocks, holding the runtime lock and (baton thread) the baton, outside guest code. The
 * baton -> own step is hk_go_own's (hand the baton on, then run on the own core); own -> baton becomes READY and waits to
 * be handed the baton like any baton thread (park), so it never runs guest code alongside the holder. */
static void place_own(sa2v_sched *s, sa2v_sthread *t, int core, int prio) {
    /* 2026-11-15: user core 3 exists only with CapUnlocker or a development-mode kernel (retail-cp). On a plain retail Vita the
     * kernel refuses the mask; the thread then kept its baton affinity (core 0) at an own priority above main's and could starve
     * the game thread (the 11-10 City Escape freeze pattern). A refused core falls back to the own cores (place_core -1 in OWNT). */
    if (core >= 0 && core <= 3 && sa2v_plat_set_affinity(1u << core) < 0) core = -1;
    t->place_core = core; t->place_prio = prio; t->last_cpu = -1;
    if (core < 0 && s->cfg.own_cores) sa2v_plat_set_cores(s->cfg.own_cores);
    if (prio > 0) sa2v_plat_set_prio(prio);
    else if (s->cfg.own_prio) sa2v_plat_set_prio(s->cfg.own_prio);
}
static void kind_to_own(sa2v_sched *s, unsigned me, int core, int prio) {
    sa2v_sthread *t = &s->t[me];
    if (t->own || s->holder != (int)me) return;    /* only the baton holder (it is: it just got the baton back) */
    t->baton_prio = sa2v_plat_get_prio();
    t->own = 1; s->own_count++; t->kind_switches++; s->kind_switches++;
    R24X_OWN(1);
    int next = choose(s, me);                      /* hand the baton on (never to me: I am RUNNING) */
    if (next >= 0) { baton_to(s, (unsigned)next); sa2v_plat_sem_post(&s->t[next].sem); } else baton_none(s);
    t->state = SA2V_TS_RUNNING; t->runs++;
    t->own_since = sa2v_plat_mono_us();
    if (s->cfg.own_switched) s->cfg.own_switched(me, 1);
    place_own(s, t, core, prio);
}
static void park(sa2v_sched *s, unsigned me);
static void kind_to_baton(sa2v_sched *s, unsigned me) {
    sa2v_sthread *t = &s->t[me];
    if (!t->own) return;
    own_account(s, t);
    t->own = 0; s->own_count--; t->kind_switches++; s->kind_switches++;
    R24X_OWN(0);
    if (s->cfg.own_switched) s->cfg.own_switched(me, 0);
    sa2v_plat_set_cores(s->cfg.baton_cores ? s->cfg.baton_cores : 7u);
    if (t->baton_prio > 0) sa2v_plat_set_prio(t->baton_prio);
    t->place_core = -1; t->place_prio = 0;
    t->state = SA2V_TS_READY; t->has_deadline = 0; t->reason = SA2V_WAKE_SIGNAL;
    if (s->holder == NONE) baton_to(s, me);        /* nobody runs guest code: take the baton now */
    else park(s, me);                              /* the holder's next scheduling decision hands it over */
}
/* the calling thread `me` (runtime lock held, outside guest code, its block just ended) applies a pending request */
static void kind_point(sa2v_sched *s, unsigned me) {
    sa2v_sthread *t = &s->t[me];
    if (!__atomic_load_n(&t->kind_req, __ATOMIC_RELAXED)) return;
    const int r = __atomic_exchange_n(&t->kind_req, 0, __ATOMIC_ACQ_REL);
    if ((r & 3) == 1 && !t->own) kind_to_own(s, me, ((r >> 4) & 15) - 1, (r >> 8) & 0xFFF);
    else if ((r & 3) == 2 && t->own) kind_to_baton(s, me);
}
int sa2v_sched_request_kind(sa2v_sched *s, unsigned caller, unsigned thread, int own, int core, int prio) {
    const int foreign = caller == SA2V_SCHED_FOREIGN;
    if (!s->rl_on || (!foreign && caller >= SA2V_MAX_THREADS) || thread == 0 || thread >= SA2V_MAX_THREADS || thread == caller) return -1;
    if (own && (core < -1 || core > 3 || prio < 0 || prio > 0xFFF)) return -1;
    if (foreign) sa2v_plat_mutex_lock(&s->rl);     /* a host thread that is no guest thread: never holds it otherwise */
    else rl_lock(s, caller);                       /* recursive: the caller may be inside a runtime call already */
    sa2v_sthread *t = &s->t[thread];
    int ret;
    if (t->state == SA2V_TS_FREE || t->state == SA2V_TS_DONE || t->internal || (int)thread == s->timer_thread) ret = -1;
    else if (!!t->own == !!own) { __atomic_store_n(&t->kind_req, 0, __ATOMIC_RELEASE); ret = 1; }
    else { __atomic_store_n(&t->kind_req, own ? (1 | ((core + 1) << 4) | (prio << 8)) : 2, __ATOMIC_RELEASE); ret = 0; }
    if (foreign) sa2v_plat_mutex_unlock(&s->rl); else rl_unlock(s, caller);
    return ret;
}

/* hand the baton to `next` (not me) and wait until somebody hands it back. Returns after we run again. */
static void switch_to(sa2v_sched *s, unsigned me, unsigned next) {
    baton_to(s, next);
    sa2v_plat_sem_post(&s->t[next].sem);
    sa2v_plat_sem_wait(&s->t[me].sem);
    if (s->killing) { sa2v_plat_sem_post(&s->kill_ack); sa2v_plat_thread_exit(); }
}

/* ------------------------------------------------------------------------------------ hooks: block / wake */
static int wait_matches(const sa2v_sthread *t, int kind, uint32_t key) {
    if (t->state != SA2V_TS_BLOCKED) return 0;
    if (t->wkind == kind && t->wkey == key) return 1;
    if (t->wkind == SA2V_WAIT_MULTI && (kind == SA2V_WAIT_EVENT || kind == SA2V_WAIT_THREAD)) return 1;
    return 0;
}

/* wait accounting: one block of thread `me` ended after `dt` microseconds */
static void wait_note(sa2v_sched *s, unsigned me, int kind, uint32_t key, uint32_t ms, uint32_t caller, uint32_t owner, int oslot, int owkind, uint64_t dt) {
    sa2v_sthread *t = &s->t[me];
    const unsigned k = (kind == SA2V_WAIT_SLEEP && ms == 0) ? (unsigned)SA2V_SW_YIELD : (kind >= 1 && kind <= 6 ? (unsigned)kind : 6u);
    t->wait_us[k] += dt; t->waits[k]++;
    if (me != 0) return;
    if (k == SA2V_SW_YIELD) key = 0;
    sa2v_sched_wkey *w = NULL;
    for (unsigned i = 0; i < SA2V_SCHED_WKEYS; i++) {
        sa2v_sched_wkey *e = &s->wkeys[i];
        if (e->n && e->kind == k && e->key == key && e->caller == caller) { w = e; break; }
        if (!e->n) { w = e; w->kind = (uint8_t)k; w->key = key; w->caller = caller; break; }
    }
    if (!w) {                                      /* full: replace the entry with the least time (its total is lost) */
        w = &s->wkeys[0];
        for (unsigned i = 1; i < SA2V_SCHED_WKEYS; i++) if (s->wkeys[i].us < w->us) w = &s->wkeys[i];
        s->wkeys_lost++;
        memset(w, 0, sizeof *w); w->kind = (uint8_t)k; w->key = key; w->caller = caller;
    }
    w->n++; w->us += dt;
    if (owner) w->owner = owner;                   /* CS: the owner's thread id when the wait began (last seen) */
    if (oslot >= 0) { w->owner_slot = (uint8_t)oslot; if (owkind) { w->owner_blocked++; w->owner_wkind = (uint8_t)owkind; } }
}
static int sched_block_inner(sa2v_rt *rt, int kind, uint32_t key, uint32_t ms);
static int sched_block(sa2v_rt *rt, int kind, uint32_t key, uint32_t ms) {
    BLOCK_HOOK();
    sa2v_sched *s = S(rt);
    const unsigned me = rt->cur;
    const uint32_t caller = rt->cur_caller;
    const uint32_t owner = (kind == SA2V_WAIT_CS && key && me == 0) ? sa2v_cs_owner_peek(rt, key) : 0u;   /* OwningThread (under the CS lock with rl_fast) */
    int oslot = -1, owkind = 0;                    /* the owner's slot, and what it waits for if it is blocked itself */
    if (owner) for (unsigned i = 0; i < SA2V_MAX_THREADS; i++)
        if (s->t[i].state != SA2V_TS_FREE && rt->threads[i].tid == owner) { oslot = (int)i; if (s->t[i].state == SA2V_TS_BLOCKED) owkind = s->t[i].wkind; break; }
    const uint64_t t0 = sa2v_plat_mono_us();
    const int r = sched_block_inner(rt, kind, key, ms);
    if (me < SA2V_MAX_THREADS) wait_note(s, me, kind, key, ms, caller, owner, oslot, owkind, sa2v_plat_mono_us() - t0);
    return r;
}
static int sched_block_inner(sa2v_rt *rt, int kind, uint32_t key, uint32_t ms) {
    sa2v_sched *s = S(rt);
    const unsigned me = rt->cur;
    sa2v_sthread *t = &s->t[me];
    void *sv_state = rt->state; uint32_t sv_slot = rt->cur_slot, sv_caller = rt->cur_caller;
    if (t->own) {
        int r = own_block(s, me, kind, key, ms);
        kind_point(s, me);
        rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller;
        return r;
    }
    int yield = (kind == SA2V_WAIT_SLEEP && ms == 0);
    if (yield) { t->state = SA2V_TS_READY; t->reason = SA2V_WAKE_TIMEOUT; t->has_deadline = 0; }
    else {
        t->state = SA2V_TS_BLOCKED; t->wkind = kind; t->wkey = key; t->reason = SA2V_WAKE_SIGNAL; t->wseq = ++s->wseq_next;
        t->has_deadline = ms != INF;
        if (t->has_deadline) t->deadline_us = sa2v_now_us(rt) + (uint64_t)ms * 1000u;
    }
    int next = choose(s, me);
    if (s->rl_on) {
        if (next == (int)me) { t->state = SA2V_TS_RUNNING; const int r = t->reason; kind_point(s, me);
                               rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller; return r; }
        if (yield) t->reason = SA2V_WAKE_SIGNAL;
        if (next >= 0) { baton_to(s, (unsigned)next); sa2v_plat_sem_post(&s->t[next].sem); } else baton_none(s);
        park(s, me);
        const int r = t->reason;
        kind_point(s, me);
        rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller;
        return r;
    }
    if (next < 0) { t->state = SA2V_TS_RUNNING; t->has_deadline = 0; return SA2V_WAKE_NEVER; }
    if ((unsigned)next == me) { t->state = SA2V_TS_RUNNING; return t->reason; }
    if (yield) t->reason = SA2V_WAKE_SIGNAL;            /* somebody else ran */
    switch_to(s, me, (unsigned)next);
    rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller;
    return t->reason;
}

/* CS handoff (runtime/crt/sa2v_sync.c, sa2v_cs_handoff): wake only the thread that has waited longest on critical section
 * `cs` and return its tid (0: nobody waits). Called from LeaveCriticalSection under the runtime lock / baton. */
static uint32_t cs_pick_waiter(sa2v_rt *rt, uint32_t cs) {
    sa2v_sched *s = S(rt);
    int best = -1;
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) {
        const sa2v_sthread *t = &s->t[i];
        if (t->state == SA2V_TS_BLOCKED && t->wkind == SA2V_WAIT_CS && t->wkey == cs &&
            (best < 0 || (int32_t)(t->wseq - s->t[best].wseq) < 0)) best = (int)i;
    }
    if (best < 0) return 0;
    sa2v_sthread *t = &s->t[best];
    t->state = SA2V_TS_READY; t->has_deadline = 0; t->reason = SA2V_WAKE_SIGNAL;
    if (s->rl_on) made_ready(s, (unsigned)best);
    return rt->threads[best].tid;
}
static void sched_wake(sa2v_rt *rt, int kind, uint32_t key) {
    sa2v_sched *s = S(rt);
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) {
        sa2v_sthread *t = &s->t[i];
        if (wait_matches(t, kind, key)) {
            t->state = SA2V_TS_READY; t->has_deadline = 0; t->reason = SA2V_WAKE_SIGNAL;
            if (s->rl_on) made_ready(s, i);
        }
    }
}

/* ------------------------------------------------------------------------------------ native sections */
/* leave(): hand the baton to the next READY thread (none: keep it, nothing changes) and run host code without it.
 * enter(): ask for it back (want_back) and wait; the holder's next scheduling decision (choose) makes us READY.
 * Only the baton holder changes thread states; the native thread only writes its own want_back flag. */
static void sched_leave(sa2v_rt *rt) {
    sa2v_sched *s = S(rt);
    const unsigned me = rt->cur;
    if (me < SA2V_MAX_THREADS) s->native_t0[me] = sa2v_plat_mono_us();
    sa2v_sthread *t = &s->t[me];
    if (s->rl_on) {                                /* own-core mode: release the runtime lock (and the baton) */
        int boost = 0;
        if (!t->own) {
            int next = -1;
            for (unsigned k = 1; k < SA2V_MAX_THREADS; k++) {
                unsigned i = (me + k) % SA2V_MAX_THREADS;
                if (s->t[i].state == SA2V_TS_READY && s->t[i].susp == 0 && !s->t[i].own) { next = (int)i; break; }
            }
            if (next < 0 && me == 0u) { t->kept = 1; s->native_kept++; }
            else if (next < 0) {
                /* Wave 37: in own-core mode (rl_on), background baton threads (me != 0, e.g. CRI Thread 2 0x7DAE50)
                 * release the baton (baton_none) across blocking I/O so Thread 0 wakes immediately on Core 0. */
                t->kept = 0; t->want_back = 0; t->state = SA2V_TS_NATIVE; s->native_sections++;
                baton_none(s);
                if (s->cfg.native_cores && s->cfg.baton_cores) { t->native_moved = 1; s->native_moves++; }
            }
            else {
                t->kept = 0; t->want_back = 0; t->state = SA2V_TS_NATIVE; s->native_sections++;
                baton_to(s, (unsigned)next); sa2v_plat_sem_post(&s->t[next].sem);
                if (s->cfg.native_cores && s->cfg.baton_cores) { t->native_moved = 1; s->native_moves++; }
                /* native_boost: N steps more urgent than before (the holder it hands the baton to runs at that priority),
                 * on the baton core only: moved to native_cores it would compete with the own (sound) threads instead */
                if (s->cfg.native_boost > 0 && !t->native_moved) {
                    const int p = sa2v_plat_get_prio();
                    int b = p - s->cfg.native_boost;
                    if (s->cfg.own_prio > 0 && b <= s->cfg.own_prio) b = s->cfg.own_prio + 1;   /* never above the sound threads */
                    if (p > 0 && b > 0 && b < p) { t->native_prio = p; s->native_boosts++; boost = b; }
                }
            }
        }
        t->rl_saved = rl_drop(s, me);
        if (t->native_moved) sa2v_plat_set_cores(s->cfg.native_cores);   /* off the core the new holder runs on */
        if (boost) sa2v_plat_set_prio(boost);       /* after the lock is dropped: nothing waits behind us now */
        return;
    }
    int next = -1;
    for (unsigned k = 1; k < SA2V_MAX_THREADS; k++) {
        unsigned i = (me + k) % SA2V_MAX_THREADS;
        if (s->t[i].state == SA2V_TS_READY && s->t[i].susp == 0) { next = (int)i; break; }
    }
    if (next < 0) { t->kept = 1; s->native_kept++; return; }
    t->kept = 0; t->want_back = 0; t->state = SA2V_TS_NATIVE;
    s->native_sections++;
    baton_to(s, (unsigned)next);
    sa2v_plat_sem_post(&s->t[next].sem);
}
static void sched_enter_inner(sa2v_rt *rt, unsigned me);
static void sched_enter(sa2v_rt *rt, unsigned me) {
    sched_enter_inner(rt, me);
    sa2v_sched *s = S(rt);
    if (me < SA2V_MAX_THREADS && s->native_t0[me]) {
        s->t[me].wait_us[SA2V_SW_NATIVE] += sa2v_plat_mono_us() - s->native_t0[me]; s->t[me].waits[SA2V_SW_NATIVE]++;
        s->native_t0[me] = 0;
    }
}
static void sched_enter_inner(sa2v_rt *rt, unsigned me) {
    sa2v_sched *s = S(rt);
    sa2v_sthread *t = &s->t[me];
    if (s->rl_on) {
        if (t->native_prio) { sa2v_plat_set_prio(t->native_prio); t->native_prio = 0; }           /* back before the baton */
        if (t->native_moved) { t->native_moved = 0; sa2v_plat_set_cores(s->cfg.baton_cores); }   /* own thread data: no lock */
        rl_take(s, me, t->rl_saved ? t->rl_saved : 1);
        if (t->own) return;
        if (t->kept) { t->kept = 0; return; }
        if (s->holder == NONE) { baton_to(s, me); return; }
        __atomic_store_n(&t->want_back, 1, __ATOMIC_RELEASE);
        park(s, me);
        return;
    }
    if (t->kept) { t->kept = 0; return; }
    __atomic_store_n(&t->want_back, 1, __ATOMIC_RELEASE);
    sa2v_plat_sem_wait(&t->sem);
    if (s->killing) { sa2v_plat_sem_post(&s->kill_ack); sa2v_plat_thread_exit(); }
}

/* ------------------------------------------------------------------------------------ thread life cycle */

static uint32_t timer_body(sa2v_sched *s, unsigned idx);
static void thread_entry(void *p);

static void finish_thread(sa2v_sched *s, unsigned me, uint32_t code) {
    sa2v_rt *rt = s->rt;
    sa2v_sthread *t = &s->t[me];
    if (s->rl_on && t->rl_depth == 0) rl_lock(s, me);
    t->state = SA2V_TS_DONE; t->exit_code = code;
    sa2v_handle *h = t->handle ? sa2v_handle_get(rt, t->handle) : NULL;
    if (h && h->kind == SA2V_H_THREAD) { h->aux = code; h->signalled = 1; sched_wake(rt, SA2V_WAIT_THREAD, t->handle); }
    if (s->rl_on) {
        if (t->own) own_account(s, t);
        else {
            int next = choose(s, me);
            if (next >= 0) { baton_to(s, (unsigned)next); sa2v_plat_sem_post(&s->t[next].sem); } else baton_none(s);
        }
        rl_drop(s, me);
        sa2v_plat_thread_exit();
    }
    int next = choose(s, me);
    if (next < 0) {
        sa2v_trap(rt, "guest thread %u (tid %#x) ended and every remaining guest thread is blocked with no way to wake: "
                  "the process hangs here", me, rt->threads[me].tid);
    } else {
        baton_to(s, (unsigned)next);
        sa2v_plat_sem_post(&s->t[next].sem);
    }
    sa2v_plat_thread_exit();
}

static void thread_entry(void *p) {
    sa2v_targ *ta = (sa2v_targ *)p;
    sa2v_sched *s = ta->s; unsigned idx = ta->idx;
    sa2v_sthread *t = &s->t[idx];
    sa2v_plat_fp_init();
    if (s->rl_on) {                                /* until first handed the baton */
        if (s->cfg.baton_cores) sa2v_plat_set_cores(s->cfg.baton_cores);
        rl_lock(s, idx); park(s, idx);
        if (!t->internal) rl_unlock(s, idx);       /* the timer thread keeps the runtime lock (its body is runtime code) */
    } else {
        sa2v_plat_sem_wait(&t->sem);               /* until first scheduled */
        if (s->killing) { sa2v_plat_sem_post(&s->kill_ack); sa2v_plat_thread_exit(); }
    }
    uint32_t code;
    if (t->internal) code = timer_body(s, idx);
    else {
        uint32_t arg = t->param;
        code = s->cfg.run ? s->cfg.run(s->rt, idx, sa2v_sched_guest_stack_top(s, idx), t->start, 1, &arg, s->cfg.run_ctx) : 0;
    }
    finish_thread(s, idx, code);
}

/* find a slot for a new thread (reclaims DONE ones). 0 = none */
static unsigned alloc_slot(sa2v_sched *s) {
    for (unsigned i = 1; i < SA2V_MAX_THREADS; i++)
        if (s->t[i].state == SA2V_TS_FREE || s->t[i].state == SA2V_TS_DONE) {
            if (s->t[i].state == SA2V_TS_DONE) s->reused++;
            if (s->t[i].sem_live) { sa2v_plat_sem_destroy(&s->t[i].sem); s->t[i].sem_live = 0; }
            return i;
        }
    return 0;
}

static int spawn(sa2v_sched *s, unsigned i, uint32_t start, uint32_t param, int internal, uint32_t suspended) {
    sa2v_rt *rt = s->rt;
    sa2v_sthread *t = &s->t[i];
    memset(t, 0, sizeof *t);
    t->start = start; t->param = param; t->internal = (uint8_t)internal; t->susp = suspended;
    t->host_stack = s->next_stack_bytes ? s->next_stack_bytes : s->cfg.worker_stack_bytes;
    s->next_stack_bytes = 0;
    memset(&rt->threads[i], 0, sizeof rt->threads[i]);
    rt->threads[i].tid = s->next_tid; s->next_tid += 4;
    if (sa2v_plat_sem_init(&t->sem)) { t->state = SA2V_TS_FREE; return -1; }
    t->sem_live = 1;
    s->targ[i].s = s; s->targ[i].idx = i;
    if (sa2v_plat_thread_create(thread_entry, &s->targ[i], t->host_stack, internal ? "sa2v_timer" : "sa2v_guest")) {
        sa2v_plat_sem_destroy(&t->sem); t->sem_live = 0; t->state = SA2V_TS_FREE; return -1;
    }
    t->state = SA2V_TS_READY;
    if (i >= rt->nthreads) rt->nthreads = i + 1;
    s->created++;
    if (s->rl_on) made_ready(s, i);
    return 0;
}

static uint32_t hk_create_thread(sa2v_rt *rt, uint32_t start, uint32_t param, uint32_t flags, uint32_t *tid) {
    sa2v_sched *s = S(rt);
    unsigned i = alloc_slot(s);
    if (!i) { sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY); return 0; }
    uint32_t h = sa2v_handle_new(rt, SA2V_H_THREAD, "thread");
    if (!h) return 0;
    if (spawn(s, i, start, param, 0, (flags & 4u) ? 1u : 0u)) { sa2v_handle_close(rt, h); return 0; }
    s->t[i].handle = h;
    sa2v_handle_get(rt, h)->obj = rt->threads[i].tid;
    if (tid) *tid = rt->threads[i].tid;
    return h;
}

static int slot_of_handle(sa2v_sched *s, uint32_t handle) {
    sa2v_handle *h = sa2v_handle_get(s->rt, handle);
    if (!h || h->kind != SA2V_H_THREAD) return -1;
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++)
        if (s->t[i].state != SA2V_TS_FREE && s->t[i].state != SA2V_TS_DONE && s->rt->threads[i].tid == h->obj) return (int)i;
    return -2;     /* a thread handle whose thread has ended */
}

static uint32_t hk_thread_ctl(sa2v_rt *rt, uint32_t handle, int op) {
    sa2v_sched *s = S(rt);
    int i = slot_of_handle(s, handle);
    if (i < 0) { sa2v_set_error(rt, i == -1 ? SA2V_ERR_INVALID_HANDLE : SA2V_ERR_ACCESS_DENIED); return 0xFFFFFFFFu; }
    sa2v_sthread *t = &s->t[i];
    uint32_t prev = t->susp;
    if (op == 1) {
        if (t->susp) t->susp--;
        if (s->rl_on && t->susp == 0 && (t->state == SA2V_TS_READY || t->own)) made_ready(s, (unsigned)i);
        return prev;
    }
    t->susp++;                                     /* own-core mode: another own thread cannot be stopped (counted only) */
    if ((unsigned)i == rt->cur && s->rl_on) {     /* own-core mode, suspending myself */
        unsigned me = rt->cur;
        void *sv_state = rt->state; uint32_t sv_slot = rt->cur_slot, sv_caller = rt->cur_caller;
        if (t->own) {
            own_account(s, t);
            while (t->susp) {
                const int d = rl_drop(s, me); sa2v_plat_sem_wait(&t->sem);
                if (s->killing) killed(s);
                rl_take(s, me, d);
            }
            t->own_since = sa2v_plat_mono_us();
        } else {
            t->state = SA2V_TS_READY;
            int next = choose(s, me);
            if (next >= 0) { baton_to(s, (unsigned)next); sa2v_plat_sem_post(&s->t[next].sem); } else baton_none(s);
            park(s, me);
        }
        kind_point(s, me);
        rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller;
        return prev;
    }
    if ((unsigned)i == rt->cur) {                 /* suspending myself: run others until somebody resumes me */
        unsigned me = rt->cur;
        void *sv_state = rt->state; uint32_t sv_slot = rt->cur_slot, sv_caller = rt->cur_caller;
        t->state = SA2V_TS_READY;
        int next = choose(s, me);
        if (next < 0 || (unsigned)next == me) {
            t->state = SA2V_TS_RUNNING; t->susp--;
            sa2v_trap(rt, "SuspendThread(self): no other guest thread can run to resume it");
            return prev;
        }
        switch_to(s, me, (unsigned)next);
        rt->state = sv_state; rt->cur_slot = sv_slot; rt->cur_caller = sv_caller;
    }
    return prev;
}

static void hk_exit_thread(sa2v_rt *rt, uint32_t code) {
    sa2v_sched *s = S(rt);
    if (rt->cur == 0) {                           /* the main thread leaving = the process ends */
        rt->exited = 1; rt->exit_code = code;
        if (rt->on_exit) rt->on_exit(rt);
        return;
    }
    finish_thread(s, rt->cur, code);
}

static void hk_close_handle(sa2v_rt *rt, struct sa2v_handle *h) { (void)rt; (void)h; }

/* ------------------------------------------------------------------------------------ timer thread */
static uint32_t timer_body(sa2v_sched *s, unsigned idx) {
    sa2v_rt *rt = s->rt;
    (void)idx;                                     /* own-core mode: runs with the runtime lock held (thread_entry) */
    for (;;) {
        if (s->killing) return 0;
        uint32_t now_ms = (uint32_t)(sa2v_now_us(rt) / 1000u);
        uint32_t cb, user, id, flags;
        if (sa2v_timer_poll2(rt, now_ms, &cb, &user, &id, &flags)) {
            if (flags & 0x30u) {                   /* TIME_CALLBACK_EVENT_SET 0x10 / EVENT_PULSE 0x20: cb is an event handle */
                sa2v_event_set(rt, cb, (flags & 0x20u) != 0);
            } else if (s->cfg.run) {               /* TIME_CALLBACK_FUNCTION: LPTIMECALLBACK(id, msg, user, dw1, dw2) */
                uint32_t args[5] = { id, 0, user, 0, 0 };
                s->cfg.run(rt, idx, sa2v_sched_guest_stack_top(s, idx), cb, 5, args, s->cfg.run_ctx);
            }
            continue;
        }
        uint32_t due;
        uint32_t wait_ms = INF;
        if (sa2v_timer_next_due(rt, &due)) {
            int32_t d = (int32_t)(due - now_ms);
            wait_ms = d > 0 ? (uint32_t)d : 1u;
        }
        if (sched_block(rt, SA2V_WAIT_TIMER, 0, wait_ms) == SA2V_WAKE_NEVER) {
            sa2v_trap(rt, "every guest thread is blocked with no way to wake (found by the timer thread): the process hangs here");
            return 0;
        }
    }
}

static void hk_timer_arm(sa2v_rt *rt) {
    sa2v_sched *s = S(rt);
    if (!s->timer_thread) {
        unsigned i = alloc_slot(s);
        if (!i) { sa2v_trap(rt, "timeSetEvent: no free guest thread slot for the timer thread"); return; }
        if (spawn(s, i, 0, 0, 1, 0)) { sa2v_trap(rt, "timeSetEvent: could not start the timer thread"); return; }
        s->timer_thread = (int)i;
    }
    sched_wake(rt, SA2V_WAIT_TIMER, 0);
}

/* own-core mode: the calling thread (holding the baton, at its start) becomes an own thread */
static int hk_go_own(sa2v_rt *rt, unsigned me) {
    sa2v_sched *s = S(rt);
    if (me >= SA2V_MAX_THREADS) return 0;
    sa2v_sthread *t = &s->t[me];
    rl_lock(s, me);
    if (t->own || s->holder != (int)me) { int r = t->own; rl_unlock(s, me); return r; }
    t->own = 1; s->own_count++;
    R24X_OWN(1);
    int next = choose(s, me);                      /* hand the baton on: never to me any more */
    if (next >= 0) { baton_to(s, (unsigned)next); sa2v_plat_sem_post(&s->t[next].sem); } else baton_none(s);
    t->state = SA2V_TS_RUNNING; t->runs++;
    t->own_since = sa2v_plat_mono_us();
    rl_unlock(s, me);
    int core = -1, prio = 0;
    if (s->cfg.own_place) s->cfg.own_place(me, &core, &prio);
    t->baton_prio = sa2v_plat_get_prio();          /* restored if it is ever switched to a baton thread (request_kind) */
    place_own(s, t, core, prio);                   /* core 3 when the kernel allows it, else the own cores (cores 0-2 bits) */
    return 1;
}

/* ------------------------------------------------------------------------------------ init / main / shutdown */
void sa2v_sched_init(sa2v_sched *s, sa2v_rt *rt, const sa2v_sched_cfg *c) {
    memset(s, 0, sizeof *s);
    s->rt = rt; s->cfg = *c;
    s->next_tid = rt->threads[0].tid + 4u;
    sa2v_plat_sem_init(&s->kill_ack);
    sa2v_plat_sem_init(&s->main_done);
    rt->hooks.ctx = s;
    rt->hooks.block = sched_block;
    rt->hooks.wake = sched_wake;
    rt->hooks.create_thread = hk_create_thread;
    rt->hooks.thread_ctl = hk_thread_ctl;
    rt->hooks.exit_thread = hk_exit_thread;
    rt->hooks.timer_arm = hk_timer_arm;
    { extern uint32_t (*sa2v_cs_pick_waiter)(sa2v_rt *, uint32_t); sa2v_cs_pick_waiter = cs_pick_waiter; }
    if (c->native_sections) { rt->hooks.leave = sched_leave; rt->hooks.enter = sched_enter; }
    if (c->own_threads && sa2v_plat_mutex_init(&s->rl) == 0) {
        s->rl_on = 1; s->rl_spin = c->own_spin; s->wait_release = c->wait_release; s->rl_handoff_us = c->rl_handoff_us;
        rt->hooks.rt_enter = hk_rt_enter; rt->hooks.rt_enter_c = hk_rt_enter_c; rt->hooks.rt_exit = hk_rt_exit; rt->hooks.go_own = hk_go_own;
    }
    (void)hk_close_handle;
}

void sa2v_sched_attach_main(sa2v_sched *s) {
    sa2v_sthread *t = &s->t[0];
    sa2v_plat_fp_init();
    if (!t->sem_live) { sa2v_plat_sem_init(&t->sem); t->sem_live = 1; }
    t->state = SA2V_TS_RUNNING;
    s->rt->cur = 0; s->holder = 0;
    if (s->rl_on && s->cfg.baton_cores) sa2v_plat_set_cores(s->cfg.baton_cores);
    if (s->rt->nthreads < 1) s->rt->nthreads = 1;
}

static void main_entry(void *p) {
    sa2v_sched *s = (sa2v_sched *)p;
    if (s->cfg.main_cores) sa2v_plat_set_cores(s->cfg.main_cores);
    sa2v_sched_attach_main(s);
    s->main_result = s->main_fn(s->main_arg);
    sa2v_sched_shutdown(s);
    sa2v_plat_sem_post(&s->main_done);
}
int sa2v_sched_run_main(sa2v_sched *s, int (*fn)(void *), void *arg) {
    s->main_fn = fn; s->main_arg = arg;
    if (sa2v_plat_thread_create(main_entry, s, s->cfg.main_stack_bytes, "sa2v_main")) return -1;
    sa2v_plat_sem_wait(&s->main_done);
    return s->main_result;
}

void sa2v_sched_shutdown(sa2v_sched *s) {
    s->killing = 1;
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) {
        sa2v_sthread *t = &s->t[i];
        if (i == s->rt->cur || !t->sem_live) continue;
        if (t->state == SA2V_TS_READY || t->state == SA2V_TS_BLOCKED ||        /* parked on its semaphore */
            (s->rl_on && t->state == SA2V_TS_NATIVE && t->want_back)) {
            sa2v_plat_sem_post(&t->sem);
            sa2v_plat_sem_wait(&s->kill_ack);
            t->state = SA2V_TS_DONE;
        }
    }
    s->killing = 0;
}
int sa2v_cri_own_force = 1;   /* default 1 since 2026-12-11 (with cri_own_core=2: the 11-11 freeze was core 3 falling back to core 0; Vita 2 4-pair keep). A cfg that sets cri_own_core=3 must also set cri_own_force=0. */   /* diagnostic: see sa2v_sched.h */
