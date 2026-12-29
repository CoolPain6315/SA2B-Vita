/* sa2v_hangrep.h: diagnostic hang reporter (run.cfg hang_report=MS, default 0 = off; freeze helper 2026-10-28,
 * work/audio-freeze/RESULT.md). A high-priority thread that watches the presented-frame counter; when it has not moved
 * for MS milliseconds it writes HANG lines (what main runs, the aud2 channel and the audio loop's phase, every scheduler
 * slot with its guest stack top, every known kernel thread with status / priority / core / wait / CPU share, and what
 * each CPU runs right now) to ux0:data/sa2v/hang.txt and log.txt through its own writer thread. It never takes the log's
 * format lock, the malloc lock or any runtime lock, and formats with its own integer formatter, so it still runs when
 * the guest threads spin or hold locks. If the writer itself blocks (file system stalled) the reporter keeps sampling
 * and says so in the next block (written once I/O returns).
 * hang_unstick=1 (default 0, a deliberate intervention for the starvation hypothesis): when the writer has been blocked
 * > 1.5 s during a hang, each of our threads that used >= 80 % of a core over the last sample gets priority 191 (the
 * lowest); the following blocks show whether I/O then completes.
 * Revision 2 (2026-10-28 evening, after the lead's Vita bisect: hang_report=2000 froze the boot at frame 2 on both
 * audio paths): it arms only after hang_arm_frames presented frames, between checks it only sleeps (100 ms blocking
 * delay, one counter read), no longer writes to ur0 nor calls sceKernelGetThreadRunStatus, reads each thread's kernel
 * info once per block (hang_kinfo=0 drops it) and prints its own per-period work time. */
#ifndef SA2V_HANGREP_H
#define SA2V_HANGREP_H
#include <stdint.h>

/* ---------------------------------------------------------------------- portable parts (host-tested) */
typedef struct { char *p; unsigned n, cap; } sa2v_hr_buf;     /* bounded text buffer, always NUL-terminated */
void sa2v_hr_s(sa2v_hr_buf *b, const char *s);
void sa2v_hr_u(sa2v_hr_buf *b, uint64_t v);                    /* decimal */
void sa2v_hr_x(sa2v_hr_buf *b, uint32_t v);                    /* 0x + hex */
void sa2v_hr_kv(sa2v_hr_buf *b, const char *k, uint64_t v);    /* " k=v" */
void sa2v_hr_kx(sa2v_hr_buf *b, const char *k, uint32_t v);    /* " k=0x.." */

/* the detector: feed it the frame counter every poll. Returns 0 (running), 1 (a hang starts: report now), 2 (still hung,
 * a periodic report is due), 3 (the hang ended: frames move again). Reports: at the start, then every 2 s up to the
 * 6th, then every 10 s. */
typedef struct {
    uint64_t last_change_us, hang_since_us, next_report_us;
    uint32_t last_frames, reports, hung, inited, threshold_ms;
} sa2v_hr_det;
int sa2v_hr_step(sa2v_hr_det *d, uint64_t now_us, uint32_t frames);

/* one reporter period (portable; the Vita thread calls it after each blocking 100 ms sleep, the host test with fakes).
 * Nothing happens until the frame counter reaches arm_frames (boot has natural multi-second stalls: shader setup at
 * frame 2, LoadLibrary at frame 10, VERIFIED in attract-aud2-3/log.txt); then it feeds the detector and calls report()
 * on a START / AGAIN / END. The work of every period (the frame read, the detector, the report) is timed with now():
 * max_work_us / total_work_us / periods let the caller and the tests bound the reporter's own cost. */
typedef struct {
    sa2v_hr_det det;
    uint32_t arm_frames, armed, periods, reports_made;
    uint64_t max_work_us, total_work_us;
    uint64_t (*now)(void *u);
    uint32_t (*frames)(void *u);
    void (*report)(void *u, int kind, uint64_t now);   /* kind 1 START, 2 AGAIN, 3 END */
    void *u;
} sa2v_hr_loop;
void sa2v_hr_period(sa2v_hr_loop *L);

/* watchdog-beat gate (2026-11-13, Iron Gate freeze: the log, beat.txt and the watchdog all stopped while the frame counter
 * may still have moved, so no HANG block was written). Feed it the frame counter and the watchdog's beat counter; while
 * the beat is fresh it returns the frames unchanged; once the beat has not moved for stale_ms it returns the frame value
 * frozen at that moment, so the frame detector reports a hang (a stuck watchdog = a held lock / stalled call) even when
 * frames keep moving. stalled says which case it is (printed as beat_stale= in the header). */
typedef struct { uint64_t last_us; uint32_t last_beat, frozen_frames, inited, stalled; } sa2v_hr_gate;
uint32_t sa2v_hr_gate_frames(sa2v_hr_gate *g, uint64_t now_us, uint32_t frames, uint32_t beat, unsigned stale_ms);

/* ---------------------------------------------------------------------- the Vita reporter */
struct sa2v_rt; struct sa2v_sched;
typedef struct {
    unsigned threshold_ms;             /* run.cfg hang_report= */
    int unstick;                       /* run.cfg hang_unstick= */
    const volatile uint32_t *frames;   /* presented frames (main.c g_d3.frames) */
    struct sa2v_rt *rt;                /* import counters, current slot / caller, guest memory */
    struct sa2v_sched *sched;          /* scheduler slots (own-core mode) */
    void (*log)(const char *line);     /* main.c lg wrapper: ONLY used at start (never during a hang) */
    unsigned arm_frames;               /* run.cfg hang_arm_frames= (default 600: past the boot's stalls) */
    int kinfo;                         /* run.cfg hang_kinfo= (default 1): per-thread kernel info in the blocks */
    const volatile uint32_t *beat;     /* main.c watchdog beat counter (NULL = frames only); see sa2v_hr_gate */
} sa2v_hangrep_cfg;
int  sa2v_hangrep_start(const sa2v_hangrep_cfg *c);           /* 0 = running */
void sa2v_hangrep_add_thread(int uid, const char *name);       /* threads not created by sa2v_plat_thread_create */
#endif
