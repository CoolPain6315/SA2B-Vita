/* GXM submission thread: a backend wrapper that runs another sa2v_gfx_backend (the GXM backend) on a worker thread.
 *
 * The D3D9 front end (runtime/d3d9) keeps every D3D state semantic on the calling (main guest) thread and calls this
 * wrapper exactly as it would call the GXM backend. Each call becomes one record in a lock-free single-producer /
 * single-consumer byte ring; the worker replays the records in order into the inner backend. A record carries a copy of
 * everything the call needs that the caller may change or free after it returns:
 *   - the state (sa2v_gfx_state) as a DELTA: only the categories set in st->dirty, and inside them only the entries whose
 *     per-entry dirty bit is set (render states, sampler states, textures, streams, constant registers...), plus the dirty
 *     masks themselves. The worker keeps its own full copy of the state and applies the delta, so the inner backend sees
 *     the same bytes (values AND dirty masks) the front end passed. The first state record (and the first after a device
 *     create/reset/destroy) carries the whole state. `verify` re-checks every delta against the real state (diagnostics);
 *   - UP vertex/index data, clear rectangles, resource-update bytes, shader tokens / declarations: copied into the ring;
 *   - the draw / clear / device / resource descriptors by value.
 * Ordering is the synchronisation for almost everything: a resource update, destroy or render-target change is executed by
 * the worker after every earlier draw and before every later one, exactly as the inner backend saw them before.
 * Synchronous points (the caller waits until the worker is idle): device create / reset / destroy, a call whose payload
 * does not fit in half the ring (executed directly on the caller's thread while the worker is idle), the observer hooks
 * (on_call / on_d3dx, only if the inner backend has them; on_d3dx only for D3DXLoadSurfaceFromSurface), and
 * sa2v_gfx_thread_fence (read back the inner backend's stats).
 * Present is asynchronous but bounded: Present N waits until the worker finished Present N - frames_ahead.
 * Packet draws (draw_packet, Phase 2 Stage 2a, 2026-10-28): one record carries the sa2v_pkt_record by value, its delta
 * constant runs and the usual state delta; the worker writes the record's fields into its state copy before the inner call
 * (sa2v_pkt_apply_state), so the copy stays equal to the front end's whether the front end set dirty bits for them or not.
 * Zero-copy updates (resource_update_borrowed, 2026-10-27): the record carries the caller's pointer instead of a copy, so a
 * 1 MB texture level neither needs ring space nor a direct call; the caller keeps the bytes until upload_wait(ticket).
 *
 * Off (gxm_thread=0 in run.cfg): nothing here is used and the front end calls the GXM backend directly, as before.
 * Host: tests/test_gfx_thread.c proves the inner backend receives byte-identical calls with the thread on and off
 * (synthetic streams + a recorded City Escape backend trace), under ASan/UBSan and ThreadSanitizer.
 */
#ifndef SA2V_GFX_THREAD_H
#define SA2V_GFX_THREAD_H
#include "sa2v_d3d9.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t ring_kb;           /* command ring (default 1024 KB; rounded up to a power of two; Vita: its own memblock) */
    int      core;              /* worker pinned to this user core (0..2), -1 = no pinning (default 2) */
    uint32_t stack_kb;          /* worker stack (default 512: shader compiles on first use run on the worker) */
    uint32_t batch;             /* records published before the worker is woken (default 32; Present/fences wake it at once) */
    uint32_t spin;              /* worker: polls of an empty ring before it sleeps (default 2000) */
    uint32_t frames_ahead;      /* Present N waits for the worker to finish Present N - frames_ahead (default 1) */
    int      verify;            /* 1 = check every state delta against the front end's state (keeps a mirror: slow, diagnostics) */
    volatile uint32_t *main_phase;   /* profiler marker of the CALLING thread (e.g. &sa2v_cur_fn), set while it waits; NULL = none */
    int      delta_v2;          /* 1 = compact state deltas (summary + non-zero mask words only; run.cfg gxm_delta=2; default 0 = v1) */
    int      plock;             /* producer lock (run.cfg gxm_plock=, small-wins 2026-10-29; default 0): 0 = an atomic lock per call
                                 * (ldrex/strex + dmb, release store + dmb); 1 = owner fast path: the presenting thread keeps the
                                 * lock across calls (no atomics, no barriers while it is the only producer) and hands it over when
                                 * another thread asks (`want`), at the end of every Present, when it parks (owner_release) and at
                                 * exit; 2 = verify: the atomic lock as 0, plus counts of calls from other threads and a check of
                                 * the thread identity the fast path uses (TPIDRURO) against sceKernelGetThreadId */
} sa2v_gfx_thread_cfg;
void sa2v_gfx_thread_cfg_default(sa2v_gfx_thread_cfg *c);

