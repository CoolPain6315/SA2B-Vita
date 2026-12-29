/* Low-frequency CPU pass timers for Vita profiling. GNU --wrap keeps the original functions intact.
 * These are inclusive wall times on the game thread (including scheduler/renderer waits), not CPU counters.
 * Counts/totals are independent relaxed atomic words so the watchdog can sample without stopping gameplay.
 * Unsigned differences handle the microsecond total wrapping after ~71 minutes. */
#include "sa2v_cpu_sections.h"
#include "sa2v_pmu.h"
#include "sa2v_plat.h"
#include "sa2v_guestcall.h"
#include <stdint.h>
#include <stdio.h>

int sa2v_cpu_sections;
#ifdef SA2V_TICKPROF   /* diagnostic build (sa2v_tickprof.c, run.cfg tickprof=1): every pass wrapper below hands over to the tick profiler first */
#include "sa2v_tickprof.h"
#define TP_HOOK(section, fn) if (__builtin_expect(sa2v_tickprof, 0)) return sa2v_tp_sect(section, fn, s, pc, g);
#else
#define TP_HOOK(section, fn)
#endif
/* frametrace (sa2v_frametrace.c, run.cfg frametrace=N): stage-frame entry and display-pass timestamps */
extern int sa2v_frametrace;
void sa2v_ft_stage_enter(void);
void sa2v_ft_disp(int leave);
/* TEST ONLY (run.cfg diag_nodisp=1, default 0 = off): the display pass 0x4704B0 / 0x470840 is not run at all (a deform job posted
 * by the object pass is still joined). Both are cdecl without arguments and end in a plain `ret` (disassembly of the unpacked exe,
 * 0x47083A / 0x470ADF), so the bypass is gc_return. Game logic that depends on state the display callbacks write is NOT preserved. */
int sa2v_diag_nodisp;
/* TEST ONLY (run.cfg diag_freeze=S, 0 = off): from S seconds after start the object pass 0x46F8C0 returns at once (cdecl, plain ret): every task stops updating, the display
 * repeats the same scene (frozen pose, camera, Chao): the frame-pair pixel test of chao_smerge (chao-dwalk). */
unsigned sa2v_diag_freeze_s;
uint64_t sa2v_plat_mono_us(void);
enum { STAGE, OBJECTS, COLL_A, COLL_B, DISPLAY, NSECTION };
static uint32_t calls[NSECTION], elapsed[NSECTION], depth[NSECTION];

/* coll_job (sa2v_colljob.c): a posted collision pair pass is joined at the next task list >= 1 (J_OBJ), the display passes when run.cfg
 * coll_job_disp=1 (J_DISP), a stage entry (J_STAGE) and by the guest heap hook (J_HEAP). Weak: tools without sa2v_colljob.c link as before. */
