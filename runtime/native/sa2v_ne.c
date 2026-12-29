/* sa2v_ne.c: native engine core, phase 1: the task (ObjectMaster) system (docs/NATIVE_ENGINE.md).
 *
 * Plain C re-implementation of the game's task walks, operating directly on the guest ObjectMaster lists:
 *   object pass   0x46F8C0 RunObjectIndex(idx) + child walker 0x470CC0      (ne_tasks bit 1)
 *   display pass  0x470010 + list walker 0x46F920 + child walkers 0x46F970 / 0x46F9C0 / 0x46FA10 / 0x46FA60 / 0x46FAB0   (ne_tasks bit 2)
 * Every MainSub / DisplaySub is looked up in the native registry (sa2v_ne_obj.c): a registered + enabled (ne_obj) native runs
 * directly on the guest structures (no guest frame, no dispatcher); everything else is called through the normal dispatcher
 * with the guest's own stack frame (task pushed, the guest's return address, so every wrapper / profiler that classifies a
 * callback by its return address (sa2v_cpu_callbacks.c, sa2v_cpu_display.c, relax_tick) keeps working).
 *
 * Semantics preserved (VERIFIED by disassembly, see docs/NATIVE_ENGINE.md section 2): list order; the next pointer of a task
 * is read BEFORE its callback (a task that deletes itself is walked past); the object pass refreshes "first" from the list head /
 * parent child pointer after each task and stops on an emptied list; [0x1A5A274] (CurrentObjectSub) is the callback while it
 * runs and 0 after; the display walks read the 2P / split byte [0x174AFFD] exactly where the guest re-reads it (a stale value
 * is kept where the guest keeps one); the pass flag [0x25EFEE0] sequence 3,1,3,2,...,3; sorted display 0x470D20 (EAX = list),
 * draw-queue enqueue 0x492F60(task, 0.0f from [0xB087CC]) + flush 0x493A90, fade quad 0x4785A0 between Delayed1 and Delayed3.
 * Hooks kept: relax_cull / relax_cull_q (display callbacks / enqueue skipped via sa2v_relax.h), the cpu_sections pass timers and
 * part_job / coll_job / dfj joins (they live in the 0x46F8C0 wrapper, sa2v_cpu_sections.c, which calls this instead of the
 * translated body when ne_tasks bit 1 is set), relax_tick (a --wrap of the translated MainSub: the dispatcher path honours it;
 * registered natives bypass it, so sa2v_ne_obj.c lists the MainSubs that are also relax_tick candidates and refuses those).
 *
 * Preemption: the translated code polls sa2v_preempt_flag at each lifted function ENTRY (tools/x87sem/preempt.py), not at loop back-edges; ne_poll() does the
 * same at the walk entries and before each native sub. Not reproduced: FOP/FIP/tag word. The walks leave EBX/ESI/EDI/EBP as they found them (the callees preserve them) and ESP
 * popped by the return address; EAX/ECX/EDX are clobbered as in the original. */
#include "sa2v_ne.h"
#include "sa2v_cg_nat.h"
#include "sa2v_hoc.h"   /* hunt-obj host census hooks (empty on the Vita) */
#include "sa2v_relax.h"
#include "sa2v_plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))

int sa2v_ne_tasks;
unsigned sa2v_ne_obj;
int sa2v_ne_verify;

#define A_LIST_BASE 0x01A5A254u   /* ObjectLists[8] (SA2 Mod Loader SA2Variables.h ObjectLists) */
#define A_CURSUB    0x01A5A274u   /* CurrentObjectSub */
#define A_PASSFLAG  0x025EFEE0u   /* display pass flag */
#define A_PLAYMODE  0x0174AFFDu   /* 2P / split byte */
#define A_2P        0x01DD92A0u
#define A_QCAP      0x01A5A3D0u   /* draw-queue capacity */
#define A_QZERO     0x00B087CCu   /* 0.0f */

static struct {
    uint64_t lists, obj_native, obj_trans, child_native, child_trans, disp_walks, disp_native, disp_trans, enq, flush, sorted;
    uint64_t verify_calls, verify_bad, deepest;
    uint64_t ticks;
} cn;
static unsigned cur_depth;

/* ---- per-sub profile (run.cfg ne_prof=1 / host SA2V_NE_PROF=1): calls and inclusive time of every task callback by (slot, va), native or translated.
 * Host: ns (clock_gettime). Vita: microseconds of sa2v_plat_mono_us (a ~0.7 us syscall per read: a diagnostic mode, it inflates small subs).
 * Samples above 5 ms (a thread switch inside the callback) are counted separately. Reported at shutdown, sorted by total time. */
int sa2v_ne_prof;
typedef struct { uint32_t va; uint8_t slot, native, used; uint32_t calls, outl; uint64_t ns, max, draws; } prof_ent;
static uint32_t prof_lastd, prof_lastd0;   /* hunt-sh: draws of the call being added (set by sa2v_ne_prof_cls, ne_prof=2) */
#if !defined(__arm__)
static uint32_t prof_task; static float prof_pos[3];   /* hunt-sh census2 (host): the task of the call being added and its EntityData1 position (task+0x34 -> +0x14) */
static inline void prof_mark(const uint8_t *g, uint32_t task) {
    prof_task = task; prof_pos[0] = prof_pos[1] = prof_pos[2] = 0.f;
    if (task >= 0x10000u && task < 0x7FFF0000u) { uint32_t d1; memcpy(&d1, g + task + 0x34u, 4); if (d1 >= 0x10000u && d1 < 0x7FFF0000u) memcpy(prof_pos, g + d1 + 0x14u, 12); } }
#define PMARK(g, t) prof_mark((const uint8_t *)(g), (t)),
#else
#define PMARK(g, t)
#endif
#define PROF_N 2048
static prof_ent *ptab;   /* pt5-native: 64 KB, allocated by the first prof_add (ne_prof=1 only), not in .bss */
static unsigned prof_used, prof_over;
#if defined(__arm__)
static inline uint64_t ne_now(void) { return sa2v_plat_mono_us() * 1000u; }
#else
#include <time.h>
static inline uint64_t ne_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC_RAW, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
#endif
static void prof_add(unsigned slot, uint32_t va, int native, uint64_t dt) {
    if (!ptab) { prof_ent *n = (prof_ent *)calloc(PROF_N, sizeof *n), *ex = NULL; if (!n) return; if (!__atomic_compare_exchange_n(&ptab, &ex, n, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) free(n); }
    unsigned h = ((va >> 2) * 2654435761u >> 20 ^ slot) & (PROF_N - 1);
    for (unsigned k = 0; k < PROF_N; k++, h = (h + 1) & (PROF_N - 1)) {
        prof_ent *p = &ptab[h];
        if (!p->used) { p->used = 1; p->va = va; p->slot = (uint8_t)slot; p->native = (uint8_t)native; prof_used++; }
        else if (p->va != va || p->slot != slot || p->native != native) continue;
        p->calls++; p->draws += prof_lastd;
#if !defined(__arm__)
        { static FILE *dw; static int dw_init; if (!dw_init) { dw_init = 1; const char *f = getenv("SA2V_SH_DWIN"); if (f) dw = fopen(f, "w"); }   /* hunt-sh host: owner ranges of draws */
          if (dw && (prof_lastd || getenv("SA2V_SH_DWIN_ALL"))) fprintf(dw, "%06x %u %u %llu %u %08x %.2f %.2f %.2f\n", (unsigned)va, (unsigned)prof_lastd0, (unsigned)(prof_lastd0 + prof_lastd),
              (unsigned long long)dt, slot, (unsigned)prof_task, prof_pos[0], prof_pos[1], prof_pos[2]);   /* hunt-sh census2: + host ns, slot, task, task position */
          prof_task = 0; prof_pos[0] = prof_pos[1] = prof_pos[2] = 0.f; }
#endif
        prof_lastd = 0;
        if (dt > 5000000ull) { p->outl++; return; }
        p->ns += dt; if (dt > p->max) p->max = dt;
        return;
    }
    prof_over++;
}
/* ov26-packet (elf-pk3p): the same table for display work dispatched outside run_sub: slot 2 = the sorted display 0x470D20's indirect calls (sa2v_sortdisp.c) */
/* ne_prof=2 (cull1 sizing): every row is split by whether the call made a draw (front-end draw count moved): slot | 0x10 = no draw. "No draw" calls of a display
 * callback are the culled instances: their count and time are what a decision taken before the chain could save at most. */
uint32_t sa2v_d3d9_nce_draw_count(void) __attribute__((weak));
#if !defined(__arm__)
extern uint32_t sa2v_rec_next_seq __attribute__((weak));
static int ne_dwin_q = -1;   /* hunt-sh host census: SA2V_SH_DWIN set -> d0 / cls work on the recorder's record seq (deferred draws flushed first, as lht_q) */
static uint32_t ne_q(void) { extern void sa2v_d3d9_lbk_begin(void); sa2v_d3d9_lbk_begin(); return &sa2v_rec_next_seq ? sa2v_rec_next_seq : 0u; }
static inline int ne_dwin(void) { if (ne_dwin_q < 0) ne_dwin_q = getenv("SA2V_SH_DWIN") != NULL; return ne_dwin_q; }
#else
static inline int ne_dwin(void) { return 0; }
static inline uint32_t ne_q(void) { return 0u; }
#endif
uint32_t sa2v_ne_prof_d0(void) { if (ne_dwin()) return ne_q(); return sa2v_ne_prof == 2 && sa2v_d3d9_nce_draw_count ? sa2v_d3d9_nce_draw_count() : 0u; }
unsigned sa2v_ne_prof_cls(unsigned slot, uint32_t d0) { if (ne_dwin()) { prof_lastd0 = d0; prof_lastd = ne_q() - d0; return slot; }
    if (!(sa2v_ne_prof == 2 && sa2v_d3d9_nce_draw_count)) return slot; prof_lastd0 = d0; prof_lastd = sa2v_d3d9_nce_draw_count() - d0; return prof_lastd ? slot : slot | 0x10u; }
uint64_t sa2v_ne_prof_now(void) { return ne_now(); }
void sa2v_ne_prof_note(unsigned slot, uint32_t va, int native, uint64_t dt) { prof_add(slot, va, native, dt); }
static const char *prof_name(uint32_t va) {   /* docs/DC_DECOMP_MAP.md (V / H labels there) */
    static const struct { uint32_t va; const char *n; } T[] = {
        {0x47C200u, "world_land_draw"}, {0x47C270u, "land delayed2 (PC translucent pass)"}, {0x647B30u, "butterflies_draw"}, {0x6475A0u, "LEAF sasa_draw"}, {0x6458A0u, "FLOWER sasa_draw"},
        {0x640730u, "SASA sasa_draw"}, {0x48A4F0u, "animal_draw (H)"}, {0x6C9500u, "item_box_air draw (H)"}, {0x6D0DA0u, "emerald piece draw (H)"}, {0x730970u, "rouge_draw"},
        {0x4FF840u, "chaos_draw (H)"}, {0x6E8970u, "search_box draw (H)"}, {0x46FA10u, "task_draw_children (sorted)"} };
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) if (T[i].va == va) return T[i].n;
    return "-";
}

/* ---- calling a task callback through the dispatcher with the guest's frame ---- */
#include "sa2v_glue.h"
static inline __attribute__((always_inline)) void call_guest(ne_ctx *c, uint32_t esp, uint32_t target, uint32_t task, uint32_t ret, uint32_t mark) {
    uint8_t *s = (uint8_t *)c->s, *g = c->g;
    ne_wr32(g + esp - 4, task); ne_wr32(g + esp - 8, ret); ne_wr32(s + NE_ESP, esp - 8);
    ne_wr32(s + NE_ESI, task);   /* the guest walkers hold the task in ESI at every callback (a usercall callback may read it); the walks restore ESI on exit */
    SA2V_CALLI_DM(s, target, g);
    MARK(mark);
}

/* ---- verify: snapshot / compare of a registry entry's declared write set ---- */
typedef struct { uint32_t addr; uint16_t len; uint8_t *buf; } vreg;
static uint32_t region_addr(const uint8_t *g, const ne_wr *w, uint32_t task) {
    switch (w->base) {
    case 0: return w->off;
    case 1: return task + w->off;
    case 2: { const uint32_t d = ne_rd32(g + task + 0x34); return d ? d + w->off : 0; }
    case 4: { const uint32_t d = ne_rd32(g + task + 0x40); return d ? d + w->off : 0; }
    default: { const uint32_t d = ne_rd32(g + task + 0x30); return d ? d + w->off : 0; }
    }
}
static int regions_ok(uint32_t a, uint32_t n) { return a >= 0x10000u && a + n <= 0x0C000000u && a + n > a; }
static int cmp_region(const uint8_t *p, const uint8_t *q, uint16_t len, int ftol) {
    if (!ftol) return memcmp(p, q, len) != 0;
    int bad = 0;
    for (uint16_t i = 0; i + 4 <= len; i += 4) {
        float a, b; memcpy(&a, p + i, 4); memcpy(&b, q + i, 4);
        if (memcmp(p + i, q + i, 4) == 0) continue;
        const float d = a > b ? a - b : b - a, m = (a < 0 ? -a : a) + (b < 0 ? -b : b);
        if (!(d <= 1e-5f * m + 1e-30f)) bad = 1;   /* also NaN vs number */
    }
    for (uint16_t i = len & ~3u; i < len; i++) if (p[i] != q[i]) bad = 1;
    return bad;
}

static void run_verified(ne_ctx *c, ne_entry *e, uint32_t esp, uint32_t target, uint32_t task, uint32_t ret, uint32_t mark) {
    uint8_t *g = c->g;
    uint8_t snap[NE_MAXWR][0x60], natv[NE_MAXWR][0x60];
#ifndef __arm__
    uint8_t fz[128];
    if (sa2v_ne_fuzz) sa2v_ne_fuzz_begin(c, e, task, fz);
#endif
    uint32_t ad[NE_MAXWR]; unsigned n = 0;
    for (unsigned i = 0; i < NE_MAXWR && e->wr[i].len; i++, n++) {
        ad[i] = region_addr(g, &e->wr[i], task);
        if (ad[i] && regions_ok(ad[i], e->wr[i].len) && e->wr[i].len <= 0x60) memcpy(snap[i], g + ad[i], e->wr[i].len); else ad[i] = 0;
    }
    e->calls_verify++; cn.verify_calls++;
    c->sp = esp - 0x20;
    c->dry = 1; c->fell_back = 0;
    const uint32_t dc0 = c->dry_calls;
    e->fn(c, task);
    e->dry_guest_calls += c->dry_calls - dc0;                                   /* native on the snapshot input; side-effecting guest calls are skipped in dry mode */
    c->dry = 0;
    const int fb = c->fell_back;   /* the native handed this call to the translated sub (unusual CW / constants): nothing to compare */
    if (fb) e->fallbacks++;
    for (unsigned i = 0; i < n; i++) if (ad[i]) { memcpy(natv[i], g + ad[i], e->wr[i].len); memcpy(g + ad[i], snap[i], e->wr[i].len); }
    call_guest(c, esp, target, task, ret, mark);      /* the translated sub: authoritative */
    int bad = 0, chg = 0;
    for (unsigned i = 0; i < n; i++) if (ad[i]) {
        if (memcmp(g + ad[i], snap[i], e->wr[i].len)) chg = 1;
        if (!fb && cmp_region(g + ad[i], natv[i], e->wr[i].len, e->float_tol)) {
            bad++; e->bad_bytes++;
#ifndef __arm__
            { static int shown; if (shown < 12 && getenv("SA2V_NE_BADLOG")) { shown++; fprintf(stderr, "NEBAD %s task %08x region %u addr %08x len %u: translated", e->name, task, i, ad[i], e->wr[i].len);
                for (unsigned k = 0; k < e->wr[i].len; k++) fprintf(stderr, " %02x", g[ad[i] + k]); fprintf(stderr, " native"); for (unsigned k = 0; k < e->wr[i].len; k++) fprintf(stderr, " %02x", natv[i][k]); fprintf(stderr, " snapshot");
                for (unsigned k = 0; k < e->wr[i].len; k++) fprintf(stderr, " %02x", snap[i][k]); fprintf(stderr, "\n"); } }
#endif
        }
    }
    e->changed += (unsigned)chg;
#ifndef __arm__
    if (sa2v_ne_fuzz) sa2v_ne_fuzz_end(c, e, task, fz);
#endif
    if (bad) { e->mismatches++; cn.verify_bad++; }
}