typedef struct {
    uint32_t records, kicks, worker_sleeps, wraps;        /* records written; wake-ups sent; times the worker slept; ring wraps */
    uint32_t bytes_hi, bytes_lo;                          /* total record bytes (64 bit) */
    uint32_t full_states, deltas, delta_bytes_max;        /* state records: whole state / delta; largest delta */
    uint32_t delta_bytes_avg;                             /* mean delta size (bytes) */
    uint32_t direct_calls;                                /* calls executed on the caller's thread (payload > ring / 2, observers) */
    uint32_t waits_space, waits_fence, waits_present;     /* times the caller waited: ring full / fence / frames_ahead */
    uint32_t wait_us_space, wait_us_fence, wait_us_present;   /* microseconds the caller waited, per kind */
    uint32_t fill_peak;                                   /* most bytes ever queued */
    uint32_t verify_checks, verify_mismatch;              /* verify mode: deltas checked / found wrong (then sent as full state) */
    uint32_t verify_first_word;                           /* word offset in sa2v_gfx_state of the first mismatch (verify mode) */
    uint32_t presents_sent, presents_done;
    uint32_t lent, waits_lent, wait_us_lent;              /* zero-copy texture updates (resource_update_borrowed); upload_wait waits */
    uint32_t packets, packet_rec_avg, packet_rec_max;     /* Stage 2a draw_packet records; mean / largest record bytes (all in) */
    uint32_t packet_incoherent;                           /* verify mode: the front end's state disagreed with its packet (C1) */
    uint32_t packet_bad;                                  /* verify mode: malformed delta runs (forwarded; the inner backend refuses the draw) */
    uint32_t fills;                                       /* draw_up_fill records (deferred vertex jobs; their waits: the VTXJOB line) */
    uint32_t plock_fast, plock_owner_acq, plock_foreign;  /* gxm_plock: owner calls without atomics / owner lock acquisitions /
                                                           * calls from other threads (any mode != 0) */
    uint32_t plock_block_rel;                             /* gxm_plock=1: kept lock given back by the owner at a block (sched hook / park) */
    uint32_t plock_handoffs, plock_id_bad;                /* owner releases because another thread waited; mode 2: calls whose
                                                           * TPIDRURO said "owner" XOR the kernel thread id did (must stay 0) */
} sa2v_gfx_thread_stats;

typedef struct sa2v_gfx_thread sa2v_gfx_thread;   /* opaque; one per process is the expected use */

/* Starts the worker and returns the wrapper backend (by value, like sa2v_gfx_gxm_backend). `inner` is copied. Returns NULL
 * in *out_thread and the inner backend itself when the worker or the ring cannot be created (the caller then runs as before). */
