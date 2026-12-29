/* sa2v_aud2.c: the main -> audio-thread command channel (see sa2v_aud2.h, docs/AUDIO_REDESIGN.md).
 *
 * Memory ordering (ARMv7 is weakly ordered: every cross-thread hand-off below is an explicit acquire/release pair;
 * GCC/Clang lower __ATOMIC_RELEASE stores to `dmb ish; str` and __ATOMIC_ACQUIRE loads to `ldr; dmb ish`):
 *  - Ring (SPSC). The producer (main) owns `head`, the consumer (audio thread) owns `tail`. Producer: read tail
 *    (acquire: the consumer has finished reading a slot before it advanced tail past it, so reusing the slot cannot
 *    overwrite a command still being read), write the slot with plain stores, then store head+1 (release: the slot
 *    contents are visible before the new head). Consumer: read head (acquire), read the slot, execute, then store
 *    tail+1 (release). Each slot therefore has exactly one writer at a time; no slot field is read concurrently with a
 *    write, which ThreadSanitizer checks in runtime/tests/test_aud2.c.
 *  - post_wait. The slot's `st` word is the only field both threads modify: PENDING -> RUNNING (consumer CAS) or
 *    PENDING -> CANCELLED (producer CAS after its timeout); exactly one CAS wins. The consumer writes `ret` and then
 *    stores DONE (release); the producer loads DONE (acquire) and then reads `ret`. Wake-ups: the waiter stores
 *    `waiting` = 1 and re-checks its condition, the consumer publishes its progress and then reads `waiting`, both
 *    with sequentially consistent operations (Dekker), so a wake-up is never lost; the sleep is also capped at 2 ms.
 *  - Snapshot (seqlock, Boehm's C11 form). Writer (audio): seq = odd (relaxed), release fence, data stores (relaxed
 *    atomics), seq = even (release). Reader (main): s1 = seq (acquire), data loads (relaxed atomics), acquire fence,
 *    s2 = seq (relaxed); retry if s1 is odd or s1 != s2. The data words are atomics so the race is defined behaviour
 *    (and invisible to TSan); on ARM they are plain ldr/str.
 *  - Handles. The audio thread changes a handle's generation and then pushes its index onto the free ring (release);
 *    main pops it (acquire) before it reads the generation. main binds the object before it posts any command naming
 *    the handle, so the ring's release/acquire publishes the binding.
 * Nothing allocates after the first call; all tables are static. */
#include "sa2v_aud2.h"
#include "sa2v_plat.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#if defined(__arm__)
#  include "offsets_vita.h"
#  define A_EAX VITA_EAX
#  define A_ECX VITA_ECX
#  define A_EDX VITA_EDX
#  define A_EBX VITA_EBX
#  define A_ESI VITA_ESI
#  define A_EDI VITA_EDI
#  define A_EBP VITA_EBP
#  define A_ESP VITA_ESP
#else
#  include "offsets_host.h"
#  define A_EAX HOST_EAX
#  define A_ECX HOST_ECX
#  define A_EDX HOST_EDX
#  define A_EBX HOST_EBX
#  define A_ESI HOST_ESI
#  define A_EDI HOST_EDI
#  define A_EBP HOST_EBP
#  define A_ESP HOST_ESP
#endif

void *__remill_function_call(void *state, uint32_t pc, void *memory);

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }

#define LD(p, o)      __atomic_load_n((p), __ATOMIC_##o)
#define ST(p, v, o)   __atomic_store_n((p), (v), __ATOMIC_##o)
#define CAS(p, e, d)  __atomic_compare_exchange_n((p), (e), (d), 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)
static inline void cpu_relax(void) {
#if defined(__arm__)
    __asm__ volatile("yield");
#elif defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("pause");
#endif
}

/* ---------------------------------------------------------------------------------------------- statistics */
static sa2v_aud2_stats S;                     /* each field has one writer thread; relaxed so readers are defined */
#define INC(f) ST(&S.f, LD(&S.f, RELAXED) + 1u, RELAXED)
void sa2v_aud2_stats_get(sa2v_aud2_stats *o) {
    uint32_t *d = (uint32_t *)o; uint32_t *s = (uint32_t *)&S;
    for (unsigned i = 0; i < sizeof S / 4; i++) d[i] = LD(&s[i], RELAXED);
}

