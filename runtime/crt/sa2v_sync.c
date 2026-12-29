/* Critical sections, events, mutexes, waits and Sleep as single-lock scheduler objects.
 *
 * One guest thread runs at a time (G1, as in OpenSA2's sa2_threads.c), so these are plain state changes.
 * The core has NO threads: when an operation would block, it asks rt->hooks.block (the scheduler,
 * written in the platform layer) to hand the lock to another guest thread. With no scheduler there is no
 * other thread, so a wait that can never end traps by name (as OpenSA2 does), and a finite wait advances the
 * virtual clock and times out.
 * CRITICAL_SECTION layout is the documented RTL_CRITICAL_SECTION (the CRT reads LockCount/RecursionCount).
 */
#include "sa2v_rt.h"
#include <string.h>
#if defined(__vita__)
#include <psp2/kernel/threadmgr.h>
#endif

#define H(n) static uint32_t n(sa2v_rt *rt, const uint32_t *a)

/* Vita SceKernelLwMutex for g_atomic_spin and g_cs_spin: user-space atomic fast path on uncontended acquire,
 * kernel priority-safe block on contention (eliminates priority-inversion livelock without 50 us blind sleeps).
 * run.cfg cs_lwmutex=0 falls back to the old spinlock+backoff path for A/B comparison. */
int sa2v_cs_lwmutex = 1;
#if defined(__vita__)
static SceKernelLwMutexWork g_atomic_lw __attribute__((aligned(8)));
static SceKernelLwMutexWork g_cs_lw __attribute__((aligned(8)));
static int g_lw_ready;
void sa2v_sync_init_lwmutex(void) {
    if (g_lw_ready || !sa2v_cs_lwmutex) return;
    if (sceKernelCreateLwMutex(&g_atomic_lw, "sa2v_at", 0, 0, NULL) >= 0 &&
        sceKernelCreateLwMutex(&g_cs_lw, "sa2v_cs", 0, 0, NULL) >= 0)
        g_lw_ready = 1;
}
#else
void sa2v_sync_init_lwmutex(void) {}
#endif

/* see sa2v_rt.h: a test-and-set spinlock; held for a few instructions at most */
static volatile int g_atomic_spin;
/* diagnostics (approximate, plain increments, contended path only): acquisitions that found the lock taken, and spin reads */
uint32_t sa2v_atomic_contended, sa2v_atomic_spins;
/* cs_backoff (run.cfg cs_backoff=N, default 0 = the old unbounded spin; docs/CRI_FREEZE_ROOTCAUSE_20261212.md, Jast 12-13 02:01):
 * a spinner on g_atomic_spin / g_cs_spin that has not got the lock after SPIN_BUDGET reads sleeps N us per further pass in the
 * host kernel (sceKernelDelayThread), so a lower-priority holder preempted inside the few-instruction lock on the same core
 * (the own CRI ADX FS thread, prio 170, core 2, vs a prio-160 spinner; Vita does not time-slice) runs and releases. The waiter
 * re-checks every N us (sub-ms), never a coarse sleep. Uncontended path unchanged. Stats: sleeps and threads that hit it. */
