/* Optional DISPLAY-pass callback attribution (sibling of sa2v_cpu_callbacks.c, which covers the OBJECT pass).
 * Diagnostic build only: Vita CMake -DSA2V_CPU_DISPLAY_PROFILE=ON (exclusive with SA2V_CPU_CALLBACK_PROFILE: both
 * define __wrap___remill_function_call and the sa2v_cpu_callbacks_start/dump hooks main.c calls), host
 * tools/profile/build_dispprof.sh (the display-loop objects' reference to __remill_function_call is renamed to
 * __remill_dispcall_prof, so only indirect calls made BY the display loops reach this file on the host).
 *
 * What is timed (VERIFIED by disassembly, tools/binan/dis.py): the display loops 0x46F920 (lists 1A5A254/1A5A258),
 * 0x470010 (the four main lists 1A5A25C..1A5A268, called once per viewport from 0x470840 / once from 0x4704B0), the
 * child walkers 0x46F970/0x46F9C0/0x46FA10/0x46FA60/0x46FAB0 and the delayed-slot loops inside 0x470010, plus the
 * sorted display 0x470D20. Each does `mov eax,[esi+SLOT]; push esi; call eax`, SLOT = 0x14 DisplaySub, 0x1C..0x30
 * DisplaySub_Delayed1..6 (SA2 mod-loader ObjectMaster). The wrapper reads the task from [ESP+4] (the pushed ESI) and
 * finds the slot whose pointer equals the call target; a return address outside the loops' ranges is forwarded
 * untouched. Guest registers/stack/return value are never modified: the real dispatcher runs the callback.
 *
 * Per (callback, slot): calls, sampled wall us (inclusive; may include scheduler/GPU waits), max us, D3D draws
 * issued inside (front-end stats.draws + draws_up delta: vertex-buffer and UP draws, every path including the native
 * chunkdraw), and the distance from player 0 (EntityData1 at *0x1DEA6C0, position +0x14) to the task's Data1
 * position (+0x14) when both exist: far_calls counts callbacks run with the entity > DISP_FAR units away.
 * Host: every call timed, report every SA2V_DISP_EVERY display frames (default 300) after SA2V_DISP_FROM (60).
 * Vita: run.cfg display_sample=N (default 8: time 1/N, counts/draws exact), report in the shutdown CPUDISP lines;
 * frames and the display-pass total come from cpu_sections=1 (sa2v_cpu_sections.c).
 *
 * PHASES (2026-10-28; on by default, run.cfg display_sample=1000+N turns them off = the old sampled-only mode with 1/N):
 * exclusive wall time + draws of the display pass's top-level pieces OUTSIDE the task callbacks, so callbacks + phases
 * + residual = the pass. Each owner switch reads the clock once (telescoping sums: exact totals whatever the clock's
 * resolution); in phase mode every callback is timed (its entry/exit switches are its timer). A phase is charged only
 * when the function is called from the listed return address (VERIFIED by disassembly of the call sites):
 *   rstate  0x42C030 render-state reset (COM SetRenderState)  from the roots 0x4704B0 / 0x470840
 *   shadows 0x46FBC0 TaskDisplayShadows (shadow masks, disp_shad of every task: their callbacks are inside it)
 *   walk    0x470010 the display-list walk itself (+ child walkers 0x46F920..0x46FAB0), callbacks excluded
 *   sorted  0x470D20 sorted display (malloc + distance sort of a list; its Delayed2 callbacks at 0x471118 are now counted)
 *   enqueue 0x492F60 per-task "queue Delayed2 by depth" (from 0x470175, when the draw queue capacity [1A5A3D0] != 0)
 *   qsort   0x493A90 draw-queue flush, first part: cocktail sort of the [1A5A3CC] entries by depth (x87 compares)
 *   qlight  0x487060 called once by the flush (eax=2) between the sort and the draws
 *   qdraw   0x493A90 rest: per entry fog toggle, matrix copy, the queued model draws (0x42B5A0/0x494890/0x494980),
 *           i.e. the translucent/depth-sorted models the callbacks queued, drawn here, outside their callbacks
 *   fade    0x4785A0 screen fade/colour quad (from 0x4702BB, between the Delayed3 and Delayed4 lists)
 *   quads   0x77F7F0 2D quads from the roots ([174BA6C] set: four rectangles)
 *   fog     0x420510 fog set from the roots and from the flush (per-entry fog on/off)
 *   cb      task display callbacks of the loops (table below);  qcb: callbacks run by the flush (0x493C22/0x493C48:
 *           queued function, 0x493CB1: a queued task's Delayed2, 0x493A6A: its children), listed with slot "queued"
 *   root    (host only) the roots' own code (COM Get/SetRenderState, viewport loop); on the Vita it is in the residual
 * Host: the phase functions are copies renamed dpf_* (build_dispprof.sh), sub_* here; Vita: CMake --wrap=sub_* (same
 * list, poc/sa2v-vita/CMakeLists.txt SA2V_CPU_DISPLAY_PROFILE block). */
