/* test_logq.c: the async log queue (platform/sa2v_logq.h, run.cfg log_async=1).
 *  1 basic: order, wrap-around with every length 1..300, refusals, counters
 *  2 stalled consumer: a producer never blocks, every line past the ring's room is dropped and counted, the kept ones
 *    come out first-in first-out
 *  3 stress: 4 producers, a consumer whose sink stalls (a slow memory card); per-producer order, nothing lost but the
 *    counted drops, push latency bounded while the sink is stalled
 *  4 flush: mark + wait writes every line queued before the mark, in order
 * Builds: make test (ASan/UBSan), make tsan-logq (ThreadSanitizer). */
#include "sa2v_logq.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint64_t now_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u; }

/* a sink that collects everything (optionally stalling per batch like a slow card) */
typedef struct { char *out; size_t n, cap; int stall_us; uint32_t batches; } col_t;   /* stall_us: atomic access */
static void col_sink(void *u, const char *p, uint32_t n) {
    col_t *c = (col_t *)u;
    const int st = __atomic_load_n(&c->stall_us, __ATOMIC_RELAXED); if (st) usleep((useconds_t)st);
    if (c->n + n > c->cap) { c->cap = (c->n + n) * 2; c->out = (char *)realloc(c->out, c->cap); }
    memcpy(c->out + c->n, p, n); c->n += n; c->batches++;
}

static void test_basic(void) {
    static uint32_t mem[256]; sa2v_logq q;       /* 1 KB ring */
    CHECK(sa2v_logq_init(&q, mem, sizeof mem) == 0, "init");
    CHECK(sa2v_logq_init(&q, mem, 1000) < 0, "cap not a power of two refused");
    CHECK(sa2v_logq_init(&q, mem, sizeof mem) == 0, "init again");
    char line[400], got[400];
    CHECK(sa2v_logq_push(&q, line, 0) == 0, "empty refused");
    CHECK(sa2v_logq_push(&q, line, SA2V_LOGQ_MAXLINE + 1) == 0, "too long refused");
    CHECK(sa2v_logq_push(&q, line, 1021) == 0, "longer than the ring refused");
    CHECK(sa2v_logq_pop(&q, got, sizeof got) == 0, "empty pop");
    uint32_t pushed = 0;
    for (uint32_t len = 1; len <= 300; len++) {       /* every length, wrapping the 1 KB ring many times */
        for (uint32_t i = 0; i < len; i++) line[i] = (char)('a' + (len + i) % 26);
        CHECK(sa2v_logq_push(&q, line, len) == 1, "push len %u", len); pushed++;
        if (len % 3 == 0) {                           /* two queued, then drain: records straddle the ring's end */
            int k;
            while ((k = sa2v_logq_pop(&q, got, sizeof got)) > 0) {
                for (int i = 0; i < k; i++) if (got[i] != (char)('a' + ((uint32_t)k + (uint32_t)i) % 26)) { CHECK(0, "content len %d", k); break; }
            }
            CHECK(k == 0, "drained (k %d)", k);
        }
    }
    int k; while ((k = sa2v_logq_pop(&q, got, sizeof got)) > 0) {}
    CHECK(q.pushed == pushed && q.dropped == 0, "counters %u/%u", q.pushed, q.dropped);
    /* -2: a line that does not fit in the caller's buffer stays queued */
    memset(line, 'x', 200); CHECK(sa2v_logq_push(&q, line, 200) == 1, "push 200");
    CHECK(sa2v_logq_pop(&q, got, 100) == -2, "too small out buffer");
    CHECK(sa2v_logq_pop(&q, got, 200) == 200, "then it pops");
    /* -1: a reserved record whose producer has not committed yet blocks the consumer (order kept) */
    q.head += 8u;                                    /* fake a reservation (zeroed memory = uncommitted header) */
    CHECK(sa2v_logq_pop(&q, got, sizeof got) == -1, "uncommitted record");
    __atomic_store_n(sa2v_logq_hdr(&q, q.tail), SA2V_LOGQ_COMMIT | 4u, __ATOMIC_RELEASE); memcpy(q.buf + ((q.tail + 4u) & (q.cap - 1u)), "abc\n", 4);
    CHECK(sa2v_logq_pop(&q, got, sizeof got) == 4 && !memcmp(got, "abc\n", 4), "committed later");
    char d[12]; uint32_t n = sa2v_logq_u32(d, 0); d[n] = 0; CHECK(!strcmp(d, "0"), "u32 0");
    n = sa2v_logq_u32(d, 4294967295u); d[n] = 0; CHECK(!strcmp(d, "4294967295"), "u32 max");
    printf("basic: %u lines of every length 1..300 through a 1 KB ring\n", pushed);
}