int sa2v_fx_skip;
/* ---- one task callback: native registry or the dispatcher ---- */
static inline __attribute__((always_inline)) void run_sub(ne_ctx *c, unsigned slot, uint32_t esp, uint32_t target, uint32_t task, uint32_t ret, uint32_t mark, int child) {
    const unsigned mask = sa2v_ne_obj; HOC_TASK(target, task);
    /* run.cfg fx_skip=bits (DIAGNOSTIC, default 0, picture wrong while set): cost ceilings of the enemy-explosion displays measured on the
     * Metal Harbor homing chain (PERFORMANCE.md 2026-12-19). 1 = debris pieces 0x47A3C0 / 0x47A230 not drawn, 2 = effect models drawn through
     * 0x42EB30 (0x48F0E0 0x757040 0x756960 0x756520) not drawn, 4 = 0x487D10 not drawn. */
    if (__builtin_expect(sa2v_fx_skip != 0, 0) && slot == NE_SLOT_DISP) {
        if ((sa2v_fx_skip & 1) && (target == 0x47A3C0u || target == 0x47A230u)) return;
        if ((sa2v_fx_skip & 2) && (target == 0x48F0E0u || target == 0x757040u || target == 0x756960u || target == 0x756520u)) return;
        if ((sa2v_fx_skip & 4) && target == 0x487D10u) return;
    }
    if (__builtin_expect(mask != 0 && target >= 0x47A230u && target <= 0x716BD0u && ((0xFECFF3BAu >> ((target >> 4) & 31u)) & 1u), 0) &&
        (slot == NE_SLOT_MAIN || __builtin_expect(target == 0x510EC0u || target == 0x47A3C0u || target == 0x6F6590u || target == 0x47A230u || target == 0x5011B0u || target == 0x487D10u || target == 0x6C7AE0u || target == 0x4F9DA0u || target == 0x6CF960u || target == 0x630C90u || target == 0x630080u || target == 0x633F30u || target == 0x62F520u || target == 0x716810u || target == 0x716BD0u || target == 0x713890u || target == 0x50E3A0u || target == 0x4CF9E0u || target == 0x4CE9F0u || target == 0x4D0B00u || target == 0x4CFE30u || target == 0x4CEEF0u || target == 0x6D7490u || target == 0x6F8B70u || target == 0x6F96D0u || target == 0x509DB0u || target == 0x4D23D0u || target == 0x4D27A0u || target == 0x4D38F0u || target == 0x7135D0u || target == 0x713F00u || target == 0x713B00u || target == 0x711330u || target == 0x710870u || target == 0x4FF840u || target == 0x516210u || target == 0x4CE070u || target == 0x4D3690u || target == 0x50FDC0u, 0))) {
        ne_entry *e = sa2v_ne_find(slot, target);
        if (e && (mask & (1u << e->bit)) && !(e->relax_tick && sa2v_relax_tick > 1)) {
            if (e->bit == NE_CAM_BIT) {   /* the native camera driver: its own native / verify (sa2v_ne_cam.c) */
                if (slot == NE_SLOT_MAIN && sa2v_ne_cam_sub(c, esp, task, ret, mark)) { e->calls_native++; if (child) cn.child_native++; else cn.obj_native++; return; }
                goto translated;
            }
            if (__builtin_expect(sa2v_ne_verify, 0)) { run_verified(c, e, esp, target, task, ret, mark); return; }
            ne_poll(c->s, c->g, esp - 0x10);   /* the function entry the translated sub would have polled at */
            c->sp = esp - 0x20;
            e->calls_native++;
            if (slot == NE_SLOT_MAIN) { if (child) cn.child_native++; else cn.obj_native++; } else cn.disp_native++;
            if (__builtin_expect(sa2v_ne_prof, 0)) { const uint32_t d0 = sa2v_ne_prof_d0(); const uint64_t t0 = ne_now(); e->fn(c, task); const uint64_t dt = ne_now() - t0; PMARK(c->g, task) prof_add(sa2v_ne_prof_cls(slot, d0), target, 1, dt); return; }
            e->fn(c, task);
            return;
        }
    }
translated:
    if (slot == NE_SLOT_MAIN && __builtin_expect(sa2v_cg_nat != 0, 0) && (target == 0x50ACE0u || target == 0x50AF10u)) {
        ne_poll(c->s, c->g, esp - 0x10);
        c->sp = esp - 0x20;
        if (target == 0x50ACE0u) cg_run_50ace0(c, esp, task);
        else cg_run_50af10(c, esp, task);
        if (child) cn.child_native++; else cn.obj_native++;
        return;
    }
    if (slot == NE_SLOT_DISP && __builtin_expect(sa2v_bfly_nat != 0, 0) && target == 0x647B30u) {   /* native butterflies display (sa2v_bfly.c, run.cfg bfly_nat=) */
        uint8_t *s_ = (uint8_t *)c->s, *g_ = c->g;
        ne_wr32(g_ + esp - 4, task); ne_wr32(g_ + esp - 8, ret); ne_wr32(s_ + NE_ESP, esp - 8); ne_wr32(s_ + NE_ESI, task);
        ne_poll(s_, g_, esp - 8);
        { const uint64_t t0_ = __builtin_expect(sa2v_ne_prof, 0) ? ne_now() : 0;
          if (sa2v_bfly_run(s_, g_, esp - 8)) { cn.disp_native++; if (__builtin_expect(sa2v_ne_prof, 0)) prof_add(slot, target, 1, ne_now() - t0_); MARK(mark); return; } }
    }
    if (slot == NE_SLOT_DISP && __builtin_expect(sa2v_objd != 0, 0) && sa2v_objd_covers(target)) {   /* native object display (sa2v_objd.c, run.cfg objd=) */
        uint8_t *s_ = (uint8_t *)c->s, *g_ = c->g;
        ne_wr32(g_ + esp - 4, task); ne_wr32(g_ + esp - 8, ret); ne_wr32(s_ + NE_ESP, esp - 8); ne_wr32(s_ + NE_ESI, task);
        ne_poll(s_, g_, esp - 8);
        { const uint32_t d0_ = sa2v_ne_prof_d0(); const uint64_t t0_ = __builtin_expect(sa2v_ne_prof, 0) ? ne_now() : 0;
          if (sa2v_objd_run(s_, g_, target, esp - 8)) { cn.disp_native++; if (__builtin_expect(sa2v_ne_prof, 0)) { const uint64_t dt_ = ne_now() - t0_; PMARK(g_, task) prof_add(sa2v_ne_prof_cls(slot, d0_), target, 1, dt_); } MARK(mark); return; } }   /* pk3p: the native object display is timed too */
        sa2v_objd_nowrap = 1;
    }
#if !defined(__arm__)
    if (slot == NE_SLOT_MAIN) { if (child) cn.child_trans++; else cn.obj_trans++; } else cn.disp_trans++;
#else
    (void)child;
#endif
    if (__builtin_expect(sa2v_ne_prof, 0)) { const uint32_t d0 = sa2v_ne_prof_d0(); const uint64_t t0 = ne_now(); call_guest(c, esp, target, task, ret, mark); const uint64_t dt = ne_now() - t0; PMARK(c->g, task) prof_add(sa2v_ne_prof_cls(slot, d0), target, 0, dt); if (slot == NE_SLOT_DISP) sa2v_objd_nowrap = 0; return; }
    call_guest(c, esp, target, task, ret, mark);
    if (slot == NE_SLOT_DISP) sa2v_objd_nowrap = 0;
}

/* =============================================================================================================
 * Object pass
 * ============================================================================================================= */
/* ---- far30 (run.cfg far30= / far30_dist=, live ab_live keys; default 0 = off; docs/CORE0_DEVPLAN_20261211.md "Step 3", Jast 12-11 option C) ----
 * On a CATCH-UP logic tick (a 2nd or later tick with no display pass since the previous tick, i.e. the frame is over budget), an object
 * whose Data1 position is farther than far30_dist from every player does not run its MainSub (and its child tasks) this tick. So far
 * objects update once per displayed frame while core 0 is over budget, every tick otherwise. NOT exact by design: a skipped object
 * falls one tick behind (SA2 objects step a fixed 1/60 s), so far objects move in slow motion on slow frames (accepted by Jast, option C).
 *   far30=1  only objects without CollisionInfo (Data1+0x2C == 0)          far30=2  also colliding objects (enemies)
 *   far30=9  census only: nothing skipped; time per call class on all / catch-up ticks (FAR30 lines at shutdown)
 *   far30=3  SAFE (Jast 12-12 guardrail: never throttle springs/rails/platforms/triggers/hazards/item boxes): skips ONLY a far task that
 *            has Data1, CollisionInfo == 0, NO child tasks (+0xC == 0), DeleteSub != DeleteFunc_DynCol 0x5F12B0 (no dynamic land collision)
 *            AND whose MainSub is on the reviewed whitelist (run.cfg far30_main=0xADDR[,0xADDR...], repeatable, max 128; empty = skips
 *            nothing). The structure test removes colliding objects, moving platforms and parents; the whitelist removes what structure
 *            cannot prove (non-colliding triggers/controllers that poll player position or globals): only MainSubs reviewed from the
 *            far30=8 list are ever skipped.
 *   far30=8  safe census: nothing skipped; per MainSub (far objects, gates ok) calls, ms, catch-up calls and how many had
 *            CollisionInfo / children / DynCol DeleteSub / were whitelisted / would pass the safe rule (FAR30M lines at shutdown, top 40 by ms)
 * Never skipped: tasks without Data1 (managers, spawners, events), the players' own Data1, anything within far30_dist of a player;
 * nothing at all unless GameState == 16 (in play), 1P ([0x174AFDE] == 0), level < 0x3C and not a boss level (19 20 29 33 42), ne_tasks bit 1.
 * The display counter is sa2v_far30_disp_seq (sa2v_cpu_sections.c display wrappers); without it far30 never skips. */
int sa2v_far30, sa2v_far30_dist = 400;
extern unsigned sa2v_far30_disp_seq __attribute__((weak));
#define F30_FC      0x0174B03Cu   /* stage frame counter (as relax_tick) */
#define F30_GSTATE  0x01934BE0u   /* int16 GameState, 16 = play */
#define F30_LEVEL   0x01934B70u   /* int16 CurrentLevel */
#define F30_2P      0x0174AFDEu   /* int8 2P mode */
#define F30_P1      0x01DEA6C0u   /* MainCharObj1[0] (Data1 of player 1), [1] at +4 */
static uint32_t f30_fc = 0xFFFFFFFFu, f30_dseq; static int f30_catch, f30_on;
static float f30_p[2][3]; static int f30_np; static uint32_t f30_pd[2];
static float f30_r2;
static uint64_t f30_ticks, f30_catch_ticks, f30_active_ticks, f30_skip_calls, f30_skip_sub;
static uint64_t f30_cls_n[5][2], f30_cls_ns[5][2];   /* census: class x (all ticks, catch-up ticks) */
static inline float f30_rf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
static inline int f30_okva(uint32_t a) { return a >= 0x10000u && a < 0x0C000000u; }
static void f30_tick(uint8_t *g) {   /* once per RunObjectIndex call: new tick? catch-up? gates + player positions */
    const uint32_t fc = ne_rd32(g + F30_FC), ds = &sa2v_far30_disp_seq ? sa2v_far30_disp_seq : 0u;
    if (fc != f30_fc) {
        f30_catch = &sa2v_far30_disp_seq && f30_fc != 0xFFFFFFFFu && ds == f30_dseq;
        f30_dseq = ds; f30_fc = fc; f30_ticks++; f30_catch_ticks += f30_catch;
        int16_t gs, lv; memcpy(&gs, g + F30_GSTATE, 2); memcpy(&lv, g + F30_LEVEL, 2);
        const int gate = gs == 16 && g[F30_2P] == 0 && lv >= 0 && lv < 0x3C && lv != 19 && lv != 20 && lv != 29 && lv != 33 && lv != 42;
        f30_np = 0;
        for (int i = 0; i < 2; i++) { const uint32_t d = ne_rd32(g + F30_P1 + 4u * i); f30_pd[i] = d;
            if (f30_okva(d)) { f30_p[f30_np][0] = f30_rf(g + d + 0x14); f30_p[f30_np][1] = f30_rf(g + d + 0x18); f30_p[f30_np][2] = f30_rf(g + d + 0x1C); f30_np++; } }
        f30_on = gate && f30_np > 0;
        const float r = (float)sa2v_far30_dist;
        f30_r2 = r * r;
        f30_active_ticks += f30_on && f30_catch;
    }
}
/* class: 0 no Data1, 1 player, 2 near, 3 far without collision, 4 far with collision */
static inline __attribute__((always_inline)) int f30_class(const uint8_t *g, uint32_t task) {
    const uint32_t d = ne_rd32(g + task + 0x34);
    if (!f30_okva(d)) return 0;
    if (d == f30_pd[0] || d == f30_pd[1]) return 1;
    const float x = f30_rf(g + d + 0x14), y = f30_rf(g + d + 0x18), z = f30_rf(g + d + 0x1C);
    if (x == 0.0f && y == 0.0f && z == 0.0f) return 0;   /* non-spatial / helper / jiggle tasks with unset origin pos: never treat as far */
    const float r2 = f30_r2;
    for (int i = 0; i < f30_np; i++) { const float dx = x - f30_p[i][0], dy = y - f30_p[i][1], dz = z - f30_p[i][2], q = dx * dx + dy * dy + dz * dz;
        if (!(q > r2)) return 2; }   /* NaN positions count as near */
    return ne_rd32(g + d + 0x2C) ? 4 : 3;
}
#define F30_DYNDEL 0x005F12B0u   /* DeleteFunc_DynCol: the task owns a dynamic-collision (moving platform) entry */
static uint32_t f30_wl[128]; static int f30_wl_n;
void sa2v_far30_allow(uint32_t main) {   /* run.cfg far30_main= */
    for (int i = 0; i < f30_wl_n; i++) if (f30_wl[i] == main) return;
    if (main && f30_wl_n < 128) f30_wl[f30_wl_n++] = main;
}
static inline int f30_inwl(uint32_t main) { for (int i = 0; i < f30_wl_n; i++) if (f30_wl[i] == main) return 1; return 0; }
/* census info bits: 0-2 class, 8 coll, 9 child, 10 dyncol, 11 whitelisted, 12 safe (class 3, no child, no dyncol, whitelisted) */
static inline uint32_t f30_pre(const uint8_t *g, uint32_t task, uint32_t main) {
    const int k = f30_class(g, task);
    uint32_t f = (uint32_t)k;
    if (k != 3 && k != 4) return f;
    if (k == 4) f |= 1u << 8;
    if (ne_rd32(g + task + 0xC)) f |= 1u << 9;
    if (ne_rd32(g + task + 0x18) == F30_DYNDEL) f |= 1u << 10;
    if (f30_inwl(main)) f |= 1u << 11;
    if (f == (3u | (1u << 11))) f |= 1u << 12;
    return f;
}
static __attribute__((noinline, cold)) int f30_skip_other(const uint8_t *g, uint32_t task) {
    if (sa2v_far30 == 5) {
        if (((task >> 4) ^ f30_fc) & 1u) {
            if (!f30_catch) return 0;
        }
        const int k = f30_class(g, task);
        if (k == 3 || (k == 4 && f30_catch)) {
            if (ne_rd32(g + task + 0x18u) == F30_DYNDEL) return 0;
            f30_skip_calls++;
            return 1;
        }
        return 0;
    }
    if (!f30_catch || (sa2v_far30 != 1 && sa2v_far30 != 2 && sa2v_far30 != 3)) return 0;
    if (sa2v_far30 == 3) {
        if (!f30_wl_n || (f30_pre(g, task, ne_rd32(g + task + 0x10)) & 0x1FFFu) != (3u | (1u << 11) | (1u << 12))) return 0;
        f30_skip_calls++; return 1;
    }
    const int k = f30_class(g, task);
    if (k == 3 || (k == 4 && sa2v_far30 == 2)) { f30_skip_calls++; return 1; }
    return 0;
}
static inline __attribute__((always_inline)) int f30_p1_far(const uint8_t *g, uint32_t d, float r2) {
    const float dx1 = f30_rf(g + d + 0x14u) - f30_p[1][0];
    const float dy1 = f30_rf(g + d + 0x18u) - f30_p[1][1];
    const float dz1 = f30_rf(g + d + 0x1Cu) - f30_p[1][2];
    return (dx1 * dx1 + dy1 * dy1 + dz1 * dz1) > r2;
}
static inline __attribute__((always_inline)) int f30_skip(const uint8_t *g, uint32_t task, uint32_t main) {
    if (!f30_on) return 0;
    if (__builtin_expect(sa2v_far30 == 4, 1)) {
        /* Guardrail: ONLY throttle verified pure decorative foliage (Dry Lagoon leaf/plant/flower).
         * Never throttle general tasks >250 units from Data1->Position (breaks >250-unit wind tunnels like Wild Canyon,
         * causes 30 Hz slow-motion stutter + afterimages on RH/MH rockets & poles, and desyncs MH countdown!). */
        const int is_fol = (main == 0x6474C0u || main == 0x640650u || main == 0x6457C0u);
        if (!is_fol) return 0;
        const uint32_t phase = (task >> 4) ^ f30_fc;
        {
            const uint32_t w4c = ne_rd32(g + task + 0x4Cu);
            if (w4c == 0u) {
                if ((phase & 7u) == 0u) return 0;
                const uint32_t d = ne_rd32(g + task + 0x34u);
                if (!f30_okva(d) || d == f30_pd[0] || d == f30_pd[1]) return 0;
                const uint32_t ux = ne_rd32(g + d + 0x14u), uy = ne_rd32(g + d + 0x18u), uz = ne_rd32(g + d + 0x1Cu);
                if (((ux | uy | uz) & 0x7FFFFFFFu) == 0u) return 0;
                const float dx = f30_rf(g + d + 0x14u) - f30_p[0][0], dy = f30_rf(g + d + 0x18u) - f30_p[0][1], dz = f30_rf(g + d + 0x1Cu) - f30_p[0][2];
                if (dx * dx + dy * dy + dz * dz > 22500.0f && (__builtin_expect(f30_np <= 1, 1) || f30_p1_far(g, d, 22500.0f))) {
                    f30_skip_calls++;
                    return 1;
                }
                return 0;
            }
            if ((phase & 1u) && !f30_catch) return 0;
        }
        const uint32_t d = ne_rd32(g + task + 0x34u);
        if (!f30_okva(d) || d == f30_pd[0] || d == f30_pd[1]) return 0;
        const uint32_t ux = ne_rd32(g + d + 0x14u), uy = ne_rd32(g + d + 0x18u), uz = ne_rd32(g + d + 0x1Cu);
        if (((ux | uy | uz) & 0x7FFFFFFFu) == 0u) return 0;
        const float dx = f30_rf(g + d + 0x14u) - f30_p[0][0], dy = f30_rf(g + d + 0x18u) - f30_p[0][1], dz = f30_rf(g + d + 0x1Cu) - f30_p[0][2];
        const float r2 = f30_r2;
        if (!(dx * dx + dy * dy + dz * dz > r2)) return 0;
        if (__builtin_expect(f30_np > 1, 0) && !f30_p1_far(g, d, r2)) return 0;
        if (ne_rd32(g + task + 0x18u) == F30_DYNDEL) return 0;
        f30_skip_calls++;
        return 1;
    }
    return f30_skip_other(g, task);
}
typedef struct { uint32_t main, n, nc, ncoll, nchild, ndyn, nwl, nclean; uint64_t ns; } f30_row;
static f30_row f30_tab[256]; static int f30_tab_n, f30_tab_drop;
static inline void f30_census(uint32_t fi, uint32_t main, uint64_t dt) {   /* fi = f30_pre() taken BEFORE the sub ran (it may delete its task) */
    const int k = (int)(fi & 7u);
    f30_cls_n[k][0]++; f30_cls_ns[k][0] += dt;
    if (f30_catch && f30_on) { f30_cls_n[k][1]++; f30_cls_ns[k][1] += dt; }
    if (sa2v_far30 == 8 && f30_on && (k == 3 || k == 4)) {
        uint32_t h = (main >> 2) * 2654435761u >> 24; f30_row *r = 0;
        for (int i = 0; i < 256; i++) { f30_row *q = &f30_tab[(h + i) & 255u]; if (q->main == main) { r = q; break; } if (!q->main) { q->main = main; f30_tab_n++; r = q; break; } }
        if (!r) { f30_tab_drop++; return; }
        r->n++; r->nc += f30_catch; r->ns += dt; r->ncoll += (fi >> 8) & 1u; r->nchild += (fi >> 9) & 1u; r->ndyn += (fi >> 10) & 1u; r->nwl += (fi >> 11) & 1u; r->nclean += !(fi & 0x700u) && (fi & 7u) == 3u;
    }
}
static int f30_row_cmp(const void *a, const void *b) { const uint64_t x = ((const f30_row *)a)->ns, y = ((const f30_row *)b)->ns; return x < y ? 1 : x > y ? -1 : 0; }
void sa2v_far30_report(void (*sink)(const char *), double nf) {
    if (!sa2v_far30 && !f30_ticks) return;
    if (nf < 1.0) nf = 1.0;
    char b[400];
    snprintf(b, sizeof b, "FAR30 far30=%d dist=%d: ticks %llu, catch-up %llu (%.2f/frame), active catch-up (gates ok) %llu | skipped mains %llu (%.2f/frame), with child walks %llu",
             sa2v_far30, sa2v_far30_dist, (unsigned long long)f30_ticks, (unsigned long long)f30_catch_ticks, f30_catch_ticks / nf, (unsigned long long)f30_active_ticks,
             (unsigned long long)f30_skip_calls, f30_skip_calls / nf, (unsigned long long)f30_skip_sub);
    sink(b);
    static const char *nm[5] = {"no-data1", "player", "near", "far-nocoll", "far-coll"};
    for (int k = 0; k < 5; k++) if (f30_cls_n[k][0]) {
        snprintf(b, sizeof b, "FAR30 census %-10s: all ticks %.1f calls %.3f ms per frame | catch-up ticks %.1f calls %.3f ms per frame",
                 nm[k], f30_cls_n[k][0] / nf, f30_cls_ns[k][0] / 1e6 / nf, f30_cls_n[k][1] / nf, f30_cls_ns[k][1] / 1e6 / nf);
        sink(b);
    }
    if (f30_tab_n) {
        qsort(f30_tab, 256, sizeof f30_tab[0], f30_row_cmp);
        snprintf(b, sizeof b, "FAR30M far MainSubs (gates ok, all ticks; per frame), %d distinct, %d dropped, whitelist %d; rule: coll=0 child=0 dyn=0 + whitelisted = skippable", f30_tab_n, f30_tab_drop, f30_wl_n);
        sink(b);
        for (int i = 0; i < 40 && f30_tab[i].main; i++) { const f30_row *r = &f30_tab[i];
            snprintf(b, sizeof b, "FAR30M main=0x%08x calls=%.2f/f ms=%.3f/f catch=%.2f/f | of calls: coll=%u%% child=%u%% dyn=%u%% wl=%u%% safe(if listed)=%u%%",
                     r->main, r->n / nf, r->ns / 1e6 / nf, r->nc / nf, 100u * r->ncoll / r->n, 100u * r->nchild / r->n, 100u * r->ndyn / r->n, 100u * r->nwl / r->n,
                     100u * r->nclean / r->n);   /* safe(if listed) = share of calls with no coll/child/dyn */
            sink(b); }
    }
}