#include "sa2v_cpu_sections.h"
#include "sa2v_plat.h"
#include "sa2v_rt.h"
#include "sa2v_d3d9.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__arm__)
#define DISP_ESP VITA_ESP
#define DISP_HOST 0
void *__real___remill_function_call(void *, uint32_t, void *);
#define REAL_CALL __real___remill_function_call
#define WRAP_CALL __wrap___remill_function_call
#else
#define DISP_ESP HOST_ESP
#define DISP_HOST 1
void *__remill_function_call(void *, uint32_t, void *);
#define REAL_CALL __remill_function_call
#define WRAP_CALL __remill_dispcall_prof
#endif

sa2v_d3d9 *sa2v_d3d9_of(sa2v_rt *rt);
extern sa2v_rt *g_rtp __attribute__((weak));   /* host harness only */

enum { NSLOT = 1024, NSLOTS = 7 };
#define DISP_FAR 2500.0f
typedef struct {
    uint32_t target, slot, calls, samples, us, max_us, draws, far_calls, main, queued;   /* main: the task's MainSub (+0x10), names the object; queued: draw-queue entries it added */
    float dist_sum;
} disp_stat;
static disp_stat stats[NSLOT];
static unsigned active, depth, nested, overflow, unknown_slot, sample_mask = DISP_HOST ? 0u : 7u;
static uint32_t rng = 0x2545F491u;
#if DISP_HOST
static uint32_t cur_target;   /* the display callback in flight (host split timers) */
#endif
#if DISP_HOST
static unsigned root_calls, root_us;   /* host: own display-root wrappers (the Vita reads the cpu_sections snapshot) */
#endif
static unsigned calls0, us0, draws0;
enum { SLOT_QUEUED = NSLOTS, SLOT_UNKNOWN = NSLOTS + 1 };
static const char *const slot_name[NSLOTS + 2] = {"display", "delayed1", "delayed2", "delayed3", "delayed4", "delayed5", "delayed6", "queued", "?"};
static const uint32_t slot_off[NSLOTS] = {0x14, 0x1C, 0x20, 0x24, 0x28, 0x2C, 0x30};

static uint32_t read32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static float readf(const void *p) { float v; memcpy(&v, p, 4); return v; }
static int guest_ptr(uint32_t a) { return a - 0x00010000u < 0x0C000000u - 0x00010000u; }
static sa2v_rt *rt_of(void) { sa2v_rt *rt = sa2v_rt_current(); if (!rt && &g_rtp) rt = g_rtp; return rt; }
static uint32_t draws_now(void) {
    sa2v_rt *rt = rt_of(); sa2v_d3d9 *d = rt ? sa2v_d3d9_of(rt) : NULL;
    return d ? d->stats.draws + d->stats.draws_up : 0u;
}
/* Return addresses of the display callbacks' indirect calls. 1 = the display loops (every `call eax` of 0x46F920 and the
 * child walkers up to 0x46FB00, of 0x470010, and the sorted display's Delayed2 call 0x471118; the shadow walkers
 * 0x46FB00/0x46FB50 and the shadow pass 0x46FBC0 are not callbacks here: they are inside the "shadows" phase);
 * 2 = the draw-queue flush 0x493A90 (queued function 0x493C20/0x493C46, queued task's Delayed2 0x493CB1) and its child
 * walker 0x493A50 (0x493A6A). 0 = anything else (forwarded untouched). */
static unsigned callback_class(uint32_t ret) {
    if ((ret - 0x46F920u < 0x46FB00u - 0x46F920u) || (ret - 0x470010u < 0x4704B0u - 0x470010u) || ret == 0x0047111Au) return 1;
    if (ret == 0x00493C22u || ret == 0x00493C48u || ret == 0x00493CB3u || ret == 0x00493A6Cu) return 2;
    return 0;
}

