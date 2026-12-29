/* sa2v_partjob.inc (included by sa2v_partnat.c above its generated section): part_job, the Aquatic Mine sprite-particle task
 * main 0x491BE0 (-> 0x492190, every group's callback 0x6C9F90) as a job on the vertex worker (sa2v_vj_aux_post), overlapping
 * the rest of its task list on core 0 (branch partjob, 2026-11-15; host evidence tools/partjob/census.c, PERFORMANCE.md).
 *
 * What the task does (VERIFIED by disassembly of 0x492190 / 0x6C9F90 and the generated body below): for each group of the list
 * [1A5A3B4h] (linked by +34h) and each particle of the group (+30h, linked by +30h): the particle dies at once if
 * [8AF004h] > [P+18h] (ordered), else the callback updates P (+0, +4..+10h, +18h, +1Ch, +20h..+28h, +38h) and returns alive /
 * dead (its dead exit also rewrites +18h). A dead particle is unlinked (prev +30h or the group's +30h), then either pushed on the
 * pool free list ([P+3Ch] = [1A5A3C0h], [1A5A3C0h] = P, pool = [[1A5A3BCh], +8000h)) or, outside the pool, [P-4] = 89ABCDEFh and
 * the MemMan Deallocate [[1D19CACh]+4] = 0x425B50 is called (P-4, 8BA644h, 360h): a DEFERRED free that mallocs a 12-byte node
 * (one guest heap op) and pushes it on [1A557D4h]. ([P+3Ch] != 0 on that path spins forever.) An emptied group is unlinked
 * (prev group +34h or [1A5A3B4h]). Callees: only _ftol 0x8287C0 (pure; done in place as part_ftol=1) and the Deallocate.
 * The job = everything except the Deallocate calls, as plain C with the generated body's exact arithmetic (r24 / fist64 /
 * stf / the inline _ftol), no guest stack, no guest registers. The worker records the dead heap particles; main makes the
 * Deallocate calls, in the original order, at the join.
 *
 * Why it may overlap (HOST-VERIFIED, census.c mode 1 trap, Aquatic Mine standing, 489 + 350 ticks): between the task's return
 * and its next call the only other code touching the particle system is the spawner 0x492660 / 0x492050 (list 2, task 0x6C55B0),
 * the display walk 0x492390 and reads of the pause byte; and the deferral experiment (census.c mode 2: the whole task run at the
 * end of its list) gives the same particle system as the normal order on every one of 1676 frames. The job is joined BEFORE:
 *   J_OBJ   the next root object pass 0x46F8C0 (the next task list; sa2v_cpu_sections.c),
 *   J_DISP  either display pass 0x4704B0 / 0x470840 (sa2v_cpu_sections.c),
 *   J_TASK  the next 0x491BE0 / 0x491BF0 call,
 *   J_MOD   any other particle-module function that reads or writes the system (every function referencing 1A5A3B4h / 3BCh /
 *           3C0h in the exe: 0x4920A0 0x492140 0x4925B0 0x4925F0 0x492660 0x492050, run.cfg --wrap in CMake),
 *   J_HEAP  any main-thread guest heap op (sa2v_heap.c), because the Deallocate calls are heap ops whose order counts.
 * Registers: the runner call sites 0x46F8E6 / 0x46F941 do `add esp,4; cmp [esi+0Ch],0` after the call: EAX / ECX / EDX and the
 * x87 SW / flags the task leaves are dead (VERIFIED by disassembly); the task's guest stack frame (below the runner's ESP) is
 * dead too. Not posted (inline, counted): paused ([174AFF7h] != 0), a group with another callback, not PC24 / round-to-nearest,
 * [1D19BA4h] == 0 (_ftol's x87 path), particle_nat != 1, no worker, the task marked for deletion ([task+0Ch] != 0).
 * v2 (2026-11-15 after the Vita A/B: every join waited, the rest of list 1 after the slot is ~15 us host): the job is POSTED EARLY, at
 * the tick's first task list (0x46F8C0(0) root entry, pj_early=1, default), because nothing touches the particle system between the
 * display and the slot either (trap census phases after-display / list 0 / list 1 before the slot: no access but MemMan's own list).
 * Before the slot the job can still be undone: the worker logs every record before its first write (groups, particles, globals);
 * a join before the slot (display, a particle-module function, a nested or later task list, the task not reached, eligibility
 * different at the slot) waits and puts the log back, and the slot runs inline. Heap ops before the slot are no conflict (the job
 * makes none; its Deallocates are made after the slot, at the J_* join, as before). The callback uses part_fast's guarded float
 * path (pj_cb_fast) when its guards hold, else the exact body (pj_cb). Host (spinning worker): queue 5 us, job 75 us, post->slot
 * 430 us, main wait 3-6 us a tick (was 113 us posting at the slot).
 * Keys: run.cfg part_job= (host env SA2V_PART_JOB), 0 off (default), 1 the job, 2 verify at the slot (the job's logged records
 * unchanged since the worker wrote them, then undone and compared with the inline native: every logged byte and the Deallocate
 * list; the inline result is kept), 3 the job + window check (logged records unchanged since the worker, at the slot and at the
 * join); pj_early= 1 (default) / 0 (post at the slot). PARTJOB line at stop. Host mutants SA2V_PJ_MUT: 1 one result bit of
 * the callback (+24h), 2 skip one pool push, 3 the Deallocate list reversed. */