sa2v_gfx_backend sa2v_gfx_thread_backend(const sa2v_gfx_backend *inner, const sa2v_gfx_thread_cfg *cfg, sa2v_gfx_thread **out_thread);
/* Wait until the worker has executed everything queued so far (then the inner backend's stats/status are safe to read). */
void sa2v_gfx_thread_fence(sa2v_gfx_thread *t);
/* Fence the currently active submission thread, if any (safe no-op when gxm_thread=0 or before startup). */
void sa2v_gfx_thread_fence_active(void);
/* Drain queued records, finish GPU draws and release all deferred CDRAM frees on the worker (stage unload). */
void sa2v_gfx_thread_flush_deferred_active(void);
/* Fence, stop the worker, free the ring. The wrapper backend must not be called afterwards. */
void sa2v_gfx_thread_shutdown(sa2v_gfx_thread *t);
/* Process exit: drain, inner device_destroy on the worker (GXM: end scene, sceGxmFinish, display queue finish), stop the
 * worker; every wait bounded by timeout_us; frees nothing, keeps the producer lock. 0 = done, 1 lock busy, 2 not drained,
 * 3 destroy/stop not finished in time, -1 no worker. Nothing may use the wrapper afterwards. */
int  sa2v_gfx_thread_exit(sa2v_gfx_thread *t, uint32_t timeout_us);
const sa2v_gfx_thread_stats *sa2v_gfx_thread_stats_get(const sa2v_gfx_thread *t);
void sa2v_gfx_thread_set_spin(sa2v_gfx_thread *t, uint32_t spin);   /* the worker's idle spin count, live (0 = sleep at once) */
void sa2v_gfx_thread_set_delta_v2(sa2v_gfx_thread *t, int on);   /* live A/B: switch the delta encoding between records (any mix decodes) */
/* gxm_plock (cfg.plock): set the mode from the presenting thread at a frame boundary (live A/B). Returns 0, or -1 when called
 * from another thread than the owner (the thread that presents; captured at the first Present in a mode != 0). */
int  sa2v_gfx_thread_set_plock(sa2v_gfx_thread *t, int mode);
/* Owner fast path: if the caller is the owner and keeps the lock across calls, release it now (call before the owner blocks
 * for a long time outside the backend, e.g. when the guest threads park at exit). Other threads: no effect. */
void sa2v_gfx_thread_owner_release(sa2v_gfx_thread *t);
int  sa2v_gfx_thread_lock_busy(const sa2v_gfx_thread *t);
extern int sa2v_gfx_dfast;                                              /* run.cfg gxm_dfast (default 1): small-pattern delta fast path (default 0) */
uint32_t sa2v_gfx_delta_small(const sa2v_gfx_state *s, uint32_t *out);   /* 0 = not a small pattern; else the bytes delta_enc2 would write */   /* tests: the producer lock is taken */
/* one log line with the stats (no allocation) */
int  sa2v_gfx_thread_stats_line(const sa2v_gfx_thread *t, char *buf, int cap);

/* Job sub-streams + splice (native-mt L1, docs/NATIVE_MT.md s.4). A JOB is a second producer with its OWN sa2v_gfx_state and its own record
 * buffer: any one thread (not the ring's producer) appends plain draws to it with sa2v_gfx_job_draw, exactly the records w_draw writes
 * (R_DRAW / R_DRAW_S + state delta; the first record carries the whole state). The ring's producer places the job in the main stream with
 * sa2v_gfx_thread_splice: one R_SPLICE record. The worker, when it reaches that record, waits until the job is DONE (never the producer),
 * replays the job's records into the inner backend in order, and goes on with the main stream. So the inner backend sees
 *     ... main calls before the splice | the job's draws, each with the job's state | main calls after the splice ...
 * Contracts (the caller's, checked by tests/test_gfx_thread.c test_splice):
 *   C-J1 the job's state is ALL DIRTY at its first draw (the inner backend must re-apply everything: it last saw the main state);
 *   C-J2 the main front end marks ITS state all dirty before its first call after the splice (same reason, other direction); the wrapper
 *        sends the whole main state with that call by itself (need_full), so the worker's copy equals the main state byte for byte;
 *   C-J3 a job that was spliced must reach DONE (sa2v_gfx_job_finish(job, 1)); a job that FAILED (buffer full / finish(job, 0)) replays
 *        nothing and is counted (stats splice_lost): the caller sizes the buffer for the worst case or does not splice an unfinished job;
 *   C-J4 a job is reusable (sa2v_gfx_job_begin) only when sa2v_gfx_job_idle(job): not spliced, or spliced and already replayed.
 * Nothing here runs unless a job is spliced: the default record stream is byte-identical. UP draws: sa2v_gfx_job_draw_up below (C-J5, C-J6). */
