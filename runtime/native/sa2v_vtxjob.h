/* sa2v_vtxjob.h: deferred CPU vertex jobs for the native chunk-model draw 0x42D500 (vtx-jobs helper, 2026-10-28;
 * run.cfg vtx_jobs=1, default 0 = off). docs/ROADMAP.md research input "deferred CPU vertex jobs"; work/vtx-jobs/RESULT.md.
 *
 * What moves off the main thread (VERIFIED by reading sa2v_native_ninja2.c / sa2v_native_ninja.c / sa2v_chunkpkt.c):
 *   - the vertex transforms of the chunk vertex list (0x42D190 -> 0x42E440 type 29h, 0x42ED60 type 2Ch, xform mode):
 *     position through the current matrix, normal through its 3x3 part, weighted stores / adds into the guest vertex
 *     array [0x25EFE48];
 *   - the 2c compact strip draw's vertex gather (sa2v_chunkpkt.c pass 2: 24 slot bytes + 2 UV floats per unique vertex);
 *   - with the GXM submission thread, main's copy of those bytes into the command ring (the job writes them there).
 * Main keeps everything guest-visible: the 0x42D190 walk and its frames, every register and stack value the two vertex
 * loops leave (computed from the LAST entry only: in xform mode each entry's temporaries depend on that entry alone),
 * the strip topology (indices, slots, UVs: the 2c topology cache), the COM calls. The op carries a snapshot of the
 * matrix (48 bytes) and the x87 precision mode.
 *
 * Ordering and exactness rules (V1-V6):
 *   V1 one worker, one FIFO: ops run in the order main posted them, so the vertex array sees the same sequence of
 *      writes (stores, weighted adds of skinned models, stale slots) as with the inline natives.
 *   V2 only 0x42D500 touches the vertex array during gameplay (VERIFIED: the only instructions loading [0x25EFE48] are
 *      in 0x42D500 and the boot allocator 0x434F00 "main_gc_alloc"; its callees get the array as an argument). Every
 *      main-thread access to it outside the deferred ops waits for the queue first (sync): an inline 0x42D500 (not
 *      eligible: display-list modes, the flag path, 2c off), the inline 0x42ED60 / 0x42E440 (copy mode), 0x42F4F0 /
 *      0x42ECD0 (types 2Ah / 23h), the slot readers of 0x42CAD0 (0x42F0B0 / 0x42F2B0 / 0x42F3C0 / 0x42E750 / 0x42E910),
 *      a refused or uncached 2c strip build.
 *   V3 the jobs read no guest memory that main may change: main copies each transform op's source vertices into a
 *      job-owned snapshot ring when it posts the op (n * 18h or 1Ch bytes; a source inside the vertex array first waits
 *      for the queue); gathers read only the vertex array (V2) and the 2c cache arena (its flush waits for the queue).
 *      So a job may run while main is already in the next models.
 *   V4 the matrix and the precision mode are snapshots taken when main posts the op (main pops / overwrites the matrix
 *      stack right after the vertex list).
 *   V5 the bytes the GPU gets: the gather writes exactly what sa2v_chunkpkt.c's gather writes (same source bytes, same
 *      UV floats from the topology cache); the transform kernels are verbatim copies of the natives' arithmetic (same
 *      expressions, same PC24 / PC53 paths, fp-contract off). vtx_jobs=2 (verify, host diagnostic) runs the natives as
 *      before AND the ops on a shadow copy of the vertex array, and compares every register / stack value, every
 *      written slot range and every gathered draw (counted in the VTXJOB line).
 *   V6 the draw still happens in the same frame: the front end records the draw at the same point with a job-owned
 *      payload (the GXM submission thread waits for the job before it executes that record; without the thread the
 *      front end waits right there). No frame of latency is added.
 * Threads (Vita): the worker is pinned to user core 3 (affinity mask 0x80000, CapUnlocker's core) at a priority
 * numerically ABOVE every audio thread (default 180 > the sound threads' 160 > the mixer's 96); no audio thread is
 * touched. If core 3 cannot be used, vtx_jobs stays off (everything inline, as before). Waits: a short poll, then a
 * semaphore with a 2 ms timeout in a loop (never a long spin at high priority). */
#ifndef SA2V_VTXJOB_H
#define SA2V_VTXJOB_H
#include <stdint.h>