/* ---------------------------------------------------------------------------------------------- the ring */
enum { ST_PLAIN = 0, ST_PENDING = 1, ST_RUNNING = 2, ST_DONE = 3, ST_CANCELLED = 4 };
typedef struct { sa2v_aud2_cmd c; uint32_t st, ret, pad[2]; } slot;     /* 64 bytes */
#define MASK (SA2V_AUD2_RING - 1u)
static slot ring[SA2V_AUD2_RING] __attribute__((aligned(64)));
static struct { uint32_t head; uint32_t mine; u8 pad[56]; } P __attribute__((aligned(64)));   /* producer line */
static struct { uint32_t tail; u8 pad[60]; } C __attribute__((aligned(64)));                  /* consumer line */
static int active;                            /* consumer drains (audio writes, anyone reads) */
static void *aud_state;                       /* the consumer's register file */
static int aud_tid;                           /* OS thread id of the audio thread (for temporary priority inheritance while main waits) */
static int waiting;                           /* main is blocked (main writes, audio reads) */
static struct { uint32_t kind, fn, akind, seq, n; } MW;   /* hang diagnostics: what main waits on (main writes, relaxed) */
static uint32_t ndefer_pub;                   /* copy of the deferred count for the hang reporter (audio writes, relaxed) */
__attribute__((weak)) volatile uint32_t sa2v_aud2_phase;   /* the audio loop's phase (sa2v_native_snd.c), see the header */
static sa2v_plat_sem wake; static int wake_ok;   /* main initialises it before the first `waiting` = 1 */
static sa2v_plat_sem aud_wake; static int aud_wake_ok; static int aud_sleeping;   /* audio thread event-driven wait */
uint32_t sa2v_aud2_timeout_us = 100000u;

void sa2v_aud2_wake_audio(void) {
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (LD(&aud_sleeping, SEQ_CST) && __atomic_exchange_n(&aud_sleeping, 0, __ATOMIC_SEQ_CST)) {
        if (LD(&aud_wake_ok, ACQUIRE)) sa2v_plat_sem_post(&aud_wake);
    }
}
void sa2v_aud2_audio_wait_us(uint64_t wait_us, int (*extra_ready)(void)) {
    if (!LD(&aud_wake_ok, ACQUIRE)) { sa2v_plat_sleep_us(wait_us < 1000u ? wait_us : 1000u); return; }
    ST(&aud_sleeping, 1, SEQ_CST);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (LD(&waiting, SEQ_CST) || (LD(&P.head, ACQUIRE) != LD(&C.tail, ACQUIRE)) || (extra_ready && extra_ready())) {
        ST(&aud_sleeping, 0, SEQ_CST);
        return;
    }
    sa2v_plat_sem_wait_us(&aud_wake, wait_us);
    ST(&aud_sleeping, 0, SEQ_CST);
}

int sa2v_aud2_active(void) { return LD(&active, ACQUIRE); }
int sa2v_aud2_is_audio_thread(const void *state) { return state && LD(&aud_state, ACQUIRE) == state; }
int sa2v_aud2_waiting(void) { return LD(&waiting, SEQ_CST); }
uint32_t sa2v_aud2_pending(void) { return LD(&P.head, ACQUIRE) - LD(&C.tail, ACQUIRE); }
uint32_t sa2v_aud2_last_seq(void) { return P.mine; }
uint32_t sa2v_aud2_done_seq(void) { return LD(&C.tail, ACQUIRE); }

