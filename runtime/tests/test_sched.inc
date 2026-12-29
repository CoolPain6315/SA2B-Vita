/* Scheduler tests (included into test_runtime.c; shares its helpers). Guest "code" is a table of C functions that
 * call the imports through the real dispatcher, each guest thread with its own register state and stack. */
#include "sa2v_sched.h"

static sa2v_sched g_s;
typedef uint32_t (*gfn_t)(uint32_t arg);
#define MAXFN 16
static gfn_t g_fn[MAXFN];
static char g_log[256];
static unsigned g_loglen;
static void logc(char c) { if (g_loglen + 1 < sizeof g_log) { g_log[g_loglen++] = c; g_log[g_loglen] = 0; } }

static uint32_t sched_run(sa2v_rt *rt, unsigned thread, uint32_t top, uint32_t fn, unsigned nargs, const uint32_t *args, void *ctx) {
    (void)rt; (void)thread; (void)top; (void)ctx; (void)nargs;
    if (fn == 0 || fn > MAXFN || !g_fn[fn - 1]) return 0xBAD;
    return g_fn[fn - 1](args[0]);
}
/* fresh runtime + scheduler. real_clock: use the monotonic host clock instead of the virtual one. */
static void sched_setup(int real_clock) {
    setup();
    memset(g_fn, 0, sizeof g_fn); g_log[0] = 0; g_loglen = 0;
    if (real_clock) g_rt.clock = sa2v_clock_posix;
    sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
    c.run = sched_run;
    c.guest_stack_base = 0x340000u; c.guest_stack_stride = 0x10000u;
    sa2v_sched_init(&g_s, &g_rt, &c);
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) g_ts_top[i] = sa2v_sched_guest_stack_top(&g_s, i);
    sa2v_sched_attach_main(&g_s);
    g_sched_active = 1;
}
static void sched_teardown(void) {
    sa2v_sched_shutdown(&g_s);
    g_sched_active = 0;
}
static uint32_t mkthread(unsigned fnidx, uint32_t param, uint32_t flags, uint32_t *tid) {
    return K32("CreateThread", 0, 0, fnidx, param, flags, tid ? SCRATCH + 0x800 : 0);
}
static uint32_t newev(int manual, int init) { return K32("CreateEventA", 0, manual, init, 0); }
#define WAIT(h, ms) K32("WaitForSingleObject", (h), (ms))
#define INF 0xFFFFFFFFu

/* ---- 1. create, run, exit code, thread ids, wait on the thread handle */
static uint32_t th_basic(uint32_t p) { logc((char)p); CHECK(K32("GetCurrentThreadId") != 0x1000); return 77; }
static void test_sched_basic(void) {
    printf("scheduler: create / run / join / exit code\n");
    sched_setup(0);
    g_fn[0] = th_basic;
    uint32_t h = mkthread(1, 'A', 0, (uint32_t *)1);
    CHECK(h != 0);
    uint32_t tid = sa2v_rd32(&g_rt, SCRATCH + 0x800);
    CHECK(tid != 0 && tid != 0x1000);
    CHECK_EQ(g_loglen, 0);                                   /* no preemption: nothing ran yet */
    K32("GetExitCodeThread", h, SCRATCH + 0x900);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x900), 259);        /* STILL_ACTIVE */
    CHECK_EQ(WAIT(h, INF), 0);
    CHECK(strcmp(g_log, "A") == 0);
    K32("GetExitCodeThread", h, SCRATCH + 0x900);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x900), 77);
    CHECK_EQ(WAIT(h, 0), 0);                                 /* a finished thread stays signalled */
    CHECK_EQ(K32("CloseHandle", h), 1);
    CHECK_EQ(g_rt.cur, 0);
    sched_teardown();
}

/* ---- 2. round robin: the interleaving is a function of the program */
static uint32_t th_rr(uint32_t p) { for (int i = 0; i < 3; i++) { logc((char)p); K32("Sleep", 0); } return 0; }
static void run_rr(char *out) {
    sched_setup(0);
    g_fn[0] = th_rr;
    uint32_t hs[3];
    for (int i = 0; i < 3; i++) hs[i] = mkthread(1, (uint32_t)('A' + i), 0, 0);
    for (int i = 0; i < 3; i++) sa2v_wr32(&g_rt, SCRATCH + 0xA00 + 4 * i, hs[i]);
    CHECK_EQ(K32("WaitForMultipleObjects", 3, SCRATCH + 0xA00, 1, INF), 0);
    strcpy(out, g_log);
    sched_teardown();
}
static void test_sched_roundrobin(void) {
    printf("scheduler: round-robin hand-off, deterministic\n");
    char a[64], b[64];
    run_rr(a); run_rr(b);
    CHECK(strcmp(a, "ABCABCABC") == 0);
    CHECK(strcmp(a, b) == 0);
    sched_setup(0);
    CHECK_EQ(K32("Sleep", 0), 0);                            /* alone: yielding changes nothing */
    CHECK_EQ(CALL("kernel32.dll", "SwitchToThread"), 0);
    g_fn[0] = th_rr;
    uint32_t h = mkthread(1, 'Z', 0, 0);
    CHECK_EQ(CALL("kernel32.dll", "SwitchToThread"), 1);     /* another thread ran */
    CHECK_EQ(WAIT(h, INF), 0);
    sched_teardown();
}

/* ---- 3. events: ping-pong with auto-reset events, wait timeouts on the virtual clock */
static uint32_t g_ev1, g_ev2;
static uint32_t th_pong(uint32_t p) { (void)p; CHECK_EQ(WAIT(g_ev1, INF), 0); logc('b'); K32("SetEvent", g_ev2); return 0; }
static uint32_t th_sleeper(uint32_t p) { for (int i = 0; i < 20; i++) K32("Sleep", p); return 0; }
static void test_sched_events(void) {
    printf("scheduler: events, timeouts\n");
    sched_setup(0);
    g_ev1 = newev(0, 0); g_ev2 = newev(0, 0);
    g_fn[0] = th_pong;
    uint32_t h = mkthread(1, 0, 0, 0);
    logc('a'); K32("SetEvent", g_ev1);
    CHECK_EQ(WAIT(g_ev2, INF), 0);
    logc('c');
    CHECK(strcmp(g_log, "abc") == 0);
    CHECK_EQ(WAIT(h, INF), 0);
    /* a timed-out wait while another thread keeps sleeping: exactly the timeout passes on the virtual clock */
    g_fn[1] = th_sleeper;
    uint32_t h2 = mkthread(2, 7, 0, 0);
    uint64_t t0 = sa2v_now_us(&g_rt);
    CHECK_EQ(WAIT(g_ev1, 50), 0x102);
    CHECK_EQ(sa2v_now_us(&g_rt) - t0, 50000);
    CHECK_EQ(WAIT(g_ev1, 0), 0x102);                         /* poll */
    CHECK_EQ(WAIT(h2, INF), 0);
    CHECK_EQ(sa2v_now_us(&g_rt) - t0, 140000);               /* 20 sleeps of 7 ms */
    /* bad handle, wait on a heap handle */
    CHECK_EQ(WAIT(0xDEAD0, 0), 0xFFFFFFFFu);
    sched_teardown();
}