enum { SA2V_GFX_JOB_FREE = 0, SA2V_GFX_JOB_BUILD = 1, SA2V_GFX_JOB_DONE = 2, SA2V_GFX_JOB_FAILED = 3 };
typedef struct sa2v_gfx_job {
    uint8_t *buf; uint32_t cap;                  /* record buffer (caller's memory; Vita: a dedicated USER_RW memblock, not the newlib heap) */
    uint32_t used, records, need_full, delta_v2; /* builder-private until DONE */
    uint32_t full_states, delta_bytes;
    /* UP arena (native-mt E, sa2v_gfx_job_up_arena): written by the POSTER before the builder starts, then builder-private until DONE */
    uint8_t *up_dst;                             /* the arena in the backend's GPU-visible UP ring (NULL = no arena: UP data is copied into buf) */
    uint32_t up_off, up_cap, up_used, up_pos0;   /* ring offset of the arena, its bytes, bytes used, its start inside the slice */
    uint32_t up_frame, up_epoch, up_ver;         /* frame (presents_sent) and ring epoch of the grant; 1 = rq_up verify copies */
    uint32_t up_np, up_bp, up_nc, up_bc;         /* this use: UP draws placed / their bytes, UP draws copied into buf / their bytes */
    uint8_t pad0[32];
    volatile uint32_t state;                     /* SA2V_GFX_JOB_*: written by the builder (release), read by the worker / producer (acquire) */
    volatile uint32_t pending;                   /* 1 from the splice until the worker has replayed (or dropped) the job */
    uint8_t pad1[56];
} sa2v_gfx_job;
void sa2v_gfx_job_init(sa2v_gfx_job *j, void *buf, uint32_t cap);
int  sa2v_gfx_job_idle(const sa2v_gfx_job *j);                       /* 1 = may be begun again (C-J4) */
void sa2v_gfx_job_begin(sa2v_gfx_job *j, int delta_v2);              /* state BUILD, empty, first record = whole state. Called by the POSTER (the thread that will splice), before the builder
                                                                       * thread is told about the job: a splice must never see the previous use's DONE */
int  sa2v_gfx_job_draw(sa2v_gfx_job *j, const sa2v_gfx_state *st, const sa2v_gfx_draw *d);   /* 0 = buffer full: the job is FAILED */
void sa2v_gfx_job_finish(sa2v_gfx_job *j, int ok);                   /* DONE (ok) or FAILED; publishes the records */
/* the ring's producer: place the job here (C-J2 applies to the caller). 1 = placed; 0 = REFUSED, nothing recorded: the job holds an UP arena
 * of another frame / ring epoch (C-J5); the caller draws the group inline (the builder may finish or not: the job is simply never replayed) */
