/* PS Vita platform layer: sceKernel threads and semaphores. Compile-checked only (UNVERIFIED on the device). */
#include "sa2v_plat.h"
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/cpu.h>
#include <stdio.h>
#include <string.h>

int sa2v_plat_sem_init(sa2v_plat_sem *s) {
    s->uid = sceKernelCreateSema("sa2v_sem", 0, 0, 0x7FFFFFFF, NULL);
    return s->uid < 0 ? -1 : 0;
}
void sa2v_plat_sem_destroy(sa2v_plat_sem *s) { if (s->uid > 0) sceKernelDeleteSema(s->uid); s->uid = 0; }
void sa2v_plat_sem_post(sa2v_plat_sem *s) { sceKernelSignalSema(s->uid, 1); }
void sa2v_plat_sem_wait(sa2v_plat_sem *s) { sceKernelWaitSema(s->uid, 1, NULL); }
int sa2v_plat_sem_wait_us(sa2v_plat_sem *s, uint64_t us) {
    SceUInt t = (SceUInt)(us > 0x7FFFFFFFu ? 0x7FFFFFFFu : us);
    return sceKernelWaitSema(s->uid, 1, &t) < 0 ? 1 : 0;   /* SCE_KERNEL_ERROR_WAIT_TIMEOUT (or an error) */
}
/* LwMutex: lock and unlock stay in user space while uncontended */
int sa2v_plat_mutex_init(sa2v_plat_mutex *m) {
    return sceKernelCreateLwMutex((SceKernelLwMutexWork *)m, "sa2v_rtlock", 0, 0, NULL) < 0 ? -1 : 0;
}
void sa2v_plat_mutex_lock(sa2v_plat_mutex *m) { sceKernelLockLwMutex((SceKernelLwMutexWork *)m, 1, NULL); }
void sa2v_plat_mutex_unlock(sa2v_plat_mutex *m) { sceKernelUnlockLwMutex((SceKernelLwMutexWork *)m, 1); }
int  sa2v_plat_mutex_trylock(sa2v_plat_mutex *m) { return sceKernelTryLockLwMutex((SceKernelLwMutexWork *)m, 1) >= 0; }
/* SCE_KERNEL_CPU_MASK_USER_0 = 0x10000: user core i is bit 16 + i */
void sa2v_plat_set_cores(unsigned core_mask) {
    if (core_mask & 7u) sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), (int)((core_mask & 7u) << 16));
}
int sa2v_plat_set_affinity(unsigned core_mask) {
    if (!(core_mask & 15u)) return 0;
    return sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), (int)((core_mask & 15u) << 16));
}
int sa2v_plat_cpu_id(void) { return sceKernelGetCpuId(); }
void sa2v_plat_set_prio(int prio) { if (prio > 0) sceKernelChangeThreadPriority(0, prio); }
int  sa2v_plat_get_prio(void) { return sceKernelGetThreadCurrentPriority(); }
int  sa2v_plat_tid(void) { return (int)sceKernelGetThreadId(); }
void sa2v_plat_set_tid_prio(int tid, int prio) { if (tid > 0 && prio > 0) sceKernelChangeThreadPriority((SceUID)tid, prio); }
uint64_t sa2v_plat_thread_cpu_us(void) {
    SceKernelThreadInfo ti; ti.size = sizeof ti;
    if (sceKernelGetThreadInfo(sceKernelGetThreadId(), &ti) < 0) return 0;
    return (uint64_t)ti.runClocks;
}

typedef struct { void (*entry)(void *); void *arg; } start_t;
/* Stack high-water diagnostic (memory patch 02): each thread paints the unused part of its stack with a canary at
 * start; sa2v_plat_stack_report() scans for the deepest overwritten word. */
#define STK_CANARY 0xA5A5A5A5u
#define STK_MAX 24
static struct { SceUID id; char name[12]; uint8_t *base; uint32_t size; } g_stk[STK_MAX]; static volatile int g_nstk;
/* an exiting thread's stack is freed: the report must stop scanning it (scanning a freed stack crashed the watchdog,
 * evidence/sa2v-vita-03/nav1, 2026-10-23) */