/* ---- 4. mutex, semaphore, critical section, WaitForMultipleObjects any/all */
static uint32_t g_mx, g_sem, g_cs;
static uint32_t th_mx(uint32_t p) { (void)p; CHECK_EQ(WAIT(g_mx, INF), 0); logc('m'); K32("Sleep", 30); K32("ReleaseMutex", g_mx); logc('r'); return 0; }
static uint32_t th_cs(uint32_t p) { (void)p; K32("EnterCriticalSection", g_cs); logc('1'); K32("Sleep", 10); logc('2'); K32("LeaveCriticalSection", g_cs); return 0; }
static void test_sched_sync_objects(void) {
    printf("scheduler: mutex / semaphore / critical section / multiple-object waits\n");
    sched_setup(0);
    g_mx = K32("CreateMutexW", 0, 0, 0);
    g_fn[0] = th_mx;
    uint32_t h = mkthread(1, 0, 0, 0);
    K32("Sleep", 1);                                         /* let it take the mutex */
    CHECK_EQ(WAIT(g_mx, 20), 0x102);                         /* held for 30 ms: times out */
    CHECK_EQ(K32("ReleaseMutex", g_mx), 0);                  /* not the owner */
    CHECK_EQ(K32("GetLastError"), SA2V_ERR_NOT_OWNER);
    CHECK_EQ(WAIT(g_mx, INF), 0);                            /* acquired once the thread released it */
    CHECK(strcmp(g_log, "mr") == 0);
    CHECK_EQ(WAIT(g_mx, 0), 0);                              /* recursive for the owner */
    K32("ReleaseMutex", g_mx); K32("ReleaseMutex", g_mx);
    CHECK_EQ(K32("ReleaseMutex", g_mx), 0);
    WAIT(h, INF);

    g_sem = K32("CreateSemaphoreA", 0, 1, 2, 0);
    CHECK_EQ(WAIT(g_sem, 0), 0);
    CHECK_EQ(WAIT(g_sem, 0), 0x102);
    CHECK_EQ(K32("ReleaseSemaphore", g_sem, 2, SCRATCH + 0x900), 1);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x900), 0);
    CHECK_EQ(K32("ReleaseSemaphore", g_sem, 1, 0), 0);       /* would exceed the maximum */
    CHECK_EQ(K32("GetLastError"), SA2V_ERR_TOO_MANY_POSTS);
    uint32_t e1 = newev(1, 0), e2 = newev(1, 0);
    sa2v_wr32(&g_rt, SCRATCH + 0xA00, e1); sa2v_wr32(&g_rt, SCRATCH + 0xA04, e2); sa2v_wr32(&g_rt, SCRATCH + 0xA08, g_sem);
    K32("SetEvent", e2);
    CHECK_EQ(K32("WaitForMultipleObjects", 3, SCRATCH + 0xA00, 0, 0), 1);          /* any: index of the first ready */
    CHECK_EQ(K32("WaitForMultipleObjects", 3, SCRATCH + 0xA00, 1, 5), 0x102);       /* all: e1 is not set */
    K32("SetEvent", e1);
    CHECK_EQ(K32("WaitForMultipleObjects", 3, SCRATCH + 0xA00, 1, 0), 0);           /* all ready; takes one semaphore count */
    CHECK_EQ(K32("WaitForMultipleObjects", 0, SCRATCH + 0xA00, 0, 0), 0xFFFFFFFFu);

    g_cs = SCRATCH + 0x1000;
    K32("InitializeCriticalSection", g_cs);
    g_log[0] = 0; g_loglen = 0;
    g_fn[1] = th_cs;
    uint32_t h2 = mkthread(2, 0, 0, 0);
    K32("Sleep", 1);                                         /* thread is inside the section, sleeping */
    K32("EnterCriticalSection", g_cs); logc('M'); K32("LeaveCriticalSection", g_cs);
    CHECK(strcmp(g_log, "12M") == 0);
    WAIT(h2, INF);
    sched_teardown();
}

/* ---- 5. suspend / resume / ExitThread / pulse / deadlock */
static uint32_t th_flag(uint32_t p) { logc((char)p); return 3; }
static uint32_t th_exit(uint32_t p) { (void)p; logc('x'); K32("ExitThread", 5); logc('!'); return 9; }
static uint32_t g_selfh;
static uint32_t th_selfsusp(uint32_t p) { (void)p; logc('s'); K32("SuspendThread", g_selfh); logc('t'); return 0; }
static uint32_t g_pev;
static uint32_t th_pulsed(uint32_t p) { (void)p; CHECK_EQ(WAIT(g_pev, INF), 0); logc('p'); return 0; }
static void test_sched_suspend_exit(void) {
    printf("scheduler: suspend/resume, ExitThread, PulseEvent, deadlock\n");
    sched_setup(0);
    g_fn[0] = th_flag; g_fn[1] = th_exit; g_fn[3] = th_pulsed;
    uint32_t h = mkthread(1, 'F', 4 /*CREATE_SUSPENDED*/, 0);
    K32("Sleep", 5);
    CHECK_EQ(g_loglen, 0);                                   /* suspended threads do not run */
    CHECK_EQ(K32("ResumeThread", h), 1);                     /* previous suspend count */
    CHECK_EQ(K32("ResumeThread", h), 0);
    CHECK_EQ(WAIT(h, INF), 0);
    CHECK(strcmp(g_log, "F") == 0);
    CHECK_EQ(K32("ResumeThread", h), 0xFFFFFFFFu);           /* thread already ended */
    /* suspend a thread that is already created: count stacks */
    uint32_t h2 = mkthread(2, 0, 4, 0);
    CHECK_EQ(K32("SuspendThread", h2), 1);
    CHECK_EQ(K32("ResumeThread", h2), 2); CHECK_EQ(K32("ResumeThread", h2), 1);
    g_loglen = 0; g_log[0] = 0;
    CHECK_EQ(WAIT(h2, INF), 0);
    CHECK(strcmp(g_log, "x") == 0);                          /* '!' after ExitThread never runs */
    K32("GetExitCodeThread", h2, SCRATCH + 0x900);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x900), 5);
    /* a thread suspending itself waits for ResumeThread */
    g_fn[2] = th_selfsusp;
    g_loglen = 0; g_log[0] = 0;
    uint32_t h3 = mkthread(3, 0, 4, 0);
    g_selfh = h3;
    K32("ResumeThread", h3);
    CHECK_EQ(WAIT(h3, 10), 0x102);
    CHECK(strcmp(g_log, "s") == 0);                          /* it suspended itself and stays stopped */
    K32("ResumeThread", h3);
    CHECK_EQ(WAIT(h3, INF), 0);
    CHECK(strcmp(g_log, "st") == 0);
    /* PulseEvent releases the current waiters of a manual-reset event and leaves it non-signalled */
    g_pev = newev(1, 0);
    g_loglen = 0; g_log[0] = 0;
    uint32_t h4 = mkthread(4, 0, 0, 0);
    K32("Sleep", 1);
    CALL("kernel32.dll", "PulseEvent", g_pev);
    CHECK_EQ(WAIT(h4, INF), 0);
    CHECK(strcmp(g_log, "p") == 0);
    CHECK_EQ(WAIT(g_pev, 0), 0x102);
    /* nothing can ever wake the main thread: traps by name instead of hanging */
    g_rt.on_trap = count_trap; g_trap_hits = 0;
    uint32_t never = newev(0, 0);
    WAIT(never, INF);                                        /* the trap aborts the call */
    CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "WaitForSingleObject")); g_rt.trapped = 0;
    g_rt.on_trap = NULL;
    sched_teardown();
}

/* ---- 6. thread slots are reused, limits, stack sizes */
static uint32_t th_nop(uint32_t p) { return p; }
static int deep(int n) { volatile char buf[2048]; buf[0] = (char)n; buf[2047] = 1; return n ? deep(n - 1) + buf[0] + buf[2047] - n : 1; }
static uint32_t th_deep(uint32_t p) { return (uint32_t)deep((int)p); }
static void test_sched_slots_stacks(void) {
    printf("scheduler: slot reuse, limits, host stack sizes\n");
    sched_setup(0);
    g_fn[0] = th_nop;
    for (int i = 0; i < 40; i++) {                           /* far more than 15 slots, one after the other */
        uint32_t h = mkthread(1, (uint32_t)i, 0, 0);
        CHECK(h != 0);
        if (!h) break;
        CHECK_EQ(WAIT(h, INF), 0);
        K32("GetExitCodeThread", h, SCRATCH + 0x900);
        CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x900), (uint32_t)i);
        K32("CloseHandle", h);
    }
    CHECK(g_s.reused >= 25);
    /* all slots busy -> CreateThread fails with ERROR_NOT_ENOUGH_MEMORY, nothing leaks */
    uint32_t hs[16]; int n = 0;
    for (; n < 16; n++) { hs[n] = mkthread(1, 0, 4, 0); if (!hs[n]) break; }
    CHECK_EQ(n, 15);
    CHECK_EQ(K32("GetLastError"), SA2V_ERR_NOT_ENOUGH_MEMORY);
    for (int i = 0; i < n; i++) { K32("ResumeThread", hs[i]); WAIT(hs[i], INF); K32("CloseHandle", hs[i]); }
    /* host stack sizes: default 256 KiB, one-shot override, a deep recursion fits in the default */
    g_fn[1] = th_deep;
    uint32_t h = mkthread(2, 40 /*~80 KiB of frames*/, 0, 0);
    CHECK_EQ(g_s.t[g_rt.nthreads > 1 ? 1 : 1].host_stack, SA2V_STACK_WORKER_DEFAULT);
    CHECK_EQ(WAIT(h, INF), 0);
    g_s.next_stack_bytes = 96 * 1024;
    h = mkthread(1, 0, 0, 0);
    int slot = 0;
    for (int i = 1; i < 16; i++) if (g_s.t[i].handle == h && g_s.t[i].state == SA2V_TS_READY) slot = i;
    CHECK(slot > 0); CHECK_EQ(g_s.t[slot].host_stack, 96 * 1024);
    CHECK_EQ(g_s.next_stack_bytes, 0);
    WAIT(h, INF);
    CHECK_EQ(sa2v_plat_fp_init(), 0);                        /* host: no FPSCR; on the Vita it returns FZ|DN bits = 0 after clearing */
    sched_teardown();
}