/* main: block until done(arg) or the deadline (0 = none); 1 = done */
static int wait_until(int (*done)(const void *), const void *arg, uint64_t timeout_us) {
    if (done(arg)) return 1;
    for (int i = 0; i < 64; i++) { cpu_relax(); if (done(arg)) return 1; }
    if (!wake_ok) { if (sa2v_plat_sem_init(&wake)) return 0; wake_ok = 1; }
    const uint64_t t0 = sa2v_plat_mono_us();
    int r = 0;
    ST(&waiting, 1, SEQ_CST);
    const int pi_tid = LD(&aud_tid, RELAXED);
    if (pi_tid > 0) sa2v_plat_set_tid_prio(pi_tid, 155);
    sa2v_aud2_wake_audio();
    for (;;) {
        if (done(arg)) { r = 1; break; }
        const uint64_t el = sa2v_plat_mono_us() - t0;
        if (timeout_us && el >= timeout_us) break;
        uint64_t w = timeout_us ? timeout_us - el : 2000u;
        sa2v_plat_sem_wait_us(&wake, w < 2000u ? w : 2000u);
    }
    ST(&waiting, 0, SEQ_CST);
    if (pi_tid > 0) {
#ifdef __vita__
        extern int sa2v_snd_pin_prio __attribute__((weak));
        const int base_prio = (&sa2v_snd_pin_prio && sa2v_snd_pin_prio > 0) ? sa2v_snd_pin_prio : 160;
#else
        const int base_prio = 160;
#endif
        sa2v_plat_set_tid_prio(pi_tid, base_prio);
    }
    const uint32_t us = (uint32_t)(sa2v_plat_mono_us() - t0);
    if (us > LD(&S.wait_max_us, RELAXED)) ST(&S.wait_max_us, us, RELAXED);
    { static uint64_t tot; tot += us; ST(&S.wait_total_ms, (uint32_t)(tot / 1000u), RELAXED); }   /* main only */
    return r;
}
static void wake_main(void) {               /* audio: after publishing progress */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (LD(&waiting, SEQ_CST)) sa2v_plat_sem_post(&wake);
}
static int has_space(const void *a) { (void)a; return P.mine - LD(&C.tail, ACQUIRE) < SA2V_AUD2_RING; }

/* main: append; returns the slot or NULL (inactive / still full after the timeout) */
static slot *put(const sa2v_aud2_cmd *c, uint32_t st) {
    if (!LD(&active, ACQUIRE)) { INC(inactive_fail); return 0; }
    if (!has_space(0)) {
        INC(full_waits);
        ST(&MW.seq, P.mine + 1u, RELAXED); ST(&MW.fn, c->fn, RELAXED); ST(&MW.kind, 2u, RELAXED); ST(&MW.n, MW.n + 1u, RELAXED);
        /* never drop or reorder: wait as long as the audio thread is alive (a timeout is counted, not acted on); only a
         * channel that shut down (no consumer, ring abandoned) lets the caller fall back to the original call */
        while (!wait_until(has_space, 0, sa2v_aud2_timeout_us)) {
            INC(full_stalls); ST(&S.last_timeout_fn, c->fn, RELAXED);
            if (!LD(&active, ACQUIRE)) { INC(full_fail); ST(&MW.kind, 0u, RELAXED); return 0; }
        }
        ST(&MW.kind, 0u, RELAXED);
    }
    const uint32_t h = P.mine;
    slot *s = &ring[h & MASK];
    s->c = *c; s->c.seq = h + 1u;
    if ((s->c.nargs & 0x0Fu) > 8u) s->c.nargs = (s->c.nargs & ~0x0Fu) | 8u;
    s->ret = 0;
    ST(&s->st, st, RELAXED);                 /* published by the head release below */
    P.mine = h + 1u;
    ST(&P.head, h + 1u, RELEASE);
    INC(posted);
    return s;
}
int sa2v_aud2_post(const sa2v_aud2_cmd *c) { return put(c, ST_PLAIN) ? 0 : -1; }