/* ---- phases: exclusive owner accounting (see the header) ---- */
enum { PH_ROOT, PH_RSTATE, PH_SHADOW, PH_WALK, PH_SORTED, PH_ENQ, PH_QSORT, PH_QLIGHT, PH_QDRAW, PH_FADE, PH_QUAD, PH_FOG,
       PH_CB, PH_QCB, NPH };
static const char *const ph_name[NPH] = {
    "root 0x470840/0x4704B0 own code (host)", "rstate 0x42C030 render-state reset", "shadows 0x46FBC0 TaskDisplayShadows",
    "walk 0x470010 list walk (no callbacks)", "sorted 0x470D20 sorted display", "enqueue 0x492F60 queue tasks by depth",
    "qsort 0x493A90 queue sort", "qlight 0x487060 (flush, eax=2)", "qdraw 0x493A90 queued model draws",
    "fade 0x4785A0 screen fade quad", "quads 0x77F7F0 root 2D quads", "fog 0x420510 fog set",
    "cb task display callbacks", "qcb callbacks run by the flush"};
static int phases_on = 1;
volatile unsigned sa2v_disp_ph = NPH;         /* owner now (NPH: none, outside the display pass); read by the sampler / dispcount (DSAMP) */
#define ph_cur sa2v_disp_ph
volatile uint32_t sa2v_disp_target;           /* the display callback in flight (outermost; 0 = none) */
volatile uint32_t sa2v_disp_root;             /* its index in the root table below (1-based; 0 = none) */
#define DISP_ROOTS 64u
static struct { uint32_t target, slot, main; } roots[DISP_ROOTS];
static unsigned nroots;
static uint32_t root_index(uint32_t target, uint32_t slot, uint32_t main_sub) {
    for (unsigned i = 0; i < nroots; i++) if (roots[i].target == target && roots[i].slot == slot) return i + 1u;
    if (nroots >= DISP_ROOTS) return DISP_ROOTS;
    roots[nroots].target = target; roots[nroots].slot = slot; roots[nroots].main = main_sub;
    return ++nroots;
}
/* DSAMP report helper: root table entry i (1-based): returns 0 when empty */
int sa2v_cpu_display_root(unsigned i, uint32_t *target, const char **slot, uint32_t *main_sub) {
    if (i == 0 || i > nroots) return 0;
    *target = roots[i - 1].target; *slot = roots[i - 1].slot < NSLOTS + 2 ? slot_name[roots[i - 1].slot] : "?"; *main_sub = roots[i - 1].main; return 1;
}
const char *sa2v_cpu_display_phase_name(unsigned ph) { return ph < NPH ? ph_name[ph] : "outside the display pass"; }
unsigned sa2v_cpu_display_nph(void) { return NPH; }
static uint32_t root_calls_t[DISP_ROOTS + 1], root_us_t[DISP_ROOTS + 1];   /* dsamp light mode: inclusive time of each root's callbacks (two clock reads per callback) */
int sa2v_cpu_display_root_time(unsigned i, uint32_t *calls, uint32_t *us) { if (i > nroots) return 0; *calls = root_calls_t[i]; *us = root_us_t[i]; return 1; }
void sa2v_cpu_display_root_time_reset(void) { memset(root_calls_t, 0, sizeof root_calls_t); memset(root_us_t, 0, sizeof root_us_t); }
static uint64_t ph_t, ph_us[NPH];
#define DISP_QCOUNT 0x01A5A3CCu           /* draw-queue entry count (int), reset to 0 by the flush 0x493A90 */
static uint32_t ph_d, ph_draws[NPH], ph_calls[NPH], q_entries, q_max, q_flushes, q_left;
int sa2v_disp_light;   /* run.cfg dsamp=1: owner tracking only, no timers / draw counts (the 1 ms sampler does the timing: sa2v_disp_ph, sa2v_disp_root) */
static uint64_t ph_nsw;   /* chao-diag: owner switches (each = one clock read + one draw-counter read) while active */
static double ph_c_sw = -1.0;   /* chao-diag: calibrated cost of one switch, us */
static uint64_t ph_switch(unsigned to) {      /* charge the time and draws since the last switch to the owner, then switch */
    if (sa2v_disp_light) { ph_cur = to; return 0; }
    ph_nsw++;
    const uint64_t now = sa2v_plat_mono_us();
    const uint32_t d = draws_now();
    if (ph_cur < NPH) { ph_us[ph_cur] += now - ph_t; ph_draws[ph_cur] += d - ph_d; }
    ph_t = now; ph_d = d; ph_cur = to;
    return now;
}
typedef struct { uint32_t fn, ret; unsigned char ph; } ph_site;
static const ph_site ph_sites[] = {
    {0x42C030u, 0x4704B9u, PH_RSTATE}, {0x42C030u, 0x47084Eu, PH_RSTATE},
    {0x46FBC0u, 0x470513u, PH_SHADOW}, {0x46FBC0u, 0x4708A8u, PH_SHADOW},
    {0x470010u, 0x470518u, PH_WALK},   {0x470010u, 0x4708B5u, PH_WALK},
    {0x470D20u, 0x4700DEu, PH_SORTED}, {0x470D20u, 0x4701C2u, PH_SORTED},
    {0x492F60u, 0x47017Au, PH_ENQ},    {0x493A90u, 0x470193u, PH_QSORT}, {0x487060u, 0x493B24u, PH_QLIGHT},
    {0x4785A0u, 0x4702C0u, PH_FADE},
    {0x77F7F0u, 0x47064Du, PH_QUAD}, {0x77F7F0u, 0x4706DDu, PH_QUAD}, {0x77F7F0u, 0x47076Bu, PH_QUAD}, {0x77F7F0u, 0x4707F9u, PH_QUAD},
    {0x77F7F0u, 0x47092Au, PH_QUAD}, {0x77F7F0u, 0x4709BBu, PH_QUAD}, {0x77F7F0u, 0x470A4Au, PH_QUAD}, {0x77F7F0u, 0x470AD9u, PH_QUAD},
    {0x420510u, 0x47054Cu, PH_FOG}, {0x420510u, 0x470833u, PH_FOG}, {0x420510u, 0x493BD1u, PH_FOG}, {0x420510u, 0x493C9Au, PH_FOG},
};
typedef void *(*lifted_fn)(void *, uint32_t, void *);
static void *phase_call(lifted_fn real, uint32_t fn, void *s, uint32_t pc, void *g) {
    if (!phases_on || !__atomic_load_n(&active, __ATOMIC_ACQUIRE) || depth) return real(s, pc, g);
    const uint32_t ret = read32((uint8_t *)g + read32((uint8_t *)s + DISP_ESP));
    unsigned ph = NPH;
    for (unsigned k = 0; k < sizeof ph_sites / sizeof ph_sites[0]; k++)
        if (ph_sites[k].ret == ret && ph_sites[k].fn == fn) { ph = ph_sites[k].ph; break; }
    if (ph == NPH) return real(s, pc, g);
    if (ph == PH_QSORT) {   /* entries in the draw queue now (int at 0x1A5A3CC) */
        const uint32_t n = read32((uint8_t *)g + DISP_QCOUNT);
        q_entries += n; q_flushes++; if (n > q_max) q_max = n;
    }
    ph_calls[ph]++;
    const unsigned prev = ph_cur;
    ph_switch(ph);
    void *r = real(s, pc, g);
    ph_switch(ph == PH_QLIGHT ? PH_QDRAW : prev);   /* the flush's rest after 0x487060 = its draws */
    if (ph == PH_WALK) q_left += read32((uint8_t *)g + DISP_QCOUNT);   /* queued after the flush (later delayed lists) */
    return r;
}