/* ---- 7. timeSetEvent: periodic callback thread, one-shot, event-set flavour, kill */
static uint32_t g_ticks, g_tick_user;
static uint32_t sched_run_timer(sa2v_rt *rt, unsigned thread, uint32_t top, uint32_t fn, unsigned nargs, const uint32_t *args, void *ctx) {
    (void)rt; (void)thread; (void)top; (void)ctx;
    if (fn == 0x401000 && nargs == 5) { g_ticks++; g_tick_user = args[2]; CHECK_EQ(args[0] != 0, 1); CHECK_EQ(args[3], 0); return 0; }
    return sched_run(rt, thread, top, fn, nargs, args, ctx);
}
static void test_sched_timers(void) {
    printf("scheduler: winmm timers\n");
    sched_setup(0);
    g_s.cfg.run = sched_run_timer;
    g_ticks = 0;
    uint32_t id = CALL("winmm.dll", "timeSetEvent", 10, 1, 0x401000, 0xCAFE, 1 /*periodic*/);
    CHECK(id != 0);
    K32("Sleep", 105);
    CHECK_EQ(g_ticks, 10);                                   /* due at 10,20,...,100 ms */
    CHECK_EQ(g_tick_user, 0xCAFE);
    CHECK_EQ(CALL("winmm.dll", "timeKillEvent", id), 0);
    K32("Sleep", 100);
    CHECK_EQ(g_ticks, 10);                                   /* killed: no more ticks */
    /* one-shot that sets an event (TIME_CALLBACK_EVENT_SET = 0x10) wakes a waiting thread */
    uint32_t ev = newev(0, 0);
    uint64_t t0 = sa2v_now_us(&g_rt);
    CALL("winmm.dll", "timeSetEvent", 25, 1, ev, 0, 0x10);
    CHECK_EQ(WAIT(ev, INF), 0);
    CHECK_EQ(sa2v_now_us(&g_rt) - t0, 25000);
    CHECK_EQ(g_ticks, 10);
    /* a one-shot function timer fires once */
    CALL("winmm.dll", "timeSetEvent", 5, 1, 0x401000, 1, 0);
    K32("Sleep", 50);
    CHECK_EQ(g_ticks, 11);
    sched_teardown();
}

/* ---- 8. real clock: Sleep really sleeps, a timer thread ticks in real time */
static void test_sched_real_clock(void) {
    printf("scheduler: real clock\n");
    sched_setup(1);
    g_s.cfg.run = sched_run_timer;
    uint64_t t0 = sa2v_now_us(&g_rt);
    K32("Sleep", 30);
    uint64_t dt = sa2v_now_us(&g_rt) - t0;
    CHECK(dt >= 29000 && dt < 400000);
    g_ticks = 0;
    CALL("winmm.dll", "timeSetEvent", 10, 1, 0x401000, 1, 1);
    K32("Sleep", 100);
    CHECK(g_ticks >= 5 && g_ticks <= 11);
    uint32_t ev = newev(0, 0);
    t0 = sa2v_now_us(&g_rt);
    CHECK_EQ(WAIT(ev, 40), 0x102);
    dt = sa2v_now_us(&g_rt) - t0;
    CHECK(dt >= 39000 && dt < 400000);
    sched_teardown();
}

/* ---- 9. thread 0 on its own 2 MiB host stack (run_main) */
static int main_body(void *arg) {
    sa2v_sched *s = (sa2v_sched *)arg;
    CHECK_EQ(g_rt.cur, 0);
    CHECK(deep(450) != 12345);                               /* ~0.9 MB of frames: does not fit a 512 KiB default pthread stack */
    CHECK_EQ(K32("Sleep", 2), 0);
    (void)s;
    return 42;
}
static void test_sched_run_main(void) {
    printf("scheduler: main thread with a 2 MiB host stack\n");
    setup();
    sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
    CHECK_EQ(c.main_stack_bytes, 2u * 1024 * 1024); CHECK_EQ(c.worker_stack_bytes, 256u * 1024);
    c.run = sched_run;
    sa2v_sched_init(&g_s, &g_rt, &c);
    g_sched_active = 1;
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) g_ts_top[i] = 0;
    CHECK_EQ(sa2v_sched_run_main(&g_s, main_body, &g_s), 42);
    g_sched_active = 0;
}

/* ---- 10. own-core mode: own threads really run concurrently with the baton holder; the sync shims are real
 * cross-core primitives. Every import goes through the runtime lock (O32), as the translator glue does it. */
static __thread unsigned tl_me;                              /* this host thread's scheduler slot */
#define O32(name, ...) ({ unsigned _m = tl_me; g_rt.hooks.rt_enter(&g_rt, _m); uint32_t _r = K32(name, ##__VA_ARGS__); g_rt.hooks.rt_exit(&g_rt, _m); _r; })
#define OWN 0x80000000u                                      /* thread parameter flag: become an own thread */
static volatile uint32_t g_own_err, g_own_progress, g_main_spinning;
static uint32_t g_ocs, g_oev1, g_oev2, g_ostop;
#define OWN_N 20000u
static uint32_t own_run(sa2v_rt *rt, unsigned thread, uint32_t top, uint32_t fn, unsigned nargs, const uint32_t *args, void *ctx) {
    tl_me = thread;
    if (args[0] & OWN) { if (!rt->hooks.go_own(rt, thread)) __atomic_fetch_add(&g_own_err, 1, __ATOMIC_RELAXED); }
    uint32_t a = args[0] & ~OWN;
    return sched_run(rt, thread, top, fn, nargs, &a, ctx);
}
/* the counter at SCRATCH+0x1100 is only touched inside the guest critical section; +0x1104 by InterlockedIncrement */
static void own_cs_loop(unsigned n) {
    for (unsigned i = 0; i < n; i++) {
        O32("EnterCriticalSection", g_ocs);
        uint32_t v; memcpy(&v, g_mem + SCRATCH + 0x1100, 4);   /* plain guest memory access, as translated code does */
        for (volatile int k = 0; k < 20; k++) {}               /* widen the window a lost update would need */
        v++; memcpy(g_mem + SCRATCH + 0x1100, &v, 4);
        O32("LeaveCriticalSection", g_ocs);
        O32("InterlockedIncrement", SCRATCH + 0x1104);
    }
}
static uint32_t th_own_cs(uint32_t p) { (void)p; own_cs_loop(OWN_N); return 1; }
static uint32_t th_own_pong(uint32_t p) {                    /* ping-pong with the main thread through auto-reset events */
    for (unsigned i = 0; i < p; i++) { if (O32("WaitForSingleObject", g_oev1, INF) != 0) g_own_err++; O32("SetEvent", g_oev2); }
    return 2;
}
static uint32_t th_own_ticker(uint32_t p) {                  /* sleeps in real time while the baton holder never yields */
    (void)p;
    while (O32("WaitForSingleObject", g_ostop, 0) != 0) { O32("Sleep", 2); __atomic_fetch_add(&g_own_progress, 1, __ATOMIC_RELAXED); }
    return 3;
}
static uint32_t th_own_setter(uint32_t p) { O32("Sleep", p); O32("SetEvent", g_oev1); return 4; }
static uint32_t th_baton_sleeper(uint32_t p) { for (unsigned i = 0; i < 10; i++) O32("Sleep", p); return 5; }
/* CS handoff: an own thread re-enters one critical section back to back (holds of ~300 us, like CRI's renderer); the
 * counter at SCRATCH+0x1200 counts completed holds (written inside the CS). */