static int is_done(const void *a) { return LD(&((slot *)a)->st, ACQUIRE) == ST_DONE; }
int sa2v_aud2_post_wait_r(const sa2v_aud2_cmd *c, uint32_t *eax) {
    sa2v_aud2_cmd k = *c; k.nargs &= ~SA2V_AUD2_F_DEFER;
    slot *s = put(&k, ST_PENDING);
    if (!s) return -1;
    INC(waited);
    ST(&MW.seq, s->c.seq, RELAXED); ST(&MW.fn, k.fn, RELAXED);
    ST(&MW.akind, k.fn == SA2V_AUD2_OP_NATIVE ? k.args[1] : 0u, RELAXED); ST(&MW.kind, 1u, RELAXED); ST(&MW.n, MW.n + 1u, RELAXED);
    while (!wait_until(is_done, s, sa2v_aud2_timeout_us)) {
        /* timeout: counted (and the command id kept for the diagnostics line), but the command stays queued and runs in
         * order; main keeps waiting while the audio thread is alive. Cancel only when the channel is gone. */
        INC(wait_timeouts); ST(&S.last_timeout_fn, c->fn, RELAXED);
        if (!LD(&active, ACQUIRE)) {
            uint32_t e = ST_PENDING;
            if (CAS(&s->st, &e, ST_CANCELLED)) { INC(wait_cancel); ST(&MW.kind, 0u, RELAXED); return -1; }   /* never ran, never will */
            wait_until(is_done, s, 0);       /* it is running now: its end is near */
            break;
        }
    }
    ST(&MW.kind, 0u, RELAXED);
    const uint32_t r = s->ret;
    if (eax) *eax = r;
    return 0;
}
void sa2v_aud2_diag(sa2v_aud2_diag_t *o) {
    o->head = LD(&P.head, RELAXED); o->tail = LD(&C.tail, RELAXED); o->active = (uint32_t)LD(&active, RELAXED);
    o->waiting = (uint32_t)LD(&waiting, RELAXED); o->ndefer = LD(&ndefer_pub, RELAXED);
    o->main_wait = LD(&MW.kind, RELAXED); o->wait_fn = LD(&MW.fn, RELAXED); o->wait_kind = LD(&MW.akind, RELAXED);
    o->wait_seq = LD(&MW.seq, RELAXED); o->wait_n = LD(&MW.n, RELAXED); o->audio_phase = sa2v_aud2_phase;
}
uint32_t sa2v_aud2_post_wait(const sa2v_aud2_cmd *c) { uint32_t r = 0; sa2v_aud2_post_wait_r(c, &r); return r; }
int sa2v_aud2_flush(void) { sa2v_aud2_cmd c; memset(&c, 0, sizeof c); c.fn = SA2V_AUD2_OP_NOP; return sa2v_aud2_post_wait_r(&c, 0); }

/* ---------------------------------------------------------------------------------------------- handles */
#define HMASK (SA2V_AUD2_HMAX - 1u)
#define GBITS 22u
static uint32_t hgen[SA2V_AUD2_HMAX], hobj[SA2V_AUD2_HMAX];
static uint16_t hfree[SA2V_AUD2_HMAX];
static uint32_t fhead, ftail;                 /* free ring: audio pushes (fhead), main pops (ftail) */
static int h_init;                            /* main only */
uint32_t sa2v_aud2_h_alloc(uint32_t obj) {
    if (!h_init) {                            /* before any command names a handle: the ring publishes it */
        for (uint32_t i = 1; i < SA2V_AUD2_HMAX; i++) { hgen[i] = 1; hfree[i - 1] = (uint16_t)i; }
        ST(&fhead, SA2V_AUD2_HMAX - 1u, RELEASE); h_init = 1;
    }
    const uint32_t t = ftail;
    if (t == LD(&fhead, ACQUIRE)) return 0;
    const uint32_t i = hfree[t & HMASK];
    ST(&ftail, t + 1u, RELEASE);
    hobj[i] = obj;
    return i | (hgen[i] << 10);
}
int sa2v_aud2_h_release(uint32_t h) {
    sa2v_aud2_cmd c; memset(&c, 0, sizeof c); c.fn = SA2V_AUD2_OP_HFREE; c.args[0] = h;
    return sa2v_aud2_post(&c);
}
static int h_live(uint32_t h) { const uint32_t i = h & HMASK; return h && i && hgen[i] == h >> 10; }
int sa2v_aud2_h_resolve(uint32_t h, uint32_t *obj) {
    if (!h_live(h)) { INC(stale_handles); return 0; }
    *obj = hobj[h & HMASK]; return 1;
}
int sa2v_aud2_h_bind(uint32_t h, uint32_t obj) {
    if (!h_live(h)) { INC(stale_handles); return 0; }
    hobj[h & HMASK] = obj; return 1;
}
static void h_free(uint32_t h) {              /* audio (OP_HFREE) */
    if (!h_live(h)) { INC(stale_handles); return; }
    const uint32_t i = h & HMASK;
    uint32_t g = (hgen[i] + 1u) & ((1u << GBITS) - 1u); if (!g) g = 1;
    hgen[i] = g; hobj[i] = 0;
    const uint32_t f = fhead;                 /* only the audio thread writes fhead after init */
    hfree[f & HMASK] = (uint16_t)i;
    ST(&fhead, f + 1u, RELEASE);
}