int sa2v_cs_backoff_us = 50;   /* default 50 us since 12-13 (Garden ABBA, no pin: 0+0 freezes vs 5+6 with 0) */
uint32_t sa2v_cs_backoff_sleeps, sa2v_cs_backoff_waits;
extern void sa2v_plat_sleep_us(uint64_t us) __attribute__((weak));
#define SPIN_BUDGET 4000u
static inline void spin_backoff(unsigned *n) {
    if (!sa2v_cs_backoff_us || !sa2v_plat_sleep_us) return;
    if (++*n < SPIN_BUDGET) return;
    if (*n == SPIN_BUDGET) sa2v_cs_backoff_waits++;
    *n = SPIN_BUDGET + 1u;                            /* from here every pass sleeps */
    sa2v_cs_backoff_sleeps++;
    sa2v_plat_sleep_us((uint64_t)sa2v_cs_backoff_us);
}
void sa2v_atomic_lock(void) {
#if defined(__vita__)
    if (__builtin_expect(g_lw_ready, 1)) { sceKernelLockLwMutex(&g_atomic_lw, 1, NULL); return; }
#endif
    unsigned n = 0;
    if (!__atomic_exchange_n(&g_atomic_spin, 1, __ATOMIC_ACQUIRE)) return;
    sa2v_atomic_contended++;
    do {
        while (__atomic_load_n(&g_atomic_spin, __ATOMIC_RELAXED)) { sa2v_atomic_spins++; if (sa2v_cs_backoff_us) spin_backoff(&n); else if (++n > (1u << 20)) n = 0; }   /* spin on a plain read (cs_backoff: then sleep) */
    } while (__atomic_exchange_n(&g_atomic_spin, 1, __ATOMIC_ACQUIRE));
}
void sa2v_atomic_unlock(void) {
#if defined(__vita__)
    if (__builtin_expect(g_lw_ready, 1)) { sceKernelUnlockLwMutex(&g_atomic_lw, 1); return; }
#endif
    __atomic_store_n(&g_atomic_spin, 0, __ATOMIC_RELEASE);
}
#define CS_DEBUG 0x00u
#define CS_LOCK  0x04u
#define CS_REC   0x08u
#define CS_OWNER 0x0Cu
#define CS_SPIN  0x14u
#define INFINITE_ 0xFFFFFFFFu
#define WAIT_OBJECT_0 0u
#define WAIT_TIMEOUT_ 0x102u
#define WAIT_FAILED_  0xFFFFFFFFu

H(h_InitializeCriticalSection) {
    sa2v_fill(rt, a[0], 0, 24);
    sa2v_wr32(rt, a[0] + CS_DEBUG, 0xFFFFFFFFu);
    sa2v_wr32(rt, a[0] + CS_LOCK, 0xFFFFFFFFu);   /* -1 = unlocked */
    return 0;
}
H(h_InitializeCriticalSectionAndSpinCount) {
    h_InitializeCriticalSection(rt, a);
    sa2v_wr32(rt, a[0] + CS_SPIN, a[1]);
    return 1;
}

/* CS handoff (own-core mode, run.cfg cs_handoff=1, default off): LeaveCriticalSection gives a free CS directly to the
 * thread that has waited longest on it (sa2v_cs_pick_waiter, set by the scheduler) instead of releasing it for anyone:
 * the releasing thread cannot take it straight back (CRI's renderer re-entered its locks before the woken main thread
 * ran, so the main thread sat through several 4-10 ms renders). A handed CS reads RecursionCount 0 and OwningThread =
 * the new owner until that thread runs: only it may take it then (its EnterCriticalSection returns from the wait and
 * finds itself named). Recursion counts and the owner field are otherwise as before. */
int sa2v_cs_handoff;
uint32_t (*sa2v_cs_pick_waiter)(sa2v_rt *rt, uint32_t cs);   /* tid of the oldest thread blocked on `cs` (made ready), or 0 */
uint32_t sa2v_cs_handoffs;                                     /* statistics */
/* ---- rl_fast: critical sections off the runtime lock (run.cfg rl_fast=1; off: the original code below, unchanged)
 * Every read-modify-write of a CS's LockCount / RecursionCount / OwningThread runs under one small spinlock (g_cs_spin),
 * in the fast path (own threads, no runtime lock) and in the slow path (any thread, under the runtime lock) alike, so a
 * fast and a slow taker can never both see the CS free. A thread that has to wait counts itself in the CS's waiter
 * count (host table below) under g_cs_spin BEFORE it blocks, while it still holds the runtime lock; the slow block
 * releases the runtime lock only after the thread is BLOCKED. A releaser that sees a waiter takes the runtime lock and
 * wakes (hooks.wake), so it runs after the waiter is parked and the wake is never lost. With no waiter, the release
 * touches only the CS fields. Guest-visible fields get exactly the values of the original code. Memory ordering: the
 * spinlock's acquire/release orders the guest data the CS protects (before: the runtime lock did). Not with cs_handoff=1
 * (the handoff picks waiters through the scheduler). */