/* Wave 34A: per-list shadow-caster cache collected during sa2v_ne_run_list(0..5) right before 0x46FBC0 (sh_walk).
 * Invalidated on any AllocateObject/DeleteObject/Child mutation (sa2v_obj_list_gen) or skipped child walk -> 100% exact. */
volatile uint32_t sa2v_obj_list_gen;
enum { NE_SH_CAP = 128 };
static struct {
    uint32_t tasks[6][NE_SH_CAP];
    uint32_t cnt[6], head[6], gen[6];
    uint8_t  ok[6];
} ne_sh;
static inline void ne_sh_note(uint32_t lidx, const uint8_t *g, uint32_t task) {
    if (__builtin_expect(lidx < 6u && ne_sh.ok[lidx] && ne_rd32(g + task + 0x2Cu) != 0u, 0)) {
        const uint32_t n = ne_sh.cnt[lidx];
        if (n < NE_SH_CAP) ne_sh.tasks[lidx][n] = task, ne_sh.cnt[lidx] = n + 1u;
        else ne_sh.ok[lidx] = 0u;
    }
}
int sa2v_ne_sh_get(uint32_t list, uint32_t head, const uint32_t **out_tasks, uint32_t *out_n) {
    if (list >= 6u || !ne_sh.ok[list] || ne_sh.head[list] != head || ne_sh.gen[list] != sa2v_obj_list_gen) return 0;
    *out_tasks = ne_sh.tasks[list];
    *out_n = ne_sh.cnt[list];
    return 1;
}

static __attribute__((noinline, cold)) void ne_run_census(ne_ctx *c, uint32_t esp, uint32_t main, uint32_t esi, uint32_t ret, uint32_t mark, int is_child) {
    const uint32_t fi = f30_pre(c->g, esi, main);
    const uint64_t t0 = ne_now();
    run_sub(c, NE_SLOT_MAIN, esp, main, esi, ret, mark, is_child);
    f30_census(fi, main, ne_now() - t0);
}

/* 0x470CC0: children of `parent` (VERIFIED 0x470CC0..0x470D17): first = [parent+0xC] refreshed after each child; stops when
 * the next child pointer equals first, or the child list became empty. */
static void obj_children(ne_ctx *c, uint32_t esp, uint32_t parent, int allow_f30, uint32_t lidx) {
    uint8_t *g = c->g;
    uint32_t esi = ne_rd32(g + parent + 0xC), ebx = esi;
    if (!esi) return;
    ne_poll(c->s, g, esp - 0x10);   /* 0x470CC0's entry poll */
    if (++cur_depth > cn.deepest) cn.deepest = cur_depth;
    for (;;) {
        const uint32_t main = ne_rd32(g + esi + 0x10), next = ne_rd32(g + esi);
        if (next != ebx) __builtin_prefetch(g + next, 0, 0);
        const int skip = allow_f30 && __builtin_expect(sa2v_far30 != 0, 1) && f30_skip(g, esi, main);
        if (!skip) {
            if (main) {
                ne_wr32(g + A_CURSUB, main);
                if (__builtin_expect(sa2v_far30 == 9 || sa2v_far30 == 8, 0)) ne_run_census(c, esp, main, esi, 0x470CE2u, 0x470CC0u, 1);
                else run_sub(c, NE_SLOT_MAIN, esp, main, esi, 0x470CE2u, 0x470CC0u, 1);
                ne_wr32(g + A_CURSUB, 0);
            }
            ne_sh_note(lidx, g, esi);
            const uint32_t has = ne_rd32(g + esi + 0xC);
            if (has) obj_children(c, esp - 0x20, esi, allow_f30, lidx);
            if (ebx == next) break;
            const uint32_t first = ne_rd32(g + parent + 0xC);
            if (!first) break;
            if (ebx != first) ebx = first;
        } else {
            ne_sh_note(lidx, g, esi);
            const uint32_t has = ne_rd32(g + esi + 0xC);
            if (has) { f30_skip_sub++; if (lidx < 6u) ne_sh.ok[lidx] = 0u; }
            if (ebx == next) break;
        }
        esi = next;
    }
    cur_depth--;
}

/* 0x46F8C0 RunObjectIndex(idx): cdecl, the list is [0x1A5A254 + 4*idx] */
void *sa2v_ne_run_list(void *state, uint32_t pc, void *memory) {
    (void)pc;
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp = ne_rd32(s + NE_ESP);
    const uint32_t idx = ne_rd32(g + esp + 4);
    const uint32_t listva = A_LIST_BASE + 4u * idx, saved_esi = ne_rd32(s + NE_ESI);
    ne_ctx c = { .s = state, .g = g, .sp = esp - 0x40 };
    MARK(0x46F8C0u);
    ne_poll(s, g, esp - 0x10);   /* 0x46F8C0's own entry poll */
    cn.lists++;
    const int far30_mode = sa2v_far30;
    if (__builtin_expect(far30_mode != 0, 1)) f30_tick(g);
    const int list_allow_f30 = (idx != 0u);   /* List 0 holds players, camera, and core character controllers/wings: never throttle */
    const int f30_fast4 = list_allow_f30 && far30_mode == 4 && f30_on;
    const uint32_t fc = f30_fc, pd0 = f30_pd[0], pd1 = f30_pd[1];
    const int catch_ = f30_catch, np = f30_np;
    const float p0x = f30_p[0][0], p0y = f30_p[0][1], p0z = f30_p[0][2], r2 = f30_r2;
    uint32_t local_skips = 0u, local_skip_sub = 0u;
    if (idx < 6u) { ne_sh.cnt[idx] = 0u; ne_sh.ok[idx] = 1u; }
    uint32_t esi = ne_rd32(g + listva), edi = esi;
    if (esi) {
        for (;;) {
            const uint32_t main = ne_rd32(g + esi + 0x10), next = ne_rd32(g + esi);
            if (next != edi) {
                __builtin_prefetch(g + next, 0, 0);
                if (f30_fast4) {
                    const uint32_t nd = ne_rd32(g + next + 0x34u);
                    if (f30_okva(nd)) __builtin_prefetch(g + nd + 0x14u, 0, 0);
                }
            }
            const uint32_t has = ne_rd32(g + esi + 0xC);
            if (__builtin_expect((main | has) != 0u, 1)) {
                int skip = 0;
                if (__builtin_expect(f30_fast4, 1)) {
                    const uint32_t phase = (esi >> 4) ^ fc;
                    const int is_fol = (main == 0x6474C0u || main == 0x640650u || main == 0x6457C0u);
                    /* 2026-12-19 (Jast: Radical Highway rocket at half speed with a double image, 60 fps): this inlined copy of f30_skip() throttled EVERY
                     * task more than far30_dist from its own Data1 position, not only the three foliage mains f30_skip() allows. A carrier (rocket, vine,
                     * wind tunnel) keeps its start position while it moves the player, so 250 units into the ride it ran every other tick: PTRACE showed
                     * the player moving 9, 0, 9, 0 units per frame and the ride taking 202 frames instead of 133. Foliage only, as f30_skip(). */
                    if (is_fol) {
                        const uint32_t w4c = ne_rd32(g + esi + 0x4Cu);
                        if (w4c == 0u) {
                            if ((phase & 7u) != 0u) {
                                const uint32_t d = ne_rd32(g + esi + 0x34u);
                                if (f30_okva(d) && d != pd0 && d != pd1) {
                                    const uint32_t ux = ne_rd32(g + d + 0x14u), uy = ne_rd32(g + d + 0x18u), uz = ne_rd32(g + d + 0x1Cu);
                                    if (((ux | uy | uz) & 0x7FFFFFFFu) != 0u) {
                                        const float dx = f30_rf(g + d + 0x14u) - p0x, dy = f30_rf(g + d + 0x18u) - p0y, dz = f30_rf(g + d + 0x1Cu) - p0z;
                                        if (dx * dx + dy * dy + dz * dz > 22500.0f && (__builtin_expect(np <= 1, 1) || f30_p1_far(g, d, 22500.0f))) {
                                            local_skips++; skip = 1;
                                        }
                                    }
                                }
                            }
                        } else if (!(phase & 1u) || catch_) {
                            const uint32_t d = ne_rd32(g + esi + 0x34u);
                            if (f30_okva(d) && d != pd0 && d != pd1) {
                                const uint32_t ux = ne_rd32(g + d + 0x14u), uy = ne_rd32(g + d + 0x18u), uz = ne_rd32(g + d + 0x1Cu);
                                if (((ux | uy | uz) & 0x7FFFFFFFu) != 0u) {
                                    const float dx = f30_rf(g + d + 0x14u) - p0x, dy = f30_rf(g + d + 0x18u) - p0y, dz = f30_rf(g + d + 0x1Cu) - p0z;
                                    if (dx * dx + dy * dy + dz * dz > r2 && (__builtin_expect(np <= 1, 1) || f30_p1_far(g, d, r2))) {
                                        if (ne_rd32(g + esi + 0x18u) != F30_DYNDEL) { local_skips++; skip = 1; }
                                    }
                                }
                            }
                        }
                    }
                } else if (list_allow_f30 && far30_mode != 0 && f30_on) {
                    skip = f30_skip_other(g, esi);
                }
                if (!skip) {
                    if (main) {
                        ne_wr32(g + A_CURSUB, main);
                        if (__builtin_expect(far30_mode == 9 || far30_mode == 8, 0)) ne_run_census(&c, esp - 0x10, main, esi, 0x46F8E6u, 0x46F8C0u, 0);
                        else run_sub(&c, NE_SLOT_MAIN, esp - 0x10, main, esi, 0x46F8E6u, 0x46F8C0u, 0);
                        ne_wr32(g + A_CURSUB, 0);
                    }
                    ne_sh_note(idx, g, esi);
                    if (has) {
                        const uint32_t td1 = ne_rd32(g + esi + 0x34);
                        const int child_allow_f30 = list_allow_f30 && td1 != pd0 && td1 != pd1;
                        obj_children(&c, esp - 0x10, esi, child_allow_f30, idx);
                    }
                    if (next == edi) break;
                    edi = ne_rd32(g + listva);
                    if (!edi) break;
                } else {
                    ne_sh_note(idx, g, esi);
                    if (has) { local_skip_sub++; if (idx < 6u) ne_sh.ok[idx] = 0u; }
                    if (next == edi) break;
                }
            } else {
                ne_sh_note(idx, g, esi);
                if (next == edi) break;
            }
            esi = next;
        }
    }
    if (local_skips) f30_skip_calls += local_skips;
    if (local_skip_sub) f30_skip_sub += local_skip_sub;
    if (idx < 6u && ne_sh.ok[idx]) { ne_sh.head[idx] = ne_rd32(g + listva); ne_sh.gen[idx] = sa2v_obj_list_gen; }
    /* Wave 33C: flush batched Dry Lagoon butterfly swarm job to Core 1 once per tick */
    { extern volatile uint32_t sa2v_dj_batch_pending __attribute__((weak)); extern void sa2v_dj_flush_batch(void *, void *) __attribute__((weak));
      if (&sa2v_dj_batch_pending && __builtin_expect(sa2v_dj_batch_pending != 0, 0)) sa2v_dj_flush_batch(state, g); }
    ne_wr32(s + NE_ESI, saved_esi);
    ne_wr32(s + NE_ESP, esp + 4);   /* the function's own `ret` */
    MARK(0x46F8C0u);
    return memory;
}

/* =============================================================================================================
 * Display pass
 * ============================================================================================================= */
/* per display slot: the guest return address of the callback `call eax` per call site context (VERIFIED from the disassembly of
 * 0x470010 / 0x46F920..0x46FAB0): ctx 0 = list 0 loop (0x46F920 for slot 0x14), 1 = list 1 loop, 2 = the four main lists, 3 = the
 * child walker (walker_cb) */
static const struct { uint32_t slot; uint32_t cb[4], walker_cb; } dsl[5] = {
    /* 0x14 */ { 0x14, {0x46F941, 0, 0x470091, 0x46F991}, 0x46F991 },
    /* 0x1C */ { 0x1C, {0x4701F1, 0x470231, 0x47028E, 0x46F9E1}, 0x46F9E1 },
    /* 0x20 */ { 0x20, {0, 0x470102, 0, 0x46FA31}, 0x46FA31 },
    /* 0x24 */ { 0x24, {0x4702E1, 0x470321, 0x47037E, 0x46FA81}, 0x46FA81 },
    /* 0x28 */ { 0x28, {0x4703D1, 0x470411, 0x47046E, 0x46FAD1}, 0x46FAD1 },
};

extern int sa2v_sh_pre; extern uint8_t sa2v_shpre_clean __attribute__((weak)); int sa2v_shpre_try(uint8_t *g, uint32_t target, uint32_t task); int sa2v_shpre_vpre(uint8_t *g, uint32_t target, uint32_t task); void sa2v_shpre_vpost(uint8_t *g);   /* sa2v_shpre.c */
extern int sa2v_objbake __attribute__((weak)); void sa2v_objbake_pre(const uint8_t *g, uint32_t task, uint32_t tgt) __attribute__((weak)); void sa2v_objbake_post(void) __attribute__((weak));
extern int sa2v_obj_world __attribute__((weak)); void sa2v_ow_pass_begin(void *s, const uint8_t *g, int pass_tag) __attribute__((weak)); int sa2v_ow_try_skip(const uint8_t *g, uint32_t task, uint32_t tgt) __attribute__((weak)); int sa2v_ow_pre(const uint8_t *g, uint32_t task, uint32_t tgt) __attribute__((weak)); void sa2v_ow_post(const uint8_t *g) __attribute__((weak)); void sa2v_ow_pass_flush(void *s, const uint8_t *g, int pass_tag) __attribute__((weak));
static uint32_t ne_skip_poll_n;
static inline __attribute__((always_inline)) void ne_shpre_dirty(void) {
    if (&sa2v_shpre_clean) sa2v_shpre_clean = 0u;
}
static inline __attribute__((always_inline)) void disp_cb_ex(ne_ctx *c, uint32_t esp, uint32_t target, uint32_t task, uint32_t ret, int relax_on, int ow_en, int sh_mode) {
    if (__builtin_expect(relax_on, 0) && SA2V_RELAX_SKIP_CB(c->g, task, target)) return;   /* relax_cull (default off) */
    int owr = 0;
    if (__builtin_expect(ow_en, 1)) {
        owr = sa2v_ow_try_skip(c->g, task, target);
        if (owr == 1) { if (!(++ne_skip_poll_n & 15u)) ne_poll(c->s, c->g, esp - 0x10); return; }
    }
    int pv = 0;
    if (__builtin_expect(sh_mode != 0, 1) &&
        (uint32_t)(target - 0x48A390u) <= (0x6E7340u - 0x48A390u) &&
        ((0x675BAE73u >> ((target >> 4) & 31u)) & 1u)) {
        if (__builtin_expect(sh_mode == 1, 1)) { if (sa2v_shpre_try(c->g, target, task)) { if (!(++ne_skip_poll_n & 15u)) ne_poll(c->s, c->g, esp - 0x10); return; } }
        else pv = sa2v_shpre_vpre(c->g, target, task);
    }
    if (__builtin_expect(ow_en && owr < 0, 0)) {
        const int owr2 = sa2v_ow_pre(c->g, task, target);
        if (owr2 == 1) { if (!(++ne_skip_poll_n & 15u)) ne_poll(c->s, c->g, esp - 0x10); return; }
        if (owr2 == 2) {
            ne_wr32(c->g + A_CURSUB, target);
            run_sub(c, NE_SLOT_DISP, esp, target, task, ret, 0x470010u, 0);
            ne_wr32(c->g + A_CURSUB, 0);
            sa2v_ow_post(c->g);
            ne_shpre_dirty();
            return;
        }
    }
    ne_wr32(c->g + A_CURSUB, target);
    if (__builtin_expect(&sa2v_objbake != NULL && sa2v_objbake != 0, 0) && target == 0x76F060u) {
        sa2v_objbake_pre(c->g, task, target);
        run_sub(c, NE_SLOT_DISP, esp, target, task, ret, 0x470010u, 0);
        sa2v_objbake_post();
        ne_wr32(c->g + A_CURSUB, 0);
        ne_shpre_dirty();
        if (__builtin_expect(pv, 0)) sa2v_shpre_vpost(c->g);
        return;
    }
    if (__builtin_expect(sa2v_cg_nat != 0, 0) && (target == 0x771DD0u || target == 0x772850u || target == 0x50A9C0u || target == 0x50AB50u)) {
        if (target == 0x771DD0u) { cg_run_771dd0(c, esp, task); ne_wr32(c->g + A_CURSUB, 0); ne_shpre_dirty(); ne_poll(c->s, c->g, esp - 0x10); if (__builtin_expect(pv, 0)) sa2v_shpre_vpost(c->g); return; }
        if (target == 0x772850u && cg_run_772850(c, esp, task)) { ne_wr32(c->g + A_CURSUB, 0); ne_shpre_dirty(); ne_poll(c->s, c->g, esp - 0x10); if (__builtin_expect(pv, 0)) sa2v_shpre_vpost(c->g); return; }
        if (target == 0x50A9C0u || target == 0x50AB50u) { cg_run_echaos_disp(c, esp, task, target); ne_wr32(c->g + A_CURSUB, 0); ne_shpre_dirty(); ne_poll(c->s, c->g, esp - 0x10); if (__builtin_expect(pv, 0)) sa2v_shpre_vpost(c->g); return; }
    }
    run_sub(c, NE_SLOT_DISP, esp, target, task, ret, 0x470010u, 0);
    ne_wr32(c->g + A_CURSUB, 0);
    ne_shpre_dirty();
    if (__builtin_expect(pv, 0)) sa2v_shpre_vpost(c->g);
}
static inline __attribute__((always_inline)) void disp_cb(ne_ctx *c, uint32_t esp, uint32_t target, uint32_t task, uint32_t ret) {
    const int sh_mode = sa2v_sh_pre;
    const int ow_en = (&sa2v_obj_world != NULL && sa2v_obj_world != 0 && sh_mode != 2 && &sa2v_ow_try_skip != NULL);
    disp_cb_ex(c, esp, target, task, ret, sa2v_relax_cull != 0, ow_en, sh_mode);
}