void sa2v_cpu_display_sample(unsigned n) {   /* run.cfg display_sample=N; N >= 1000: phases off, sample 1/(N-1000) */
    if (n >= 1000u) { phases_on = 0; n -= 1000u; }
    sample_mask = n ? n - 1u : 0u;
}
static void ph_calibrate(void) {   /* chao-diag: cost of the profiler's own primitives on this machine, measured not assumed */
    if (ph_c_sw >= 0.0) return;
    volatile uint32_t sink = 0; const int N = 4096;
    uint64_t t0 = sa2v_plat_mono_us();
    for (int i = 0; i < N; i++) sink += (uint32_t)sa2v_plat_mono_us();
    const uint64_t t1 = sa2v_plat_mono_us();
    for (int i = 0; i < N; i++) sink += draws_now();
    const uint64_t t2 = sa2v_plat_mono_us();
    (void)sink;
    ph_c_sw = (double)(t2 - t0) / N;   /* clock read + draws_now(), us */
    (void)t1;
}
void sa2v_cpu_callbacks_start(void) {   /* the hook main.c calls at the prof_from reset (same name as the OBJECT profiler's) */
    if (__atomic_load_n(&active, __ATOMIC_RELAXED)) return;
    ph_calibrate(); ph_nsw = 0;
#if !DISP_HOST
    sa2v_cpu_display_snapshot(&calls0, &us0);
#endif
    draws0 = draws_now();
    __atomic_store_n(&active, 1u, __ATOMIC_RELEASE);
}