int sa2v_rl_fast;
uint32_t sa2v_cs_fast_wakes;
static volatile int g_cs_spin;
static inline void cs_lock(void) {
#if defined(__vita__)
    if (__builtin_expect(g_lw_ready, 1)) { sceKernelLockLwMutex(&g_cs_lw, 1, NULL); return; }
#endif
    unsigned n = 0;
    while (__atomic_exchange_n(&g_cs_spin, 1, __ATOMIC_ACQUIRE)) while (__atomic_load_n(&g_cs_spin, __ATOMIC_RELAXED)) {
#if defined(__arm__)
        __asm__ volatile("yield");
#endif
        spin_backoff(&n);                         /* cs_backoff=0: returns at once (old behaviour) */
    }
}
static inline void cs_unlock(void) {
#if defined(__vita__)
    if (__builtin_expect(g_lw_ready, 1)) { sceKernelUnlockLwMutex(&g_cs_lw, 1); return; }
#endif
    __atomic_store_n(&g_cs_spin, 0, __ATOMIC_RELEASE);
}
#define CSW_N 256u
#define CSW_TOMB 0xFFFFFFFFu
/* waiter counts by CS address, only touched under cs_lock(). Open addressing with tombstones so
 * DeleteCriticalSection frees idle slots instead of leaking the 256-slot table over long sessions. */
