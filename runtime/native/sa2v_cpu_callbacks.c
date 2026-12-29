/* Optional object-callback attribution for Vita CPU investigations.
 * Link only with SA2V_CPU_CALLBACK_PROFILE: production has no indirect-call wrapper.
 * The Steam object-list call at 0x46F8E4 pushes 0x46F8E6 as its return address.
 * Count its outer callbacks exactly and time a pseudorandom 1/64 subset, retaining
 * guest arguments/registers/stack and returning exactly the original call result.
 * Times are inclusive wall clocks (may include waits), and their extrapolation is
 * an estimate. Nested callbacks are included in their outer callback's duration.
 * The separate child walker (callback return 0x470CE2) is not counted here;
 * root time left after these callbacks includes child-task execution.
 */
#include "sa2v_cpu_sections.h"
#include "sa2v_plat.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(__arm__)
#define CALLBACK_ESP VITA_ESP
#else
#define CALLBACK_ESP HOST_ESP
#endif

enum { NSLOT = 512 };
typedef struct { uint32_t target, calls, samples, us, max_us; } callback_stat;
static callback_stat stats[NSLOT];
static unsigned active, depth, nested, overflow, calls0, us0;
static uint32_t rng = 0x5741A93Du;
static unsigned owner; /* 1 Sonic, 2 camera; profiling scopes, never guest state */
static uintptr_t owner_state; /* exclude concurrently executing sound-thread register files */
#define CPU_PHASE(va) PHASE_##va,
enum {
#include "sa2v_cpu_phases.def"
    NPHASE
};
#undef CPU_PHASE
#define CPU_PHASE(va) 0x##va##u,
static const uint32_t phase_va[NPHASE] = {
#include "sa2v_cpu_phases.def"
};
#undef CPU_PHASE
static callback_stat phase_stats[2][NPHASE], camera_stats[32];
static unsigned camera_overflow, camera_counts_mask;
static void phase_dump(void (*sink)(const char *));
void *__real___remill_function_call(void *, uint32_t, void *);

static uint32_t read32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }

void sa2v_cpu_callbacks_start(void) {
    if (__atomic_load_n(&active, __ATOMIC_RELAXED)) return;
    sa2v_cpu_objects_snapshot(&calls0, &us0);
    __atomic_store_n(&active, 1u, __ATOMIC_RELEASE);
}