#include "sa2v_vtxjob.h"
#include "sa2v_tp.h"
#include "sa2v_guestcall.h"
uint64_t sa2v_plat_mono_us(void);
static void *nat_491be0(void *state, uint32_t pc, void *memory);
int sa2v_part_job = 1;   /* default on (Vita: +14.5 % AM, verify 0 bad); run.cfg part_job=0 turns it off */
volatile uint32_t sa2v_pj_ticket;
extern void (*volatile sa2v_heap_pj_hook)(void);   /* sa2v_heap.c */
void sa2v_pj_join_heap(void);
enum { PJ_J_OBJ, PJ_J_DISP, PJ_J_TASK, PJ_J_MOD, PJ_J_HEAP, PJ_J_SYNC, PJ_NJ };
static const char *const pj_jn[PJ_NJ] = { "obj", "disp", "task", "mod", "heap", "sync" };
#define PJ_CAP 8192u        /* dead heap particles one job can record (Aquatic Mine: ~3 a tick); more: the rest of the walk runs on main */
typedef struct { uint32_t grp, prevg, prev, cur; int started; } pj_pos;
typedef struct {
    u8 *g; uint32_t csr; int images;
    pj_pos pos; int stopped;                  /* the worker stopped before `cur` (record / log full, spin path): main resumes at the join */
    uint32_t nrec, rec[PJ_CAP];               /* P-4 of the dead heap particles, in death order */
    uint32_t parts, dead, fast;
    uint64_t t_post, t_start, t_end;
} pj_job_t;
static pj_job_t PJ;
static struct { uint32_t posts, early, slots, jobs, inl[8], joins[PJ_NJ], waits[PJ_NJ], aborts[PJ_NJ], frees, resumed, spin, v_ok, v_bad, v_rec, v_list, v_skip, w_ok, w_bad, w_in, w_out;
                uint64_t wait_us, job_us, lat_us, post_us, win_us, pre_slot_us, post_slot_us; uint32_t parts, dead, fast; } PJS;
static const char *const pj_inn[8] = { "pause", "cb", "fp", "ftol", "nat", "worker", "delete", "verify" };
static void *pj_state; static u8 *pj_mem; static uintptr_t pj_tp;
#if !defined(__arm__)
static int pj_mut;
int pj_mut_set(int v) { pj_mut = v; return v; }
static uint32_t pj_cap = PJ_CAP;   /* host: SA2V_PJ_CAP=N exercises the main-side resume (the record full after N dead heap particles) */
int pj_cap_set(int v) { if (v > 0 && (uint32_t)v <= PJ_CAP) pj_cap = (uint32_t)v; return v; }
#endif