static struct { uint32_t cs, n; } g_csw[CSW_N];
static uint32_t g_csw_untracked;
static int csw_find(uint32_t cs, int insert) {
    const unsigned h = ((cs >> 2) * 2654435761u) >> 24;
    int tomb = -1;
    for (unsigned k = 0; k < CSW_N; k++) { const unsigned i = (h + k) & (CSW_N - 1u);
        if (g_csw[i].cs == cs) return (int)i;
        if (g_csw[i].cs == CSW_TOMB) { if (tomb < 0) tomb = (int)i; continue; }
        if (!g_csw[i].cs) { if (!insert) return -1; const int dst = tomb >= 0 ? tomb : (int)i; g_csw[dst].cs = cs; g_csw[dst].n = 0; return dst; } }
    if (insert && tomb >= 0) { g_csw[tomb].cs = cs; g_csw[tomb].n = 0; return tomb; }
    return -1;
}
static void csw_del(uint32_t cs) {
    if (!cs || cs == CSW_TOMB) return;
    const int i = csw_find(cs, 0);
    if (i >= 0 && g_csw[i].n == 0) g_csw[i].cs = CSW_TOMB;
}
H(h_DeleteCriticalSection) {
    (void)rt;
    if (a[0]) { cs_lock(); csw_del(a[0]); cs_unlock(); }
    return 0;
}
static void csw_add(uint32_t cs, int d) {
    const int i = csw_find(cs, d > 0);
    if (i >= 0) g_csw[i].n += (uint32_t)d; else g_csw_untracked += (uint32_t)d;
}
static int csw_any(uint32_t cs) {
    if (g_csw_untracked) return 1;
    const int i = csw_find(cs, 0);
    return i >= 0 && g_csw[i].n != 0;
}
static int cs_mode(void) { return sa2v_rl_fast && !sa2v_cs_handoff; }
/* CS fields through an explicit base (the fast path must not read rt->mem, which the locked dispatcher rewrites) */
static inline uint32_t f32(uint8_t *m, uint32_t a) { uint32_t v; memcpy(&v, m + a, 4); return v; }
static inline void s32(uint8_t *m, uint32_t a, uint32_t v) { memcpy(m + a, &v, 4); }
/* under g_cs_spin: take the CS for `me` if it is free or ours (the original check, minus the handoff case) */
static int cs_take(uint8_t *m, uint32_t cs, uint32_t me) {
    const uint32_t rec = f32(m, cs + CS_REC), own = f32(m, cs + CS_OWNER);
    if (own == me || (rec == 0 && own == 0)) {
        s32(m, cs + CS_LOCK, f32(m, cs + CS_LOCK) + 1u);
        s32(m, cs + CS_REC, rec + 1u);
        s32(m, cs + CS_OWNER, me);
        return 1;
    }
    return 0;
}
/* under g_cs_spin: the original release; returns 1 if the CS became free (then the caller wakes waiters) */
static int cs_release(uint8_t *m, uint32_t cs) {
    const uint32_t rec = f32(m, cs + CS_REC);
    if (rec == 0) return 0;                       /* unbalanced leave: Windows would raise; we ignore */
    s32(m, cs + CS_LOCK, f32(m, cs + CS_LOCK) - 1u);
    s32(m, cs + CS_REC, rec - 1u);
    if (rec == 1) { s32(m, cs + CS_OWNER, 0); return 1; }
    return 0;
}
uint32_t sa2v_cs_owner_peek(sa2v_rt *rt, uint32_t cs) {
    if (!cs_mode()) return sa2v_rd32(rt, cs + CS_OWNER);
    if (!sa2v_gp(rt, cs, 24)) return 0;
    cs_lock(); const uint32_t o = f32(rt->mem, cs + CS_OWNER); cs_unlock();
    return o;
}
int sa2v_cs_enter_fast(sa2v_rt *rt, uint8_t *mem, unsigned me, uint32_t cs) {
    if (!cs_mode()) return 0;
    const uint32_t tid = rt->threads[me].tid;     /* set at thread creation, read-only afterwards */
    cs_lock(); const int ok = cs_take(mem, cs, tid); cs_unlock();
    return ok;
}
int sa2v_cs_leave_fast(sa2v_rt *rt, uint8_t *mem, unsigned me, uint32_t cs) {
    if (!cs_mode()) return 0;
    cs_lock(); const int freed = cs_release(mem, cs); const int w = freed && csw_any(cs); cs_unlock();
    if (w && rt->hooks.wake) {                    /* a waiter is (about to be) parked: wake it under the runtime lock */
        rt->hooks.rt_enter(rt, me); rt->hooks.wake(rt, SA2V_WAIT_CS, cs); rt->hooks.rt_exit(rt, me);
        __atomic_fetch_add(&sa2v_cs_fast_wakes, 1u, __ATOMIC_RELAXED);
    }
    return 1;
}
H(h_EnterCriticalSection) {
    const uint32_t me = sa2v_cur_thread(rt)->tid;
    if (cs_mode()) {                              /* rl_fast: the same rules, field updates under g_cs_spin */
        if (!sa2v_gp(rt, a[0], 24)) return 0;     /* bad pointer: trapped */
        for (;;) {
            if (rt->trapped) return 0;
            cs_lock();
            if (cs_take(rt->mem, a[0], me)) { cs_unlock(); return 0; }
            const uint32_t rec = f32(rt->mem, a[0] + CS_REC), own = f32(rt->mem, a[0] + CS_OWNER);
            csw_add(a[0], 1); cs_unlock();
            const int r = rt->hooks.block ? rt->hooks.block(rt, SA2V_WAIT_CS, a[0], INFINITE_) : SA2V_WAKE_NEVER;
            cs_lock(); csw_add(a[0], -1); cs_unlock();
            if (r == SA2V_WAKE_NEVER) {
                sa2v_trap(rt, "EnterCriticalSection(%#x): thread %#x holds it (recursion %u) and no other guest thread "
                          "can run, so this wait has no end", a[0], own, rec);
                return 0;
            }
        }
    }
    for (;;) {
        uint32_t rec = sa2v_rd32(rt, a[0] + CS_REC), own = sa2v_rd32(rt, a[0] + CS_OWNER);
        if (rt->trapped) return 0;
        if (own == me || (rec == 0 && own == 0)) {   /* free, ours (recursion), or handed to us (rec 0, owner = us) */
            sa2v_wr32(rt, a[0] + CS_LOCK, sa2v_rd32(rt, a[0] + CS_LOCK) + 1u);
            sa2v_wr32(rt, a[0] + CS_REC, rec + 1u);
            sa2v_wr32(rt, a[0] + CS_OWNER, me);
            return 0;
        }
        if (!rt->hooks.block || rt->hooks.block(rt, SA2V_WAIT_CS, a[0], INFINITE_) == SA2V_WAKE_NEVER) {
            sa2v_trap(rt, "EnterCriticalSection(%#x): thread %#x holds it (recursion %u) and no other guest thread "
                      "can run, so this wait has no end", a[0], own, rec);
            return 0;
        }
    }
}
H(h_LeaveCriticalSection) {
    if (cs_mode()) {                              /* rl_fast: under g_cs_spin; the slow path always wakes, as before */
        if (!sa2v_gp(rt, a[0], 24)) return 0;
        cs_lock(); const int freed = cs_release(rt->mem, a[0]); cs_unlock();
        if (freed && rt->hooks.wake) rt->hooks.wake(rt, SA2V_WAIT_CS, a[0]);
        return 0;
    }
    uint32_t rec = sa2v_rd32(rt, a[0] + CS_REC);
    if (rec == 0) return 0;                       /* unbalanced leave: Windows would raise; we ignore */
    sa2v_wr32(rt, a[0] + CS_LOCK, sa2v_rd32(rt, a[0] + CS_LOCK) - 1u);
    sa2v_wr32(rt, a[0] + CS_REC, rec - 1u);
    if (rec == 1) {
        const uint32_t next = sa2v_cs_handoff && sa2v_cs_pick_waiter ? sa2v_cs_pick_waiter(rt, a[0]) : 0u;
        if (next) { sa2v_wr32(rt, a[0] + CS_OWNER, next); sa2v_cs_handoffs++; return 0; }   /* only that thread was woken */
        sa2v_wr32(rt, a[0] + CS_OWNER, 0);
        if (rt->hooks.wake) rt->hooks.wake(rt, SA2V_WAIT_CS, a[0]);
    }
    return 0;
}

