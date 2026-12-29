/* Translator glue: connects lifted functions (sub_X(state, pc, memory)) with each other and with the runtime.
 *
 * Remill turns every CALL/JMP whose target it could not resolve inside the lifted function into
 * __remill_function_call / __remill_jump (state, target, memory). Here:
 *   - a target in the runtime's thunk ranges (imports 0x200000.., COM methods 0x210000..) goes to
 *     sa2v_thunk_dispatch_rt, which runs the host handler and pops the return address and the callee-popped
 *     arguments exactly as the real callee's RET would (the lifted caller then continues after its CALL);
 *   - any other target is looked up in the table of lifted functions (sorted by guest address) and called; the
 *     lifted callee's own RET pops the return address the CALL pushed. A JMP to another function (tail call,
 *     `jmp [IAT]` import stubs) is the same: the callee returns straight to our caller's caller;
 *   - anything else traps by address.
 * It also provides the runtime hooks that need to run guest code: guest_call (callbacks: window procedures,
 * TLS/timer callbacks, EnumSystemLocales) and the scheduler's `run` (thread entry points), each on the calling
 * guest thread's register state.
 *
 * State offsets come from build/x87sem/offsets_{host,vita}.h (included by the build with -include).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_glue.h"
#include "sa2v_com.h"
#include "sa2v_com_fast.h"
#include <unistd.h>

#ifndef SA2V_GLUE_CALL_COUNT
#define SA2V_GLUE_CALL_COUNT 0   /* p1-calli: 1 = count lifted calls in G.lifted_calls (diag; a 64-bit RMW per dispatch) */
#endif
#if defined(__vita__) || defined(__arm__)
#define OFF(r) VITA_##r
#else
#define OFF(r) HOST_##r
#endif

/* Glue state and the fast-path state of the indirect-call dispatcher in one object, so the hot path addresses it all from one base:
 *   g       the glue (counters, table, states)
 *   lc      lifted-call lookup cache (sa2v_glue_lookup): 2-way set associative, LC_SETS sets of 2 {va, fn} (p1-calli 2026-12-10: was 4096 x 1
 *           direct mapped = 32 KB on the Vita, the whole A9 L1D; now 16 KB with ~14x fewer table misses on the CE route, docs/P1_CALLI_GLUE_20261210.md).
 *           Way 0 = most recent: the dispatcher's fast path probes way 0 only (as before: one compare); a way-1 hit (~1 % of lookups on the CE
 *           route) takes the slow path, where sa2v_glue_lookup swaps the two ways; a miss moves way 0 to way 1 and fills way 0.
 *   own_n   own-core threads that exist (the fast path tests the calling state's own flag)
 *   off     non-zero: the fast path is disabled (hit tracking on, or the table has entries in a range dispatch_slow handles
 *           before the table: thunks, COM, 0x08101000) */
#ifndef LC_BITS
#define LC_BITS 10u
#endif
#define LC_SETS (1u << LC_BITS)
#define LC_SET(va) (((va) * 2654435761u) >> (32u - LC_BITS))
static struct { sa2v_glue g; unsigned own_n, off; struct { uint32_t va; sa2v_lifted_fn fn; } lc[LC_SETS][2]; } F __attribute__((aligned(64)));
#define G F.g
#define g_lc F.lc
#define g_own_n F.own_n

static uint8_t *g_hits;   /* (defined below) */
static void calli_gate(void);   /* p1-calli (below) */
static uint32_t rd32(const uint8_t *st, unsigned off) { uint32_t v; memcpy(&v, st + off, 4); return v; }
static void wr32(uint8_t *st, unsigned off, uint32_t v) { memcpy(st + off, &v, 4); }

void sa2v_glue_init(sa2v_rt *rt, uint8_t *memory, const sa2v_glue_fn *table, unsigned n) {
    memset(&G, 0, sizeof G);
    G.rt = rt; G.mem = memory; G.table = table; G.n = n;
    memset(g_lc, 0, sizeof g_lc);
    F.off = g_hits != NULL;
    for (unsigned i = 0; i < n; i++) {   /* a table entry dispatch() would route before the lookup disables the fast path */
        const uint32_t v = table[i].va;
        if ((v >= 0x200000u && v < 0x201400u) || (v >= 0x210000u && v < 0x220000u) || v == 0x08101000u) F.off = 1;
    }
    for (unsigned i = 1; i < n; i++)
        if (table[i - 1].va >= table[i].va) { fprintf(stderr, "sa2v_glue: table not sorted at %u\n", i); abort(); }
    calli_gate();
}

/* which table entries were looked up (indirect calls/jumps, callbacks, thread entries): sa2v_glue_write_hits()
 * writes them, so a smaller build can link only the code a run reached (direct callees come along at link time) */
static uint8_t *g_hits;
sa2v_glue_dbg_t sa2v_glue_dbg;   /* debugging: .trace is called with every looked-up target when set; .shadow = 1 keeps a shadow stack (see sa2v_glue.h) */
void sa2v_glue_track_hits(int on) { if (on && !g_hits) g_hits = (uint8_t *)calloc(1, 1u << 21); if (g_hits) F.off = 1; calli_gate(); }
unsigned sa2v_glue_write_hits(const char *path) {
    if (!g_hits) return 0;
    FILE *f = fopen(path, "w"); unsigned n = 0;
    if (!f) return 0;
    for (unsigned i = 0; i < G.n; i++) {
        uint32_t k = G.table[i].va - 0x400000u;
        if (k < (1u << 24) && (g_hits[k >> 3] >> (k & 7) & 1)) { fprintf(f, "0x%x\n", G.table[i].va); n++; }
    }
    fclose(f);
    return n;
}
/* Indirect calls between translated functions (~180,000 a second in the intro on the Vita) look their target up
 * here: a 2-way set-associative cache in front of the binary search over the sorted table. */