int  sa2v_gfx_thread_splice(sa2v_gfx_thread *t, sa2v_gfx_job *j);
/* UP draws in job sub-streams (native-mt E, docs/NATIVE_MT.md s.11). sa2v_gfx_job_draw_up = w_draw_up for a job: the same records the main
 * producer writes, so the worker's replay (exec) is unchanged:
 *   PLACED  the job has an arena (sa2v_gfx_job_up_arena) with room: the builder writes the vertex / index bytes ONCE, straight into the backend's
 *           GPU-visible UP ring, and records R_DRAW_UPO (offsets + max index; rq_up verify mode: plus a cached copy the worker compares);
 *   COPY    no arena / arena full / line strip / bad index sizes: the bytes go into the job's record buffer as R_DRAW_UP (the GXM thread copies
 *           them into the ring at replay, as for a main R_DRAW_UP). Core 0 copies nothing in either case.
 * sa2v_gfx_job_up_arena (the POSTER = the ring's producer, after sa2v_gfx_job_begin, before the builder may run): reserve `bytes` (16-aligned)
 * of the producer's part of the slice of the frame being recorded (the rq_up allocator: same lifetime argument, docs/NATIVE_RQ.md s.3).
 * Granted only when rq_up mode bit 16 (job UP placing) is on for this frame, the backend has a placeable UP ring, <= 8 arenas are open and
 * the slice has room; returns the bytes granted (0 = copy path only).
 *   C-J5 a job with an arena is spliced in the frame (and ring epoch) of its grant, else sa2v_gfx_thread_splice refuses it (its offsets name
 *        that frame's slice). A spliced, DONE job gives the unused tail of its arena back when it is the slice's last allocation.
 *   C-J6 an arena job that is not spliced may still be written by its builder until it leaves BUILD: Present (when the slice comes round
 *        again, ns frames later) and device create / reset / destroy wait until every such job has left BUILD (counted: job_up_n[7]).
 *        So a builder must end (finish / FAILED) within ns - 1 frames or core 0 waits at that Present. */
int  sa2v_gfx_job_draw_up(sa2v_gfx_job *j, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib);   /* 0 = buffer full: FAILED */
uint32_t sa2v_gfx_job_up_arena(sa2v_gfx_thread *t, sa2v_gfx_job *j, uint32_t bytes);
/* native-mt F: 1 = j's arena was granted in the frame being recorded and in the current ring epoch (C-J5's test): data written there may be drawn IN PLACE by a
 * main-stream UP draw whose vertex pointer lies inside it (w_draw_up: a non-indexed UP draw whose bytes already lie in the allocated part of the frame's slice
 * is recorded as R_DRAW_UPO with no copy; rq_up bit 16). Producer thread only. Counters sa2v_gfx_up_inplace_n: 0 draws, 1 bytes, 2 mutant hits. */
int sa2v_gfx_job_up_live(sa2v_gfx_thread *t, const sa2v_gfx_job *j);
/* neon16: reserve 16-aligned GPU-visible UP ring bytes for direct in-place producer writes (rq_up bit 16); caller calls up_dsb before draw_up */
uint8_t *sa2v_gfx_thread_up_alloc_inplace(sa2v_gfx_thread *t, uint32_t bytes);
uint8_t *sa2v_gfx_thread_v2_up_alloc(sa2v_gfx_thread *t, uint32_t bytes, uint32_t *off);   /* ce60-mbake: ring room for PLACED v2 items (sa2v_v2_iext) */
void sa2v_gfx_thread_up_dsb(void);
/* neon20: fused single-record R_DRAW_UPO / R_DRAW_S_MTX with embedded dl_obj matrix (ONE lock/record instead of R_DRAW_INST + R_DRAW) */
int sa2v_gfx_thread_draw_up_fill_mtx(sa2v_gfx_thread *t, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, uint32_t vb, const void *ix, uint32_t ib, const sa2v_gfx_fill *f, const sa2v_gfx_inst *mtx);
int sa2v_gfx_thread_draw_up_mtx(sa2v_gfx_thread *t, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib, const sa2v_gfx_inst *mtx);
/* Wave 10: single-record multi-bucket particle batch (MTPTCL4 placed UP ring runs differing only in tex[0]) */
typedef struct { uint32_t tex0, nv, stride; const void *alias; } sa2v_gfx_ptcl_item;
int sa2v_gfx_thread_ptcl_batch(sa2v_gfx_thread *t, const sa2v_gfx_state *st, const sa2v_gfx_ptcl_item *it, uint32_t n);
/* Wave 14: Core 0 -> Core 2 butterfly vertex transform + degenerate strip stitch directly into UP ring slice */
typedef struct { const uint8_t *tv; const uint16_t *ti; uint32_t nexp; float sm[12]; } sa2v_gfx_bfly_inst;
int sa2v_gfx_thread_draw_bfly_mtx(sa2v_gfx_thread *t, const sa2v_gfx_state *st, const sa2v_gfx_draw *d,
                                  const sa2v_gfx_bfly_inst *insts, uint32_t n_inst, const sa2v_gfx_inst *mtx);