/* ---- events, mutexes, semaphores */
static uint32_t make_event(sa2v_rt *rt, uint32_t manual, uint32_t initial) {
    uint32_t h = sa2v_handle_new(rt, SA2V_H_EVENT, "event");
    sa2v_handle *p = sa2v_handle_get(rt, h);
    if (!p) { sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY); return 0; }
    p->manual_reset = manual != 0; p->signalled = initial != 0;
    sa2v_set_error(rt, 0);
    return h;
}
H(h_CreateEvent) { return make_event(rt, a[1], a[2]); }       /* CreateEventA/W (lpAttr, manual, initial, name) */

/* SetEvent (pulse = 0) / PulseEvent (pulse = 1). A pulse releases the threads that are waiting now: all of
 * them for a manual-reset event, one for an auto-reset event; the event ends up non-signalled. */
int sa2v_event_set(sa2v_rt *rt, uint32_t h, int pulse) {
    sa2v_handle *p = sa2v_handle_get(rt, h);
    if (!p || p->kind != SA2V_H_EVENT) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); return 0; }
    if (pulse) {
        p->pulses++;
        if (!p->manual_reset) p->token = p->nwait ? 1u : 0u;
    } else { p->signalled = 1; p->sets++; }
    if (rt->hooks.wake) rt->hooks.wake(rt, SA2V_WAIT_EVENT, h);
    return 1;
}
H(h_SetEvent) { return (uint32_t)sa2v_event_set(rt, a[0], 0); }
H(h_PulseEvent) { return (uint32_t)sa2v_event_set(rt, a[0], 1); }
H(h_ResetEvent) {
    sa2v_handle *p = sa2v_handle_get(rt, a[0]);
    if (!p || p->kind != SA2V_H_EVENT) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); return 0; }
    p->signalled = 0; p->resets++;
    return 1;
}
/* CreateMutexW(attr, initialOwner, name): one process, so a name is always new (GetLastError 0), as OpenSA2. */
H(h_CreateMutexW) {
    uint32_t h = sa2v_handle_new(rt, SA2V_H_MUTEX, "mutex");
    sa2v_handle *p = sa2v_handle_get(rt, h);
    if (!p) { sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY); return 0; }
    if (a[1]) { p->aux = sa2v_cur_thread(rt)->tid; p->sets = 1; }
    sa2v_set_error(rt, 0);
    return h;
}
H(h_ReleaseMutex) {
    sa2v_handle *p = sa2v_handle_get(rt, a[0]);
    if (!p || p->kind != SA2V_H_MUTEX) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); return 0; }
    if (p->sets == 0 || p->aux != sa2v_cur_thread(rt)->tid) { sa2v_set_error(rt, SA2V_ERR_NOT_OWNER); return 0; }
    if (--p->sets == 0) { p->aux = 0; if (rt->hooks.wake) rt->hooks.wake(rt, SA2V_WAIT_EVENT, a[0]); }
    return 1;
}
/* CreateSemaphoreA/W(attr, initial, maximum, name) */
H(h_CreateSemaphore) {
    if ((int32_t)a[2] <= 0 || (int32_t)a[1] < 0 || a[1] > a[2]) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    uint32_t h = sa2v_handle_new(rt, SA2V_H_SEMAPHORE, "semaphore");
    sa2v_handle *p = sa2v_handle_get(rt, h);
    if (!p) { sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY); return 0; }
    p->aux = a[1]; p->obj = a[2];
    sa2v_set_error(rt, 0);
    return h;
}
H(h_ReleaseSemaphore) {   /* (h, count, *previous) */
    sa2v_handle *p = sa2v_handle_get(rt, a[0]);
    if (!p || p->kind != SA2V_H_SEMAPHORE) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); return 0; }
    if ((int32_t)a[1] <= 0) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    if (a[1] > p->obj - p->aux) { sa2v_set_error(rt, SA2V_ERR_TOO_MANY_POSTS); return 0; }
    if (a[2]) sa2v_wr32(rt, a[2], p->aux);
    p->aux += a[1];
    if (rt->hooks.wake) rt->hooks.wake(rt, SA2V_WAIT_EVENT, a[0]);
    return 1;
}