/* Wave 46: native consecutive run-batchers for 0x5D5730 (GUN boss additive sprites: Big Foot / Hot Shot / Flying Dog)
 * and 0x75E8F0 (Walker missile/jet smoke quads: Tails1 / Eggman / Eternal Engine / all Walker stages).
 * Eliminates 350-400x per-frame fog toggles, translated njDrawSprite3D, and 4-vert DrawPrimitiveUP bursts! */
static inline uint32_t ne_call_exact(ne_ctx *c, uint32_t esp, uint32_t va, uint32_t eax, uint32_t ecx, uint32_t edx, unsigned nargs, const uint32_t *args) {
    uint8_t *s = (uint8_t *)c->s, *g = c->g;
    const uint32_t sv_ebx = ne_rd32(s + NE_EBX), sv_esi = ne_rd32(s + NE_ESI), sv_edi = ne_rd32(s + NE_EDI), sv_ebp = ne_rd32(s + NE_EBP);
    uint32_t sp = esp - (nargs + 1u) * 4u;
    for (unsigned i = 0; i < nargs; i++) ne_wr32(g + sp + 4u + i * 4u, args[i]);
    ne_wr32(g + sp, 0x00470010u);
    ne_wr32(s + NE_ESP, sp);
    ne_wr32(s + NE_EAX, eax);
    ne_wr32(s + NE_ECX, ecx);
    ne_wr32(s + NE_EDX, edx);
    __remill_function_call(s, va, g);
    const uint32_t ret = ne_rd32(s + NE_EAX);
    ne_wr32(s + NE_EBX, sv_ebx); ne_wr32(s + NE_ESI, sv_esi); ne_wr32(s + NE_EDI, sv_edi); ne_wr32(s + NE_EBP, sv_ebp);
    ne_wr32(s + NE_ESP, esp);
    return ret;
}

static inline int ne_batch_ok(void) {
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    extern int sa2v_d3d9_lbk_dryrun __attribute__((weak));
    if (!&sa2v_d3d9_up_trilist) return 0;
    if (&sa2v_d3d9_lbk_dryrun && sa2v_d3d9_lbk_dryrun) return 0;
    if (sa2v_relax_cull || sa2v_sh_pre == 2 || sa2v_ne_prof) return 0;
    return 1;
}

static int ne_batch_5d5730(ne_ctx *c, uint32_t esp, const uint32_t *tasks, unsigned n) {
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    uint8_t *g = c->g;
    const uint32_t ctx = ne_rd32(g + 0x02670544u);
    const uint32_t mptr = ne_rd32(g + 0x01A557FCu);
    const uint32_t up_base = ne_rd32(g + 0x01933EF8u);
    if (!ctx || !mptr || !up_base) return 0;
    const uint32_t tlist_arr = ne_rd32(g + 0x01133BF8u);
    if (!tlist_arr) return 0;
    const uint32_t ttex = ne_rd32(g + tlist_arr + 8u);
    if (!ttex) return 0;
    const uint32_t tsurf = ne_rd32(g + ttex + 0x0Cu);
    if (!tsurf) return 0;
    /* Set up fog OFF, additive blend, texlist 0x1133BF8 texid 0, and sprite pipeline ONCE for all N sprites */
    g[0x025EFFCCu] = 0u;
    if (ne_rd32(g + 0x01A55808u) == 0u) {
        const uint32_t fargs[4] = { 0u, ne_rd32(g + 0x019341C4u), ne_rd32(g + 0x019341C8u), ne_rd32(g + 0x019341C0u) };
        ne_call_exact(c, esp - 0x20u, 0x00420510u, 0u, 0u, 0u, 4u, fargs);
    }
    ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x84000000u);
    ne_wr32(g + ctx + 0x20u, 0x01133BF8u);
    ne_wr32(g + ctx + 0x28u, 0u);
    ne_wr32(g + ctx + 0x08u, tsurf + 4u);
    ne_wr32(g + ctx + 0x14u, ne_rd32(g + tsurf));
    ne_call_exact(c, esp - 0x20u, 0x00429070u, 0u, 0u, 0u, 0u, NULL);
    ne_call_exact(c, esp - 0x20u, 0x004293B0u, 0u, 0u, 0u, 0u, NULL);
    ne_call_exact(c, esp - 0x20u, 0x004292E0u, 0u, 0u, 0u, 0u, NULL);
    const uint32_t fmt = ne_rd32(g + 0x0174F7E8u);
    const uint32_t vd = (fmt >= 0x10000u) ? ne_rd32(g + fmt + 0x1Cu) : 0u;
    const uint32_t dev = ne_rd32(g + 0x01A557C0u);
    if (!vd || dev < 0x10000u) return 0;
    float M[12]; memcpy(M, g + mptr, 48);
    const float proj = ne_rdf(g + 0x02670318u);
    const float sx = ne_rdf(g + 0x0267031Cu), sy = ne_rdf(g + 0x02670320u);
    const float nz = ne_rdf(g + 0x00B087CCu);
    typedef struct { float x, y, z; uint32_t col; float u, v; } sp_vtx;
    unsigned pos = 0u;
    int set_decl = 1;
    while (pos < n) {
        const unsigned chunk = (n - pos > 256u) ? 256u : (n - pos);
        const uint32_t need = chunk * 6u * 24u;
        uint32_t up_off = ne_rd32(g + 0x01933F0Cu);
        if (up_off + need > 0x00038000u) up_off = 0u;   /* wrap inside SA2's 256 KB GX UP buffer */
        sp_vtx *out = (sp_vtx *)(g + up_base + up_off);
        unsigned nq = 0u;
        for (unsigned k = 0u; k < chunk; k++) {
            const uint32_t d1 = ne_rd32(g + tasks[pos + k] + 0x34u);
            if (!d1) continue;
            const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
            const float alpha = ne_rdf(g + d1 + 0x20u), scale = ne_rdf(g + d1 + 0x28u);
            const float vx = M[0]*px + M[1]*py + M[2]*pz + M[3];
            const float vy = M[4]*px + M[5]*py + M[6]*pz + M[7];
            const float vz = M[8]*px + M[9]*py + M[10]*pz + M[11];
            const float zc = (vz < nz) ? vz : nz;
            if (!(zc < -1e-5f)) continue;
            const float invz = proj / (-zc);
            const float cx = vx * sx * invz + 320.0f;
            const float cy = 240.0f - vy * sy * invz;
            const float dx = 16.0f * scale * invz * sx;
            const float dy = 16.0f * scale * invz * sy;
            const float x0 = (cx - dx) * zc, x1 = (cx + dx) * zc;
            const float y0 = (cy - dy) * zc, y1 = (cy + dy) * zc;
            float af = alpha * 255.0f;
            if (af < 0.0f) af = 0.0f; else if (af > 255.0f) af = 255.0f;
            const uint32_t col = ((uint32_t)(int32_t)af & 0xFFu) * 0x01010101u;
            sp_vtx *q = &out[nq * 6u];
            q[0] = (sp_vtx){ x0, y0, zc, col, 0.0f, 0.0f };
            q[1] = (sp_vtx){ x0, y1, zc, col, 0.0f, 1.0f };
            q[2] = (sp_vtx){ x1, y0, zc, col, 1.0f, 0.0f };
            q[3] = (sp_vtx){ x1, y0, zc, col, 1.0f, 0.0f };
            q[4] = (sp_vtx){ x0, y1, zc, col, 0.0f, 1.0f };
            q[5] = (sp_vtx){ x1, y1, zc, col, 1.0f, 1.0f };
            nq++;
        }
        if (nq) {
            ne_wr32(g + 0x01933F0Cu, up_off + nq * 6u * 24u);
            if (!sa2v_d3d9_up_trilist((const uint8_t *)out, 2u * nq, 24u, set_decl ? vd : 0u)) return 0;
            ne_wr32(g + dev + 0x60u, vd); ne_wr32(g + dev + 0x64u, 0u);
            set_decl = 0;
        }
        pos += chunk;
    }
    /* Restore global color, blend, and fog ONCE */
    const float z0 = ne_rdf(g + 0x008AF004u);
    ne_wrf(g + 0x025EFFD0u, z0); ne_wrf(g + 0x025EFFD4u, z0);
    ne_wrf(g + 0x025EFFD8u, z0); ne_wrf(g + 0x025EFFDCu, z0);
    g[0x025EFFCCu] = 1u;
    ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    if (ne_rd32(g + 0x01A55808u) == 0u) {
        const uint32_t fargs[4] = { ne_rd32(g + 0x0193411Cu), ne_rd32(g + 0x019341C4u), ne_rd32(g + 0x019341C8u), ne_rd32(g + 0x019341C0u) };
        ne_call_exact(c, esp - 0x20u, 0x00420510u, 0u, 0u, 0u, 4u, fargs);
    }
    cn.disp_native += n;
    return 1;
}

static int ne_batch_75e8f0(ne_ctx *c, uint32_t esp, const uint32_t *tasks, unsigned n) {
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    uint8_t *g = c->g;
    const uint32_t ctx = ne_rd32(g + 0x02670544u);
    const uint32_t mptr = ne_rd32(g + 0x01A557FCu);
    const uint32_t up_base = ne_rd32(g + 0x01933EF8u);
    const uint32_t dev = ne_rd32(g + 0x01A557C0u);
    const uint32_t cam_idx = ne_rd32(g + 0x01DD92A0u);
    if (!ctx || !mptr || !up_base || !dev || cam_idx > 1u) return 0;
    const uint32_t cam_ptr = ne_rd32(g + 0x01DD92B0u + 4u * cam_idx);
    if (!cam_ptr) return 0;
    /* Read template quad vertices from 0x00A07598 (4x 24-byte NJS_TEXTURE_VTX: x,y,z,u,v,col) */
    typedef struct { float x, y, z, u, v; uint32_t col; } tpl_vtx;
    typedef struct { float x, y, z; uint32_t col; float u, v; } sp_vtx;
    tpl_vtx tpl[4]; memcpy(tpl, g + 0x00A07598u, sizeof tpl);
    /* Build R = Rz(az) * Ry(ay) * Rx(ax) matching 0x427680 / 0x4275B0 / 0x4274E0 */
    const int32_t ax = (int32_t)ne_rd32(g + cam_ptr + 0x0Cu);
    const int32_t ay = (int32_t)ne_rd32(g + cam_ptr + 0x10u);
    const int32_t az = (int32_t)ne_rd32(g + cam_ptr + 0x14u);
    float R[12] = { 1,0,0,0, 0,1,0,0, 0,0,1,0 };
    const float k2pi = 6.2831853071795864769f / 65536.0f;
    if (az) {
        const float s = sinf((float)(az & 0xFFFF) * k2pi), co = cosf((float)(az & 0xFFFF) * k2pi);
        const float a0 = R[0], b0 = R[1], a4 = R[4], b4 = R[5], a8 = R[8], b8 = R[9];
        R[0] = b0*s + a0*co; R[1] = b0*co - a0*s;
        R[4] = b4*s + a4*co; R[5] = b4*co - a4*s;
        R[8] = b8*s + a8*co; R[9] = b8*co - a8*s;
    }
    if (ay) {
        const float s = sinf((float)(ay & 0xFFFF) * k2pi), co = cosf((float)(ay & 0xFFFF) * k2pi);
        const float a0 = R[0], b0 = R[2], a4 = R[4], b4 = R[6], a8 = R[8], b8 = R[10];
        R[0] = a0*co - b0*s; R[2] = b0*co + a0*s;
        R[4] = a4*co - b4*s; R[6] = b4*co + a4*s;
        R[8] = a8*co - b8*s; R[10] = b8*co + a8*s;
    }
    if (ax) {
        const float s = sinf((float)(ax & 0xFFFF) * k2pi), co = cosf((float)(ax & 0xFFFF) * k2pi);
        const float a0 = R[1], b0 = R[2], a4 = R[5], b4 = R[6], a8 = R[9], b8 = R[10];
        R[1] = b0*s + a0*co; R[2] = b0*co - a0*s;
        R[5] = b4*s + a4*co; R[6] = b4*co - a4*s;
        R[9] = b8*s + a8*co; R[10] = b8*co - a8*s;
    }
    /* Pre-rotate the 4 unit-scale template corners: corner_i = R * (tpl[i].xyz) */
    float cx[4], cy[4], cz[4];
    for (int i = 0; i < 4; i++) {
        cx[i] = R[0]*tpl[i].x + R[1]*tpl[i].y + R[2]*tpl[i].z;
        cy[i] = R[4]*tpl[i].x + R[5]*tpl[i].y + R[6]*tpl[i].z;
        cz[i] = R[8]*tpl[i].x + R[9]*tpl[i].y + R[10]*tpl[i].z;
    }
    /* Bucket puffs by (texlist, texid) — additive SRCALPHA,ONE with ZWRITE=0 is commutative */
    struct { uint32_t tlist, tid; uint16_t cnt; uint16_t idx[256]; } bk[8];
    unsigned nbk = 0u;
    for (unsigned k = 0u; k < n; k++) {
        const uint32_t d1 = ne_rd32(g + tasks[k] + 0x34u);
        if (!d1) continue;
        const int8_t pnum = (int8_t)g[d1 + 1u];
        const uint32_t ptask = (pnum >= 0 && pnum < 8) ? ne_rd32(g + 0x01DEA6E0u + 4u * (uint32_t)pnum) : 0u;
        const uint32_t pco2 = ptask ? ne_rd32(g + ptask + 0x40u) : 0u;
        const uint32_t tlist = pco2 ? ne_rd32(g + pco2 + 0x444u) : 0u;
        if (!tlist || !ne_rd32(g + tlist)) return 0;
        const uint32_t tid = (uint32_t)g[d1 + 3u] + 0x1Du;
        unsigned bi = 0u;
        for (; bi < nbk; bi++) if (bk[bi].tlist == tlist && bk[bi].tid == tid && bk[bi].cnt < 256u) break;
        if (bi == nbk) {
            if (nbk >= 8u) return 0;
            bk[nbk].tlist = tlist; bk[nbk].tid = tid; bk[nbk].cnt = 0u;
            nbk++;
        }
        bk[bi].idx[bk[bi].cnt++] = (uint16_t)k;
    }
    if (!nbk) return 1;
    /* Set up fog OFF, additive blend, and upload M_cam ONCE */
    g[0x025EFFCCu] = 0u;
    ne_call_exact(c, esp - 0x20u, 0x0042A870u, 0u, 0u, 0u, 0u, NULL);
    ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x84000000u);
    /* Transpose 3x4 M_cam into 4x4 at 0x01AF1160 and call 0x424350(eax=0x01AF1160, [esp]=[0x1A557BC]) */
    float Mc[12]; memcpy(Mc, g + mptr, 48);
    float Mt[16] = {
        Mc[0], Mc[4], Mc[8],  0.0f,
        Mc[1], Mc[5], Mc[9],  0.0f,
        Mc[2], Mc[6], Mc[10], 0.0f,
        Mc[3], Mc[7], Mc[11], 1.0f,
    };
    memcpy(g + 0x01AF1160u, Mt, 64);
    const uint32_t mslot = ne_rd32(g + 0x01A557BCu);
    ne_call_exact(c, esp - 0x20u, 0x00424350u, 0x01AF1160u, 0u, 0u, 1u, &mslot);
    /* Put constant 1.0f in guest scratch stack for dev->vtable[0xF8](dev, 0, 0x9B, &one, 1) */
    const uint32_t one_ga = esp - 0x10u;
    ne_wrf(g + one_ga, 1.0f);
    const uint32_t vfn_f8 = ne_rd32(g + ne_rd32(g + dev) + 0xF8u);
    for (unsigned bi = 0u; bi < nbk; bi++) {
        const uint32_t tlist = bk[bi].tlist, tid = bk[bi].tid;
        const uint32_t tarr = ne_rd32(g + tlist);
        const uint32_t ttex = ne_rd32(g + tarr + 12u * tid + 8u);
        if (!ttex) continue;
        const uint32_t tsurf = ne_rd32(g + ttex + 0x0Cu);
        if (!tsurf) continue;
        ne_wr32(g + ctx + 0x20u, tlist);
        ne_wr32(g + ctx + 0x28u, tid);
        ne_wr32(g + ctx + 0x08u, tsurf + 4u);
        ne_wr32(g + ctx + 0x14u, ne_rd32(g + tsurf));
        ne_call_exact(c, esp - 0x20u, 0x0041B1F0u, 1u, 0u, 0u, 0u, NULL);
        ne_call_exact(c, esp - 0x20u, 0x004293B0u, 0u, 0u, 0u, 0u, NULL);
        const uint32_t fmt = ne_rd32(g + 0x0174F7FCu);
        const uint32_t vd = (fmt >= 0x10000u) ? ne_rd32(g + fmt + 0x1Cu) : 0u;
        if (!vd) return 0;
        ne_wr32(g + 0x0174F7E8u, fmt);
        ne_call_exact(c, esp - 0x20u, 0x00429330u, 0u, 0u, 0u, 0u, NULL);
        ne_call_exact(c, esp - 0x20u, 0x00429420u, 0u, 0u, 0u, 0u, NULL);
        const uint32_t cargs[4] = { 0u, 0x9Bu, one_ga, 1u };
        ne_call_exact(c, esp - 0x20u, vfn_f8, 0u, dev, 0u, 4u, cargs);
        ne_call_exact(c, esp - 0x20u, 0x0041FC30u, 4u, 0x3Cu, 0u, 0u, NULL);
        const unsigned cnt = bk[bi].cnt;
        const uint32_t need = cnt * 6u * 24u;
        uint32_t up_off = ne_rd32(g + 0x01933F0Cu);
        if (up_off + need > 0x00038000u) up_off = 0u;
        sp_vtx *out = (sp_vtx *)(g + up_base + up_off);
        for (unsigned j = 0u; j < cnt; j++) {
            const uint32_t d1 = ne_rd32(g + tasks[bk[bi].idx[j]] + 0x34u);
            const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
            const float alpha = ne_rdf(g + d1 + 0x20u), sc = ne_rdf(g + d1 + 0x28u);
            float af = alpha * 255.0f;
            if (af < 0.0f) af = 0.0f; else if (af > 255.0f) af = 255.0f;
            const uint32_t col = ((uint32_t)(int32_t)af & 0xFFu) * 0x01010101u;
            sp_vtx v[4];
            for (int vi = 0; vi < 4; vi++) {
                v[vi].x = px + sc * cx[vi]; v[vi].y = py + sc * cy[vi]; v[vi].z = pz + sc * cz[vi];
                v[vi].col = col; v[vi].u = tpl[vi].u; v[vi].v = tpl[vi].v;
            }
            sp_vtx *q = &out[j * 6u];
            q[0] = v[0]; q[1] = v[1]; q[2] = v[2];
            q[3] = v[2]; q[4] = v[1]; q[5] = v[3];
        }
        ne_wr32(g + 0x01933F0Cu, up_off + need);
        if (!sa2v_d3d9_up_trilist((const uint8_t *)out, 2u * cnt, 24u, vd)) return 0;
        ne_wr32(g + dev + 0x60u, vd); ne_wr32(g + dev + 0x64u, 0u);
    }
    /* Restore global color, blend, and fog ONCE */
    const float z0 = ne_rdf(g + 0x008AF004u);
    ne_wrf(g + 0x025EFFD0u, z0); ne_wrf(g + 0x025EFFD4u, z0);
    ne_wrf(g + 0x025EFFD8u, z0); ne_wrf(g + 0x025EFFDCu, z0);
    g[0x025EFFCCu] = 1u;
    ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    if (ne_rd32(g + 0x01A55808u) == 0u) {
        const uint32_t fargs[4] = { ne_rd32(g + 0x0193411Cu), ne_rd32(g + 0x019341C4u), ne_rd32(g + 0x019341C8u), ne_rd32(g + 0x019341C0u) };
        ne_call_exact(c, esp - 0x20u, 0x00420510u, 0u, 0u, 0u, 4u, fargs);
    }
    cn.disp_native += n;
    return 1;
}