static volatile uint32_t g_hold_stop;
static uint32_t th_own_rehold(uint32_t p) {
    (void)p;
    while (!__atomic_load_n(&g_hold_stop, __ATOMIC_ACQUIRE)) {
        O32("EnterCriticalSection", g_ocs);
        const uint64_t t0 = sa2v_plat_mono_us(); while (sa2v_plat_mono_us() - t0 < 300) {}
        uint32_t v; memcpy(&v, g_mem + SCRATCH + 0x1200, 4); v++; memcpy(g_mem + SCRATCH + 0x1200, &v, 4);
        O32("LeaveCriticalSection", g_ocs);
    }
    return 6;
}
/* the main thread takes the CS `trials` times while the own thread re-holds it; returns the most holds completed meanwhile */
static uint32_t rehold_trial(int trials) {
    g_fn[5] = th_own_rehold; __atomic_store_n(&g_hold_stop, 0, __ATOMIC_RELEASE); sa2v_wr32(&g_rt, SCRATCH + 0x1200, 0);
    uint32_t h = O32("CreateThread", 0, 0, 6, OWN, 0, 0), worst = 0;
    while (sa2v_rd32(&g_rt, SCRATCH + 0x1200) < 3) O32("Sleep", 1);   /* the new thread starts once the baton is free */
    for (int k = 0; k < trials; k++) {
        const uint32_t c0 = sa2v_rd32(&g_rt, SCRATCH + 0x1200);
        O32("EnterCriticalSection", g_ocs);
        const uint32_t c1 = sa2v_rd32(&g_rt, SCRATCH + 0x1200);
        O32("LeaveCriticalSection", g_ocs);
        if (c1 - c0 > worst) worst = c1 - c0;
        O32("Sleep", 1);
    }
    __atomic_store_n(&g_hold_stop, 1, __ATOMIC_RELEASE);
    CHECK_EQ(O32("WaitForSingleObject", h, 2000), 0);
    return worst;
}
static void test_sched_own_core(void) {
    printf("scheduler: own-core mode (concurrent own threads, cross-core critical sections, events, idle baton)\n");
    setup();
    memset(g_fn, 0, sizeof g_fn); g_log[0] = 0; g_loglen = 0;
    g_rt.clock = sa2v_clock_posix;
    sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
    c.run = own_run; c.own_threads = 1;
    c.guest_stack_base = 0x340000u; c.guest_stack_stride = 0x10000u;
    sa2v_sched_init(&g_s, &g_rt, &c);
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) g_ts_top[i] = sa2v_sched_guest_stack_top(&g_s, i);
    sa2v_sched_attach_main(&g_s);
    g_sched_active = 1; tl_me = 0;
    CHECK(g_rt.hooks.rt_enter && g_rt.hooks.go_own);
    g_own_err = 0;
    /* 1. two own threads and the main thread hammer one critical section and one Interlocked counter */
    g_ocs = SCRATCH + 0x1000; O32("InitializeCriticalSection", g_ocs);
    sa2v_wr32(&g_rt, SCRATCH + 0x1100, 0); sa2v_wr32(&g_rt, SCRATCH + 0x1104, 0);
    g_fn[0] = th_own_cs;
    uint32_t h1 = O32("CreateThread", 0, 0, 1, OWN | 1, 0, 0), h2 = O32("CreateThread", 0, 0, 1, OWN | 2, 0, 0);
    own_cs_loop(OWN_N);
    CHECK_EQ(O32("WaitForSingleObject", h1, INF), 0); CHECK_EQ(O32("WaitForSingleObject", h2, INF), 0);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x1100), 3 * OWN_N);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x1104), 3 * OWN_N);
    CHECK_EQ(g_s.own_count, 2);
    /* 2. 2000 event round trips between the baton holder and an own thread */
    g_oev1 = O32("CreateEventA", 0, 0, 0, 0); g_oev2 = O32("CreateEventA", 0, 0, 0, 0);
    g_fn[1] = th_own_pong;
    uint32_t h3 = O32("CreateThread", 0, 0, 2, OWN | 2000, 0, 0);
    unsigned bad = 0;
    for (unsigned i = 0; i < 2000; i++) { O32("SetEvent", g_oev1); if (O32("WaitForSingleObject", g_oev2, 1000) != 0) bad++; }
    CHECK_EQ(bad, 0);
    CHECK_EQ(O32("WaitForSingleObject", h3, INF), 0);
    /* 3. true concurrency: an own thread makes progress while the baton holder spins without any import call */
    g_ostop = O32("CreateEventA", 0, 1, 0, 0);
    g_fn[2] = th_own_ticker;
    uint32_t h4 = O32("CreateThread", 0, 0, 3, OWN, 0, 0);
    O32("Sleep", 5);
    uint32_t p0 = __atomic_load_n(&g_own_progress, __ATOMIC_RELAXED); uint64_t t0 = sa2v_plat_mono_us();
    while (sa2v_plat_mono_us() - t0 < 60000) {}             /* 60 ms busy, baton held, no yield */
    uint32_t p1 = __atomic_load_n(&g_own_progress, __ATOMIC_RELAXED);
    CHECK(p1 - p0 >= 10);                                    /* ~30 sleeps of 2 ms happened meanwhile */
    O32("SetEvent", g_ostop);
    CHECK_EQ(O32("WaitForSingleObject", h4, INF), 0);
    /* 4. idle baton: every baton thread waits; an own thread's SetEvent hands the baton back (no holder in between),
     *    while a baton thread with Sleep deadlines keeps its own time */
    g_fn[3] = th_own_setter; g_fn[4] = th_baton_sleeper;
    uint32_t h5 = O32("CreateThread", 0, 0, 5, 3, 0, 0);     /* baton thread: 10 x Sleep(3) */
    uint32_t h6 = O32("CreateThread", 0, 0, 4, OWN | 40, 0, 0);
    t0 = sa2v_plat_mono_us();
    CHECK_EQ(O32("WaitForSingleObject", g_oev1, 2000), 0);
    uint64_t dt = sa2v_plat_mono_us() - t0;
    CHECK(dt >= 35000 && dt < 1500000);
    CHECK_EQ(O32("WaitForSingleObject", h5, 2000), 0);
    CHECK_EQ(O32("WaitForSingleObject", h6, 2000), 0);
    O32("GetExitCodeThread", h6, SCRATCH + 0x900);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x900), 4);
    /* 5. CS handoff (sa2v_cs_handoff): a thread that waits gets the CS after at most the hold in progress (+ the one
     *    that may start between reading the counter and waiting); without handoff the owner may re-take it many times */
    { extern int sa2v_cs_handoff; extern uint32_t sa2v_cs_handoffs;
      /* (without handoff the waiter starved through 3,900-41,900 holds, 1-13 s, on the Mac: too slow for the suite;
       *  SA2V_TEST_CS_NOHANDOFF=1 runs that half too) */
      if (getenv("SA2V_TEST_CS_NOHANDOFF")) { sa2v_cs_handoff = 0; printf("  CS re-hold without handoff: %u holds\n", rehold_trial(2)); }
      sa2v_cs_handoff = 1; const uint32_t h0 = sa2v_cs_handoffs; const uint32_t w_on = rehold_trial(30); sa2v_cs_handoff = 0;
      printf("  CS re-hold with handoff: main thread waited through at most %u holds (%u handoffs)\n", w_on, sa2v_cs_handoffs - h0);
      CHECK(w_on <= 2); CHECK(sa2v_cs_handoffs - h0 >= 1); }
    CHECK_EQ(g_own_err, 0);
    printf("  own threads %u, runtime lock contended %u times, parks %u, own wakes %u\n", g_s.own_count, g_s.rl_contended, g_s.parks, g_s.own_wakes);
    sched_teardown();
}