/* ---- waiting. One implementation for WaitForSingleObject and WaitForMultipleObjects. */
#define MAX_WAIT 64u
static int waitable(const sa2v_handle *p) {
    return p->kind == SA2V_H_EVENT || p->kind == SA2V_H_MUTEX || p->kind == SA2V_H_THREAD || p->kind == SA2V_H_SEMAPHORE;
}
static int ready(const sa2v_handle *p, uint32_t me) {
    switch (p->kind) {
    case SA2V_H_MUTEX:     return p->sets == 0 || p->aux == me;
    case SA2V_H_SEMAPHORE: return p->aux > 0;
    default:               return p->signalled != 0;
    }
}
static void take(sa2v_handle *p, uint32_t me) {
    switch (p->kind) {
    case SA2V_H_MUTEX:     p->aux = me; p->sets++; break;
    case SA2V_H_SEMAPHORE: p->aux--; break;
    case SA2V_H_EVENT:     if (!p->manual_reset) p->signalled = 0; break;
    default: break;
    }
}
/* A PulseEvent that happened while we waited counts as a signal (manual: for everyone; auto: for one). */
static int pulse_hit(sa2v_handle *p, uint32_t gen) {
    if (p->kind != SA2V_H_EVENT || p->pulses == gen) return 0;
    if (p->manual_reset) return 1;
    if (p->token) { p->token--; return 1; }
    return 0;
}

static uint32_t wait_objects(sa2v_rt *rt, const char *who, unsigned n, const uint32_t *hs, int all, uint32_t ms) {
    sa2v_handle *p[MAX_WAIT]; uint32_t gen[MAX_WAIT];
    if (n == 0 || n > MAX_WAIT) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return WAIT_FAILED_; }
    for (unsigned i = 0; i < n; i++) {
        p[i] = sa2v_handle_get(rt, hs[i]);
        if (!p[i]) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); return WAIT_FAILED_; }
        if (!waitable(p[i])) {
            sa2v_trap(rt, "%s(%#x): handle kind %d is not modelled (events, mutexes, semaphores, threads only)", who, hs[i], p[i]->kind);
            return WAIT_FAILED_;
        }
        p[i]->waits++;
    }
    const uint32_t me = sa2v_cur_thread(rt)->tid;
    const uint64_t t_start = sa2v_now_us(rt);
    for (;;) {
        if (all) {
            unsigned k;
            for (k = 0; k < n; k++) if (!ready(p[k], me)) break;
            if (k == n) { for (k = 0; k < n; k++) take(p[k], me); return WAIT_OBJECT_0; }
        } else {
            for (unsigned k = 0; k < n; k++) if (ready(p[k], me)) { take(p[k], me); return WAIT_OBJECT_0 + k; }
        }
        if (ms == 0) return WAIT_TIMEOUT_;
        uint32_t rem = ms;
        if (ms != INFINITE_) {
            uint64_t el = (sa2v_now_us(rt) - t_start) / 1000u;
            if (el >= ms) return WAIT_TIMEOUT_;
            rem = ms - (uint32_t)el;
        }
        for (unsigned k = 0; k < n; k++) { gen[k] = p[k]->pulses; p[k]->nwait++; }
        int kind = n > 1 ? SA2V_WAIT_MULTI : (p[0]->kind == SA2V_H_THREAD ? SA2V_WAIT_THREAD : SA2V_WAIT_EVENT);
        int w = rt->hooks.block ? rt->hooks.block(rt, kind, hs[0], rem) : SA2V_WAKE_NEVER;
        for (unsigned k = 0; k < n; k++) p[k]->nwait--;
        if (w == SA2V_WAKE_TIMEOUT) return WAIT_TIMEOUT_;
        if (w == SA2V_WAKE_NEVER) {
            if (ms != INFINITE_) {                 /* nothing can signal it: the time passes, then it times out */
                sa2v_clock_advance_us(rt, (uint64_t)rem * 1000u);
                return WAIT_TIMEOUT_;
            }
            sa2v_trap(rt, "%s(%#x, INFINITE) on an unsignalled %s and no other guest thread can run: this wait has no end",
                      who, hs[0], p[0]->name);
            return WAIT_FAILED_;
        }
        for (unsigned k = 0; k < n; k++) if (pulse_hit(p[k], gen[k])) return WAIT_OBJECT_0 + k;
    }
}