/* Wave 47/48: batch consecutive Delayed1 (sx==1, +0x1C) 0x7593B0 walker/boss jet & exhaust quads into 1 DrawPrimitiveUP per (tlist, tid).
 * Exact match to 0x7593B0 disassembly: updates d1+0x14..0x1C from pco2+0x230..0x238 + d1+0x08..0x10, skips draw when [0x174B009]!=0,
 * template 0x00A0B490, tlist=[pco2+0x394], tid=d1[3]+9, 0x4292E0 + 0x781370 format (x,y,z,col,u,v). */
static int ne_batch_7593b0(ne_ctx *c, uint32_t esp, const uint32_t *tasks, unsigned n) {
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    uint8_t *g = c->g;
    const uint32_t ctx = ne_rd32(g + 0x02670544u);
    const uint32_t mptr = ne_rd32(g + 0x01A557FCu);
    const uint32_t up_base = ne_rd32(g + 0x01933EF8u);
    const uint32_t dev = ne_rd32(g + 0x01A557C0u);
    const uint32_t cam_idx = ne_rd32(g + 0x01DD92A0u);
    if (!ctx || !mptr || !up_base || !dev || cam_idx > 1u) return 0;
    const uint32_t cam_ptr = ne_rd32(g + 0x01DD92B0u + 4u * cam_idx);
    if (!cam_ptr) return 0;
    typedef struct { float x, y, z, u, v; uint32_t col; } tpl_vtx;
    typedef struct { float x, y, z; uint32_t col; float u, v; } sp_vtx;
    tpl_vtx tpl[4]; memcpy(tpl, g + 0x00A0B490u, sizeof tpl);
    const int32_t ax = (int32_t)ne_rd32(g + cam_ptr + 0x0Cu);
    const int32_t ay = (int32_t)ne_rd32(g + cam_ptr + 0x10u);
    const int32_t az = (int32_t)ne_rd32(g + cam_ptr + 0x14u);
    float R[12] = { 1,0,0,0, 0,1,0,0, 0,0,1,0 };
    const float k2pi = 6.2831853071795864769f / 65536.0f;
    if (az) {
        const float s = sinf((float)(az & 0xFFFF) * k2pi), co = cosf((float)(az & 0xFFFF) * k2pi);
        const float a0 = R[0], b0 = R[1], a4 = R[4], b4 = R[5], a8 = R[8], b8 = R[9];
        R[0] = b0*s + a0*co; R[1] = b0*co - a0*s;
        R[4] = b4*s + a4*co; R[5] = b4*co - a4*s;
        R[8] = b8*s + a8*co; R[9] = b8*co - a8*s;
    }
    if (ay) {
        const float s = sinf((float)(ay & 0xFFFF) * k2pi), co = cosf((float)(ay & 0xFFFF) * k2pi);
        const float a0 = R[0], b0 = R[2], a4 = R[4], b4 = R[6], a8 = R[8], b8 = R[10];
        R[0] = a0*co - b0*s; R[2] = b0*co + a0*s;
        R[4] = a4*co - b4*s; R[6] = b4*co + a4*s;
        R[8] = a8*co - b8*s; R[10] = b8*co + a8*s;
    }
    if (ax) {
        const float s = sinf((float)(ax & 0xFFFF) * k2pi), co = cosf((float)(ax & 0xFFFF) * k2pi);
        const float a0 = R[1], b0 = R[2], a4 = R[5], b4 = R[6], a8 = R[9], b8 = R[10];
        R[1] = b0*s + a0*co; R[2] = b0*co - a0*s;
        R[5] = b4*s + a4*co; R[6] = b4*co - a4*s;
        R[9] = b8*s + a8*co; R[10] = b8*co - a8*s;
    }
    float cx[4], cy[4], cz[4];
    for (int i = 0; i < 4; i++) {
        cx[i] = R[0]*tpl[i].x + R[1]*tpl[i].y + R[2]*tpl[i].z;
        cy[i] = R[4]*tpl[i].x + R[5]*tpl[i].y + R[6]*tpl[i].z;
        cz[i] = R[8]*tpl[i].x + R[9]*tpl[i].y + R[10]*tpl[i].z;
    }
    /* Pre-validate and bucket by (tlist, tid); update d1+0x14..0x1C for every task matching 0x75945C..0x759492 */
    const int skip_draw = (g[0x0174B009u] != 0u);
    struct { uint32_t tlist, tid; uint16_t cnt; uint16_t idx[256]; } bk[8];
    unsigned nbk = 0u;
    for (unsigned k = 0u; k < n; k++) {
        const uint32_t d1 = ne_rd32(g + tasks[k] + 0x34u);
        if (!d1) return 0;
        const int8_t pnum = (int8_t)g[d1 + 1u];
        const uint32_t ptask = (pnum >= 0 && pnum < 8) ? ne_rd32(g + 0x01DEA6E0u + 4u * (uint32_t)pnum) : 0u;
        const uint32_t pco2 = ptask ? ne_rd32(g + ptask + 0x40u) : 0u;
        const uint32_t tlist = pco2 ? ne_rd32(g + pco2 + 0x394u) : 0u;
        if (!tlist || !ne_rd32(g + tlist)) return 0;
        if (skip_draw) continue;
        const uint32_t tid = (uint32_t)g[d1 + 3u] + 9u;
        unsigned bi = 0u;
        for (; bi < nbk; bi++) if (bk[bi].tlist == tlist && bk[bi].tid == tid && bk[bi].cnt < 256u) break;
        if (bi == nbk) {
            if (nbk >= 8u) return 0;
            bk[nbk].tlist = tlist; bk[nbk].tid = tid; bk[nbk].cnt = 0u;
            nbk++;
        }
        bk[bi].idx[bk[bi].cnt++] = (uint16_t)k;
    }
    /* Apply d1+0x14..0x1C position update side-effect to every task in the run */
    for (unsigned k = 0u; k < n; k++) {
        const uint32_t d1 = ne_rd32(g + tasks[k] + 0x34u);
        const int8_t pnum = (int8_t)g[d1 + 1u];
        const uint32_t ptask = ne_rd32(g + 0x01DEA6E0u + 4u * (uint32_t)pnum);
        const uint32_t pco2 = ne_rd32(g + ptask + 0x40u);
        ne_wrf(g + d1 + 0x14u, ne_rdf(g + pco2 + 0x230u) + ne_rdf(g + d1 + 0x08u));
        ne_wrf(g + d1 + 0x18u, ne_rdf(g + pco2 + 0x234u) + ne_rdf(g + d1 + 0x0Cu));
        ne_wrf(g + d1 + 0x1Cu, ne_rdf(g + pco2 + 0x238u) + ne_rdf(g + d1 + 0x10u));
    }
    if (skip_draw || !nbk) { cn.disp_native += n; return 1; }
    g[0x025EFFCCu] = 0u;
    ne_call_exact(c, esp - 0x20u, 0x0042A870u, 0u, 0u, 0u, 0u, NULL);
    ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x84000000u);
    float Mc[12]; memcpy(Mc, g + mptr, 48);
    float Mt[16] = {
        Mc[0], Mc[4], Mc[8],  0.0f,
        Mc[1], Mc[5], Mc[9],  0.0f,
        Mc[2], Mc[6], Mc[10], 0.0f,
        Mc[3], Mc[7], Mc[11], 1.0f,
    };
    memcpy(g + 0x01AF1160u, Mt, 64);
    const uint32_t mslot = ne_rd32(g + 0x01A557BCu);
    ne_call_exact(c, esp - 0x20u, 0x00424350u, 0x01AF1160u, 0u, 0u, 1u, &mslot);
    for (unsigned bi = 0u; bi < nbk; bi++) {
        const uint32_t tlist = bk[bi].tlist, tid = bk[bi].tid;
        const uint32_t tarr = ne_rd32(g + tlist);
        const uint32_t ttex = ne_rd32(g + tarr + 12u * tid + 8u);
        if (!ttex) continue;
        const uint32_t tsurf = ne_rd32(g + ttex + 0x0Cu);
        if (!tsurf) continue;
        ne_wr32(g + ctx + 0x20u, tlist);
        ne_wr32(g + ctx + 0x28u, tid);
        ne_wr32(g + ctx + 0x08u, tsurf + 4u);
        ne_wr32(g + ctx + 0x14u, ne_rd32(g + tsurf));
        ne_call_exact(c, esp - 0x20u, 0x0041B1F0u, 1u, 0u, 0u, 0u, NULL);
        ne_call_exact(c, esp - 0x20u, 0x004293B0u, 0u, 0u, 0u, 0u, NULL);
        ne_call_exact(c, esp - 0x20u, 0x004292E0u, 0u, 0u, 0u, 0u, NULL);
        const uint32_t fmt = ne_rd32(g + 0x0174F7E8u);
        const uint32_t vd = (fmt >= 0x10000u) ? ne_rd32(g + fmt + 0x1Cu) : 0u;
        if (!vd) return 0;
        const unsigned cnt = bk[bi].cnt;
        const uint32_t need = cnt * 6u * 24u;
        uint32_t up_off = ne_rd32(g + 0x01933F0Cu);
        if (up_off + need > 0x00038000u) up_off = 0u;
        sp_vtx *out = (sp_vtx *)(g + up_base + up_off);
        for (unsigned j = 0u; j < cnt; j++) {
            const uint32_t d1 = ne_rd32(g + tasks[bk[bi].idx[j]] + 0x34u);
            const float px = ne_rdf(g + d1 + 0x14u), py = ne_rdf(g + d1 + 0x18u), pz = ne_rdf(g + d1 + 0x1Cu);
            const float alpha = ne_rdf(g + d1 + 0x20u), sc = ne_rdf(g + d1 + 0x28u);
            float af = alpha * 255.0f;
            if (af < 0.0f) af = 0.0f; else if (af > 255.0f) af = 255.0f;
            const uint32_t col = ((uint32_t)(int32_t)af & 0xFFu) * 0x01010101u;
            sp_vtx v[4];
            for (int vi = 0; vi < 4; vi++) {
                v[vi].x = px + sc * cx[vi]; v[vi].y = py + sc * cy[vi]; v[vi].z = pz + sc * cz[vi];
                v[vi].col = col; v[vi].u = tpl[vi].u; v[vi].v = tpl[vi].v;
            }
            sp_vtx *q = &out[j * 6u];
            q[0] = v[0]; q[1] = v[1]; q[2] = v[2];
            q[3] = v[2]; q[4] = v[1]; q[5] = v[3];
        }
        ne_wr32(g + 0x01933F0Cu, up_off + need);
        if (!sa2v_d3d9_up_trilist((const uint8_t *)out, 2u * cnt, 24u, vd)) return 0;
        ne_wr32(g + dev + 0x60u, vd); ne_wr32(g + dev + 0x64u, 0u);
    }
    const float z0 = ne_rdf(g + 0x008AF004u);
    ne_wrf(g + 0x025EFFD0u, z0); ne_wrf(g + 0x025EFFD4u, z0);
    ne_wrf(g + 0x025EFFD8u, z0); ne_wrf(g + 0x025EFFDCu, z0);
    g[0x025EFFCCu] = 1u;
    ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    if (ne_rd32(g + 0x01A55808u) == 0u) {
        const uint32_t fargs[4] = { ne_rd32(g + 0x0193411Cu), ne_rd32(g + 0x019341C4u), ne_rd32(g + 0x019341C8u), ne_rd32(g + 0x019341C0u) };
        ne_call_exact(c, esp - 0x20u, 0x00420510u, 0u, 0u, 0u, 4u, fargs);
    }
    cn.disp_native += n;
    return 1;
}

/* Wave 49: batch consecutive Delayed1 (sx==1, +0x1C) 0x5D6BA0 BossGroboMSmokeCExec crossed triangular prisms into 1 DrawPrimitiveUP.
 * Exact match to 0x5D6BA0 disassembly: d1=[task+0x34], idx=(int8_t)((double)u16[d1+6]*0.8), 2 planes (M*S(1.2,1.2,sz) and M*S*Rx(+0x4000)),
 * 0x780F60(1) once with M_cam, stride-16 (x,y,z,col) trilist (12 tris/task). */
static int ne_batch_5d6ba0(ne_ctx *c, uint32_t esp, const uint32_t *tasks, unsigned n) {
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    uint8_t *g = c->g;
    const uint32_t ctx = ne_rd32(g + 0x02670544u);
    const uint32_t mptr = ne_rd32(g + 0x01A557FCu);
    const uint32_t up_base = ne_rd32(g + 0x01933EF8u);
    const uint32_t dev = ne_rd32(g + 0x01A557C0u);
    if (!ctx || !mptr || !up_base || !dev || !sa2v_d3d9_up_trilist) return 0;
    static const uint32_t atab[17] = {
        0xff555555u, 0xe0555555u, 0xd0555555u, 0xc0555555u,
        0xb0555555u, 0xa0555555u, 0x90555555u, 0x80555555u,
        0x70555555u, 0x60555555u, 0x50555555u, 0x40555555u,
        0x30555555u, 0x20555555u, 0x10555555u, 0x00000000u, 0x00000000u
    };
    for (unsigned k = 0u; k < n; k++) {
        const uint32_t d1 = ne_rd32(g + tasks[k] + 0x34u);
        if (!d1) return 0;
        const int32_t idx = (int8_t)(int32_t)((double)(uint16_t)ne_rd16(g + d1 + 6u) * 0.800000011920929);
        if (idx < 0 || idx > 15) return 0;
    }
    typedef struct { float x, y, z; uint32_t col; } v16_t;
    const float y0 = ne_rdf(g + 0x0165DFD4u);
    const float px43 = ne_rdf(g + 0x00906C00u);
    const float my25 = ne_rdf(g + 0x00A3329Cu);
    const float mx43 = ne_rdf(g + 0x00906BFCu);
    const float s12 = ne_rdf(g + 0x00C73C10u);
    const float lx[8] = { 0.0f, 0.0f, px43, px43, mx43, mx43, 0.0f, 0.0f };
    const float ly[8] = { y0,   y0,   my25, my25, my25, my25, y0,   y0   };
    const float lz[8] = { 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f };
    static const uint8_t strip_tri[18] = { 0,1,2, 2,1,3, 2,3,4, 4,3,5, 4,5,6, 6,5,7 };
    ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x84000000u);
    const uint32_t one = 1u;
    ne_call_exact(c, esp - 0x20u, 0x00780F60u, 0u, 0u, 0u, 1u, &one);
    const uint32_t fmt = ne_rd32(g + 0x0174F7E8u);
    const uint32_t vd = (fmt >= 0x10000u) ? ne_rd32(g + fmt + 0x1Cu) : 0u;
    if (!vd) {
        ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
        return 0;
    }
    const float k2pi = 6.2831853071795864769f / 65536.0f;
    unsigned off_k = 0u;
    while (off_k < n) {
        unsigned chunk = n - off_k;
        if (chunk > 256u) chunk = 256u;
        const uint32_t need = chunk * 36u * 16u; /* 12 tris * 3 verts * 16B */
        uint32_t up_off = ne_rd32(g + 0x01933F0Cu);
        if (up_off + need > 0x00038000u) up_off = 0u;
        v16_t *out = (v16_t *)(g + up_base + up_off);
        for (unsigned j = 0u; j < chunk; j++) {
            const uint32_t d1 = ne_rd32(g + tasks[off_k + j] + 0x34u);
            const int32_t idx = (int8_t)(int32_t)((double)(uint16_t)ne_rd16(g + d1 + 6u) * 0.800000011920929);
            const uint32_t c0 = atab[idx], c1 = atab[idx + 1];
            const float tx = ne_rdf(g + d1 + 0x14u), ty = ne_rdf(g + d1 + 0x18u), tz = ne_rdf(g + d1 + 0x1Cu);
            const float sz = ne_rdf(g + d1 + 0x20u);
            const int32_t ax = (int32_t)ne_rd32(g + d1 + 0x08u);
            const int32_t ay = (int32_t)ne_rd32(g + d1 + 0x0Cu);
            float R[9] = { 1,0,0, 0,1,0, 0,0,1 };
            if (ay) {
                const float s = sinf((float)(ay & 0xFFFF) * k2pi), co = cosf((float)(ay & 0xFFFF) * k2pi);
                const float a0 = R[0], b0 = R[2], a3 = R[3], b3 = R[5], a6 = R[6], b6 = R[8];
                R[0] = a0*co - b0*s; R[2] = b0*co + a0*s;
                R[3] = a3*co - b3*s; R[5] = b3*co + a3*s;
                R[6] = a6*co - b6*s; R[8] = b6*co + a6*s;
            }
            if (ax) {
                const float s = sinf((float)(ax & 0xFFFF) * k2pi), co = cosf((float)(ax & 0xFFFF) * k2pi);
                const float a0 = R[1], b0 = R[2], a3 = R[4], b3 = R[5], a6 = R[7], b6 = R[8];
                R[1] = b0*s + a0*co; R[2] = b0*co - a0*s;
                R[4] = b3*s + a3*co; R[5] = b3*co - a3*s;
                R[7] = b6*s + a6*co; R[8] = b6*co - a6*s;
            }
            /* Scaled columns of M_plane1 = T * Ry * Rx * diag(1.2, 1.2, sz) */
            const float c0x = R[0]*s12, c0y = R[3]*s12, c0z = R[6]*s12;
            const float c1x = R[1]*s12, c1y = R[4]*s12, c1z = R[7]*s12;
            const float c2x = R[2]*sz,  c2y = R[5]*sz,  c2z = R[8]*sz;
            v16_t p1[8], p2[8];
            for (int vi = 0; vi < 8; vi++) {
                const uint32_t col = (vi & 1) ? c1 : c0;
                p1[vi].x = tx + c0x*lx[vi] + c1x*ly[vi] + c2x*lz[vi];
                p1[vi].y = ty + c0y*lx[vi] + c1y*ly[vi] + c2y*lz[vi];
                p1[vi].z = tz + c0z*lx[vi] + c1z*ly[vi] + c2z*lz[vi];
                p1[vi].col = col;
                /* M_plane2 = M_plane1 * Rx(+0x4000): col1 <- +col2, col2 <- -col1 */
                p2[vi].x = tx + c0x*lx[vi] + c2x*ly[vi] - c1x*lz[vi];
                p2[vi].y = ty + c0y*lx[vi] + c2y*ly[vi] - c1y*lz[vi];
                p2[vi].z = tz + c0z*lx[vi] + c2z*ly[vi] - c1z*lz[vi];
                p2[vi].col = col;
            }
            v16_t *dst = &out[j * 36u];
            for (int t = 0; t < 18; t++) dst[t] = p1[strip_tri[t]];
            for (int t = 0; t < 18; t++) dst[18 + t] = p2[strip_tri[t]];
        }
        ne_wr32(g + 0x01933F0Cu, up_off + need);
        if (!sa2v_d3d9_up_trilist((const uint8_t *)out, 12u * chunk, 16u, vd)) {
            ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
            return 0;
        }
        ne_wr32(g + dev + 0x60u, vd); ne_wr32(g + dev + 0x64u, 0u);
        off_k += chunk;
    }
    ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    cn.disp_native += n;
    return 1;
}