static void test_sched_cri_own_mask(void) {
    /* default since 2026-12-11: cri_own_force=1 (with cri_own_core=2) passes the mask through */
    CHECK_EQ(sa2v_cri_own_force, 1); CHECK_EQ(sa2v_sched_cri_own_effective_mask(3), 3); CHECK_EQ(sa2v_sched_cri_own_effective_mask(-1), -1);
    const int keep_force = sa2v_cri_own_force; sa2v_cri_own_force = 0;   /* the clamp (cri_own_force=0) as before: */
    CHECK_EQ(sa2v_sched_cri_own_effective_mask(-1), -1); /* unconfigured keeps both startup kinds */
    CHECK_EQ(sa2v_sched_cri_own_effective_mask(0), 0);
    CHECK_EQ(sa2v_sched_cri_own_effective_mask(1), 0);   /* unsafe ADX FS bit alone */
    CHECK_EQ(sa2v_sched_cri_own_effective_mask(2), 2);   /* Sofdec-only mode passed on Vita */
    CHECK_EQ(sa2v_sched_cri_own_effective_mask(3), 2);   /* retain Sofdec, keep ADX FS baton */
    sa2v_cri_own_force = keep_force;
}

/* ---- 10b. own-core mode, per-thread placement (cfg.own_place, run.cfg own_core_of= / own_prio_of=) and own_diag: the
 * placed own thread pins itself to its one core with sa2v_plat_set_affinity (core 3 allowed) and takes its priority;
 * without own_place the thread gets own_cores / own_prio exactly as before. Host: cpu_id is -1, so no core histogram. */
extern __thread unsigned sa2v_plat_test_cores, sa2v_plat_test_affinity;
extern __thread int sa2v_plat_test_prio;
static volatile unsigned g_pl_cores, g_pl_aff; static volatile int g_pl_prio; static int g_pl_calls;
static void test_place(unsigned t, int *core, int *prio) { (void)t; g_pl_calls++; *core = 3; *prio = 150; }
static uint32_t th_own_place(uint32_t p) {
    (void)p;
    for (int i = 0; i < 5; i++) O32("Sleep", 2);
    g_pl_cores = sa2v_plat_test_cores; g_pl_aff = sa2v_plat_test_affinity; g_pl_prio = sa2v_plat_test_prio;
    return 9;
}
static void test_sched_own_place(void) {
    printf("scheduler: own-core mode, per-thread core / priority (own_place) and own_diag\n");
    for (int variant = 0; variant < 2; variant++) {         /* 0: own_place + own_diag; 1: neither (the default path) */
        setup();
        memset(g_fn, 0, sizeof g_fn); g_log[0] = 0; g_loglen = 0;
        g_rt.clock = sa2v_clock_posix;
        sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
        c.run = own_run; c.own_threads = 1; c.own_cores = 6; c.own_prio = 0;
        if (variant == 0) { c.own_place = test_place; c.own_diag = 1; }
        c.guest_stack_base = 0x340000u; c.guest_stack_stride = 0x10000u;
        sa2v_sched_init(&g_s, &g_rt, &c);
        for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) g_ts_top[i] = sa2v_sched_guest_stack_top(&g_s, i);
        sa2v_sched_attach_main(&g_s);
        g_sched_active = 1; tl_me = 0;
        g_pl_calls = 0; g_pl_cores = g_pl_aff = 0; g_pl_prio = 0;
        g_fn[0] = th_own_place;
        uint32_t h = O32("CreateThread", 0, 0, 1, OWN, 0, 0);
        CHECK_EQ(O32("WaitForSingleObject", h, 2000), 0);
        unsigned slot = 0; for (unsigned i = 1; i < SA2V_MAX_THREADS; i++) if (g_s.t[i].own) slot = i;
        CHECK(slot != 0);
        if (variant == 0) {
            CHECK_EQ(g_pl_calls, 1); CHECK_EQ(g_pl_aff, 8u); CHECK_EQ(g_pl_cores, 0u); CHECK_EQ(g_pl_prio, 150);
            CHECK_EQ(g_s.t[slot].place_core, 3); CHECK_EQ(g_s.t[slot].place_prio, 150);
            CHECK(g_s.t[slot].late_max_us < 1000000u); CHECK_EQ(g_s.t[slot].migr, 0u);
            printf("  placed: affinity %#x prio %d; diag late >5ms %u max %u us, longest run %u us\n", g_pl_aff, g_pl_prio,
                   g_s.t[slot].late5, g_s.t[slot].late_max_us, g_s.t[slot].run_max_us);
        } else {
            CHECK_EQ(g_pl_aff, 0u); CHECK_EQ(g_pl_cores, 6u); CHECK_EQ(g_pl_prio, 160);   /* as before: own_cores, no prio change */
            CHECK_EQ(g_s.t[slot].place_core, -1); CHECK_EQ(g_s.t[slot].place_prio, 0);
            CHECK_EQ(g_s.t[slot].late5 + g_s.t[slot].late_max_us + g_s.t[slot].run_max_us, 0u);   /* no diag without own_diag */
        }
        sched_teardown();
    }
}

/* ---- 10c. rl_fast: own threads call thread-local / Interlocked / critical-section imports without the runtime lock
 * (sa2v_import_fast), exactly as the glue does; a busy CS falls back to the locked path. Two fast own threads and the
 * main thread (always locked) hammer one CS and one Interlocked counter (no lost update, no lost wake: the waits end);
 * per-thread last-error / TLS values stay per thread. ThreadSanitizer: `make -C runtime tsan-runtime`. */
static uint32_t fcall(const char *name, unsigned n, const uint32_t *args) {
    const int slot = sa2v_find_import("kernel32.dll", name);
    const unsigned me = tl_me; uint8_t *st = g_ts[me];
    if (!sa2v_state_get(st, SA2V_OFF_ESP)) sa2v_state_set(st, SA2V_OFF_ESP, g_ts_top[me]);
    const uint32_t esp0 = sa2v_state_get(st, SA2V_OFF_ESP), esp = esp0 - 4u * n - 4u;
    uint8_t *p = g_mem + esp;                                 /* this thread's own guest stack: plain stores, no lock */
    for (unsigned i = 0; i < n; i++) memcpy(p + 4 + 4 * i, &args[i], 4);
    const uint32_t ra = 0xDEAD0001u; memcpy(p, &ra, 4);
    sa2v_state_set(st, SA2V_OFF_ESP, esp);
    if (slot >= 0 && sa2v_import_fast(&g_rt, me, st, g_mem, (uint32_t)slot)) {
        if (sa2v_state_get(st, SA2V_OFF_ESP) != esp + 4u + 4u * n) __atomic_fetch_add(&g_own_err, 1, __ATOMIC_RELAXED);
        const uint32_t r = sa2v_state_get(st, SA2V_OFF_EAX); sa2v_state_set(st, SA2V_OFF_ESP, esp0); return r;
    }
    sa2v_state_set(st, SA2V_OFF_ESP, esp0);
    g_rt.hooks.rt_enter(&g_rt, me); const uint32_t r = callv("kernel32.dll", name, n, args); g_rt.hooks.rt_exit(&g_rt, me);
    return r;
}
#define F32(name, ...) ({ uint32_t _a[] = {0, ##__VA_ARGS__}; fcall(name, (unsigned)(sizeof _a / 4 - 1), _a + 1); })
static uint32_t g_ftls;
static uint32_t th_fast_cs(uint32_t p) {
    for (unsigned i = 0; i < OWN_N; i++) {
        F32("EnterCriticalSection", g_ocs);
        F32("EnterCriticalSection", g_ocs);                   /* recursion */
        uint32_t v; memcpy(&v, g_mem + SCRATCH + 0x1100, 4);
        for (volatile int k = 0; k < 20; k++) {}
        v++; memcpy(g_mem + SCRATCH + 0x1100, &v, 4);
        F32("LeaveCriticalSection", g_ocs);
        F32("LeaveCriticalSection", g_ocs);
        F32("InterlockedIncrement", SCRATCH + 0x1104);
        F32("SetLastError", 1000u + p); F32("TlsSetValue", g_ftls, 2000u + p);
        if (F32("GetLastError") != 1000u + p || F32("TlsGetValue", g_ftls) != 2000u + p || F32("GetLastError") != 0)
            __atomic_fetch_add(&g_own_err, 1, __ATOMIC_RELAXED);
        if ((i & 255u) == 0) O32("Sleep", 0);
    }
    return 7;
}
static void test_sched_rl_fast(void) {
    printf("scheduler: own-core mode, rl_fast (lock-free thread-local / Interlocked / critical-section imports)\n");
    setup();
    memset(g_fn, 0, sizeof g_fn); g_log[0] = 0; g_loglen = 0;
    g_rt.clock = sa2v_clock_posix;
    sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
    c.run = own_run; c.own_threads = 1;
    c.guest_stack_base = 0x340000u; c.guest_stack_stride = 0x10000u;
    sa2v_sched_init(&g_s, &g_rt, &c);
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) g_ts_top[i] = sa2v_sched_guest_stack_top(&g_s, i);
    sa2v_sched_attach_main(&g_s);
    g_sched_active = 1; tl_me = 0;
    extern int sa2v_cs_handoff; sa2v_cs_handoff = 0;
    sa2v_import_fast_init(); sa2v_rl_fast = 1;
    const uint32_t f0 = sa2v_import_fast_calls, fb0 = sa2v_import_fast_fallbacks, w0 = sa2v_cs_fast_wakes;
    g_own_err = 0;
    g_ocs = SCRATCH + 0x1000; O32("InitializeCriticalSection", g_ocs);
    g_ftls = O32("TlsAlloc");
    sa2v_wr32(&g_rt, SCRATCH + 0x1100, 0); sa2v_wr32(&g_rt, SCRATCH + 0x1104, 0);
    g_fn[0] = th_fast_cs;
    const uint32_t h1 = O32("CreateThread", 0, 0, 1, OWN | 1, 0, 0), h2 = O32("CreateThread", 0, 0, 1, OWN | 2, 0, 0);
    own_cs_loop(OWN_N);                                      /* the main thread: every call locked */
    CHECK_EQ(O32("WaitForSingleObject", h1, 300000), 0); CHECK_EQ(O32("WaitForSingleObject", h2, 300000), 0);   /* (TSan is slow) */
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x1100), 3 * OWN_N);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x1104), 3 * OWN_N);
    CHECK_EQ(sa2v_rd32(&g_rt, g_ocs + 8), 0u); CHECK_EQ(sa2v_rd32(&g_rt, g_ocs + 12), 0u);   /* free at the end */
    CHECK_EQ(sa2v_rd32(&g_rt, g_ocs + 4), 0xFFFFFFFFu);                                       /* LockCount back to -1 */
    CHECK_EQ(g_own_err, 0);
    CHECK(sa2v_import_fast_calls - f0 > 2u * OWN_N);
    printf("  lock-free calls %u, CS busy fallbacks %u, release wakes %u, runtime lock contended %u\n",
           sa2v_import_fast_calls - f0, sa2v_import_fast_fallbacks - fb0, sa2v_cs_fast_wakes - w0, g_s.rl_contended);
    sa2v_rl_fast = 0;
    sched_teardown();
}