static sa2v_lifted_fn lookup_slow(uint32_t va);
static inline __attribute__((always_inline)) sa2v_lifted_fn lc_probe(uint32_t va) {   /* way 0 only (the fast path) */
    const unsigned h = LC_SET(va);
    return g_lc[h][0].va == va ? g_lc[h][0].fn : NULL;
}
sa2v_lifted_fn sa2v_glue_lookup(uint32_t va) {
    const unsigned h = LC_SET(va);
    if (!g_hits && !sa2v_glue_lookup_trace) {
        if (g_lc[h][0].va == va && g_lc[h][0].fn) return g_lc[h][0].fn;
        if (g_lc[h][1].va == va && g_lc[h][1].fn) {   /* way-1 hit: swap, so the fast path finds it next time */
            const sa2v_lifted_fn fn = g_lc[h][1].fn; g_lc[h][1] = g_lc[h][0]; g_lc[h][0].va = va; g_lc[h][0].fn = fn; return fn;
        }
    }
    sa2v_lifted_fn fn = lookup_slow(va);
    if (fn && g_lc[h][0].va != va) { g_lc[h][1] = g_lc[h][0]; g_lc[h][0].va = va; g_lc[h][0].fn = fn; }   /* way 0 -> way 1 (also replaces a way-1 copy of va) */
    return fn;
}
static sa2v_lifted_fn lookup_slow(uint32_t va) {
    unsigned lo = 0, hi = G.n;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (G.table[mid].va == va) {
            uint32_t k = va - 0x400000u;
            if (g_hits && k < (1u << 24)) g_hits[k >> 3] |= (uint8_t)(1u << (k & 7));
            if (sa2v_glue_lookup_trace) sa2v_glue_lookup_trace(va);
            return G.table[mid].fn;
        }
        if (G.table[mid].va < va) lo = mid + 1; else hi = mid;
    }
    return NULL;
}

static int in_thunks(uint32_t pc) {
    return (pc >= 0x200000u && pc < 0x201400u) || (pc >= 0x210000u && pc < 0x220000u);
}

/* debugging aid: a shadow stack of guest call targets per register state (sa2v_glue_shadow = 1 to record),
 * printed by sa2v_glue_print_shadow() when something goes wrong */
static struct { void *st; unsigned d; uint32_t pc[256]; } SH[SA2V_GLUE_MAX_THREADS + 1];
static unsigned sh_slot(void *st) {
    for (unsigned i = 0; i <= SA2V_GLUE_MAX_THREADS; i++) if (SH[i].st == st) return i;
    for (unsigned i = 0; i <= SA2V_GLUE_MAX_THREADS; i++) if (!SH[i].st) { SH[i].st = st; return i; }
    return 0;
}
void sa2v_glue_print_shadow(void *st, int fd) {
    unsigned i = sh_slot(st), d = SH[i].d; char m[64];
    for (unsigned k = 0; k < d && k < 256; k++) {
        int n = snprintf(m, sizeof m, "  guest frame %u: 0x%08x\n", d - 1 - k, SH[i].pc[(d - 1 - k) % 256]);
        if (write(fd, m, (size_t)n) < 0) break;
        if (k >= 40) break;
    }
}
/* profiling: time spent inside each runtime thunk (imports and COM methods, i.e. the D3D9 front end, audio, files),
 * when the app sets sa2v_glue_clock. Everything else a thread does is translated game code. */
uint64_t (*sa2v_glue_clock)(void);
/* pt5-native memory: the 512 KB table (and the 32 KB `used` scratch of _top) is allocated on first use of the profiler (sa2v_glue_profile_reset,
 * called by main.c before it installs sa2v_glue_clock) instead of sitting in .bss of every build */
typedef struct { uint64_t us; uint32_t n; } glue_prof_t;
#define GLUE_PROF_N ((0x220000u - 0x200000u) / 4u)
static glue_prof_t *g_prof;
void sa2v_glue_profile_reset(void) { if (!g_prof) g_prof = (glue_prof_t *)calloc(GLUE_PROF_N, sizeof *g_prof); else memset(g_prof, 0, GLUE_PROF_N * sizeof *g_prof); }
void sa2v_glue_profile_top(void (*out)(uint32_t pc, uint64_t us, uint32_t n), unsigned k) {
    if (!g_prof) return;
    uint8_t *used = (uint8_t *)calloc(GLUE_PROF_N, 1);
    if (!used) return;
    for (unsigned r = 0; r < k; r++) {
        unsigned best = 0; uint64_t bu = 0;
        for (unsigned i = 0; i < GLUE_PROF_N; i++) if (!used[i] && g_prof[i].us > bu) { bu = g_prof[i].us; best = i; }
        if (!bu) break;
        used[best] = 1; out(0x200000u + 4u * best, bu, g_prof[best].n);
    }
    free(used);
}
extern volatile uint32_t sa2v_cur_fn;
/* Own-core guest threads (the scheduler's own-core mode, runtime/sched/sa2v_sched.c; off unless the scheduler installs
 * hooks.rt_enter/rt_exit/go_own). A thread the app selects with sa2v_glue_parallel(thread) becomes an "own" thread at
 * its start: it runs translated code on its own core without the baton, like a thread of the real game on a
 * multi-core PC. Every runtime call (import or COM thunk) from ANY guest thread then runs under the runtime lock
 * (rt_enter/rt_exit), so the runtime and the kernel32 sync shims see one call at a time. Glue state that is not safe
 * across cores: the lookup cache (own threads use their own caches), the statistics counters (approximate), the
 * shadow stack and hit tracking (debugging only). x86 LOCK-prefixed instructions take a global spinlock shared with the
 * Interlocked* imports (sa2v_atomic_lock). */
extern volatile uint8_t sa2v_preempt_flag;
int (*sa2v_glue_parallel)(unsigned thread);
uint32_t sa2v_glue_par_enters, sa2v_glue_par_leaves;      /* own threads started; thunk calls from own threads (approx.) */
#define OWN_MAX 8u   /* own threads with a lookup cache (was 4: a 5th own thread, e.g. own_core_of ADX, ran uncached) */
#define OWN_LC  1024u
static uint8_t g_own[SA2V_GLUE_MAX_THREADS];            /* 0 = baton thread, k = own thread with lookup cache k-1 */
static struct { uint32_t va; sa2v_lifted_fn fn; } g_lc_own[OWN_MAX][OWN_LC];
static uint8_t g_own_idx[SA2V_GLUE_MAX_THREADS];        /* the cache a slot got the first time it was an own thread (k) */
static uint8_t own_index(unsigned thread) {             /* one cache per slot, kept across live kind switches and reuse */
    if (!g_own_idx[thread]) { g_own_idx[thread] = (uint8_t)(1u + (g_own_n < OWN_MAX ? g_own_n : OWN_MAX)); __atomic_fetch_add(&g_own_n, 1u, __ATOMIC_SEQ_CST); }
    return g_own_idx[thread];
}
/* profiler (own-core mode): sa2v_own_guest[t] = 1 while own thread t runs translated code (0 inside a runtime call).
 * Lifted code and natives of EVERY thread store to the one global sa2v_cur_fn, so the sampler (poc/sa2v-vita main.c)
 * trusts sa2v_cur_fn as the baton thread's only while no own thread is in guest code; other samples are counted as
 * "main or own" overlap. Own threads write their runtime-call marks to sa2v_cur_fn_own instead of sa2v_cur_fn. */