/* hooks read by sa2v_native_ninja2.c (it defines sa2v_vj_hooks_p, NULL = off: one load per 0x42D500 / strip call) */
typedef struct sa2v_vj_hooks {
    /* 0x42D500, after the flag test, before the vertex list. eligible: 0 = no ([0x1A55798] != 0), 1 = flag clear,
     * 2 = [0x1A55844] flag path (deferred only with vtx_clip=1: its loops run in copy mode). Returns 1 when this
     * call's vertex list goes to jobs (0x42D190 then calls xf29 / xf2c); 0 after waiting for the queue (the call runs
     * inline as before). */
    int  (*begin)(void *state, void *memory, int eligible);
    void (*flush)(void);                             /* after a deferred call's vertex list: its transform ops may start */
    void (*end)(void);                               /* after a deferred call's polygon list */
    void (*sync)(void);                              /* every queued op is done (cheap when the queue is empty) */
    void *(*xf29)(void *state, uint32_t pc, void *memory);   /* deferred 0x42E440 (0x42D190's type 29h) */
    void *(*xf2c)(void *state, uint32_t pc, void *memory);   /* deferred 0x42ED60 (type 2Ch) */
    void (*sync_range)(uint32_t lo, uint32_t hi);    /* chunk_fuse>=3: every queued op that writes a vertex slot overlapping the guest address range [lo, hi) is done (the rest may keep running) */
} sa2v_vj_hooks;
extern const sa2v_vj_hooks *volatile sa2v_vj_hooks_p;

typedef struct {
    int mode;            /* 0 off, 1 on (worker), 2 verify (host diagnostic: inline natives + shadow ops, compared) */
    int core;            /* Vita user core of the worker (default 3; -1 = no pinning: host tests) */
    int prio;            /* Vita priority of the worker (default 180; must be numerically above every audio thread) */
    int pool;            /* run.cfg vtx_pool= : 0 = the single FIFO worker (default, unchanged); 1 = one worker with the dependency scheduler; 2 = two workers
                          * (the second on pool_core, default 2). See "worker pool" in sa2v_vtxjob.c */
    int pool_core;       /* second worker's Vita user core (default 2, never 0; -1 = no pinning: host tests) */
    int pool_prio;       /* second worker's priority (0 = same as prio; must stay numerically above the GXM submission thread's 160) */
    uint32_t pool_spin;  /* second worker's empty-queue polls before it sleeps (default 4000: it shares core 2 with the GXM thread) */
    uint32_t spin;       /* worker polls of an empty queue before it sleeps (default 50000, ~0.5 ms on the Vita; run.cfg
                          * vtx_jobs_spin=; COREBUSY counts the polls as core-3 busy, the VTXJOB line's "worker" does not) */
} sa2v_vj_cfg;
void sa2v_vj_cfg_default(sa2v_vj_cfg *c);
/* Start the worker and install the hooks. 0 = on; < 0 = off (core not usable, thread failed, mode 0): nothing installed.
 * Host builds also start from the environment (SA2V_VTXJOB=N, SA2V_VTXJOB_SPIN) before main. */
int  sa2v_vj_start(const sa2v_vj_cfg *c);
void sa2v_vj_stop(void);                              /* wait for the queue, uninstall the hooks, stop the worker */
int  sa2v_vj_line(char *buf, int cap);                /* one VTXJOB stats line; 0 when off */
void sa2v_vj_dump(void (*sink)(const char *));        /* the line to a sink (NULL = stderr on the host) */
int  sa2v_vj_active(void);                            /* 1 while the hooks are installed */
int  sa2v_vj_pause(int paused);
/* vtx_pool live switch (ab_live=vtx_pool=1/2): 1 parks the second worker, 2 wakes it; < 0 = refused (booted without vtx_pool>=2). Frame boundary, main thread. */
int  sa2v_vj_pool_set(int n);
int  sa2v_vj_pool_second(void);                        /* 1 when a second worker exists (parked or not) */
int  sa2v_vj_pool_now(void);                           /* 0 = single FIFO worker, 1 / 2 = workers currently scheduling */
int  sa2v_vj_pool_line(char *buf, int cap);            /* VTXPOOL stats line (per worker: jobs, busy, spin, blocked polls; main waits); 0 when pool is off */
/* ---- OP_AUX: other exact jobs on the same worker (one core-3 thread, FIFO with the vertex ops; deform job,
 * sa2v_deformnat.c). Main thread only. post returns the ticket (0 = no worker: run inline); wait returns microseconds. */
int  sa2v_vj_worker_start(const sa2v_vj_cfg *c);     /* the worker without the 0x42D500 hooks (when vtx_jobs is off) */
int  sa2v_vj_worker_alive(void);
uint32_t sa2v_vj_aux_post(void (*fn)(void *), void *arg);
int  sa2v_vj_aux_done(uint32_t ticket);
uint32_t sa2v_vj_aux_yield_seq(void);                 /* worker side, inside an OP_AUX job: changes when any thread starts waiting on the queue */
int  sa2v_vj_aux_behind(void);                        /* worker side, inside an OP_AUX job: 1 = ops are published behind the running one */
uint64_t sa2v_vj_aux_wait(uint32_t ticket);                       /* live A/B: 1 = uninstall the hooks (worker kept), 0 = re-install; 0 ok, 1 retry next frame, < 0 refused */

