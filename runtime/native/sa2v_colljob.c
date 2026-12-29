/* sa2v_colljob.c: coll_job, the collision pair pass 0x486190 as a job on its own worker core (branch colljob, 2026-11-15; the
 * dl_job / part_job mechanism of sa2v_dljob.c / sa2v_partjob.inc: post, joins, undo, verify / window modes, COLLJOB line).
 *
 * What runs: 0x486190 resets the per-tick pair / near lists, pairs the tasks of ten registration lists with the pair test 0x485850
 * (-> 0x47EA90 sphere test, 0x47E960 near-list append, 0x485620 item response) and clears the counts (0x485FD0). The job is the
 * production x86c body of sa2v_collnat.c (job variant) on a worker with
 *   - a private copy of the guest register state (x87 state, control word as main has them at the post), the FS base on a private TEB;
 *   - a private block, the lowest 64 KiB of the main thread's 1 MiB guest stack (never used by main: VERIFIED host, COLLJOB "main ESP min"):
 *     the job's stack, the private copies of the Ninja matrix stack words (CJ_PW) and a private matrix storage seeded with main's top
 *     matrices (CJ_MS), the private TEB (CJ_TEB);
 *   - item responses on the worker (sa2v_collresp.c cj_resp_worker): the native (7,0)/(0,0) miss path, else the job-safe twin of the
 *     translated 0x485620 (tools/jobtwin/: the lifted code with every guest store logged and the matrix words private, no preemption
 *     point), whose handlers (7,1) (7,2) (7,3) (7,6) (1,0) (0,1) are the C job copies of the collresp2 natives (tools/jobtwin/ctwin.py)
 *     and whose matrix leaves are the natives when their stores land in the private block (sa2v_jobtwin.c cjn_*);
 *   - an exact undo: the pass's own write set (cj_ws, enumerated from the disassembly) saved before the job, the twins' logged stores
 *     (sa2v_jobtwin.c) put back newest first. An abort (a callee the twins cannot run, an indirect call, a full log) undoes on the worker
 *     and 0x486190 runs inline at the join.
 * Main returns at once with the registers the original leaves (EAX = EDX = 0, ESP + 4; only the call from 0x43CF86 posts).
 * Joins (main waits for the worker; an aborted job runs inline there):
 *   J_OBJ   the next tick's task list entry with list >= coll_job_join (default 0: the first entry, exact by construction),
 *   J_DISP  the display passes (run.cfg coll_job_disp=1),  J_HEAP any main-thread guest heap free / realloc,
 *   J_STAGE a stage entry 0x43CE20 / 0x43CC20,   J_SYNC live switch / shutdown / a second call while one is pending.
 * ROOT CAUSE of the first version's late-run mismatches (fixed, HOST-VERIFIED): the undo log copied back two whole regions around the
 * pass's words, which also put back words MAIN wrote in the window (0x48BE80's land list count 0x1DE9484 at a stage start: DC/SH fc 1-5;
 * list 0's writes with a join at list >= 1: AM). The write set is now exact (cj_ws).
 * Keys: run.cfg coll_job= (host env SA2V_COLL_JOB): 0 off (default), 1 the job, 2 verify (post, wait, compare with the inline original:
 * the regions, every logged store, registers, x87 TOP / CW, the scratch matrix slots, and on the host every SA2V_CJ_FULLEVERY-th call
 * every guest page, the other guest threads held; the inline result is kept), 3 the job + window check. coll_job_core= (default 2),
 * coll_job_prio= (default 180), coll_job_spin=, coll_job_disp=, coll_job_join=. Host: SA2V_CJ_MUT 1 / 2 / 3 mutants (a written bit, a
 * count clear undone, the private top matrix not copied), SA2V_CJ_FORCEABORT=1 (every job undone and run late), 4 / 5 diagnostics
 * (inline with deltas; on-time vs late deltas). COLLJOB line at stop. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_ESP VITA_ESP
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_EBX VITA_EBX
#  define N_EBP VITA_EBP
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_CW  VITA_FPU_CW
#  define N_SW  VITA_FPU_SW
#  define N_FSB (VITA_DSBASE - 16)
#else
#  include "offsets_host.h"
#  define N_ESP HOST_ESP
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_EBP HOST_EBP
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_CW  HOST_FPU_CW
#  define N_SW  HOST_FPU_SW
#  define N_FSB (HOST_DSBASE - 16)
#endif
#include "sa2v_guestcall.h"
#include "sa2v_glue.h"
#include "sa2v_plat.h"
#include "sa2v_tp.h"
typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }

extern int sa2v_coll_job;                   /* sa2v_collnat.c */
extern int sa2v_coll_nat, sa2v_coll_resp;
void sa2v_cj_body(void *state, void *memory, uint32_t pw);   /* sa2v_collnat.c: the job body (pw: the private matrix stack words) */
/* job-safe twins (runtime/native/sa2v_jobtwin.c, tools/jobtwin/): the item-response dispatch 0x485620 and everything it reaches */
void *cjt_485620(void *, uint32_t, void *);
extern void *(*sa2v_cj_twin_resp)(void *, uint32_t, void *);   /* sa2v_collresp.c: the worker's response path for what it cannot do natively */
void sa2v_jt_begin(void); void sa2v_jt_undo(void *memory); uint32_t sa2v_jt_count(void); uint32_t sa2v_jt_peak(void); uint32_t sa2v_jt_addr(uint32_t i, uint32_t *n);
extern void (*sa2v_jt_on_abort)(uint32_t why);
extern u8 *sa2v_jt_gbase; extern const u8 *sa2v_jt_state;
extern uint32_t sa2v_jt_stores, sa2v_jt_logged;
extern volatile int sa2v_cj_fast; extern uint32_t sa2v_jt_fast_calls, sa2v_jt_fast_fall;   /* sa2v_jobtwin.c: coll_job_fast (the fast C job copy) */
extern int (*volatile sa2v_preempt_filter)(void *);   /* tools/x87sem/glue/sa2v_glue.c */
int sa2v_cj_preempt_skip(void *state);
extern volatile uint32_t sa2v_cj_busy;      /* sa2v_collresp.c: worker response calls take the native miss path or abort */
extern uintptr_t sa2v_cj_wtp;
uintptr_t sa2v_cj_selfid(void);
extern void (*volatile sa2v_heap_cj_hook)(void);   /* sa2v_heap.c */

volatile uint32_t sa2v_cj_ticket;           /* the posted job's ticket while pending, else 0 */
int sa2v_cj_disp;                           /* run.cfg coll_job_disp= */
enum { CJ_J_OBJ, CJ_J_DISP, CJ_J_HEAP, CJ_J_STAGE, CJ_J_SYNC, CJ_J_FC, CJ_NJ };
static const char *const cj_jn[CJ_NJ] = { "obj", "disp", "heap", "stage", "sync", "fc" };
static const char *const cj_inn[9] = { "site", "resp", "worker", "matrix", "stack", "pending", "nest", "verify", "stage" };