volatile uint8_t sa2v_own_guest[SA2V_GLUE_MAX_THREADS];
volatile uint32_t sa2v_cur_fn_own;
/* scheduler cfg.own_switched (live kind switch, sa2v_sched_request_kind): called by thread `thread` itself under the runtime
 * lock, inside a runtime call (so its thunk exit re-reads g_own: profiler mark, nothing else differs between entry/exit) */
void sa2v_glue_set_own(unsigned thread, int own) {
    if (thread == 0 || thread >= SA2V_GLUE_MAX_THREADS) return;
    g_own[thread] = own ? own_index(thread) : 0;
    if (!own) sa2v_own_guest[thread] = 0;
}
static uint8_t g_states_store[SA2V_GLUE_MAX_THREADS][SA2V_GLUE_STATE_BYTES] __attribute__((aligned(16)));
static int thread_of(const void *state) {
    const uint8_t *p = (const uint8_t *)state;
    if (p >= g_states_store[0] && p < g_states_store[0] + sizeof g_states_store) return (int)((p - g_states_store[0]) / SA2V_GLUE_STATE_BYTES);
    if (p == G.main_state) return 0;
    for (unsigned i = 0; i < SA2V_GLUE_MAX_THREADS; i++) if (G.states[i] == state) return (int)i;
    return -1;
}
int sa2v_glue_is_own_state(const void *state) {
    const int t = thread_of(state);
    return t > 0 && g_own[t] != 0;
}
/* own threads: a per-thread cache in front of the binary search (the shared one is not safe across cores) */
static sa2v_lifted_fn lookup_own(unsigned k, uint32_t va) {
    const unsigned h = (va * 2654435761u) >> 22;
    if (k < OWN_MAX && g_lc_own[k][h].va == va && g_lc_own[k][h].fn) return g_lc_own[k][h].fn;
    sa2v_lifted_fn fn = lookup_slow(va);
    if (fn && k < OWN_MAX) { g_lc_own[k][h].va = va; g_lc_own[k][h].fn = fn; }
    return fn;
}
uint32_t sa2v_glue_unlocked_calls;                      /* no longer counted (hot path); kept for link compatibility */
/* A runtime thunk (import or COM method). Profiler marks: the thunk's address while the glue works, 0xFE0003 while the
 * thread waits for / takes the runtime lock (own-core mode; it used to be counted under the calling guest function),
 * then the COM dispatcher's own marks (0xFE0001/0xFE0002 locked; an unlocked call shows under the thunk address). */
/* run.cfg rl_diag=1 (default 0): which runtime calls wait for the runtime lock, and which call held it. Keys
 * (thread << 24 | thunk address); "held" = the thunk that had the lock last before a contended acquisition (0 = a runtime
 * entry that is not a thunk: preemption yield, Sleep native, scheduler). Updated under the runtime lock only. */
int sa2v_glue_rl_diag;
#define RLD_N 256u
static struct { uint32_t key, n; } g_rld_wait[RLD_N], g_rld_held[RLD_N];
static uint32_t g_rld_last, g_rld_lost;
static void rld_add(uint32_t key, int held) {
    __typeof__(g_rld_wait[0]) *t = held ? g_rld_held : g_rld_wait;
    const unsigned h = (key * 2654435761u) >> 24;
    for (unsigned k = 0; k < RLD_N; k++) { const unsigned i = (h + k) & (RLD_N - 1u);
        if (t[i].key == key && t[i].n) { t[i].n++; return; }
        if (!t[i].n) { t[i].key = key; t[i].n = 1; return; } }
    g_rld_lost++;
}
static void rld_name(uint32_t key, char *b, size_t n) {
    const uint32_t pc = key & 0xFFFFFFu; const unsigned th = key >> 24;
    const int sl = sa2v_slot_of_thunk(pc); const sa2v_import *it = sl >= 0 ? sa2v_slot_info((uint32_t)sl) : NULL;
    if (!pc) snprintf(b, n, "t%u:(non-thunk)", th);
    else if (it) snprintf(b, n, "t%u:%s", th, it->name);
    else snprintf(b, n, "t%u:COM%#x", th, pc);
}
/* top 12 waiters and holders, one line each (call from any thread; the counts are read without the lock) */
void sa2v_glue_rl_report(void (*out)(const char *line)) {
    for (int held = 0; held < 2; held++) {
        __typeof__(g_rld_wait[0]) c[RLD_N]; memcpy(c, held ? g_rld_held : g_rld_wait, sizeof c);
        char line[900]; int n = snprintf(line, sizeof line, "RLDIAG %s:", held ? "held by (last holder before a contended take)" : "contended takes by caller");
        for (int r = 0; r < 12; r++) {
            unsigned best = RLD_N; for (unsigned i = 0; i < RLD_N; i++) if (c[i].n && (best == RLD_N || c[i].n > c[best].n)) best = i;
            if (best == RLD_N) break;
            char nm[48]; rld_name(c[best].key, nm, sizeof nm);
            n += snprintf(line + n, sizeof line - (size_t)n, " %s %u", nm, c[best].n); c[best].n = 0;
            if (n >= (int)sizeof line - 60) break;
        }
        if (held) n += snprintf(line + n, sizeof line - (size_t)n, " | lost %u", g_rld_lost);
        out(line);
    }
}
/* run.cfg rl_hold_diag=1 (2026-11-27, docs/DIPS.md): which runtime calls HOLD the runtime lock for a long time (the sound / CRI own threads wait for the
 * same lock; a loading thread's long D3DX / file call starves them = audio underruns). One thunk call = one lock hold (nested takes by the same thread
 * are part of it). Per thunk (thread << 24 | address): calls >= 5 ms, >= 20 ms, the longest and the sum of those holds. Updated under the runtime lock. */
