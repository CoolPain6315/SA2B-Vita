/* Translator glue: dispatch of calls/jumps between lifted functions and into the runtime's thunks, guest callbacks,
 * guest thread entry. See sa2v_glue.c. */
#ifndef SA2V_GLUE_H
#define SA2V_GLUE_H
#include <stdint.h>
#include "sa2v_rt.h"

typedef void *(*sa2v_lifted_fn)(void *state, uint32_t pc, void *memory);
typedef struct { uint32_t va; sa2v_lifted_fn fn; } sa2v_glue_fn;   /* sorted by va */

#define SA2V_GLUE_MAX_THREADS 16u
#define SA2V_GLUE_STATE_BYTES 4096u            /* Remill's x86 State is ~3.5 KB */
#define SA2V_GLUE_SENTINEL    0xFFFFFFF0u      /* return address pushed by guest calls from the host */

typedef struct {
    sa2v_rt *rt;
    uint8_t *mem;
    const sa2v_glue_fn *table; unsigned n;
    uint8_t *states[SA2V_GLUE_MAX_THREADS];
    uint8_t *main_state;
    unsigned long long lifted_calls, thunk_calls;   /* lifted_calls: only counted in builds with -DSA2V_GLUE_CALL_COUNT=1 (p1-calli) */
} sa2v_glue;

void sa2v_glue_init(sa2v_rt *rt, uint8_t *memory, const sa2v_glue_fn *table, unsigned n);
void sa2v_glue_install_hooks(sa2v_rt *rt);           /* rt->hooks.guest_call */
void sa2v_glue_set_main_state(void *state);          /* register state used for callbacks outside any import */
void sa2v_glue_set_own(unsigned thread, int own);    /* scheduler cfg.own_switched: thread changed kind (live switch) */
sa2v_lifted_fn sa2v_glue_lookup(uint32_t va);
uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned nargs, const uint32_t *args);
/* sa2v_sched_cfg.run */
uint32_t sa2v_glue_run(sa2v_rt *rt, unsigned thread, uint32_t guest_stack_top, uint32_t fn, unsigned nargs,
                       const uint32_t *args, void *ctx);
void sa2v_glue_fatal(const char *msg);                /* weak default: print and abort */
const sa2v_glue *sa2v_glue_stats(void);
void sa2v_glue_preempt_request(void);              /* a timer calls this every few ms: the running guest thread yields */
void sa2v_glue_sleep_ms(void *state, unsigned ms, uint32_t caller);   /* natives: Sleep(ms) on the calling guest thread (0 = yield) */
extern uint64_t (*sa2v_glue_clock)(void);          /* set to profile time inside runtime thunks */
void sa2v_glue_profile_reset(void);
void sa2v_glue_profile_top(void (*out)(uint32_t pc, uint64_t us, uint32_t n), unsigned k);
void sa2v_glue_track_hits(int on);
/* the two debugging switches live in one object so the dispatcher's fast path tests them from one address; the old names stay */
typedef struct { void (*trace)(uint32_t va); int shadow; } sa2v_glue_dbg_t;
extern sa2v_glue_dbg_t sa2v_glue_dbg;
#define sa2v_glue_lookup_trace (sa2v_glue_dbg.trace)   /* debugging: called with every looked-up target when set */
unsigned sa2v_glue_write_hits(const char *path);    /* the VAs looked up so far; returns the count */
#define sa2v_glue_shadow (sa2v_glue_dbg.shadow)           /* 1: keep a shadow stack of guest calls */
int sa2v_glue_is_own_state(const void *state);            /* 1 if state belongs to an own-core thread */
void sa2v_glue_print_shadow(void *state, int fd);
void sa2v_glue_setup_teb(void *state, unsigned thread, uint32_t stack_top, uint32_t stack_size);  /* FS -> TEB */
unsigned sa2v_glue_patch_iat(uint32_t image_base, unsigned *unmatched);   /* IAT -> runtime thunks */

/* p1-calli (2026-12-10): per-call-site inline cache in front of __remill_function_call (sa2v_glue.c "fill-once" cells; docs/P1_CALLI_GLUE_20261210.md).
 * sa2v_glue_calli_ic_set(1) (run.cfg calli_ic=1) enables it; off, every site calls __remill_function_call as before (so --wrap profiles still see
 * them). Exact: the cell's function is the one the dispatcher's lookup returns for that target. Use: SA2V_CALLI_IC(s, target, g) at a native site
 * whose targets are few (1-2; megamorphic sites such as task-list loops miss forever with fill-once cells: leave them on __remill_function_call). */
typedef struct { uint32_t va; sa2v_lifted_fn fn; } sa2v_calli_ic;
extern int sa2v_calli_ic_on;
void sa2v_glue_calli_ic_set(int on);
void *sa2v_calli_miss(sa2v_calli_ic *c, unsigned n, void *state, uint32_t pc, void *memory);
void *sa2v_calli_miss_jump(sa2v_calli_ic *c, unsigned n, void *state, uint32_t pc, void *memory);
void *sa2v_calli_dm_miss(sa2v_calli_ic *slot, void *state, uint32_t pc, void *memory);
void *__remill_function_call(void *state, uint32_t pc, void *memory);
static inline __attribute__((always_inline)) void *sa2v_calli2(sa2v_calli_ic *c, void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_calli_ic_on, 1)) {
        sa2v_lifted_fn f;
        if (__atomic_load_n(&c[0].va, __ATOMIC_RELAXED) == pc) f = __atomic_load_n(&c[0].fn, __ATOMIC_RELAXED);
        else if (__atomic_load_n(&c[1].va, __ATOMIC_RELAXED) == pc) f = __atomic_load_n(&c[1].fn, __ATOMIC_RELAXED);
        else return sa2v_calli_miss(c, 2, state, pc, memory);
        if (__builtin_expect(f != 0, 1)) return f(state, pc, memory);
    }
    return __remill_function_call(state, pc, memory);
}
/* Wave 32B: 512-entry (4 KB, L1D-resident) direct-mapped IC for megamorphic main-thread dispatch loops (ne, sortdisp, xlu_flush) */
static inline __attribute__((always_inline)) void *sa2v_calli_dm512(sa2v_calli_ic *tab, void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_calli_ic_on, 1)) {
        const unsigned h = ((pc >> 4) * 2654435761u) >> 23;
        sa2v_calli_ic *e = &tab[h];
        if (__builtin_expect(e->va == pc, 1)) {
            const sa2v_lifted_fn f = e->fn;
            if (__builtin_expect(f != 0, 1)) return f(state, pc, memory);
            return __remill_function_call(state, pc, memory);
        }
        return sa2v_calli_dm_miss(e, state, pc, memory);
    }
    return __remill_function_call(state, pc, memory);
}
#define SA2V_CALLI_IC(s, pc, g) ({ static sa2v_calli_ic ic_[2] __attribute__((aligned(16))); sa2v_calli2(ic_, (s), (pc), (g)); })
#define SA2V_CALLI_DM(s, pc, g) ({ static sa2v_calli_ic dm_[512] __attribute__((aligned(32))); sa2v_calli_dm512(dm_, (s), (pc), (g)); })

/* the runtime's thunk dispatcher (runtime/com/sa2v_com.h) */
uint32_t sa2v_thunk_dispatch_rt(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t target);
#endif