/* 2: the consumer never runs; the producer must not block, the overflow is dropped and counted */
static void test_stalled(void) {
    static uint32_t mem[4096]; sa2v_logq q; sa2v_logq_init(&q, mem, sizeof mem);   /* 16 KB */
    char line[128]; uint32_t ok = 0, drop = 0, first_drop = 0; uint64_t worst = 0;
    for (uint32_t i = 0; i < 2000; i++) {
        const int n = snprintf(line, sizeof line, "[%6u] line number %u with some padding text\n", i, i);
        const uint64_t t0 = now_us();
        const int r = sa2v_logq_push(&q, line, (uint32_t)n);
        const uint64_t dt = now_us() - t0; if (dt > worst) worst = dt;
        if (r == 1) { CHECK(!drop, "a line queued after the first drop with no consumer (%u)", i); ok++; }
        else { CHECK(r == -1, "full -> -1"); if (!drop) first_drop = i; drop++; }
    }
    CHECK(q.pushed == ok && q.dropped == drop && ok + drop == 2000, "counters pushed %u dropped %u", q.pushed, q.dropped);
    CHECK(ok > 200 && ok < 400, "16 KB holds ~%u 60-byte lines", ok);
    col_t c = {0}; int pend;
    const uint32_t w = sa2v_logq_service(&q, (char[SA2V_LOGQ_MAXLINE]){0}, SA2V_LOGQ_MAXLINE, col_sink, &c, &pend);
    CHECK(w == ok && q.written == ok && !pend, "service wrote %u of %u", w, ok);
    uint32_t i = 0; char *p = c.out, *e = c.out + c.n;
    while (p < e) { unsigned v = 0; CHECK(sscanf(p, "[%6u]", &v) == 1 && v == i, "order at %u (%u)", i, v); i++; p = memchr(p, '\n', (size_t)(e - p)) + 1; }
    CHECK(i == ok, "lines out %u", i);
    CHECK(sa2v_logq_pending(&q) == 0, "nothing pending");
    printf("stalled consumer: %u queued, %u dropped (first at line %u), worst push %llu us\n", ok, drop, first_drop, (unsigned long long)worst);
    free(c.out);
}