void *WRAP_CALL(void *s, uint32_t target, void *g) {
    if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE)) return REAL_CALL(s, target, g);
    const uint32_t esp = read32((uint8_t *)s + DISP_ESP);
    const uint32_t ret = read32((uint8_t *)g + esp);
    const unsigned cls = callback_class(ret);
    if (!cls) return REAL_CALL(s, target, g);
    if (depth++) {   /* a display callback that runs another task's display slot: counted inside its outer one */
        __atomic_fetch_add(&nested, 1u, __ATOMIC_RELAXED);
        void *r = REAL_CALL(s, target, g);
        --depth;
        return r;
    }
    const uint32_t task = read32((uint8_t *)g + esp + 4u);
    const int task_ok = guest_ptr(task);   /* the flush passes a queued function's own argument: not always a task */
    uint32_t slot = cls == 2 ? SLOT_QUEUED : SLOT_UNKNOWN;
    if (task_ok) for (uint32_t k = 0; k < NSLOTS; k++) if (read32((uint8_t *)g + task + slot_off[k]) == target) { slot = k; break; }
    if (sa2v_disp_light) {   /* DSAMP: owner + root tracking only */
        const unsigned prev = ph_cur;
        ph_cur = cls == 2 ? PH_QCB : PH_CB;
        const uint32_t ri = root_index(target, slot, task_ok ? read32((uint8_t *)g + task + 0x10u) : 0u);
        sa2v_disp_root = ri; sa2v_disp_target = target;
        const uint64_t lt0 = sa2v_plat_mono_us();
        void *r = REAL_CALL(s, target, g);
        if (ri <= DISP_ROOTS) { root_calls_t[ri]++; root_us_t[ri] += (uint32_t)(sa2v_plat_mono_us() - lt0); }
        sa2v_disp_target = 0; sa2v_disp_root = 0; ph_cur = prev;
        --depth;
        return r;
    }
    if (slot == SLOT_UNKNOWN) __atomic_fetch_add(&unknown_slot, 1u, __ATOMIC_RELAXED);
    disp_stat *p = NULL;
    const unsigned hash = ((target * 16u + slot) * 2654435761u) >> 22;
    for (unsigned k = 0; k < NSLOT; k++) {
        disp_stat *q = &stats[(hash + k) & (NSLOT - 1)];
        const uint32_t key = __atomic_load_n(&q->target, __ATOMIC_RELAXED);
        if ((key == target && q->slot == slot) || !key) {
            if (!key) { q->slot = slot; q->main = task_ok ? read32((uint8_t *)g + task + 0x10u) : 0u; __atomic_store_n(&q->target, target, __ATOMIC_RELAXED); }
            p = q; break;
        }
    }
    if (!p) { __atomic_fetch_add(&overflow, 1u, __ATOMIC_RELAXED); void *r = REAL_CALL(s, target, g); --depth; return r; }
    __atomic_fetch_add(&p->calls, 1u, __ATOMIC_RELAXED);
    sa2v_disp_root = root_index(target, slot, p->main); sa2v_disp_target = target;
#if DISP_HOST
    if (target == 0x492970u && p->calls == 1u) {   /* the land table display: [task+4C] = LandTable, int16 COLCount at +0, far distance at +0xC */
        const uint32_t lt = read32((uint8_t *)g + task + 0x4Cu);
        if (lt) fprintf(stderr, "CPUDISP landtable %#x: %u COL entries, draw distance %.0f\n", lt, read32((uint8_t *)g + lt) & 0xFFFFu, readf((uint8_t *)g + lt + 0xCu));
    }