extern uint64_t sa2v_plat_mono_us(void);
int sa2v_glue_hold_diag;
extern int sa2v_rl_hold_diag; extern uint64_t sa2v_rl_dropped_us[];   /* runtime/sched/sa2v_sched.c */
#define RLH_N 128u
static struct { uint32_t key, n5, n20, max_us; uint64_t sum_us; } g_rlh[RLH_N];
static uint32_t g_rlh_lost, g_rlh_total_n5, g_rlh_total_n20;
static void rlh_add(uint32_t key, uint32_t dt) {
    const unsigned h = (key * 2654435761u) >> 25;
    for (unsigned k = 0; k < RLH_N; k++) {
        const unsigned i = (h + k) & (RLH_N - 1u);
        if (g_rlh[i].n5 && g_rlh[i].key != key) continue;      /* taken by another key */
        g_rlh[i].key = key; g_rlh[i].n5++;
        if (dt >= 20000u) g_rlh[i].n20++;
        if (dt > g_rlh[i].max_us) g_rlh[i].max_us = dt;
        g_rlh[i].sum_us += dt;
        return;
    }
    g_rlh_lost++;
}
/* one line: the 8 thunks with the largest summed long holds (read without the lock: approximate) */
void sa2v_glue_hold_report(void (*out)(const char *line)) {
    char line[900]; unsigned long long tot = 0; uint32_t n5 = g_rlh_total_n5, n20 = g_rlh_total_n20;
    int n = snprintf(line, sizeof line, "RLHOLD holds >= 5 ms %u (>= 20 ms %u) by call (n5/n20/max ms/sum ms):", n5, n20);
    static uint8_t used[RLH_N]; memset(used, 0, sizeof used);
    for (int r = 0; r < 8; r++) {
        int best = -1;
        for (unsigned i = 0; i < RLH_N; i++) if (g_rlh[i].n5 && !used[i] && (best < 0 || g_rlh[i].sum_us > g_rlh[best].sum_us)) best = (int)i;
        if (best < 0) break;
        used[best] = 1; char nm[48]; rld_name(g_rlh[best].key, nm, sizeof nm);
        n += snprintf(line + n, sizeof line - (size_t)n, " %s %u/%u/%.1f/%.0f;", nm, g_rlh[best].n5, g_rlh[best].n20, g_rlh[best].max_us / 1000.0, g_rlh[best].sum_us / 1000.0);
        tot += g_rlh[best].sum_us;
        if (n >= (int)sizeof line - 80) break;
    }
    snprintf(line + n, sizeof line - (size_t)n, " | lost %u", g_rlh_lost); (void)tot;
    out(line);
}
/* rl_wait_release: while the D3D9 caller waits in the GXM producer without the runtime lock (sa2v_d3d_released = 1,
 * set and cleared by it while it holds the lock), an own thread must not enter a d3d9 / d3dx9 import (D3D9 COM methods
 * are already refused for own threads: sa2v_com_type_unlocked). It waits here until the caller has the lock back. */
volatile int sa2v_d3d_released;
static int is_d3d_import(uint32_t pc) {
    const int sl = sa2v_slot_of_thunk(pc); const sa2v_import *it = sl >= 0 ? sa2v_slot_info((uint32_t)sl) : NULL;
    return it && (it->dll[0] | 0x20) == 'd' && it->dll[1] == '3' && (it->dll[2] | 0x20) == 'd';
}
static __attribute__((noinline)) void *thunk(void *state, uint32_t pc, void *memory) {
    sa2v_rt *const rt = G.rt;
    int me = -1;
    if (rt->hooks.rt_enter) {                      /* own-core mode: the runtime lock */
        me = thread_of(state);
        if (me < 0) me = 0;
        if (sa2v_rl_fast && g_own[me] && pc < 0x210000u) {   /* rl_fast: own threads' lock-free imports (sa2v_rt.h) */
            const int sl = sa2v_slot_of_thunk(pc);
            if (sl >= 0 && sa2v_import_fast(rt, (unsigned)me, state, (uint8_t *)memory, (uint32_t)sl)) return memory;
        }
        if (pc >= 0x210000u) {
            if (!g_own[me]) {                      /* a baton thread: audited D3D9 methods run without the lock */
                /* (dispatch already tried the unlocked path) */
                if (rt->trapped) sa2v_glue_fatal(rt->trap_msg);
                /* not marked, or a check failed: the locked path below */
            } else if (sa2v_com_type_unlocked((const sa2v_com *)rt->com, pc)) {
                char msg[128];                     /* the unlocked path assumes D3D9 state is baton-thread only */
                snprintf(msg, sizeof msg, "own-core thread %d called D3D9 COM method %#x: unsafe with unlocked D3D9 calls "
                         "(set sa2v_com_unlocked_off)", me, pc);
                sa2v_glue_fatal(msg);
            }
        }
        if (g_own[me]) { sa2v_own_guest[me] = 0; sa2v_cur_fn_own = pc; }   /* profiler: own thread leaves guest code */
        else sa2v_cur_fn = 0xFE0003u;              /* profiler: waiting for / taking the runtime lock */
        if (sa2v_glue_rl_diag && rt->hooks.rt_enter_c) {
            /* holder = the tag current BEFORE we wait (the thread that holds the lock now and its thunk, 0 = a non-thunk
             * runtime entry such as a Sleep/wait re-take); read without the lock: approximate by nature */
            extern int sa2v_rl_holder_tag;
            const uint32_t pre = (uint32_t)__atomic_load_n(&sa2v_rl_holder_tag, __ATOMIC_RELAXED);
            if (rt->hooks.rt_enter_c(rt, (unsigned)me)) { rld_add(((uint32_t)me << 24) | pc, 0); rld_add(pre, 1); }
            g_rld_last = pc; __atomic_store_n(&sa2v_rl_holder_tag, (int)(((uint32_t)me << 24) | pc), __ATOMIC_RELAXED);
        } else rt->hooks.rt_enter(rt, (unsigned)me);
        /* rl_wait_release gate: checked under the lock (the flag only changes while its owner holds the lock) */
        while (g_own[me] && pc < 0x210000u && __atomic_load_n(&sa2v_d3d_released, __ATOMIC_ACQUIRE) && is_d3d_import(pc)) {
            rt->hooks.rt_exit(rt, (unsigned)me); usleep(100); rt->hooks.rt_enter(rt, (unsigned)me);
        }
        if (g_own[me]) sa2v_glue_par_leaves++;
    }
    if (me < 0 || !g_own[me]) sa2v_cur_fn = pc;    /* the sampler sees runtime work under the thunk's address */
    uint64_t t0 = sa2v_glue_clock ? sa2v_glue_clock() : 0;
    const uint64_t hd0 = (__builtin_expect(sa2v_glue_hold_diag, 0) && me >= 0) ? sa2v_plat_mono_us() : 0;
    const uint64_t hdr0 = hd0 ? sa2v_rl_dropped_us[me] : 0;
    void *saved = rt->state;
    rt->state = state;
    /* COM thunks (0x210000..0x220000, above the import thunks) go straight to the COM dispatcher */
    uint32_t next = pc >= 0x210000u ? sa2v_com_call_rt(rt, state, (uint8_t *)memory, pc)
                                    : sa2v_thunk_dispatch_rt(rt, state, (uint8_t *)memory, pc);
    rt->state = saved;
    if (!next && rt->trapped) sa2v_glue_fatal(rt->trap_msg);
    if (__builtin_expect(hd0 != 0, 0)) { const uint64_t el = sa2v_plat_mono_us() - hd0, dr = sa2v_rl_dropped_us[me] - hdr0, d = el > dr ? el - dr : 0; if (d >= 5000u) { g_rlh_total_n5++; if (d >= 20000u) g_rlh_total_n20++; rlh_add(((uint32_t)me << 24) | pc, (uint32_t)d); } }
    G.thunk_calls++;
    if (sa2v_glue_clock && g_prof) { unsigned i = (pc - 0x200000u) / 4u; g_prof[i].us += sa2v_glue_clock() - t0; g_prof[i].n++; }
    if (me >= 0) { if (sa2v_glue_rl_diag) { extern int sa2v_rl_holder_tag; __atomic_store_n(&sa2v_rl_holder_tag, (int)((uint32_t)me << 24), __ATOMIC_RELAXED); g_rld_last = 0; } rt->hooks.rt_exit(rt, (unsigned)me); if (g_own[me]) sa2v_own_guest[me] = 1; }
    return memory;
}
static void *dispatch_slow(void *state, uint32_t pc, void *memory, const char *what) {
    if (pc - 0x210000u < 0x10000u) {               /* COM method: the unlocked path inline (own-core mode, baton thread) */
        sa2v_rt *const rt = G.rt;
        if (rt->hooks.rt_enter) {
            const int me = thread_of(state);
            if (me <= 0 || !g_own[me]) {
                sa2v_cur_fn = pc;                  /* profiler: dispatch + method under the thunk address */
                { FET_SUB(FET_SUB_COM_DISPATCH); if (sa2v_com_call_unlocked_inl(rt, state, (uint8_t *)memory, pc)) return memory; }
            }
        }
        return thunk(state, pc, memory);
    }
    if (in_thunks(pc)) return thunk(state, pc, memory);
    /* Data_DLL.dll exports prolog_motion and epilog_motion at RVA 0x1000. In the shipped
     * DLL this entry is literally a one-byte RET (verified at file offset 0x1000).
     * The DLL loader maps its data and resolves the export, but its code is outside the
     * sonic2app.exe lift table. Execute that RET with the guest stack so Chao World and
     * other motion users can call the documented no-op exports. */
    if (pc == 0x08101000u) {
        wr32((uint8_t *)state, OFF(ESP), rd32((const uint8_t *)state, OFF(ESP)) + 4u);
        return memory;
    }
    if (g_own_n) {                                 /* own threads skip the shared lookup cache */
        const int t = thread_of(state);
        if (t >= 0 && g_own[t]) {
            sa2v_lifted_fn f = lookup_own(g_own[t] - 1u, pc);
            if (!f) { char msg[96]; snprintf(msg, sizeof msg, "%s to 0x%08x: no translated function there", what, pc); sa2v_glue_fatal(msg); return memory; }
            return f(state, pc, memory);
        }
    }
    sa2v_lifted_fn fn = sa2v_glue_lookup(pc);
    if (!fn) {
        char msg[96];
        snprintf(msg, sizeof msg, "%s to 0x%08x: no translated function there", what, pc);
        sa2v_glue_fatal(msg);
        return memory;
    }
#if SA2V_GLUE_CALL_COUNT
    G.lifted_calls++;
#endif
    if (!sa2v_glue_shadow) return fn(state, pc, memory);
    unsigned i = sh_slot(state); SH[i].pc[SH[i].d++ % 256] = pc;
    void *r = fn(state, pc, memory);
    SH[i].d--;
    return r;
}