typedef void *profile_fn(void *, uint32_t, void *);
static void *timed_call(callback_stat *p, profile_fn *fn, void *s, uint32_t pc, void *g, unsigned sample_mask) {
    __atomic_fetch_add(&p->calls, 1u, __ATOMIC_RELAXED);
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    const int sampled = !(rng & sample_mask);
    const uint64_t t0 = sampled ? sa2v_plat_mono_us() : 0;
    void *r = fn(s, pc, g);
    if (sampled) {
        const uint32_t dt = (uint32_t)(sa2v_plat_mono_us() - t0);
        __atomic_fetch_add(&p->samples, 1u, __ATOMIC_RELAXED);
        __atomic_fetch_add(&p->us, dt, __ATOMIC_RELAXED);
        if (dt > __atomic_load_n(&p->max_us, __ATOMIC_RELAXED))
            __atomic_store_n(&p->max_us, dt, __ATOMIC_RELAXED);
    }
    return r;
}
#define CPU_PHASE(va) \
    void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { \
        const unsigned o = __atomic_load_n(&owner, __ATOMIC_ACQUIRE); \
        if (!o || (uintptr_t)s != __atomic_load_n(&owner_state, __ATOMIC_RELAXED) || !__atomic_load_n(&active, __ATOMIC_ACQUIRE)) return __real_sub_##va(s, pc, g); \
        return timed_call(&phase_stats[o - 1][PHASE_##va], __real_sub_##va, s, pc, g, 15u); \
    }
#include "sa2v_cpu_phases.def"
#undef CPU_PHASE

static void *camera_call(void *s, uint32_t target, void *g) {
    const uint32_t n = read32((uint8_t *)g + 0x1DD946Cu);
    if (n < 32) __atomic_fetch_or(&camera_counts_mask, 1u << n, __ATOMIC_RELAXED);
    for (unsigned i = 0; i < 32; i++) {
        callback_stat *p = &camera_stats[i];
        if (!p->target || p->target == target) {
            p->target = target;
            return timed_call(p, __real___remill_function_call, s, target, g, 0u);
        }
    }
    __atomic_fetch_add(&camera_overflow, 1u, __ATOMIC_RELAXED);
    return __real___remill_function_call(s, target, g);
}

void *__wrap___remill_function_call(void *s, uint32_t target, void *g) {
    if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE)) return __real___remill_function_call(s, target, g);
    const uint32_t caller = read32((uint8_t *)g + read32((uint8_t *)s + CALLBACK_ESP));
    if (caller == 0x4EB96Bu && __atomic_load_n(&owner, __ATOMIC_ACQUIRE) == 2 && (uintptr_t)s == __atomic_load_n(&owner_state, __ATOMIC_RELAXED)) return camera_call(s, target, g);
    if (caller != 0x46F8E6u) return __real___remill_function_call(s, target, g);
    if (depth++) {
        __atomic_fetch_add(&nested, 1u, __ATOMIC_RELAXED);
        void *r = __real___remill_function_call(s, target, g);
        --depth;
        return r;
    }
    callback_stat *slot = NULL;
    const unsigned hash = (target * 2654435761u) >> 23;
    for (unsigned k = 0; k < NSLOT; k++) {
        callback_stat *p = &stats[(hash + k) & (NSLOT - 1)];
        uint32_t key = __atomic_load_n(&p->target, __ATOMIC_RELAXED);
        if (key == target || !key) {
            __atomic_store_n(&p->target, target, __ATOMIC_RELAXED);
            __atomic_fetch_add(&p->calls, 1u, __ATOMIC_RELAXED);
            slot = p;
            break;
        }
    }
    if (!slot) __atomic_fetch_add(&overflow, 1u, __ATOMIC_RELAXED);
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    const int sampled = slot && !(rng & 63u);
    const uint64_t t0 = sampled ? sa2v_plat_mono_us() : 0;
    const unsigned saved_owner = __atomic_load_n(&owner, __ATOMIC_RELAXED);
    const uintptr_t saved_state = __atomic_load_n(&owner_state, __ATOMIC_RELAXED);
    __atomic_store_n(&owner_state, (uintptr_t)s, __ATOMIC_RELAXED);
    __atomic_store_n(&owner, target == 0x717840u ? 1u : target == 0x4EB8E0u ? 2u : 0u, __ATOMIC_RELEASE);
    void *r = __real___remill_function_call(s, target, g);
    __atomic_store_n(&owner, saved_owner, __ATOMIC_RELEASE);
    __atomic_store_n(&owner_state, saved_state, __ATOMIC_RELAXED);
    if (sampled) {
        const uint32_t dt = (uint32_t)(sa2v_plat_mono_us() - t0);
        __atomic_fetch_add(&slot->samples, 1u, __ATOMIC_RELAXED);
        __atomic_fetch_add(&slot->us, dt, __ATOMIC_RELAXED);
        if (dt > __atomic_load_n(&slot->max_us, __ATOMIC_RELAXED))
            __atomic_store_n(&slot->max_us, dt, __ATOMIC_RELAXED);
    }
    --depth;
    return r;
}