static void stk_forget(void) { SceUID me = sceKernelGetThreadId(); for (int i = 0; i < g_nstk; i++) if (g_stk[i].id == me) g_stk[i].base = NULL; }
static int vita_entry(SceSize len, void *argp) {
    (void)len;
    {   SceKernelThreadInfo ti; ti.size = sizeof ti; SceUID me = sceKernelGetThreadId();
        if (sceKernelGetThreadInfo(me, &ti) >= 0 && ti.stack && ti.stackSize > 4096) {
            uint8_t *fa = (uint8_t *)__builtin_frame_address(0), *base = NULL;   /* ti.stack may be the low or the high end: use whichever contains this frame */
            if (fa >= (uint8_t *)ti.stack && fa < (uint8_t *)ti.stack + ti.stackSize) base = (uint8_t *)ti.stack;
            else if (fa < (uint8_t *)ti.stack && fa >= (uint8_t *)ti.stack - ti.stackSize) base = (uint8_t *)ti.stack - ti.stackSize;
            if (base) {
                for (int i = 0; i < g_nstk; i++) if (g_stk[i].id == me) { g_stk[i].size = (uint32_t)ti.stackSize; g_stk[i].base = base; }
                for (volatile uint32_t *q = (volatile uint32_t *)base; (uint8_t *)q < fa - 256; q++) *q = STK_CANARY;
            }
        } }
    start_t st = *(start_t *)argp;     /* sceKernelStartThread copied the struct into argp */
    st.entry(st.arg);
    stk_forget();
    sceKernelExitDeleteThread(0);
    return 0;
}
int sa2v_plat_thread_create(void (*entry)(void *), void *arg, uint32_t stack_bytes, const char *name) {
    SceUID id = sceKernelCreateThread(name ? name : "sa2v_guest", vita_entry, 0x10000100,
                                      stack_bytes ? stack_bytes : 0x40000u, 0, 0, NULL);
    if (id < 0) return -1;
    { int k = g_nstk; if (k < STK_MAX) { g_stk[k].id = id; strncpy(g_stk[k].name, name ? name : "?", sizeof g_stk[k].name - 1); g_nstk = k + 1; } }
    start_t st = { entry, arg };
    if (sceKernelStartThread(id, sizeof st, &st) < 0) { sceKernelDeleteThread(id); return -1; }
    return 0;
}
/* "name=usedK/sizeK ..." for the live threads (stack bytes ever used = size - never-overwritten canary run at the low end;
 * sceKernelGetThreadStackFreeSize is printed too as kernel=freeK). Returns the length. */
int sa2v_plat_stack_report(char *buf, int cap) {
    int n = 0;
    for (int i = 0; i < g_nstk && n < cap - 48; i++) {
        if (!g_stk[i].base) continue;
        { SceKernelThreadInfo ti; ti.size = sizeof ti; if (sceKernelGetThreadInfo(g_stk[i].id, &ti) < 0) { g_stk[i].base = NULL; continue; } }
        const volatile uint32_t *q = (const volatile uint32_t *)g_stk[i].base; const volatile uint32_t *end = q + g_stk[i].size / 4;
        while (q < end && *q == STK_CANARY) q++;
        int used = (int)((const uint8_t *)end - (const uint8_t *)q), kf = sceKernelGetThreadStackFreeSize(g_stk[i].id);
        n += snprintf(buf + n, cap - n, " %s=%dK/%dK(k%d)", g_stk[i].name, (used + 1023) >> 10, (int)(g_stk[i].size >> 10), kf >> 10);
    }
    return n;
}
void sa2v_plat_thread_exit(void) { stk_forget(); sceKernelExitDeleteThread(0); }
/* the hang reporter (sa2v_hangrep.c): UIDs + names of every thread created through sa2v_plat_thread_create (exited ones
 * included: the caller's sceKernelGetThreadInfo fails for them). Lock-free read of an append-only table. */
int sa2v_plat_thread_ids(int *ids, const char **names, int max) {
    int n = 0;
    for (int i = 0; i < g_nstk && n < max; i++) { ids[n] = g_stk[i].id; names[n] = g_stk[i].name; n++; }
    return n;
}
uint64_t sa2v_plat_mono_us(void) { return (uint64_t)sceKernelGetProcessTimeWide(); }
void sa2v_plat_sleep_us(uint64_t us) { sceKernelDelayThread((SceUInt32)(us > 0xFFFFFFFFu ? 0xFFFFFFFFu : us)); }

/* x87 fidelity: the lifted code expects denormals and NaNs to behave like x87/SSE-without-FTZ. */
uint32_t sa2v_plat_fp_init(void) {
#if defined(__arm__)
    uint32_t v;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(v));
    v &= ~((1u << 24) | (1u << 25));
    __asm__ volatile("vmsr fpscr, %0" : : "r"(v));
    __asm__ volatile("vmrs %0, fpscr" : "=r"(v));
    return v & ((1u << 24) | (1u << 25));
#else
    return 0;
#endif
}
