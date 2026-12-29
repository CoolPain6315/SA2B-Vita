/* CRI renderer lock profiler (diagnostic build only: cmake -DSA2V_LOCK_PROFILE=ON; never in production).
 * Wraps the CriSrObjMaster lock functions 0x8332A0 / 0x833280 (ld --wrap; reached through the dispatch table) and charges
 * each call's wall time (= the wait for the lock + the lock call itself) to (thread, lock function, guest return address
 * = the call site one level above the lock functions). Shutdown LOCKPROF lines, most time first. Purpose: split main's
 * CRI lock waits into the per-tick server 0x8355B0 and the lock-B setters (0x83B820 etc.) before building a setter queue
 * (work/fps-helpers-20261028/sndqueue/RESULT.md). Timer sa2v_plat_mono_us (1 us, ~1 us per read). */
#include <stdint.h>
#include <stdio.h>
#include "offsets_vita.h"
#include "sa2v_plat.h"
#include <psp2/kernel/threadmgr.h>

typedef void *(*lifted_fn)(void *, uint32_t, void *);
#define NSITE 48
static struct { int tid; uint32_t fn, ret, n, max; uint64_t us; } site[NSITE];
static int nsite, overflow;
static volatile int lp_lock;               /* tiny spinlock: two threads record */

static void lp_rec(int tid, uint32_t fn, uint32_t ret, uint32_t dt) {
    while (__atomic_exchange_n(&lp_lock, 1, __ATOMIC_ACQUIRE)) { }
    int i;
    for (i = 0; i < nsite; i++) if (site[i].tid == tid && site[i].fn == fn && site[i].ret == ret) break;
    if (i == nsite) { if (nsite < NSITE) { site[i].tid = tid; site[i].fn = fn; site[i].ret = ret; nsite++; } else { overflow++; i = -1; } }
    if (i >= 0) { site[i].n++; site[i].us += dt; if (dt > site[i].max) site[i].max = dt; }
    __atomic_store_n(&lp_lock, 0, __ATOMIC_RELEASE);
}
static void *lp_call(lifted_fn real, uint32_t fn, void *s, uint32_t pc, void *g) {
    const uint32_t esp = *(const uint32_t *)((const uint8_t *)s + VITA_ESP);
    const uint32_t ret = *(const uint32_t *)((const uint8_t *)g + esp);
    const int tid = sceKernelGetThreadId();
    const uint64_t t0 = sa2v_plat_mono_us();
    void *r = real(s, pc, g);
    lp_rec(tid, fn, ret, (uint32_t)(sa2v_plat_mono_us() - t0));
    return r;
}
void *__real_sub_8332a0(void *, uint32_t, void *);
void *__real_sub_833280(void *, uint32_t, void *);
void *__wrap_sub_8332a0(void *s, uint32_t pc, void *g) { return lp_call(__real_sub_8332a0, 0x8332a0u, s, pc, g); }
void *__wrap_sub_833280(void *s, uint32_t pc, void *g) { return lp_call(__real_sub_833280, 0x833280u, s, pc, g); }

void sa2v_lock_prof_dump(void (*sink)(const char *)) {
    char line[200];
    int order[NSITE]; for (int i = 0; i < nsite; i++) order[i] = i;
    for (int i = 0; i < nsite; i++) for (int j = i + 1; j < nsite; j++) if (site[order[j]].us > site[order[i]].us) { int t = order[i]; order[i] = order[j]; order[j] = t; }
    snprintf(line, sizeof line, "LOCKPROF CRI lock calls by (thread, lock fn, return address): %d sites, overflow %d (this thread = %#x)", nsite, overflow, sceKernelGetThreadId());
    sink(line);
    for (int k = 0; k < nsite; k++) {
        const int i = order[k];
        snprintf(line, sizeof line, "LOCKPROF tid %#x fn %#x ret %#08x calls %7u total %8.1f ms avg %7.1f us max %6u us",
                 site[i].tid, site[i].fn, site[i].ret, site[i].n, site[i].us / 1000.0, site[i].n ? (double)site[i].us / site[i].n : 0.0, site[i].max);
        sink(line);
    }
}