/* ---- 10d. rl_wait_release: a host wait inside a locked runtime call (the GXM producer's) drops the runtime lock, GIL
 * style: an own thread enters the runtime meanwhile; afterwards the caller holds the lock again at the same depth with its
 * rt->state / cur_slot / cur_caller / cur restored. Without the lock held, or with the mode off, nothing is released. */
static volatile int g_wr_go, g_wr_done;
static uint32_t th_wr_own(uint32_t p) {
    (void)p;
    while (!__atomic_load_n(&g_wr_go, __ATOMIC_ACQUIRE)) O32("Sleep", 1);
    for (int i = 0; i < 50; i++) O32("InterlockedIncrement", SCRATCH + 0x1300);   /* needs the runtime lock each time */
    __atomic_store_n(&g_wr_done, 1, __ATOMIC_RELEASE);
    return 8;
}
static void test_sched_wait_release(void) {
    printf("scheduler: own-core mode, GIL-style release around a host wait (rl_wait_release)\n");
    for (int variant = 0; variant < 2; variant++) {         /* 0: mode on; 1: mode off (default: never released) */
        setup();
        memset(g_fn, 0, sizeof g_fn); g_log[0] = 0; g_loglen = 0;
        g_rt.clock = sa2v_clock_posix;
        sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
        c.run = own_run; c.own_threads = 1; c.wait_release = variant == 0;
        c.guest_stack_base = 0x340000u; c.guest_stack_stride = 0x10000u;
        sa2v_sched_init(&g_s, &g_rt, &c);
        for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) g_ts_top[i] = sa2v_sched_guest_stack_top(&g_s, i);
        sa2v_sched_attach_main(&g_s);
        g_sched_active = 1; tl_me = 0;
        sa2v_wr32(&g_rt, SCRATCH + 0x1300, 0); g_wr_go = 0; g_wr_done = 0;
        g_fn[0] = th_wr_own;
        const uint32_t h = O32("CreateThread", 0, 0, 1, OWN, 0, 0);
        while (!g_s.own_count) O32("Sleep", 1);              /* it becomes an own thread once it has had the baton */
        sa2v_sched_saved sv;
        CHECK_EQ(sa2v_sched_wait_release(&g_s, &sv), 0);    /* not holding the lock: nothing to release */
        g_rt.hooks.rt_enter(&g_rt, 0); g_rt.hooks.rt_enter(&g_rt, 0);   /* inside a runtime call, nested */
        void *st0 = (void *)0x1234; g_rt.state = st0; g_rt.cur_slot = 77; g_rt.cur_caller = 0x401000u;
        const int rel = sa2v_sched_wait_release(&g_s, &sv);
        __atomic_store_n(&g_wr_go, 1, __ATOMIC_RELEASE);
        const uint64_t t0 = sa2v_plat_mono_us();
        while (!__atomic_load_n(&g_wr_done, __ATOMIC_ACQUIRE) && sa2v_plat_mono_us() - t0 < 300000u) {}   /* the "host wait" */
        const int done_in_wait = __atomic_load_n(&g_wr_done, __ATOMIC_ACQUIRE);
        if (rel) sa2v_sched_wait_reacquire(&g_s, &sv);
        if (variant == 0) {
            CHECK_EQ(rel, 1); CHECK_EQ(done_in_wait, 1);    /* the own thread used the runtime during the wait */
            CHECK_EQ(g_s.t[0].rl_depth, 2); CHECK_EQ(g_rt.cur, 0u);
            CHECK(g_rt.state == st0); CHECK_EQ(g_rt.cur_slot, 77u); CHECK_EQ(g_rt.cur_caller, 0x401000u);
        } else {
            CHECK_EQ(rel, 0); CHECK_EQ(done_in_wait, 0);    /* the lock stayed held: the own thread waited */
        }
        g_rt.hooks.rt_exit(&g_rt, 0); g_rt.hooks.rt_exit(&g_rt, 0);
        CHECK_EQ(g_s.t[0].rl_depth, 0);
        CHECK_EQ(O32("WaitForSingleObject", h, 300000), 0);
        CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x1300), 50u);
        sched_teardown();
    }
}

/* ---- 11. own-core mode, native_cores: a baton thread that hands the baton on for a native section runs it on
 * cfg.native_cores and is back on baton_cores when it has the baton again (the 2026-10-28 Vita stall: the main thread
 * busy-polled on core 0 for a file read whose native section sat READY on core 0 at the same priority) */
extern __thread unsigned sa2v_plat_test_cores;
static volatile uint32_t g_nat_ran;
static uint32_t th_nat_quick(uint32_t p) { (void)p; __atomic_store_n(&g_nat_ran, 1, __ATOMIC_RELEASE); return 7; }
static void test_sched_native_cores(void) {
    printf("scheduler: own-core mode, native sections leave the baton core (native_cores)\n");
    setup();
    memset(g_fn, 0, sizeof g_fn); g_log[0] = 0; g_loglen = 0;
    g_rt.clock = sa2v_clock_posix;
    sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
    c.run = own_run; c.own_threads = 1; c.native_sections = 1; c.baton_cores = 1; c.native_cores = 6;
    c.guest_stack_base = 0x340000u; c.guest_stack_stride = 0x10000u;
    sa2v_sched_init(&g_s, &g_rt, &c);
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) g_ts_top[i] = sa2v_sched_guest_stack_top(&g_s, i);
    sa2v_sched_attach_main(&g_s);
    g_sched_active = 1; tl_me = 0;
    CHECK_EQ(sa2v_plat_test_cores, 1u);                    /* attach_main pinned the holder to the baton cores */
    /* no other READY baton thread: the thread keeps the baton and stays where it is */
    g_rt.hooks.rt_enter(&g_rt, 0); g_rt.hooks.leave(&g_rt);
    CHECK_EQ(sa2v_plat_test_cores, 1u); CHECK_EQ(g_s.native_moves, 0u);
    g_rt.hooks.enter(&g_rt, 0); g_rt.hooks.rt_exit(&g_rt, 0);
    /* a READY baton thread: the baton goes to it, the native section moves to cores 1-2, and back afterwards */
    g_fn[0] = th_nat_quick; g_nat_ran = 0;
    uint32_t h = O32("CreateThread", 0, 0, 1, 0, 0, 0);
    g_rt.hooks.rt_enter(&g_rt, 0); g_rt.hooks.leave(&g_rt);
    CHECK_EQ(sa2v_plat_test_cores, 6u); CHECK_EQ(g_s.native_moves, 1u);
    { const uint64_t t0 = sa2v_plat_mono_us(); while (!__atomic_load_n(&g_nat_ran, __ATOMIC_ACQUIRE) && sa2v_plat_mono_us() - t0 < 2000000u) {} }
    CHECK(g_nat_ran);                                       /* the other baton thread ran during the native section */
    g_rt.hooks.enter(&g_rt, 0); g_rt.hooks.rt_exit(&g_rt, 0);
    CHECK_EQ(sa2v_plat_test_cores, 1u);
    CHECK_EQ(O32("WaitForSingleObject", h, 2000), 0);
    sched_teardown();
}