/* ---------------------------------------------------------------------------------------------- natives */
static sa2v_aud2_native_fn natives[32];
static uint32_t nnatives;
int sa2v_aud2_native_register(sa2v_aud2_native_fn fn) {
    const uint32_t n = nnatives;
    if (!fn || n >= 32u) return -1;
    natives[n] = fn; ST(&nnatives, n + 1u, RELEASE);
    return (int)n;
}

/* ---------------------------------------------------------------------------------------------- replay */
static const int regoff[8] = { A_EAX, A_ECX, A_EDX, A_EBX, A_ESI, A_EDI, A_EBP, A_ESP };
static uint32_t exec(u8 *s, void *memory, const sa2v_aud2_cmd *c, const uint32_t sv[8]) {
    if (c->fn < SA2V_AUD2_OP_LIMIT) {
        switch (c->fn) {
        case SA2V_AUD2_OP_NATIVE: {
            const uint32_t id = c->args[0];
            if (id < LD(&nnatives, ACQUIRE)) return natives[id](s, memory, c);
            return 0;
        }
        case SA2V_AUD2_OP_HFREE: h_free(c->args[0]); return 0;
        default: return 0;
        }
    }
    u8 *g = (u8 *)memory;
    const uint32_t n = c->nargs & 0x0Fu;
    uint32_t esp = ((sv[7] - 0x100u) & ~0xFu) - 4u * n - 4u;   /* below the caller's live frame, 16-aligned args */
    for (uint32_t i = 0; i < n; i++) wr32(g + esp + 4u + 4u * i, c->args[i]);
    wr32(g + esp, SA2V_AUD2_RET_PC);
    wr32(s + A_EAX, c->nargs & SA2V_AUD2_F_EAX ? c->args[7] : 0u);
    wr32(s + A_ECX, c->ecx);
    wr32(s + A_EDX, c->nargs & SA2V_AUD2_F_EDX ? c->args[6] : 0u);
    wr32(s + A_ESI, c->nargs & SA2V_AUD2_F_ESI ? c->args[5] : sv[4]);
    wr32(s + A_EBX, sv[3]); wr32(s + A_EDI, sv[5]); wr32(s + A_EBP, sv[6]);
    wr32(s + A_ESP, esp);
    __remill_function_call(s, c->fn, memory);
    return rd32(s + A_EAX);
}

/* deferred commands (audio only): run in the next publish */
#define NDEFER 256u
static sa2v_aud2_cmd defer[NDEFER];
static uint32_t ndefer;

static void drain_ring(u8 *s, void *memory, const uint32_t sv[8]) {
    const uint32_t h = LD(&P.head, ACQUIRE);  /* only what is there now: a busy producer cannot starve the render */
    uint32_t t = C.tail;
    if (t == h) return;
    for (; t != h; t++) {
        slot *sl = &ring[t & MASK];
        uint32_t st = LD(&sl->st, RELAXED);  /* written before the head release we acquired */
        if (st == ST_PENDING) {
            uint32_t e = ST_PENDING;
            if (!CAS(&sl->st, &e, ST_RUNNING)) st = ST_CANCELLED;   /* main gave up on it */
        }
        if (st == ST_CANCELLED) { INC(cancelled_skipped); ST(&C.tail, t + 1u, RELEASE); continue; }
        if (st == ST_PLAIN && (sl->c.nargs & SA2V_AUD2_F_DEFER)) {
            if (ndefer < NDEFER) { defer[ndefer++] = sl->c; ST(&ndefer_pub, ndefer, RELAXED); INC(deferred); ST(&C.tail, t + 1u, RELEASE); continue; }
            INC(defer_overflow);             /* no room: run it now (still after the previous render) */
        }
        const sa2v_aud2_cmd c = sl->c;
        const uint32_t r = exec(s, memory, &c, sv);
        INC(executed);
        if (st == ST_PENDING) { sl->ret = r; ST(&sl->st, ST_DONE, RELEASE); }
        ST(&C.tail, t + 1u, RELEASE);
        if (st == ST_PENDING) wake_main();
    }
    wake_main();                              /* a full-ring waiter */
}