/* Wave 49: batch consecutive Delayed1 (sx==1, +0x1C) 0x75D0F0 WalkerBulletExecutor tracer prisms into 1 DrawPrimitiveUP.
 * Exact match to 0x75D0F0 disassembly: d2=[task+0x40], color table 0xA07470/0xA074B0, prism template 0xA073F0,
 * T(d2+0x10..0x18)*Ry(d2+0x08)*Rx(d2+0x04)*S(1,1,d2+0x1C), 0x780F60(1) once with M_cam, stride-16 (6 tris/task).
 * Requires clean contiguous-run boundaries so 0x75D0F0's internal prev/next matrix-stack optimization stays balanced. */
static int ne_batch_75d0f0(ne_ctx *c, uint32_t esp, const uint32_t *tasks, unsigned n) {
    extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
    uint8_t *g = c->g;
    const uint32_t ctx = ne_rd32(g + 0x02670544u);
    const uint32_t mptr = ne_rd32(g + 0x01A557FCu);
    const uint32_t up_base = ne_rd32(g + 0x01933EF8u);
    const uint32_t dev = ne_rd32(g + 0x01A557C0u);
    if (!ctx || !mptr || !up_base || !dev || !sa2v_d3d9_up_trilist) return 0;
    const uint32_t lhead = ne_rd32(g + 0x01A5A260u);
    const uint32_t first_t = tasks[0], last_t = tasks[n - 1u];
    const uint32_t parent = ne_rd32(g + first_t + 8u);
    const uint32_t head = parent ? ne_rd32(g + parent + 0xCu) : lhead;
    if (head != first_t) {
        const uint32_t prev = ne_rd32(g + first_t + 4u);
        if (prev && prev != last_t && ne_rd32(g + prev + 0x1Cu) == 0x0075D0F0u) return 0;
    }
    if (!head || ne_rd32(g + head + 4u) != last_t) {
        const uint32_t nxt = ne_rd32(g + last_t);
        if (nxt && nxt != first_t && ne_rd32(g + nxt + 0x1Cu) == 0x0075D0F0u) return 0;
    }
    for (unsigned k = 0u; k < n; k++) {
        const uint32_t d2 = ne_rd32(g + tasks[k] + 0x40u);
        if (!d2) return 0;
        const int16_t idx = (int16_t)ne_rd16(g + d2 + 2u);
        if (idx < 0 || idx > 15) return 0;
    }
    typedef struct { float x, y, z; uint32_t col; } v16_t;
    v16_t tpl[8];
    memcpy(tpl, g + 0x00A073F0u, sizeof tpl);
    static const uint8_t strip_tri[18] = { 0,1,2, 2,1,3, 2,3,4, 4,3,5, 4,5,6, 6,5,7 };
    ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x84000000u);
    g[0x025EFFCCu] = 0u;
    ne_call_exact(c, esp - 0x20u, 0x0042A870u, 0u, 0u, 0u, 0u, NULL);
    const uint32_t one = 1u;
    ne_call_exact(c, esp - 0x20u, 0x00780F60u, 0u, 0u, 0u, 1u, &one);
    const uint32_t fmt = ne_rd32(g + 0x0174F7E8u);
    const uint32_t vd = (fmt >= 0x10000u) ? ne_rd32(g + fmt + 0x1Cu) : 0u;
    if (!vd) {
        ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
        g[0x025EFFCCu] = 1u;
        ne_call_exact(c, esp - 0x20u, 0x0042A870u, 0u, 0u, 0u, 0u, NULL);
        return 0;
    }
    const float k2pi = 6.2831853071795864769f / 65536.0f;
    unsigned off_k = 0u;
    while (off_k < n) {
        unsigned chunk = n - off_k;
        if (chunk > 512u) chunk = 512u;
        const uint32_t need = chunk * 18u * 16u; /* 6 tris * 3 verts * 16B */
        uint32_t up_off = ne_rd32(g + 0x01933F0Cu);
        if (up_off + need > 0x00038000u) up_off = 0u;
        v16_t *out = (v16_t *)(g + up_base + up_off);
        for (unsigned j = 0u; j < chunk; j++) {
            const uint32_t d2 = ne_rd32(g + tasks[off_k + j] + 0x40u);
            const uint32_t tab = g[d2] ? 0x00A074B0u : 0x00A07470u;
            const int16_t idx = (int16_t)ne_rd16(g + d2 + 2u);
            const uint32_t c0 = ne_rd32(g + tab + (uint32_t)idx * 4u);
            const uint32_t c1 = ne_rd32(g + tab + (uint32_t)idx * 4u + 4u);
            const float tx = ne_rdf(g + d2 + 0x10u), ty = ne_rdf(g + d2 + 0x14u), tz = ne_rdf(g + d2 + 0x18u);
            const float sz = ne_rdf(g + d2 + 0x1Cu);
            const int32_t ax = (int32_t)ne_rd32(g + d2 + 0x04u);
            const int32_t ay = (int32_t)ne_rd32(g + d2 + 0x08u);
            float R[9] = { 1,0,0, 0,1,0, 0,0,1 };
            if (ay) {
                const float s = sinf((float)(ay & 0xFFFF) * k2pi), co = cosf((float)(ay & 0xFFFF) * k2pi);
                const float a0 = R[0], b0 = R[2], a3 = R[3], b3 = R[5], a6 = R[6], b6 = R[8];
                R[0] = a0*co - b0*s; R[2] = b0*co + a0*s;
                R[3] = a3*co - b3*s; R[5] = b3*co + a3*s;
                R[6] = a6*co - b6*s; R[8] = b6*co + a6*s;
            }
            if (ax) {
                const float s = sinf((float)(ax & 0xFFFF) * k2pi), co = cosf((float)(ax & 0xFFFF) * k2pi);
                const float a0 = R[1], b0 = R[2], a3 = R[4], b3 = R[5], a6 = R[7], b6 = R[8];
                R[1] = b0*s + a0*co; R[2] = b0*co - a0*s;
                R[4] = b3*s + a3*co; R[5] = b3*co - a3*s;
                R[7] = b6*s + a6*co; R[8] = b6*co - a6*s;
            }
            const float c2x = R[2]*sz, c2y = R[5]*sz, c2z = R[8]*sz;
            v16_t p[8];
            for (int vi = 0; vi < 8; vi++) {
                p[vi].x = tx + R[0]*tpl[vi].x + R[1]*tpl[vi].y + c2x*tpl[vi].z;
                p[vi].y = ty + R[3]*tpl[vi].x + R[4]*tpl[vi].y + c2y*tpl[vi].z;
                p[vi].z = tz + R[6]*tpl[vi].x + R[7]*tpl[vi].y + c2z*tpl[vi].z;
                p[vi].col = (vi & 1) ? c1 : c0;
            }
            v16_t *dst = &out[j * 18u];
            for (int t = 0; t < 18; t++) dst[t] = p[strip_tri[t]];
        }
        ne_wr32(g + 0x01933F0Cu, up_off + need);
        if (!sa2v_d3d9_up_trilist((const uint8_t *)out, 6u * chunk, 16u, vd)) {
            ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
            g[0x025EFFCCu] = 1u;
            ne_call_exact(c, esp - 0x20u, 0x0042A870u, 0u, 0u, 0u, 0u, NULL);
            return 0;
        }
        ne_wr32(g + dev + 0x60u, vd); ne_wr32(g + dev + 0x64u, 0u);
        off_k += chunk;
    }
    ne_wr32(g + ctx + 0x0Cu, (ne_rd32(g + ctx + 0x0Cu) & 0x03FFFFFFu) | 0x94000000u);
    g[0x025EFFCCu] = 1u;
    ne_call_exact(c, esp - 0x20u, 0x0042A870u, 0u, 0u, 0u, 0u, NULL);
    cn.disp_native += n;
    return 1;
}

static inline int ne_batch_cb_match(const uint8_t *g, uint32_t task, uint32_t cb) {
    if (ne_rd32(g + task + 0xCu)) return 0;
    if (cb == 0x005D5730u || cb == 0x0075E8F0u || cb == 0x007593B0u)
        return ne_rd32(g + task + 0x34u) != 0u;
    if (cb == 0x005D6BA0u) {
        const uint32_t d1 = ne_rd32(g + task + 0x34u);
        if (!d1) return 0;
        const int32_t idx = (int8_t)(int32_t)((double)(uint16_t)ne_rd16(g + d1 + 6u) * 0.800000011920929);
        return idx >= 0 && idx <= 15;
    }
    if (cb == 0x0075D0F0u) {
        const uint32_t d2 = ne_rd32(g + task + 0x40u);
        if (!d2) return 0;
        const int16_t idx = (int16_t)ne_rd16(g + d2 + 2u);
        return idx >= 0 && idx <= 15;
    }
    return 0;
}
static inline unsigned ne_batch_min_run(uint32_t cb) {
    return (cb == 0x005D6BA0u || cb == 0x0075D0F0u) ? 1u : 2u;
}
static inline int ne_batch_dispatch(ne_ctx *c, uint32_t esp, uint32_t cb, const uint32_t *run, unsigned rn) {
    if (cb == 0x005D5730u) return ne_batch_5d5730(c, esp, run, rn);
    if (cb == 0x0075E8F0u) return ne_batch_75e8f0(c, esp, run, rn);
    if (cb == 0x007593B0u) return ne_batch_7593b0(c, esp, run, rn);
    if (cb == 0x005D6BA0u) return ne_batch_5d6ba0(c, esp, run, rn);
    if (cb == 0x0075D0F0u) return ne_batch_75d0f0(c, esp, run, rn);
    return 0;
}

static void disp_children(ne_ctx *c, uint32_t esp, uint32_t parent, unsigned sx) {
    uint8_t *g = c->g;
    uint32_t esi = ne_rd32(g + parent + 0xC), first = esi;
    if (!esi) return;
    ne_poll(c->s, g, esp - 0x10);   /* the child walker's entry poll */
    const uint32_t slot = dsl[sx].slot;
    do {
        const uint32_t cb = ne_rd32(g + esi + slot), next = ne_rd32(g + esi);
        if (__builtin_expect(sx == 1u && ne_batch_cb_match(g, esi, cb) && ne_batch_ok(), 0)) {
            uint32_t run[512]; unsigned rn = 0u;
            uint32_t cur = esi, after = next;
            while (rn < 512u && ne_rd32(g + cur + slot) == cb && ne_batch_cb_match(g, cur, cb)) {
                run[rn++] = cur;
                after = ne_rd32(g + cur);
                if (after == first) break;
                cur = after;
            }
            if (rn >= ne_batch_min_run(cb) && ne_batch_dispatch(c, esp, cb, run, rn)) {
                ne_shpre_dirty();
                if (after == first) break;
                esi = after;
                continue;
            }
        }
        if (next != first) __builtin_prefetch(g + next, 0, 0);
        if (cb) disp_cb(c, esp, cb, esi, dsl[sx].walker_cb);
        const uint32_t has = ne_rd32(g + esi + 0xC);
        if (has) disp_children(c, esp - 0x20, esi, sx);
        esi = next;
        if (next == first) break;
    } while (1);
}
/* a list loop: slot callback of each task of the circular list `head`, then its children (the inline loops of 0x470010 / 0x46F920) */
static void disp_list(ne_ctx *c, uint32_t esp, uint32_t head, unsigned sx, unsigned ctx) {
    uint8_t *g = c->g;
    uint32_t esi = head;
    const uint32_t first = head, slot = dsl[sx].slot;
    for (;;) {
        const uint32_t cb = ne_rd32(g + esi + slot), next = ne_rd32(g + esi);
        if (__builtin_expect(sx == 1u && ne_batch_cb_match(g, esi, cb) && ne_batch_ok(), 0)) {
            uint32_t run[512]; unsigned rn = 0u;
            uint32_t cur = esi, after = next;
            while (rn < 512u && ne_rd32(g + cur + slot) == cb && ne_batch_cb_match(g, cur, cb)) {
                run[rn++] = cur;
                after = ne_rd32(g + cur);
                if (after == first) break;
                cur = after;
            }
            if (rn >= ne_batch_min_run(cb) && ne_batch_dispatch(c, esp, cb, run, rn)) {
                ne_shpre_dirty();
                if (after == first) break;
                esi = after;
                continue;
            }
        }
        if (next != first) __builtin_prefetch(g + next, 0, 0);
        if (cb) disp_cb(c, esp, cb, esi, dsl[sx].cb[ctx]);
        const uint32_t has = ne_rd32(g + esi + 0xC);
        if (has) disp_children(c, esp - 0x20, esi, sx);
        esi = next;
        if (next == first) break;
    }
}
/* the 2P / split gate the walks use ([0x174AFFD] held in AL; stale where the guest keeps it stale) */
static inline int skipcond(const uint8_t *g, uint32_t al) {
    if (al == 1) return ne_rd32(g + A_2P) == 0;
    if (al == 2) return ne_rd32(g + A_2P) == 1;
    return al == 3;
}
/* the four main lists 0x1A5A25C..0x1A5A268 */
static void disp_mainlists(ne_ctx *c, uint32_t esp, unsigned sx) {
    uint8_t *g = c->g;
    for (uint32_t l = 0x1A5A25Cu; l < 0x1A5A26Cu; l += 4) {
        const uint32_t head = ne_rd32(g + l);
        if (head) disp_list(c, esp, head, sx, 2);
    }
}
static inline uint32_t reload_al(const uint8_t *g) { return g[A_PLAYMODE]; }
/* (the two task lists 0x1A5A254 / 0x1A5A258 for one slot; AL reloaded after each loop that ran) */
static uint32_t disp_two_lists(ne_ctx *c, uint32_t esp, unsigned sx, uint32_t al, int l0) {
    uint8_t *g = c->g;
    const uint32_t head0 = ne_rd32(g + 0x1A5A254u);
    if (l0 && head0) { disp_list(c, esp, head0, sx, 0); al = reload_al(g); }
    const uint32_t head1 = ne_rd32(g + 0x1A5A258u);
    if (head1) { disp_list(c, esp, head1, sx, 1); al = reload_al(g); }
    return al;
}

static uint64_t ne_dp_ns[8];   /* ne_prof!=0 display breakdown: 0=l0/l1/main(p0), 1=ow0, 2=sort/d2, 3=enq+xlu/sort3, 4=d1, 5=fade+d3, 6=d4, 7=total */
volatile uint32_t sa2v_in_display_pass;   /* Wave 25: display-phase-scoped worker spin gate (vtxjob / gxm_thread) */

/* Wave 26: Single-pass disp_list compact delayed-slot cache (ne_dcache=1).
 * Collects non-zero +0x1C/+0x20/+0x24/+0x28 slots during Pass 0 while each 68B ObjectMaster is hot in L1D,
 * then replays only those 3-25 active tasks on Delayed2/1/3/4 instead of re-chasing 200-400 cold DRAM nodes 4x! */
int sa2v_ne_dcache = 1;
typedef struct {
    uint32_t task;
    uint16_t esp_off;  /* 0 for top-level, depth * 0x20 for children */
    uint8_t  ctx;      /* 0=L0, 1=L1, 2=Main, 3=child (uses dsl[sx].walker_cb) */
    uint8_t  _pad;
} ne_dc_ent;
enum { NE_DC_CAP = 512, NE_DC_ENQ_CAP = 256 };
static struct {
    ne_dc_ent slot[3][4][NE_DC_CAP]; /* [grp: 0=L0, 1=L1, 2=Main][s: 0=+1C, 1=+20, 2=+24, 3=+28] */
    uint16_t  cnt[3][4];
    uint32_t  enq[NE_DC_ENQ_CAP];    /* grp 2 top-level tasks with [+0x20] && [+0x34] */
    uint16_t  enq_cnt;
    uint32_t  heads[6];              /* snapshot of [0x1A5A254..0x1A5A268] */
    uint8_t   ok[3];
    volatile uint8_t dirty;          /* set by wrapped 0x46F680 / 0x46F720 / 0x470C00 during display pass */
    uint32_t  walks, hits, fb_dirty, fb_head, fb_over;
} ne_dc;

#if defined(__vita__) || defined(__arm__)
void *__real_sub_46f680(void *state, uint32_t pc, void *memory);
void *__wrap_sub_46f680(void *state, uint32_t pc, void *memory) {
    sa2v_obj_list_gen++;
    if (__builtin_expect(sa2v_in_display_pass != 0u, 0)) ne_dc.dirty = 1u;
    return __real_sub_46f680(state, pc, memory);
}
void *__real_sub_46f720(void *state, uint32_t pc, void *memory);
void *__wrap_sub_46f720(void *state, uint32_t pc, void *memory) {
    sa2v_obj_list_gen++;
    if (__builtin_expect(sa2v_in_display_pass != 0u, 0)) ne_dc.dirty = 1u;
    return __real_sub_46f720(state, pc, memory);
}
void *__real_sub_470c00(void *state, uint32_t pc, void *memory);
void *__wrap_sub_470c00(void *state, uint32_t pc, void *memory) {
    sa2v_obj_list_gen++;
    if (__builtin_expect(sa2v_in_display_pass != 0u, 0)) ne_dc.dirty = 1u;
    return __real_sub_470c00(state, pc, memory);
}
#endif