/* ---- 12. own-core mode, native_boost: a baton thread that hands the baton on for a native section runs it one priority
 * step more urgent (on the baton core it then preempts a holder that busy-polls for that read), never above own_prio,
 * not when the section moves to native_cores, and back to its priority before it has the baton again */
extern __thread int sa2v_plat_test_prio;
static void test_sched_native_boost(void) {
    printf("scheduler: own-core mode, native sections one priority step up (native_boost)\n");
    for (int variant = 0; variant < 3; variant++) {       /* 0: boost 1; 1: boost 3 clamped by own_prio 158; 2: with native_cores */
        setup();
        memset(g_fn, 0, sizeof g_fn); g_log[0] = 0; g_loglen = 0;
        g_rt.clock = sa2v_clock_posix;
        sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
        c.run = own_run; c.own_threads = 1; c.native_sections = 1; c.baton_cores = 1;
        c.native_boost = variant == 1 ? 3 : 1; c.own_prio = variant == 1 ? 158 : 0; c.native_cores = variant == 2 ? 6u : 0u;
        c.guest_stack_base = 0x340000u; c.guest_stack_stride = 0x10000u;
        sa2v_sched_init(&g_s, &g_rt, &c);
        for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) g_ts_top[i] = sa2v_sched_guest_stack_top(&g_s, i);
        sa2v_sched_attach_main(&g_s);
        g_sched_active = 1; tl_me = 0; sa2v_plat_test_prio = 160;
        /* no other READY baton thread: the thread keeps the baton, no boost */
        g_rt.hooks.rt_enter(&g_rt, 0); g_rt.hooks.leave(&g_rt);
        CHECK_EQ(sa2v_plat_test_prio, 160); CHECK_EQ(g_s.native_boosts, 0u);
        g_rt.hooks.enter(&g_rt, 0); g_rt.hooks.rt_exit(&g_rt, 0);
        /* a READY baton thread: the baton goes to it; the section runs at 159 (variant 1: 159 = own_prio + 1, not 157) */
        g_fn[0] = th_nat_quick; g_nat_ran = 0;
        uint32_t h = O32("CreateThread", 0, 0, 1, 0, 0, 0);
        g_rt.hooks.rt_enter(&g_rt, 0); g_rt.hooks.leave(&g_rt);
        if (variant == 2) { CHECK_EQ(sa2v_plat_test_prio, 160); CHECK_EQ(g_s.native_boosts, 0u); CHECK_EQ(sa2v_plat_test_cores, 6u); }
        else { CHECK_EQ(sa2v_plat_test_prio, 159); CHECK_EQ(g_s.native_boosts, 1u); }
        { const uint64_t t0 = sa2v_plat_mono_us(); while (!__atomic_load_n(&g_nat_ran, __ATOMIC_ACQUIRE) && sa2v_plat_mono_us() - t0 < 2000000u) {} }
        CHECK(g_nat_ran);
        g_rt.hooks.enter(&g_rt, 0); g_rt.hooks.rt_exit(&g_rt, 0);
        CHECK_EQ(sa2v_plat_test_prio, 160);                    /* back before it took the baton */
        CHECK_EQ(g_s.t[0].native_prio, 0);
        CHECK_EQ(O32("WaitForSingleObject", h, 2000), 0);
        sched_teardown();
    }
    /* own_prio 159 leaves no room between the sound threads and 160: no boost */
    setup();
    memset(g_fn, 0, sizeof g_fn); g_log[0] = 0; g_loglen = 0;
    g_rt.clock = sa2v_clock_posix;
    { sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
      c.run = own_run; c.own_threads = 1; c.native_sections = 1; c.baton_cores = 1; c.native_boost = 1; c.own_prio = 159;
      c.guest_stack_base = 0x340000u; c.guest_stack_stride = 0x10000u;
      sa2v_sched_init(&g_s, &g_rt, &c); }
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) g_ts_top[i] = sa2v_sched_guest_stack_top(&g_s, i);
    sa2v_sched_attach_main(&g_s);
    g_sched_active = 1; tl_me = 0; sa2v_plat_test_prio = 160;
    g_fn[0] = th_nat_quick; g_nat_ran = 0;
    { uint32_t h = O32("CreateThread", 0, 0, 1, 0, 0, 0);
      g_rt.hooks.rt_enter(&g_rt, 0); g_rt.hooks.leave(&g_rt);
      CHECK_EQ(sa2v_plat_test_prio, 160); CHECK_EQ(g_s.native_boosts, 0u);
      { const uint64_t t0 = sa2v_plat_mono_us(); while (!__atomic_load_n(&g_nat_ran, __ATOMIC_ACQUIRE) && sa2v_plat_mono_us() - t0 < 2000000u) {} }
      g_rt.hooks.enter(&g_rt, 0); g_rt.hooks.rt_exit(&g_rt, 0);
      CHECK_EQ(O32("WaitForSingleObject", h, 2000), 0); }
    sched_teardown();
}

/* ---- 10f. live kind switch (sa2v_sched_request_kind; run.cfg cri_own / ab_live=cri_own=A/B): two baton worker threads
 * and one self-suspending thread (like the CRI Sofdec server: work, SuspendThread(self), resumed by another thread) are
 * switched between baton and own kind ~every 2 ms while they and the main thread hammer one critical section. Checks:
 * no lost update (the CS counter is exact), while a thread is a baton thread no other baton thread runs guest code at the
 * same time (exclusion counter), every switch happens on the thread itself (cfg.own_switched sees its own slot), the own
 * placement (core 3, prio 150) and the baton placement (baton_cores, old prio) are applied, and nothing deadlocks. */