void sa2v_aud2_drain(void *state, void *memory) {
    u8 *s = (u8 *)state;
    if (!LD(&aud_wake_ok, RELAXED)) { if (!sa2v_plat_sem_init(&aud_wake)) ST(&aud_wake_ok, 1, RELEASE); }
    if (!LD(&aud_tid, RELAXED)) { const int tid = sa2v_plat_tid(); if (tid > 0) ST(&aud_tid, tid, RELAXED); }
    if (!LD(&aud_state, RELAXED)) ST(&aud_state, state, RELEASE);
    if (!LD(&active, RELAXED)) ST(&active, 1, RELEASE);
    INC(drains);
    if (LD(&P.head, ACQUIRE) == C.tail) return;
    uint32_t sv[8];
    for (int i = 0; i < 8; i++) sv[i] = rd32(s + regoff[i]);
    drain_ring(s, memory, sv);
    for (int i = 0; i < 8; i++) wr32(s + regoff[i], sv[i]);
}

void sa2v_aud2_shutdown(void *state, void *memory) {
    sa2v_aud2_drain(state, memory);
    ST(&active, 0, SEQ_CST);                  /* posts from now on fail (callers fall back) */
    sa2v_aud2_drain(state, memory);           /* anything posted while we switched */
    ST(&active, 0, SEQ_CST);
    if (ndefer) sa2v_aud2_publish(memory);
}

/* ---------------------------------------------------------------------------------------------- snapshot */
typedef struct { uint32_t addr, ndw, off; } range;
static range ranges[32];
static uint32_t nranges, snap_used;           /* main writes (nranges published with release) */
static uint32_t snap[SA2V_AUD2_SNAP_DW];
static uint32_t snap_seq, snap_applied, snap_gen;

int sa2v_aud2_watch(uint32_t addr, uint32_t bytes) {
    const uint32_t n = nranges, ndw = (bytes + 3u) / 4u;
    if (n >= 32u || !ndw || (addr & 3u) || snap_used + ndw > SA2V_AUD2_SNAP_DW || addr + 4u * ndw < addr) return -1;
    ranges[n] = (range){ addr, ndw, snap_used };
    snap_used += ndw;
    ST(&nranges, n + 1u, RELEASE);
    return 0;
}

__attribute__((weak)) void sa2v_aud2_shim_stats(uint32_t out[9]) { memset(out, 0, 9 * sizeof *out); }   /* the shim overrides it */
/* stats line every 1024 publishes (~10 s): host env SA2V_AUD2_LOG=1 prints to stderr; the Vita build prints it through
 * sa2v_aud2_log_sink when main.c sets one (diagnostics; one snprintf per ~10 s on the audio thread) */