static inline void ne_dc_push(unsigned grp, unsigned s, uint32_t task, uint16_t esp_off, uint8_t ctx_code) {
    const uint16_t n = ne_dc.cnt[grp][s];
    if (__builtin_expect(n < NE_DC_CAP, 1)) {
        ne_dc_ent *e = &ne_dc.slot[grp][s][n];
        e->task = task; e->esp_off = esp_off; e->ctx = ctx_code; e->_pad = 0;
        ne_dc.cnt[grp][s] = (uint16_t)(n + 1u);
    } else {
        ne_dc.ok[grp] = 0;
        ne_dc.fb_over++;
    }
}
static inline void ne_dc_sample(const uint8_t *g, unsigned grp, uint32_t esi, uint16_t esp_off, uint8_t ctx_code) {
    if (__builtin_expect(ne_dc.dirty || !ne_dc.ok[grp], 0)) return;
    const uint32_t d1 = ne_rd32(g + esi + 0x1Cu), d2 = ne_rd32(g + esi + 0x20u);
    const uint32_t d3 = ne_rd32(g + esi + 0x24u), d4 = ne_rd32(g + esi + 0x28u);
    if (__builtin_expect((d1 | d2 | d3 | d4) != 0u, 0)) {
        if (d1) ne_dc_push(grp, 0, esi, esp_off, ctx_code);
        if (d2) {
            ne_dc_push(grp, 1, esi, esp_off, ctx_code);
            if (grp == 2 && ctx_code != 3 && ne_rd32(g + esi + 0x34u)) {
                if (__builtin_expect(ne_dc.enq_cnt < NE_DC_ENQ_CAP, 1)) ne_dc.enq[ne_dc.enq_cnt++] = esi;
                else { ne_dc.ok[2] = 0; ne_dc.fb_over++; }
            }
        }
        if (d3) ne_dc_push(grp, 2, esi, esp_off, ctx_code);
        if (d4) ne_dc_push(grp, 3, esi, esp_off, ctx_code);
    }
}
static void disp_children_col(ne_ctx *c, uint32_t esp, uint32_t parent, unsigned grp, uint16_t esp_off, int relax_on, int ow_en, int sh_mode) {
    uint8_t *g = c->g;
    uint32_t esi = ne_rd32(g + parent + 0xC), first = esi;
    if (!esi) return;
    ne_poll(c->s, g, esp - 0x10);
    do {
        const uint32_t cb = ne_rd32(g + esi + 0x14u), next = ne_rd32(g + esi);
        if (next != first) __builtin_prefetch(g + next, 0, 0);
        if (cb) disp_cb_ex(c, esp, cb, esi, dsl[0].walker_cb, relax_on, ow_en, sh_mode);
        ne_dc_sample(g, grp, esi, esp_off, 3);
        const uint32_t has = ne_rd32(g + esi + 0xC);
        if (has) disp_children_col(c, esp - 0x20, esi, grp, (uint16_t)(esp_off + 0x20u), relax_on, ow_en, sh_mode);
        esi = next;
        if (next == first) break;
    } while (1);
}
static void disp_list_col(ne_ctx *c, uint32_t esp, uint32_t head, unsigned ctx) {
    uint8_t *g = c->g;
    const unsigned grp = (ctx < 2u) ? ctx : 2u;
    const int relax_on = (sa2v_relax_cull != 0);
    const int sh_mode = sa2v_sh_pre;
    const int ow_en = (&sa2v_obj_world != NULL && sa2v_obj_world != 0 && sh_mode != 2 && &sa2v_ow_try_skip != NULL);
    uint32_t esi = head;
    const uint32_t first = head;
    for (;;) {
        const uint32_t cb = ne_rd32(g + esi + 0x14u), next = ne_rd32(g + esi);
        if (next != first) __builtin_prefetch(g + next, 0, 0);
        if (cb) disp_cb_ex(c, esp, cb, esi, dsl[0].cb[ctx], relax_on, ow_en, sh_mode);
        ne_dc_sample(g, grp, esi, 0, (uint8_t)ctx);
        const uint32_t has = ne_rd32(g + esi + 0xC);
        if (has) disp_children_col(c, esp - 0x20, esi, grp, 0x20u, relax_on, ow_en, sh_mode);
        esi = next;
        if (next == first) break;
    }
}
static inline int ne_dc_heads_ok(const uint8_t *g, unsigned grp) {
    if (grp == 0) return ne_rd32(g + 0x1A5A254u) == ne_dc.heads[0];
    if (grp == 1) return ne_rd32(g + 0x1A5A258u) == ne_dc.heads[1];
    return ne_rd32(g + 0x1A5A25Cu) == ne_dc.heads[2] && ne_rd32(g + 0x1A5A260u) == ne_dc.heads[3] &&
           ne_rd32(g + 0x1A5A264u) == ne_dc.heads[4] && ne_rd32(g + 0x1A5A268u) == ne_dc.heads[5];
}
static inline int ne_dc_can_replay(const uint8_t *g, unsigned grp) {
    if (!sa2v_ne_dcache) return 0;
    if (__builtin_expect(ne_dc.dirty, 0)) { ne_dc.fb_dirty++; return 0; }
    if (!ne_dc.ok[grp]) return 0;
    if (__builtin_expect(!ne_dc_heads_ok(g, grp), 0)) { ne_dc.fb_head++; ne_dc.ok[grp] = 0; return 0; }
    return 1;
}
static void disp_replay(ne_ctx *c, uint32_t esp, unsigned grp, unsigned sx) {
    uint8_t *g = c->g;
    const unsigned s = sx - 1u;   /* sx: 1=+1C(0), 2=+20(1), 3=+24(2), 4=+28(3) */
    const uint16_t cnt = ne_dc.cnt[grp][s];
    const uint32_t slot = dsl[sx].slot;
    ne_dc.hits++;
    if (!cnt) return;
    ne_poll(c->s, g, esp - 0x10);
    const ne_dc_ent *arr = ne_dc.slot[grp][s];
    const int relax_on = (sa2v_relax_cull != 0);
    const int sh_mode = sa2v_sh_pre;
    const int ow_en = (&sa2v_obj_world != NULL && sa2v_obj_world != 0 && sh_mode != 2 && &sa2v_ow_try_skip != NULL);
    for (uint16_t i = 0; i < cnt; i++) {
        const uint32_t task = arr[i].task;
        const uint32_t cb = ne_rd32(g + task + slot);
        if (__builtin_expect(sx == 1u && ne_batch_cb_match(g, task, cb) && ne_batch_ok(), 0)) {
            uint32_t run[512]; unsigned rn = 0u;
            const uint16_t eo = arr[i].esp_off;
            uint16_t j = i;
            while (j < cnt && rn < 512u && arr[j].esp_off == eo) {
                const uint32_t tj = arr[j].task;
                if (ne_rd32(g + tj + slot) != cb || !ne_batch_cb_match(g, tj, cb)) break;
                run[rn++] = tj;
                j++;
            }
            if (rn >= ne_batch_min_run(cb) && ne_batch_dispatch(c, esp - eo, cb, run, rn)) {
                ne_shpre_dirty();
                i = (uint16_t)(j - 1u);
                continue;
            }
        }
        if (cb) {
            const uint32_t ret = (arr[i].ctx == 3) ? dsl[sx].walker_cb : dsl[sx].cb[arr[i].ctx];
            disp_cb_ex(c, esp - arr[i].esp_off, cb, task, ret, relax_on, ow_en, sh_mode);
            if (__builtin_expect(ne_dc.dirty, 0)) { ne_dc.ok[0] = ne_dc.ok[1] = ne_dc.ok[2] = 0; }
        }
    }
}
static inline void disp_list_or_replay(ne_ctx *c, uint32_t esp, uint32_t head, unsigned sx, unsigned ctx) {
    const unsigned grp = (ctx < 2u) ? ctx : 2u;
    if (ne_dc_can_replay(c->g, grp)) { disp_replay(c, esp, grp, sx); return; }
    disp_list(c, esp, head, sx, ctx);
}
static inline void disp_mainlists_or_replay(ne_ctx *c, uint32_t esp, unsigned sx) {
    if (ne_dc_can_replay(c->g, 2)) { disp_replay(c, esp, 2, sx); return; }
    disp_mainlists(c, esp, sx);
}
static uint32_t disp_two_lists_opt(ne_ctx *c, uint32_t esp, unsigned sx, uint32_t al, int l0) {
    uint8_t *g = c->g;
    const uint32_t head0 = ne_rd32(g + 0x1A5A254u);
    if (l0 && head0) { disp_list_or_replay(c, esp, head0, sx, 0); al = reload_al(g); }
    const uint32_t head1 = ne_rd32(g + 0x1A5A258u);
    if (head1) { disp_list_or_replay(c, esp, head1, sx, 1); al = reload_al(g); }
    return al;
}

void *sa2v_ne_display(void *state, uint32_t pc, void *memory) {
    (void)pc;
    __atomic_store_n(&sa2v_in_display_pass, 1u, __ATOMIC_RELEASE);
    const uint64_t dpt0 = __builtin_expect(sa2v_ne_prof != 0, 0) ? ne_now() : 0;
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = ne_rd32(s + NE_ESP), saved_esi = ne_rd32(s + NE_ESI);
    const uint32_t esp = esp0 - 0x20;                 /* the guest frame's pushes (ecx, ebx, ebp, esi, edi) */
    ne_ctx c = { .s = state, .g = g, .sp = esp0 - 0x80 };
    MARK(0x470010u);
    ne_poll(s, g, esp - 0x10);   /* 0x470010's own entry poll */
    cn.disp_walks++;
    if (sa2v_ne_dcache) {
        memset(ne_dc.cnt, 0, sizeof ne_dc.cnt);
        ne_dc.enq_cnt = 0; ne_dc.dirty = 0;
        ne_dc.ok[0] = ne_dc.ok[1] = ne_dc.ok[2] = 0;
        for (unsigned i = 0; i < 6; i++) ne_dc.heads[i] = ne_rd32(g + 0x1A5A254u + 4u * i);
        ne_dc.walks++;
    }
    uint32_t al;
    /* Display lists 0 and 1 (slot 0x14, walker 0x46F920) */
    ne_shpre_dirty();
    if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_begin(state, g, 0x80);
    ne_wr32(g + A_PASSFLAG, 3);
    { const uint32_t h = ne_rd32(g + 0x1A5A254u); if (h) { if (sa2v_ne_dcache) { ne_dc.ok[0] = 1; disp_list_col(&c, esp, h, 0); } else disp_list(&c, esp, h, 0, 0); } }
    if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_flush(state, g, 0x80);
    ne_shpre_dirty();
    /* Wave 33C: post Core 1 butterfly frustum+matrix precomp immediately after List 0 sets camV (overlaps all ~6ms of Pass 0!) */
    { extern void sa2v_bfly_precomp_post(const uint8_t *) __attribute__((weak));
      if (&sa2v_bfly_precomp_post) sa2v_bfly_precomp_post(g); }
    /* Wave 50/51: pre-allocate 12 MB sa2v_rv2 + 7.8 MB sa2v_d1_memo + sa2v_objworld during non-ingame fade-in so sceKernelAllocMemBlock never stalls live play 37-49 ms!
     * Also on death-pit/stage restart frames fc==0,1,2 while screen is >=90% black (GameState==7, FADE_ALPHA>=230),
     * skip the invisible 3D scene lists (List 0 already ran above; only draw opaque black fade quad sub_4785a0). */
    static uint32_t ne_prev_lvl = 0xFFFFFFFFu, ne_prev_fc = 0u;
    static int ne_in_restart = 0, ne_prealloc_done = 0;
    const uint32_t ne_lvl = (uint32_t)ne_rd16(g + 0x01934B70u);
    const uint32_t ne_fc = ne_rd32(g + 0x0174B03Cu);
    const int16_t ne_gs = (int16_t)ne_rd16(g + 0x01934BE0u);
    if (!ne_prealloc_done && ne_gs != 16) {
        ne_prealloc_done = 1;
        extern void sa2v_nce_prealloc(void) __attribute__((weak));
        extern void sa2v_ow_prealloc(void) __attribute__((weak));
        if (&sa2v_nce_prealloc) sa2v_nce_prealloc();
        if (&sa2v_ow_prealloc) sa2v_ow_prealloc();
    }
    if (ne_lvl != ne_prev_lvl) { ne_prev_lvl = ne_lvl; ne_in_restart = 0; }
    else if (ne_prev_fc > 30u && ne_fc < 5u) { ne_in_restart = 1; }
    else if (ne_fc >= 3u) { ne_in_restart = 0; }
    ne_prev_fc = ne_fc;
    const int skip_black_restart = (ne_in_restart && ne_gs == 7 && ne_fc <= 2u && g[0x0171CDA3u] >= 230u);
    if (skip_black_restart) {
        ne_wr32(g + esp - 4, 0x4702C0u); ne_wr32(s + NE_ESP, esp - 4);
        { extern void *sub_4785a0(void *, uint32_t, void *); sub_4785a0(s, 0x4785A0u, g); } MARK(0x470010u);
        __atomic_store_n(&sa2v_in_display_pass, 0u, __ATOMIC_RELEASE);
        ne_wr32(g + A_PASSFLAG, 3);
        ne_wr32(s + NE_ESI, saved_esi);
        ne_wr32(s + NE_ESP, esp0 + 4);
        return memory;
    }
    /* pass 0: List 1 + mainlists (after List 0 camera/skybox sets camV) */
    if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_begin(state, g, 0);
    ne_wr32(g + A_PASSFLAG, 1);
    { const uint32_t h = ne_rd32(g + 0x1A5A258u); if (h) { if (sa2v_ne_dcache) { ne_dc.ok[1] = 1; disp_list_col(&c, esp, h, 1); } else disp_list(&c, esp, h, 0, 0); } }
    al = reload_al(g);
    ne_wr32(g + A_PASSFLAG, 3);
    if (!skipcond(g, al)) {
        if (sa2v_ne_dcache) {
            ne_dc.ok[2] = 1;
            for (uint32_t l = 0x1A5A25Cu; l < 0x1A5A26Cu; l += 4) {
                const uint32_t head = ne_rd32(g + l);
                if (head) disp_list_col(&c, esp, head, 2);
            }
        } else {
            disp_mainlists(&c, esp, 0);
        }
        al = reload_al(g);
    }
    const uint64_t dpt1 = dpt0 ? ne_now() : 0; if (dpt0) ne_dp_ns[0] += dpt1 - dpt0;
    { extern void sa2v_w71_flush(void *, uint8_t *, uint32_t) __attribute__((weak)); if (&sa2v_w71_flush) sa2v_w71_flush(state, g, esp); }
    if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_flush(state, g, 0);
    const uint64_t dpt2 = dpt0 ? ne_now() : 0; if (dpt0) ne_dp_ns[1] += dpt2 - dpt1;
    /* dl_job late join: butterflies (0x647B30 / 0x4E67B0) live exclusively in Delayed2 (slot 0x20); overlapping with pass 0 eliminates ~2,500 Core 0 waits */
    { extern volatile uint32_t sa2v_dj_ticket __attribute__((weak)); extern void sa2v_dj_join(void *, void *, int) __attribute__((weak));
      if (&sa2v_dj_ticket && __builtin_expect(sa2v_dj_ticket != 0, 0)) sa2v_dj_join(state, g, 1); }
    { extern volatile uint32_t sa2v_bfp_ticket __attribute__((weak)); extern void sa2v_bfly_precomp_join(void) __attribute__((weak));
      if (&sa2v_bfp_ticket && __builtin_expect(sa2v_bfp_ticket != 0, 0)) sa2v_bfly_precomp_join(); }
    /* sorted display of list 0 */
    ne_wr32(g + A_PASSFLAG, 2);
    {
        const uint32_t h0 = ne_rd32(g + 0x1A5A254u);
        if (h0) {
            ne_wr32(s + NE_EAX, h0); ne_wr32(g + esp - 4, 0x4700DEu); ne_wr32(s + NE_ESP, esp - 4);
            cn.sorted++; { extern void *sub_470d20(void *, uint32_t, void *); sub_470d20(s, 0x470D20u, g); extern int sa2v_rv2i __attribute__((weak)); extern void sa2v_rv2i_flush(void) __attribute__((weak)); if (&sa2v_rv2i) sa2v_rv2i_flush(); } MARK(0x470010u);
            al = reload_al(g);
        }
    }
    /* Delayed2 (slot 0x20) of list 1 — Wave 34A: sub-only Pass-3 OW wrap enables 0x63DD00 static water basins! */
    {
        const uint32_t h1 = ne_rd32(g + 0x1A5A258u);
        if (h1) {
            ne_shpre_dirty();
            if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_begin(state, g, 0x80 | 3);
            disp_list_or_replay(&c, esp, h1, 2, 1); al = reload_al(g);
            { extern void sa2v_w71_flush(void *, uint8_t *, uint32_t) __attribute__((weak)); if (&sa2v_w71_flush) sa2v_w71_flush(state, g, esp); }
            if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_flush(state, g, 0x80 | 3);
            ne_shpre_dirty();
        }
    }
    const uint64_t dpt3 = dpt0 ? ne_now() : 0; if (dpt0) ne_dp_ns[2] += dpt3 - dpt2;
    if (ne_rd32(g + A_QCAP) != 0) {
        if (!skipcond(g, al)) {
            uint16_t cw_q = 0; memcpy(&cw_q, s + NE_CW, 2);
            float qz_f = 0.0f, f004_f = 0.0f;
            memcpy(&qz_f, g + A_QZERO, 4); memcpy(&f004_f, g + 0x008AF004u, 4);
            const uint32_t M_q = ne_rd32(g + 0x01A557FCu);
            const uint32_t q_arr = ne_rd32(g + 0x01A5A3C4u), q_ptab = ne_rd32(g + 0x01A5A3C8u);
            const int fast_enq = ((cw_q & 0x300u) == 0u) && qz_f == 0.0f && f004_f == 0.0f &&
                                 M_q >= 0x10000u && q_arr >= 0x10000u && q_ptab >= 0x10000u;
            if (__builtin_expect(fast_enq, 1)) {
                float m8, m9, m10, m11;
                memcpy(&m8, g + M_q + 0x20u, 4); memcpy(&m9, g + M_q + 0x24u, 4);
                memcpy(&m10, g + M_q + 0x28u, 4); memcpy(&m11, g + M_q + 0x2Cu, 4);
                int32_t q_cnt = (int32_t)ne_rd32(g + 0x01A5A3CCu);
                const int32_t q_cap = (int32_t)ne_rd32(g + A_QCAP);
                const uint32_t q_fl = (g[0x025EFFCCu] == 0u ? 1u : 0u) | ((ne_rd32(g + 0x025F02D8u) >> 9) & 2u);
                if (ne_dc_can_replay(g, 2)) {
                    ne_dc.hits++;
                    for (uint16_t ei = 0; ei < ne_dc.enq_cnt; ei++) {
                        if (ei + 1u < ne_dc.enq_cnt) __builtin_prefetch(g + ne_dc.enq[ei + 1u], 0, 0);
                        const uint32_t esi = ne_dc.enq[ei];
                        const uint32_t d1 = ne_rd32(g + esi + 0x34u);
                        if (ne_rd32(g + esi + 0x20u) && d1 && !SA2V_RELAX_SKIP_Q(g, esi)) {
                            cn.enq++;
                            if (q_cnt < q_cap && ne_rd32(g + esi + 0x10u) != 0x0046F720u) {
                                float x, y, z;
                                memcpy(&x, g + d1 + 0x14u, 4); memcpy(&y, g + d1 + 0x18u, 4); memcpy(&z, g + d1 + 0x1Cu, 4);
                                const float kz = ((m8 * x + m9 * y) + m10 * z) + m11;
                                const uint32_t ent = q_arr + 0x74u * (uint32_t)q_cnt;
                                ne_wr32(g + q_ptab + 4u * (uint32_t)q_cnt, ent);
                                memcpy(g + ent, &kz, 4);
                                ne_wr32(g + ent + 0x04u, 0u);
                                ne_wr32(g + ent + 0x08u, esi);
                                ne_wr32(g + ent + 0x68u, 0u);
                                ne_wr32(g + ent + 0x70u, q_fl);
                                q_cnt++;
                            }
                        }
                    }
                } else {
                    for (uint32_t l = 0x1A5A25Cu; l < 0x1A5A26Cu; l += 4) {
                        uint32_t esi = ne_rd32(g + l);
                        if (!esi) continue;
                        const uint32_t first = esi;
                        do {
                            const uint32_t nxt = ne_rd32(g + esi);
                            if (nxt != first) __builtin_prefetch(g + nxt, 0, 0);
                            const uint32_t d1 = ne_rd32(g + esi + 0x34u);
                            if (ne_rd32(g + esi + 0x20u) && d1 && !SA2V_RELAX_SKIP_Q(g, esi)) {
                                cn.enq++;
                                if (q_cnt < q_cap && ne_rd32(g + esi + 0x10u) != 0x0046F720u) {
                                    float x, y, z;
                                    memcpy(&x, g + d1 + 0x14u, 4); memcpy(&y, g + d1 + 0x18u, 4); memcpy(&z, g + d1 + 0x1Cu, 4);
                                    const float kz = ((m8 * x + m9 * y) + m10 * z) + m11;
                                    const uint32_t ent = q_arr + 0x74u * (uint32_t)q_cnt;
                                    ne_wr32(g + q_ptab + 4u * (uint32_t)q_cnt, ent);
                                    memcpy(g + ent, &kz, 4);
                                    ne_wr32(g + ent + 0x04u, 0u);
                                    ne_wr32(g + ent + 0x08u, esi);
                                    ne_wr32(g + ent + 0x68u, 0u);
                                    ne_wr32(g + ent + 0x70u, q_fl);
                                    q_cnt++;
                                }
                            }
                            esi = nxt;
                        } while (esi != first);
                    }
                }
                ne_wr32(g + 0x01A5A3CCu, (uint32_t)q_cnt);
            } else if (ne_dc_can_replay(g, 2)) {
                ne_dc.hits++;
                for (uint16_t ei = 0; ei < ne_dc.enq_cnt; ei++) {
                    const uint32_t esi = ne_dc.enq[ei];
                    if (ne_rd32(g + esi + 0x20) && ne_rd32(g + esi + 0x34)) {
                        if (!SA2V_RELAX_SKIP_Q(g, esi)) {
                            ne_wr32(g + esp - 4, ne_rd32(g + A_QZERO)); ne_wr32(g + esp - 8, esi); ne_wr32(g + esp - 12, 0x47017Au); ne_wr32(s + NE_ESP, esp - 12);
                            cn.enq++; { extern void *sub_492f60(void *, uint32_t, void *); sub_492f60(s, 0x492F60u, g); } MARK(0x470010u);
                        }
                    }
                }
            } else {
                for (uint32_t l = 0x1A5A25Cu; l < 0x1A5A26Cu; l += 4) {
                    uint32_t esi = ne_rd32(g + l);
                    if (!esi) continue;
                    const uint32_t first = esi;
                    do {
                        if (ne_rd32(g + esi + 0x20) && ne_rd32(g + esi + 0x34)) {
                            if (!SA2V_RELAX_SKIP_Q(g, esi)) {
                                ne_wr32(g + esp - 4, ne_rd32(g + A_QZERO)); ne_wr32(g + esp - 8, esi); ne_wr32(g + esp - 12, 0x47017Au); ne_wr32(s + NE_ESP, esp - 12);
                                cn.enq++; { extern void *sub_492f60(void *, uint32_t, void *); sub_492f60(s, 0x492F60u, g); } MARK(0x470010u);
                            }
                        }
                        esi = ne_rd32(g + esi);
                    } while (esi != first);
                }
            }
            if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_begin(state, g, 3);
            ne_wr32(g + esp - 4, 0x470193u); ne_wr32(s + NE_ESP, esp - 4);
            cn.flush++; { extern void *sub_493a90(void *, uint32_t, void *); sub_493a90(s, 0x493A90u, g); } MARK(0x470010u);
            if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_flush(state, g, 3);
            al = reload_al(g);
        }
    } else {
        if (!skipcond(g, al)) {
            if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_begin(state, g, 3);
            for (uint32_t l = 0x1A5A25Cu; l < 0x1A5A26Cu; l += 4) {
                const uint32_t h = ne_rd32(g + l);
                if (h) { ne_wr32(s + NE_EAX, h); ne_wr32(g + esp - 4, 0x4701C2u); ne_wr32(s + NE_ESP, esp - 4); cn.sorted++; { extern void *sub_470d20(void *, uint32_t, void *); sub_470d20(s, 0x470D20u, g); extern int sa2v_rv2i __attribute__((weak)); extern void sa2v_rv2i_flush(void) __attribute__((weak)); if (&sa2v_rv2i) sa2v_rv2i_flush(); } MARK(0x470010u); }
            }
            if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_flush(state, g, 3);
            al = reload_al(g);
        }
    }
    const uint64_t dpt4 = dpt0 ? ne_now() : 0; if (dpt0) ne_dp_ns[3] += dpt4 - dpt3;
    /* Delayed1 (slot 0x1C): lists 0, 1, then the main lists */
    if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_begin(state, g, 1);
    al = disp_two_lists_opt(&c, esp, 1, al, 1);
    if (!skipcond(g, al)) disp_mainlists_or_replay(&c, esp, 1);   /* AL is not reloaded after this loop (the guest keeps it) */
    { extern void sa2v_w71_flush(void *, uint8_t *, uint32_t) __attribute__((weak)); if (&sa2v_w71_flush) sa2v_w71_flush(state, g, esp); }
    if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_flush(state, g, 1);
    const uint64_t dpt5 = dpt0 ? ne_now() : 0; if (dpt0) ne_dp_ns[4] += dpt5 - dpt4;
    /* fade quad between Delayed1 and Delayed3 */
    ne_wr32(g + esp - 4, 0x4702C0u); ne_wr32(s + NE_ESP, esp - 4);
    { extern void *sub_4785a0(void *, uint32_t, void *); sub_4785a0(s, 0x4785A0u, g); } MARK(0x470010u);
    /* Delayed3 (slot 0x24): list 0, list 1 (AL stays stale between them as in the guest), AL reloaded, main lists */
    if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_begin(state, g, 2);
    { const uint32_t h0 = ne_rd32(g + 0x1A5A254u); if (h0) disp_list_or_replay(&c, esp, h0, 3, 0); }
    { const uint32_t h1 = ne_rd32(g + 0x1A5A258u); if (h1) disp_list_or_replay(&c, esp, h1, 3, 1); }
    al = reload_al(g);
    if (!skipcond(g, al)) { disp_mainlists_or_replay(&c, esp, 3); al = reload_al(g); }
    { extern void sa2v_w71_flush(void *, uint8_t *, uint32_t) __attribute__((weak)); if (&sa2v_w71_flush) sa2v_w71_flush(state, g, esp); }
    if (__builtin_expect(&sa2v_obj_world != NULL && sa2v_obj_world != 0, 0)) sa2v_ow_pass_flush(state, g, 2);
    const uint64_t dpt6 = dpt0 ? ne_now() : 0; if (dpt0) ne_dp_ns[5] += dpt6 - dpt5;
    /* Delayed4 (slot 0x28) */
    al = disp_two_lists_opt(&c, esp, 4, al, 1);
    if (!skipcond(g, al)) disp_mainlists_or_replay(&c, esp, 4);
    if (dpt0) { const uint64_t dpt7 = ne_now(); ne_dp_ns[6] += dpt7 - dpt6; ne_dp_ns[7] += dpt7 - dpt0; }
    __atomic_store_n(&sa2v_in_display_pass, 0u, __ATOMIC_RELEASE);
    ne_wr32(g + A_PASSFLAG, 3);
    /* Wave 33C: flush batched Dry Lagoon butterfly swarm job to Core 1 once per tick */
    { extern volatile uint32_t sa2v_dj_batch_pending __attribute__((weak)); extern void sa2v_dj_flush_batch(void *, void *) __attribute__((weak));
      if (&sa2v_dj_batch_pending && __builtin_expect(sa2v_dj_batch_pending != 0, 0)) sa2v_dj_flush_batch(state, g); }
    ne_wr32(s + NE_ESI, saved_esi);
    ne_wr32(s + NE_ESP, esp0 + 4);   /* the function's own `ret` */
    return memory;
}