/* p1-calli (2026-12-10): the 64-bit call counter G.lifted_calls only with -DSA2V_GLUE_CALL_COUNT=1 (a read-modify-write on every call; diag only);
 * thunk / COM targets (0x200000..0x21FFFF, ~23 % of the main thread's dispatches on the CE route) go to dispatch_slow before the table probe (the
 * cache never holds them while F.off == 0, so the probe could only miss: same path as before, without the probe's L1 line) */
/* 12-10 BUILD_REGRESSION (docs/BUILD_REGRESSION_20261210.md): the thunk early-out and lc_probe's select gave __remill_function_call /
 * __remill_jump a new control-flow graph, so GCC dropped their PGO profile (ov-profile-all45-1207, -Wno-coverage-mismatch hides it): no
 * .text.hot.* section, the layout script's line missed, the dispatcher moved ~1.7 MiB out of the hot block. This body keeps the profiled
 * CFG (fm1210a's: one probe of way 0, va and fn tested in the one condition; thunk targets miss way 0 and take dispatch_slow as before)
 * and keeps p1-calli's 2-way table and the counter compiled out. Check with tools/pgo/pgo_match.py after any edit here. */
static inline __attribute__((always_inline)) void *dispatch_fast(void *state, uint32_t pc, void *memory, const char *what) {
    const unsigned h = LC_SET(pc);
    sa2v_lifted_fn fn = F.lc[h][0].fn;
    const uintptr_t so = (uintptr_t)state - (uintptr_t)g_states_store;
    const unsigned own = so < sizeof g_states_store ? g_own[so / SA2V_GLUE_STATE_BYTES] : 0;
    if (__builtin_expect(F.lc[h][0].va == pc && fn && !(own | F.off | (uintptr_t)sa2v_glue_dbg.trace | (unsigned)sa2v_glue_dbg.shadow), 1)) {
#if SA2V_GLUE_CALL_COUNT
        G.lifted_calls++;
#endif
        return fn(state, pc, memory);
    }
    return dispatch_slow(state, pc, memory, what);
}
#ifdef SA2V_CALLI_CENSUS
/* p1-calli (host census build only, -DSA2V_CALLI_CENSUS): every dispatch as {host return address = call site, target, frame | thread << 24 | kind << 30}
 * appended to the file named by env SA2V_CALLI_CENSUS (header: &__remill_function_call for the ASLR slide) until presented frame
 * SA2V_CALLI_CENSUS_TO (default 1500), then closed (the harness _exits without flushing stdio). tools/calli/census.c reads it. */
extern unsigned g_frames_presented(void);
void *__remill_function_call(void *state, uint32_t pc, void *memory);
static FILE *g_cen; static int g_cen_init; static unsigned g_cen_to;
static void census(void *ra, void *state, uint32_t pc, unsigned kind) {
    if (!g_cen_init) {
        g_cen_init = 1; const char *p = getenv("SA2V_CALLI_CENSUS"), *to = getenv("SA2V_CALLI_CENSUS_TO");
        g_cen_to = to ? (unsigned)atoi(to) : 1500u;
        if (p && (g_cen = fopen(p, "wb"))) { uint64_t a = (uint64_t)(uintptr_t)&__remill_function_call; fwrite(&a, 8, 1, g_cen); }
    }
    if (!g_cen) return;
    const unsigned fr = g_frames_presented();
    if (fr >= g_cen_to) { fclose(g_cen); g_cen = NULL; fprintf(stderr, "CALLI census closed at frame %u\n", fr); return; }
    const int t = thread_of(state);
    struct { uint64_t ra; uint32_t pc, f; } r = { (uint64_t)(uintptr_t)ra, pc, (fr & 0xFFFFFFu) | ((uint32_t)(t < 0 ? 63 : t) & 63u) << 24 | kind << 30 };
    fwrite(&r, sizeof r, 1, g_cen);
}
void *__remill_function_call(void *state, uint32_t pc, void *memory) { census(__builtin_return_address(0), state, pc, 0); return dispatch_fast(state, pc, memory, "call"); }
void *__remill_jump(void *state, uint32_t pc, void *memory) { census(__builtin_return_address(0), state, pc, 1); return dispatch_fast(state, pc, memory, "jump"); }
#else
void *__remill_function_call(void *state, uint32_t pc, void *memory) { return dispatch_fast(state, pc, memory, "call"); }
void *__remill_jump(void *state, uint32_t pc, void *memory) { return dispatch_fast(state, pc, memory, "jump"); }
#endif
void *__remill_function_return(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; return memory; }

