/* sa2v_hangrep.c: diagnostic hang reporter, see sa2v_hangrep.h (freeze helper 2026-10-28).
 * Why it is built this way (work/audio-freeze/RESULT.md): in the attract-demo freeze of 2026-10-28 13:16 every log
 * writer stopped at once, the watchdog (priority 64) included, and FTP on the Vita stopped answering until the game was
 * killed. A thread that only logs through lg() cannot report that state: lg() takes sa2v_fmt_lock and the file system.
 * This reporter therefore
 *   - runs at priority 64 (the highest user priority; the guest threads run at 160, the mixer at 96), on any user core,
 *     so a spinning guest thread cannot starve it (equal priorities are not time-sliced on the Vita: LESSONS_LEARNED);
 *   - reads everything lock-free (plain loads of counters, kernel thread info calls, no malloc, no stdio, no runtime
 *     lock), formatting with its own integer formatter into static buffers;
 *   - hands finished blocks to a writer thread (priority 65) and never does file I/O itself, so a stalled file system
 *     shows up as "writer busy N ms" in the next block instead of silencing the reporter;
 *   - (revision 2) does nothing but a blocking 100 ms sleep and one counter read per period until it is armed (frames >=
 *     hang_arm_frames) and while frames move. */
#include "sa2v_hangrep.h"
#include <string.h>

/* ---------------------------------------------------------------------- formatter */
void sa2v_hr_s(sa2v_hr_buf *b, const char *s) {
    if (!b->cap) return;
    while (*s && b->n + 1 < b->cap) b->p[b->n++] = *s++;
    b->p[b->n] = 0;
}
void sa2v_hr_u(sa2v_hr_buf *b, uint64_t v) {
    char t[24]; int i = 0;
    do { t[i++] = (char)('0' + v % 10u); v /= 10u; } while (v && i < 23);
    char r[24]; int k = 0; while (i) r[k++] = t[--i]; r[k] = 0;
    sa2v_hr_s(b, r);
}
void sa2v_hr_x(sa2v_hr_buf *b, uint32_t v) {
    static const char hx[] = "0123456789abcdef";
    char r[12]; int k = 0; r[k++] = '0'; r[k++] = 'x';
    int started = 0;
    for (int i = 28; i >= 0; i -= 4) { const unsigned d = (v >> i) & 15u; if (d || started || i == 0) { r[k++] = hx[d]; started = 1; } }
    r[k] = 0; sa2v_hr_s(b, r);
}
void sa2v_hr_kv(sa2v_hr_buf *b, const char *k, uint64_t v) { sa2v_hr_s(b, " "); sa2v_hr_s(b, k); sa2v_hr_s(b, "="); sa2v_hr_u(b, v); }
void sa2v_hr_kx(sa2v_hr_buf *b, const char *k, uint32_t v) { sa2v_hr_s(b, " "); sa2v_hr_s(b, k); sa2v_hr_s(b, "="); sa2v_hr_x(b, v); }

/* ---------------------------------------------------------------------- detector */
int sa2v_hr_step(sa2v_hr_det *d, uint64_t now, uint32_t frames) {
    if (!d->inited) { d->inited = 1; d->last_frames = frames; d->last_change_us = now; return 0; }
    if (frames != d->last_frames) {
        d->last_frames = frames; d->last_change_us = now;
        if (d->hung) { d->hung = 0; return 3; }
        return 0;
    }
    if (!d->hung) {
        if (now - d->last_change_us >= (uint64_t)d->threshold_ms * 1000u) {
            d->hung = 1; d->hang_since_us = d->last_change_us; d->reports = 1; d->next_report_us = now + 2000000u;
            return 1;
        }
        return 0;
    }
    if (now >= d->next_report_us) {
        d->reports++;
        d->next_report_us = now + (d->reports < 6 ? 2000000u : 10000000u);
        return 2;
    }
    return 0;
}

