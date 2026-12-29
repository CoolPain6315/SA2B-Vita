/* sa2v_logq.h: the async log queue behind run.cfg log_async=1 (log-async helper 2026-10-28, work/log-async/RESULT.md).
 * Why: on Vita 2 (evidence/ab-v2gpu4base0/1/log.txt) nothing reached log.txt from 77.1 s to 82.2 s and the game had a
 * 5.0 s frame; every lg() in poc/sa2v-vita/src/main.c is an open + write + close on ux0 (about 20 ms per line on a
 * healthy card, seconds on a slow one), done by whichever thread logs, under a lock other threads also need.
 * With log_async=1 lg() formats the line, copies it into this queue and returns; one low-priority writer thread
 * (main.c logq_writer) moves the lines to the card in batches (one open/write/close per batch).
 *
 * The queue: a bounded byte ring, many producers, one consumer, no lock.
 *  - push (any thread): one CAS on head reserves the record, the text is copied, the 4-byte header (length | COMMIT)
 *    is stored last with release. Never blocks, never sleeps, never makes a system call: when the ring is full the line
 *    is dropped and counted (dropped / dropped_bytes). The CAS only retries when another producer won it.
 *  - pop / service (one consumer thread): reads committed records in reservation order, zeroes each consumed record
 *    (so a later reservation starts with an uncommitted header) and only then advances tail with release.
 *  - done: bytes whose lines reached the sink. A flush takes mark = head and waits until done >= mark: every line
 *    queued before the flush is then on the card, in order.
 * Limits: a producer stopped between its CAS and its commit (it was preempted inside a <= 4 KB memcpy) holds the
 * consumer at that record until it resumes; pop returns -1 for it and later lines wait behind it (order kept).
 * Host-tested by runtime/tests/test_logq.c (ASan/UBSan and TSan builds). Header only: main.c (Vita) and the test share it. */
#ifndef SA2V_LOGQ_H
#define SA2V_LOGQ_H
#include <stdint.h>
#include <string.h>

#define SA2V_LOGQ_COMMIT  0x80000000u
#define SA2V_LOGQ_MAXLINE 4096u          /* longer lines are refused (push returns 0: the caller writes them itself) */

typedef struct {
    char *buf; uint32_t cap;             /* cap: power of two, >= 2 * (4 + SA2V_LOGQ_MAXLINE) recommended; buf 4-byte aligned */
    uint32_t head;                       /* bytes reserved (producers, CAS) */
    uint32_t tail;                       /* bytes consumed (the consumer; producers read it) */
    uint32_t done;                       /* bytes whose lines the sink has taken (the consumer; flush waits on it) */
    uint32_t pushed, dropped, dropped_bytes, written, batches;   /* lines (dropped_bytes: bytes) */
} sa2v_logq;

static inline uint32_t sa2v_logq_rec(uint32_t n) { return 4u + ((n + 3u) & ~3u); }
static inline int sa2v_logq_init(sa2v_logq *q, void *mem, uint32_t cap) {
    if (!q || !mem || cap < 64u || (cap & (cap - 1u)) || ((uintptr_t)mem & 3u)) return -1;
    memset(q, 0, sizeof *q); memset(mem, 0, cap);
    q->buf = (char *)mem; q->cap = cap;
    return 0;
}
static inline void sa2v_logq_cp_in(sa2v_logq *q, uint32_t at, const char *s, uint32_t n) {
    const uint32_t o = at & (q->cap - 1u), k = q->cap - o < n ? q->cap - o : n;
    memcpy(q->buf + o, s, k); if (n > k) memcpy(q->buf, s + k, n - k);
}
static inline void sa2v_logq_cp_out(const sa2v_logq *q, uint32_t at, char *d, uint32_t n) {
    const uint32_t o = at & (q->cap - 1u), k = q->cap - o < n ? q->cap - o : n;
    memcpy(d, q->buf + o, k); if (n > k) memcpy(d + k, q->buf, n - k);
}
static inline void sa2v_logq_zero(sa2v_logq *q, uint32_t at, uint32_t n) {
    const uint32_t o = at & (q->cap - 1u), k = q->cap - o < n ? q->cap - o : n;
    memset(q->buf + o, 0, k); if (n > k) memset(q->buf, 0, n - k);
}
static inline uint32_t *sa2v_logq_hdr(sa2v_logq *q, uint32_t at) { return (uint32_t *)(void *)(q->buf + (at & (q->cap - 1u))); }