/* regions the job's stores can reach besides the private stack (undo log); see the header */
/* the EXACT write set of the pass's own code (0x486190, 0x485FD0, 0x47E960; 0x485850 / 0x485F50 / 0x47EA90 store nothing outside the
 * stack: VERIFIED by disassembly 2026-11-15): the ten registration counts, the 0x19468A0 block, the four near lists (count, entries
 * of 8 bytes up to their maxima 0x100 / 0x390 / 0x100 / 0x390, the terminator word after the last). The undo log covers exactly these
 * words: a bulk copy of the surrounding regions (the first version) also put back words MAIN writes in the window (0x48BE80's land list
 * count 0x1DE9484 at a stage start; list 0's registrations with a join at list >= 1): ROOT CAUSE of the late-run mismatches (a) / (b). */
static const struct { uint32_t lo, n; } cj_ws[] = {
    {0x1945E0Cu, 8}, {0x1946658u, 8}, {0x19468A0u, 0x12}, {0x1946AB8u, 0xA},
    {0x1DE46B8u, 2}, {0x1DE46C0u, 0x804}, {0x1DE4EC8u, 2}, {0x1DE50E0u, 2}, {0x1DE5100u, 0x1C84}, {0x1DE6FA0u, 0x1C84},
    {0x1DE8C28u, 4}, {0x1DE8C40u, 0x804}, {0x1DE9448u, 6}};
#define CJ_WS_N (sizeof cj_ws / sizeof cj_ws[0])
#define CJ_WS_BYTES (8 + 8 + 0x12 + 0xA + 2 + 0x804 + 2 + 2 + 0x1C84 + 0x1C84 + 4 + 0x804 + 6)
#define R1_LO 0x01945E00u
#define R1_N  0x00000CD0u
#define R2_LO 0x01DE4600u
#define R2_N  0x00006300u
#define CJ_STACK_LO  0x02980000u            /* the worker's private block: the bottom 64 KiB of the main thread's 1 MiB guest stack */
#define CJ_STACK_TOP (CJ_STACK_LO + 0x10000u - 16u)   /* its stack (down to 0x2985000; 0x2984000 is sa2v_collresp.c's CJ_MAT) */
/* the private block (tools/jobtwin/gen.sh REMAP and sa2v_jobtwin.c sa2v_jt_plo / phi use the same numbers):
 *   CJ_PW + 0 / 4 / 8: the private copies of the matrix stack words [0x1A557FC] (top), [0x267053C] (lowest top), [0x2670588] (highest);
 *   CJ_MS: the private matrix storage: slots CJ_MS + 0x30 * k; slot CJ_MS0 holds a copy of main's top matrix at the post, the two slots
 *   below it the two matrices under it (a pop below the post's top, never seen, still reads what main had), CJ_MSN slots above;
 *   CJ_TEB: a copy of main's TEB (FS base of the worker's state: SEH prologs write fs:[0] there, not into main's). */
#define CJ_PW   0x02980000u
#define CJ_MS   0x02980100u
#define CJ_MS0  (CJ_MS + 0x60u)
#define CJ_MSN  76u
#define CJ_TEB  0x02981000u
#define CJ_MAIN_TOP  0x02A80000u
#define CJ_SITE      0x0043CF8Bu            /* the return address of the posting call */

typedef struct {
    u8 st[SA2V_GLUE_STATE_BYTES] __attribute__((aligned(16)));
    u8 *g; uint32_t csr, msp, fc, why;
    u8 bk[CJ_WS_BYTES];                     /* the undo log: the write set as the worker found it */
    uint64_t h_in, h_out;
    volatile int aborted;
    uint64_t t_post, t_start, t_end;
    jmp_buf jb;
} cj_job;
static cj_job J;
static uint32_t w_seq;                      /* last ticket issued (main) */
static volatile uint32_t w_go __attribute__((aligned(64)));
static volatile uint32_t w_done __attribute__((aligned(64)));
static volatile uint32_t w_sleeping __attribute__((aligned(64)));
static volatile uint32_t w_quit, w_alive, w_started;
static sa2v_plat_sem w_sem, w_ready;
static struct { int core, prio; uint32_t spin; } C = { 2, 158, 50000 };
static int cj_core_ok;
static uintptr_t cj_tp;                     /* the posting (main) thread */
static void *cj_state; static u8 *cj_mem;
static int cj_nest;                         /* the inline fallback at a join is running */
static uint32_t cj_min_esp = 0xFFFFFFFFu;
/* native-pipe (docs/NATIVE_PIPE.md, branch native-pipe, 2026-11-23): main-thread waits on this job.
 * pipe_steal (run.cfg, live; host env SA2V_PIPE_STEAL): a join that finds the job NOT YET STARTED by the worker takes it back (one CAS on
 *   w_take decides who runs it) and runs 0x486190 inline there, i.e. exactly the late-run path of an aborted job, with nothing to undo.
 *   1 = at the J_OBJ join (list >= coll_job_join: same exactness class as the job itself at that join), 2 = at the first task list entry
 *   (list 0: the stock order pass -> list 0, exact by construction, host-proven late-run class "join0").
 * pipe_prio bit 0 (run.cfg pipe_prio, live; sa2v_pipe_cj_prio default 159): the worker runs at that priority (above gxm_submit and the
 *   guest threads, 160, which share core 2) and sleeps instead of spinning between jobs. Scheduling only: no guest-visible change.
 * Host stress: SA2V_CJ_WDELAY_US=N delays the worker's claim by N us (forces steals and claim races); SA2V_CJ_MUT=4 = a stolen job is
 * never run (mutant: must be caught by the regions hash). */
int sa2v_pipe_steal; volatile int sa2v_pipe_prio; int sa2v_pipe_cj_prio = 158;
static volatile uint32_t w_take;            /* the last ticket claimed (worker: about to run it; main: stolen) */
static volatile uint32_t w_skipped;         /* worker found its ticket stolen */
static uint32_t cj_prio_changes; static volatile int cj_prio_rb;
#if !defined(__arm__)
static int cj_wdelay;
#endif

extern volatile int sa2v_cj_inpass;         /* sa2v_collresp.c: host diagnostic, the pass is running inline under coll_job=4 */
int sa2v_cj_phase;                          /* host harness (tools/colljob/census.c): where main is (diagnostics) */
#if !defined(__arm__)
static int delta_on(uint32_t fc); static void delta_pre(const u8 *g); static void delta_post(const u8 *g, uint32_t fc, const char *tag);
static void dg_on(void); static void dg_off(void); static void delta_undo(u8 *g);
static int cj_diag, cj_dfrom = 0, cj_dto = -1;   /* SA2V_CJ_DIAG=1: join lines; SA2V_CJ_DELTA=FROM,TO: the words each run of the pass changes (frame counters FROM..TO) */
#endif
static struct { uint32_t calls, posts, inl[9], joins[CJ_NJ], waits[CJ_NJ], aborts, late_in, v_ok, v_bad, v_reg, v_regs, v_page, v_full, v_abort, w_ok, w_bad, w_in, w_out, v_slot, v_slots, v_logged;
                uint32_t ab_why[8], ab_n[8], ab_other, inl4_n; uint64_t inl4_us;
                uint64_t wait_us, job_us, lat_us, win_us, post_us, abort_us; uint32_t njobs; uint32_t steals, steals0; uint64_t steal_us; } CS;