extern volatile uint32_t sa2v_cj_ticket __attribute__((weak));
void sa2v_cj_join(void *state, void *memory, int why) __attribute__((weak));
void sa2v_cj_list_entry(void *state, void *memory) __attribute__((weak));
extern int sa2v_cj_disp __attribute__((weak));
#define WRAP(va, section) \
    void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { \
        if (section == STAGE && __builtin_expect(sa2v_frametrace, 0)) sa2v_ft_stage_enter(); \
        if (section == STAGE && &sa2v_cj_ticket && __builtin_expect(sa2v_cj_ticket != 0, 0)) sa2v_cj_join(s, g, 3 /* CJ_J_STAGE */); \
        TP_HOOK(section, __real_sub_##va) \
        if (!sa2v_cpu_sections) return __real_sub_##va(s, pc, g); \
        const int root = depth[section]++ == 0; \
        const uint64_t t0 = root ? sa2v_plat_mono_us() : 0; \
        void *r = __real_sub_##va(s, pc, g); \
        --depth[section]; \
        if (root) { \
            const uint32_t us = (uint32_t)(sa2v_plat_mono_us() - t0); \
            __atomic_store_n(&elapsed[section], __atomic_load_n(&elapsed[section], __ATOMIC_RELAXED) + us, __ATOMIC_RELAXED); \
            __atomic_store_n(&calls[section], __atomic_load_n(&calls[section], __ATOMIC_RELAXED) + 1u, __ATOMIC_RELAXED); \
        } \
        return r; \
    }

WRAP(43ce20, STAGE)
WRAP(43cc20, STAGE)
/* deform job (sa2v_deformnat.c, docs/DEFORM_JOB.md): the object pass's nesting depth makes 0x4479E0 calls eligible; a
 * posted job is joined at the entry of the display pass (join J2: Sonic's display reads the jiggle copy there). Weak:
 * host tools without sa2v_deformnat.c link as before. */
extern uint32_t sa2v_dfj_objdepth __attribute__((weak));
extern volatile uint32_t sa2v_dfj_ticket __attribute__((weak));
void sa2v_dfj_join_display(void) __attribute__((weak));
void sa2v_dfj_join_tick(void *state, void *memory) __attribute__((weak));   /* dfj_hunt: a posted hunter job is joined at the first object list of the next tick */
#define WRAP_STATIC(va, section) WRAP_STATIC_X(va, section, __real_sub_##va)
/* REALFN: the function the wrapper finally runs: the translated body, or (native engine, run.cfg ne_tasks) its native replacement */
#define WRAP_STATIC_X(va, section, REALFN) \
    void *__real_sub_##va(void *, uint32_t, void *); \
    static void *cs_sub_##va(void *s, uint32_t pc, void *g) { \
        TP_HOOK(section, __real_sub_##va) \
        if (!sa2v_cpu_sections) return (REALFN)(s, pc, g); \
        const int root = depth[section]++ == 0; \
        const uint64_t t0 = root ? sa2v_plat_mono_us() : 0; \
        void *r = (REALFN)(s, pc, g); \
        --depth[section]; \
        if (root) { \
            const uint32_t us = (uint32_t)(sa2v_plat_mono_us() - t0); \
            __atomic_store_n(&elapsed[section], __atomic_load_n(&elapsed[section], __ATOMIC_RELAXED) + us, __ATOMIC_RELAXED); \
            __atomic_store_n(&calls[section], __atomic_load_n(&calls[section], __ATOMIC_RELAXED) + 1u, __ATOMIC_RELAXED); \
        } \
        return r; \
    }
#include "sa2v_ne.h"
/* native engine (runtime/native/sa2v_ne.c, run.cfg ne_tasks=1 or 2): the object pass runs natively; the joins above / below stay in the wrapper */
#define NE_OBJ_FN() (NE_OBJ_ON() ? sa2v_ne_run_list : __real_sub_46f8c0)
WRAP_STATIC_X(46f8c0, OBJECTS, NE_OBJ_FN())
/* part_job (sa2v_partjob.inc): a posted particle job is joined before the next task list (J_OBJ) and before the display (J_DISP) */
extern volatile uint32_t sa2v_pj_ticket __attribute__((weak));
void sa2v_pj_join(void *state, void *memory, int why) __attribute__((weak));
void sa2v_pj_list_entry(void *state, void *memory, int root) __attribute__((weak));
extern int sa2v_part_job __attribute__((weak));
#define PJ_JOIN(why) do { if (&sa2v_pj_ticket && __builtin_expect(sa2v_pj_ticket != 0, 0)) sa2v_pj_join(s, g, (why)); } while (0)
/* dl_job (sa2v_dljob.c): the Dry Lagoon swarm children jobs are joined before the display (J_DISP; their only readers) */
extern volatile uint32_t sa2v_dj_ticket __attribute__((weak));
void sa2v_dj_join(void *state, void *memory, int why) __attribute__((weak));
#define DJ_JOIN() do { if (&sa2v_dj_ticket && __builtin_expect(sa2v_dj_ticket != 0, 0)) sa2v_dj_join(s, g, 1); } while (0)
/* pdraw_job with pd_early=1 (sa2v_pdrawjob.inc): the particle quads of this display pass's walk posted to the worker after the joins */
extern int sa2v_pd_early __attribute__((weak));
void sa2v_pdraw_disp_entry(void *state, void *memory) __attribute__((weak));
extern int sa2v_mt_ptcl __attribute__((weak));   /* mt_ptcl (sa2v_neptcl.inc): its plan job is posted from the same entry */
#define PD_DISP() do { if (&sa2v_pd_early && __builtin_expect((sa2v_pd_early | (&sa2v_mt_ptcl ? sa2v_mt_ptcl : 0)) != 0, 0) && sa2v_pdraw_disp_entry) sa2v_pdraw_disp_entry(s, g); } while (0)
void *__wrap_sub_46f8c0(void *s, uint32_t pc, void *g) {
    if (&sa2v_cj_ticket && __builtin_expect(sa2v_cj_ticket != 0, 0)) sa2v_cj_list_entry(s, g);   /* coll_job J_OBJ (list >= 1) */
    /* part_job: every 0x46F8C0 entry; the early post at the tick's first list, the J_OBJ join after the slot's list */
    if (&sa2v_part_job && __builtin_expect(sa2v_part_job | (int)sa2v_pj_ticket, 0)) sa2v_pj_list_entry(s, g, &sa2v_dfj_objdepth ? sa2v_dfj_objdepth == 0 : 1);
    if (__builtin_expect(sa2v_diag_freeze_s != 0, 0) && sa2v_plat_mono_us() >= (uint64_t)sa2v_diag_freeze_s * 1000000ull) return gc_return(s, g, 0);
    if (!&sa2v_dfj_objdepth) return cs_sub_46f8c0(s, pc, g);
    if (sa2v_dfj_objdepth == 0 && &sa2v_dfj_ticket && __builtin_expect(sa2v_dfj_ticket != 0, 0) && &sa2v_dfj_join_tick) sa2v_dfj_join_tick(s, g);
    sa2v_dfj_objdepth++;
    void *r = cs_sub_46f8c0(s, pc, g);
    sa2v_dfj_objdepth--;
    return r;
}
WRAP(486190, COLL_A)
extern int sa2v_native_48be80_try(void *s, uint32_t pc, void *g) __attribute__((weak));
void *__real_sub_48be80(void *, uint32_t, void *);
static void *cs_48be80_dispatch(void *s, uint32_t pc, void *g) {
    if (&sa2v_native_48be80_try && sa2v_native_48be80_try(s, pc, g)) return g;
    return __real_sub_48be80(s, pc, g);
}
WRAP_STATIC_X(48be80, COLL_B, cs_48be80_dispatch)
/* sensor_cache (sa2v_sensorc.c): the scan does not use the polygon-pool mirror inside 0x48BE80; freed chains mark it dirty. Weak: tools without it link as before. */
uint32_t sa2v_sc_48be80_pre(const void *memory) __attribute__((weak));
void sa2v_sc_48be80_post(const void *memory, uint32_t head0) __attribute__((weak));
void *__wrap_sub_48be80(void *s, uint32_t pc, void *g) {
    if (!sa2v_sc_48be80_pre) return cs_sub_48be80(s, pc, g);
    const uint32_t h0 = sa2v_sc_48be80_pre(g);
    void *r = cs_sub_48be80(s, pc, g);
    sa2v_sc_48be80_post(g, h0);
    return r;
}
WRAP_STATIC(4704b0, DISPLAY)
WRAP_STATIC(470840, DISPLAY)
static __attribute__((noinline)) void *display_diag(void *(*fn)(void *, uint32_t, void *), void *s, uint32_t pc, void *g) {
    if (sa2v_frametrace) sa2v_ft_disp(0);
    if (sa2v_pmu) sa2v_pmu_disp(0);   /* run.cfg pmu=1..3: PMU counters at the display-pass boundaries (sa2v_pmu.c) */
    void *r = sa2v_diag_nodisp ? gc_return(s, g, 0) : fn(s, pc, g);
    if (sa2v_pmu) sa2v_pmu_disp(1);
    if (sa2v_frametrace) sa2v_ft_disp(1);
    return r;
}
extern void sa2v_pose_pre_display(void *memory) __attribute__((weak));   /* sa2v_frameskip.c: stored node points take the last tick's movement */
unsigned sa2v_far30_disp_seq;   /* far30 (sa2v_ne.c): display passes so far; a logic tick with no display pass since the previous tick is a catch-up tick */
void *__wrap_sub_4704b0(void *s, uint32_t pc, void *g) {
    sa2v_far30_disp_seq++;
    if (sa2v_pose_pre_display) sa2v_pose_pre_display(g);
    if (&sa2v_cj_ticket && __builtin_expect(sa2v_cj_ticket != 0, 0) && sa2v_cj_disp) sa2v_cj_join(s, g, 1 /* CJ_J_DISP */);
    if (&sa2v_dfj_ticket && sa2v_dfj_ticket) sa2v_dfj_join_display();
    PJ_JOIN(1);   /* J_DISP */
    { extern int sa2v_ne_tasks __attribute__((weak));
      if (!(&sa2v_ne_tasks && sa2v_ne_tasks) || sa2v_diag_nodisp) DJ_JOIN(); } /* dl_job J_DISP: when ne_tasks=1, joined in sa2v_ne.c right before Delayed2 */
    PD_DISP();    /* pdraw_job pd_early=1: post */
    if (__builtin_expect(sa2v_diag_nodisp | sa2v_frametrace | sa2v_pmu, 0)) return display_diag(cs_sub_4704b0, s, pc, g);
    return cs_sub_4704b0(s, pc, g);
}
void *__wrap_sub_470840(void *s, uint32_t pc, void *g) {
    sa2v_far30_disp_seq++;
    if (sa2v_pose_pre_display) sa2v_pose_pre_display(g);
    if (&sa2v_cj_ticket && __builtin_expect(sa2v_cj_ticket != 0, 0) && sa2v_cj_disp) sa2v_cj_join(s, g, 1 /* CJ_J_DISP */);
    if (&sa2v_dfj_ticket && sa2v_dfj_ticket) sa2v_dfj_join_display();
    PJ_JOIN(1);   /* J_DISP */
    { extern int sa2v_ne_tasks __attribute__((weak));
      if (!(&sa2v_ne_tasks && sa2v_ne_tasks) || sa2v_diag_nodisp) DJ_JOIN(); } /* dl_job J_DISP: when ne_tasks=1, joined in sa2v_ne.c right before Delayed2 */
    PD_DISP();    /* pdraw_job pd_early=1: post */
    if (__builtin_expect(sa2v_diag_nodisp | sa2v_frametrace | sa2v_pmu, 0)) return display_diag(cs_sub_470840, s, pc, g);
    return cs_sub_470840(s, pc, g);
}

void sa2v_cpu_objects_snapshot(unsigned *n, unsigned *us) {
    *n = __atomic_load_n(&calls[OBJECTS], __ATOMIC_RELAXED);
    *us = __atomic_load_n(&elapsed[OBJECTS], __ATOMIC_RELAXED);
}

void sa2v_cpu_display_snapshot(unsigned *n, unsigned *us) {
    *n = __atomic_load_n(&calls[DISPLAY], __ATOMIC_RELAXED);
    *us = __atomic_load_n(&elapsed[DISPLAY], __ATOMIC_RELAXED);
}

void sa2v_cpu_sections_snapshot(unsigned us[5]) {
    for (unsigned i = 0; i < NSECTION; i++) us[i] = __atomic_load_n(&elapsed[i], __ATOMIC_RELAXED);
}

int sa2v_cpu_sections_line(char *buf, int cap) {
    uint32_t n[NSECTION], us[NSECTION];
    for (unsigned i = 0; i < NSECTION; i++) {
        n[i] = __atomic_load_n(&calls[i], __ATOMIC_RELAXED);
        us[i] = __atomic_load_n(&elapsed[i], __ATOMIC_RELAXED);
    }
    return snprintf(buf, (size_t)cap,
        "CPUSECT stage %u/%u object %u/%u col486190 %u/%u col48be80 %u/%u display %u/%u (calls/us cumulative, inclusive)",
        n[0], us[0], n[1], us[1], n[2], us[2], n[3], us[3], n[4], us[4]);
}