H(h_WaitForSingleObject) { return wait_objects(rt, "WaitForSingleObject", 1, &a[0], 0, a[1]); }
/* (count, handles*, waitAll, ms) */
H(h_WaitForMultipleObjects) {
    uint32_t hs[MAX_WAIT];
    if (a[0] == 0 || a[0] > MAX_WAIT) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return WAIT_FAILED_; }
    for (unsigned i = 0; i < a[0]; i++) hs[i] = sa2v_rd32(rt, a[1] + 4u * i);
    if (rt->trapped) return WAIT_FAILED_;
    return wait_objects(rt, "WaitForMultipleObjects", a[0], hs, a[2] != 0, a[3]);
}

H(h_Sleep) {
    if (rt->hooks.block) {
        int w = rt->hooks.block(rt, SA2V_WAIT_SLEEP, 0, a[0]);
        if (w == SA2V_WAKE_NEVER && a[0] == INFINITE_) sa2v_trap(rt, "Sleep(INFINITE): no other guest thread can run, this sleep has no end");
    } else sa2v_clock_advance_us(rt, (uint64_t)a[0] * 1000u);
    return 0;
}
/* SwitchToThread: nonzero when another thread ran */
H(h_SwitchToThread) {
    (void)a;
    if (!rt->hooks.block) return 0;
    return rt->hooks.block(rt, SA2V_WAIT_SLEEP, 0, 0) == SA2V_WAKE_SIGNAL ? 1u : 0u;
}

#define K "kernel32.dll"
const sa2v_binding sa2v_bind_sync[] = {
    {K, "InitializeCriticalSection", h_InitializeCriticalSection, SA2V_B_REAL},
    {K, "InitializeCriticalSectionAndSpinCount", h_InitializeCriticalSectionAndSpinCount, SA2V_B_REAL},
    {K, "DeleteCriticalSection", h_DeleteCriticalSection, SA2V_B_REAL},
    {K, "EnterCriticalSection", h_EnterCriticalSection, SA2V_B_REAL},
    {K, "LeaveCriticalSection", h_LeaveCriticalSection, SA2V_B_REAL},
    {K, "CreateEventA", h_CreateEvent, SA2V_B_REAL}, {K, "CreateEventW", h_CreateEvent, SA2V_B_REAL},
    {K, "SetEvent", h_SetEvent, SA2V_B_REAL}, {K, "ResetEvent", h_ResetEvent, SA2V_B_REAL},
    {K, "PulseEvent", h_PulseEvent, SA2V_B_REAL},
    {K, "CreateMutexW", h_CreateMutexW, SA2V_B_REAL}, {K, "ReleaseMutex", h_ReleaseMutex, SA2V_B_REAL},
    {K, "CreateSemaphoreA", h_CreateSemaphore, SA2V_B_REAL}, {K, "CreateSemaphoreW", h_CreateSemaphore, SA2V_B_REAL},
    {K, "ReleaseSemaphore", h_ReleaseSemaphore, SA2V_B_REAL},
    {K, "WaitForSingleObject", h_WaitForSingleObject, SA2V_B_REAL},
    {K, "WaitForMultipleObjects", h_WaitForMultipleObjects, SA2V_B_REAL},
    {K, "Sleep", h_Sleep, SA2V_B_REAL}, {K, "SwitchToThread", h_SwitchToThread, SA2V_B_REAL},
    {NULL, NULL, NULL, 0}
};