/* producer (any thread): 1 queued, 0 refused (empty or too long: the caller writes it itself), -1 ring full (dropped, counted) */
static inline int sa2v_logq_push(sa2v_logq *q, const char *s, uint32_t n) {
    if (!n || n > SA2V_LOGQ_MAXLINE || sa2v_logq_rec(n) > q->cap) return 0;
    const uint32_t need = sa2v_logq_rec(n);
    uint32_t h = __atomic_load_n(&q->head, __ATOMIC_RELAXED);
    for (;;) {
        const uint32_t t = __atomic_load_n(&q->tail, __ATOMIC_ACQUIRE);   /* the consumer zeroed everything before t */
        if (q->cap - (h - t) < need) {
            __atomic_fetch_add(&q->dropped, 1u, __ATOMIC_RELAXED);
            __atomic_fetch_add(&q->dropped_bytes, n, __ATOMIC_RELAXED);
            return -1;
        }
        if (__atomic_compare_exchange_n(&q->head, &h, h + need, 1, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) break;
    }
    sa2v_logq_cp_in(q, h + 4u, s, n);
    __atomic_store_n(sa2v_logq_hdr(q, h), SA2V_LOGQ_COMMIT | n, __ATOMIC_RELEASE);
    __atomic_fetch_add(&q->pushed, 1u, __ATOMIC_RELAXED);
    return 1;
}

/* the consumer: the next line into d (no NUL added). Returns its length, 0 when empty, -1 when the next record is still
 * being written by its producer, -2 when it does not fit in dcap (nothing consumed). */
static inline int sa2v_logq_pop(sa2v_logq *q, char *d, uint32_t dcap) {
    const uint32_t t = __atomic_load_n(&q->tail, __ATOMIC_RELAXED);
    if (t == __atomic_load_n(&q->head, __ATOMIC_ACQUIRE)) return 0;
    const uint32_t hdr = __atomic_load_n(sa2v_logq_hdr(q, t), __ATOMIC_ACQUIRE);
    if (!(hdr & SA2V_LOGQ_COMMIT)) return -1;
    const uint32_t n = hdr & 0xFFFFu, need = sa2v_logq_rec(n);
    if (n > dcap) return -2;
    sa2v_logq_cp_out(q, t + 4u, d, n);
    __atomic_store_n(sa2v_logq_hdr(q, t), 0u, __ATOMIC_RELAXED);
    sa2v_logq_zero(q, t + 4u, need - 4u);
    __atomic_store_n(&q->tail, t + need, __ATOMIC_RELEASE);
    return (int)n;
}

/* the sink: write n bytes (whole lines) to the log; returns nothing useful (a failed card write loses the batch) */
typedef void (*sa2v_logq_sink)(void *u, const char *p, uint32_t n);
/* one consumer step: every committed line goes into batch (bcap >= SA2V_LOGQ_MAXLINE), the batch goes to the sink
 * whenever the next line does not fit and at the end, and done moves past each batch the sink took.
 * Returns the number of lines written (0: nothing to do, the caller sleeps). *pending = 1 when it stopped at a
 * record its producer has not committed yet. */
static inline uint32_t sa2v_logq_service(sa2v_logq *q, char *batch, uint32_t bcap, sa2v_logq_sink sink, void *u, int *pending) {
    uint32_t n = 0, lines = 0, total = 0;
    if (pending) *pending = 0;
    for (;;) {
        const int k = sa2v_logq_pop(q, batch + n, bcap - n);
        if (k > 0) { n += (uint32_t)k; lines++; continue; }
        if (k == -2 && n) {                  /* the batch is full: write it, then go on */
            sink(u, batch, n);
            __atomic_fetch_add(&q->written, lines, __ATOMIC_RELAXED); __atomic_fetch_add(&q->batches, 1u, __ATOMIC_RELAXED);
            /* tail stopped before the record that did not fit, so done covers exactly the lines the sink took */
            __atomic_store_n(&q->done, __atomic_load_n(&q->tail, __ATOMIC_RELAXED), __ATOMIC_RELEASE);
            total += lines; n = 0; lines = 0;
            continue;
        }
        if (k == -1 && pending) *pending = 1;
        break;                               /* 0 empty, -1 uncommitted (or -2 with an empty batch: bcap too small) */
    }
    if (n) {
        sink(u, batch, n);
        __atomic_fetch_add(&q->written, lines, __ATOMIC_RELAXED); __atomic_fetch_add(&q->batches, 1u, __ATOMIC_RELAXED);
        total += lines;
    }
    __atomic_store_n(&q->done, __atomic_load_n(&q->tail, __ATOMIC_RELAXED), __ATOMIC_RELEASE);
    return total;
}
/* flush helpers: mark = sa2v_logq_mark(q) when the flush starts; flushed once sa2v_logq_flushed(q, mark) */
static inline uint32_t sa2v_logq_mark(sa2v_logq *q) { return __atomic_load_n(&q->head, __ATOMIC_ACQUIRE); }
static inline int sa2v_logq_flushed(sa2v_logq *q, uint32_t mark) { return (int32_t)(__atomic_load_n(&q->done, __ATOMIC_ACQUIRE) - mark) >= 0; }
static inline uint32_t sa2v_logq_pending(sa2v_logq *q) { return __atomic_load_n(&q->head, __ATOMIC_ACQUIRE) - __atomic_load_n(&q->done, __ATOMIC_ACQUIRE); }

/* "<v>" in decimal at d (no NUL); returns the length. For the writer's drop note: no snprintf on the writer thread. */
static inline uint32_t sa2v_logq_u32(char *d, uint32_t v) {
    char t[10]; uint32_t k = 0;
    do { t[k++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    for (uint32_t i = 0; i < k; i++) d[i] = t[k - 1u - i];
    return k;
}
#endif