#endif
    const uint32_t d0 = draws_now(), q0 = read32((uint8_t *)g + DISP_QCOUNT);
    if (task_ok) {   /* distance player -> this task's entity (both optional) */
        const uint32_t player = read32((uint8_t *)g + 0x1DEA6C0u), ent = read32((uint8_t *)g + task + 0x34u);
        if (player && guest_ptr(ent) && ent != player) {
            const float dx = readf((uint8_t *)g + ent + 0x14u) - readf((uint8_t *)g + player + 0x14u);
            const float dy = readf((uint8_t *)g + ent + 0x18u) - readf((uint8_t *)g + player + 0x18u);
            const float dz = readf((uint8_t *)g + ent + 0x1Cu) - readf((uint8_t *)g + player + 0x1Cu);
            const float dist = sqrtf(dx * dx + dy * dy + dz * dz);
            if (dist == dist && dist < 1e7f) { p->dist_sum += dist; if (dist > DISP_FAR) p->far_calls++; }
        }
    }
    int sampled;
    uint64_t t0;
    unsigned prev_ph = NPH;
    if (phases_on) {   /* the owner switches are the timer: every call timed */
        const unsigned ph = cls == 2 ? PH_QCB : PH_CB;
        ph_calls[ph]++; prev_ph = ph_cur; t0 = ph_switch(ph); sampled = 1;
    } else {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        sampled = !(rng & sample_mask);
        t0 = sampled ? sa2v_plat_mono_us() : 0;
    }
#if DISP_HOST
    cur_target = target;
#endif
    void *r = REAL_CALL(s, target, g);
#if DISP_HOST
    cur_target = 0;
#endif
    if (sampled) {
        const uint32_t dt = (uint32_t)((phases_on ? ph_switch(prev_ph) : sa2v_plat_mono_us()) - t0);
        __atomic_fetch_add(&p->samples, 1u, __ATOMIC_RELAXED);
        __atomic_fetch_add(&p->us, dt, __ATOMIC_RELAXED);
        if (dt > p->max_us) p->max_us = dt;
    }
    __atomic_fetch_add(&p->draws, draws_now() - d0, __ATOMIC_RELAXED);
    { const int32_t dq = (int32_t)(read32((uint8_t *)g + DISP_QCOUNT) - q0); if (dq > 0) p->queued += (uint32_t)dq; }
    sa2v_disp_target = 0; sa2v_disp_root = 0;
    --depth;
    return r;
}

/* Report: totals, then the top entries by estimated inclusive time. Static scratch (the Vita watchdog stack is 16 KB). */
void sa2v_cpu_callbacks_dump(void (*sink)(const char *)) {
    if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE)) return;
    static disp_stat snap[NSLOT];
    static uint64_t est[NSLOT];
    uint64_t total_est = 0; unsigned total_calls = 0, total_samples = 0, total_draws = 0, n = 0;
    for (unsigned i = 0; i < NSLOT; i++) {
        snap[i] = stats[i];
        est[i] = snap[i].samples ? (uint64_t)snap[i].us * snap[i].calls / snap[i].samples : 0;
        if (snap[i].target) { n++; total_calls += snap[i].calls; total_samples += snap[i].samples; total_draws += snap[i].draws; total_est += est[i]; }
    }
    unsigned frames, pass_us;
#if DISP_HOST
    frames = root_calls; pass_us = root_us;
#else
    { unsigned c, u; sa2v_cpu_display_snapshot(&c, &u); frames = c - calls0; pass_us = u - us0; }