/* ---------------------------------------------------------------------- watchdog-beat gate */
uint32_t sa2v_hr_gate_frames(sa2v_hr_gate *g, uint64_t now, uint32_t frames, uint32_t beat, unsigned stale_ms) {
    if (!g->inited || beat != g->last_beat) {
        g->inited = 1; g->last_beat = beat; g->last_us = now; g->stalled = 0; g->frozen_frames = frames;
        return frames;
    }
    if (now - g->last_us >= (uint64_t)stale_ms * 1000u) { g->stalled = 1; return g->frozen_frames; }
    g->frozen_frames = frames;
    return frames;
}

/* ---------------------------------------------------------------------- one period */
void sa2v_hr_period(sa2v_hr_loop *L) {
    const uint64_t t0 = L->now(L->u);
    const uint32_t f = L->frames(L->u);
    if (!L->armed) {
        if (f < L->arm_frames) goto done;
        L->armed = 1;                                   /* the detector starts from this frame count */
    }
    {
        const int k = sa2v_hr_step(&L->det, t0, f);
        if (k) { L->report(L->u, k, t0); L->reports_made++; }
    }
done:
    {
        const uint64_t w = L->now(L->u) - t0;
        L->periods++; L->total_work_us += w; if (w > L->max_work_us) L->max_work_us = w;
    }
}

#if defined(__vita__)
/* ---------------------------------------------------------------------- the Vita reporter */
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/cpu.h>
#include <psp2/io/fcntl.h>
#include "sa2v_rt.h"
#include "sa2v_sched.h"
#include "sa2v_aud2.h"
#include "offsets_vita.h"

extern volatile uint32_t sa2v_cur_fn __attribute__((weak));
extern volatile uint32_t sa2v_cur_fn_own __attribute__((weak));
extern volatile uint8_t sa2v_own_guest[] __attribute__((weak));
void *sa2v_glue_thread_state(unsigned thread) __attribute__((weak));   /* tools/x87sem/glue/sa2v_glue.c */
int sa2v_plat_thread_ids(int *ids, const char **names, int max);         /* sa2v_plat_vita.c registry */
void sa2v_aud2_diag(sa2v_aud2_diag_t *out) __attribute__((weak));
void sa2v_aud2_stats_get(sa2v_aud2_stats *out) __attribute__((weak));
int sa2v_audio_vita_thread(void) __attribute__((weak));                  /* the sceAudioOut mixer thread (started late) */
/* main.c log_async=1 (work/log-async/RESULT.md): the log queue's state for the header, and the writer's priority boost
 * while frames are stopped (its last lines before the hang must not wait behind spinning threads) */
int sa2v_logq_diag(uint32_t *pending, uint32_t *dropped, uint32_t *busy_ms) __attribute__((weak));   /* 0 = off */
int sa2v_logq_hang(int hung) __attribute__((weak));

static sa2v_hangrep_cfg H;
static sa2v_hr_loop L;
static sa2v_hr_gate G;   /* the watchdog beats every 500 ms: 1500 ms without a beat = it is stuck */
#define MAXT 40
static struct { int uid; const char *name; } X[16]; static int nx;
void sa2v_hangrep_add_thread(int uid, const char *name) { if (nx < 16 && uid > 0) { X[nx].uid = uid; X[nx].name = name; nx++; } }