/* =============================================================================================================
 * Calling guest code from natives
 * ============================================================================================================= */
uint32_t ne_call_edx(ne_ctx *c, uint32_t va, uint32_t edx, unsigned nargs, const uint32_t *args) {
    uint8_t *s = (uint8_t *)c->s, *g = c->g;
    if (c->dry) { c->dry_calls++; c->dry_last = va; return 0; }
    uint32_t sp = c->sp;
    for (unsigned i = nargs; i > 0; i--) { sp -= 4; ne_wr32(g + sp, args[i - 1]); }
    sp -= 4; ne_wr32(g + sp, 0x00FFFFF0u);   /* a return address nobody inspects (not in any walker range) */
    ne_wr32(s + NE_ESP, sp);
    ne_wr32(s + NE_EDX, edx);
    __remill_function_call(s, va, g);
    return ne_rd32(s + NE_EAX);
}
uint32_t ne_call_regs(ne_ctx *c, uint32_t va, uint32_t esi, uint32_t edi, uint32_t edx, unsigned nargs, const uint32_t *args) {
    uint8_t *s = (uint8_t *)c->s, *g = c->g;
    if (c->dry) { c->dry_calls++; c->dry_last = va; return 0; }
    const uint32_t sv_esi = ne_rd32(s + NE_ESI), sv_edi = ne_rd32(s + NE_EDI), sv_ebx = ne_rd32(s + NE_EBX), sv_ebp = ne_rd32(s + NE_EBP);
    uint32_t sp = c->sp;
    for (unsigned i = nargs; i > 0; i--) { sp -= 4; ne_wr32(g + sp, args[i - 1]); }
    sp -= 4; ne_wr32(g + sp, 0x00FFFFF0u);
    ne_wr32(s + NE_ESP, sp); ne_wr32(s + NE_EDX, edx); ne_wr32(s + NE_ESI, esi); ne_wr32(s + NE_EDI, edi);
    __remill_function_call(s, va, g);
    const uint32_t r = ne_rd32(s + NE_EAX);
    ne_wr32(s + NE_ESI, sv_esi); ne_wr32(s + NE_EDI, sv_edi); ne_wr32(s + NE_EBX, sv_ebx); ne_wr32(s + NE_EBP, sv_ebp);
    return r;
}
uint32_t ne_call_cdecl(ne_ctx *c, uint32_t va, unsigned nargs, const uint32_t *args) { return ne_call_edx(c, va, 0, nargs, args); }

/* =============================================================================================================
 * Counters, live switches, logs
 * ============================================================================================================= */
static uint64_t ne_frames;
void sa2v_ne_frame(void) { ne_frames++; }
int sa2v_ne_set_tasks(int v) { if (v < 0 || v > 7) return -1; sa2v_ne_tasks = v; return 0; }
int sa2v_ne_set_obj(unsigned v) { sa2v_ne_obj = (v & ~(1u << NE_CAM_BIT)) | (sa2v_ne_cam ? (1u << NE_CAM_BIT) : 0u); return 0; }   /* the camera bit follows ne_cam= */
int sa2v_ne_set_prof(int v) { sa2v_ne_prof = v == 2 ? 2 : v ? 1 : 0; return 0; }
int sa2v_ne_set_verify(int v) { sa2v_ne_verify = v ? 1 : 0; return 0; }

void sa2v_ne_cam_apply(void) { sa2v_ne_obj = (sa2v_ne_obj & ~(1u << NE_CAM_BIT)) | (sa2v_ne_cam ? (1u << NE_CAM_BIT) : 0u); }
void sa2v_ne_boot_log(void (*sink)(const char *)) {
    char b[300];
    snprintf(b, sizeof b, "NE boot: ne_tasks=%d (1 = object pass + display walk, 2 = object pass only, 4 = display walk only) ne_obj=0x%x ne_verify=%d entries %u", sa2v_ne_tasks, sa2v_ne_obj, sa2v_ne_verify, sa2v_ne_nentries());
    sink(b);
}
void sa2v_ne_report(void (*sink)(const char *), double nf) {
    if (!sa2v_ne_tasks && !sa2v_ne_obj && !sa2v_ne_cam && !sa2v_ne_clip && !cn.lists && !cn.disp_walks) { sa2v_ne_clip_report(sink); return; }
    if (ne_frames) nf = (double)ne_frames;
    if (nf < 1.0) nf = 1.0;
    char b[520];
    snprintf(b, sizeof b, "NE tasks: ne_tasks=%d ne_obj=0x%x verify=%d | object pass: lists %llu, mains native %llu translated %llu (%.1f/%.1f per frame), children native %llu translated %llu, max child depth %llu | display: walks %llu, callbacks native %llu translated %llu (%.1f/%.1f per frame), sorted %llu enqueues %llu flushes %llu",
             sa2v_ne_tasks, sa2v_ne_obj, sa2v_ne_verify, (unsigned long long)cn.lists, (unsigned long long)cn.obj_native, (unsigned long long)cn.obj_trans,
             (cn.obj_native + cn.child_native) / nf, (cn.obj_trans + cn.child_trans) / nf, (unsigned long long)cn.child_native, (unsigned long long)cn.child_trans,
             (unsigned long long)cn.deepest, (unsigned long long)cn.disp_walks, (unsigned long long)cn.disp_native, (unsigned long long)cn.disp_trans,
             cn.disp_native / nf, cn.disp_trans / nf, (unsigned long long)cn.sorted, (unsigned long long)cn.enq, (unsigned long long)cn.flush);
    sink(b);
    for (unsigned i = 0; i < sa2v_ne_nentries(); i++) {
        const ne_entry *e = sa2v_ne_entry(i);
        if (!e->calls_native && !e->calls_verify) continue;
        snprintf(b, sizeof b, "NE obj bit %u %s va %06x slot %s: native calls %u (%.2f/frame) verify calls %u (write set changed in %u, fell back to translated %u, guest calls skipped in dry runs %u) mismatches %u bad regions %u", e->bit, e->name, e->va, e->slot == NE_SLOT_MAIN ? "main" : "display",
                 e->calls_native, e->calls_native / nf, e->calls_verify, e->changed, e->fallbacks, e->dry_guest_calls, e->mismatches, e->bad_bytes);
        sink(b);
    }
    { extern uint32_t sa2v_ne_clipcnt[3]; snprintf(b, sizeof b, "NE clip: ClipObject calls PC24 %u PC53 %u translated-fallback %u", sa2v_ne_clipcnt[0], sa2v_ne_clipcnt[1], sa2v_ne_clipcnt[2]); sink(b); }
    { extern uint32_t sa2v_w64_st[18]; if (sa2v_w64_st[0]|sa2v_w64_st[1]|sa2v_w64_st[2]|sa2v_w64_st[3]|sa2v_w64_st[4]|sa2v_w64_st[5]|sa2v_w64_st[7]|sa2v_w64_st[8]|sa2v_w64_st[9]|sa2v_w64_st[10]|sa2v_w64_st[11]|sa2v_w64_st[12]|sa2v_w64_st[13]|sa2v_w64_st[14]|sa2v_w64_st[15]|sa2v_w64_st[16]|sa2v_w64_st[17]) { snprintf(b, sizeof b, "W64: 47a560=%u 47a3c0(%u/%u) 47a230(%u/%u) 5011b0(%u/%u) 6f6590(%u/%u) 6bbbd0(%u/%u) 487d10_sk=%u 6f3300=%u 6f6070=%u 6c7ae0=%u 4f9da0(%u/%u) fb=%u", sa2v_w64_st[0], sa2v_w64_st[1], sa2v_w64_st[2], sa2v_w64_st[8], sa2v_w64_st[9], sa2v_w64_st[10], sa2v_w64_st[11], sa2v_w64_st[3], sa2v_w64_st[4], sa2v_w64_st[5], sa2v_w64_st[6], sa2v_w64_st[12], sa2v_w64_st[13], sa2v_w64_st[14], sa2v_w64_st[15], sa2v_w64_st[16], sa2v_w64_st[17], sa2v_w64_st[7]); sink(b); } }
    sa2v_ne_cam_report(sink);
    sa2v_ne_clip_report(sink);
    if (ne_dc.walks) {
        snprintf(b, sizeof b, "NEDC mode=%d walks %u hits %u fb_dirty %u fb_head %u fb_over %u",
                 sa2v_ne_dcache, ne_dc.walks, ne_dc.hits, ne_dc.fb_dirty, ne_dc.fb_head, ne_dc.fb_over);
        sink(b);
    }
    snprintf(b, sizeof b, "NEVERIFY calls %llu bad %llu", (unsigned long long)cn.verify_calls, (unsigned long long)cn.verify_bad);
    sink(b);
    sa2v_objd_report(sink, nf);
    sa2v_bfly_report(sink, nf);
    if (cg_n_1dd0 || cg_n_2850 || cg_fb_4c) {
        snprintf(b, sizeof b, "CGNAT mode=%d 771dd0=%u 772850=%u fb4c=%u nmatch=%u ovf=%d", sa2v_cg_nat, cg_n_1dd0, cg_n_2850, cg_fb_4c, cg_c.nmatch, cg_c.match_overflow);
        sink(b);
    }
    { extern void sa2v_shspr_report(void (*)(const char *), double) __attribute__((weak)); if (sa2v_shspr_report) sa2v_shspr_report(sink, nf); }   /* hunt-sh sh_spr */
    { extern void sa2v_shcull_report(void (*)(const char *), double) __attribute__((weak)); if (sa2v_shcull_report) sa2v_shcull_report(sink, nf); }   /* hunt-sh sh_cull */
    { extern void sa2v_shpre_report(void (*)(const char *), double) __attribute__((weak)); if (sa2v_shpre_report) sa2v_shpre_report(sink, nf); }   /* hunt-sh sh_pre */
    if (sa2v_ne_prof && ptab) {   /* NEPROF slot va native calls calls/frame total_us us/frame mean_ns max_ns outliers (>5 ms) */
        const double ticks_f = nf;
        for (unsigned i = 0; i < PROF_N; i++) {
            if (!ptab[i].used) continue;
            const prof_ent *p = &ptab[i];
            snprintf(b, sizeof b, "NEPROF %s %06x %s calls %u %.3f/frame total_us %.0f us/frame %.2f mean_ns %.0f max_ns %llu outl %u draws/call %.2f | %s", (p->slot & 15) == 2 ? ((p->slot & 16) ? "sort-nodraw" : "sort") : (p->slot & 15) == NE_SLOT_MAIN ? "main" : ((p->slot & 16) ? "disp-nodraw" : "disp"), p->va, p->native ? "nat" : "trn",
                     p->calls, p->calls / ticks_f, p->ns / 1000.0, p->ns / 1000.0 / ticks_f, p->calls > p->outl ? (double)p->ns / (p->calls - p->outl) : 0.0, (unsigned long long)p->max, p->outl, p->calls ? (double)p->draws / p->calls : 0.0, prof_name(p->va));
            sink(b);
        }
        snprintf(b, sizeof b, "NEPROF entries %u overflow %u", prof_used, prof_over); sink(b);
        if (ne_dp_ns[7]) {
            const double d = ticks_f * 1e6;
            snprintf(b, sizeof b, "NEDISP ms/f: total %.2f | p0 %.2f ow0 %.2f sort/d2 %.2f xlu/sort3 %.2f d1 %.2f d3 %.2f d4 %.2f",
                     ne_dp_ns[7] / d, ne_dp_ns[0] / d, ne_dp_ns[1] / d, ne_dp_ns[2] / d, ne_dp_ns[3] / d, ne_dp_ns[4] / d, ne_dp_ns[5] / d, ne_dp_ns[6] / d);
            sink(b);
            extern uint32_t sa2v_w75_st[8] __attribute__((weak));
            if (&sa2v_w75_st && sa2v_w75_st[0]) {
                snprintf(b, sizeof b, "W75STAT flushes %u mid %u max_bkt %u max_slabs %u bkt_draws %u | blk2 fast %u fb_shd %u fb_oth %u",
                         sa2v_w75_st[0], sa2v_w75_st[1], sa2v_w75_st[2], sa2v_w75_st[3], sa2v_w75_st[7],
                         sa2v_w75_st[4], sa2v_w75_st[5], sa2v_w75_st[6]);
                sink(b);
            }
        }
    }
}