#endif
    const unsigned all_draws = draws_now() - draws0;
    const double nf = frames ? (double)frames : 1.0;
    char line[400];
    snprintf(line, sizeof line, "CPUDISP display frames %u pass %u us (%.2f ms/frame, cpu_sections) draws %.1f/frame; callbacks %u entries calls %u (%.1f/frame) samples %u (1/%u) est %llu us (%.2f ms/frame = %.0f%% of the pass) draws %.1f/frame; nested %u overflow %u unknown_slot %u",
             frames, pass_us, pass_us / nf / 1000.0, all_draws / nf, n, total_calls, total_calls / nf, total_samples, sample_mask + 1u,
             (unsigned long long)total_est, total_est / nf / 1000.0, pass_us ? 100.0 * (double)total_est / pass_us : 0.0, total_draws / nf,
             nested, overflow, unknown_slot);
    sink(line);
    for (unsigned rank = 0; rank < 40; rank++) {
        unsigned best = NSLOT;
        for (unsigned i = 0; i < NSLOT; i++) if (snap[i].target && (best == NSLOT || est[i] > est[best])) best = i;
        if (best == NSLOT) break;
        disp_stat *p = &snap[best];
        snprintf(line, sizeof line, "CPUDISP %2u %#08x %-8s main %#08x est %7.3f ms/frame %5.1f%% calls %6.2f/frame %7.1f us/call max %6u draws %6.2f/frame (%5.1f/call) dist avg %6.0f far %4.1f%% queued %5.2f/frame",
                 rank + 1, p->target, slot_name[p->slot < NSLOTS + 2 ? p->slot : SLOT_UNKNOWN], p->main, est[best] / nf / 1000.0,
                 pass_us ? 100.0 * (double)est[best] / pass_us : 0.0, p->calls / nf, p->samples ? (double)p->us / p->samples : 0.0, p->max_us,
                 p->draws / nf, p->calls ? (double)p->draws / p->calls : 0.0, p->calls ? p->dist_sum / p->calls : 0.0,
                 p->calls ? 100.0 * p->far_calls / p->calls : 0.0, p->queued / nf);
        sink(line); p->target = 0;
    }
    if (!phases_on) return;
    uint64_t ph_sum = 0; uint32_t ph_dsum = 0;
    for (unsigned k = 0; k < NPH; k++) { ph_sum += ph_us[k]; ph_dsum += ph_draws[k]; }
    snprintf(line, sizeof line, "CPUDISP phases (exclusive wall, callbacks excluded): sum %.3f ms/frame = %.1f%% of the pass; residual %.3f ms/frame (%s); draws in phases %.1f/frame, outside them %.1f/frame; draw queue %.1f entries/flush (max %u, %.2f flushes/frame, %.1f/frame still queued after the walk)",
             ph_sum / nf / 1000.0, pass_us ? 100.0 * (double)ph_sum / pass_us : 0.0, ((double)pass_us - (double)ph_sum) / nf / 1000.0,
             DISP_HOST ? "host: profiler wrappers" : "Vita: root own code + COM calls + cpu_sections wrapper + profiler",
             ph_dsum / nf, (all_draws - ph_dsum) / nf, q_flushes ? (double)q_entries / q_flushes : 0.0, q_max, q_flushes / nf, q_left / nf);
    sink(line);
    {   /* profiler cost: switches x calibrated cost (a floor: the per-callback hash/distance/stat code is not in it) */
        const double sw = (double)ph_nsw / nf;
        snprintf(line, sizeof line, "CPUDISP overhead: %.1f owner switches/frame x %.3f us (calibrated clock read + draw counter) = %.3f ms/frame charged inside the owners' times (floor; pass %.3f ms/frame)",
                 sw, ph_c_sw, sw * ph_c_sw / 1000.0, pass_us / nf / 1000.0);
        sink(line);
    }
    for (unsigned k = 0; k < NPH; k++) {
        if (!ph_calls[k] && !ph_us[k]) continue;
        snprintf(line, sizeof line, "CPUDISP phase %-40s %7.3f ms/frame %5.1f%% calls %7.2f/frame %7.1f us/call draws %7.2f/frame",
                 ph_name[k], ph_us[k] / nf / 1000.0, pass_us ? 100.0 * (double)ph_us[k] / pass_us : 0.0, ph_calls[k] / nf,
                 ph_calls[k] ? (double)ph_us[k] / ph_calls[k] : 0.0, ph_draws[k] / nf);
        sink(line);
    }
}

#if DISP_HOST
/* Host display roots (lifted copies renamed dpf_*): count frames and the inclusive pass time; report periodically. */
void *dpf_4704b0(void *, uint32_t, void *);
void *dpf_470840(void *, uint32_t, void *);
static void host_sink(const char *l) { fprintf(stderr, "%s\n", l); }
void sa2v_cpu_display_host_extra(void (*sink)(const char *));
static void *host_root(void *(*fn)(void *, uint32_t, void *), void *s, uint32_t pc, void *g) {
    static unsigned seen, from = ~0u, every;
    if (from == ~0u) { from = getenv("SA2V_DISP_FROM") ? (unsigned)atoi(getenv("SA2V_DISP_FROM")) : 60u; every = getenv("SA2V_DISP_EVERY") ? (unsigned)atoi(getenv("SA2V_DISP_EVERY")) : 300u; if (getenv("SA2V_DISP_SAMPLE")) sa2v_cpu_display_sample((unsigned)atoi(getenv("SA2V_DISP_SAMPLE"))); }
    if (++seen == from) sa2v_cpu_callbacks_start();
    if (!active) return fn(s, pc, g);
    const unsigned prev = ph_cur;
    const uint64_t t0 = phases_on ? ph_switch(PH_ROOT) : sa2v_plat_mono_us();
    void *r = fn(s, pc, g);
    root_us += (unsigned)((phases_on ? ph_switch(prev) : sa2v_plat_mono_us()) - t0); root_calls++;
    if (every && root_calls % every == 0) {
        fprintf(stderr, "CPUDISP report after %u display frames since frame %u (HOST, inclusive wall, cumulative)\n", root_calls, from);
        sa2v_cpu_callbacks_dump(host_sink);
        sa2v_cpu_display_host_extra(host_sink);
    }
    return r;
}
void *sub_4704b0(void *s, uint32_t pc, void *g) { return host_root(dpf_4704b0, s, pc, g); }
/* Host split of the land table display: time its model draws (0x42B5A0, the GC/chunk model entry; native copy renamed
 * dpf_42b5a0 by build_dispprof.sh) so callback time minus this = the traversal/culling of the COL entries. */