/* writer: 4 blocks of 8 KB, single producer (the reporter) / single consumer (this thread): ux0 hang.txt then log.txt */
#define NB 4
#define BB 8192
static char wb[NB][BB]; static unsigned wlen[NB];
static uint32_t w_head, w_tail, w_done, w_drops;
static uint64_t w_busy_since;                       /* 0 = idle (writer writes, reporter reads) */
static SceUID w_sem, w_thid, r_thid;
static int wr_thread(SceSize a, void *p) {
    (void)a; (void)p;
    static const char *const path[2] = { "ux0:data/sa2v/hang.txt", "ux0:data/sa2v/log.txt" };
    for (;;) {
        sceKernelWaitSema(w_sem, 1, NULL);
        while (__atomic_load_n(&w_tail, __ATOMIC_RELAXED) != __atomic_load_n(&w_head, __ATOMIC_ACQUIRE)) {
            const uint32_t t = w_tail % NB;
            __atomic_store_n(&w_busy_since, sceKernelGetProcessTimeWide() | 1u, __ATOMIC_RELAXED);
            for (int k = 0; k < 2; k++) {
                SceUID fd = sceIoOpen(path[k], SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
                if (fd >= 0) { sceIoWrite(fd, wb[t], wlen[t]); sceIoClose(fd); }
            }
            __atomic_store_n(&w_busy_since, 0, __ATOMIC_RELAXED);
            __atomic_store_n(&w_tail, w_tail + 1u, __ATOMIC_RELEASE);
            __atomic_store_n(&w_done, w_done + 1u, __ATOMIC_RELAXED);
        }
    }
    return 0;
}
static int blk_begin(sa2v_hr_buf *b) {               /* 0 when every block is still queued (the block is dropped) */
    if (w_head - __atomic_load_n(&w_tail, __ATOMIC_ACQUIRE) >= NB) { w_drops++; return 0; }
    b->p = wb[w_head % NB]; b->n = 0; b->cap = BB; b->p[0] = 0;
    return 1;
}
static void blk_end(sa2v_hr_buf *b) {
    wlen[w_head % NB] = b->n;
    __atomic_store_n(&w_head, w_head + 1u, __ATOMIC_RELEASE);
    sceKernelSignalSema(w_sem, 1);
}
static void line_start(sa2v_hr_buf *b, uint64_t now) {
    sa2v_hr_s(b, "["); sa2v_hr_u(b, now / 1000000u); sa2v_hr_s(b, ".");
    { const unsigned ms = (unsigned)(now / 1000u % 1000u); if (ms < 100) sa2v_hr_s(b, "0"); if (ms < 10) sa2v_hr_s(b, "0"); sa2v_hr_u(b, ms); }
    sa2v_hr_s(b, "] HANG ");
}

/* one sample per block: counters, and (hang_kinfo) each thread's kernel info, read ONCE */
typedef struct {
    uint64_t t; uint32_t calls, phase, cur_fn, cur_fn_own; int n;
    int uid[MAXT]; const char *name[MAXT]; SceKernelThreadInfo ti[MAXT]; int ok[MAXT];
} sample_t;
static sample_t SA[2]; static int sa_cur;             /* SA[sa_cur] = the latest, the other the previous block's */
static int sa_have_prev;
static void sample(sample_t *s) {
    s->t = sceKernelGetProcessTimeWide();
    s->calls = H.rt ? H.rt->calls : 0;
    s->phase = sa2v_aud2_phase;
    s->cur_fn = &sa2v_cur_fn ? sa2v_cur_fn : 0; s->cur_fn_own = &sa2v_cur_fn_own ? sa2v_cur_fn_own : 0;
    s->n = 0;
    if (!H.kinfo) return;
    int ids[MAXT]; const char *nm[MAXT];
    int n = sa2v_plat_thread_ids(ids, nm, MAXT - 17);
    for (int i = 0; i < nx && n < MAXT - 1; i++) { ids[n] = X[i].uid; nm[n] = X[i].name; n++; }
    if (sa2v_audio_vita_thread && sa2v_audio_vita_thread() > 0) { ids[n] = sa2v_audio_vita_thread(); nm[n] = "sa2v_audio"; n++; }
    s->n = n;
    for (int i = 0; i < n; i++) {
        s->uid[i] = ids[i]; s->name[i] = nm[i];
        memset(&s->ti[i], 0, sizeof s->ti[i]); s->ti[i].size = sizeof s->ti[i];
        s->ok[i] = sceKernelGetThreadInfo(ids[i], &s->ti[i]) >= 0;
    }
}
static const SceKernelThreadInfo *ti_of(const sample_t *s, int uid) {
    for (int i = 0; i < s->n; i++) if (s->uid[i] == uid && s->ok[i]) return &s->ti[i];
    return 0;
}

static void report(void *u, int kind, uint64_t now) {
    (void)u;
    sa2v_hr_buf B;
    if (sa2v_logq_hang && kind != 2) sa2v_logq_hang(kind == 1);   /* -1 when log_async is off: nothing changes */
    if (kind == 3) {
        if (!blk_begin(&B)) return;
        line_start(&B, now); sa2v_hr_s(&B, "END frames move again"); sa2v_hr_kv(&B, "frames", L.det.last_frames);
        sa2v_hr_kv(&B, "reports", L.det.reports); sa2v_hr_kv(&B, "max_work_us", L.max_work_us); sa2v_hr_s(&B, "\n");
        blk_end(&B); sa_have_prev = 0;
        return;
    }
    sa_cur ^= 1;
    sample_t *b = &SA[sa_cur]; const sample_t *a = sa_have_prev ? &SA[sa_cur ^ 1] : 0;
    sample(b);
    if (!blk_begin(&B)) { sa_have_prev = 1; return; }
    const uint64_t dt = a && b->t > a->t ? b->t - a->t : 0;
    /* 1: header */
    line_start(&B, now);
    sa2v_hr_s(&B, kind == 1 ? "START" : "AGAIN"); sa2v_hr_kv(&B, "n", L.det.reports);
    sa2v_hr_kv(&B, "frozen_ms", (now - L.det.hang_since_us) / 1000u); sa2v_hr_kv(&B, "frames", L.det.last_frames);
    if (H.rt) { sa2v_hr_kv(&B, "calls", H.rt->calls); if (a) sa2v_hr_kv(&B, "dcalls", b->calls - a->calls);
                sa2v_hr_kv(&B, "slot", H.rt->cur_slot); sa2v_hr_kx(&B, "caller", H.rt->cur_caller); sa2v_hr_kv(&B, "rt_cur", H.rt->cur); }
    sa2v_hr_kx(&B, "cur_fn", b->cur_fn); if (a) sa2v_hr_kx(&B, "cur_fn_prev", a->cur_fn);
    sa2v_hr_kx(&B, "own_fn", b->cur_fn_own);
    if (H.beat) { sa2v_hr_kv(&B, "beat", *H.beat); sa2v_hr_kv(&B, "beat_stale", G.stalled); sa2v_hr_kv(&B, "frames_now", *H.frames); }
    if (&sa2v_own_guest) { uint32_t m = 0; for (unsigned i = 0; i < 16; i++) if (sa2v_own_guest[i]) m |= 1u << i; sa2v_hr_kx(&B, "own_guest", m); }
    { const uint64_t bs = __atomic_load_n(&w_busy_since, __ATOMIC_RELAXED);
      sa2v_hr_kv(&B, "writer_done", w_done); sa2v_hr_kv(&B, "writer_busy_ms", bs ? (now - bs) / 1000u : 0); sa2v_hr_kv(&B, "drops", w_drops); }
    if (sa2v_logq_diag) { uint32_t qp = 0, qd = 0, qb = 0; if (sa2v_logq_diag(&qp, &qd, &qb)) {   /* log_async: bytes not yet on the card */
        sa2v_hr_kv(&B, "logq_pending", qp); sa2v_hr_kv(&B, "logq_drops", qd); sa2v_hr_kv(&B, "logq_busy_ms", qb); } }
    sa2v_hr_kv(&B, "sample_ms", dt / 1000u); sa2v_hr_kv(&B, "max_work_us", L.max_work_us); sa2v_hr_kv(&B, "periods", L.periods);
    sa2v_hr_s(&B, "\n");
    /* 2: aud2 channel and the audio loop */
    line_start(&B, now); sa2v_hr_s(&B, "aud2");
    if (sa2v_aud2_diag) {
        sa2v_aud2_diag_t g; sa2v_aud2_diag(&g);
        sa2v_hr_kv(&B, "posted_seq", g.head); sa2v_hr_kv(&B, "done_seq", g.tail); sa2v_hr_kv(&B, "pending", g.head - g.tail);
        sa2v_hr_kv(&B, "active", g.active); sa2v_hr_kv(&B, "waiting", g.waiting); sa2v_hr_kv(&B, "ndefer", g.ndefer);
        sa2v_hr_kv(&B, "main_wait", g.main_wait); sa2v_hr_kx(&B, "wait_fn", g.wait_fn); sa2v_hr_kv(&B, "wait_kind", g.wait_kind);
        sa2v_hr_kv(&B, "wait_seq", g.wait_seq); sa2v_hr_kv(&B, "waits", g.wait_n);
    }
    sa2v_hr_kv(&B, "phase", b->phase >> 24);
    if (a) { sa2v_hr_kv(&B, "phase_prev", a->phase >> 24); sa2v_hr_kv(&B, "dsteps", (b->phase - a->phase) & 0xFFFFFFu); }
    if (sa2v_aud2_stats_get) {
        sa2v_aud2_stats t; sa2v_aud2_stats_get(&t);
        sa2v_hr_kv(&B, "executed", t.executed); sa2v_hr_kv(&B, "drains", t.drains); sa2v_hr_kv(&B, "publishes", t.publishes);
        sa2v_hr_kv(&B, "waited", t.waited); sa2v_hr_kv(&B, "timeouts", t.wait_timeouts); sa2v_hr_kv(&B, "full_stalls", t.full_stalls);
        sa2v_hr_kx(&B, "last_timeout_fn", t.last_timeout_fn);
    }
    sa2v_hr_s(&B, "\n");
    /* 3: scheduler slots (racy reads: diagnostics) */
    if (H.sched) {
        const sa2v_sched *s = H.sched;
        line_start(&B, now); sa2v_hr_s(&B, "sched"); sa2v_hr_kv(&B, "holder", (uint32_t)(s->holder + 1)); sa2v_hr_s(&B, " (0 = none)\n");
        for (unsigned i = 0; i < SA2V_MAX_THREADS; i++) {
            const sa2v_sthread *t = &s->t[i];
            if (t->state == SA2V_TS_FREE) continue;
            line_start(&B, now); sa2v_hr_s(&B, "slot"); sa2v_hr_kv(&B, "i", i); sa2v_hr_kv(&B, "st", t->state); sa2v_hr_kv(&B, "own", t->own);
            sa2v_hr_kv(&B, "wkind", (uint32_t)t->wkind); sa2v_hr_kx(&B, "wkey", t->wkey); sa2v_hr_kv(&B, "dl", t->has_deadline);
            sa2v_hr_kv(&B, "want_back", (uint32_t)t->want_back); sa2v_hr_kv(&B, "rl", (uint32_t)t->rl_depth); sa2v_hr_kv(&B, "runs", t->runs);
            sa2v_hr_kx(&B, "start", t->start);
            if (sa2v_glue_thread_state && H.rt) {
                const uint8_t *st = (const uint8_t *)sa2v_glue_thread_state(i);
                if (st) {
                    uint32_t esp; memcpy(&esp, st + VITA_ESP, 4); sa2v_hr_kx(&B, "esp", esp);
                    if (esp >= H.rt->lo && esp + 32u <= H.rt->hi && esp + 32u > esp) {
                        sa2v_hr_s(&B, " stk=");
                        for (int k = 0; k < 8; k++) { uint32_t v; memcpy(&v, H.rt->mem + esp + 4u * k, 4); sa2v_hr_x(&B, v); sa2v_hr_s(&B, k < 7 ? "," : ""); }
                    }
                }
            }
            sa2v_hr_s(&B, "\n");
        }
    }
    /* 4: kernel view of every known thread (hang_kinfo): status 1 run 2 ready 8 wait 16 dormant; cpu_pct = runClocks
     * delta over the block-to-block interval (units assumed us: UNVERIFIED) */
    for (int i = 0; i < b->n; i++) {
        if (!b->ok[i]) continue;
        const SceKernelThreadInfo *ti = &b->ti[i], *t0 = a ? ti_of(a, b->uid[i]) : 0;
        const uint64_t pct = t0 && dt && ti->runClocks >= t0->runClocks ? (ti->runClocks - t0->runClocks) * 100u / dt : 0;
        line_start(&B, now); sa2v_hr_s(&B, "thr "); sa2v_hr_s(&B, b->name[i] ? b->name[i] : "?"); sa2v_hr_s(&B, "/"); sa2v_hr_s(&B, ti->name);
        sa2v_hr_kx(&B, "uid", (uint32_t)b->uid[i]);
        sa2v_hr_kv(&B, "st", ti->status); sa2v_hr_kv(&B, "prio", (uint32_t)ti->currentPriority); sa2v_hr_kx(&B, "mask", (uint32_t)ti->currentCpuAffinityMask);
        sa2v_hr_kv(&B, "cpu_now", (uint32_t)ti->currentCpuId); sa2v_hr_kv(&B, "cpu_last", (uint32_t)ti->lastExecutedCpuId);
        sa2v_hr_kx(&B, "wtype", ti->waitType); sa2v_hr_kx(&B, "wid", (uint32_t)ti->waitId);
        if (t0) sa2v_hr_kv(&B, "cpu_pct", pct);
        sa2v_hr_kv(&B, "preempt", ti->threadPreemptCount); sa2v_hr_kv(&B, "release", ti->threadReleaseCount);
        sa2v_hr_s(&B, "\n");
        if (H.unstick && kind == 2 && t0 && pct >= 80u && b->uid[i] != r_thid && b->uid[i] != w_thid && ti->currentPriority < 191) {
            const uint64_t bs = __atomic_load_n(&w_busy_since, __ATOMIC_RELAXED);
            if (bs && now - bs > 1500000u) {
                const int r = sceKernelChangeThreadPriority(b->uid[i], 191);
                line_start(&B, now); sa2v_hr_s(&B, "UNSTICK "); sa2v_hr_s(&B, ti->name); sa2v_hr_kv(&B, "prio_was", (uint32_t)ti->currentPriority);
                sa2v_hr_s(&B, " -> 191"); sa2v_hr_kx(&B, "ret", (uint32_t)r); sa2v_hr_s(&B, "\n");
            }
        }
    }
    blk_end(&B);
    sa_have_prev = 1;
}
static uint64_t v_now(void *u) { (void)u; return sceKernelGetProcessTimeWide(); }
static uint32_t v_frames(void *u) { (void)u; const uint32_t f = *H.frames; return H.beat ? sa2v_hr_gate_frames(&G, sceKernelGetProcessTimeWide(), f, *H.beat, 1500u) : f; }
static int hr_thread(SceSize a, void *p) {
    (void)a; (void)p;
    for (;;) {
        sceKernelDelayThread(100000);                   /* blocking: the only thing it does between checks */
        sa2v_hr_period(&L);
    }
    return 0;
}
int sa2v_hangrep_start(const sa2v_hangrep_cfg *c) {
    if (!c || !c->threshold_ms || !c->frames) return -1;
    H = *c;
    memset(&L, 0, sizeof L); L.det.threshold_ms = c->threshold_ms; L.arm_frames = c->arm_frames;
    L.now = v_now; L.frames = v_frames; L.report = report;
    w_sem = sceKernelCreateSema("sa2v_hangwr", 0, 0, 0x7FFFFFFF, NULL);
    if (w_sem < 0) return -1;
    w_thid = sceKernelCreateThread("sa2v_hangwr", wr_thread, 65, 0x4000, 0, 0x60000, NULL);   /* both: cores 1-2 (core-0 audit Q1) */
    r_thid = sceKernelCreateThread("sa2v_hangrep", hr_thread, 64, 0x8000, 0, 0x60000, NULL);
    if (w_thid < 0 || r_thid < 0) return -1;
    sa2v_hangrep_add_thread(w_thid, "sa2v_hangwr"); sa2v_hangrep_add_thread(r_thid, "sa2v_hangrep");
    sceKernelStartThread(w_thid, 0, NULL); sceKernelStartThread(r_thid, 0, NULL);
    if (c->log) c->log("HANGREP armed after hang_arm_frames presented frames: HANG blocks to ux0:data/sa2v/hang.txt + log.txt when frames stop");
    return 0;
}
#else
/* host builds: nothing to watch (the portable parts above are what runtime/tests/test_hangrep.c checks) */
int sa2v_hangrep_start(const sa2v_hangrep_cfg *c) { (void)c; return -1; }
void sa2v_hangrep_add_thread(int uid, const char *name) { (void)uid; (void)name; }
#endif