/* ---- 2c gather (sa2v_chunkpkt_hook.c / sa2v_chunkpkt.c): a fill descriptor for the pending compact draw */
struct sa2v_gfx_fill;
/* deferred mode: the fill that gathers nvtx * 32 bytes from slot / uv (the 2c cache arena) and the vertex array varr */
const struct sa2v_gfx_fill *sa2v_vj_gather_fill(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot, const float *uv);
const struct sa2v_gfx_fill *sa2v_vj_gather24_fill(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot);
const struct sa2v_gfx_fill *sa2v_vj_gather24c_fill(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot, const float *uv);
const struct sa2v_gfx_fill *sa2v_vj_sgather_fill(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot);
int sa2v_vj_post_ef90(uint8_t *g, uint32_t dstb, uint32_t src, int32_t n, uint32_t mode, int p24, const uint8_t *m);
int sa2v_vj_post_e520(uint8_t *g, uint32_t dst, uint32_t src, int32_t n, int p24, const uint8_t *m);
int sa2v_vj_post_morph_vlist(uint8_t *g, uint32_t vl0, uint32_t varr,
                             uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4,
                             float frame, uint32_t a7, int shd_skip_n, int p24, const uint8_t *m);
void sa2v_vj_wr_range(uint32_t lo, uint32_t hi);
extern int sa2v_shd_job;                              /* neon34: 1 = defer 0x42EF90 shadow skinning + NCX shadow gather to vtx_jobs worker */
/* verify mode: gather on the shadow array into a buffer and compare with the inline bytes (counted) */
void sa2v_vj_gather_verify(const uint8_t *g, uint32_t varr, uint32_t nvtx, const uint16_t *slot, const float *uv, const uint8_t *inline_bytes);
int  sa2v_vj_mode(void);                              /* 0 off, 1 on, 2 verify */
int  sa2v_vj_raw_mode(void);                          /* raw s_mode (ignores vtx_garden_inline; matches sa2v_vj_post_ef90) */
int  sa2v_vj_has_pending(void);                       /* 1 if vtx_jobs worker actually has unfinished ops in flight */
extern int sa2v_vtx_big;                              /* run.cfg vtx_big= (0 off, 1 = snapshots for transform ops over 32 KB too, second 128 KB ring segment while needed); main thread */
extern int sa2v_vj_clip;                              /* run.cfg vtx_clip= (0 off, 1 = flag-path calls to jobs too); main thread */

/* ---- stats */
typedef struct {
    uint32_t calls_def, calls_inline, calls_tainted;  /* 0x42D500 calls deferred / inline (queue synced) / verify skipped */
    uint32_t inl_garden;                              /* vtx_garden_inline: calls run inline because the stage is a Chao garden / Kindergarten / lobby */
    uint32_t inl_flag, inl_dl, inl_cpk, inl_nested;   /* why inline: [0x1A55844] path, [0x1A55798] display-list mode, 2c not
                                                       * exactly CPK_ON, nested 0x42D500 */
    uint32_t ops29, ops2c, opsg, verts29, verts2c, vertsg;
    uint32_t syncs, sync_waits, end_waits, space_waits, fill_waits, wakes, src_in_array, too_big;
    uint64_t sync_wait_us, end_wait_us, fill_wait_us, space_wait_us;
    uint64_t worker_us;                               /* worker CPU time inside ops (thread CPU clock) */
    uint32_t v_regs_ok, v_regs_bad, v_mem_ok, v_mem_bad, v_gather_ok, v_gather_bad, v_oob;   /* verify mode */
    uint32_t calls_clip, opscp29, vertscp29, opscp2c, vertscp2c;   /* vtx_clip: flag-path calls deferred, copy-mode ops */
    uint32_t steals, steal_verts, sv_checked, sv_bad, sv_skip;   /* vtx_steal: ops main ran itself / their vertices; verify: shadow-run checks, mismatches, skipped */
    uint64_t steal_us;                                /* main-thread microseconds spent running stolen ops */
    uint32_t big_ops, big_grows, big_frees, big_fail; uint64_t big_bytes;   /* vtx_big: ops over the 32 KB cap that got a snapshot; second ring segment allocated / released / allocation failed */
    uint32_t range_syncs, range_free, range_partial;  /* chunk_fuse>=3: range syncs with work pending / that needed no wait / that waited for less than the whole queue */
} sa2v_vj_stats;
extern sa2v_vj_stats sa2v_vj_stats_g;
#endif