void (*sa2v_aud2_log_sink)(const char *);
static void stats_line(void) {
    static int init, on;
#if !defined(__arm__)
    if (!init) { init = 1; const char *e = getenv("SA2V_AUD2_LOG"); on = e && *e == '1'; }
#else
    init = 1; on = sa2v_aud2_log_sink != 0;
#endif
    if (!on) return;
    sa2v_aud2_stats t; sa2v_aud2_stats_get(&t);
    uint32_t sh[9] = {0}; sa2v_aud2_shim_stats(sh);
    char line[320];
    snprintf(line, sizeof line, "AUD2 posted %u executed %u drains %u waited %u (total %u ms) wait_max %u us timeouts %u full_stalls %u cancel %u inactive %u | shim posted %u post_fail %u waited %u flushes %u read_flush %u status_flush %u player_diff %u",
             t.posted, t.executed, t.drains, t.waited, t.wait_total_ms, t.wait_max_us, t.wait_timeouts, t.full_stalls, t.wait_cancel, t.inactive_fail,
             sh[0], sh[1], sh[3], sh[4], sh[6], sh[7], sh[8]);
#if !defined(__arm__)
    fprintf(stderr, "%s\n", line);
#else
    sa2v_aud2_log_sink(line);
#endif
}
void sa2v_aud2_publish(void *memory) {
    { static uint32_t np; if ((++np & 1023u) == 0) stats_line(); }
    u8 *g = (u8 *)memory;
    if (ndefer) {                             /* deferred reclamation: the render that may have used it is over */
        u8 *s = (u8 *)LD(&aud_state, ACQUIRE);
        if (s) {
            uint32_t sv[8];
            for (int i = 0; i < 8; i++) sv[i] = rd32(s + regoff[i]);
            for (uint32_t i = 0; i < ndefer; i++) { exec(s, memory, &defer[i], sv); INC(executed); }
            for (int i = 0; i < 8; i++) wr32(s + regoff[i], sv[i]);
        }
        ndefer = 0; ST(&ndefer_pub, 0u, RELAXED);
    }
    const uint32_t nr = LD(&nranges, ACQUIRE), q = snap_seq;
    ST(&snap_seq, q + 1u, RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    for (uint32_t r = 0; r < nr; r++) {
        const range *R = &ranges[r];
        for (uint32_t i = 0; i < R->ndw; i++) ST(&snap[R->off + i], rd32(g + R->addr + 4u * i), RELAXED);
    }
    ST(&snap_applied, C.tail, RELAXED);
    ST(&snap_gen, LD(&snap_gen, RELAXED) + 1u, RELAXED);
    ST(&snap_seq, q + 2u, RELEASE);
    INC(publishes);
}

static const range *find(uint32_t addr, uint32_t ndw) {
    const uint32_t nr = LD(&nranges, ACQUIRE);
    for (uint32_t r = 0; r < nr; r++) {
        const range *R = &ranges[r];
        if (addr >= R->addr && !((addr - R->addr) & 3u) && (addr - R->addr) / 4u + ndw <= R->ndw) return R;
    }
    return 0;
}
int sa2v_aud2_status_read(uint32_t addr, uint32_t *dst, uint32_t ndw) {
    const range *R = find(addr, ndw);
    if (!R || !ndw) { INC(status_miss); return -1; }
    const uint32_t o = R->off + (addr - R->addr) / 4u;
    for (unsigned tries = 0;; tries++) {
        const uint32_t s1 = LD(&snap_seq, ACQUIRE);
        if (!(s1 & 1u)) {
            if (!s1) { INC(status_miss); return -1; }   /* nothing published yet */
            for (uint32_t i = 0; i < ndw; i++) dst[i] = LD(&snap[o + i], RELAXED);
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            if (LD(&snap_seq, RELAXED) == s1) return 0;
        }
        INC(seqlock_retries);
        if (tries > 64) sa2v_plat_sleep_us(0); else cpu_relax();
    }
}
int sa2v_aud2_status_get(uint32_t addr, uint32_t *v) { return sa2v_aud2_status_read(addr, v, 1); }
uint32_t sa2v_aud2_status(uint32_t addr) { uint32_t v = 0; return sa2v_aud2_status_get(addr, &v) ? 0u : v; }
uint32_t sa2v_aud2_status_seq(void) {
    for (unsigned tries = 0;; tries++) {   /* as status_read: never an unbounded spin (a writer preempted mid-publish) */
        const uint32_t s1 = LD(&snap_seq, ACQUIRE);
        if (s1 & 1u) { if (tries > 64) sa2v_plat_sleep_us(0); else cpu_relax(); continue; }
        const uint32_t a = LD(&snap_applied, RELAXED);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (LD(&snap_seq, RELAXED) == s1) return a;
    }
}
uint32_t sa2v_aud2_snapshot_gen(void) { return LD(&snap_gen, RELAXED); }

void sa2v_aud2_reset_for_test(void) {
    memset(ring, 0, sizeof ring); memset(&P, 0, sizeof P); memset(&C, 0, sizeof C); memset(&S, 0, sizeof S);
    active = 0; aud_state = 0; waiting = 0; aud_sleeping = 0;
    memset(hgen, 0, sizeof hgen); memset(hobj, 0, sizeof hobj); fhead = ftail = 0; h_init = 0;
    nnatives = 0; ndefer = 0; ndefer_pub = 0; memset(&MW, 0, sizeof MW); nranges = snap_used = 0; snap_seq = snap_applied = snap_gen = 0;
    sa2v_aud2_timeout_us = 100000u;
}