/* 3 + 4: producers against a stalling consumer, then a flush */
#define NP 4
#define PER 20000
static sa2v_logq Q; static uint32_t QMEM[8192];          /* 32 KB, as on the Vita */
static int stop_consumer, consumer_go = 1;   /* atomic access */
static col_t COL;
static uint64_t worst_push[NP], stalled_pushes[NP];
static uint32_t accepted[NP];
static void *producer(void *a) {
    const int id = (int)(intptr_t)a; char line[300];
    for (uint32_t i = 0; i < PER; i++) {
        const int pad = (int)((i * 7u + (uint32_t)id) % 200u);
        const int n = snprintf(line, sizeof line, "P%d %u %.*s\n", id, i, pad, "................................................................................................................................................................................................................");
        const int stalled = __atomic_load_n(&COL.stall_us, __ATOMIC_RELAXED) != 0;
        const uint64_t t0 = now_us();
        const int r = sa2v_logq_push(&Q, line, (uint32_t)n);
        const uint64_t dt = now_us() - t0;
        if (dt > worst_push[id]) worst_push[id] = dt;
        if (stalled) stalled_pushes[id]++;
        if (r == 1) accepted[id]++;
        if ((i & 15u) == 0) usleep(100);                  /* bursts, like a game's log (macOS sleeps ~1 ms: ~1.5 s per producer) */
    }
    return NULL;
}
static void *consumer(void *a) {
    (void)a; static char batch[8192]; int pend;
    while (!__atomic_load_n(&stop_consumer, __ATOMIC_ACQUIRE)) {
        if (!__atomic_load_n(&consumer_go, __ATOMIC_ACQUIRE)) { usleep(1000); continue; }
        if (!sa2v_logq_service(&Q, batch, sizeof batch, col_sink, &COL, &pend)) usleep(pend ? 50 : 200);
    }
    return NULL;
}
static void test_stress(void) {
    sa2v_logq_init(&Q, QMEM, sizeof QMEM);
    pthread_t pc, pp[NP];
    pthread_create(&pc, NULL, consumer, NULL);
    for (int i = 0; i < NP; i++) pthread_create(&pp[i], NULL, producer, (void *)(intptr_t)i);
    /* the card stalls: every batch takes 40 ms for a while, then the consumer stops completely for 300 ms */
    usleep(20000); __atomic_store_n(&COL.stall_us, 40000, __ATOMIC_RELAXED); usleep(300000); __atomic_store_n(&COL.stall_us, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&consumer_go, 0, __ATOMIC_RELEASE); usleep(300000); __atomic_store_n(&consumer_go, 1, __ATOMIC_RELEASE);
    for (int i = 0; i < NP; i++) pthread_join(pp[i], NULL);
    /* 4: flush: everything queued before the mark reaches the sink, in order */
    const uint32_t mark = sa2v_logq_mark(&Q); const uint64_t f0 = now_us();
    while (!sa2v_logq_flushed(&Q, mark) && now_us() - f0 < 5000000u) usleep(1000);
    const uint64_t flush_us = now_us() - f0;
    CHECK(sa2v_logq_flushed(&Q, mark), "flush finished");
    __atomic_store_n(&stop_consumer, 1, __ATOMIC_RELEASE); pthread_join(pc, NULL);
    uint32_t acc = 0; for (int i = 0; i < NP; i++) acc += accepted[i];
    CHECK(Q.pushed == acc && Q.pushed + Q.dropped == NP * PER, "pushed %u + dropped %u = %u", Q.pushed, Q.dropped, NP * PER);
    CHECK(Q.written == Q.pushed, "written %u = pushed %u after the flush", Q.written, Q.pushed);
    CHECK(Q.dropped > 0, "the stalls overflowed the ring (dropped %u)", Q.dropped);
    CHECK(sa2v_logq_pending(&Q) == 0, "nothing pending");
    /* every line intact, per-producer sequence strictly increasing, counts match */
    int64_t last[NP]; uint32_t seen[NP] = {0}; for (int i = 0; i < NP; i++) last[i] = -1;
    char *p = COL.out, *e = COL.out + COL.n; uint32_t lines = 0, bad = 0;
    while (p < e) {
        char *nl = memchr(p, '\n', (size_t)(e - p)); if (!nl) { bad++; break; }
        int id; unsigned seq;
        if (sscanf(p, "P%d %u ", &id, &seq) != 2 || id < 0 || id >= NP) bad++;
        else {
            const int pad = (int)((seq * 7u + (uint32_t)id) % 200u);
            char want[300]; const int n = snprintf(want, sizeof want, "P%d %u %.*s\n", id, seq, pad, "................................................................................................................................................................................................................");
            if (n != nl + 1 - p || memcmp(want, p, (size_t)n)) bad++;
            if ((int64_t)seq <= last[id]) bad++;
            last[id] = seq; seen[id]++;
        }
        lines++; p = nl + 1;
    }
    CHECK(!bad, "%u bad lines", bad);
    CHECK(lines == Q.written, "lines out %u = written %u", lines, Q.written);
    for (int i = 0; i < NP; i++) CHECK(seen[i] == accepted[i], "producer %d: %u out, %u accepted", i, seen[i], accepted[i]);
    uint64_t worst = 0, st = 0; for (int i = 0; i < NP; i++) { if (worst_push[i] > worst) worst = worst_push[i]; st += stalled_pushes[i]; }
    /* the producer never waits for the consumer: a push is a CAS + memcpy. The bound is far below the 40 ms batch
     * stall and the 300 ms consumer stop (only host preemption can make one push slow, not the sink) */
    CHECK(worst < 20000u, "worst push %llu us (sink stalls 40 ms per batch)", (unsigned long long)worst);
    printf("stress: %d producers x %d lines, %u written in %u batches, %u dropped (%u bytes) while the sink stalled; "
           "%llu pushes during the 40 ms stalls; worst push %llu us; flush %.1f ms\n", NP, PER, Q.written, Q.batches, Q.dropped,
           Q.dropped_bytes, (unsigned long long)st, (unsigned long long)worst, flush_us / 1000.0);
    free(COL.out);
}

int main(void) {
    test_basic();
    test_stalled();
    test_stress();
    printf("test_logq: %s (%d failed)\n", fails ? "FAILED" : "all passed", fails);
    return fails != 0;
}