int sa2v_gfx_thread_draw_s_mtx(sa2v_gfx_thread *t, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const sa2v_gfx_inst *mtx);
extern uint32_t sa2v_gfx_up_inplace_n[4];
extern uint32_t sa2v_gfx_job_up_n[8];   /* 0 arenas granted, 1 refused, 2 job UP draws placed, 3 their bytes, 4 job UP draws copied, 5 their bytes,
                                         * 6 splices refused (C-J5), 7 Present / device waits for a builder still writing an arena (C-J6) */
/* D2 (docs/NATIVE_S2.md s.15): instance items (sa2v_gfx_inst, sa2v_d3d9.h) in the main ring. sa2v_gfx_inst_mtx = the dl_obj matrix function (sa2v_dlobj.c installs it;
 * NULL = items refused); sa2v_gfx_inst_expand = what the worker does with an item (exported for tests). Counters (worker): 0 items drawn, 1 with a matrix,
 * 2 fallback-matrix updates, 3 verify items, 4 verify equal, 5 verify different, 6 OR of the differing kinds, 7 verify items no draw record followed. */
extern uint32_t sa2v_gfx_inst_n[8]; extern int sa2v_gfx_inst_mut;
extern void (*sa2v_gfx_inst_mtx)(const uint32_t *m, int p24, const uint32_t *fb, uint32_t *t1, uint32_t *t2);
void sa2v_gfx_inst_expand(sa2v_gfx_state *s, const sa2v_gfx_inst *it, const uint32_t *fb, sa2v_gfx_draw *g);
extern uint32_t sa2v_gfx_splice_n[8];   /* 0 splices recorded, 1 replayed, 2 lost (FAILED), 3 worker waited for a job, 4 wait us, 5 job records replayed, 6 job bytes */
extern int sa2v_gfx_splice_mut;         /* TEST ONLY: 1 = the splice record is dropped, 2 = no whole-state resync after it, 3 = the worker does not wait for DONE,
                                         * 4 = no C-J5 frame check at the splice, 5 = an arena is not reserved (the producer's next allocations overlap it) */
/* The worker's profiler marker: 0xFD0030 = idle/sleeping, 0xFD0031 = applying a state record; the GXM backend's own phases
 * (0xFD0001..) land here too once sa2v_gxm_phase_sink(&sa2v_gfx_thread_fn) is called. */
extern volatile uint32_t sa2v_gfx_thread_fn;

/* State delta codec (exposed for the tests). enc: writes the record for `st` into out (cap >= SA2V_GFX_DELTA_MAX), full = 1
 * forces the whole state; returns the bytes written. apply: updates `ws` (the worker's copy) from a record; returns bytes read. */
#define SA2V_GFX_DELTA_MAX ((uint32_t)sizeof(sa2v_gfx_state) + 1024u)
uint32_t sa2v_gfx_delta_enc(const sa2v_gfx_state *st, int full, uint32_t *out);
/* enc2: the compact form (cfg.delta_v2); apply reads both forms */
uint32_t sa2v_gfx_delta_enc2(const sa2v_gfx_state *st, int full, uint32_t *out);
uint32_t sa2v_gfx_delta_apply(sa2v_gfx_state *ws, const uint32_t *in);
/* Wave 14: register front-end state so put_state clears dirty masks in the same pass as delta_enc2 */
typedef void (*sa2v_gfx_acc_fn)(const sa2v_gfx_state *st);
void sa2v_gfx_thread_set_clear_state(sa2v_gfx_thread *t, sa2v_gfx_state *st, sa2v_gfx_acc_fn acc_fn);

#ifdef __cplusplus
}
#endif
#endif