static void cj_count_abort(uint32_t why) {   /* the abort reasons (a guest address, or 0xFFFF00xx codes: sa2v_jobtwin.c / here) */
    for (int i = 0; i < 8; i++) { if (CS.ab_n[i] && CS.ab_why[i] == why) { CS.ab_n[i]++; return; } if (!CS.ab_n[i]) { CS.ab_why[i] = why; CS.ab_n[i] = 1; return; } }
    CS.ab_other++;
}
#if !defined(__arm__)
static int cj_mut, cj_fullevery = 8;
#endif

#if defined(__arm__)
static inline uint32_t cj_csr(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void cj_setcsr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
static inline void cj_relax(void) { __asm__ volatile("yield" ::: "memory"); }
#else
#include <xmmintrin.h>
static inline uint32_t cj_csr(void) { __asm__ volatile("" ::: "memory"); const uint32_t f = _mm_getcsr(); __asm__ volatile("" ::: "memory"); return f; }
static inline void cj_setcsr(uint32_t f) { __asm__ volatile("" ::: "memory"); _mm_setcsr(f); __asm__ volatile("" ::: "memory"); }
static inline void cj_relax(void) { __asm__ volatile("" ::: "memory"); }
#endif
uint64_t sa2v_plat_mono_us(void);
#define LD(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)

static uint64_t fnv64(uint64_t h, const u8 *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull; return h; }
static uint64_t regions_hash(const u8 *g) { uint64_t h = 1469598103934665603ull; for (unsigned i = 0; i < CJ_WS_N; i++) h = fnv64(h, g + cj_ws[i].lo, cj_ws[i].n); return h; }
static void ws_save(const u8 *g, u8 *b) { for (unsigned i = 0; i < CJ_WS_N; i++) { memcpy(b, g + cj_ws[i].lo, cj_ws[i].n); b += cj_ws[i].n; } }
static void ws_load(u8 *g, const u8 *b) { for (unsigned i = 0; i < CJ_WS_N; i++) { memcpy(g + cj_ws[i].lo, b, cj_ws[i].n); b += cj_ws[i].n; } }
static uint32_t ws_off(uint32_t a) { uint32_t o = 0; for (unsigned i = 0; i < CJ_WS_N; i++) { if (a >= cj_ws[i].lo && a < cj_ws[i].lo + cj_ws[i].n) return o + a - cj_ws[i].lo; o += cj_ws[i].n; } return 0; }

/* ---- the worker ---- */
void sa2v_cj_resp_abort(void) { J.why = 0xFFFF0000u; longjmp(J.jb, 1); }
static void cj_twin_abort(uint32_t why) { J.why = why; longjmp(J.jb, 1); }
#if !defined(__arm__)
static int cj_force_abort;   /* host: SA2V_CJ_FORCEABORT=1: every job is undone after it completed (the late-run path is tested with real logs) */
#endif
static void cj_run(void) {
    cj_job *j = &J; u8 *g = j->g;
    j->t_start = sa2v_plat_mono_us();
    const uint32_t csr0 = cj_csr(); cj_setcsr(j->csr);
    ws_save(g, j->bk);
    sa2v_jt_begin(); sa2v_jt_on_abort = cj_twin_abort; sa2v_jt_gbase = g; sa2v_jt_state = j->st;
    j->aborted = 0; j->why = 0;
    if (!setjmp(j->jb)) {
        sa2v_cj_body(j->st, g, CJ_PW);
#if !defined(__arm__)
        if (cj_force_abort) { j->why = 0xFFFF00FFu; j->aborted = 1; }
#endif
    } else j->aborted = 1;
    if (j->aborted) { sa2v_jt_undo(g); ws_load(g, j->bk); }   /* exact undo on the worker (the twins' log newest first, then the pass's own words) */
#if !defined(__arm__)
    if (!j->aborted && cj_mut == 1) g[0x19468A8u] ^= 1u;   /* one bit of a word the job wrote */
    if (!j->aborted && cj_mut == 2) memcpy(g + 0x1946AB8u, j->bk + ws_off(0x1946AB8u), 2);   /* one count-clear undone */
#endif
    j->h_out = sa2v_coll_job == 3 ? regions_hash(g) : 0;
    cj_setcsr(csr0);
    j->t_end = sa2v_plat_mono_us();
}
static void cj_worker(void *arg) {
    (void)arg;
    if (C.core >= 0) {
        const int r = sa2v_plat_set_affinity(1u << C.core);
        sa2v_plat_sleep_us(100);
        const int cpu = sa2v_plat_cpu_id();
        cj_core_ok = (r >= 0 && (cpu < 0 || cpu == C.core)) ? 1 : -1;
    } else cj_core_ok = 1;
    if (C.prio > 0) sa2v_plat_set_prio(C.prio);
    sa2v_plat_fp_init();
    sa2v_cj_wtp = sa2v_cj_selfid();
    sa2v_cj_twin_resp = cjt_485620;
    if (!sa2v_preempt_filter) sa2v_preempt_filter = sa2v_cj_preempt_skip;
    sa2v_plat_sem_post(&w_ready);
    if (cj_core_ok < 0) return;
    uint32_t done = 0; int curp = C.prio > 0 ? C.prio : sa2v_plat_get_prio();
    cj_prio_rb = sa2v_plat_get_prio();
    for (;;) {
        {   /* pipe_prio bit 0 (live): the priority this worker should run at */
            const int want = (sa2v_pipe_prio & 1) ? sa2v_pipe_cj_prio : (C.prio > 0 ? C.prio : curp);
            if (want != curp && want > 0) { sa2v_plat_set_prio(want); curp = want; cj_prio_changes++; cj_prio_rb = sa2v_plat_get_prio(); }
        }
        const uint32_t go = LD(&w_go);
        if (go != done) {
#if !defined(__arm__)
            if (cj_wdelay) sa2v_plat_sleep_us((uint64_t)cj_wdelay);
#endif
            uint32_t tk = LD(&w_take);
            if (tk != go && __atomic_compare_exchange_n(&w_take, &tk, go, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) cj_run();
            else __atomic_fetch_add(&w_skipped, 1u, __ATOMIC_RELAXED);   /* main took this ticket back (pipe_steal) */
            __atomic_store_n(&w_done, go, __ATOMIC_RELEASE); done = go; continue;
        }
        uint32_t k = (sa2v_pipe_prio & 1) ? 0u : C.spin;
        while (k && LD(&w_go) == done) { cj_relax(); k--; }
        if (LD(&w_go) != done) continue;
        if (LD(&w_quit)) break;
        __atomic_store_n(&w_sleeping, 1u, __ATOMIC_SEQ_CST);
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (LD(&w_go) != done && __atomic_exchange_n(&w_sleeping, 0u, __ATOMIC_SEQ_CST)) continue;
        sa2v_plat_sem_wait_us(&w_sem, 100000);
    }
}
int sa2v_cj_start(int core, int prio, uint32_t spin) {
    if (w_alive) return 0;
    C.core = core; C.prio = prio; C.spin = spin;
    if (sa2v_plat_sem_init(&w_sem) || sa2v_plat_sem_init(&w_ready)) return -3;
    cj_core_ok = 0; w_quit = 0; w_alive = 1; w_started = 1;
    if (sa2v_plat_thread_create(cj_worker, NULL, 64u << 10, "sa2v_colljob")) { w_alive = 0; return -4; }
    sa2v_plat_sem_wait(&w_ready);
    if (cj_core_ok < 0) { w_alive = 0; return -5; }
    return 0;
}
static int cj_alive(void) { return w_alive && cj_core_ok > 0; }
static uint32_t cj_post_job(void) {
    const uint32_t t = ++w_seq ? w_seq : ++w_seq;
    __atomic_store_n(&w_go, t, __ATOMIC_RELEASE);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (LD(&w_sleeping) && __atomic_exchange_n(&w_sleeping, 0u, __ATOMIC_SEQ_CST)) sa2v_plat_sem_post(&w_sem);
    return t;
}
static int cj_done(uint32_t t) { return LD(&w_done) == t; }
static uint64_t cj_wait(uint32_t t) {
    if (cj_done(t)) return 0;
    const uint64_t t0 = sa2v_plat_mono_us();
    for (uint32_t k = 0; !cj_done(t); k++) { if (k < 4000) cj_relax(); else sa2v_plat_sleep_us(50); }
    return sa2v_plat_mono_us() - t0;
}

/* ---- the inputs of the pass (window check): the ten registration lists and, per task, its collision block, record and items ---- */
static const uint32_t cj_lists[10][2] = {{0x1946ab8, 0x1946660}, {0x1de8c2a, 0x1de4ee0}, {0x1de944c, 0x1de6da0},
    {0x194665c, 0x1945e18}, {0x1946ac0, 0x19468b8}, {0x19468b0, 0x1946ac8}, {0x1945e10, 0x1946cc8}, {0x1946658, 0x1945a08},
    {0x1946abc, 0x1946618}, {0x1945e0c, 0x19466a0}};
static uint64_t cj_inhash(const u8 *g) {
    uint64_t h = 1469598103934665603ull;
    for (int l = 0; l < 10; l++) {
        const uint32_t n = *(const uint16_t *)(g + cj_lists[l][0]);
        h = fnv64(h, (const u8 *)&n, 4);
        for (uint32_t i = 0; i < n && i < 1024; i++) {
            const uint32_t t = rd32(g + cj_lists[l][1] + 4 * i), c = rd32(g + t + 0x34u);
            h = fnv64(h, (const u8 *)&t, 4); h = fnv64(h, g + c, 0x40);
            const uint32_t r = rd32(g + c + 0x2Cu), ni = *(const uint16_t *)(g + r + 6u), it = rd32(g + r + 0xCu);
            h = fnv64(h, g + r, 0xC); h = fnv64(h, g + it, 0x30 * (ni < 64 ? ni : 64));
        }
    }
    return h;
}

/* ---- main thread ---- */
/* 2026-11-15: stages where the job is measured slower (in-boot A/B, Vita): bit n = LevelIDs n (CurrentLevel int16 [0x1934B70]).
 * Pumpkin Hill (5): coll_job=1 -4.3 % fps (heap-free joins). run.cfg coll_job_skip=<hex mask> overrides. */
uint64_t sa2v_cj_skip_levels = 1ull << 5;
static int cj_eligible(const u8 *s, const u8 *g) {
    const uint32_t esp = rd32(s + N_ESP);
    int why = -1;
    const unsigned lvl = (unsigned)(uint16_t)(g[0x1934B70u] | (g[0x1934B71u] << 8));
    if (lvl < 64 && (sa2v_cj_skip_levels >> lvl & 1u)) why = 8;
    else if (sa2v_coll_job == 1 && rd32(g + 0x01DEB50Cu) > 1u && rd32(g + 0x01DEB510u) + 1u < rd32(g + 0x01DEB50Cu)) why = 8;   /* neon25: on non-last ticks of a multi-tick frame, main immediately hits J_OBJ with zero overlap; inline unlogged native is ~2.5x faster than post + twin-logged wait! */
    else if (esp < CJ_STACK_LO + 0x10000u + 0x4000u || esp >= CJ_MAIN_TOP) why = 4;
    else if (rd32(g + esp) != CJ_SITE) why = 0;
    else if (!(sa2v_coll_resp & 1)) why = 1;
    else if (!cj_alive()) why = 2;
    else if (sa2v_cj_ticket) why = 5;
    else { const uint32_t top = rd32(g + 0x1A557FCu); if (!top || top + 0x30u > rd32(g + 0x2670588u) || top < rd32(g + 0x267053Cu)) why = 3; }
    if (esp >= CJ_STACK_LO && esp < cj_min_esp) cj_min_esp = esp;
    return why;
}
static void cj_heap_hook(void);
/* post: main's part (the matrix scratch copy, the private state) and the worker's ticket; the registers the original leaves are NOT set here */
static uint32_t cj_post(void *state, u8 *g) {
    u8 *s = (u8 *)state;
    const uint32_t top = rd32(g + 0x1A557FCu);
#if !defined(__arm__)
    if (cj_mut != 3)
#endif
    memcpy(g + top + 0x30u, g + top, 0x30u);   /* the push's copy into main's (dead) scratch slot, as the inline pass makes it */
    cj_job *j = &J;
    j->g = g; j->csr = cj_csr(); j->msp = top; j->fc = rd32(g + 0x174B03Cu);
    memcpy(j->st, s, SA2V_GLUE_STATE_BYTES);
    wr32(j->st + N_ESP, CJ_STACK_TOP); wr32(g + CJ_STACK_TOP, 0);
    {   /* the private matrix stack (see CJ_PW): main's top and the two matrices under it, the bounds mirrored */
        const uint32_t lo = rd32(g + 0x267053Cu), hi = rd32(g + 0x2670588u);
        uint32_t plo = CJ_MS0;
        for (uint32_t k = 1; k <= 2 && top >= lo + 0x30u * k; k++) { memcpy(g + CJ_MS0 - 0x30u * k, g + top - 0x30u * k, 0x30u); plo = CJ_MS0 - 0x30u * k; }
#if !defined(__arm__)
        if (cj_mut != 3)
#endif
        memcpy(g + CJ_MS0, g + top, 0x30u);
        const uint32_t room = hi > top ? hi - top : 0, proom = 0x30u * (CJ_MSN - 1u);
        wr32(g + CJ_PW, CJ_MS0); wr32(g + CJ_PW + 4u, top - lo <= 0x60u ? CJ_MS0 - (top - lo) : plo); wr32(g + CJ_PW + 8u, CJ_MS0 + (room < proom ? room : proom));
    }
    {   /* the private TEB: FS base of the worker's state */
        const uint32_t teb = rd32(s + N_FSB);
        memcpy(g + CJ_TEB, g + teb, 0x1000u); wr32(g + CJ_TEB + 0x18u, CJ_TEB);
        wr32(g + CJ_TEB + 4u, CJ_STACK_TOP + 16u); wr32(g + CJ_TEB + 8u, CJ_STACK_LO + 0x5000u);   /* StackBase / StackLimit */
        wr32(j->st + N_FSB, CJ_TEB);
    }
    j->t_post = sa2v_plat_mono_us();
    cj_state = state; cj_mem = g; cj_tp = sa2v_cj_selfid();
    j->h_in = sa2v_coll_job == 3 ? cj_inhash(g) : 0;
    __atomic_store_n(&sa2v_cj_busy, 1u, __ATOMIC_SEQ_CST);
    return cj_post_job();
}
/* the registers the original 0x486190 leaves at the call site 0x43CF86 */
static void cj_return_regs(u8 *s) { wr32(s + N_EAX, 0); wr32(s + N_EDX, 0); wr32(s + N_ESP, rd32(s + N_ESP) + 4u); }
static void cj_undo(u8 *g) { sa2v_jt_undo(g); ws_load(g, J.bk); }
static void cj_stats_job(void) { CS.job_us += J.t_end - J.t_start; CS.lat_us += J.t_start - J.t_post; CS.njobs++; }

/* pipe_steal: main claims ticket t when the worker has not (1 = main owns it now; the worker will skip it) */
static int cj_steal(uint32_t t) {
    uint32_t cur = LD(&w_take);
    return cur != t && __atomic_compare_exchange_n(&w_take, &cur, t, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
/* a stolen job: nothing ran on the worker, nothing to undo; the inline original runs here (the aborted-job late path) */
static void cj_late_inline(u8 *g, void *s, uint64_t t0) {
    (void)g;
    __atomic_store_n(&sa2v_cj_ticket, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&sa2v_cj_busy, 0u, __ATOMIC_SEQ_CST);
    sa2v_heap_cj_hook = 0;
#if !defined(__arm__)
    if (cj_mut != 4)
#endif
    { cj_nest = 1; gc_call(s, 0x486190u, NULL, 0, NULL); cj_nest = 0; }
    CS.steal_us += sa2v_plat_mono_us() - t0;
}
void sa2v_cj_join(void *state, void *memory, int why) {
    const uint32_t t = sa2v_cj_ticket;
    if (!t) return;
    if ((unsigned)why >= CJ_NJ) why = CJ_J_SYNC;
#if !defined(__arm__)
    if (cj_diag) { uint16_t cw_, cwp_; memcpy(&cw_, (u8 *)(state ? state : cj_state) + N_CW, 2); memcpy(&cwp_, J.st + N_CW, 2);
        fprintf(stderr, "CJJOIN %s fc %u phase %d cw now %04x post %04x\n", cj_jn[why], J.fc, sa2v_cj_phase, cw_, cwp_); }
#endif
    const uint64_t tj = sa2v_plat_mono_us();
    if (why == CJ_J_OBJ && sa2v_pipe_steal && !cj_done(t) && cj_steal(t)) {
        CS.joins[why]++; CS.win_us += tj - J.t_post; CS.steals++;
        cj_late_inline(memory ? (u8 *)memory : cj_mem, state ? state : cj_state, tj);
        return;
    }
    if (!cj_done(t)) CS.waits[why]++;
    CS.wait_us += cj_wait(t);
    CS.joins[why]++; CS.win_us += tj - J.t_post;
    __atomic_store_n(&sa2v_cj_ticket, 0u, __ATOMIC_RELEASE);   /* before the guest calls below: no hook may join again */
    __atomic_store_n(&sa2v_cj_busy, 0u, __ATOMIC_SEQ_CST);
    sa2v_heap_cj_hook = 0;
    u8 *g = memory ? (u8 *)memory : cj_mem; void *s = state ? state : cj_state;
    cj_stats_job();
    int in_bad = 0;
    if (sa2v_coll_job == 3) {
        const int bi = cj_inhash(g) != J.h_in, bo = !J.aborted && regions_hash(g) != J.h_out;
        CS.w_in += (uint32_t)bi; CS.w_out += (uint32_t)bo;
        if (bi | bo) CS.w_bad++; else CS.w_ok++;
        in_bad = bi;
    }
    if (J.aborted) {
        const uint64_t a0 = sa2v_plat_mono_us();
        CS.aborts++; CS.late_in += (uint32_t)in_bad; cj_count_abort(J.why);   /* (the worker already undid the job) */
#if !defined(__arm__)
        const int dl = delta_on(J.fc); if (dl) { dg_on(); delta_pre(g); }
#endif
        cj_nest = 1; gc_call(s, 0x486190u, NULL, 0, NULL); cj_nest = 0;
#if !defined(__arm__)
        if (dl) { delta_post(g, J.fc, "late"); dg_off(); }
#endif
        CS.abort_us += sa2v_plat_mono_us() - a0;
    }
}
#if !defined(__arm__)
/* host diagnostic (tools/colljob/census.c SA2V_CJ_COMMUTE): the inline original again on the given state, after a join */
void sa2v_cj_rerun(void *state, void *memory) { (void)memory; cj_nest = 1; gc_call(state, 0x486190u, NULL, 0, NULL); cj_nest = 0; }
#endif
/* the glue's preemption filter (tools/x87sem/glue/sa2v_glue.c sa2v_preempt_filter): the worker's private state never yields */
int sa2v_cj_preempt_skip(void *state) { return state == (void *)J.st; }
void sa2v_cj_sync(void) { if (sa2v_cj_ticket) sa2v_cj_join(cj_state, cj_mem, CJ_J_SYNC); }
int sa2v_cj_join_list = 1;   /* run.cfg coll_job_join= (host env SA2V_CJ_JOINLIST): the first task list (0x46F8C0 argument) that joins; default 0 */
void sa2v_cj_list_entry(void *state, void *memory) {
    /* J_OBJ: the next tick's task list entry with list >= sa2v_cj_join_list. 0 (default): the first entry, exact by construction (list 0
     * runs after the pass in the original). 1: list 0 (camera, ...) also overlaps the job: HOST-VERIFIED equal regions hash (late runs, 4 stages,
     * standing + jumping, 1,500 frames) and no word-exact conflict in the census (no hits there); a list-0 reader of hit records is NOT ruled
     * out (host whole-memory compares are noisy): see docs/THREECORE_20261115.md section 6. (The first version's mismatch at list >= 1 was
     * the bulk undo, not list 0.) */
    if (sa2v_cj_join_list > 0) {
        const u8 *g = (const u8 *)memory; const uint32_t L = rd32(g + rd32((const u8 *)state + N_ESP) + 4u);
        if ((int)L < sa2v_cj_join_list) {
            /* pipe_steal=2: a job the worker has not started yet runs inline HERE, before list 0 (the stock order) */
            const uint32_t t = sa2v_cj_ticket;
            if (sa2v_pipe_steal == 2 && t && L == 0 && !cj_done(t) && cj_steal(t)) {
                const uint64_t tj = sa2v_plat_mono_us();
                CS.joins[CJ_J_OBJ]++; CS.win_us += tj - J.t_post; CS.steals++; CS.steals0++;
                cj_late_inline((u8 *)memory, state, tj);
            }
            return;
        }
    }
    sa2v_cj_join(state, memory, CJ_J_OBJ);
}
static void cj_heap_hook(void) {
    if (sa2v_cj_ticket && sa2v_cj_selfid() == cj_tp) {
#if !defined(__arm__)
        if (cj_diag) fprintf(stderr, "CJJOIN heap fc %u phase %d ret %08x\n", J.fc, sa2v_cj_phase, rd32(cj_mem + rd32((u8 *)cj_state + N_ESP)));
#endif
        sa2v_cj_join(cj_state, cj_mem, CJ_J_HEAP);
    }
}

#if !defined(__arm__)
/* verify (host): every page of the guest window except the main stack, hashed before the job, after it and after the inline original */
#define PG_LO 0x00400000u
#define PG_HI 0x0A000000u
#define NPG ((PG_HI - PG_LO) >> 12)
static uint64_t pgh[3][NPG];
static u8 *cj_snap;   /* SA2V_CJ_SNAP=1: a copy of the window after the job, to print the words that differ after the inline original */
static void page_hashes(const u8 *g, uint64_t *out) {
    for (uint32_t p = 0; p < NPG; p++) {
        const uint32_t a = PG_LO + (p << 12);
        if (a >= 0x02980000u && a < CJ_MAIN_TOP) { out[p] = 0; continue; }
        /* pages that hold the time / frame counters other host threads advance between the hashes (VERIFIED: CJDIFF words 0x17523AC / B0 / F0, 0x17694B4, 0x1AFEFA8 / B0 / B8) */
        if (a == 0x01752000u || a == 0x01769000u || a == 0x01AFE000u) { out[p] = 0; continue; }
        const uint64_t *w = (const uint64_t *)(g + a); uint64_t h = 1469598103934665603ull;
        for (int i = 0; i < 512; i++) h = (h ^ w[i]) * 1099511628211ull;
        out[p] = h;
    }
}
extern int (*volatile sa2v_preempt_filter)(void *);
static int dg_block(void *st) { (void)st; return 1; }
static int (*dg_pf)(void *);
static void dg_on(void) { dg_pf = sa2v_preempt_filter; sa2v_preempt_filter = dg_block; }
static void dg_off(void) { sa2v_preempt_filter = dg_pf; }
static u8 *dsnap;
/* undo the words the capture saw change (mode 5: the on-time run's effect is printed, then taken back) */
static void delta_undo(u8 *g) {
    for (uint32_t a = PG_LO; a < PG_HI; a += 4096) { if (a >= 0x02980000u && a < CJ_MAIN_TOP) continue; if (memcmp(dsnap + (a - PG_LO), g + a, 4096)) memcpy(g + a, dsnap + (a - PG_LO), 4096); }
}
static int delta_on(uint32_t fc) { return cj_dto >= 0 && (int)fc >= cj_dfrom && (int)fc <= cj_dto; }
static void delta_pre(const u8 *g) { if (!dsnap) dsnap = malloc(PG_HI - PG_LO); memcpy(dsnap, g + PG_LO, PG_HI - PG_LO); }
static void delta_post(const u8 *g, uint32_t fc, const char *tag) {
    for (uint32_t a = PG_LO; a < PG_HI; a += 4096) {
        if (a >= 0x02980000u && a < CJ_MAIN_TOP) continue;
        const u8 *o = dsnap + (a - PG_LO), *n = g + a;
        if (!memcmp(o, n, 4096)) continue;
        for (uint32_t k = 0; k < 4096; k += 4) if (memcmp(o + k, n + k, 4)) fprintf(stderr, "CJD %s fc %u %08x %08x -> %08x\n", tag, fc, a + k, rd32(o + k), rd32(n + k));
    }
}
#endif
/* verify (coll_job=2): post, wait, keep the job's results (both regions, the twins' logged stores with their new bytes, the private scratch
 * matrix slots), undo the job, run the inline original, compare: regions, every logged store, registers, x87 TOP / control word, the scratch
 * slots (job: private, inline: main's), and on the host every SA2V_CJ_FULLEVERY-th call every guest page outside the main stack (words in
 * main's scratch matrix slots compared through the private ones). The other guest threads are held (no preemption) while it runs, so the
 * page compare sees only the two runs of the pass. The inline original's result is kept. */
#define VJ_MAX 32768u   /* = the twins' log capacity (sa2v_jobtwin.c JT_LOG) */
/* verify-only buffers: allocated on the first verify call (they were 80 KB + 28 KB of bss for a mode only the host proofs use) */
static struct { uint32_t a[VJ_MAX], n[VJ_MAX]; u8 v[VJ_MAX][12]; u8 r1[R1_N], r2[R2_N], sl[0x30u * 8u]; } *vjb;
#define vj_a vjb->a
#define vj_n vjb->n
#define vj_v vjb->v
static void *cj_verify(void *state, uint32_t pc, void *memory, void *(*inl)(void *, uint32_t, void *)) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!vjb) { vjb = calloc(1, sizeof *vjb); if (!vjb) abort(); }
#if !defined(__arm__)
    const int full = cj_fullevery > 0 && (CS.calls % (uint32_t)cj_fullevery) == 0;
    dg_on();
#else
    const int full = 0; (void)full;
#endif
    static const int regs[8] = { N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP };
    uint32_t r0[8]; for (int i = 0; i < 8; i++) r0[i] = rd32(s + regs[i]);
    uint16_t cw0, sw0; memcpy(&cw0, s + N_CW, 2); memcpy(&sw0, s + N_SW, 2);
    const uint32_t mtop = rd32(g + 0x1A557FCu);
    /* the scratch slots above the top (dead: nothing reads them before writing, VERIFIED host 2026-11-15 SA2V_CJ_POISON) get the same
     * pattern on both sides, so the compare below sees exactly the slots each run wrote */
    const int sl_ok = mtop + 0x30u * 9u <= rd32(g + 0x2670588u) + 0x30u;
    if (sl_ok) for (uint32_t o = 0x30u; o < 0x30u * 9u; o += 4) { wr32(g + mtop + o, 0x7FC0DEADu ^ o); wr32(g + CJ_MS0 + o, 0x7FC0DEADu ^ o); }
    const uint32_t t = cj_post(state, g);
    CS.posts++;
    CS.wait_us += cj_wait(t);
    __atomic_store_n(&sa2v_cj_busy, 0u, __ATOMIC_SEQ_CST);
    cj_stats_job();
    if (J.aborted) {   /* (already undone by the worker) */
        CS.v_abort++; cj_count_abort(J.why);
        void *r = inl(state, pc, memory);
#if !defined(__arm__)
        dg_off();
#endif
        return r;
    }
    u8 *const r1 = vjb->r1, *const r2 = vjb->r2, *const sl = vjb->sl;   /* slots 1..8 above the post's top */
    memcpy(r1, g + R1_LO, R1_N); memcpy(r2, g + R2_LO, R2_N);
    memcpy(sl, g + CJ_MS0 + 0x30u, 0x30u * 8u);   /* the job's scratch slots above the post's top */
    const uint32_t nl = sa2v_jt_count(); uint32_t nv = 0;
    for (uint32_t i = 0; i < nl && nv < VJ_MAX; i++, nv++) { vj_a[nv] = sa2v_jt_addr(i, &vj_n[nv]); memcpy(vj_v[nv], g + vj_a[nv], vj_n[nv]); }
    CS.v_logged += nl;
#if !defined(__arm__)
    if (nl && cj_diag) for (uint32_t i = 0; i < nv && i < 40; i++) fprintf(stderr, "CJLOG fc %u %08x n %u\n", J.fc, vj_a[i], vj_n[i]);
#endif
#if !defined(__arm__)
    if (full) { if (!cj_snap) cj_snap = malloc(PG_HI - PG_LO); memcpy(cj_snap, g + PG_LO, PG_HI - PG_LO); }
#endif
    cj_undo(g);
    void *ret = inl(state, pc, memory);
    int br = memcmp(r1, g + R1_LO, R1_N) != 0 || memcmp(r2, g + R2_LO, R2_N) != 0;
    for (uint32_t i = 0; i < nv; i++) if (memcmp(vj_v[i], g + vj_a[i], vj_n[i])) br = 1;
    const int bs = sl_ok && memcmp(sl, g + mtop + 0x30u, 0x30u * 8u) != 0;
    uint32_t r1v[8]; for (int i = 0; i < 8; i++) r1v[i] = rd32(s + regs[i]);
    int bg = 0;
    for (int i = 0; i < 8; i++) { uint32_t e = r0[i]; if (regs[i] == N_EAX || regs[i] == N_EDX) e = 0; if (regs[i] == N_ESP) e += 4u; if (r1v[i] != e) bg = 1; }
    { uint16_t cw1, sw1; memcpy(&cw1, s + N_CW, 2); memcpy(&sw1, s + N_SW, 2); if (cw1 != cw0 || ((sw1 ^ sw0) & 0x3800u)) bg = 1; }
    int bp = 0;
#if !defined(__arm__)
    if (full) {
        CS.v_full++;
        const uint32_t slo = mtop + 0x30u, shi = mtop + 0x30u * CJ_MSN;   /* main's scratch slots: compared above through the private ones */
        for (uint32_t a = PG_LO; a < PG_HI; a += 4096) {
            if (a >= 0x02980000u && a < CJ_MAIN_TOP) continue;
            const u8 *x = cj_snap + (a - PG_LO), *y = g + a;
            if (!memcmp(x, y, 4096)) continue;
            for (uint32_t o = 0; o < 4096; o += 4) {
                const uint32_t w = a + o;
                if (w >= slo && w < shi) continue;
                if (memcmp(x + o, y + o, 4)) { if (bp++ < 8) fprintf(stderr, "COLLJOB verify word %08x job %08x inline %08x\n", w, rd32(x + o), rd32(y + o)); }
            }
        }
    }
    dg_off();
#endif
    if (bs && CS.v_slot++ < 4) fprintf(stderr, "COLLJOB verify: scratch slots differ (top %08x)\n", mtop);
    const int bad = br | bg | bs | (bp != 0);
    CS.v_reg += (uint32_t)br; CS.v_regs += (uint32_t)bg; CS.v_page += (uint32_t)(bp != 0); CS.v_slots += (uint32_t)bs;
    if (bad) CS.v_bad++; else CS.v_ok++;
    return ret;   /* the inline original's result is kept */
}

int sa2v_cj_call(void *state, uint32_t pc, void *memory, void *(*inl)(void *, uint32_t, void *), void **ret) {
    if (cj_nest) return 0;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
#if !defined(__arm__)
    if (!w_started) { const char *e = getenv("SA2V_CJ_CORE"); sa2v_cj_start(e ? atoi(e) : -1, 0, 20000); }
#endif
    CS.calls++;
    if (sa2v_cj_ticket) sa2v_cj_join(state, memory, CJ_J_SYNC);
#if !defined(__arm__)
    if (sa2v_coll_job == 4) {   /* host diagnostic: the inline original at the call, with the delta capture */
        const uint32_t fc = rd32(g + 0x174B03Cu); const int dl = rd32(g + rd32(s + N_ESP)) == CJ_SITE && delta_on(fc);
        if (dl) delta_pre(g);
        { static int sp = -1; if (sp < 0) { const char *e = getenv("SA2V_CJ_SPINUS"); sp = e ? atoi(e) : 0; }   /* host: extra main-thread time per tick (timing test) */
          if (sp) { const uint64_t t0 = sa2v_plat_mono_us(); while (sa2v_plat_mono_us() - t0 < (uint64_t)sp) cj_relax(); } }
        { static int ps = -1; if (ps < 0) { const char *e = getenv("SA2V_CJ_POISONSTACK"); ps = e ? atoi(e) : 0; }   /* host: poison the dead stack below ESP */
          if (ps) { const uint32_t e = rd32(s + N_ESP); for (uint32_t a = e - (uint32_t)ps; a < e; a += 4) wr32(g + a, 0x7FC0DEADu); } }
        { const uint64_t t0 = sa2v_plat_mono_us(); sa2v_cj_inpass = 1; *ret = inl(state, pc, memory); sa2v_cj_inpass = 0; CS.inl4_us += sa2v_plat_mono_us() - t0; CS.inl4_n++; }
        { static int pn = -1; if (pn < 0) { const char *e = getenv("SA2V_CJ_POISON"); pn = e ? atoi(e) : 0; }   /* host: poison the matrix slots above the top */
          if (pn) { const uint32_t top = rd32(g + 0x1A557FCu); for (uint32_t a = top + 0x30u; a < top + 0x30u + 0x30u * (uint32_t)pn && a + 4 <= rd32(g + 0x2670588u) + 0x30u; a += 4) wr32(g + a, 0x7FC0DEADu); } }
        if (dl) delta_post(g, fc, "inline");
        return 1;
    }
#endif
    const int why = cj_eligible(s, g);
    if (why >= 0) { CS.inl[why]++; return 0; }
    if (sa2v_coll_job == 2) { *ret = cj_verify(state, pc, memory, inl); return 1; }
#if !defined(__arm__)
    if (sa2v_coll_job == 5 && delta_on(rd32(g + 0x174B03Cu))) {   /* host diagnostic: the on-time result (printed, then undone), then the job as in mode 1 */
        u8 sv[SA2V_GLUE_STATE_BYTES]; memcpy(sv, s, sizeof sv);
        dg_on(); delta_pre(g); cj_nest = 1; inl(state, pc, memory); cj_nest = 0; delta_post(g, rd32(g + 0x174B03Cu), "ontime"); delta_undo(g); dg_off();
        memcpy(s, sv, sizeof sv);
    }
#endif
    const uint64_t t0 = sa2v_plat_mono_us();
    const uint32_t t = cj_post(state, g);
    CS.posts++;
    sa2v_heap_cj_hook = cj_heap_hook;
    __atomic_store_n(&sa2v_cj_ticket, t, __ATOMIC_RELEASE);
    cj_return_regs(s);
    CS.post_us += sa2v_plat_mono_us() - t0;
    *ret = memory;
    return 1;
}

void sa2v_colljob_dump(void (*out)(const char *)) {
    if (!sa2v_coll_job && !CS.calls) return;
    char b[2400]; int k = 0;
    const double n = CS.njobs ? (double)CS.njobs : 1.0, np = CS.posts ? (double)CS.posts : 1.0;
    k += snprintf(b + k, sizeof b - k, "COLLJOB mode %d core %d prio %d disp %d calls %u posts %u inline", sa2v_coll_job, C.core, C.prio, sa2v_cj_disp, CS.calls, CS.posts);
    for (int i = 0; i < 9; i++) k += snprintf(b + k, sizeof b - k, " %s %u", cj_inn[i], CS.inl[i]);
    k += snprintf(b + k, sizeof b - k, " | joins");
    for (int i = 0; i < CJ_NJ; i++) k += snprintf(b + k, sizeof b - k, " %s %u/%u", cj_jn[i], CS.joins[i], CS.waits[i]);
    k += snprintf(b + k, sizeof b - k, " (joined/waited) | aborts %u (late-in %u, %.1f us;", CS.aborts, CS.late_in, CS.aborts ? (double)CS.abort_us / CS.aborts : 0.0);
    for (int i = 0; i < 8 && CS.ab_n[i]; i++) k += snprintf(b + k, sizeof b - k, " %x:%u", CS.ab_why[i], CS.ab_n[i]);
    k += snprintf(b + k, sizeof b - k, ") | per job us: queue %.1f run %.1f post->join %.1f | main post %.1f wait %.1f"
                  " | verify ok %u bad %u (regions+logged %u regs %u slots %u pages %u of %u full; logged stores %u) aborted %u | window ok %u bad %u (in %u out %u) | main ESP min %08x"
                  " | twin stores %u logged %u log peak %u | fast %d calls %u fall %u | abort why",
                  (double)CS.lat_us / n, (double)CS.job_us / n, (double)CS.win_us / n,
                  (double)CS.post_us / np, (double)CS.wait_us / n, CS.v_ok, CS.v_bad, CS.v_reg, CS.v_regs, CS.v_slots, CS.v_page, CS.v_full, CS.v_logged, CS.v_abort,
                  CS.w_ok, CS.w_bad, CS.w_in, CS.w_out, cj_min_esp, sa2v_jt_stores, sa2v_jt_logged, sa2v_jt_peak(), sa2v_cj_fast, sa2v_jt_fast_calls, sa2v_jt_fast_fall);
    for (int i = 0; i < 8 && CS.ab_n[i]; i++) k += snprintf(b + k, sizeof b - k, " %x:%u", CS.ab_why[i], CS.ab_n[i]);
    k += snprintf(b + k, sizeof b - k, " | pipe steal %d steals %u (at list 0 %u) inline %.1f us each, worker skipped %u | pipe_prio %d cj_prio %d changes %u read back %d",
                  sa2v_pipe_steal, CS.steals, CS.steals0, CS.steals ? (double)CS.steal_us / CS.steals : 0.0, w_skipped, sa2v_pipe_prio, sa2v_pipe_cj_prio, cj_prio_changes, cj_prio_rb);
    { extern int sa2v_pipe_vj_prio __attribute__((weak)); extern unsigned sa2v_pipe_vj_changes __attribute__((weak)); extern volatile int sa2v_pipe_vj_rb __attribute__((weak));
      if (&sa2v_pipe_vj_prio) k += snprintf(b + k, sizeof b - k, " vj_prio %d changes %u read back %d", sa2v_pipe_vj_prio, sa2v_pipe_vj_changes, sa2v_pipe_vj_rb); }
#if !defined(__arm__)
    { extern uint64_t sa2v_cj_tn, sa2v_cj_tt, sa2v_cj_nn, sa2v_cj_nt, sa2v_cj_rt[8][8], sa2v_cj_rn[8][8];
      if (CS.inl4_n) k += snprintf(b + k, sizeof b - k, " | mode-4 inline pass %.1f us", (double)CS.inl4_us / CS.inl4_n);
      k += snprintf(b + k, sizeof b - k, " | worker responses: native %llu (%.0f cyc) twin %llu (%.0f cyc)", (unsigned long long)sa2v_cj_nn, sa2v_cj_nn ? (double)sa2v_cj_tn / sa2v_cj_nn : 0.0,
                    (unsigned long long)sa2v_cj_nt, sa2v_cj_nt ? (double)sa2v_cj_tt / sa2v_cj_nt : 0.0);
      for (int a = 0; a < 8; a++) for (int c = 0; c < 8; c++) if (sa2v_cj_rn[a][c] && k < (int)sizeof b - 40) k += snprintf(b + k, sizeof b - k, " (%d,%d):%llu/%.0f", a, c, (unsigned long long)sa2v_cj_rn[a][c], (double)sa2v_cj_rt[a][c] / sa2v_cj_rn[a][c]); }
#endif
    if (CS.ab_other) k += snprintf(b + k, sizeof b - k, " other:%u", CS.ab_other);
    out(b);
}
#if !defined(__arm__)
__attribute__((constructor)) static void cj_env(void) {
    const char *e = getenv("SA2V_COLL_JOB"); if (e) sa2v_coll_job = atoi(e);
    e = getenv("SA2V_CJ_MUT"); if (e) cj_mut = atoi(e);
    e = getenv("SA2V_CJ_FULLEVERY"); if (e) cj_fullevery = atoi(e);
    e = getenv("SA2V_CJ_DISP"); if (e) sa2v_cj_disp = atoi(e);
    e = getenv("SA2V_CJ_DIAG"); if (e) cj_diag = atoi(e);
    e = getenv("SA2V_CJ_FORCEABORT"); if (e) cj_force_abort = atoi(e);
    e = getenv("SA2V_CJ_JOINLIST"); if (e) sa2v_cj_join_list = atoi(e);
    e = getenv("SA2V_PIPE_STEAL"); if (e) sa2v_pipe_steal = atoi(e);
    e = getenv("SA2V_PIPE_PRIO"); if (e) sa2v_pipe_prio = atoi(e);
    e = getenv("SA2V_CJ_WDELAY_US"); if (e) cj_wdelay = atoi(e);
    e = getenv("SA2V_CJ_DELTA"); if (e) { cj_dfrom = atoi(e); const char *c = strchr(e, ','); cj_dto = c ? atoi(c + 1) : cj_dfrom; }
}
#endif