/* the FP environment of the main thread, copied to the worker (round to nearest, no flush-to-zero / default NaN as on main) */
#if defined(__arm__)
static inline uint32_t pj_csr(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void pj_setcsr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
#else
#include <xmmintrin.h>
static inline uint32_t pj_csr(void) { __asm__ volatile("" ::: "memory"); const uint32_t f = _mm_getcsr(); __asm__ volatile("" ::: "memory"); return f; }
static inline void pj_setcsr(uint32_t f) { __asm__ volatile("" ::: "memory"); _mm_setcsr(f); __asm__ volatile("" ::: "memory"); }
#endif

#if defined(__arm__)
static inline uint32_t pj_csr_nearest(void) { return pj_csr() & ~0x00C00000u; }   /* FPSCR RMode = nearest */
#else
static inline uint32_t pj_csr_nearest(void) { return pj_csr() & ~0x6000u; }       /* MXCSR RC = nearest */
#endif
/* the callback 0x6C9F90 on (group G_, particle P): the generated inline body's arithmetic, statement for statement (PC24,
 * CW RC = nearest, [1D19BA4h] != 0: checked at the post); returns 1 = alive (EAX 1), 0 = dead */
static inline __attribute__((always_inline)) int pj_cb(u8 *g, uint32_t G_, uint32_t P, uint32_t cw) {
    u8 *p = g + P; const u8 *q = g + G_;
    wr32(p, (uint32_t)(rd32(p) + rd32(p + 0x2c)));
    const double t8 = r24((double)ldf(q + 0x1c) + (double)ldf(p + 0x4)); stf(p + 0x4, (float)t8);
    const double t11 = r24((double)ldf(p + 0x20) + (double)ldf(p + 0x8)); stf(p + 0x8, (float)t11);
    const double t13 = r24((double)ldf(p + 0x24) + (double)ldf(p + 0xc)); stf(p + 0xc, (float)t13);
    const double t15 = r24((double)ldf(p + 0x28) + (double)ldf(p + 0x10)); stf(p + 0x10, (float)t15);
    const double t17 = r24((double)ldf(q + 0x14) * (double)ldf(p + 0x20)); stf(p + 0x20, (float)t17);
    const double t19 = r24((double)ldf(p + 0x24) * (double)ldf(q + 0x14));
    const double t20 = r24(t19 + (double)ldf(q + 0x18));
    float f24 = (float)t20;
#if !defined(__arm__)
    if (pj_mut == 1) { uint32_t u_; memcpy(&u_, &f24, 4); u_ ^= 1u; memcpy(&f24, &u_, 4); }
#endif
    stf(p + 0x24, f24);
    const double t22 = r24((double)ldf(q + 0x14) * (double)ldf(p + 0x28)); stf(p + 0x28, (float)t22);
    const double t24 = r24((double)ldf(q + 0x10) + (double)ldf(p + 0x18)); stf(p + 0x18, (float)t24);
    const double t25 = (double)ldf(p + 0x38);
    uint32_t eax = (uint32_t)fist64(t25, cw | 0xC00u) & 0x1fu;              /* FLDCW (CW | 0C00h), FISTP m64, FLDCW back */
    if (eax >= 0x10u) eax = 0x20u - eax;
    eax += 0xfffffff8u;
    const double t31 = r24((double)(int32_t)eax * ldd(g + 0x9058a0u));
    const uint32_t a1 = (t31 > -2147483649.0 && t31 < 2147483648.0) ? (uint32_t)(int32_t)t31 : 0x80000000u;   /* _ftol (SSE2 path) */
    const double t33 = r24((double)ldf(p + 0x38) + ldd(g + 0x9058b8u));
    wr32(p + 0x1c, 0x4000u - a1);
    stf(p + 0x38, (float)t33);
    const uint32_t cnt = rd32(q + 0xc);
    const double t36 = (double)ldf(p + 0x18);
    const uint32_t a2r = (t36 > -2147483649.0 && t36 < 2147483648.0) ? (uint32_t)(int32_t)t36 : 0x80000000u;
    const uint32_t a2 = (uint32_t)(int32_t)(int16_t)(a2r & 0xFFFFu);       /* CWDE */
    if (a2 < cnt) return 1;                                                 /* jb 0x6CA083 (unsigned) */
    const uint32_t e = cnt - 1u;                                            /* 0x6CA064: dec / FILD / (FADD 2^32) / FSTP [P+18h] */
    double x0 = (double)(int32_t)e;
    if ((int32_t)e < 0) x0 = r24(x0 + (double)ldf(g + 0x904df8u));
    stf(p + 0x18, (float)x0);
    return 0;
}

/* the callback's alive exit as single-precision arithmetic (part_fast's pn_fast_cb, proven exact by tools/partnat/ftol_diff.sh and
 * particle_nat=2 on the Vita), without the frame writes (the frame is dead here). Every guard is checked before the first store:
 * returns 1 (alive, written), or 0 (nothing written: the exact pj_cb runs). */
static inline __attribute__((always_inline)) int pj_cb_fast(u8 *g, uint32_t Gp, uint32_t P) {
    if ((uint32_t)(P - Gp + 0x3Fu) < 0x7Fu) return 0;                       /* particle and group overlap */
    u8 *p = g + P; const u8 *q = g + Gp;
    const float P4 = ldf(p + 4), P8 = ldf(p + 8), Pc = ldf(p + 0xc), P10 = ldf(p + 0x10), P18 = ldf(p + 0x18), P20 = ldf(p + 0x20),
                P24 = ldf(p + 0x24), P28 = ldf(p + 0x28), P38 = ldf(p + 0x38);
    const float G10 = ldf(q + 0x10), G14 = ldf(q + 0x14), G18 = ldf(q + 0x18), G1c = ldf(q + 0x1c);
    if (!PN_FIN(pn_fbits(P4)) || !PN_FIN(pn_fbits(P8)) || !PN_FIN(pn_fbits(Pc)) || !PN_FIN(pn_fbits(P10)) || !PN_FIN(pn_fbits(P18)) ||
        !PN_FIN(pn_fbits(P20)) || !PN_FIN(pn_fbits(P24)) || !PN_FIN(pn_fbits(P28)) || !PN_FIN(pn_fbits(P38)) || !PN_FIN(pn_fbits(G10)) ||
        !PN_FIN(pn_fbits(G14)) || !PN_FIN(pn_fbits(G18)) || !PN_FIN(pn_fbits(G1c))) return 0;
    const float f4 = G1c + P4, f8 = P20 + P8, fc = P24 + Pc, f10 = P28 + P10;
    const float f20 = G14 * P20, m24 = P24 * G14, f24 = m24 + G18, f28 = G14 * P28, f18 = G10 + P18;
    const uint32_t u4 = pn_fbits(f4), u8_ = pn_fbits(f8), uc = pn_fbits(fc), u10 = pn_fbits(f10), u20 = pn_fbits(f20), um = pn_fbits(m24),
                   u24 = pn_fbits(f24), u28 = pn_fbits(f28), u18 = pn_fbits(f18);
    if (!PN_FIN(u4) || !PN_FIN(u8_) || !PN_FIN(uc) || !PN_FIN(u10) || !PN_FIN(u20) || !PN_FIN(um) || !PN_FIN(u24) || !PN_FIN(u28) || !PN_FIN(u18)) return 0;
    if (!PN_NRM(u4) || !PN_NRM(u8_) || !PN_NRM(uc) || !PN_NRM(u10) || !PN_NRM(u24) || !PN_NRM(u18)) return 0;
    if (!PN_NRM(u20) || !PN_NRM(um) || !PN_NRM(u28)) return 0;
    if (PN_ZERO(u20) && !PN_ZERO(pn_fbits(G14)) && !PN_ZERO(pn_fbits(P20))) return 0;
    if (PN_ZERO(um) && !PN_ZERO(pn_fbits(G14)) && !PN_ZERO(pn_fbits(P24))) return 0;
    if (PN_ZERO(u28) && !PN_ZERO(pn_fbits(G14)) && !PN_ZERO(pn_fbits(P28))) return 0;
    if (!(P38 > -2147483648.0f && P38 < 2147483648.0f)) return 0;
    uint32_t v = (uint32_t)(int32_t)P38 & 0x1Fu;                            /* FISTP m64, RC = truncate */
    if (v >= 0x10u) v = 0x20u - v;
    v += 0xFFFFFFF8u;
    const double t31 = r24((double)(int32_t)v * ldd(g + 0x9058A0u));
    const uint32_t a1 = (t31 > -2147483649.0 && t31 < 2147483648.0) ? (uint32_t)(int32_t)t31 : 0x80000000u;
    const double t33 = r24((double)P38 + ldd(g + 0x9058B8u));
    const float f38 = (float)t33; const uint32_t u38 = pn_fbits(f38);
    if (!PN_FIN(u38) || !PN_NRM(u38)) return 0;
    const uint32_t cnt = rd32(q + 0xc);
    const double t36 = (double)f18;
    const uint32_t a2 = (t36 > -2147483649.0 && t36 < 2147483648.0) ? (uint32_t)(int32_t)t36 : 0x80000000u;
    if (!((uint32_t)(int32_t)(int16_t)(a2 & 0xFFFFu) < cnt)) return 0;    /* the dead exit: the exact body */
    uint32_t u24c = u24;
#if !defined(__arm__)
    if (pj_mut == 1) u24c ^= 1u;
#endif
    wr32(p, rd32(p) + rd32(p + 0x2c));
    wr32(p + 4, u4); wr32(p + 8, u8_); wr32(p + 0xc, uc); wr32(p + 0x10, u10); wr32(p + 0x20, u20); wr32(p + 0x24, u24c); wr32(p + 0x28, u28);
    wr32(p + 0x18, u18); wr32(p + 0x1c, 0x4000u - a1); wr32(p + 0x38, u38);
    return 1;
}

/* undo log (the worker, before it writes a record): particles [P-4, P+40h), groups [G, G+40h), the globals 1A5A3B4h..1A5A3C4h */
typedef struct { uint32_t a, n; } pj_lreg;
#define PJ_LOG 1700u
static pj_lreg pj_lr[PJ_LOG]; static u8 pj_lpre[PJ_LOG][0x44], pj_lpost[PJ_LOG][0x44]; static uint32_t pj_ln;
static inline int pj_log(u8 *g, uint32_t a, uint32_t n) {
    if (pj_ln >= PJ_LOG) return 0;
    pj_lr[pj_ln].a = a; pj_lr[pj_ln].n = n; memcpy(pj_lpre[pj_ln], g + a, n); pj_ln++;
    return 1;
}
static void pj_undo(u8 *g) { for (uint32_t i = pj_ln; i-- > 0;) memcpy(g + pj_lr[i].a, pj_lpre[i], pj_lr[i].n); }
static void pj_post_images(const u8 *g) { for (uint32_t i = 0; i < pj_ln; i++) memcpy(pj_lpost[i], g + pj_lr[i].a, pj_lr[i].n); }
static uint32_t pj_post_diff(const u8 *g) { uint32_t d = 0; for (uint32_t i = 0; i < pj_ln; i++) d += memcmp(pj_lpost[i], g + pj_lr[i].a, pj_lr[i].n) != 0; return d; }

/* the walk of 0x492190 (the not-paused branch). on_main: dead heap particles are deallocated at once (gc_call); on the worker
 * they are recorded and every record is logged before its first write; the walk stops BEFORE a particle (nothing of it written)
 * when the record or the log is full or the particle is outside the pool with [P+3Ch] != 0 (the spin path): main resumes from
 * *pos at the join. Returns 1 if stopped. */
static int pj_walk(u8 *g, pj_pos *ps, int on_main, uint32_t *rec, uint32_t *nrec, uint32_t cap, uint32_t *parts, uint32_t *dead, uint32_t *fast) {
    uint32_t grp = ps->grp, prevg = ps->prevg, prev = ps->prev, cur = ps->cur;
    if (!ps->started) {
        ps->started = 1; grp = rd32(g + 0x1a5a3b4u); prevg = 0; if (!grp) return 0; prev = 0; cur = rd32(g + grp + 0x30);
        if (!on_main && !pj_log(g, grp, 0x40)) { ps->started = 0; ps->grp = 0; return 1; }
    }
    for (;;) {
        while (cur) {
            const uint32_t base = rd32(g + 0x1a5a3bcu);
            const int heap = cur < base || cur >= base + 0x8000u;
            if (!on_main && ((heap && (*nrec >= cap || rd32(g + cur + 0x3c) != 0)) || !pj_log(g, cur - 4u, 0x44))) {
                ps->grp = grp; ps->prevg = prevg; ps->prev = prev; ps->cur = cur; return 1;
            }
            (*parts)++;
            int kill = cmpcc((double)ldf(g + 0x8af004u), (double)ldf(g + cur + 0x18)) == 0;   /* fcomp; test ah,41h; je */
            if (!kill) { if (pj_cb_fast(g, grp, cur)) (*fast)++; else kill = !pj_cb(g, grp, cur, 0); }
            if (!kill) { prev = cur; cur = rd32(g + cur + 0x30); continue; }
            (*dead)++;
            const uint32_t next = rd32(g + cur + 0x30);
            if (prev) wr32(g + prev + 0x30, next); else wr32(g + grp + 0x30, next);
            const uint32_t b2 = rd32(g + 0x1a5a3bcu);
            if (cur < b2 || cur >= b2 + 0x8000u) {
                if (rd32(g + cur + 0x3c) != 0) { PJS.spin++; for (;;) { } }  /* 0x492320: the game spins here too (main only) */
                wr32(g + cur - 4u, 0x89abcdefu);
                if (on_main) {
                    const uint32_t mm = rd32(g + 0x01D19CACu), args[3] = { cur - 4u, 0x8ba644u, 0x360u };
                    gc_call(pj_state, rd32(g + mm + 4u), NULL, 3, args); PJS.frees++;
                } else rec[(*nrec)++] = cur - 4u;
            } else {
#if !defined(__arm__)
                if (!(pj_mut == 2 && *dead == 3))
#endif
                { wr32(g + cur + 0x3c, rd32(g + 0x1a5a3c0u)); wr32(g + 0x1a5a3c0u, cur); }
            }
            cur = next;
        }
        if (rd32(g + grp + 0x30) == 0) {
            const uint32_t nx = rd32(g + grp + 0x34);
            if (prevg) wr32(g + prevg + 0x34, nx); else wr32(g + 0x1a5a3b4u, nx);
        } else prevg = grp;
        const uint32_t ng = rd32(g + grp + 0x34);
        if (!ng) return 0;
        if (!on_main && !pj_log(g, ng, 0x40)) { ps->grp = ng; ps->prevg = prevg; ps->prev = 0; ps->cur = rd32(g + ng + 0x30); return 1; }
        grp = ng; prev = 0; cur = rd32(g + grp + 0x30);
    }
}
static void pj_run(void *arg) {   /* the worker */
    pj_job_t *j = (pj_job_t *)arg;
    j->t_start = sa2v_plat_mono_us();
    const uint32_t csr0 = pj_csr(); pj_setcsr(j->csr);
#if defined(__arm__)
    const uint32_t cap = PJ_CAP;
#else
    const uint32_t cap = pj_cap;
#endif
    pj_ln = 0; pj_log(j->g, 0x1a5a3b4u, 0x10);
    j->stopped = pj_walk(j->g, &j->pos, 0, j->rec, &j->nrec, cap, &j->parts, &j->dead, &j->fast);
    if (j->images) pj_post_images(j->g);
    pj_setcsr(csr0);
    j->t_end = sa2v_plat_mono_us();
}
/* main: apply what the worker left (the Deallocate calls in order, then the rest of the walk if it stopped) */
static void pj_apply(void *state, u8 *g) {
    void *const s0 = pj_state; pj_state = state;
#if !defined(__arm__)
    if (pj_mut == 3 && PJ.nrec > 1) { for (uint32_t i = 0, k = PJ.nrec - 1; i < k; i++, k--) { const uint32_t t = PJ.rec[i]; PJ.rec[i] = PJ.rec[k]; PJ.rec[k] = t; } }
#endif
    const uint32_t mm = rd32(g + 0x01D19CACu);
    for (uint32_t i = 0; i < PJ.nrec; i++) {
        const uint32_t args[3] = { PJ.rec[i], 0x8ba644u, 0x360u };
        gc_call(state, rd32(g + mm + 4u), NULL, 3, args); PJS.frees++;
    }
    if (PJ.stopped) {   /* the rest of the walk on main, in the FP environment of the post (the job's) */
        uint32_t n = 0; PJS.resumed++;
        const uint32_t csr0 = pj_csr(); pj_setcsr(PJ.csr);
        pj_walk(g, &PJ.pos, 1, NULL, &n, 0, &PJ.parts, &PJ.dead, &PJ.fast);
        pj_setcsr(csr0);
    }
    pj_state = s0;
}

/* ---- phases: 0 idle, 1 posted (the slot not reached: the job may still be undone), 2 owned (the slot passed: Deallocates pending) ---- */
static int pj_phase; static int pj_slot_list = -1; static uint32_t pj_task_ptr; static uint64_t pj_t_slot;
static uint32_t pj_wait(int why) {
    const uint32_t t = sa2v_pj_ticket;
    if (!sa2v_vj_aux_done(t)) PJS.waits[why]++;
    const uint64_t w = sa2v_vj_aux_wait(t); PJS.wait_us += w;
    return (uint32_t)w;
}
static void pj_done_stats(void) {
    PJS.parts += PJ.parts; PJS.dead += PJ.dead; PJS.fast += PJ.fast;
    PJS.lat_us += PJ.t_start - PJ.t_post; PJS.job_us += PJ.t_end - PJ.t_start; PJS.jobs++;
}
static void pj_clear(void) { __atomic_store_n(&sa2v_pj_ticket, 0u, __ATOMIC_RELEASE); sa2v_heap_pj_hook = 0; pj_phase = 0; }
static void pj_abort(int why) {   /* phase 1: wait, put every logged record back, forget the job */
    pj_wait(why); PJS.aborts[why]++;
    pj_undo(PJ.g); pj_done_stats(); pj_clear();
}
/* the join (main thread). Phase 1: a heap op is no conflict (the job makes none), a later task list before the slot's is none
 * either; anything else undoes the job. Phase 2: wait, (mode 3 window check), the Deallocates, done. */
void sa2v_pj_join(void *state, void *memory, int why) {
    if (!sa2v_pj_ticket) return;
    if ((unsigned)why >= PJ_NJ) why = PJ_J_SYNC;
    if (pj_phase == 1) { if (why == PJ_J_HEAP) return; pj_abort(why); return; }
    const uint64_t tj = sa2v_plat_mono_us();
    PJS.joins[why]++;
    pj_wait(why);
    PJS.win_us += tj - PJ.t_post; PJS.post_slot_us += tj - pj_t_slot;
    __atomic_store_n(&sa2v_pj_ticket, 0u, __ATOMIC_RELEASE);   /* before the guest calls: the Deallocate's heap op must not re-join */
    sa2v_heap_pj_hook = 0; pj_phase = 0;
    u8 *g = memory ? (u8 *)memory : pj_mem;
    if (sa2v_part_job == 3) {   /* window check after the slot: every logged record unchanged since the worker wrote it, group parameters too */
        const uint32_t d = pj_post_diff(g);
        if (d) PJS.w_out++;
        if (d) PJS.w_bad++; else PJS.w_ok++;
    }
    pj_apply(state ? state : pj_state, g);
    pj_done_stats();
}
/* a guest heap op on the main thread (sa2v_heap.c; the hook is set in phase 2 only) */
void sa2v_pj_join_heap(void) {
    if (sa2v_pj_ticket && sa2v_self_tp() == pj_tp) sa2v_pj_join(pj_state, pj_mem, PJ_J_HEAP);
}
void sa2v_pj_sync(void) { if (sa2v_pj_ticket) sa2v_pj_join(pj_state, pj_mem, PJ_J_SYNC); }   /* live A/B switch, shutdown */

static int pj_eligible(const u8 *s, const u8 *g, uint32_t task, int count) {
    int why = -1;
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    if (g[0x174aff7u]) why = 0;
    else if (!pc24(s) || (cw & 0xC00u)) why = 2;
    else if (rd32(g + 0x01D19BA4u) == 0) why = 3;
    else if ((sa2v_particle_nat & 3) != 1) why = 4;
    else if (!sa2v_vj_worker_alive()) why = 5;
    else if (!task || rd32(g + task + 0xc) != 0) why = 6;
    else for (uint32_t gr = rd32(g + 0x1a5a3b4u), k = 0; gr && k < 4096; gr = rd32(g + gr + 0x34), k++) if (rd32(g + gr + 0x20) != 0x6c9f90u) { why = 1; break; }
    if (why >= 0) { if (count) PJS.inl[why]++; return 0; }
    return 1;
}
static int pj_post(u8 *g, int images) {
    memset(&PJ.pos, 0, sizeof PJ.pos); PJ.g = g; PJ.csr = pj_csr_nearest(); PJ.stopped = 0; PJ.nrec = 0; PJ.parts = PJ.dead = PJ.fast = 0;
    PJ.images = images; PJ.t_post = sa2v_plat_mono_us(); PJ.t_start = PJ.t_end = PJ.t_post;
    const uint32_t t = sa2v_vj_aux_post(pj_run, &PJ);
    if (!t) return 0;
    __atomic_store_n(&sa2v_pj_ticket, t, __ATOMIC_RELEASE);
    pj_phase = 1; PJS.posts++;
    PJS.post_us += sa2v_plat_mono_us() - PJ.t_post;
    return 1;
}
/* every 0x46F8C0 entry (sa2v_cpu_sections.c; host: tools/partjob/census.c): `root` = not nested in another object pass */
int sa2v_pj_early = 1;   /* run.cfg pj_early= (host env SA2V_PJ_EARLY): 1 = post at the first task list of the tick, 0 = at the slot */
void sa2v_pj_list_entry(void *state, void *memory, int root) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const int L = (int)rd32(g + rd32(s + N_ESP) + 4u);
    if (sa2v_pj_ticket) {
        if (pj_phase == 1 && root && L <= pj_slot_list) return;   /* still before the slot's list: the window goes on */
        sa2v_pj_join(state, memory, PJ_J_OBJ);
    }
    if (!sa2v_part_job || !sa2v_pj_early || !root || L != 0 || pj_slot_list <= 0 || sa2v_pj_ticket) return;
    if (!pj_eligible(s, g, pj_task_ptr, 0)) return;
    pj_state = state; pj_mem = g; pj_tp = sa2v_self_tp();
    if (pj_post(g, sa2v_part_job >= 2)) PJS.early++;
}