void *dpf_42b5a0(void *, uint32_t, void *);
static unsigned lt_draw_calls, lt_draw_us, lt_depth, lt_calls_lt, lt_us_lt, q_draw_calls, q_draw_us;
void *sub_42b5a0(void *s, uint32_t pc, void *g) {
    if (!active || lt_depth) return dpf_42b5a0(s, pc, g);
    lt_depth = 1;
    const uint64_t t0 = sa2v_plat_mono_us();
    void *r = dpf_42b5a0(s, pc, g);
    const unsigned dt = (unsigned)(sa2v_plat_mono_us() - t0);
    lt_draw_us += dt; lt_draw_calls++;
    if (cur_target == 0x492970u) { lt_us_lt += dt; lt_calls_lt++; }
    if (ph_cur == PH_QDRAW) { q_draw_us += dt; q_draw_calls++; }
    lt_depth = 0;
    return r;
}
void sa2v_cpu_display_host_extra(void (*sink)(const char *)) {
    char line[400];
    snprintf(line, sizeof line, "CPUDISP model draws 0x42B5A0: all callers %.1f calls/frame %.3f ms/frame (%.1f us/call); inside the land table display 0x492970: %.1f calls/frame %.3f ms/frame (the rest of that callback = COL traversal/culling/setup); queued models drawn by the flush (qdraw): %.1f calls/frame %.3f ms/frame",
             root_calls ? (double)lt_draw_calls / root_calls : 0.0, root_calls ? lt_draw_us / 1000.0 / root_calls : 0.0, lt_draw_calls ? (double)lt_draw_us / lt_draw_calls : 0.0,
             root_calls ? (double)lt_calls_lt / root_calls : 0.0, root_calls ? lt_us_lt / 1000.0 / root_calls : 0.0,
             root_calls ? (double)q_draw_calls / root_calls : 0.0, root_calls ? q_draw_us / 1000.0 / root_calls : 0.0);
    sink(line);
}
void *sub_470840(void *s, uint32_t pc, void *g) { return host_root(dpf_470840, s, pc, g); }
#endif

/* Phase functions (list in the header). Host: lifted copies renamed dpf_* by build_dispprof.sh; Vita: --wrap=sub_*
 * (poc/sa2v-vita/CMakeLists.txt). Keep the three lists equal. */
#if DISP_HOST
#define DISP_PHASE(va) \
    void *dpf_##va(void *, uint32_t, void *); \
    void *sub_##va(void *s, uint32_t pc, void *g) { return phase_call(dpf_##va, 0x##va##u, s, pc, g); }
#else
#define DISP_PHASE(va) \
    void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { return phase_call(__real_sub_##va, 0x##va##u, s, pc, g); }
#endif
DISP_PHASE(42c030)
DISP_PHASE(46fbc0)
DISP_PHASE(470010)
DISP_PHASE(470d20)
DISP_PHASE(492f60)
DISP_PHASE(493a90)
DISP_PHASE(487060)
DISP_PHASE(4785a0)
#if !DISP_HOST
extern void sa2v_chaoui_flush(void *state, void *memory) __attribute__((weak));
void *__real_sub_77f7f0(void *, uint32_t, void *);
void *__wrap_sub_77f7f0(void *s, uint32_t pc, void *g) {
    if (&sa2v_chaoui_flush) sa2v_chaoui_flush(s, g);
    return phase_call(__real_sub_77f7f0, 0x77f7f0u, s, pc, g);
}
#else
DISP_PHASE(77f7f0)
#endif
DISP_PHASE(420510)