/* p1-calli (2026-12-10, docs/P1_CALLI_GLUE_20261210.md): per-call-site inline caches (sa2v_glue.h sa2v_calli / SA2V_CALLI_IC, and the lifted
 * modules rewritten by tools/calli/ic_pass.py). A cell is FILL-ONCE: va goes 0 -> target once (CAS), then fn goes NULL -> the function the
 * table lookup returns for va, once; fn stays NULL for targets the dispatcher routes before the table (thunks, COM, the DLL RET, untranslated).
 * So any thread may read a cell without locks: fn != NULL always belongs to the cell's va (no torn pair is possible), and a cell that matches
 * with fn == NULL just takes __remill_function_call. Same target resolution as dispatch_fast / dispatch_slow (lookup_slow over the same
 * immutable table; own threads' lookup_own returns the same function). Off unless enabled: sa2v_glue_calli_ic_set(1) (run.cfg calli_ic=1),
 * and never while a debugging switch makes every lookup go slow (hit tracking, lookup trace, shadow stack) or the call counter is compiled in. */
int sa2v_calli_ic_on;
static int g_calli_req;
static void calli_gate(void) {
    sa2v_calli_ic_on = g_calli_req && !F.off && !g_hits && !sa2v_glue_dbg.trace && !sa2v_glue_dbg.shadow && !SA2V_GLUE_CALL_COUNT;
}
void sa2v_glue_calli_ic_set(int on) { g_calli_req = on; calli_gate(); }
uint32_t sa2v_calli_fills;   /* cells filled (diag) */
static void calli_fill(sa2v_calli_ic *c, unsigned n, uint32_t pc) {
    if (!sa2v_calli_ic_on || !pc) return;
    if (__builtin_expect(__atomic_load_n(&c[n - 1u].va, __ATOMIC_RELAXED) != 0u, 1)) return;
    for (unsigned i = 0; i < n; i++) {
        uint32_t v = __atomic_load_n(&c[i].va, __ATOMIC_RELAXED);
        if (v == pc) return;
        if (v) continue;
        uint32_t z = 0;
        if (!__atomic_compare_exchange_n(&c[i].va, &z, pc, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) { if (z == pc) return; continue; }
        /* claimed: thunk / COM / DLL RET / untranslated targets keep fn NULL (the dispatcher handles them first or traps) */
        sa2v_lifted_fn fn = (pc - 0x200000u < 0x20000u || pc == 0x08101000u) ? NULL : lookup_slow(pc);
        if (fn) __atomic_store_n(&c[i].fn, fn, __ATOMIC_RELAXED);
        sa2v_calli_fills++;
        return;
    }
}
#ifdef SA2V_CALLI_CENSUS   /* census build: a miss is recorded with kind 2 (call) / 3 (jump), return address = the inline-cache site */
#define CALLI_CEN(k) census(__builtin_return_address(0), state, pc, k)
#else
#define CALLI_CEN(k) ((void)0)
#endif
void *sa2v_calli_miss(sa2v_calli_ic *c, unsigned n, void *state, uint32_t pc, void *memory) { CALLI_CEN(2); calli_fill(c, n, pc); return dispatch_fast(state, pc, memory, "call"); }
void *sa2v_calli_miss_jump(sa2v_calli_ic *c, unsigned n, void *state, uint32_t pc, void *memory) { CALLI_CEN(3); calli_fill(c, n, pc); return dispatch_fast(state, pc, memory, "jump"); }
__attribute__((hot))
void *sa2v_calli_dm_miss(sa2v_calli_ic *slot, void *state, uint32_t pc, void *memory) {
    CALLI_CEN(2);
    if (__builtin_expect(sa2v_calli_ic_on && pc, 1)) {
        sa2v_lifted_fn fn = NULL;
        if (__builtin_expect(!(pc - 0x200000u < 0x20000u || pc == 0x08101000u), 1)) {
            const unsigned lh = LC_SET(pc);
            if (F.lc[lh][0].va == pc) fn = F.lc[lh][0].fn;
            else if (F.lc[lh][1].va == pc) fn = F.lc[lh][1].fn;
            else {
                fn = lookup_slow(pc);
                if (fn) { F.lc[lh][1] = F.lc[lh][0]; F.lc[lh][0].va = pc; F.lc[lh][0].fn = fn; }
            }
        }
        slot->fn = fn;
        slot->va = pc;
        sa2v_calli_fills++;
        if (__builtin_expect(fn != NULL, 1)) return fn(state, pc, memory);
    }
    return dispatch_fast(state, pc, memory, "call");
}
/* A branch to code outside the lifted window (Remill ends the function there): continue at that address as if it
 * were a function entry. The lifted fragment runs the rest of the code from there to its RET, which returns to our
 * caller exactly as the original function would have; an untranslated address traps as "jump to" (translated next). */
void *__remill_missing_block(void *state, uint32_t pc, void *memory) { return dispatch_fast(state, pc, memory, "jump"); }
void *__remill_error(void *state, uint32_t pc, void *memory) {
    (void)state; char msg[80]; snprintf(msg, sizeof msg, "remill error at 0x%08x", pc); sa2v_glue_fatal(msg); return memory;
}

/* LOCK-prefixed instructions: with one guest thread at a time nothing to do; once own threads exist (own-core mode)
 * the instruction runs under the spinlock the Interlocked* imports use too */
void *__remill_atomic_begin(void *memory) { if (g_own_n) sa2v_atomic_lock(); return memory; }
void *__remill_atomic_end(void *memory) { if (g_own_n) sa2v_atomic_unlock(); return memory; }
/* I/O port instructions (IN/OUT) cannot run in a Windows user-mode program: only reachable from data mistaken for code */
uint32_t __remill_read_io_port_32(void *memory, uint32_t port) {
    (void)memory; char msg[64]; snprintf(msg, sizeof msg, "IN from I/O port 0x%x", port); sa2v_glue_fatal(msg); return 0;
}
void *__remill_write_io_port_32(void *memory, uint32_t port, uint32_t v);
uint8_t __remill_read_io_port_8(void *memory, uint32_t port) { return (uint8_t)__remill_read_io_port_32(memory, port); }
uint16_t __remill_read_io_port_16(void *memory, uint32_t port) { return (uint16_t)__remill_read_io_port_32(memory, port); }
void *__remill_write_io_port_16(void *memory, uint32_t port, uint16_t v) { return __remill_write_io_port_32(memory, port, v); }
void *__remill_write_io_port_32(void *memory, uint32_t port, uint32_t v) {
    (void)v; char msg[64]; snprintf(msg, sizeof msg, "OUT to I/O port 0x%x", port); sa2v_glue_fatal(msg); return memory;
}
void *__remill_write_io_port_8(void *memory, uint32_t port, uint8_t v) {
    (void)v; char msg[64]; snprintf(msg, sizeof msg, "OUT to I/O port 0x%x", port); sa2v_glue_fatal(msg); return memory;
}

__attribute__((weak)) void sa2v_glue_fatal(const char *msg) {
    fprintf(stderr, "sa2v_glue: %s\n", msg);
    abort();
}

/* Call guest function `fn` (stdcall/cdecl, `nargs` dwords) on register state `st`: push the arguments and a
 * sentinel return address on the guest stack, run it, return EAX. The caller's ESP is restored afterwards (a
 * cdecl callee leaves its arguments; a stdcall one pops them: either way ESP goes back to where it was). */
uint32_t sa2v_glue_call_on(void *st_, uint32_t fn, unsigned nargs, const uint32_t *args) {
    uint8_t *st = (uint8_t *)st_;
    uint32_t esp0 = rd32(st, OFF(ESP)), esp = esp0;
    for (unsigned i = nargs; i-- > 0;) { esp -= 4; memcpy(G.mem + esp, &args[i], 4); }
    esp -= 4; uint32_t ret = SA2V_GLUE_SENTINEL; memcpy(G.mem + esp, &ret, 4);
    wr32(st, OFF(ESP), esp);
    const int me = g_own_n ? thread_of(st_) : -1;
    sa2v_lifted_fn f = me >= 0 && g_own[me] ? lookup_own(g_own[me] - 1u, fn) : sa2v_glue_lookup(fn);
    if (!f) {
        char msg[96]; snprintf(msg, sizeof msg, "guest call to 0x%08x: no translated function there", fn);
        sa2v_glue_fatal(msg);
        return 0;
    }
    f(st, fn, G.mem);
    uint32_t eax = rd32(st, OFF(EAX));
    wr32(st, OFF(ESP), esp0);
    return eax;
}

/* FS points at the thread's TEB (Windows' thread block): the game reads fs:[0] (the SEH chain, MSVC's
 * __SEH_prolog4) and fs:[0x18]. Remill keeps segment bases in State.addr; FS's slot is 16 bytes before DS's. */
void sa2v_glue_setup_teb(void *st_, unsigned thread, uint32_t stack_top, uint32_t stack_size) {
    uint8_t *st = (uint8_t *)st_;
    const uint32_t teb = SA2V_TEB_BASE + 0x1000u * thread;
    memset(G.mem + teb, 0, 0x1000);
    wr32(G.mem + teb, 0x00, 0xFFFFFFFFu);                 /* ExceptionList: end of the SEH chain */
    wr32(G.mem + teb, 0x04, stack_top);                   /* StackBase */
    wr32(G.mem + teb, 0x08, stack_top - stack_size);      /* StackLimit */
    wr32(G.mem + teb, 0x18, teb);                         /* Self */
    wr32(G.mem + teb, 0x24, 0x100u + thread);             /* ClientId.UniqueThread */
    wr32(st, OFF(DSBASE) - 16u, teb);                     /* FS base */
}

/* Preemption (tools/x87sem/preempt.py): every lifted function's entry tests this flag; a timer thread of the app
 * sets it every few milliseconds (sa2v_glue_preempt_request) and the guest thread in flight yields here. */
volatile uint8_t sa2v_preempt_flag;
/* the guest function running now (tools/x87sem/preempt.py stores it at each entry and after each call): profiling */
volatile uint32_t sa2v_cur_fn __attribute__((aligned(64)));   /* own cache line (native audit F1); same writes, same readers */
static volatile uint32_t sa2v_cur_fn_pad[15] __attribute__((used));
void sa2v_glue_preempt_request(void) { sa2v_preempt_flag = 1; }
/* set by the app when it is exiting: guest threads park at their next function entry, so the process does not die
 * in the middle of a GPU call (an EndScene cut off by sceKernelExitProcess crashed in SceGxm and left a core dump that
 * delayed the next launch) */
volatile int sa2v_glue_halt;
/* called once by each guest thread as it parks (app: the GXM producer lock's owner fast path gives the lock back, gxm_plock=1) */
void (*volatile sa2v_glue_park_hook)(void);
/* job workers (runtime/native/sa2v_colljob.c): translated code run on a worker's private register state must not yield the baton (the
 * worker is not a guest thread). A filter that returns nonzero for such a state makes the preemption point a no-op and leaves the flag
 * set for the baton holder. NULL (default): one load, only when the flag is set. */
int (*volatile sa2v_preempt_filter)(void *state);
void sa2v_preempt(void *state) {
    { int (*f)(void *) = sa2v_preempt_filter; if (f && f(state)) return; }
    if (sa2v_glue_halt) { void (*h)(void) = sa2v_glue_park_hook; if (h) h(); for (;;) usleep(100000); }
    sa2v_rt *rt = G.rt;
    int me = -1;
    if (g_own_n || (rt && rt->hooks.rt_enter)) {
        me = thread_of(state);
        if (me >= 0 && g_own[me]) return;          /* an own thread: the flag is for the baton holder (the OS slices us) */
    }
    sa2v_preempt_flag = 0;
    if (!rt || !rt->hooks.block) return;
    if (rt->hooks.rt_enter) { if (me < 0) me = 0; rt->hooks.rt_enter(rt, (unsigned)me); }
    void *saved = rt->state;
    rt->state = state;
    rt->hooks.block(rt, SA2V_WAIT_SLEEP, 0, 0);
    rt->state = saved;
    if (rt->hooks.rt_enter) rt->hooks.rt_exit(rt, (unsigned)me);
}

/* Natives: block the calling guest thread as the kernel32 Sleep import would (ms = 0: yield the baton; ms > 0: blocked
 * with a deadline, so another guest thread doing file I/O keeps the baton meanwhile). `caller` is the guest address
 * shown in the scheduler's WAIT table (0 = none). Used by runtime/native/sa2v_loadwait.c (the loading-screen poll). */
void sa2v_glue_sleep_ms(void *state, unsigned ms, uint32_t caller) {
    sa2v_rt *rt = G.rt;
    if (!rt || !rt->hooks.block) return;
    int me = -1;
    if (rt->hooks.rt_enter) { me = thread_of(state); if (me < 0) me = 0; rt->hooks.rt_enter(rt, (unsigned)me); }
    void *saved = rt->state; const uint32_t sv_caller = rt->cur_caller;
    rt->state = state; if (caller) rt->cur_caller = caller;
    rt->hooks.block(rt, SA2V_WAIT_SLEEP, 0, ms);
    rt->state = saved; rt->cur_caller = sv_caller;
    if (me >= 0) rt->hooks.rt_exit(rt, (unsigned)me);
}

/* runtime hook: callbacks run on the register state of the call in flight (the import that wants the callback) */
static uint32_t hook_guest_call(sa2v_rt *rt, uint32_t fn, unsigned nargs, const uint32_t *args) {
    void *st = rt->state ? rt->state : G.main_state;
    return sa2v_glue_call_on(st, fn, nargs, args);
}

/* scheduler hook: a guest thread's entry point gets its own register state with its own guest stack */
uint32_t sa2v_glue_run(sa2v_rt *rt, unsigned thread, uint32_t guest_stack_top, uint32_t fn, unsigned nargs,
                       const uint32_t *args, void *ctx) {
    (void)ctx;
    if (thread >= SA2V_GLUE_MAX_THREADS) sa2v_glue_fatal("too many guest threads");
    uint8_t *st = G.states[thread];
    if (!st) {   /* static and 16-byte aligned (newlib's calloc may give 8; it has no posix_memalign) */
        st = G.states[thread] = g_states_store[thread];
        memset(st, 0, SA2V_GLUE_STATE_BYTES);
    }
    if (!st) sa2v_glue_fatal("out of memory for a thread state");
    /* a fresh Windows thread: FPU control word 0x027F (PC53, round to nearest), x87 stack empty, segment bases 0 */
    uint16_t cw = 0x027F;
    memcpy(st + OFF(FPU_CW), &cw, 2);
    wr32(st, OFF(ESP), guest_stack_top);
    sa2v_glue_setup_teb(st, thread, guest_stack_top, 0x20000u);
    if (thread == 0 && !G.main_state) G.main_state = st;
    if (rt->hooks.rt_enter) {                      /* own-core mode: rt->state belongs to whoever holds the runtime lock */
        g_own[thread] = 0;                         /* a reused slot (an own thread that ended in ExitThread) */
        if (thread && sa2v_glue_parallel && rt->hooks.go_own && sa2v_glue_parallel(thread)) {
            g_own[thread] = own_index(thread);
            if (!rt->hooks.go_own(rt, thread)) g_own[thread] = 0;
            else sa2v_glue_par_enters++;
        }
        if (g_own[thread]) sa2v_own_guest[thread] = 1;
        uint32_t r = sa2v_glue_call_on(st, fn, nargs, args);
        sa2v_own_guest[thread] = 0;
        g_own[thread] = 0;                         /* the slot may be reused by a baton thread */
        return r;
    }
    void *saved = rt->state;
    rt->state = st;
    uint32_t r = sa2v_glue_call_on(st, fn, nargs, args);
    rt->state = saved;
    return r;
}

void sa2v_glue_install_hooks(sa2v_rt *rt) {
    rt->hooks.guest_call = hook_guest_call;
}

void sa2v_glue_set_main_state(void *st) { G.main_state = (uint8_t *)st; }
void *sa2v_glue_rt(void) { return G.rt; }   /* the runtime the glue dispatches to (sa2v_randnat.c) */
/* diagnostics (the Vita hang reporter): guest thread t's register state, or NULL */
void *sa2v_glue_thread_state(unsigned t) {
    if (t >= SA2V_GLUE_MAX_THREADS) return 0;
    return t == 0 && G.main_state ? (void *)G.main_state : (void *)G.states[t];
}
const sa2v_glue *sa2v_glue_stats(void) { return &G; }

/* Point every IAT entry of the PE image mapped at `image_base` in guest memory at the runtime's import thunk for
 * that import (sa2v_imports[] slot, matched by DLL and name, or "Ordinal#N"). Returns the number of entries
 * patched; unmatched imports are reported and left pointing at an address that traps. */
static int ieq(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return *a == *b;
}

unsigned sa2v_glue_patch_iat(uint32_t image_base, unsigned *unmatched) {
    uint8_t *m = G.mem;
    uint32_t lfanew = rd32(m + image_base, 0x3C);
    uint32_t imp_rva = rd32(m + image_base, lfanew + 24 + 104);       /* optional header data directory 1 */
    unsigned patched = 0, missing = 0;
    for (uint32_t d = image_base + imp_rva; ; d += 20) {
        uint32_t ilt = rd32(m, d), name_rva = rd32(m, d + 12), iat = rd32(m, d + 16);
        if (!name_rva && !iat) break;
        const char *dll = (const char *)(m + image_base + name_rva);
        uint32_t src = ilt ? ilt : iat;
        for (uint32_t k = 0; ; k++) {
            uint32_t e = rd32(m, image_base + src + 4 * k);
            if (!e) break;
            char nm[64];
            if (e & 0x80000000u) {
                snprintf(nm, sizeof nm, "Ordinal#%u", e & 0xFFFFu);
                /* oleaut32 is imported by ordinal; the table names it (2 SysAllocString, 6 SysFreeString) */
                if (ieq(dll, "oleaut32.dll") && (e & 0xFFFFu) == 2) snprintf(nm, sizeof nm, "SysAllocString");
                if (ieq(dll, "oleaut32.dll") && (e & 0xFFFFu) == 6) snprintf(nm, sizeof nm, "SysFreeString");
            }
            else snprintf(nm, sizeof nm, "%s", (const char *)(m + image_base + e + 2));
            int slot = -1;
            for (unsigned i = 0; i < SA2V_IMPORT_COUNT; i++)
                if (ieq(sa2v_imports[i].dll, dll) && strcmp(sa2v_imports[i].name, nm) == 0) { slot = (int)i; break; }
            if (slot < 0) { fprintf(stderr, "sa2v_glue: import %s!%s not in the table\n", dll, nm); missing++; continue; }
            wr32(m, image_base + iat + 4 * k, sa2v_thunk_addr((uint32_t)slot));
            patched++;
        }
    }
    if (unmatched) *unmatched = missing;
    return patched;
}