void sa2v_cpu_callbacks_dump(void (*sink)(const char *)) {
    if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE)) return;
    /* The watchdog has a 16 KB stack: keep the ~14 KB report scratch off it. */
    static callback_stat snapshot[NSLOT];
    static uint64_t estimates[NSLOT];
    uint64_t total_estimate = 0;
    unsigned total_calls = 0, total_samples = 0, nc = 0, nu = 0;
    for (unsigned i = 0; i < NSLOT; i++) {
        callback_stat *p = &snapshot[i];
        p->target = __atomic_load_n(&stats[i].target, __ATOMIC_RELAXED);
        p->calls = __atomic_load_n(&stats[i].calls, __ATOMIC_RELAXED);
        p->samples = __atomic_load_n(&stats[i].samples, __ATOMIC_RELAXED);
        p->us = __atomic_load_n(&stats[i].us, __ATOMIC_RELAXED);
        p->max_us = __atomic_load_n(&stats[i].max_us, __ATOMIC_RELAXED);
        estimates[i] = p->samples ? (uint64_t)p->us * p->calls / p->samples : 0;
        total_calls += p->calls; total_samples += p->samples; total_estimate += estimates[i];
    }
    sa2v_cpu_objects_snapshot(&nc, &nu);
    char line[300];
    snprintf(line, sizeof line, "CPUCALL outer calls %u samples %u (1/64), nested %u overflow %u; object roots %u/%u us; estimated callbacks %llu us (inclusive wall, extrapolated)",
             total_calls, total_samples, __atomic_load_n(&nested, __ATOMIC_RELAXED),
             __atomic_load_n(&overflow, __ATOMIC_RELAXED), nc - calls0, nu - us0,
             (unsigned long long)total_estimate);
    sink(line);
    for (unsigned rank = 0; rank < 32; rank++) {
        unsigned best = NSLOT;
        for (unsigned i = 0; i < NSLOT; i++)
            if (snapshot[i].target && (best == NSLOT || estimates[i] > estimates[best])) best = i;
        if (best == NSLOT) break;
        callback_stat *p = &snapshot[best];
        snprintf(line, sizeof line, "CPUCALL target %#x calls %u samples %u sampled_us %u max_us %u estimated_us %llu",
                 p->target, p->calls, p->samples, p->us, p->max_us, (unsigned long long)estimates[best]);
        sink(line); p->target = 0;
    }
    phase_dump(sink);
}

static void phase_dump(void (*sink)(const char *)) {
    char line[300];
    static unsigned shown[2][NPHASE];
    memset(shown, 0, sizeof shown);
    for (unsigned o = 0; o < 2; o++) {
        for (unsigned rank = 0; rank < 24; rank++) {
            unsigned best = NPHASE; uint64_t best_us = 0;
            for (unsigned i = 0; i < NPHASE; i++) {
                callback_stat *p = &phase_stats[o][i];
                const uint32_t n = __atomic_load_n(&p->calls, __ATOMIC_RELAXED);
                const uint32_t k = __atomic_load_n(&p->samples, __ATOMIC_RELAXED);
                const uint32_t us = __atomic_load_n(&p->us, __ATOMIC_RELAXED);
                const uint64_t est = k ? (uint64_t)us * n / k : 0;
                if (!shown[o][i] && n && (best == NPHASE || est > best_us)) { best = i; best_us = est; }
            }
            if (best == NPHASE) break;
            shown[o][best] = 1;
            callback_stat *p = &phase_stats[o][best];
            snprintf(line, sizeof line, "CPUPHASE owner %s callee %#x calls %u samples %u sampled_us %u estimated_us %llu (inclusive wall, overlapping)",
                     o ? "camera" : "Sonic", phase_va[best], p->calls, p->samples, p->us, (unsigned long long)best_us);
            sink(line);
        }
    }
    snprintf(line, sizeof line, "CPUCAMERA active_count_mask %#x overflow %u (bit n means n active camera entries)",
             camera_counts_mask, camera_overflow); sink(line);
    for (unsigned i = 0; i < 32 && camera_stats[i].target; i++) {
        callback_stat *p = &camera_stats[i];
        snprintf(line, sizeof line, "CPUCAMERA routine %#x calls %u time_us %u max_us %u (inclusive wall, every call)",
                 p->target, p->calls, p->us, p->max_us); sink(line);
    }
}