static volatile uint32_t g_ks_stop, g_ks_err, g_ks_inb, g_ks_cb, g_ks_cb_bad;
static volatile uint32_t g_ks_iter[SA2V_MAX_THREADS][2];          /* loop bodies per slot, as baton (0) / own (1) */
static uint32_t g_ks_self;                                         /* the self-suspending thread's handle */
static void ks_switched(unsigned thread, int own) {
    __atomic_fetch_add(&g_ks_cb, 1, __ATOMIC_RELAXED);
    if (thread != tl_me || !!g_s.t[thread].own != !!own) __atomic_fetch_add(&g_ks_cb_bad, 1, __ATOMIC_RELAXED);
}
static void ks_body(void) {                                        /* one loop body; no import inside the checked part */
    O32("EnterCriticalSection", g_ocs);
    uint32_t v; memcpy(&v, g_mem + SCRATCH + 0x1100, 4);
    for (volatile int k = 0; k < 20; k++) {}
    v++; memcpy(g_mem + SCRATCH + 0x1100, &v, 4);
    O32("LeaveCriticalSection", g_ocs);
    const unsigned me = tl_me; const int own = g_s.t[me].own;     /* stable until our next import (a switch point) */
    if (!own && __atomic_add_fetch(&g_ks_inb, 1, __ATOMIC_ACQ_REL) > 1) __atomic_fetch_add(&g_ks_err, 1, __ATOMIC_RELAXED);
    if (me && own && (sa2v_plat_test_affinity != 8u || sa2v_plat_test_prio != 150)) __atomic_fetch_add(&g_ks_err, 0x10000, __ATOMIC_RELAXED);
    if (me && !own && g_s.t[me].kind_switches && (sa2v_plat_test_cores != 1u || sa2v_plat_test_prio != 160)) __atomic_fetch_add(&g_ks_err, 0x1000000, __ATOMIC_RELAXED);
    for (volatile int k = 0; k < 200; k++) {}
    if (!own) __atomic_sub_fetch(&g_ks_inb, 1, __ATOMIC_ACQ_REL);
    g_ks_iter[me][own]++;
}
static uint32_t th_ks_worker(uint32_t p) {
    for (unsigned i = 0; !__atomic_load_n(&g_ks_stop, __ATOMIC_ACQUIRE); i++) { ks_body(); O32("Sleep", (i + p) % 3 == 0 ? 1 : 0); }
    return 7;
}
static uint32_t th_ks_suspender(uint32_t p) {
    (void)p;
    while (!__atomic_load_n(&g_ks_stop, __ATOMIC_ACQUIRE)) { ks_body(); O32("SuspendThread", g_ks_self); }
    return 8;
}
static void test_sched_kind_switch(void) {
    printf("scheduler: own-core mode, live kind switch (baton <-> own at the thread's next block)\n");
    setup();
    memset(g_fn, 0, sizeof g_fn); g_log[0] = 0; g_loglen = 0;
    g_rt.clock = sa2v_clock_posix;
    sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
    c.run = own_run; c.own_threads = 1; c.own_cores = 6; c.baton_cores = 1; c.own_switched = ks_switched;
    c.guest_stack_base = 0x340000u; c.guest_stack_stride = 0x10000u;
    sa2v_sched_init(&g_s, &g_rt, &c);
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) g_ts_top[i] = sa2v_sched_guest_stack_top(&g_s, i);
    sa2v_sched_attach_main(&g_s);
    g_sched_active = 1; tl_me = 0;
    g_ks_stop = g_ks_err = g_ks_inb = g_ks_cb = g_ks_cb_bad = 0; memset((void *)g_ks_iter, 0, sizeof g_ks_iter);
    g_ocs = SCRATCH + 0x1000; O32("InitializeCriticalSection", g_ocs); sa2v_wr32(&g_rt, SCRATCH + 0x1100, 0);
    g_fn[0] = th_ks_worker; g_fn[1] = th_ks_suspender;
    uint32_t h1 = O32("CreateThread", 0, 0, 1, 0, 0, 0), h2 = O32("CreateThread", 0, 0, 1, 1, 0, 0);
    g_ks_self = O32("CreateThread", 0, 0, 2, 0, 0, 0);
    unsigned sl[3] = {0, 0, 0}, n = 0;
    g_rt.hooks.rt_enter(&g_rt, 0);                                                /* thread table: read under the lock */
    for (unsigned i = 1; i < SA2V_MAX_THREADS && n < 3; i++) if (g_s.t[i].state != SA2V_TS_FREE && (g_s.t[i].start == 1 || g_s.t[i].start == 2)) sl[n++] = i;
    g_rt.hooks.rt_exit(&g_rt, 0);
    CHECK_EQ(n, 3);
    CHECK_EQ(sa2v_sched_request_kind(&g_s, 0, 0, 1, 3, 150), -1);                 /* thread 0 never */
    CHECK_EQ(sa2v_sched_request_kind(&g_s, 0, sl[0], 1, 4, 150), -1);             /* bad core */
    CHECK_EQ(sa2v_sched_request_kind(&g_s, 0, sl[0], 0, -1, 0), 1);               /* already a baton thread */
    const uint64_t t0 = sa2v_plat_mono_us();
    unsigned round = 0;
    while (sa2v_plat_mono_us() - t0 < 400000u) {                                  /* 400 ms */
        if (sa2v_plat_mono_us() - t0 > round * 2000u) {
            for (unsigned k = 0; k < 3; k++) { const int want = ((round + k) & 1) != 0; (void)sa2v_sched_request_kind(&g_s, 0, sl[k], want, 3, 150); }
            round++;
        }
        ks_body();
        O32("ResumeThread", g_ks_self);
        O32("Sleep", round % 4 == 0 ? 1 : 0);
    }
    for (unsigned k = 0; k < 3; k++) (void)sa2v_sched_request_kind(&g_s, 0, sl[k], 0, -1, 0);   /* end as baton threads */
    __atomic_store_n(&g_ks_stop, 1, __ATOMIC_RELEASE);
    for (int k = 0; k < 50; k++) { O32("ResumeThread", g_ks_self); O32("Sleep", 1); }
    CHECK_EQ(O32("WaitForSingleObject", h1, 2000), 0); CHECK_EQ(O32("WaitForSingleObject", h2, 2000), 0);
    CHECK_EQ(O32("WaitForSingleObject", g_ks_self, 2000), 0);
    uint32_t total = 0; for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) total += g_ks_iter[i][0] + g_ks_iter[i][1];
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x1100), total);
    CHECK_EQ(g_ks_err, 0); CHECK_EQ(g_ks_cb_bad, 0);
    CHECK_EQ(g_ks_cb, g_s.kind_switches);
    CHECK(g_s.kind_switches >= 30);
    for (unsigned k = 0; k < 3; k++) { CHECK(g_ks_iter[sl[k]][0] > 0); CHECK(g_ks_iter[sl[k]][1] > 0); }
    printf("  %u rounds, %u kind switches; bodies: main %u, workers baton/own %u/%u %u/%u, suspender %u/%u; CS counter exact (%u)\n",
           round, g_s.kind_switches, g_ks_iter[0][0], g_ks_iter[sl[0]][0], g_ks_iter[sl[0]][1], g_ks_iter[sl[1]][0], g_ks_iter[sl[1]][1],
           g_ks_iter[sl[2]][0], g_ks_iter[sl[2]][1], total);
    sched_teardown();
}

/* gxm_plock=1 freeze fix (ce60-offload 2026-12-05): the block hook runs before every blocking wait (here: Sleep, a timed-out
 * WaitForSingleObject, a contended critical section in own-core mode), on the thread that blocks */
extern void (*volatile sa2v_sched_block_hook)(void);
static volatile uint32_t g_bh_n, g_bh_main;
static void bh_count(void) { __atomic_fetch_add(&g_bh_n, 1u, __ATOMIC_RELAXED); if (tl_me == 0) __atomic_fetch_add(&g_bh_main, 1u, __ATOMIC_RELAXED); }
static void test_sched_block_hook(void) {
    printf("scheduler: block hook (gxm_plock owner release before a wait)\n");
    setup();
    memset(g_fn, 0, sizeof g_fn); g_log[0] = 0; g_loglen = 0;
    g_rt.clock = sa2v_clock_posix;
    sa2v_sched_cfg c; sa2v_sched_cfg_default(&c);
    c.run = own_run; c.own_threads = 1;
    c.guest_stack_base = 0x340000u; c.guest_stack_stride = 0x10000u;
    sa2v_sched_init(&g_s, &g_rt, &c);
    for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) g_ts_top[i] = sa2v_sched_guest_stack_top(&g_s, i);
    sa2v_sched_attach_main(&g_s);
    g_sched_active = 1; tl_me = 0;
    g_bh_n = 0; g_bh_main = 0; sa2v_sched_block_hook = bh_count;
    O32("Sleep", 1);
    const uint32_t a = g_bh_main;
    const uint32_t ev = O32("CreateEventA", 0, 0, 0, 0);
    CHECK(O32("WaitForSingleObject", ev, 2) != 0);
    const uint32_t b = g_bh_main;
    printf("  hook calls on the main thread: Sleep %u, timed-out wait %u\n", a, b - a);
    CHECK(a >= 1); CHECK(b - a >= 1);
    sa2v_sched_block_hook = NULL;
    O32("Sleep", 1);
    CHECK_EQ(g_bh_main, b);                                /* no hook, no calls */
    sched_teardown();
}
static void test_sched_all(void) {
    test_sched_basic(); test_sched_roundrobin(); test_sched_events(); test_sched_sync_objects();
    test_sched_suspend_exit(); test_sched_slots_stacks(); test_sched_timers(); test_sched_real_clock();
    test_sched_run_main(); test_sched_own_core(); test_sched_cri_own_mask(); test_sched_own_place(); test_sched_rl_fast(); test_sched_wait_release(); test_sched_native_cores(); test_sched_native_boost();
    test_sched_kind_switch(); test_sched_block_hook();
}