/* the slot (the task main with part_job on): 1 = handled (*ret set) */
static int pj_task(void *state, uint32_t pc, void *memory, void **ret) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp = rd32(s + N_ESP), task = rd32(g + esp + 4u);
    if (rd32(g + esp) == 0x46F8E6u) pj_slot_list = (int)rd32(s + N_EBP);   /* the root runner 0x46F8C0 keeps the list index in EBP */
    pj_task_ptr = task;
    if (sa2v_pj_ticket && pj_phase == 2) sa2v_pj_join(state, memory, PJ_J_TASK);
    if (!sa2v_part_job) { if (sa2v_pj_ticket) pj_abort(PJ_J_TASK); return 0; }
    if (!pj_eligible(s, g, task, 1)) { if (sa2v_pj_ticket) pj_abort(PJ_J_TASK); return 0; }   /* the slot disagrees with the post: undo */
    pj_state = state; pj_mem = g; pj_tp = sa2v_self_tp();
    if (!sa2v_pj_ticket) { if (!pj_post(g, sa2v_part_job >= 2)) { PJS.inl[5]++; return 0; } }
    pj_t_slot = sa2v_plat_mono_us(); PJS.slots++;
    PJS.pre_slot_us += pj_t_slot - PJ.t_post;
    if (sa2v_part_job >= 2) {   /* the job's result against memory now (nobody wrote in between), then (2) against the inline native */
        pj_wait(PJ_J_TASK);
        const uint32_t d = pj_post_diff(g);
        if (d) PJS.w_in++;
        if (sa2v_part_job == 2) {
            pj_done_stats();
            const uint32_t nrec = PJ.nrec, stopped = (uint32_t)PJ.stopped;
            pj_undo(g); pj_clear();
            const uint32_t l0 = rd32(g + 0x1a557d4u);
            *ret = nat_491be0(state, pc, memory);
            const uint32_t drec = pj_post_diff(g);
            int blist = 0;
            if (!stopped) {   /* the inline run's Deallocates: the new nodes of [1A557D4h] (+0 pointer, +8 next), newest first */
                uint32_t k = 0, nd = rd32(g + 0x1a557d4u);
                while (nd && nd != l0 && k < nrec + 1) { if (k >= nrec || rd32(g + nd) != PJ.rec[nrec - 1 - k]) blist = 1; nd = rd32(g + nd + 8); k++; }
                if (k != nrec) blist = 1;
            } else PJS.v_skip++;
            PJS.v_rec += drec != 0; PJS.v_list += (uint32_t)blist;
            if (drec || blist || d) PJS.v_bad++; else PJS.v_ok++;
            return 1;
        }
        if (d) PJS.w_bad++;   /* mode 3: the pre-slot half of the window check; the post-slot half at the join */
    }
    pj_phase = 2;
    sa2v_heap_pj_hook = sa2v_pj_join_heap;   /* J_HEAP (sa2v_heap.c) */
    wr32(s + N_ESP, esp + 4u);                /* return from the task (EAX/ECX/EDX, SW dead at both runner call sites) */
    *ret = memory;
    return 1;
}
static void pj_dump(void (*out)(const char *)) {
    if (!sa2v_part_job && !PJS.posts) return;
    char b[900]; int k = 0;
    const double n = PJS.jobs ? (double)PJS.jobs : 1.0, ns = PJS.slots ? (double)PJS.slots : 1.0;
    k += snprintf(b + k, sizeof b - k, "PARTJOB mode %d early %d posts %u (early %u) slots %u inline", sa2v_part_job, sa2v_pj_early, PJS.posts, PJS.early, PJS.slots);
    for (int i = 0; i < 8; i++) k += snprintf(b + k, sizeof b - k, " %s %u", pj_inn[i], PJS.inl[i]);
    k += snprintf(b + k, sizeof b - k, " | joins");
    for (int i = 0; i < PJ_NJ; i++) k += snprintf(b + k, sizeof b - k, " %s %u/%u", pj_jn[i], PJS.joins[i], PJS.waits[i]);
    k += snprintf(b + k, sizeof b - k, " (joined/waited) aborts");
    for (int i = 0; i < PJ_NJ; i++) k += snprintf(b + k, sizeof b - k, " %s %u", pj_jn[i], PJS.aborts[i]);
    k += snprintf(b + k, sizeof b - k, " | per job us: queue %.1f run %.1f, post->slot %.1f slot->join %.1f post->join %.1f, main wait %.1f post %.1f | wait %.3f ms job %.3f ms"
                  " | particles %u fast %u dead %u frees %u resumed %u | verify ok %u bad %u (rec %u list %u pre-slot %u) skip %u | window ok %u bad %u",
                  (double)PJS.lat_us / n, (double)PJS.job_us / n, (double)PJS.pre_slot_us / ns, (double)PJS.post_slot_us / ns, (double)PJS.win_us / ns,
                  (double)PJS.wait_us / n, (double)PJS.post_us / n, (double)PJS.wait_us / 1000.0, (double)PJS.job_us / 1000.0,
                  PJS.parts, PJS.fast, PJS.dead, PJS.frees, PJS.resumed, PJS.v_ok, PJS.v_bad, PJS.v_rec, PJS.v_list, PJS.w_in, PJS.v_skip, PJS.w_ok, PJS.w_bad);
    out(b);
}
