/* test_aud2.c: host test of runtime/audio/sa2v_aud2.c (the main -> audio-thread command channel of the native audio
 * redesign). The guest is faked: a small guest memory, a register file, and a __remill_function_call stub that plays
 * the replayed guest functions. Single-threaded checks (replay frame, registers, deferral, handles, natives, watch
 * table) and a two-thread stress (ordering of every command, full-ring waits, post_wait results, cancellation, seqlock
 * readers under a writer). Built with ASan/UBSan by `make -C runtime test` and with ThreadSanitizer by
 * `make -C runtime tsan-aud2`. AUD2_N=n sets the stress command count (default 300000). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include "sa2v_aud2.h"
#include "sa2v_plat.h"
#include "offsets_host.h"

static int failed, checks;
#define CHECK(c) do { __atomic_fetch_add(&checks, 1, __ATOMIC_RELAXED); \
    if (!(c)) { __atomic_fetch_add(&failed, 1, __ATOMIC_RELAXED); printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define GSIZE 0x00100000u
static uint8_t *g;                              /* guest memory */
static uint8_t st[4096] __attribute__((aligned(16)));   /* the audio thread's register file */
static uint32_t rd(uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
static void wr(uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }
static uint32_t R(int off) { uint32_t v; memcpy(&v, st + off, 4); return v; }
static void W(int off, uint32_t v) { memcpy(st + off, &v, 4); }

#define F_APPEND 0x00401000u      /* stdcall append(i, tag): order check; EAX = 2i + ECX */
#define F_REGS   0x00402000u      /* usercall: EAX = EAX + EDX + ESI */
#define F_LOG    0x00403000u      /* log(x): appends x to the event log */
#define F_FRAME  0x00404000u      /* checks the frame: return address, 8 args, alignment */
#define ESP0     0x00080000u
#define STAT     0x00090000u      /* watched status block, 64 dwords */
#define STATN    64u

static uint32_t expect, appended, evlog[64], nev, frame_ok;
void *__remill_function_call(void *state, uint32_t pc, void *memory) {
    uint8_t *s = state; (void)memory;
    uint32_t esp; memcpy(&esp, s + HOST_ESP, 4);
    const uint32_t a0 = rd(esp + 4), ecx = R(HOST_ECX);
    switch (pc) {
    case F_APPEND:
        if (a0 != expect) { printf("order: got %u expected %u\n", a0, expect); CHECK(a0 == expect); expect = a0; }
        expect++; appended++;
        W(HOST_EAX, 2u * a0 + ecx); break;
    case F_REGS: W(HOST_EAX, R(HOST_EAX) + R(HOST_EDX) + R(HOST_ESI)); break;
    case F_LOG: if (nev < 64) evlog[nev++] = a0; break;
    case F_FRAME: {
        int ok = rd(esp) == SA2V_AUD2_RET_PC && ((esp + 4u) & 0xFu) == 0 && esp < ESP0 - 0x100u;
        for (uint32_t i = 0; i < 8; i++) ok &= rd(esp + 4 + 4 * i) == 0x1000u + i;
        frame_ok = ok; break;
    }
    default: printf("unexpected guest call %08x\n", pc); CHECK(0);
    }
    W(HOST_ECX, 0xDEADBEEFu); W(HOST_EDX, 0xDEADBEEFu); W(HOST_ESP, 0x12345678u);   /* clobber like real callees */
    return memory;
}

static sa2v_aud2_cmd mk(uint32_t fn, uint32_t nargs, uint32_t ecx, uint32_t a0) {
    sa2v_aud2_cmd c; memset(&c, 0, sizeof c); c.fn = fn; c.nargs = nargs; c.ecx = ecx; c.args[0] = a0; return c;
}
static void regs_init(void) {
    const int off[] = { HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESI, HOST_EDI, HOST_EBP };
    for (int i = 0; i < 7; i++) W(off[i], 0xA0000000u + (uint32_t)i);
    W(HOST_ESP, ESP0);
}
static int regs_kept(void) {
    const int off[] = { HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESI, HOST_EDI, HOST_EBP };
    for (int i = 0; i < 7; i++) if (R(off[i]) != 0xA0000000u + (uint32_t)i) return 0;
    return R(HOST_ESP) == ESP0;
}

static uint32_t nat_n, nat_lv[8], nat_ob[8];
static uint32_t nat_cb(void *state, void *memory, const sa2v_aud2_cmd *c) {
    (void)state; (void)memory;
    uint32_t o = 0; const int lv = sa2v_aud2_h_resolve(c->args[1], &o);
    if (nat_n < 8) { nat_lv[nat_n] = (uint32_t)lv; nat_ob[nat_n] = o; nat_n++; }
    return 77;
}

static void single_threaded(void) {
    sa2v_aud2_reset_for_test(); regs_init(); expect = 0; nev = 0;
    sa2v_aud2_cmd c = mk(F_APPEND, 2, 5, 0);
    CHECK(sa2v_aud2_post(&c) == -1);                     /* not active before the first drain */
    CHECK(!sa2v_aud2_active());
    sa2v_aud2_drain(st, g);
    CHECK(sa2v_aud2_active() && sa2v_aud2_is_audio_thread(st) && !sa2v_aud2_is_audio_thread(g));
    for (uint32_t i = 0; i < 10; i++) { c.args[0] = i; CHECK(sa2v_aud2_post(&c) == 0); }
    CHECK(sa2v_aud2_last_seq() == 10 && sa2v_aud2_pending() == 10);
    sa2v_aud2_drain(st, g);
    CHECK(expect == 10 && sa2v_aud2_done_seq() == 10 && sa2v_aud2_pending() == 0 && regs_kept());
    /* replay frame: 8 stack args, return address, alignment, below the live frame */
    c = mk(F_FRAME, 8, 0, 0); for (uint32_t i = 0; i < 8; i++) c.args[i] = 0x1000u + i;
    frame_ok = 0; CHECK(sa2v_aud2_post(&c) == 0); sa2v_aud2_drain(st, g); CHECK(frame_ok && regs_kept());
    /* register arguments */
    c = mk(F_REGS, 0 | SA2V_AUD2_F_EAX | SA2V_AUD2_F_EDX | SA2V_AUD2_F_ESI, 0, 0);
    c.args[7] = 1; c.args[6] = 20; c.args[5] = 300;
    CHECK(sa2v_aud2_post(&c) == 0); sa2v_aud2_drain(st, g); CHECK(regs_kept());
    /* deferral: deferred commands run in publish, after the non-deferred ones of the same drain, in their order */
    nev = 0;
    sa2v_aud2_cmd d1 = mk(F_LOG, 1 | SA2V_AUD2_F_DEFER, 0, 100), d2 = mk(F_LOG, 1 | SA2V_AUD2_F_DEFER, 0, 101);
    sa2v_aud2_cmd l1 = mk(F_LOG, 1, 0, 1), l2 = mk(F_LOG, 1, 0, 2);
    sa2v_aud2_post(&l1); sa2v_aud2_post(&d1); sa2v_aud2_post(&l2); sa2v_aud2_post(&d2);
    sa2v_aud2_drain(st, g);
    CHECK(nev == 2 && evlog[0] == 1 && evlog[1] == 2);
    sa2v_aud2_publish(g);
    CHECK(nev == 4 && evlog[2] == 100 && evlog[3] == 101 && regs_kept());
    sa2v_aud2_publish(g); CHECK(nev == 4);               /* once only */
    /* handles + natives: a command posted before the release sees the handle live, one after it stale */
    int id = sa2v_aud2_native_register(nat_cb); CHECK(id == 0);
    uint32_t h = sa2v_aud2_h_alloc(0xCAFE0000u); CHECK(h != 0);
    sa2v_aud2_cmd n = mk(SA2V_AUD2_OP_NATIVE, 2, 0, (uint32_t)id); n.args[1] = h;
    nat_n = 0;
    sa2v_aud2_post(&n); CHECK(sa2v_aud2_h_release(h) == 0); sa2v_aud2_post(&n);
    sa2v_aud2_drain(st, g);
    CHECK(nat_n == 2 && nat_lv[0] == 1 && nat_ob[0] == 0xCAFE0000u && nat_lv[1] == 0);
    CHECK(sa2v_aud2_h_release(h) == 0); sa2v_aud2_drain(st, g);   /* double release: a counted no-op */
    uint32_t h2 = sa2v_aud2_h_alloc(0xBEEF0000u);
    CHECK(h2 != 0 && h2 != h);
    n.args[1] = h2; nat_n = 0; sa2v_aud2_post(&n); sa2v_aud2_drain(st, g);
    CHECK(nat_n == 1 && nat_lv[0] == 1 && nat_ob[0] == 0xBEEF0000u);
    /* the released index comes back with a new generation; every handle is unique until 2^22 reuses */
    uint32_t hs[SA2V_AUD2_HMAX]; unsigned nh = 0;
    while ((hs[nh] = sa2v_aud2_h_alloc(nh)) != 0) nh++;
    CHECK(nh == SA2V_AUD2_HMAX - 2u);                    /* index 0 unused, h2 still held */
    int uniq = 1; for (unsigned i = 0; i < nh; i++) uniq &= hs[i] != h && hs[i] != h2;
    CHECK(uniq);
    /* watch table + snapshot */
    CHECK(sa2v_aud2_status_get(STAT, &(uint32_t){0}) == -1);   /* not watched */
    CHECK(sa2v_aud2_watch(STAT, 4 * STATN) == 0);
    CHECK(sa2v_aud2_watch(STAT + 1, 4) == -1);           /* unaligned */
    for (uint32_t i = 0; i < STATN; i++) wr(STAT + 4 * i, 1000u + i);
    sa2v_aud2_publish(g);
    CHECK(sa2v_aud2_status(STAT + 8) == 1002u && sa2v_aud2_snapshot_gen() >= 1);
    uint32_t v = 0; CHECK(sa2v_aud2_status_get(STAT + 4 * STATN, &v) == -1);   /* one past the range */
    uint32_t blk[4]; CHECK(sa2v_aud2_status_read(STAT + 4 * (STATN - 4), blk, 4) == 0 && blk[3] == 1000u + STATN - 1);
    CHECK(sa2v_aud2_status_read(STAT + 4 * (STATN - 4), blk, 5) == -1);
    CHECK(sa2v_aud2_status_seq() == sa2v_aud2_done_seq());
    /* shutdown: later posts fail */
    sa2v_aud2_shutdown(st, g);
    CHECK(!sa2v_aud2_active() && sa2v_aud2_post(&l1) == -1 && regs_kept());
}

/* ------------------------------------------------------------------------------------------------ stress */
static volatile int stop_flag, pause_flag, consumer_idle;
static uint32_t publishes;
static void *consumer(void *arg) {
    (void)arg;
    uint32_t k = 0;
    while (!__atomic_load_n(&stop_flag, __ATOMIC_ACQUIRE) || sa2v_aud2_pending()) {
        if (__atomic_load_n(&pause_flag, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&consumer_idle, 1, __ATOMIC_RELEASE); sched_yield(); continue;
        }
        __atomic_store_n(&consumer_idle, 0, __ATOMIC_RELEASE);
        sa2v_aud2_drain(st, g);
        CHECK(regs_kept());
        k++;                                                     /* "render": the audio thread's own state */
        for (uint32_t i = 0; i < STATN; i++) wr(STAT + 4 * i, k);
        sa2v_aud2_publish(g);
        publishes++;
        if (!sa2v_aud2_waiting() && (k & 3u) == 0) sa2v_plat_sleep_us(50);   /* the loop's sleep, shortened */
    }
    return 0;
}
static void *unpause(void *a) {
    (void)a; sa2v_plat_sleep_us(30000); __atomic_store_n(&pause_flag, 0, __ATOMIC_RELEASE); return 0;
}
static uint32_t mono_ms(void) { return (uint32_t)(sa2v_plat_mono_us() / 1000u); }

static void stress(uint32_t N) {
    sa2v_aud2_reset_for_test(); regs_init(); expect = 0; appended = 0; stop_flag = 0; pause_flag = 0;
    CHECK(sa2v_aud2_watch(STAT, 4 * STATN) == 0);
    sa2v_aud2_drain(st, g);                              /* active */
    pthread_t th; pthread_create(&th, 0, consumer, 0);
    uint32_t i = 0, waits = 0, wait_bad = 0, torn = 0, reads = 0, lastk = 0, back = 0;
    const uint32_t t0 = mono_ms();
    while (i < N) {
        sa2v_aud2_cmd c = mk(F_APPEND, 2, i & 0xFFu, i);
        if (i % 997u == 0) {                             /* synchronous: the result must be ours */
            uint32_t r = 0;
            if (sa2v_aud2_post_wait_r(&c, &r) == 0) { waits++; if (r != 2u * i + (i & 0xFFu)) wait_bad++; }
            else { printf("post_wait failed at %u\n", i); CHECK(0); break; }
            CHECK(sa2v_aud2_done_seq() >= sa2v_aud2_last_seq());
        } else if (sa2v_aud2_post(&c) != 0) { printf("post failed at %u\n", i); CHECK(0); break; }
        i++;
        if (i % 7u == 0) {                               /* seqlock reader under the writer */
            uint32_t b[STATN];
            if (sa2v_aud2_status_read(STAT, b, STATN) == 0) {
                reads++;
                for (uint32_t j = 1; j < STATN; j++) if (b[j] != b[0]) { torn++; break; }
                if (b[0] < lastk) back++;
                lastk = b[0];
            }
        }
        if (i == N / 2) {                                /* full ring: the consumer stalls 30 ms, posts wait for room */
            __atomic_store_n(&pause_flag, 1, __ATOMIC_RELEASE);
            while (!__atomic_load_n(&consumer_idle, __ATOMIC_ACQUIRE)) sched_yield();
            for (uint32_t j = sa2v_aud2_pending(); j < SA2V_AUD2_RING; j++, i++) { c = mk(F_APPEND, 2, 0, i); CHECK(sa2v_aud2_post(&c) == 0); }
            CHECK(sa2v_aud2_pending() == SA2V_AUD2_RING);
            pthread_t un; pthread_create(&un, 0, unpause, 0);    /* resumes the consumer in 30 ms */
            c = mk(F_APPEND, 2, 0, i);
            const uint32_t tw = mono_ms();
            CHECK(sa2v_aud2_post(&c) == 0);                  /* waits for room */
            i++;
            CHECK(mono_ms() - tw >= 20);
            pthread_join(un, 0);
        }
    }
    __atomic_store_n(&stop_flag, 1, __ATOMIC_RELEASE);
    pthread_join(th, 0);
    sa2v_aud2_stats s; sa2v_aud2_stats_get(&s);
    printf("aud2 stress: %u commands in %u ms, %u post_wait (bad %u, max wait %u us), %u seqlock reads (torn %u, "
           "backwards %u, retries %u), full waits %u, publishes %u\n", i, mono_ms() - t0, waits, wait_bad,
           s.wait_max_us, reads, torn, back, s.seqlock_retries, s.full_waits, publishes);
    CHECK(appended == i && expect == i && wait_bad == 0 && torn == 0 && back == 0);
    CHECK(s.full_fail == 0 && s.full_waits >= 1 && s.posted == i);
}

/* timeouts never drop or reorder (lead, 2026-10-28): the consumer stalls past the timeout; post_wait keeps waiting (the
 * timeout is counted) and returns the command's result once the consumer resumes; a post into a full stalled ring waits
 * the same way instead of failing; everything runs in order */
static void *unpause_after(void *ms) {
    const uint32_t t0 = mono_ms(); while (mono_ms() - t0 < (uint32_t)(uintptr_t)ms) sched_yield();
    __atomic_store_n(&pause_flag, 0, __ATOMIC_RELEASE); return 0;
}
static void cancel_test(void) {
    sa2v_aud2_reset_for_test(); regs_init(); nev = 0; stop_flag = 0; pause_flag = 1; consumer_idle = 0;
    sa2v_aud2_drain(st, g);
    sa2v_aud2_timeout_us = 20000u;
    pthread_t th; pthread_create(&th, 0, consumer, 0);
    while (!__atomic_load_n(&consumer_idle, __ATOMIC_ACQUIRE)) sched_yield();
    pthread_t up; pthread_create(&up, 0, unpause_after, (void *)(uintptr_t)60);
    sa2v_aud2_cmd c = mk(F_LOG, 1, 0, 55);
    uint32_t r = 1;
    const uint32_t t0 = mono_ms();
    CHECK(sa2v_aud2_post_wait_r(&c, &r) == 0 && mono_ms() - t0 >= 40);   /* waited past 2 timeouts, then ran */
    pthread_join(up, 0);
    CHECK(sa2v_aud2_flush() == 0);                       /* consumer running again */
    __atomic_store_n(&pause_flag, 1, __ATOMIC_RELEASE);
    { const uint32_t t1 = mono_ms(); while (mono_ms() - t1 < 10) sched_yield(); }   /* consumer parks */
    c.args[0] = 56;
    for (uint32_t j = 0; j < SA2V_AUD2_RING; j++) CHECK(sa2v_aud2_post(&c) == 0);   /* fills the ring (consumer paused) */
    pthread_create(&up, 0, unpause_after, (void *)(uintptr_t)60);
    c.args[0] = 57; CHECK(sa2v_aud2_post(&c) == 0);      /* full + stalled: waits (counted), then succeeds */
    pthread_join(up, 0);
    CHECK(sa2v_aud2_flush() == 0);                       /* everything before it ran */
    sa2v_aud2_stats s; sa2v_aud2_stats_get(&s);
    CHECK(s.wait_timeouts >= 1 && s.full_stalls >= 1 && s.wait_cancel == 0 && s.full_fail == 0 && s.last_timeout_fn != 0);
    CHECK(evlog[0] == 55);                               /* the timed-out command ran, first */
    __atomic_store_n(&stop_flag, 1, __ATOMIC_RELEASE);
    pthread_join(th, 0);
    sa2v_aud2_timeout_us = 100000u;
}

/* waits are sleeps, not spins (aud-quit, 2026-10-28): while the audio thread is stalled, main's post_wait must spend
 * almost all of the wait blocked (64 relax spins, then semaphore waits of <= 2 ms), so a stalled or dying audio thread
 * can never turn main into a busy loop on its core; and a channel that shuts down while main waits releases it. */
static uint64_t thread_cpu_us(void) {
    struct timespec ts; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}
static void *shutdown_after(void *ms) {
    const uint32_t t0 = mono_ms(); while (mono_ms() - t0 < (uint32_t)(uintptr_t)ms) sa2v_plat_sleep_us(1000);
    sa2v_aud2_shutdown(st, g);                           /* the audio thread's last act (consumer parked: no concurrent drain) */
    return 0;
}
static sa2v_aud2_diag_t diag_mid;                /* the hang reporter's view while main waits (wait_bounds_test) */
static void *diag_after(void *ms) {
    const uint32_t t0 = mono_ms(); while (mono_ms() - t0 < (uint32_t)(uintptr_t)ms) sched_yield();
    sa2v_aud2_diag(&diag_mid); return 0;
}
static void wait_bounds_test(void) {
    sa2v_aud2_reset_for_test(); regs_init(); nev = 0; stop_flag = 0; pause_flag = 1; consumer_idle = 0;
    sa2v_aud2_drain(st, g);
    sa2v_aud2_timeout_us = 20000u;
    pthread_t th; pthread_create(&th, 0, consumer, 0);
    while (!__atomic_load_n(&consumer_idle, __ATOMIC_ACQUIRE)) sched_yield();
    /* 1: stalled 120 ms, then resumes */
    pthread_t up, dg; pthread_create(&up, 0, unpause_after, (void *)(uintptr_t)120);
    pthread_create(&dg, 0, diag_after, (void *)(uintptr_t)60);
    sa2v_aud2_cmd c = mk(F_LOG, 1, 0, 77);
    uint32_t r = 1;
    const uint64_t w0 = sa2v_plat_mono_us(), c0 = thread_cpu_us();
    CHECK(sa2v_aud2_post_wait_r(&c, &r) == 0);
    const uint64_t wall = sa2v_plat_mono_us() - w0, cpu = thread_cpu_us() - c0;
    pthread_join(up, 0); pthread_join(dg, 0);
    {   /* hang diagnostics: mid-wait the reporter sees main in post_wait on exactly this command, not drained yet */
        sa2v_aud2_diag_t d; sa2v_aud2_diag(&d);
        CHECK(diag_mid.main_wait == 1 && diag_mid.wait_seq == sa2v_aud2_last_seq() && diag_mid.wait_fn == F_LOG);
        CHECK(diag_mid.head == sa2v_aud2_last_seq() && diag_mid.tail + 1u == diag_mid.head && diag_mid.active == 1);
        CHECK(d.main_wait == 0 && d.tail == d.head && d.wait_n == diag_mid.wait_n);
    }
    printf("aud2 wait bounds: post_wait blocked %llu ms wall, %llu ms CPU (%.1f %%)\n", (unsigned long long)(wall / 1000u),
           (unsigned long long)(cpu / 1000u), wall ? 100.0 * (double)cpu / (double)wall : 0.0);
    CHECK(wall >= 80000u && cpu * 5u < wall);           /* < 20 % of the wait on the CPU (a spin would be ~100 %) */
    /* 2: the channel shuts down while main waits: post_wait returns (no wait on a dead loop) */
    __atomic_store_n(&pause_flag, 1, __ATOMIC_RELEASE);
    { const uint32_t t1 = mono_ms(); while (mono_ms() - t1 < 10) sched_yield(); }
    while (!__atomic_load_n(&consumer_idle, __ATOMIC_ACQUIRE)) sched_yield();
    pthread_create(&up, 0, shutdown_after, (void *)(uintptr_t)50);
    c.args[0] = 78;
    const uint32_t t2 = mono_ms();
    (void)sa2v_aud2_post_wait_r(&c, &r);                 /* ran by the shutdown's last drain, or cancelled: either returns */
    const uint32_t el = mono_ms() - t2;
    pthread_join(up, 0);
    CHECK(el < 50u + 2u * 20u + 20u);                    /* <= the shutdown + one timeout slice (+ scheduling slack) */
    CHECK(!sa2v_aud2_active() && sa2v_aud2_post(&c) == -1);
    __atomic_store_n(&stop_flag, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&pause_flag, 0, __ATOMIC_RELEASE);
    pthread_join(th, 0);
    sa2v_aud2_timeout_us = 100000u;
}

int main(void) {
    g = calloc(1, GSIZE);
    const char *e = getenv("AUD2_N");
    const uint32_t N = e ? (uint32_t)strtoul(e, 0, 0) : 300000u;
    single_threaded();
    cancel_test();
    wait_bounds_test();
    stress(N);
    printf("test_aud2: %d checks, %d failed\n", checks, failed);
    free(g);
    return failed != 0;
}
